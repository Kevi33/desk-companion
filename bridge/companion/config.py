"""Konfiguration der Bridge: Defaults, Farbpaletten, Validierung und Persistenz.

Die Datei ``config.json`` liegt neben ``server.py``. Sie wird beim ersten Start
mit den Defaults angelegt, bei jeder Änderung über das Web-UI atomar
geschrieben und – falls jemand sie von Hand bearbeitet – automatisch neu
geladen. Jede Änderung erhöht ``rev``; das Handy holt sich die Gerätesicht
(``device_config``) nur, wenn sich ``rev`` geändert hat.
"""
from __future__ import annotations

import copy
import json
import logging
import os
import re
import threading
from typing import Any

log = logging.getLogger("companion.config")

_HEX = re.compile(r"^#?([0-9a-fA-F]{6})$")
_TIME = re.compile(r"^([01]?\d|2[0-3]):([0-5]\d)$")

# --------------------------------------------------------------------------
# Farbpaletten. "dots" = Punktfarben der Matrix (in dieser Reihenfolge auch
# Ring-/Kartenfarben im Aktiv-Modus), "weights" = relative Häufigkeit in der
# Matrix, "accent" = Statuszeile, Alerts, LED-Akzent.
# --------------------------------------------------------------------------
PALETTES: dict[str, dict] = {
    "terracotta_ice": {
        "name": "Terracotta & Ice",
        "dots": ["#D95B26", "#A8D5F2", "#4A6B82", "#2C353D"],
        "weights": [3, 4, 4, 2],
        "accent": "#D95B26",
    },
    "cyberpunk_neon": {
        "name": "Cyberpunk Neon",
        "dots": ["#FF2A85", "#00F0FF", "#7000FF"],
        "weights": [3, 3, 3],
        "accent": "#00F0FF",
    },
    "emerald_matrix": {
        "name": "Emerald Matrix",
        "dots": ["#00FF88", "#4ADEDE", "#14532D"],
        "weights": [3, 2, 3],
        "accent": "#00FF88",
    },
    "amber_mono": {
        "name": "Amber Monochrome",
        "dots": ["#FF9E00", "#FFE8C2", "#4A2C00"],
        "weights": [4, 2, 3],
        "accent": "#FF9E00",
    },
}

ALERT_KINDS = ("permission", "question", "idle", "elicitation")
LONG_PRESS_ACTIONS = (
    "none", "idle_toggle", "space", "shift_tab", "enter", "esc",
    "play_pause", "next", "prev", "mute", "vol_up", "vol_down",
)

DEFAULT_CONFIG: dict[str, Any] = {
    "palette": "terracotta_ice",
    "custom_palette": {
        "dots": ["#D95B26", "#A8D5F2", "#4A6B82", "#2C353D"],
        "accent": "#D95B26",
    },
    "animation": {
        "speed": 1.0,        # Tempo der Slime-Animation (Faktor)
        "cols": 14,          # Punktraster im Querformat
        "rows": 8,
        "dot_size": 0.40,    # Punktradius relativ zum Rasterabstand
        "diagonal": True,    # diagonale Brücken erlauben
        "density": 0.45,     # wie viele Punkte gleichzeitig verbunden sind (0..1)
        "fps": 60,
        "morph_ms": 1000,    # Übergang Aktiv <-> Idle
        "idle": "matrix",    # matrix | kugel | formen | wechsel
        "cycle_min": 5,      # bei "wechsel": Minuten pro Animation
    },
    "led": {
        "enabled": True,
        "max_brightness": 180,      # 0..255
        "active_mode": "progress",  # progress | load | accent | off
        "idle_mode": "palette",     # palette | accent | off
        "alert_blink": True,
    },
    "night": {
        "enabled": False,
        "start": "23:00",
        "end": "07:00",
        "led_off": True,
        "display_brightness": 0.12,
        "mute": True,
    },
    "alerts": {
        "tap": "focus",            # focus = Programm am PC nach vorn holen | dismiss = als erledigt wegtippen
        "max_age_min": 10,         # Alerts verfallen spätestens nach so vielen Minuten
        "apps": True,              # Windows-Mitteilungen anderer Apps anzeigen
        "apps_title": True,        # Titel der Mitteilung (z. B. Absender) mit anzeigen
        "apps_chime": False,       # Glocke auch bei App-Mitteilungen
        "apps_ignore": ["Windows.SystemToast", "immersivecontrolpanel"],
        "task_chime": True,        # Glocke, wenn ein Build/Render/Task fertig ist (Fehler: Alarmton)
    },
    "display": {
        "brightness": 0.85,
        "clock": "24h",            # 24h | 12h | off
        "orientation": "auto",     # auto (Lagesensor) | quer | hoch
        "pace_marker": True,       # Pace-Linie auf den Claude-Balken
        "sleep_timeout_s": 15,     # System-Bildschirm-Timeout am Handy
        "link_timeout_s": 10,      # ohne Daten -> Auto-Sleep
        "boot_grace_s": 90,        # nach USB-Strom so lange auf die Bridge warten
    },
    "metrics": {"cpu": True, "gpu": True, "ram": True, "net": True, "tasks": True, "claude": True},
    "idle": {
        "mode": "auto",            # auto | active | idle
        "cpu_threshold": 25.0,     # % – darüber gilt der PC als aktiv
        "gpu_threshold": 30.0,     # %
        "net_threshold_mbs": 1.5,  # MB/s Download
        "idle_after_s": 30,        # so lange ruhig, bis die Matrix kommt
        "active_after_s": 2.0,     # so lange Last, bis die Metriken kommen
    },
    "claude": {
        "enabled": True,
        "config_dirs": [],         # leer = $CLAUDE_CONFIG_DIR bzw. ~/.claude
        "cli_path": "",            # leer = 'claude' automatisch suchen (Fallback /usage)
        "poll_seconds": 300,
        "alert_on": ["permission", "question", "elicitation"],
        "alert_chime": True,
        "reset_chime": False,
        "volume": 70,
    },
    "touch": {"long_press": "none"},
    "weather": {
        "enabled": True,           # Wetter-Seite am Handy (Daten von Open-Meteo)
        "city": "",                # leer = Ort grob über die IP bestimmen
        "refresh_min": 15,
        "anim": True,              # animierter Himmel (Regen, Schnee, Wolken …)
    },
    "clips": {
        "enabled": True,           # letzte Sekunden PC-Ton im Speicher mitschneiden (Stream-Deck-Soundboard)
        "seconds": 20,             # so viel wird beim Aufnehmen festgehalten
        "sources": [],             # Ausgabegeräte (Namen); leer = Standardgerät + gleichnamige (z. B. A50 Game/Voice)
        "mic": False,              # Mikrofon dazumischen
        "mic_device": "",          # Mikrofon (Name); leer = Windows-Standard (z. B. Voicemod)
        "output": "",              # Abspielgerät zum Mithören; leer = Windows-Standard
        "to_mic": True,            # Soundboard zusätzlich ins Mikrofon spielen (Voicemod „Dummy Output“)
        "mic_inject": "",          # Gerät dafür; leer = automatisch (Voicemod)
        "volume": 100,             # Lautstärke beim Abspielen (%)
        "music_volume": 60,        # „Musik ins Mikro“: Lautstärke für die anderen (%)
        "music_source": "app",     # app = eigenes YouTube-Music-Fenster | browser = ganzer Browser
        "suggest": True,           # nach dem Speichern Titel + Bild vorschlagen (Whisper lokal)
        "suggest_claude": True,    # zusätzliche Titel/Emojis von Claude (Claude-Code-CLI; nur der Text geht raus)
        "whisper_model": "small",  # tiny | base | small | medium (größer = genauer, langsamer)
        "title_model": "haiku",    # Modell für die Claude-Vorschläge; leer = Standard von Claude Code
        "dir": "",                 # Sound-Ordner; leer = Musik\Desk Companion Sounds
    },
    "adb": {
        "enabled": True,
        "path": "",                # leer = automatisch suchen
        "mode": "auto",            # auto (reverse, sonst forward) | forward (immer Push) | reverse
        "device_port": 8090,       # Push-Server der App (adb-forward-Modus)
        "forward_base_port": 18090,
        "push_interval_ms": 300,
        "root_chmod": True,
        "wake_on_attach": True,
        "auto_reboot_ro": True,    # Handy neu starten, wenn sein Speicher (/data) schreibgeschützt ist
    },
    "esp32": {
        "enabled": True,           # ESP32-Touchdisplay über USB (serieller Port) suchen
        "port": "",                # leer = automatisch (USB-Seriell-Chips der ESP32-Boards)
        "baud": 2000000,
        "push_interval_ms": 250,
    },
    "server": {"host": "127.0.0.1", "port": 8080},
}


# --------------------------------------------------------------------------
# Schema für die Validierung von Updates aus dem Web-UI / von Hand.
# --------------------------------------------------------------------------
def _num(lo: float, hi: float, integer: bool = False) -> tuple:
    return ("num", lo, hi, integer)


def _enum(*values: str) -> tuple:
    return ("enum", values)


BOOL = ("bool",)
TIME = ("time",)
COLOR = ("color",)
TEXT = ("text",)

SCHEMA: dict[str, Any] = {
    "palette": ("palette",),
    "custom_palette": {"dots": ("colors", 2, 6), "accent": COLOR},
    "animation": {
        "speed": _num(0.2, 3.0),
        "cols": _num(4, 24, True),
        "rows": _num(3, 14, True),
        "dot_size": _num(0.25, 0.48),
        "diagonal": BOOL,
        "density": _num(0.0, 1.0),
        "fps": _num(15, 60, True),
        "morph_ms": _num(300, 3000, True),
        "idle": _enum("matrix", "kugel", "formen", "wechsel"),
        "cycle_min": _num(1, 60, True),
    },
    "led": {
        "enabled": BOOL,
        "max_brightness": _num(0, 255, True),
        "active_mode": _enum("progress", "load", "accent", "off"),
        "idle_mode": _enum("palette", "accent", "off"),
        "alert_blink": BOOL,
    },
    "night": {
        "enabled": BOOL,
        "start": TIME,
        "end": TIME,
        "led_off": BOOL,
        "display_brightness": _num(0.02, 1.0),
        "mute": BOOL,
    },
    "alerts": {
        "tap": _enum("focus", "dismiss"),
        "max_age_min": _num(1, 120, True),
        "apps": BOOL,
        "apps_title": BOOL,
        "apps_chime": BOOL,
        "apps_ignore": ("strlist",),
        "task_chime": BOOL,
    },
    "display": {
        "brightness": _num(0.05, 1.0),
        "clock": _enum("24h", "12h", "off"),
        "orientation": _enum("auto", "quer", "hoch"),
        "pace_marker": BOOL,
        "sleep_timeout_s": _num(10, 600, True),
        "link_timeout_s": _num(3, 120, True),
        "boot_grace_s": _num(0, 600, True),
    },
    "metrics": {k: BOOL for k in ("cpu", "gpu", "ram", "net", "tasks", "claude")},
    "idle": {
        "mode": _enum("auto", "active", "idle"),
        "cpu_threshold": _num(1, 100),
        "gpu_threshold": _num(1, 100),
        "net_threshold_mbs": _num(0.05, 1000),
        "idle_after_s": _num(3, 3600, True),
        "active_after_s": _num(0, 60),
    },
    "claude": {
        "enabled": BOOL,
        "config_dirs": ("strlist",),
        "cli_path": TEXT,
        "poll_seconds": _num(120, 3600, True),
        "alert_on": ("subset", ALERT_KINDS),
        "alert_chime": BOOL,
        "reset_chime": BOOL,
        "volume": _num(0, 100, True),
    },
    "touch": {"long_press": _enum(*LONG_PRESS_ACTIONS)},
    "weather": {
        "enabled": BOOL,
        "city": TEXT,
        "refresh_min": _num(5, 120, True),
        "anim": BOOL,
    },
    "clips": {
        "enabled": BOOL,
        "seconds": _num(5, 60, True),
        "sources": ("strlist",),
        "mic": BOOL,
        "mic_device": TEXT,
        "output": TEXT,
        "to_mic": BOOL,
        "mic_inject": TEXT,
        "volume": _num(0, 100, True),
        "music_volume": _num(0, 100, True),
        "music_source": _enum("app", "browser"),
        "dir": TEXT,
        "suggest": BOOL,
        "suggest_claude": BOOL,
        "whisper_model": _enum("tiny", "base", "small", "medium"),
        "title_model": TEXT,
    },
    "adb": {
        "enabled": BOOL,
        "path": TEXT,
        "mode": _enum("auto", "forward", "reverse"),
        "device_port": _num(1024, 65535, True),
        "forward_base_port": _num(1024, 65000, True),
        "push_interval_ms": _num(100, 2000, True),
        "root_chmod": BOOL,
        "wake_on_attach": BOOL,
        "auto_reboot_ro": BOOL,
    },
    "esp32": {
        "enabled": BOOL,
        "port": TEXT,
        "baud": _num(9600, 12000000, True),
        "push_interval_ms": _num(50, 2000, True),
    },
    "server": {"host": TEXT, "port": _num(1024, 65535, True)},
}


def normalize_color(value: Any) -> str | None:
    """'#d95b26' / 'D95B26' -> '#D95B26'; alles andere -> None."""
    if not isinstance(value, str):
        return None
    m = _HEX.match(value.strip())
    return "#" + m.group(1).upper() if m else None


def _check(value: Any, spec: tuple, path: str, errors: list[str]) -> tuple[bool, Any]:
    """Prüft einen Einzelwert gegen seine Spezifikation. Rückgabe (ok, normalisiert)."""
    kind = spec[0]
    if kind == "bool":
        if isinstance(value, bool):
            return True, value
        if isinstance(value, (int, float)) and value in (0, 1):
            return True, bool(value)
        if isinstance(value, str) and value.lower() in ("true", "false", "1", "0", "on", "off"):
            return True, value.lower() in ("true", "1", "on")
    elif kind == "num":
        _, lo, hi, integer = spec
        try:
            num = float(value)
        except (TypeError, ValueError):
            num = None
        if num is not None and num == num:  # NaN ausschließen
            num = min(hi, max(lo, num))
            return True, int(round(num)) if integer else round(num, 4)
    elif kind == "enum":
        if value in spec[1]:
            return True, value
    elif kind == "time":
        if isinstance(value, str):
            m = _TIME.match(value.strip())
            if m:
                return True, f"{int(m.group(1)):02d}:{m.group(2)}"
    elif kind == "color":
        c = normalize_color(value)
        if c:
            return True, c
    elif kind == "colors":
        _, lo, hi = spec
        if isinstance(value, list):
            cols = [normalize_color(v) for v in value]
            cols = [c for c in cols if c]
            if lo <= len(cols) <= hi:
                return True, cols
    elif kind == "palette":
        if value == "custom" or value in PALETTES:
            return True, value
    elif kind == "strlist":
        if isinstance(value, str):
            value = [v for v in value.replace(";", ",").split(",")]
        if isinstance(value, list):
            return True, [str(v).strip() for v in value if str(v).strip()][:8]
    elif kind == "subset":
        if isinstance(value, list):
            return True, [v for v in spec[1] if v in value]
    elif kind == "text":
        if isinstance(value, str) and len(value) < 512:
            return True, value.strip()
    errors.append(f"{path}: ungültiger Wert {value!r}")
    return False, None


def merge_validated(current: dict, update: dict, schema: dict, errors: list[str], prefix: str = "") -> dict:
    """Mischt ``update`` validiert in eine Kopie von ``current``. Unbekannte Schlüssel werden ignoriert."""
    out = copy.deepcopy(current)
    if not isinstance(update, dict):
        errors.append(f"{prefix or 'config'}: Objekt erwartet")
        return out
    for key, value in update.items():
        path = f"{prefix}.{key}" if prefix else key
        spec = schema.get(key)
        if spec is None:
            errors.append(f"{path}: unbekannter Schlüssel (ignoriert)")
            continue
        if isinstance(spec, dict):
            out[key] = merge_validated(out.get(key, {}), value, spec, errors, path)
        else:
            ok, norm = _check(value, spec, path, errors)
            if ok:
                out[key] = norm
    return out


def _deep_fill(defaults: dict, data: dict) -> dict:
    """Ergänzt fehlende Schlüssel aus den Defaults (für ältere config.json-Dateien)."""
    out = copy.deepcopy(defaults)
    for k, v in data.items():
        if isinstance(v, dict) and isinstance(out.get(k), dict):
            out[k] = _deep_fill(out[k], v)
        else:
            out[k] = v
    return out


def _minutes(hhmm: str) -> int:
    h, m = hhmm.split(":")
    return int(h) * 60 + int(m)


def night_active(cfg: dict, minute_of_day: int) -> bool:
    """True, wenn der Nachtmodus zur gegebenen Minute (0..1439, lokale PC-Zeit) gilt."""
    night = cfg.get("night", {})
    if not night.get("enabled"):
        return False
    start, end = _minutes(night.get("start", "23:00")), _minutes(night.get("end", "07:00"))
    if start == end:
        return False
    if start < end:
        return start <= minute_of_day < end
    return minute_of_day >= start or minute_of_day < end


def _device_ui(data: dict) -> dict:
    from .device_settings import device_ui   # spät importieren: device_settings importiert dieses Modul
    return device_ui(data)


class ConfigStore:
    """Thread-sichere Konfiguration mit Revisionszähler und Datei-Persistenz."""

    def __init__(self, path: str):
        self.path = path
        self._lock = threading.RLock()
        self.rev = 1
        self._mtime = 0.0
        self._data = copy.deepcopy(DEFAULT_CONFIG)
        self._listeners: list = []
        if os.path.exists(path):
            self._load()
        else:
            self._save()

    # ---------------------------------------------------------------- I/O
    def _load(self) -> None:
        try:
            with open(self.path, "r", encoding="utf-8") as fh:
                raw = json.load(fh)
        except (OSError, ValueError) as exc:
            log.error("config.json nicht lesbar (%s) – verwende Defaults", exc)
            return
        errors: list[str] = []
        data = merge_validated(DEFAULT_CONFIG, raw if isinstance(raw, dict) else {}, SCHEMA, errors)
        for err in errors:
            if "unbekannter Schlüssel" not in err:
                log.warning("config.json: %s", err)
        self._data = _deep_fill(DEFAULT_CONFIG, data)
        try:
            self._mtime = os.path.getmtime(self.path)
        except OSError:
            self._mtime = 0.0

    def _save(self) -> None:
        tmp = self.path + ".tmp"
        try:
            with open(tmp, "w", encoding="utf-8") as fh:
                json.dump(self._data, fh, indent=2, ensure_ascii=False)
                fh.write("\n")
            os.replace(tmp, self.path)
            self._mtime = os.path.getmtime(self.path)
        except OSError as exc:
            log.error("config.json konnte nicht gespeichert werden: %s", exc)

    def reload_if_changed(self) -> bool:
        """Lädt config.json neu, wenn sie von außen geändert wurde."""
        try:
            mtime = os.path.getmtime(self.path)
        except OSError:
            return False
        with self._lock:
            if mtime <= self._mtime + 1e-6:
                return False
            old = self._data
            self._load()
            if self._data != old:
                self.rev += 1
                log.info("config.json von außen geändert – neu geladen (rev %d)", self.rev)
                self._notify()
                return True
        return False

    # ------------------------------------------------------------- Zugriff
    def get(self) -> dict:
        """Aktuelle Konfiguration (nicht verändern – wird bei Updates ersetzt)."""
        return self._data

    def section(self, name: str) -> dict:
        return self._data.get(name, {})

    def update(self, partial: dict) -> tuple[bool, list[str]]:
        """Validiertes Teil-Update. Rückgabe (geändert, Fehlerliste)."""
        errors: list[str] = []
        with self._lock:
            new = merge_validated(self._data, partial, SCHEMA, errors)
            if new == self._data:
                return False, errors
            self._data = new
            self.rev += 1
            self._save()
            self._notify()
        return True, errors

    def reset(self) -> None:
        with self._lock:
            self._data = copy.deepcopy(DEFAULT_CONFIG)
            self.rev += 1
            self._save()
            self._notify()

    def on_change(self, callback) -> None:
        self._listeners.append(callback)

    def _notify(self) -> None:
        for cb in list(self._listeners):
            try:
                cb(self._data)
            except Exception:  # noqa: BLE001 – Listener dürfen die Bridge nicht stoppen
                log.exception("Config-Listener fehlgeschlagen")

    # ------------------------------------------------------------ Sichten
    def palette(self) -> dict:
        """Aufgelöste Palette (Preset oder eigene Farben)."""
        data = self._data
        pid = data.get("palette", "terracotta_ice")
        if pid == "custom":
            custom = data.get("custom_palette", {})
            dots = custom.get("dots") or DEFAULT_CONFIG["custom_palette"]["dots"]
            return {
                "id": "custom",
                "name": "Eigene Farben",
                "dots": list(dots),
                "weights": [1] * len(dots),
                "accent": custom.get("accent") or dots[0],
            }
        preset = PALETTES.get(pid) or PALETTES["terracotta_ice"]
        return {"id": pid if pid in PALETTES else "terracotta_ice", **copy.deepcopy(preset)}

    def device_config(self) -> dict:
        """Die Teilmenge, die das Handy braucht (kompakt, mit Revision)."""
        d = self._data
        return {
            "rev": self.rev,
            "palette": self.palette(),
            "anim": dict(d["animation"]),
            "led": dict(d["led"]),
            "night": {k: d["night"][k] for k in ("led_off", "display_brightness", "mute")},
            "display": dict(d["display"]),
            "metrics": dict(d["metrics"]),
            "sound": {
                "alert": d["claude"]["alert_chime"],
                "reset": d["claude"]["reset_chime"],
                "volume": d["claude"]["volume"],
            },
            "touch": dict(d["touch"]),
            "weather": {k: d["weather"][k] for k in ("enabled", "anim")},
            # Einstellungsseite am Handy: Einträge + aktuelle Werte (siehe device_settings.py)
            "ui": _device_ui(d),
        }
