"""Musik ins Mikro: den Ton eines einzelnen Programms ins Mikrofon (Voicemod) einspeisen.

Gedacht für YouTube Music: Die Bridge startet es als eigenes Edge-Fenster mit eigenem Profil
(``--user-data-dir``). Dadurch läuft es als eigener Prozessbaum, getrennt vom normalen Browser,
und Windows kann genau diesen Ton abgreifen (WASAPI-„Process Loopback“, ab Windows 10 2004 / 11).
Andere Tabs, Spiele und Discord landen so nicht im Mikrofon.

Du hörst die Musik ganz normal über dein Standardgerät. Ist der Schalter an, spielt die Bridge eine
Kopie zusätzlich auf den Mikrofon-Eingang (dasselbe Gerät wie beim Soundboard, Voicemod
„Dummy Output“). Die anderen hören sie dann über dein Mikro.
"""
from __future__ import annotations

import collections
import ctypes
import logging
import os
import subprocess
import sys
import threading
import time
import uuid

log = logging.getLogger("companion.music")

SR = 48000
CH = 2
YTM_URL = "https://music.youtube.com/"
BROWSERS = ("msedge.exe", "chrome.exe", "brave.exe", "firefox.exe", "opera.exe", "vivaldi.exe")
MAX_LAG_S = 0.30          # mehr Rückstand als das wird verworfen (Takt von Quelle und Ziel driftet)


def profile_dir() -> str:
    base = os.environ.get("LOCALAPPDATA") or os.path.expanduser("~")
    return os.path.join(base, "DeskCompanion", "YouTubeMusic")


def _norm(p: str) -> str:
    return os.path.normcase(os.path.normpath(p)).rstrip("\\/")


def is_app_cmdline(cmdline: list[str] | None, profile: str) -> bool:
    """Gehört der Prozess zum eigenen YouTube-Music-Profil (``--user-data-dir=<profil>``)?"""
    want = _norm(profile)
    for a in cmdline or []:
        if a.lower().startswith("--user-data-dir="):
            return _norm(a.split("=", 1)[1].strip('"')) == want
    return False


def find_target(source: str, procs: list[dict], profile: str) -> int | None:
    """PID des obersten Prozesses, dessen Ton abgegriffen wird.

    ``procs``: [{"pid", "ppid", "name", "cmdline"}]. ``source`` ``app`` = eigenes YouTube-Music-Fenster,
    ``browser`` = der normale Browser (alle Tabs). Oberster Prozess = sein Elternteil gehört nicht dazu;
    der Tonprozess des Browsers ist ein Kind davon und wird über den Prozessbaum mit erfasst.
    """
    by_pid = {p["pid"]: p for p in procs}

    def member(p: dict) -> bool:
        if (p.get("name") or "").lower() not in BROWSERS:
            return False
        app = is_app_cmdline(p.get("cmdline"), profile)
        return app if source == "app" else not app

    roots = [p for p in procs if member(p) and not (by_pid.get(p.get("ppid")) and member(by_pid[p["ppid"]]))]
    if not roots:
        return None
    if source == "browser":     # der Browser, den es am häufigsten gibt (Edge mit vielen Prozessen)
        names = collections.Counter((p.get("name") or "").lower() for p in procs if member(p))
        roots.sort(key=lambda p: -names[(p.get("name") or "").lower()])
    return roots[0]["pid"]


def browser_exe() -> str:
    """Edge (bei Windows dabei), sonst Chrome."""
    cands = []
    for env in ("ProgramFiles(x86)", "ProgramFiles", "LOCALAPPDATA"):
        base = os.environ.get(env)
        if base:
            cands.append(os.path.join(base, "Microsoft", "Edge", "Application", "msedge.exe"))
            cands.append(os.path.join(base, "Google", "Chrome", "Application", "chrome.exe"))
    for c in cands:
        if os.path.isfile(c):
            return c
    return ""


# ============================================================== WASAPI Process Loopback (ctypes)
if sys.platform == "win32":
    from ctypes import POINTER, byref, c_int, c_long, c_longlong, c_uint16, c_uint32, c_ulong, c_void_p

    class _GUID(ctypes.Structure):
        _fields_ = [("d1", c_uint32), ("d2", c_uint16), ("d3", c_uint16), ("d4", ctypes.c_ubyte * 8)]

    def _guid(s: str) -> _GUID:
        g = _GUID()
        ctypes.memmove(byref(g), uuid.UUID(s).bytes_le, 16)
        return g

    IID_IUnknown = _guid("00000000-0000-0000-C000-000000000046")
    IID_IAgileObject = _guid("94EA2B94-E9CC-49E0-C0FF-EE64CA8F5B90")
    IID_Completion = _guid("41D949AB-9862-444A-80F6-C261334DA5EB")
    IID_IAudioClient = _guid("1CB9AD4C-DBFA-4C32-B178-C2F568A703B2")
    IID_IAudioCaptureClient = _guid("C8ADBD64-E71E-48A0-A4DE-185C395CD317")

    class _WAVEFORMATEX(ctypes.Structure):
        _pack_ = 1
        _fields_ = [("wFormatTag", c_uint16), ("nChannels", c_uint16), ("nSamplesPerSec", c_uint32),
                    ("nAvgBytesPerSec", c_uint32), ("nBlockAlign", c_uint16), ("wBitsPerSample", c_uint16),
                    ("cbSize", c_uint16)]

    class _ACTIVATION_PARAMS(ctypes.Structure):      # AUDIOCLIENT_ACTIVATION_PARAMS (Process Loopback)
        _fields_ = [("ActivationType", c_int), ("TargetProcessId", c_uint32), ("ProcessLoopbackMode", c_int)]

    class _BLOB(ctypes.Structure):
        _fields_ = [("cbSize", c_ulong), ("pBlobData", c_void_p)]

    class _PROPVARIANT(ctypes.Structure):
        _fields_ = [("vt", c_uint16), ("r1", c_uint16), ("r2", c_uint16), ("r3", c_uint16), ("blob", _BLOB)]

    _QI = ctypes.WINFUNCTYPE(c_long, c_void_p, POINTER(_GUID), POINTER(c_void_p))
    _REF = ctypes.WINFUNCTYPE(c_ulong, c_void_p)
    _DONE = ctypes.WINFUNCTYPE(c_long, c_void_p, c_void_p)

    class _HandlerVtbl(ctypes.Structure):
        _fields_ = [("QueryInterface", _QI), ("AddRef", _REF), ("Release", _REF), ("ActivateCompleted", _DONE)]

    class _Handler(ctypes.Structure):
        _fields_ = [("lpVtbl", POINTER(_HandlerVtbl))]

    _k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    _k32.CreateEventW.restype = c_void_p
    _k32.CreateEventW.argtypes = [c_void_p, c_int, c_int, c_void_p]
    _k32.WaitForSingleObject.restype = c_uint32
    _k32.WaitForSingleObject.argtypes = [c_void_p, c_uint32]
    _k32.CloseHandle.argtypes = [c_void_p]

    E_NOINTERFACE = -2147467262
    VT_BLOB = 65
    LOOPBACK = 0x00020000
    EVENTCALLBACK = 0x00040000
    AUTOCONVERTPCM = 0x80000000
    SRC_DEFAULT_QUALITY = 0x08000000
    BUFFER_SILENT = 0x2

    def _vcall(obj, idx: int, *args, argtypes=(), restype=ctypes.HRESULT):
        vtbl = ctypes.cast(c_void_p(obj), POINTER(c_void_p))[0]
        fn = ctypes.cast(c_void_p(vtbl), POINTER(c_void_p))[idx]
        return ctypes.WINFUNCTYPE(restype, c_void_p, *argtypes)(fn)(obj, *args)

    def _release(obj) -> None:
        if obj:
            _vcall(obj, 2, restype=c_ulong)

    class _Completion:
        """Minimales COM-Objekt für IActivateAudioInterfaceCompletionHandler (agil, lebt in Python)."""

        def __init__(self):
            self.done = threading.Event()
            ok = (bytes(IID_IUnknown), bytes(IID_Completion), bytes(IID_IAgileObject))

            def qi(this, riid, ppv):
                if bytes(riid.contents) in ok:
                    ppv[0] = this
                    return 0
                ppv[0] = None
                return E_NOINTERFACE

            def ref(_this):
                return 1

            def completed(_this, _op):
                self.done.set()
                return 0

            self._fns = (_QI(qi), _REF(ref), _REF(ref), _DONE(completed))
            self._vtbl = _HandlerVtbl(*self._fns)
            self.obj = _Handler(ctypes.pointer(self._vtbl))

    class ProcessCapture:
        """Nimmt den Ton eines Prozesses samt Kindprozessen auf (48 kHz, Stereo, int16)."""

        def __init__(self, pid: int):
            self.pid = pid
            self.client = None
            self.capture = None
            self.event = None
            self._open()

        def _open(self) -> None:
            ctypes.windll.ole32.CoInitializeEx(None, 0)       # COINIT_MULTITHREADED (schadet nicht, wenn schon an)
            act = ctypes.WinDLL("Mmdevapi").ActivateAudioInterfaceAsync
            act.argtypes = [ctypes.c_wchar_p, POINTER(_GUID), POINTER(_PROPVARIANT), c_void_p, POINTER(c_void_p)]
            act.restype = ctypes.HRESULT
            params = _ACTIVATION_PARAMS(1, self.pid, 0)   # PROCESS_LOOPBACK, INCLUDE_TARGET_PROCESS_TREE
            pv = _PROPVARIANT()
            pv.vt = VT_BLOB
            pv.blob.cbSize = ctypes.sizeof(params)
            pv.blob.pBlobData = ctypes.cast(ctypes.pointer(params), c_void_p)
            comp = _Completion()
            op = c_void_p()
            act("VAD\\Process_Loopback", byref(IID_IAudioClient), byref(pv), ctypes.addressof(comp.obj), byref(op))
            try:
                if not comp.done.wait(5.0):
                    raise OSError("Windows hat die Tonaufnahme nicht freigegeben (Zeitüberschreitung)")
                hr, unk = c_long(), c_void_p()
                _vcall(op.value, 3, byref(hr), byref(unk), argtypes=(POINTER(c_long), POINTER(c_void_p)))
            finally:
                _release(op.value)
            if hr.value < 0 or not unk.value:
                raise OSError(f"Tonaufnahme für Prozess {self.pid} abgelehnt (0x{hr.value & 0xFFFFFFFF:08X})")
            client = c_void_p()
            try:
                _vcall(unk.value, 0, byref(IID_IAudioClient), byref(client), argtypes=(POINTER(_GUID), POINTER(c_void_p)))
            finally:
                _release(unk.value)
            self.client = client.value
            fmt = _WAVEFORMATEX(1, CH, SR, SR * CH * 2, CH * 2, 16, 0)
            _vcall(self.client, 3, 0, LOOPBACK | EVENTCALLBACK | AUTOCONVERTPCM | SRC_DEFAULT_QUALITY,
                   2_000_000, 0, byref(fmt), None,
                   argtypes=(c_int, c_uint32, c_longlong, c_longlong, POINTER(_WAVEFORMATEX), c_void_p))
            cap = c_void_p()
            _vcall(self.client, 14, byref(IID_IAudioCaptureClient), byref(cap), argtypes=(POINTER(_GUID), POINTER(c_void_p)))
            self.capture = cap.value
            self.event = _k32.CreateEventW(None, 0, 0, None)
            _vcall(self.client, 13, self.event, argtypes=(c_void_p,))
            _vcall(self.client, 10)                                        # Start

        def read(self, timeout_ms: int = 100) -> list[bytes]:
            """Alle bereitliegenden Pakete (int16-Stereo als Bytes); leer, wenn das Programm still ist."""
            _k32.WaitForSingleObject(self.event, timeout_ms)
            out = []
            while True:
                n = c_uint32()
                _vcall(self.capture, 5, byref(n), argtypes=(POINTER(c_uint32),))
                if n.value == 0:
                    return out
                data, frames, flags = c_void_p(), c_uint32(), c_uint32()
                _vcall(self.capture, 3, byref(data), byref(frames), byref(flags), None, None,
                       argtypes=(POINTER(c_void_p), POINTER(c_uint32), POINTER(c_uint32), c_void_p, c_void_p))
                size = frames.value * CH * 2
                if flags.value & BUFFER_SILENT or not data.value:
                    out.append(bytes(size))
                else:
                    out.append(ctypes.string_at(data.value, size))
                _vcall(self.capture, 4, frames.value, argtypes=(c_uint32,))

        def close(self) -> None:
            try:
                if self.client:
                    _vcall(self.client, 11)                                # Stop
            except OSError:
                pass
            _release(self.capture)
            _release(self.client)
            self.capture = self.client = None
            if self.event:
                _k32.CloseHandle(self.event)
                self.event = None


# ============================================================== Schalter
class MusicMic:
    """Ein/Aus für „Musik ins Mikro“ (Stream-Dock-Taste). Startet beim Einschalten das YouTube-Music-Fenster."""

    def __init__(self, config, soundboard):
        self.config = config
        self.board = soundboard
        self.on = False
        self.pid: int | None = None
        self.error = ""
        self.level = 0.0
        self._stop = threading.Event()
        self._thread: threading.Thread | None = None
        self._lock = threading.Lock()

    # ----------------------------------------------------------- Einstellungen
    def _cfg(self) -> dict:
        return self.config.section("clips")

    def _source(self) -> str:
        return "browser" if self._cfg().get("music_source") == "browser" else "app"

    def _volume(self) -> float:
        try:
            return max(0.0, min(1.0, float(self._cfg().get("music_volume", 60)) / 100))
        except (TypeError, ValueError):
            return 0.6

    # ----------------------------------------------------------- Prozesse
    def _procs(self) -> list[dict]:
        import psutil
        out = []
        for p in psutil.process_iter(["pid", "ppid", "name", "cmdline"]):
            info = p.info
            if (info.get("name") or "").lower() in BROWSERS:
                out.append(info)
        return out

    def _find(self) -> int | None:
        try:
            return find_target(self._source(), self._procs(), profile_dir())
        except Exception as exc:  # noqa: BLE001
            log.debug("Prozesssuche: %s", exc)
            return None

    def app_running(self) -> bool:
        return self._find() is not None

    def open_app(self) -> dict:
        """YouTube Music als eigenes Fenster starten (eigenes Profil, damit nur sein Ton abgegriffen wird)."""
        if self._source() == "app" and self.app_running():
            return {"ok": True, "started": False}
        exe = browser_exe()
        if not exe:
            return {"ok": False, "error": "Edge/Chrome nicht gefunden"}
        os.makedirs(profile_dir(), exist_ok=True)
        flags = 0
        if sys.platform == "win32":
            flags = subprocess.DETACHED_PROCESS | subprocess.CREATE_NEW_PROCESS_GROUP
        subprocess.Popen([exe, f"--user-data-dir={profile_dir()}", f"--app={YTM_URL}",
                          "--no-first-run", "--no-default-browser-check"],
                         close_fds=True, creationflags=flags,
                         stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        log.info("YouTube-Music-Fenster gestartet (%s)", exe)
        return {"ok": True, "started": True}

    # ----------------------------------------------------------- Schalten
    def set(self, on: bool) -> dict:
        with self._lock:
            if on == self.on:
                return self.status()
            if on:
                if sys.platform != "win32":
                    self.error = "nur unter Windows"
                    return self.status()
                if not self.board.mic_inject_device():
                    self.error = "Mikrofon-Eingang (Voicemod) nicht gefunden"
                    return self.status()
                self.error = ""
                if self._source() == "app" and not self.app_running():
                    try:
                        self.open_app()
                    except OSError as exc:
                        self.error = f"Start fehlgeschlagen: {exc}"
                self.on = True
                self._stop = threading.Event()
                self._thread = threading.Thread(target=self._run, args=(self._stop,), name="music-mic", daemon=True)
                self._thread.start()
                log.info("Musik ins Mikro: an")
            else:
                self.on = False
                self._stop.set()
                self.error = ""
                self.pid = None
                self.level = 0.0
                log.info("Musik ins Mikro: aus")
            return self.status()

    def toggle(self) -> dict:
        return self.set(not self.on)

    def stop(self) -> None:
        self.set(False)

    def status(self) -> dict:
        return {"on": self.on, "source": self._source(), "active": self.on and self.pid is not None,
                "level": round(self.level, 2), "error": self.error}

    # ----------------------------------------------------------- Arbeit
    def _run(self, stop: threading.Event) -> None:
        from .clips import _com_init
        _com_init()
        while not stop.is_set():
            pid = self._find()
            if pid is None:
                self.pid = None
                self.error = "YouTube Music ist nicht offen" if self._source() == "app" else "Browser läuft nicht"
                stop.wait(2.0)
                continue
            try:
                self._pump(pid, stop)
            except Exception as exc:  # noqa: BLE001
                self.error = str(exc)
                log.warning("Musik ins Mikro: %s – neuer Versuch in 3 s", exc)
                stop.wait(3.0)
            finally:
                self.pid = None
                self.level = 0.0

    def _pump(self, pid: int, stop: threading.Event) -> None:
        """Ton von ``pid`` holen und auf den Mikrofon-Eingang spielen, bis aus oder Prozess weg."""
        import numpy as np
        import psutil
        import soundcard as sc

        device = self.board.mic_inject_device()
        spk = next((s for s in sc.all_speakers() if s.name == device), None)
        if spk is None:
            raise RuntimeError("Mikrofon-Eingang (Voicemod) nicht gefunden")
        cap = ProcessCapture(pid)
        queue: collections.deque = collections.deque()
        queued = [0]
        qlock = threading.Lock()
        done = threading.Event()

        def play() -> None:
            from .clips import _com_init as init
            init()
            try:
                with spk.player(samplerate=SR, channels=CH, blocksize=SR // 10) as pl:
                    while not done.is_set():
                        with qlock:
                            chunk = queue.popleft() if queue else None
                            if chunk is not None:
                                queued[0] -= len(chunk)
                        if chunk is None:
                            time.sleep(0.005)
                            continue
                        pl.play(chunk)
            except Exception as exc:  # noqa: BLE001
                self.error = f"Abspielen: {exc}"
                log.warning("Musik ins Mikro, Abspielen: %s", exc)
                done.set()

        player = threading.Thread(target=play, name="music-mic-play", daemon=True)
        player.start()
        self.pid = pid
        self.error = ""
        log.info("Musik ins Mikro: greife Ton von Prozess %d ab", pid)
        last_check = time.monotonic()
        try:
            while not stop.is_set() and not done.is_set():
                vol = self._volume()
                for raw in cap.read(100):
                    a = np.frombuffer(raw, dtype=np.int16).reshape(-1, CH).astype(np.float32) * (vol / 32768.0)
                    self.level = float(np.abs(a).max()) if len(a) else 0.0
                    with qlock:
                        queue.append(a)
                        queued[0] += len(a)
                        while queued[0] > SR * MAX_LAG_S and len(queue) > 1:
                            queued[0] -= len(queue.popleft())
                now = time.monotonic()
                if now - last_check > 2.0:
                    last_check = now
                    if not psutil.pid_exists(pid) or self._find() != pid:
                        log.info("Musik ins Mikro: Prozess %d beendet", pid)
                        return
        finally:
            done.set()
            cap.close()
            player.join(timeout=2.0)
