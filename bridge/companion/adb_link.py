"""USB-Verbindung zum Handy über adb – ohne WLAN/Mobilfunk am Handy.

Ablauf für jedes neu erkannte Gerät (``adb devices``, alle 3 s):

1. ``adb reverse tcp:8080 tcp:8080`` – das Handy kann dann selbst
   ``http://localhost:8080/stats`` pollen.
   **Achtung:** ``adb reverse`` gibt es erst ab Android 5.0. Auf dem Xperia U
   (Android 4.0.4) schlägt es fehl, daher automatisch:
2. Fallback ``adb forward tcp:18090 tcp:8090`` – die App lauscht auf dem Handy
   auf Port 8090, die Bridge verbindet sich und **pusht** alle 300 ms denselben
   Frame wie ``/stats``. Rückkanal (Status, Wegtippen, Long-Press) läuft über
   dieselbe Verbindung.
3. Einmalig ``su -c 'chmod 666 /sys/class/leds/*/brightness'`` (Root, für die
   RGB-LED-Leiste) – nach jedem Neustart des Handys nötig, deshalb bei jedem
   Anstecken.
4. Wake-Broadcast an die App, damit das Display sofort angeht.
"""
from __future__ import annotations

import json
import logging
import os
import select
import shutil
import socket
import subprocess
import sys
import threading
import time
from pathlib import Path

log = logging.getLogger("companion.adb")

APP_PACKAGE = "de.deskcompanion"
RECEIVER = f"{APP_PACKAGE}/.PowerReceiver"
ACTIONS = {"wake": f"{APP_PACKAGE}.action.WAKE", "sleep": f"{APP_PACKAGE}.action.SLEEP"}
LED_CHMOD = "su -c 'chmod 666 /sys/class/leds/*/brightness' && echo DC_ROOT_OK"
_NO_WINDOW = 0x08000000 if sys.platform == "win32" else 0


def find_adb(configured: str = "") -> str | None:
    cands: list[str] = []
    if configured:
        cands.append(os.path.expandvars(os.path.expanduser(configured)))
    which = shutil.which("adb")
    if which:
        cands.append(which)
    exe = "adb.exe" if sys.platform == "win32" else "adb"
    for env in ("ANDROID_HOME", "ANDROID_SDK_ROOT"):
        if os.environ.get(env):
            cands.append(os.path.join(os.environ[env], "platform-tools", exe))
    home = Path.home()
    if sys.platform == "win32":
        local = os.environ.get("LOCALAPPDATA", str(home / "AppData" / "Local"))
        cands.append(os.path.join(local, "Android", "Sdk", "platform-tools", exe))
    elif sys.platform == "darwin":
        cands.append(str(home / "Library" / "Android" / "sdk" / "platform-tools" / exe))
    else:
        cands.append(str(home / "Android" / "Sdk" / "platform-tools" / exe))
    cands.append(str(Path(__file__).resolve().parent.parent / "platform-tools" / exe))
    for c in cands:
        if c and os.path.isfile(c):
            return c
    return None


class PushClient(threading.Thread):
    """Hält die Push-Verbindung zu einem Handy im adb-forward-Modus."""

    def __init__(self, link: "AdbLink", serial: str, local_port: int):
        super().__init__(name=f"push-{serial}", daemon=True)
        self.link = link
        self.serial = serial
        self.local_port = local_port
        self.active = True
        self.connected = False
        self.down_since = time.monotonic()   # seit wann keine Verbindung steht
        self.frames_sent = 0
        self.last_rx = 0.0

    def run(self) -> None:
        while self.active:
            try:
                self._session()
            except OSError as exc:
                log.debug("Push %s: %s", self.serial, exc)
            if self.connected:
                log.info("Push-Verbindung zu %s getrennt", self.serial)
                self.down_since = time.monotonic()
            self.connected = False
            time.sleep(1.0)

    def _session(self) -> None:
        state = self.link.state
        with socket.create_connection(("127.0.0.1", self.local_port), timeout=3) as sock:
            sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            sock.setblocking(False)
            known_rev: int | None = None
            known_wx: int | None = None
            known_cl: int | None = None
            known_sg: int | None = None
            known_ask: int | None = None
            buf = b""
            next_send = 0.0
            out = b""
            while self.active:
                now = time.monotonic()
                if now >= next_send and not out:
                    frame, rev = state.build_frame(known_rev, known_wx, known_cl, known_sg)
                    known_rev = rev
                    known_wx = frame.get("wxr")
                    known_cl = frame.get("clr")
                    known_sg = frame.get("sgr")
                    if state.approvals is not None:
                        # Genehmigungs-Pop-up: nur auf diesem Weg, nicht über /stats (siehe approvals.py)
                        arev = state.approvals.rev
                        if known_ask != arev:
                            frame["ask"] = state.approvals.view()
                            known_ask = arev
                    out = (json.dumps(frame, separators=(",", ":"), ensure_ascii=False) + "\n").encode("utf-8")
                    interval = self.link.config.section("adb").get("push_interval_ms", 300) / 1000.0
                    next_send = now + interval
                    self.frames_sent += 1
                wait = max(0.0, min(0.1, next_send - now))
                r, w, _ = select.select([sock], [sock] if out else [], [], wait)
                if w and out:
                    sent = sock.send(out)
                    out = out[sent:]
                if r:
                    data = sock.recv(8192)
                    if not data:
                        raise ConnectionError("Gegenstelle hat geschlossen")
                    buf += data
                    while b"\n" in buf:
                        line, buf = buf.split(b"\n", 1)
                        self._handle_line(line)
                    if len(buf) > 65536:
                        buf = b""
                if self.connected and time.time() - self.last_rx > 30:
                    raise ConnectionError("keine Antwort vom Handy seit 30 s")

    def _handle_line(self, line: bytes) -> None:
        line = line.strip()
        if not line:
            return
        try:
            msg = json.loads(line.decode("utf-8", "replace"))
        except ValueError:
            return
        if not self.connected:
            log.info("Push-Verbindung zu %s steht (adb forward)", self.serial)
        self.connected = True
        self.last_rx = time.time()
        if isinstance(msg, dict) and msg.get("type") != "ping":
            self.link.state.handle_device(msg, "push", self.serial)


def data_read_only(mount_output: str) -> bool | None:
    """Ist /data laut ``mount`` nur lesbar eingehängt? None = Zeile nicht gefunden.

    Beim Xperia U fällt der alternde Flash-Speicher gelegentlich aus; der Kernel hängt /data dann
    schreibgeschützt ein und Apps, die etwas speichern wollen, stürzen im Minutentakt ab."""
    for line in mount_output.splitlines():
        parts = line.split()
        # Android 4: "<gerät> /data ext4 ro,nosuid,..."; neueres mount: "<gerät> on /data type ext4 (ro,...)"
        if "/data" not in parts:
            continue
        i = parts.index("/data")
        rest = parts[i + 1:]
        opts = rest[1] if len(rest) >= 2 and rest[0] != "type" else (rest[2] if len(rest) >= 3 else "")
        opts = opts.strip("()")
        return opts.split(",")[0] == "ro"
    return None


class AdbLink(threading.Thread):
    SCAN_S = 3.0
    RELINK_S = 15.0             # so lange ohne Verbindung, dann reverse/forward neu einrichten
    RO_CHECK_S = 300.0          # alle 5 min prüfen, ob /data schreibgeschützt ist
    RO_FIRST_CHECK_S = 90.0     # erste Prüfung erst nach dem Hochfahren
    RO_REBOOT_GAP_S = 1800.0    # höchstens ein automatischer Neustart pro 30 min und Gerät

    def __init__(self, config, state):
        super().__init__(name="adb-link", daemon=True)
        self.config = config
        self.state = state
        self._stop = threading.Event()
        self._lock = threading.Lock()
        self.adb: str | None = None
        self.devices: dict[str, dict] = {}
        self.other_states: dict[str, str] = {}
        self.pushers: dict[str, PushClient] = {}
        self.error = ""
        self._list_failed = False                  # letzte Geräteabfrage gescheitert (nur fürs Protokoll)
        self._ro_next: dict[str, float] = {}       # Serial -> nächste Speicherprüfung (monotonic)
        self._rebooted_at: dict[str, float] = {}   # Serial -> letzter automatischer Neustart (monotonic)
        self.auto_reboots = 0

    # ------------------------------------------------------------- Helfer
    def _run(self, *args: str, timeout: float = 8.0) -> tuple[int, str]:
        if not self.adb:
            return -1, "adb fehlt"
        try:
            p = subprocess.run([self.adb, *args], capture_output=True, text=True, timeout=timeout,
                               creationflags=_NO_WINDOW, stdin=subprocess.DEVNULL)
            return p.returncode, (p.stdout + p.stderr).strip()
        except subprocess.TimeoutExpired:
            return -2, "Zeitüberschreitung"
        except OSError as exc:
            return -1, str(exc)

    def _list(self) -> dict[str, str] | None:
        """Geräteliste von adb. None = adb hat nicht geantwortet (sagt nichts über die Geräte aus)."""
        rc, out = self._run("devices", timeout=10)
        if rc != 0:
            self.error = out[-200:]
            return None
        found = {}
        for line in out.splitlines()[1:]:
            parts = line.split()
            if len(parts) >= 2 and not line.startswith("*"):
                found[parts[0]] = parts[1]
        return found

    # ---------------------------------------------------------- Lebenszyklus
    def run(self) -> None:
        warned = False
        last_cfg: dict | None = None
        while not self._stop.is_set():
            cfg = self.config.section("adb")
            if last_cfg is not None and cfg != last_cfg:
                log.info("adb-Einstellungen geändert – Geräte werden neu eingebunden")
                self._detach_all()
            last_cfg = dict(cfg)
            if not cfg.get("enabled", True):
                self._detach_all()
                self._stop.wait(5)
                continue
            self.adb = find_adb(cfg.get("path", ""))
            if not self.adb:
                if not warned:
                    log.warning("adb nicht gefunden – Android SDK platform-tools installieren oder Pfad in "
                                "config.json (adb.path) setzen")
                    warned = True
                self.error = "adb nicht gefunden"
                self._stop.wait(10)
                continue
            warned = False
            self._scan()
            self._stop.wait(self.SCAN_S)

    def _scan(self) -> None:
        """Eine Runde: Geräteliste abgleichen, Verbindungen pflegen, Speicher prüfen."""
        listed = self._list()
        if listed is None:
            # adb hängt zeitweise (z. B. wenn ein Emulator startet). Das heißt nicht, dass das Handy ab ist:
            # Verbindungen stehen lassen, ein echter Abriss fällt dem PushClient selbst auf.
            if not self._list_failed:
                log.warning("adb antwortet nicht (%s) – bestehende Verbindungen bleiben", self.error)
            self._list_failed = True
            return
        self._list_failed = False
        online = {s for s, st in listed.items() if st == "device"}
        self.other_states = {s: st for s, st in listed.items() if st != "device"}
        for serial in online - set(self.devices):
            self._attach(serial)
        for serial in set(self.devices) - online:
            self._detach(serial)
        for serial in list(self.devices):
            self._check_link(serial)
        if self.config.section("adb").get("auto_reboot_ro", True):
            for serial in list(self.devices):
                self._check_storage(serial)

    def stop(self) -> None:
        self._stop.set()
        self._detach_all()

    def _attach(self, serial: str) -> None:
        cfg = self.config.section("adb")
        info = {"serial": serial, "since": time.time(), "mode": "?", "root": None, "model": ""}
        rc, out = self._run("-s", serial, "shell", "getprop ro.product.model; getprop ro.build.version.release")
        if rc == 0:
            lines = [ln.strip() for ln in out.splitlines() if ln.strip()]
            info["model"] = " · Android ".join(lines[:2])
        self._link(serial, info)
        with self._lock:
            self.devices[serial] = info
        if cfg.get("root_chmod", True):
            threading.Thread(target=self._root_setup, args=(serial,), daemon=True).start()
        if cfg.get("wake_on_attach", True):
            self.broadcast(serial, "wake")

    def _link(self, serial: str, info: dict) -> None:
        """Weg zum Handy einrichten: adb reverse, sonst adb forward mit Push. Ergebnis in info["mode"]."""
        cfg = self.config.section("adb")
        port = self.config.section("server").get("port", 8080)
        info["linked_at"] = time.monotonic()
        link_mode = cfg.get("mode", "auto")
        if link_mode == "forward":
            rc, out = 1, "per Konfiguration übersprungen (adb.mode = forward)"
            self._run("-s", serial, "reverse", "--remove", f"tcp:{port}", timeout=5)
        else:
            rc, out = self._run("-s", serial, "reverse", f"tcp:{port}", f"tcp:{port}")
        if rc == 0 and "error" not in out.lower():
            info["mode"] = "reverse"
            log.info("Gerät %s (%s): adb reverse tcp:%d aktiv – App pollt http://localhost:%d/stats",
                     serial, info["model"], port, port)
        else:
            with self._lock:
                used = {p.local_port for p in self.pushers.values()}
            local = cfg.get("forward_base_port", 18090)
            while local in used:
                local += 1
            dev_port = cfg.get("device_port", 8090)
            rc2, out2 = self._run("-s", serial, "forward", f"tcp:{local}", f"tcp:{dev_port}")
            if rc2 == 0:
                info["mode"] = "forward"
                info["local_port"] = local
                log.info("Gerät %s (%s): adb reverse nicht verfügbar (%s) – nutze adb forward tcp:%d -> "
                         "tcp:%d mit Push", serial, info["model"], out or rc, local, dev_port)
                pusher = PushClient(self, serial, local)
                with self._lock:
                    self.pushers[serial] = pusher
                pusher.start()
            else:
                info["mode"] = "fehler"
                log.error("Gerät %s: weder adb reverse noch adb forward möglich: %s – neuer Versuch in %.0f s",
                          serial, out2, self.RELINK_S)

    def _check_link(self, serial: str) -> None:
        """Gescheiterte Einrichtung wiederholen, verlorene Weiterleitung erneuern.

        Beides kommt vor, wenn adb kurz hängt oder das Handy schneller wieder da ist, als wir abfragen –
        ohne das hier bliebe das Display dunkel, bis jemand neu ansteckt."""
        info = self.devices[serial]
        now = time.monotonic()
        if now - info["linked_at"] < self.RELINK_S:
            return
        if info["mode"] == "fehler":
            self._link(serial, info)
            if info["mode"] == "fehler":
                return
        elif info["mode"] == "forward":
            pusher = self.pushers.get(serial)
            if pusher is None or pusher.connected or now - pusher.down_since < self.RELINK_S:
                return
            info["linked_at"] = now
            local, dev = f"tcp:{info['local_port']}", f"tcp:{self.config.section('adb').get('device_port', 8090)}"
            rc, out = self._run("forward", "--list", timeout=5)
            if rc != 0 or [serial, local, dev] in [ln.split() for ln in out.splitlines()]:
                return   # adb hängt, oder die Weiterleitung steht und nur die App antwortet nicht
            rc, out = self._run("-s", serial, "forward", local, dev)
            if rc != 0:
                log.warning("Gerät %s: Weiterleitung verloren, Erneuern gescheitert: %s", serial, out)
                return
            log.info("Gerät %s: Weiterleitung war verloren und ist erneuert", serial)
        else:
            return
        if self.config.section("adb").get("wake_on_attach", True):
            self.broadcast(serial, "wake")

    def _check_storage(self, serial: str) -> None:
        """Speicher-Wächter: /data schreibgeschützt → Handy neu starten (Android prüft und repariert dabei)."""
        now = time.monotonic()
        nxt = self._ro_next.get(serial)
        if nxt is None:
            self._ro_next[serial] = now + self.RO_FIRST_CHECK_S
            return
        if now < nxt:
            return
        self._ro_next[serial] = now + self.RO_CHECK_S
        rc, out = self._run("-s", serial, "shell", "mount", timeout=10)
        ro = data_read_only(out) if rc == 0 else None
        with self._lock:
            if serial in self.devices:
                self.devices[serial]["data_ro"] = ro
        if not ro:
            return
        last = self._rebooted_at.get(serial)
        if last is not None and now - last < self.RO_REBOOT_GAP_S:
            log.error("Gerät %s: Speicher schon wieder schreibgeschützt (%.0f min nach dem letzten Neustart) – "
                      "warte bis zum nächsten Versuch", serial, (now - last) / 60)
            return
        log.warning("Gerät %s: interner Speicher (/data) ist schreibgeschützt – Apps stürzen ab. Starte das "
                    "Handy neu (Android prüft und repariert den Speicher dabei).", serial)
        self._rebooted_at[serial] = now
        self.auto_reboots += 1
        self._run("-s", serial, "reboot", timeout=15)
        self._ro_next.pop(serial, None)   # nach dem Wiederverbinden erst wieder nach RO_FIRST_CHECK_S prüfen

    def _root_setup(self, serial: str) -> None:
        rc, out = self._run("-s", serial, "shell", LED_CHMOD, timeout=30)
        ok = "DC_ROOT_OK" in out
        with self._lock:
            if serial in self.devices:
                self.devices[serial]["root"] = ok
                self.devices[serial]["root_msg"] = "" if ok else out[-160:]
        if ok:
            log.info("Gerät %s: LED-Schreibrechte per su gesetzt", serial)
        else:
            log.warning("Gerät %s: su/chmod fehlgeschlagen (%s) – LEDs nur mit Root", serial, out[-120:] or rc)

    def _detach(self, serial: str) -> None:
        with self._lock:
            info = self.devices.pop(serial, None)
            pusher = self.pushers.pop(serial, None)
        if pusher:
            pusher.active = False
            if info and info.get("local_port"):
                self._run("forward", "--remove", f"tcp:{info['local_port']}", timeout=5)
        log.info("Gerät %s getrennt", serial)

    def _detach_all(self) -> None:
        for serial in list(self.devices):
            self._detach(serial)

    # -------------------------------------------------------------- Befehle
    def broadcast(self, serial: str, what: str) -> bool:
        action = ACTIONS.get(what)
        if not action:
            return False
        rc, out = self._run("-s", serial, "shell", f"am broadcast -a {action} -n {RECEIVER}", timeout=10)
        return rc == 0 and "Broadcast completed" in out

    def broadcast_all(self, what: str) -> None:
        for serial in list(self.devices):
            threading.Thread(target=self.broadcast, args=(serial, what), daemon=True).start()

    def status(self) -> dict:
        with self._lock:
            devs = []
            for serial, info in self.devices.items():
                d = dict(info)
                p = self.pushers.get(serial)
                if p:
                    d["push_connected"] = p.connected
                    d["frames_sent"] = p.frames_sent
                devs.append(d)
        return {
            "enabled": self.config.section("adb").get("enabled", True),
            "adb": self.adb,
            "error": self.error if not self.adb or not devs else "",
            "auto_reboots": self.auto_reboots,
            "devices": devs,
            "other": self.other_states,
        }
