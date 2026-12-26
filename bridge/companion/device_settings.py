"""Einstellungsseite am Handy: Beschreibung aller dort änderbaren Einstellungen.

Die Bridge schickt dem Handy mit der Gerätekonfiguration (``cfg.ui``) eine Liste aus Gruppen und Einträgen
samt aktueller Werte. Das Handy baut daraus die scrollbare Liste (Schalter, −/+ für Zahlen und Uhrzeiten,
Auswahlliste für mehrere Möglichkeiten) und schickt Änderungen als ``{"type": "set", "cfg": {...}}`` zurück.
Angenommen werden nur Pfade aus dieser Liste (``SETTABLE``); geprüft wird wie beim Web-UI über das Schema.

Nicht am Handy: eigene Palettenfarben, Ignorierliste, Wetter-Ort, Claude-Ordner/CLI-Pfad, adb und Server – das sind
Texteingaben bzw. Dinge, mit denen man sich die Verbindung zum Handy selbst abschneiden könnte.

Eintragsformat (kompakt, wird 1:1 als JSON verschickt):
  {"g": "Gruppe", "h": "Untertitel"}                  Kategorie (links in der Leiste), h optional
  {"p": "a.b", "l": "Label", "k": "bool"}             Schalter
  {"p", "l", "k": "enum", "o": [[wert, "Name"], …]}    Auswahlliste
  {"p", "l", "k": "palette", "o": [[id, "Name", ["#RRGGBB", …]], …]}
  {"p", "l", "k": "subset", "o": [[wert, "Name"], …]}  Mehrfachauswahl (Liste)
  {"p", "l", "k": "num", "min", "max", "st", "f"}      −/+; f = Anzeigeformat (pct, pct100, x, min, ms, s, mbs, "")
  {"p", "l", "k": "time", "st": Minuten}               −/+ in Minutenschritten (HH:MM)
  … , "d": ["pfad", wert]                              nur sichtbar, wenn die Einstellung „pfad“ gerade „wert“ ist
"""
from __future__ import annotations

from typing import Any

from .config import ALERT_KINDS, PALETTES


def _g(name: str, hint: str = "") -> dict:
    return {"g": name, "h": hint} if hint else {"g": name}


def _b(path: str, label: str) -> dict:
    return {"p": path, "l": label, "k": "bool"}


def _e(path: str, label: str, options: list) -> dict:
    return {"p": path, "l": label, "k": "enum", "o": [list(o) for o in options]}


def _n(path: str, label: str, lo: float, hi: float, step: float, fmt: str = "") -> dict:
    return {"p": path, "l": label, "k": "num", "min": lo, "max": hi, "st": step, "f": fmt}


def _d(item: dict, path: str, value: Any) -> dict:
    """Eintrag nur zeigen, wenn die Einstellung ``path`` gerade ``value`` ist (z. B. Nachtzeiten nur bei Nachtmodus an)."""
    return dict(item, d=[path, value])


_ALERT_NAMES = {
    "permission": "Erlaubnis-Anfrage",
    "question": "Rückfrage (AskUserQuestion)",
    "elicitation": "MCP-Eingabe",
    "idle": "„Wartet auf dich“",
}

STATIC_ITEMS: list[dict] = [
    _g("Anzeige", "Farben, Helligkeit und Uhr"),
    {"p": "palette", "l": "Farbpalette", "k": "palette"},   # Optionen kommen dynamisch dazu
    _n("display.brightness", "Helligkeit", 0.05, 1.0, 0.05, "pct"),
    _e("display.clock", "Uhr", [("24h", "24 h"), ("12h", "12 h"), ("off", "Aus")]),
    _e("display.orientation", "Ausrichtung", [("auto", "Lagesensor"), ("quer", "Quer"), ("hoch", "Hochkant")]),
    _b("display.pace_marker", "Pace-Marker auf Claude-Balken"),

    _g("Werte", "Welche Kacheln angezeigt werden"),
    _b("metrics.cpu", "CPU"),
    _b("metrics.gpu", "GPU"),
    _b("metrics.ram", "RAM"),
    _b("metrics.net", "Netz"),
    _b("metrics.tasks", "Tasks"),
    _b("metrics.claude", "Claude-Limits"),

    _g("Automatik", "Wann Werte statt Animation erscheinen"),
    _e("idle.mode", "Ansicht", [("auto", "Automatisch"), ("active", "Immer Werte"), ("idle", "Immer Animation")]),
    _d(_n("idle.cpu_threshold", "Werte ab CPU-Last", 1, 100, 1, "pct100"), "idle.mode", "auto"),
    _d(_n("idle.gpu_threshold", "Werte ab GPU-Last", 1, 100, 1, "pct100"), "idle.mode", "auto"),
    _d(_n("idle.net_threshold_mbs", "Werte ab Download", 0.5, 50, 0.5, "mbs"), "idle.mode", "auto"),
    _d(_n("idle.active_after_s", "Werte nach … Last", 0, 30, 0.5, "s"), "idle.mode", "auto"),
    _d(_n("idle.idle_after_s", "Animation nach … Ruhe", 5, 600, 5, "s"), "idle.mode", "auto"),

    _g("Animation", "Aussehen der Idle-Animation"),
    _e("animation.idle", "Idle-Animation", [("matrix", "Matrix"), ("kugel", "Kugel"), ("formen", "Formen"),
                                            ("wechsel", "Wechsel")]),
    _d(_n("animation.cycle_min", "Wechsel alle", 1, 60, 1, "min"), "animation.idle", "wechsel"),
    _n("animation.speed", "Geschwindigkeit", 0.2, 3.0, 0.1, "x"),
    _n("animation.density", "Verbindungsdichte", 0.0, 1.0, 0.05, "pct"),
    _n("animation.dot_size", "Punktgröße", 0.25, 0.48, 0.01, "pct"),
    _n("animation.cols", "Raster-Spalten", 4, 24, 1),
    _n("animation.rows", "Raster-Zeilen", 3, 14, 1),
    _b("animation.diagonal", "Diagonale Brücken"),
    _e("animation.fps", "Bildrate", [(30, "30 FPS"), (45, "45 FPS"), (60, "60 FPS")]),
    _n("animation.morph_ms", "Übergang Aktiv ⇄ Idle", 300, 3000, 100, "ms"),

    _g("Töne", "Lautstärke und wann es piept"),
    _n("claude.volume", "Lautstärke", 0, 100, 5, "pct100"),
    _b("alerts.approve_chime", "Ton bei Genehmigung"),
    _b("claude.alert_chime", "Ton bei Alarm"),
    _b("claude.reset_chime", "Ton beim Limit-Reset"),
    _b("alerts.task_chime", "Ton, wenn ein Task fertig ist"),
    _b("alerts.apps_chime", "Ton bei App-Mitteilungen"),

    _g("Alarme", "Claude-Alarme, Mitteilungen und Tippen"),
    {"p": "claude.alert_on", "l": "Claude-Alarm bei", "k": "subset",
     "o": [[k, _ALERT_NAMES.get(k, k)] for k in ("permission", "question", "elicitation", "idle") if k in ALERT_KINDS]},
    _b("alerts.approve", "Genehmigen per Pop-up am Handy"),
    _e("alerts.tap", "Tippen auf Alarm", [("focus", "Programm öffnen"), ("dismiss", "Als erledigt wegtippen")]),
    _n("alerts.max_age_min", "Alarme verfallen nach", 1, 120, 1, "min"),
    _b("alerts.apps", "Windows-Mitteilungen"),
    _d(_b("alerts.apps_title", "Titel anzeigen (z. B. Absender)"), "alerts.apps", True),
    _e("touch.long_press", "Lange drücken", [
        ("none", "Nichts"), ("idle_toggle", "Matrix ⇄ Werte (10 min)"), ("space", "Leertaste (Sprachmodus)"),
        ("shift_tab", "Shift+Tab (Claude-Modus)"), ("enter", "Enter"), ("esc", "Esc"),
        ("play_pause", "Play/Pause"), ("next", "Nächster Titel"), ("prev", "Vorheriger Titel"),
        ("mute", "Stumm"), ("vol_up", "Lauter"), ("vol_down", "Leiser"),
    ]),

    _g("Sound-Clips", "Stream-Deck-Soundboard: was aufgenommen wird"),
    _b("clips.enabled", "Letzte Sekunden mitschneiden"),
    _n("clips.seconds", "Länge der Aufnahme", 5, 60, 5, "s"),
    _b("clips.mic", "Mikrofon mitschneiden"),
    {"p": "clips.mic_device", "l": "Mikrofon", "k": "enum", "o": [], "dyn": "mics", "d": ["clips.mic", True]},
    {"p": "clips.output", "l": "Mithören über", "k": "enum", "o": [], "dyn": "speakers"},
    _b("clips.to_mic", "Soundboard ins Mikrofon (Voicemod)"),
    {"p": "clips.mic_inject", "l": "Mikrofon-Eingang", "k": "enum", "o": [], "dyn": "inject",
     "d": ["clips.to_mic", True]},
    _n("clips.volume", "Lautstärke Soundboard", 0, 100, 5, "pct100"),
    _n("clips.music_volume", "Musik ins Mikro: Lautstärke", 0, 100, 5, "pct100"),
    {"p": "clips.music_source", "l": "Musik ins Mikro: Quelle", "k": "enum",
     "o": [["app", "YouTube-Music-Fenster"], ["browser", "Ganzer Browser"]]},
    _b("clips.suggest", "Titel & Bild vorschlagen (KI)"),
    {"p": "clips.suggest_claude", "l": "Titel-Ideen von Claude", "k": "bool", "d": ["clips.suggest", True]},
    {"p": "clips.whisper_model", "l": "Spracherkennung", "k": "enum", "d": ["clips.suggest", True],
     "o": [["tiny", "Winzig (schnell)"], ["base", "Klein"], ["small", "Mittel (Standard)"],
           ["medium", "Groß (genauer, langsam)"]]},

    _g("Nacht", "Dunkler und leiser zu festen Zeiten"),
    _b("night.enabled", "Nachtmodus"),
    _d({"p": "night.start", "l": "Beginn (PC-Zeit)", "k": "time", "st": 15}, "night.enabled", True),
    _d({"p": "night.end", "l": "Ende (PC-Zeit)", "k": "time", "st": 15}, "night.enabled", True),
    _d(_n("night.display_brightness", "Helligkeit nachts", 0.02, 1.0, 0.02, "pct"), "night.enabled", True),
    _d(_b("night.mute", "Töne nachts stumm"), "night.enabled", True),
    _d(_b("night.led_off", "LEDs nachts aus"), "night.enabled", True),

    _g("Wetter", "Ort und Aktualisierung im Browser (localhost:8080)"),
    _b("weather.enabled", "Wetter-Seite"),
    _d(_b("weather.anim", "Animierter Himmel"), "weather.enabled", True),
    _d(_n("weather.refresh_min", "Aktualisieren alle", 5, 120, 5, "min"), "weather.enabled", True),

    _g("Strom", "Wann der Bildschirm schlafen geht"),
    _n("display.sleep_timeout_s", "Bildschirm-Timeout", 10, 600, 5, "s"),
    _n("display.link_timeout_s", "Schlafen ohne Daten nach", 3, 120, 1, "s"),
    _n("display.boot_grace_s", "Auf PC-Start warten", 0, 600, 10, "s"),
    _n("display.drop_grace_s", "Bei USB-Aussetzer an bleiben", 0, 600, 10, "s"),
    _b("adb.auto_reboot_ro", "Neu starten bei Speicherfehler"),

    _g("LEDs", "LED-Leiste – braucht Root"),
    _b("led.enabled", "LEDs verwenden"),
    _d(_n("led.max_brightness", "Maximale Helligkeit", 0, 255, 5), "led.enabled", True),
    _d(_e("led.active_mode", "Aktiv-Modus", [("progress", "Fortschritt"), ("load", "Last"), ("accent", "Akzent"),
                                             ("off", "Aus")]), "led.enabled", True),
    _d(_e("led.idle_mode", "Idle-Modus", [("palette", "Palette"), ("accent", "Akzent"), ("off", "Aus")]),
       "led.enabled", True),
    _d(_b("led.alert_blink", "Bei Alarm blinken"), "led.enabled", True),

    _g("Claude", "Abfrage der Nutzungs-Limits"),
    _b("claude.enabled", "Claude-Limits abfragen"),
    _d(_n("claude.poll_seconds", "Abfrage alle", 120, 3600, 60, "s"), "claude.enabled", True),
]

SETTABLE: frozenset[str] = frozenset(i["p"] for i in STATIC_ITEMS if "p" in i)


def _get(data: dict, path: str) -> Any:
    cur: Any = data
    for part in path.split("."):
        if not isinstance(cur, dict):
            return None
        cur = cur.get(part)
    return cur


def device_ui(data: dict) -> dict:
    """Einträge (mit Paletten-Optionen) und aktuelle Werte für die Einstellungsseite."""
    pal_opts = [[pid, p["name"], list(p["dots"])] for pid, p in PALETTES.items()]
    if data.get("palette") == "custom":
        dots = (data.get("custom_palette") or {}).get("dots") or []
        pal_opts.append(["custom", "Eigene Farben", list(dots)])
    try:
        from .clips import DEVICES
    except Exception:  # noqa: BLE001
        DEVICES = {}
    items = []
    for it in STATIC_ITEMS:
        if it.get("k") == "palette":
            it = dict(it, o=pal_opts)
        elif it.get("dyn"):
            # Geräteliste (Mikrofone/Ausgabegeräte); "" = Windows-Standard mit aktuellem Namen
            kind = it["dyn"]
            if kind == "inject":   # Ausgabegerät, das im Mikrofon landet
                auto = next((n for n in DEVICES.get("speakers", []) if "voicemod" in n.lower()), "")
                opts = [["", "Automatisch" + (f" ({auto})" if auto else " – Voicemod nicht gefunden")]]
                opts += [[n, n] for n in DEVICES.get("speakers", [])]
            else:
                default = (DEVICES.get("default_mic" if kind == "mics" else "default_speaker") or [""])[0]
                opts = [["", "Windows-Standard" + (f" ({default})" if default else "")]]
                opts += [[n, n] for n in DEVICES.get(kind, [])]
            cur = _get(data, it["p"]) or ""
            if cur and cur not in [o[0] for o in opts]:
                opts.append([cur, cur + " (nicht gefunden)"])
            it = {k: v for k, v in it.items() if k != "dyn"}
            it["o"] = opts
        items.append(it)
    values = {p: _get(data, p) for p in SETTABLE}
    return {"items": items, "v": values}


def filter_settable(partial: Any) -> dict:
    """Nur erlaubte Pfade aus einem Teilupdate übernehmen (höchstens zwei Ebenen tief)."""
    clean: dict = {}
    if not isinstance(partial, dict):
        return clean
    for sec, val in partial.items():
        if not isinstance(sec, str):
            continue
        if sec in SETTABLE:
            clean[sec] = val
        elif isinstance(val, dict):
            sub = {k: v for k, v in val.items() if isinstance(k, str) and f"{sec}.{k}" in SETTABLE}
            if sub:
                clean[sec] = sub
    return clean
