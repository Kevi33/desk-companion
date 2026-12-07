"""Titel- und Bildvorschläge für gespeicherte Sound-Clips.

1. ``Transcriber`` – Whisper (faster-whisper, läuft lokal auf der CPU) schreibt mit, was gesagt wird;
   mehrsprachig, erkennt die Sprache selbst, zensiert nichts. Der Ton verlässt den PC nicht.
2. ``suggest`` – Titel: der erste Vorschlag ist immer wörtlich das Gesagte (gekürzt, ohne KI dazwischen).
   Dazu kommen Vorschläge von Claude über die installierte Claude-Code-CLI (``claude -p``): nur der Text geht
   an Anthropic, kein Ton. Fehlt die CLI oder liefert sie nichts Brauchbares, bleibt es beim wörtlichen Titel
   und einem allgemeinen Emoji-Satz.
3. ``emoji_png`` – Emojis als PNG (Segoe UI Emoji über Pillow), weil Android 4.0 keine Farb-Emojis kennt und
   die Stream-Deck-Taste dasselbe Bild zeigen soll wie die Auswahl am Handy.

Alles optional: ohne faster-whisper/Pillow/CLI gibt es einfach keine Vorschläge.
"""
from __future__ import annotations

import base64
import importlib.util
import io
import json
import logging
import os
import re
import subprocess
import sys
import tempfile
import threading
import time
import unicodedata

log = logging.getLogger("companion.clip_ai")

HAVE_WHISPER = importlib.util.find_spec("faster_whisper") is not None
HAVE_PIL = importlib.util.find_spec("PIL") is not None
EMOJI_FONT = os.path.join(os.environ.get("WINDIR", r"C:\Windows"), "Fonts", "seguiemj.ttf")
NO_WINDOW = 0x08000000 if sys.platform == "win32" else 0
MODEL_IDLE_S = 600
TITLE_MAX = 18
FALLBACK_EMOJIS = ["🔊", "😂", "💀", "🔥", "😡", "🎮"]
# Was Whisper bei Stille/Musik gern erfindet (aus Untertitel-Trainingsdaten) – nicht als Text werten
_HALLUCINATIONS = re.compile(
    r"untertitel|amara\.org|vielen dank f(ü|ue)r(s)? zuschauen|thanks? for watching|subtitles? by|"
    r"продолжение следует|субтитры|редактор субтитров|спасибо за просмотр|www\.|copyright", re.I)


# ============================================================== Transkript
class Transcriber:
    def __init__(self):
        self._model = None
        self._name = ""
        self._lock = threading.Lock()
        self._last = 0.0

    def transcribe(self, audio, sr: int, model_name: str = "small") -> tuple[str, str]:
        """(Text, Sprache). Leerer Text = keine Sprache erkannt."""
        import numpy as np
        mono = audio.mean(axis=1) if audio.ndim == 2 else audio
        if sr == 48000:                       # 48 kHz → 16 kHz: je 3 Samples mitteln (grober Tiefpass)
            n = len(mono) // 3 * 3
            mono = mono[:n].reshape(-1, 3).mean(axis=1)
        mono = np.ascontiguousarray(mono, dtype=np.float32)
        peak = float(np.abs(mono).max()) if len(mono) else 0.0
        if peak < 0.003:
            return "", ""
        mono = mono / peak * 0.9              # leise Clips anheben – Whisper hört dann deutlich besser
        with self._lock:
            if self._model is None or self._name != model_name:
                from faster_whisper import WhisperModel
                t0 = time.time()
                self._model = WhisperModel(model_name, device="cpu", compute_type="int8")
                self._name = model_name
                log.info("Whisper-Modell „%s“ geladen (%.1f s)", model_name, time.time() - t0)
            self._last = time.time()
            segments, info = self._model.transcribe(
                mono, beam_size=5, vad_filter=True, condition_on_previous_text=False,
                vad_parameters={"min_silence_duration_ms": 400})
            parts = []
            for s in segments:
                t = s.text.strip()
                if not t or s.no_speech_prob > 0.75 or _HALLUCINATIONS.search(t):
                    continue
                parts.append(t)
            self._last = time.time()
        text = re.sub(r"\s+", " ", " ".join(parts)).strip()
        return text, (info.language or "")

    def release_if_idle(self, force: bool = False) -> None:
        if self._model is not None and (force or time.time() - self._last > MODEL_IDLE_S) and not self._lock.locked():
            self._model = None
            log.info("Whisper-Modell entladen (Leerlauf)")


# ============================================================== Titel
def verbatim_title(text: str, limit: int = TITLE_MAX) -> str:
    """Wörtlich das Gesagte, auf ganze Wörter gekürzt."""
    t = re.sub(r"\s+", " ", text).strip().strip("\"'„“”«».,;:-– ")
    if len(t) <= limit:
        return t.rstrip(".,;:!?") if len(t) > 3 else t
    cut = t[:limit + 1]
    if " " in cut:
        cut = cut[:cut.rindex(" ")]
    return cut[:limit].rstrip(".,;:-– ")


def clean_title(s) -> str:
    if not isinstance(s, str):
        return ""
    s = "".join(ch for ch in s if unicodedata.category(ch)[0] != "C")
    s = re.sub(r"\s+", " ", s).strip().strip("\"'„“”«»")
    return s[:24]


_MODEL_OK = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._\[\]-]{0,63}$")   # beginnt nie mit „-“ (keine Option)
_SYSTEM = (
    "Du benennst Tasten eines privaten Soundboards. Du bekommst das Transkript eines kurzen Audio-Clips. "
    "Antworte NUR mit JSON, ohne Erklärung und ohne Codeblock: "
    '{"titles": [3 kurze Titel, je höchstens 16 Zeichen, nah am Gesagten oder als Zitat daraus, in der Sprache '
    'und Schrift des Clips], "emojis": [6 einzelne Standard-Emojis, die zu Inhalt und Stimmung passen – keine '
    "Flaggen, keine zusammengesetzten Emojis]}"
)


def claude_suggest(text: str, lang: str, cli: str, model: str = "haiku", timeout: float = 45.0) -> dict:
    """Titel + Emojis von Claude über die Claude-Code-CLI. {} bei Fehler."""
    cmd = [cli, "-p", "--tools", "", "--strict-mcp-config", "--setting-sources", "", "--no-session-persistence",
           "--system-prompt", _SYSTEM, "--output-format", "json"]
    if model:
        if not _MODEL_OK.match(model):       # kommt aus der Konfiguration – nur ein schlichter Modellname
            log.warning("clips.title_model ungültig – nutze den Standard von Claude Code")
        else:
            cmd += ["--model", model]
    prompt = f"Transkript ({lang or '?'}): \"{text[:600]}\""
    try:
        # neutraler Ordner: kein Projekt-CLAUDE.md, keine Projekt-Einstellungen
        p = subprocess.run(cmd, input=prompt.encode("utf-8"), capture_output=True, timeout=timeout,
                           cwd=tempfile.gettempdir(), creationflags=NO_WINDOW)
        out = json.loads(p.stdout.decode("utf-8", "replace"))
        if out.get("is_error"):
            log.info("Claude-Vorschläge: %s", str(out.get("result"))[:120])
            return {}
        res = str(out.get("result") or "")
        m = re.search(r"\{.*\}", res, re.S)
        data = json.loads(m.group(0)) if m else {}
        return data if isinstance(data, dict) else {}
    except (OSError, ValueError, subprocess.SubprocessError) as exc:
        log.info("Claude-Vorschläge nicht verfügbar: %s", exc)
        return {}


def suggest(text: str, lang: str, cli: str | None, use_claude: bool = True, model: str = "haiku") -> dict:
    """{"titles": [...], "emojis": [...]} – Titel[0] ist (bei erkanntem Text) immer der wörtliche."""
    titles: list[str] = []
    emojis: list[str] = []
    v = verbatim_title(text) if text else ""
    if v:
        titles.append(v)
    if text and use_claude and cli:
        data = claude_suggest(text, lang, cli, model)
        for t in data.get("titles") or []:
            t = clean_title(t)
            if t and t.lower() not in [x.lower() for x in titles]:
                titles.append(t)
        for e in data.get("emojis") or []:
            e = normalize_emoji(e)
            if e and e not in emojis:
                emojis.append(e)
    for e in FALLBACK_EMOJIS:
        if len(emojis) >= 6:
            break
        if e not in emojis:
            emojis.append(e)
    return {"titles": titles[:4], "emojis": emojis[:6]}


# ============================================================== Emojis
def normalize_emoji(e) -> str | None:
    """Auf ein einzelnes, renderbares Emoji-Zeichen bringen (ohne Hautton, Variation Selector, ZWJ-Kette)."""
    if not isinstance(e, str):
        return None
    for ch in e.strip():
        cp = ord(ch)
        if cp in (0xFE0F, 0x200D) or 0x1F3FB <= cp <= 0x1F3FF:
            continue
        if 0x1F1E6 <= cp <= 0x1F1FF:          # Flaggen (Regional Indicators) gehen ohne Textshaping nicht
            return None
        if cp >= 0x2190 and unicodedata.category(ch) in ("So", "Sk", "Sm"):
            return ch
        return None
    return None


_font_cache: dict[int, object] = {}
_png_cache: dict[tuple[str, int], bytes | None] = {}


def emoji_png(e: str, size: int = 144) -> bytes | None:
    """Emoji als transparentes PNG (size × size, Emoji ~78 % groß, mittig). None, wenn nicht darstellbar."""
    key = (e, size)
    if key in _png_cache:
        return _png_cache[key]
    data = None
    if HAVE_PIL and os.path.exists(EMOJI_FONT):
        try:
            from PIL import Image, ImageDraw, ImageFont
            big = 192                                    # groß rendern, dann sauber verkleinern
            px = int(big * 0.70)
            font = _font_cache.get(px) or ImageFont.truetype(EMOJI_FONT, px)
            _font_cache[px] = font
            img = Image.new("RGBA", (big, big), (0, 0, 0, 0))
            d = ImageDraw.Draw(img)
            box = d.textbbox((0, 0), e, font=font, embedded_color=True)
            w, h = box[2] - box[0], box[3] - box[1]
            if 0 < w <= big and 0 < h <= big:
                d.text(((big - w) / 2 - box[0], (big - h) / 2 - box[1]), e, font=font, embedded_color=True)
                if img.getbbox() is not None:            # Schrift kennt das Zeichen (sonst leer/Kästchen)
                    buf = io.BytesIO()
                    img.resize((size, size), Image.LANCZOS).save(buf, "PNG", optimize=True)
                    data = buf.getvalue()
        except Exception as exc:  # noqa: BLE001
            log.info("Emoji %r nicht renderbar: %s", e, exc)
    _png_cache[key] = data
    return data


def emoji_b64(e: str, size: int) -> str:
    data = emoji_png(e, size)
    return base64.b64encode(data).decode("ascii") if data else ""
