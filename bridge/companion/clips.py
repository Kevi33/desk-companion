"""Sound-Clips: die letzten Sekunden PC-Ton festhalten, am Handy zuschneiden, als MP3 aufs Stream Deck.

Ablauf
------
1. ``ClipManager`` nimmt ständig den Ton der Ausgabegeräte auf (WASAPI-Loopback über ``soundcard``),
   nur in einen Ringpuffer im Speicher (Standard 20 s). Nichts wird gespeichert, solange niemand
   „Aufnehmen“ drückt.
2. ``capture()`` (Stream-Deck-Taste oder Web-UI) friert die letzten Sekunden als Clip ein. Das Handy bekommt
   Wellenform + Länge (``view()``, über eine eigene Revision wie das Wetter) und öffnet den Schnitt-Editor.
3. Am Handy: Anfang/Ende ziehen, Stücke herausschneiden, „Nur Stimme“. ``preview(edit)`` spielt den
   Ausschnitt am PC (Headset) ab, ``save(edit)`` schreibt eine MP3 in den Sound-Ordner.
4. ``Soundboard`` verwaltet die gespeicherten Sounds. Das Stream-Dock-Plugin holt sich neue Sounds für
   freie Plätze (``claim``) und lässt sie per Tastendruck abspielen (``play``).

Ein „edit“ ist ``{"start": ms, "end": ms, "cuts": [[a, b], …], "voice": bool}`` (Zeiten im Clip).
"""
from __future__ import annotations

import importlib.util
import json
import logging
import os
import re
import subprocess
import sys
import tempfile
import threading
import time
import uuid
import warnings
from typing import Any

from . import clip_ai

log = logging.getLogger("companion.clips")
SUGGEST_TTL_S = 180    # Auswahl am Handy nach 3 min ohne Antwort schließen (Sound behält „Sound N“ + Welle)

SR = 48000
CH = 2
PEAKS = 400            # Balken der Wellenform am Handy
ICON_PEAKS = 36        # Balken im Tastenbild am Stream Deck
FADE_MS = 6            # weiche Kanten an Anfang/Ende und an Schnitten (gegen Knackser)

try:   # optional: ohne diese Pakete läuft die Bridge weiter, nur ohne Clips
    import numpy as np
    import soundcard as sc
    from soundcard import SoundcardRuntimeWarning
    warnings.filterwarnings("ignore", category=SoundcardRuntimeWarning)
    HAVE_AUDIO = True
except Exception as _exc:  # noqa: BLE001
    np = None   # type: ignore[assignment]
    sc = None   # type: ignore[assignment]
    HAVE_AUDIO = False
    _IMPORT_ERROR = repr(_exc)


BRIDGE_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VOICE_IDLE_S = 600     # KI-Prozess nach 10 min ohne Nutzung beenden (gibt ~1 GB RAM frei)
NO_WINDOW = 0x08000000 if sys.platform == "win32" else 0


# Geräte für die Einstellungsseite (vom Clip-Supervisor alle 10 s aufgefrischt – soundcard braucht COM,
# das haben die HTTP-/adb-Threads nicht)
DEVICES: dict[str, list[str]] = {"mics": [], "speakers": [], "default_mic": [], "default_speaker": []}


def voice_available() -> bool:
    """KI-Stimme braucht PyTorch + Demucs (optional, groß: pip install torch demucs)."""
    return importlib.util.find_spec("torch") is not None and importlib.util.find_spec("demucs") is not None


class _VoiceWorker:
    """Dauerhafter Hintergrundprozess (companion.voice_isolate --serve): Modell bleibt geladen."""

    def __init__(self):
        self.proc: subprocess.Popen | None = None
        self.lock = threading.Lock()
        self.last_used = 0.0

    def _ensure(self) -> None:
        if self.proc is not None and self.proc.poll() is None:
            return
        env = dict(os.environ, PYTHONIOENCODING="utf-8", PYTHONUNBUFFERED="1")
        self.proc = subprocess.Popen(
            [sys.executable, "-m", "companion.voice_isolate", "--serve"], cwd=BRIDGE_DIR, env=env,
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
            text=True, encoding="utf-8", creationflags=NO_WINDOW)
        while True:   # bis das Modell geladen ist
            line = self.proc.stdout.readline()
            if not line:
                raise RuntimeError("KI-Prozess beendet sich beim Start")
            if line.strip() == "ready":
                log.info("KI-Stimme: Modell geladen")
                return

    def run(self, audio):
        with self.lock:
            self._ensure()
            self.last_used = time.time()
            d = tempfile.mkdtemp(prefix="dc-voice-")
            src, dst = os.path.join(d, "in.npy"), os.path.join(d, "out.npy")
            try:
                np.save(src, audio)
                self.proc.stdin.write(f"{src}|{dst}\n")
                self.proc.stdin.flush()
                while True:
                    line = self.proc.stdout.readline()
                    if not line:
                        raise RuntimeError("KI-Prozess abgebrochen")
                    line = line.strip()
                    if line == "ok":
                        return np.load(dst)
                    if line.startswith("err"):
                        raise RuntimeError(line[4:])
            finally:
                self.last_used = time.time()
                for f in (src, dst):
                    try:
                        os.remove(f)
                    except OSError:
                        pass
                try:
                    os.rmdir(d)
                except OSError:
                    pass

    def prewarm(self) -> None:
        """Modell schon laden (im Hintergrund), z. B. sobald ein Clip aufgenommen wurde."""
        def run():
            try:
                with self.lock:
                    self._ensure()
                    self.last_used = time.time()
            except Exception as exc:  # noqa: BLE001
                log.warning("KI-Stimme vorladen: %s", exc)
        threading.Thread(target=run, name="clip-voice-warm", daemon=True).start()

    def stop_if_idle(self, force: bool = False) -> None:
        p = self.proc
        if p is None or p.poll() is not None:
            return
        if force or (not self.lock.locked() and time.time() - self.last_used > VOICE_IDLE_S):
            try:
                p.stdin.close()
                p.wait(timeout=5)
            except Exception:  # noqa: BLE001
                p.kill()
            self.proc = None
            log.info("KI-Stimme: Prozess beendet (Leerlauf)")


def _com_init() -> None:
    """soundcard nutzt COM; jeder Thread braucht seine eigene Initialisierung."""
    try:
        import ctypes
        ctypes.windll.ole32.CoInitializeEx(None, 0)   # COINIT_MULTITHREADED
    except Exception:  # noqa: BLE001
        pass


# ============================================================== Ringpuffer
class _Ring:
    def __init__(self, seconds: float):
        self.cap = int(SR * seconds)
        self.buf = np.zeros((self.cap, CH), dtype=np.float32)
        self.pos = 0
        self.filled = 0
        self.lock = threading.Lock()

    def write(self, data) -> None:
        n = len(data)
        if n <= 0:
            return
        if n >= self.cap:
            data = data[-self.cap:]
            n = self.cap
        with self.lock:
            end = self.pos + n
            if end <= self.cap:
                self.buf[self.pos:end] = data
            else:
                k = self.cap - self.pos
                self.buf[self.pos:] = data[:k]
                self.buf[:n - k] = data[k:]
            self.pos = end % self.cap
            self.filled = min(self.cap, self.filled + n)

    def last(self, n: int):
        with self.lock:
            n = min(n, self.filled)
            out = np.zeros((n, CH), dtype=np.float32)
            if n == 0:
                return out
            start = (self.pos - n) % self.cap
            if start + n <= self.cap:
                out[:] = self.buf[start:start + n]
            else:
                k = self.cap - start
                out[:k] = self.buf[start:]
                out[k:] = self.buf[:n - k]
            return out


# ============================================================== Hilfen
def _peaks(audio, n: int) -> list[int]:
    """Wellenform als n Werte 0..100 (lauteste Stelle = 100, leise Clips nicht künstlich aufgeblasen)."""
    if audio is None or len(audio) == 0:
        return [0] * n
    mono = np.abs(audio).max(axis=1)
    edges = np.linspace(0, len(mono), n + 1).astype(int)
    vals = np.array([mono[a:b].max() if b > a else 0.0 for a, b in zip(edges[:-1], edges[1:])])
    top = max(float(vals.max()), 0.05)
    return [int(round(min(1.0, v / top) * 100)) for v in vals]


def _segments(edit: dict, dur_ms: int) -> list[tuple[int, int]]:
    """Behaltene Stücke (ms) aus Anfang/Ende minus Schnitte."""
    start = max(0, min(dur_ms, int(edit.get("start", 0) or 0)))
    end = max(start, min(dur_ms, int(edit.get("end", dur_ms) or dur_ms)))
    cuts = []
    for c in edit.get("cuts") or []:
        try:
            a, b = sorted((int(c[0]), int(c[1])))
        except (TypeError, ValueError, IndexError):
            continue
        a, b = max(start, a), min(end, b)
        if b - a >= 10:
            cuts.append((a, b))
    cuts.sort()
    segs, cur = [], start
    for a, b in cuts:
        if a > cur:
            segs.append((cur, a))
        cur = max(cur, b)
    if end > cur:
        segs.append((cur, end))
    return [(a, b) for a, b in segs if b - a >= 10]


def _render(audio, edit: dict) -> tuple[Any, list[tuple[int, int]]]:
    dur_ms = int(len(audio) * 1000 / SR)
    segs = _segments(edit, dur_ms)
    fade = int(SR * FADE_MS / 1000)
    parts = []
    for a, b in segs:
        p = audio[a * SR // 1000:b * SR // 1000].copy()
        if len(p) > 2 * fade:
            ramp = np.linspace(0.0, 1.0, fade, dtype=np.float32)[:, None]
            p[:fade] *= ramp
            p[-fade:] *= ramp[::-1]
        parts.append(p)
    out = np.concatenate(parts) if parts else np.zeros((0, CH), dtype=np.float32)
    return out, segs


def _mp3(audio, kbps: int = 192) -> bytes:
    import lameenc
    enc = lameenc.Encoder()
    enc.set_bit_rate(kbps)
    enc.set_in_sample_rate(SR)
    enc.set_channels(CH)
    enc.set_quality(2)
    pcm = (np.clip(audio, -1.0, 1.0) * 32767).astype("<i2").tobytes()
    return bytes(enc.encode(pcm) + enc.flush())


class _Player:
    """Spielt ein Array auf einem Ausgabegerät ab, stoppbar, mit Position (Thread)."""

    def __init__(self, audio, device: str, volume: float, on_done=None):
        self.audio = audio
        self.device = device
        self.volume = volume
        self.on_done = on_done
        self.stop_ev = threading.Event()
        self.pos = 0            # Samples
        self.thread = threading.Thread(target=self._run, name="clip-play", daemon=True)
        self.thread.start()

    def _speaker(self):
        if self.device:
            for s in sc.all_speakers():
                if s.name == self.device:
                    return s
        return sc.default_speaker()

    def _run(self) -> None:
        _com_init()
        try:
            spk = self._speaker()
            block = SR // 20
            # 100 ms Puffer: mit 21 ms gab es unter CPU-Last Aussetzer (Knackser)
            with spk.player(samplerate=SR, channels=CH, blocksize=SR // 10) as pl:
                data = self.audio * self.volume
                while self.pos < len(data) and not self.stop_ev.is_set():
                    pl.play(data[self.pos:self.pos + block])
                    self.pos += block
        except Exception as exc:  # noqa: BLE001
            log.warning("Abspielen fehlgeschlagen: %s", exc)
        finally:
            self.pos = len(self.audio)
            if self.on_done:
                try:
                    self.on_done(self)
                except Exception:  # noqa: BLE001
                    pass

    def stop(self) -> None:
        self.stop_ev.set()

    @property
    def done(self) -> bool:
        return not self.thread.is_alive()


# ============================================================== Soundboard
class Soundboard:
    """Gespeicherte Sounds (MP3 + Index ``sounds.json`` im Sound-Ordner) und ihre Stream-Deck-Plätze."""

    def __init__(self, config):
        self.config = config
        self._lock = threading.Lock()
        self._sounds: list[dict] = []
        self._players: list[_Player] = []
        self._playing_id: str | None = None
        self.rev = 0
        self._load()

    # ------------------------------------------------------------ Ablage
    @property
    def dir(self) -> str:
        d = (self.config.section("clips").get("dir") or "").strip()
        if not d:
            d = os.path.join(os.path.expanduser("~"), "Music", "Desk Companion Sounds")
        return d

    def _index_path(self) -> str:
        return os.path.join(self.dir, "sounds.json")

    def _load(self) -> None:
        try:
            with open(self._index_path(), encoding="utf-8") as fh:
                data = json.load(fh)
            self._sounds = [s for s in data.get("sounds", []) if isinstance(s, dict) and s.get("id")]
        except FileNotFoundError:
            self._sounds = []
        except (OSError, ValueError) as exc:
            log.warning("Sound-Index nicht lesbar: %s", exc)
            self._sounds = []

    def _save(self) -> None:
        os.makedirs(self.dir, exist_ok=True)
        tmp = self._index_path() + ".tmp"
        with open(tmp, "w", encoding="utf-8") as fh:
            json.dump({"sounds": self._sounds}, fh, ensure_ascii=False, indent=1)
        os.replace(tmp, self._index_path())
        self.rev += 1

    def _next_name(self) -> str:
        nums = [int(m.group(1)) for s in self._sounds if (m := re.match(r"Sound (\d+)$", s.get("name", "")))]
        return f"Sound {max(nums, default=0) + 1}"

    def add(self, audio) -> dict:
        with self._lock:
            name = self._next_name()
            sid = uuid.uuid4().hex[:12]
            fname = re.sub(r"[^\w\- ]", "_", name) + f" ({sid[:4]}).mp3"
            os.makedirs(self.dir, exist_ok=True)
            with open(os.path.join(self.dir, fname), "wb") as fh:
                fh.write(_mp3(audio))
            entry = {
                "id": sid, "name": name, "file": fname,
                "dur_ms": int(len(audio) * 1000 / SR), "created": int(time.time()),
                "peaks": _peaks(audio, ICON_PEAKS), "slot": None,
            }
            self._sounds.append(entry)
            self._save()
            log.info("Sound gespeichert: %s (%s, %.1f s)", name, fname, entry["dur_ms"] / 1000)
            return dict(entry)

    def set_meta(self, sid: str, name: str | None = None, icon: str | None = None, text: str | None = None) -> bool:
        """Titel, Bild (Emoji; "" = Wellenform) und Transkript eines Sounds setzen (None = unverändert)."""
        with self._lock:
            for s in self._sounds:
                if s["id"] == sid:
                    if name is not None and name.strip():
                        s["name"] = name.strip()[:40]
                    if icon is not None:
                        s["icon"] = icon or None
                    if text is not None:
                        s["text"] = text[:500]
                    self._save()
                    return True
        return False

    def get(self, sid: str) -> dict | None:
        with self._lock:
            return next((dict(s) for s in self._sounds if s["id"] == sid), None)

    def list(self) -> list[dict]:
        with self._lock:
            # ohne Transkript: die Liste geht an Web-UI und Plugin, der Text bleibt in sounds.json
            out = [{k: v for k, v in s.items() if k != "text"} for s in self._sounds]
        playing = self._is_playing()
        for s in out:
            s["playing"] = playing and s["id"] == self._playing_id
        return out

    def claim(self, slot: str) -> dict | None:
        """Ältesten Sound ohne Platz diesem Stream-Deck-Platz geben."""
        with self._lock:
            for s in self._sounds:
                if not s.get("slot"):
                    s["slot"] = str(slot)[:80]
                    self._save()
                    log.info("%s → Stream-Deck-Platz", s["name"])
                    return dict(s)
        return None

    def release(self, sid: str) -> bool:
        with self._lock:
            for s in self._sounds:
                if s["id"] == sid:
                    s["slot"] = None
                    self._save()
                    return True
        return False

    def rename(self, sid: str, name: str) -> bool:
        name = str(name).strip()[:40]
        if not name:
            return False
        with self._lock:
            for s in self._sounds:
                if s["id"] == sid:
                    s["name"] = name
                    self._save()
                    return True
        return False

    def delete(self, sid: str) -> bool:
        """Sound entfernen: die MP3 wandert in den Unterordner „Papierkorb“ (nicht endgültig gelöscht)."""
        with self._lock:
            for i, s in enumerate(self._sounds):
                if s["id"] == sid:
                    if self._playing_id == sid:
                        for p in self._players:
                            p.stop()
                    try:
                        trash = os.path.join(self.dir, "Papierkorb")
                        os.makedirs(trash, exist_ok=True)
                        os.replace(os.path.join(self.dir, s["file"]), os.path.join(trash, s["file"]))
                    except OSError:
                        pass
                    del self._sounds[i]
                    self._save()
                    return True
        return False

    # ----------------------------------------------------------- Abspielen
    def play(self, sid: str) -> dict:
        """Abspielen; dieselbe Taste während des Abspielens stoppt."""
        if not HAVE_AUDIO:
            return {"ok": False, "error": "Audio-Pakete fehlen"}
        s = self.get(sid)
        if s is None:
            return {"ok": False, "error": "Sound unbekannt"}
        if self._is_playing():
            for p in self._players:
                p.stop()
            if self._playing_id == sid:
                self._playing_id = None
                return {"ok": True, "playing": False}
        try:
            audio = _load_mp3(os.path.join(self.dir, s["file"]))
        except Exception as exc:  # noqa: BLE001
            log.warning("Sound %s nicht lesbar: %s", s["file"], exc)
            return {"ok": False, "error": "Datei nicht lesbar"}
        c = self.config.section("clips")
        vol = max(0.0, min(1.0, c.get("volume", 100) / 100))
        self._playing_id = sid
        self._players = [_Player(audio, c.get("output", ""), vol)]       # zum Mithören (Headset)
        inject = self.mic_inject_device()
        monitor = c.get("output") or (DEVICES["default_speaker"] or [""])[0]
        if inject and inject != monitor:
            self._players.append(_Player(audio, inject, vol))            # ins Mikrofon (Voicemod)
        return {"ok": True, "playing": True, "mic": bool(inject)}

    def _is_playing(self) -> bool:
        return any(not p.done for p in self._players)

    def mic_inject_device(self) -> str:
        """Ausgabegerät, das im Mikrofon landet (Voicemod „Dummy Output“); "" = aus/nicht gefunden."""
        c = self.config.section("clips")
        if not c.get("to_mic", True):
            return ""
        want = (c.get("mic_inject") or "").strip()
        names = DEVICES.get("speakers") or []
        if want:
            return want if want in names else ""
        return next((n for n in names if "voicemod" in n.lower()), "")


def _load_mp3(path: str):
    """MP3 → float32-Array (Stereo, 48 kHz). Unsere eigenen Dateien; Fremd-MP3 über miniaudio, falls vorhanden."""
    try:
        import miniaudio
        dec = miniaudio.decode_file(path, output_format=miniaudio.SampleFormat.FLOAT32, nchannels=CH, sample_rate=SR)
        return np.frombuffer(dec.samples, dtype=np.float32).reshape(-1, CH).copy()
    except ImportError:
        pass
    raise RuntimeError("MP3-Dekoder fehlt (pip install miniaudio)")


# ============================================================== Clips
class ClipManager:
    def __init__(self, config, soundboard: Soundboard):
        self.config = config
        self.board = soundboard
        self.rev = 0
        self._lock = threading.Lock()
        self._rings: dict[str, _Ring] = {}
        self._threads: list[threading.Thread] = []
        self._stop = threading.Event()
        self._gen = 0
        self._sources: list[str] = []
        self._clip: dict | None = None        # {"id", "audio", "voice", "voice_state", "created"}
        self._preview: _Player | None = None
        self._preview_segs: list[tuple[int, int]] = []
        self.last_error = "" if HAVE_AUDIO else f"Audio-Pakete fehlen: {_IMPORT_ERROR}"
        self.on_capture = None    # Callback (z. B. Ton am Handy, Seite öffnen)
        self.voice_ok = HAVE_AUDIO and voice_available()
        self._voice = _VoiceWorker() if self.voice_ok else None
        # Titel-/Bildvorschläge nach dem Speichern (clip_ai): Zustand fürs Handy mit eigener Revision
        self.sg_rev = 0
        self._sg: dict | None = None
        self._transcriber = clip_ai.Transcriber() if (HAVE_AUDIO and clip_ai.HAVE_WHISPER) else None

    # ---------------------------------------------------------- Aufnahme
    def _cfg(self) -> dict:
        return self.config.section("clips")

    def _resolve_sources(self) -> list[str]:
        wanted = [s for s in (self._cfg().get("sources") or []) if isinstance(s, str) and s.strip()]
        names = [s.name for s in sc.all_speakers()]
        if wanted:
            return [n for n in wanted if n in names]
        # automatisch: Standardgerät plus „Geschwister“ (z. B. A50 Game + A50 Voice)
        default = sc.default_speaker().name
        out = [default]
        m = re.search(r"\(([^ )]+)", default)
        if m:
            token = m.group(1)
            out += [n for n in names if n != default and re.search(r"\(" + re.escape(token) + r"[ )]", n)]
        return out

    def start(self) -> None:
        if not HAVE_AUDIO:
            log.info("Clips aus: %s", self.last_error)
            return
        if not self._cfg().get("enabled", True):
            return
        self._stop.clear()
        threading.Thread(target=self._supervise, name="clip-supervisor", daemon=True).start()

    def stop(self) -> None:
        self._stop.set()
        if self._preview:
            self._preview.stop()
        if self._voice:
            self._voice.stop_if_idle(force=True)
        if self._transcriber:
            self._transcriber.release_if_idle(force=True)

    def _supervise(self) -> None:
        """Quellen starten und alle 10 s prüfen, ob sich Standardgerät oder Einstellung geändert hat."""
        _com_init()
        while not self._stop.is_set():
            try:
                DEVICES["mics"] = [m.name for m in sc.all_microphones()]
                DEVICES["speakers"] = [s.name for s in sc.all_speakers()]
                DEVICES["default_mic"] = [sc.default_microphone().name]
                DEVICES["default_speaker"] = [sc.default_speaker().name]
                enabled = self._cfg().get("enabled", True)
                srcs = self._resolve_sources() if enabled else []
                mic = bool(self._cfg().get("mic", False)) and enabled
                mic_name = (self._cfg().get("mic_device") or "").strip() or DEVICES["default_mic"][0]
                want = srcs + (["@mic:" + mic_name] if mic else [])
                if want != self._sources:
                    self._restart(want)
            except Exception as exc:  # noqa: BLE001
                self.last_error = f"Geräte: {exc}"
                log.warning("Clip-Quellen: %s", exc)
            if self._voice:
                self._voice.stop_if_idle()
            if self._transcriber:
                self._transcriber.release_if_idle()
            sg = self._sg
            if sg is not None and time.time() - sg["at"] > SUGGEST_TTL_S and sg["state"] != "busy":
                self._clear_suggest()
            self._stop.wait(10.0)

    def _restart(self, sources: list[str]) -> None:
        self._gen += 1
        gen = self._gen
        seconds = float(self._cfg().get("seconds", 20)) + 2.0
        with self._lock:
            self._rings = {s: _Ring(seconds) for s in sources}
        self._sources = list(sources)
        for s in sources:
            threading.Thread(target=self._record, args=(s, gen), name=f"clip-rec-{s[:20]}", daemon=True).start()
        if sources:
            log.info("Clip-Aufnahme läuft: %s", ", ".join(sources))

    def _record(self, source: str, gen: int) -> None:
        _com_init()
        while not self._stop.is_set() and gen == self._gen:
            try:
                if source.startswith("@mic:"):
                    name = source[5:]
                    dev = next((m for m in sc.all_microphones() if m.name == name), None) or sc.default_microphone()
                else:
                    spk = next((s for s in sc.all_speakers() if s.name == source), None)
                    if spk is None:
                        raise RuntimeError("Gerät nicht gefunden")
                    dev = sc.get_microphone(id=str(spk.id), include_loopback=True)
                mic = source.startswith("@mic:")
                # 250 ms Puffer: mit 21 ms gingen unter CPU-Last Daten verloren (Knackser im Clip)
                with dev.recorder(samplerate=SR, channels=1 if mic else CH, blocksize=SR // 4) as rec:
                    while not self._stop.is_set() and gen == self._gen:
                        data = rec.record(numframes=SR // 20)
                        if data.ndim == 1:
                            data = data[:, None]
                        if data.shape[1] == 1:
                            data = np.repeat(data, CH, axis=1)
                        ring = self._rings.get(source)
                        if ring is None:
                            return
                        ring.write(data.astype(np.float32, copy=False))
            except Exception as exc:  # noqa: BLE001
                self.last_error = f"{source}: {exc}"
                log.warning("Clip-Aufnahme %s: %s – neuer Versuch in 5 s", source, exc)
                self._stop.wait(5.0)

    # ----------------------------------------------------------- Clip
    def capture(self) -> dict:
        if not HAVE_AUDIO:
            return {"ok": False, "error": self.last_error}
        seconds = float(self._cfg().get("seconds", 20))
        n = int(SR * seconds)
        with self._lock:
            rings = list(self._rings.values())
        if not rings:
            return {"ok": False, "error": "Aufnahme läuft nicht"}
        parts = [r.last(n) for r in rings]
        m = max(len(p) for p in parts)
        if m < SR // 2:
            return {"ok": False, "error": "noch zu wenig aufgenommen"}
        mix = np.zeros((m, CH), dtype=np.float32)
        for p in parts:
            mix[m - len(p):] += p      # am Ende (= jetzt) ausrichten
        peak = float(np.abs(mix).max()) if len(mix) else 0.0
        if peak > 1.0:
            mix /= peak
        self.stop_preview()
        self._clear_suggest()          # offene Titel-Auswahl weicht dem neuen Clip
        with self._lock:
            self._clip = {"id": uuid.uuid4().hex[:10], "audio": mix, "voice": None,
                          "voice_state": "none" if self.voice_ok else "off", "created": time.time()}
            self.rev += 1
        log.info("Clip aufgenommen: %.1f s", m / SR)
        if self._voice is not None:
            self._voice.prewarm()      # KI lädt, während am Handy geschnitten wird
        if self.on_capture:
            try:
                self.on_capture()
            except Exception:  # noqa: BLE001
                pass
        return {"ok": True, "id": self._clip["id"], "dur_ms": int(m * 1000 / SR)}

    def _audio(self, voice: bool):
        c = self._clip
        if c is None:
            return None
        if voice and c.get("voice") is not None:
            return c["voice"]
        return c["audio"]

    def view(self) -> dict:
        """Für das Handy (nur bei neuer Revision)."""
        c = self._clip
        if c is None:
            return {"id": None}
        dur = int(len(c["audio"]) * 1000 / SR)
        v = {"id": c["id"], "dur": dur, "peaks": _peaks(c["audio"], PEAKS), "voice": c["voice_state"]}
        if c.get("voice") is not None:
            v["vpeaks"] = _peaks(c["voice"], PEAKS)
        return v

    def live(self) -> dict | None:
        """Wiedergabe-Position (ms im Clip) – bei jedem Frame, solange ein Clip offen ist."""
        if self._clip is None:
            return None
        p = self._preview
        if p is None or p.done:
            return {"play": False}
        done = int(p.pos * 1000 / SR)
        for a, b in self._preview_segs:
            if done < b - a:
                return {"play": True, "pos": a + done}
            done -= b - a
        return {"play": False}

    def preview(self, edit: dict) -> dict:
        audio = self._audio(bool(edit.get("voice")))
        if audio is None:
            return {"ok": False, "error": "kein Clip"}
        self.stop_preview()
        out, segs = _render(audio, edit)
        if len(out) == 0:
            return {"ok": False, "error": "leer"}
        c = self._cfg()
        self._preview_segs = segs
        self._preview = _Player(out, c.get("output", ""), max(0.0, min(1.0, c.get("volume", 100) / 100)))
        return {"ok": True}

    def stop_preview(self) -> None:
        p = self._preview
        if p is not None:
            p.stop()

    def save(self, edit: dict) -> dict:
        audio = self._audio(bool(edit.get("voice")))
        if audio is None:
            return {"ok": False, "error": "kein Clip"}
        out, _ = _render(audio, edit)
        if len(out) < SR // 10:
            return {"ok": False, "error": "zu kurz"}
        self.stop_preview()
        entry = self.board.add(out)
        self.discard()
        self._start_suggest(entry, out)
        return {"ok": True, "sound": entry}

    # ------------------------------------------------ Titel-/Bildvorschläge
    def _clear_suggest(self) -> None:
        with self._lock:
            if self._sg is not None:
                self._sg = None
                self.sg_rev += 1

    def _start_suggest(self, entry: dict, audio) -> None:
        """Nach dem Speichern: Whisper schreibt mit, daraus Titel + Emojis; das Handy zeigt die Auswahl."""
        c = self._cfg()
        if self._transcriber is None or not c.get("suggest", True):
            return
        sg = {"sid": entry["id"], "name": entry["name"], "state": "busy", "text": "", "titles": [],
              "emojis": [], "at": time.time()}
        with self._lock:
            self._sg = sg
            self.sg_rev += 1

        def work():
            t0 = time.time()
            try:
                text, lang = self._transcriber.transcribe(audio, SR, c.get("whisper_model", "small"))
                if text:
                    self.board.set_meta(sg["sid"], text=text)
                cli = None
                if c.get("suggest_claude", True):
                    from .claude_usage import find_claude_cli
                    cli = find_claude_cli(self.config.section("claude").get("cli_path", ""))
                res = clip_ai.suggest(text, lang, cli, bool(cli), c.get("title_model", "haiku"))
                emojis = [e for e in res["emojis"] if clip_ai.emoji_png(e, 72)]
                # nur Eckdaten ins Log – das Transkript selbst gehört nicht in bridge.log
                log.info("Vorschläge für %s in %.1f s: Sprache %s, %d Zeichen Text, %d Titel, %d Bilder",
                         sg["name"], time.time() - t0, lang or "?", len(text), len(res["titles"]), len(emojis))
                with self._lock:
                    if self._sg is not sg:
                        return               # inzwischen übersprungen oder neuer Clip
                    sg.update(state="ready", text=text, titles=res["titles"], emojis=emojis, at=time.time())
                    self.sg_rev += 1
            except Exception as exc:  # noqa: BLE001
                log.warning("Vorschläge fehlgeschlagen: %s", exc)
                if self._sg is sg:
                    self._clear_suggest()

        threading.Thread(target=work, name="clip-suggest", daemon=True).start()

    def suggest_view(self) -> dict:
        """Für das Handy (nur bei neuer Revision): Titel und Emoji-Bilder (PNG 72 px, Base64) zur Auswahl."""
        sg = self._sg
        if sg is None:
            return {"id": None}
        return {"id": sg["sid"], "name": sg["name"], "state": sg["state"], "text": sg["text"][:160],
                "titles": list(sg["titles"]), "icons": [clip_ai.emoji_b64(e, 72) for e in sg["emojis"]]}

    def pick(self, ti, ii) -> dict:
        """Auswahl vom Handy: ti = Index in titles (-1 = Name behalten), ii = Index der Emojis (-1 = Welle)."""
        sg = self._sg
        if sg is None or sg["state"] != "ready":
            return {"ok": False, "error": "keine Vorschläge offen"}
        try:
            ti, ii = int(ti), int(ii)
        except (TypeError, ValueError):
            return {"ok": False, "error": "ungültig"}
        name = sg["titles"][ti] if 0 <= ti < len(sg["titles"]) else None
        icon = sg["emojis"][ii] if 0 <= ii < len(sg["emojis"]) else ""
        ok = self.board.set_meta(sg["sid"], name=name, icon=icon)
        log.info("Sound benannt: %s (Titel %s, Bild %s)", sg["name"], "gewählt" if name else "behalten",
                 "Emoji" if icon else "Welle")
        self._clear_suggest()
        return {"ok": ok}

    def discard(self) -> None:
        self.stop_preview()
        with self._lock:
            if self._clip is not None:
                self._clip = None
                self.rev += 1

    # ---------------------------------------------------- Handy-Nachrichten
    def handle(self, msg: dict) -> dict:
        op = str(msg.get("op", ""))
        edit = msg.get("edit") if isinstance(msg.get("edit"), dict) else {}
        if op == "play":
            return self.preview(edit)
        if op == "stop":
            self.stop_preview()
            return {"ok": True}
        if op == "save":
            return self.save(edit)
        if op == "discard":
            self.discard()
            return {"ok": True}
        if op == "voice":
            return self.start_voice(edit)
        if op == "pick":
            return self.pick(msg.get("ti", -1), msg.get("ii", -1))
        if op == "skip":
            self._clear_suggest()
            return {"ok": True}
        return {"ok": False, "error": "unbekannt"}

    def _set_voice(self, clip: dict, state: str, voice=None) -> None:
        with self._lock:
            if self._clip is not clip:
                return            # inzwischen anderer Clip
            clip["voice_state"] = state
            if voice is not None:
                clip["voice"] = voice
            self.rev += 1

    def start_voice(self, edit: dict) -> dict:
        """KI trennt die Stimme – nur im gewählten Bereich (schneller); außerhalb bleibt Stille."""
        clip = self._clip
        if clip is None:
            return {"ok": False, "error": "kein Clip"}
        if not self.voice_ok:
            return {"ok": False, "error": "KI-Stimme nicht installiert"}
        if clip["voice_state"] == "busy":
            return {"ok": True}
        audio = clip["audio"]
        dur = int(len(audio) * 1000 / SR)
        a = max(0, int(edit.get("start", 0) or 0) - 250)
        b = min(dur, int(edit.get("end", dur) or dur) + 250)
        self._set_voice(clip, "busy")

        def work():
            t0 = time.time()
            try:
                seg = audio[a * SR // 1000:b * SR // 1000]
                voc = self._voice.run(seg)
                full = np.zeros_like(audio)
                full[a * SR // 1000:a * SR // 1000 + len(voc)] = voc[:len(full) - a * SR // 1000]
                self._set_voice(clip, "ready", full)
                log.info("KI-Stimme fertig: %.1f s Ton in %.1f s", (b - a) / 1000, time.time() - t0)
            except Exception as exc:  # noqa: BLE001
                log.warning("KI-Stimme fehlgeschlagen: %s", exc)
                self._set_voice(clip, "error")

        threading.Thread(target=work, name="clip-voice", daemon=True).start()
        return {"ok": True}

    # ------------------------------------------------------------ Status
    def status(self) -> dict:
        with self._lock:
            filled = max((r.filled for r in self._rings.values()), default=0)
        return {
            "available": HAVE_AUDIO,
            "sources": list(self._sources),
            "buffered_s": round(filled / SR, 1) if HAVE_AUDIO else 0,
            "clip_open": self._clip is not None,
            "voice": self.voice_ok,
            "suggest": self._transcriber is not None,
            "error": self.last_error,
            "dir": self.board.dir,
        }
