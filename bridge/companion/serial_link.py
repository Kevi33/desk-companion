"""USB-Verbindung zum ESP32-Touchdisplay (Nachfolger des Xperia U) – über einen seriellen Port.

Protokoll wie beim adb-Push-Kanal des Handys (siehe ``esp32-display/PROTOKOLL.md``): eine JSON-Nachricht pro
Zeile, UTF-8, ``\\n`` am Ende – in beide Richtungen.

Ablauf
------
1. Alle 3 s werden die seriellen Ports durchgesehen (nur USB-Seriell-Chips, die auf ESP32-Boards sitzen:
   Espressif-USB, WCH CH34x, Silabs CP210x – oder fest ``esp32.port``).
2. Ein neuer Port wird **ohne DTR/RTS** geöffnet (sonst setzt die Auto-Reset-Schaltung den ESP32 zurück) und
   bis zu 2,5 s auf ein ``{"type":"hello","kind":"esp32-display",…}`` gewartet. Das Display schickt es nach dem
   Start jede Sekunde, solange es keine Frames bekommt. Fremde Geräte werden 60 s lang in Ruhe gelassen.
3. Danach schickt die Bridge alle ``esp32.push_interval_ms`` denselben Frame wie ``/stats`` (Konfiguration,
   Wetter, Clips und Vorschläge nur bei neuer Revision). Zeilen vom Display gehen an ``handle_device``.
4. Schickt das Display erneut ``hello`` (Neustart) oder ``{"type":"resync"}``, wird alles neu übertragen.
"""
from __future__ import annotations

import json
import logging
import threading
import time

log = logging.getLogger("companion.serial")

KIND = "esp32-display"
USB_VIDS = {0x303A: "Espressif", 0x1A86: "WCH CH34x", 0x10C4: "Silabs CP210x"}
HELLO_WAIT_S = 2.5
SCAN_S = 3.0
IGNORE_S = 60.0           # Port ohne Hallo: so lange nicht erneut öffnen
SILENCE_S = 15.0          # ohne Lebenszeichen vom Display: Verbindung neu aufbauen
MAX_LINE = 256 * 1024


def is_display_hello(msg) -> bool:
    return isinstance(msg, dict) and msg.get("type") == "hello" and msg.get("kind") == KIND


class LineBuffer:
    """Bytes sammeln und vollständige JSON-Zeilen liefern (kaputte Zeilen werden übersprungen)."""

    def __init__(self):
        self.buf = b""

    def feed(self, data: bytes) -> list[dict]:
        self.buf += data
        out = []
        while b"\n" in self.buf:
            line, self.buf = self.buf.split(b"\n", 1)
            line = line.strip()
            if not line:
                continue
            try:
                msg = json.loads(line.decode("utf-8", "replace"))
            except ValueError:
                continue
            if isinstance(msg, dict):
                out.append(msg)
        if len(self.buf) > MAX_LINE:
            self.buf = b""
        return out


class FramePump:
    """Transportunabhängiger Teil: Frames bauen (mit gemerkten Revisionen) und Zeilen vom Display verarbeiten."""

    def __init__(self, state, device_id: str):
        self.state = state
        self.device_id = device_id
        self.reset()

    def reset(self) -> None:
        self.known_rev = self.known_wx = self.known_cl = self.known_sg = None

    def frame_bytes(self) -> bytes:
        frame, rev = self.state.build_frame(self.known_rev, self.known_wx, self.known_cl, self.known_sg)
        self.known_rev = rev
        self.known_wx = frame.get("wxr")
        self.known_cl = frame.get("clr")
        self.known_sg = frame.get("sgr")
        return (json.dumps(frame, separators=(",", ":"), ensure_ascii=False) + "\n").encode("utf-8")

    def handle(self, msg: dict) -> None:
        typ = msg.get("type", "status")
        if typ == "ping":
            return
        if typ == "resync" or is_display_hello(msg):
            self.reset()                      # Display neu gestartet: alles erneut schicken
            if typ == "resync":
                return
        self.state.handle_device(msg, "usb", self.device_id)


def _open_quiet(serial_mod, port: str, baud: int):
    """Port öffnen, ohne DTR/RTS zu setzen (Auto-Reset der ESP32-Boards)."""
    s = serial_mod.Serial()
    s.port = port
    s.baudrate = baud
    s.timeout = 0.05
    s.write_timeout = 2.0
    s.dtr = False
    s.rts = False
    s.open()
    return s


class Session(threading.Thread):
    """Eine bestehende Verbindung zu einem Display."""

    def __init__(self, link: "SerialLink", port: str, ser, first: dict, extra=(), pending: bytes = b""):
        super().__init__(name=f"esp32-{port}", daemon=True)
        self.link = link
        self.port = port
        self.ser = ser
        self.active = True
        self.connected = True
        self.frames_sent = 0
        self.last_rx = time.time()
        self.info = {k: first.get(k) for k in ("id", "board", "w", "h", "fw", "proto") if k in first}
        dev_id = "usb:" + str(first.get("id") or port)[:40]
        self.pump = FramePump(link.state, dev_id)
        self.lines = LineBuffer()
        self.lines.buf = pending
        self.pump.handle(first)
        for msg in extra:
            self.pump.handle(msg)

    def run(self) -> None:
        log.info("ESP32-Display an %s verbunden (%s)", self.port, self.info)
        next_send = 0.0
        try:
            while self.active and self.link.running:
                now = time.monotonic()
                if now >= next_send:
                    self.ser.write(self.pump.frame_bytes())
                    self.frames_sent += 1
                    next_send = now + self.link.interval_s()
                data = self.ser.read(self.ser.in_waiting or 1)
                if data:
                    self.last_rx = time.time()
                    for msg in self.lines.feed(data):
                        self.pump.handle(msg)
                if time.time() - self.last_rx > SILENCE_S:
                    raise ConnectionError(f"keine Antwort seit {int(SILENCE_S)} s")
        except Exception as exc:  # noqa: BLE001 – SerialException, OSError, ConnectionError
            log.info("ESP32-Display an %s getrennt: %s", self.port, exc)
        finally:
            self.connected = False
            try:
                self.ser.close()
            except Exception:  # noqa: BLE001
                pass
            self.link._ended(self.port)

    def status(self) -> dict:
        return {"port": self.port, "connected": self.connected, "frames_sent": self.frames_sent,
                "last_rx_s": round(time.time() - self.last_rx, 1), **self.info}


class SerialLink(threading.Thread):
    """Sucht ESP32-Displays an USB und hält je eines eine ``Session``."""

    def __init__(self, config, state, serial_mod=None, list_ports=None):
        super().__init__(name="esp32-link", daemon=True)
        self.config = config
        self.state = state
        self._serial = serial_mod
        self._list_ports = list_ports
        self.running = False
        self.sessions: dict[str, Session] = {}
        self.ignored: dict[str, float] = {}
        self.error = ""
        self._lock = threading.Lock()
        self._stop = threading.Event()

    # ----------------------------------------------------------- Einstellungen
    def _cfg(self) -> dict:
        return self.config.section("esp32")

    def interval_s(self) -> float:
        try:
            return max(0.05, float(self._cfg().get("push_interval_ms", 250)) / 1000.0)
        except (TypeError, ValueError):
            return 0.25

    def _modules(self) -> bool:
        if self._serial is not None and self._list_ports is not None:
            return True
        try:
            import serial  # pyserial
            from serial.tools import list_ports
        except ImportError:
            self.error = "pyserial fehlt (pip install pyserial)"
            return False
        self._serial = serial
        self._list_ports = list_ports.comports
        return True

    # ----------------------------------------------------------- Ports
    def candidates(self) -> list[str]:
        fixed = (self._cfg().get("port") or "").strip()
        if fixed:
            return [fixed]
        out = []
        for p in self._list_ports():
            if getattr(p, "vid", None) in USB_VIDS:
                out.append(p.device)
        return out

    def probe(self, port: str) -> bool:
        """Port öffnen und auf das Hallo des Displays warten; bei Erfolg eine Session starten."""
        baud = int(self._cfg().get("baud", 2_000_000) or 2_000_000)
        try:
            ser = _open_quiet(self._serial, port, baud)
        except Exception as exc:  # noqa: BLE001 – belegt, weg, keine Rechte
            log.debug("Port %s nicht offen: %s", port, exc)
            return False
        lines = LineBuffer()
        end = time.monotonic() + HELLO_WAIT_S
        try:
            while time.monotonic() < end and not self._stop.is_set():
                data = ser.read(ser.in_waiting or 1)
                if not data:
                    continue
                msgs = lines.feed(data)
                for i, msg in enumerate(msgs):
                    if is_display_hello(msg):
                        # was nach dem Hallo schon ankam, gehört der Session
                        sess = Session(self, port, ser, msg, msgs[i + 1:], lines.buf)
                        with self._lock:
                            self.sessions[port] = sess
                        sess.start()
                        return True
        except Exception as exc:  # noqa: BLE001
            log.debug("Port %s: %s", port, exc)
        try:
            ser.close()
        except Exception:  # noqa: BLE001
            pass
        return False

    def scan_once(self) -> None:
        now = time.monotonic()
        for port in self.candidates():
            with self._lock:
                if port in self.sessions:
                    continue
            if self.ignored.get(port, 0) > now:
                continue
            if not self.probe(port):
                self.ignored[port] = now + IGNORE_S

    def _ended(self, port: str) -> None:
        with self._lock:
            self.sessions.pop(port, None)

    # ----------------------------------------------------------- Thread
    def run(self) -> None:
        if not self._cfg().get("enabled", True):
            return
        if not self._modules():
            log.info("ESP32-Display: %s", self.error)
            return
        self.running = True
        while not self._stop.is_set():
            try:
                self.scan_once()
            except Exception as exc:  # noqa: BLE001
                self.error = str(exc)
                log.warning("ESP32-Suche: %s", exc)
            self._stop.wait(SCAN_S)
        self.running = False

    def stop(self) -> None:
        self._stop.set()
        self.running = False
        with self._lock:
            for s in self.sessions.values():
                s.active = False

    def status(self) -> dict:
        with self._lock:
            sessions = [s.status() for s in self.sessions.values()]
        return {"enabled": bool(self._cfg().get("enabled", True)), "running": self.running,
                "error": self.error, "displays": sessions}
