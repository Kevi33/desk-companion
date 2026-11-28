"""Wetter für die Wetter-Seite am Handy (Open-Meteo, ohne API-Schlüssel).

Ablauf im Hintergrund-Thread:
  1. Ort bestimmen: ``weather.city`` aus der Konfiguration (Open-Meteo-Geocoding, z. B. „Köln“ oder
     „Springfield, US“) – ist das Feld leer, grob über die öffentliche IP (ipapi.co, ersatzweise ip-api.com).
  2. Vorhersage holen (aktuell, 24 Stunden, 7 Tage) – alle ``refresh_min`` Minuten, nach Fehlern nach 2 min.
  3. Kompakte Sicht fürs Handy bauen (``view``), jede Änderung erhöht ``rev``. Das Handy bekommt die Sicht
     nur, wenn es eine ältere Revision kennt (wie bei der Konfiguration).

Wettercodes sind WMO-Codes (https://open-meteo.com/en/docs#weathervariables).
"""
from __future__ import annotations

import json
import logging
import threading
import time
import urllib.parse
import urllib.request
from datetime import datetime
from typing import Any

log = logging.getLogger("companion.weather")

UA = "DeskCompanion/1.0"
FORECAST_URL = "https://api.open-meteo.com/v1/forecast"
GEOCODE_URL = "https://geocoding-api.open-meteo.com/v1/search"
IP_URLS = ("https://ipapi.co/json/", "http://ip-api.com/json/?fields=status,city,lat,lon")
RETRY_S = 120
IP_CACHE_S = 6 * 3600

# WMO-Code -> deutscher Text
WMO_TEXT = {
    0: "Klar", 1: "Überwiegend klar", 2: "Teils bewölkt", 3: "Bedeckt",
    45: "Nebel", 48: "Raureifnebel",
    51: "Leichter Niesel", 53: "Niesel", 55: "Starker Niesel",
    56: "Gefrierender Niesel", 57: "Gefrierender Niesel",
    61: "Leichter Regen", 63: "Regen", 65: "Starker Regen",
    66: "Gefrierender Regen", 67: "Gefrierender Regen",
    71: "Leichter Schneefall", 73: "Schneefall", 75: "Starker Schneefall", 77: "Schneegriesel",
    80: "Regenschauer", 81: "Regenschauer", 82: "Heftige Schauer",
    85: "Schneeschauer", 86: "Starke Schneeschauer",
    95: "Gewitter", 96: "Gewitter mit Hagel", 99: "Gewitter mit Hagel",
}
WEEKDAYS = ("Mo", "Di", "Mi", "Do", "Fr", "Sa", "So")
COMPASS = ("N", "NO", "O", "SO", "S", "SW", "W", "NW")


def wmo_text(code: Any, is_day: bool = True) -> str:
    try:
        c = int(code)
    except (TypeError, ValueError):
        return "–"
    if c == 0 and not is_day:
        return "Sternenklar"
    return WMO_TEXT.get(c, "–")


def _get_json(url: str, params: dict | None = None, timeout: float = 12.0) -> Any:
    if params:
        url += ("&" if "?" in url else "?") + urllib.parse.urlencode(params)
    req = urllib.request.Request(url, headers={"User-Agent": UA, "Accept": "application/json"})
    with urllib.request.urlopen(req, timeout=timeout) as resp:   # noqa: S310 – feste https-URLs
        return json.loads(resp.read().decode("utf-8"))


def _num(v: Any, nd: int = 1) -> float | None:
    try:
        f = float(v)
    except (TypeError, ValueError):
        return None
    return round(f, nd) if f == f else None


def _int(v: Any) -> int | None:
    try:
        return int(round(float(v)))
    except (TypeError, ValueError):
        return None


def _hhmm(iso: Any) -> str:
    """'2026-11-28T07:51' -> '07:51'."""
    s = str(iso or "")
    return s[11:16] if len(s) >= 16 else ""


def _minute_of_day(iso: Any) -> int | None:
    s = _hhmm(iso)
    if not s:
        return None
    return int(s[:2]) * 60 + int(s[3:])


def build_view(data: dict, place: str, fetched_at: float) -> dict:
    """Open-Meteo-Antwort -> kompakte Sicht fürs Handy (siehe Frame.Weather in der App)."""
    cur = data.get("current") or {}
    hourly = data.get("hourly") or {}
    daily = data.get("daily") or {}
    is_day = bool(cur.get("is_day", 1))
    code = _int(cur.get("weather_code"))

    # Stunden ab der aktuellen (volle Stunde der Messung), 24 Einträge
    times = hourly.get("time") or []
    start = 0
    now_hour = str(cur.get("time") or "")[:13]
    for i, t in enumerate(times):
        if str(t)[:13] >= now_hour:
            start = i
            break
    hours = []
    for i in range(start, min(start + 24, len(times))):
        def h(key: str, i=i):
            arr = hourly.get(key) or []
            return arr[i] if i < len(arr) else None
        hours.append([
            "Jetzt" if i == start else str(times[i])[11:13],
            _num(h("temperature_2m")),
            _int(h("weather_code")),
            _int(h("precipitation_probability")),
            1 if h("is_day") in (1, True, None) else 0,
        ])

    days = []
    dtimes = daily.get("time") or []
    for i, d in enumerate(dtimes[:7]):
        def g(key: str, i=i):
            arr = daily.get(key) or []
            return arr[i] if i < len(arr) else None
        try:
            wd = WEEKDAYS[datetime.strptime(str(d), "%Y-%m-%d").weekday()]
        except ValueError:
            wd = "?"
        days.append([
            "Heute" if i == 0 else wd,
            _num(g("temperature_2m_max")),
            _num(g("temperature_2m_min")),
            _int(g("weather_code")),
            _int(g("precipitation_probability_max")),
        ])

    def d0(key: str):
        arr = daily.get(key) or []
        return arr[0] if arr else None

    wdir = _int(cur.get("wind_direction_10m"))
    return {
        "place": place,
        "at": int(fetched_at * 1000),
        "t": _num(cur.get("temperature_2m")),
        "feel": _num(cur.get("apparent_temperature")),
        "code": code,
        "day": 1 if is_day else 0,
        "text": wmo_text(code, is_day),
        "hum": _int(cur.get("relative_humidity_2m")),
        "wind": _num(cur.get("wind_speed_10m"), 0),
        "wdir": COMPASS[int(((wdir or 0) % 360) / 45 + 0.5) % 8] if wdir is not None else "",
        "wdeg": wdir,
        "cc": _int(cur.get("cloud_cover")),
        "pr": _num(cur.get("precipitation")),
        "uv": _num(d0("uv_index_max")),
        "hi": _num(d0("temperature_2m_max")),
        "lo": _num(d0("temperature_2m_min")),
        "sr": _hhmm(d0("sunrise")),
        "ss": _hhmm(d0("sunset")),
        "srm": _minute_of_day(d0("sunrise")),
        "ssm": _minute_of_day(d0("sunset")),
        "hours": hours,
        "days": days,
    }


class Weather:
    """Holt das Wetter im Hintergrund; ``view()`` liefert die letzte Sicht (oder None)."""

    def __init__(self, config):
        self.config = config
        self.rev = 0
        self._view: dict | None = None
        self._error = ""
        self._lock = threading.Lock()
        self._wake = threading.Event()
        self._stop = threading.Event()
        self._thread: threading.Thread | None = None
        self._loc: tuple[str, float, float] | None = None   # (Name, lat, lon)
        self._loc_key: str | None = None
        self._loc_at = 0.0
        self._last_cfg = self._cfg_key()
        config.on_change(self._on_config)

    # ---------------------------------------------------------------- Zustand
    def _cfg_key(self) -> tuple:
        w = self.config.section("weather")
        return bool(w.get("enabled", True)), str(w.get("city", "")).strip(), int(w.get("refresh_min", 15))

    def _on_config(self, _data) -> None:
        key = self._cfg_key()
        if key != self._last_cfg:
            self._last_cfg = key
            self._wake.set()

    def view(self) -> dict | None:
        if not self.config.section("weather").get("enabled", True):
            return None
        with self._lock:
            return self._view

    def status(self) -> dict:
        with self._lock:
            v = self._view
            return {
                "enabled": bool(self.config.section("weather").get("enabled", True)),
                "place": v.get("place") if v else (self._loc[0] if self._loc else ""),
                "age_s": int(time.time() - v["at"] / 1000) if v else None,
                "error": self._error,
                "rev": self.rev,
            }

    def _set(self, view: dict | None, error: str = "") -> None:
        with self._lock:
            if view is not None:
                self._view = view
                self.rev += 1      # nur neue Daten gehen ans Handy, Fehler sieht man im Web-UI
            self._error = error

    # ----------------------------------------------------------------- Thread
    def start(self) -> None:
        self._thread = threading.Thread(target=self._run, name="weather", daemon=True)
        self._thread.start()

    def stop(self) -> None:
        self._stop.set()
        self._wake.set()

    def refresh(self) -> None:
        self._wake.set()

    def _run(self) -> None:
        while not self._stop.is_set():
            enabled, _city, refresh_min = self._cfg_key()
            wait = max(5, refresh_min) * 60
            if enabled:
                try:
                    self.fetch()
                except Exception as exc:  # noqa: BLE001 – Netzfehler dürfen die Bridge nicht stören
                    msg = f"{type(exc).__name__}: {exc}"[:160]
                    if msg != self._error:
                        log.warning("Wetter: %s", msg)
                    self._set(None, msg)
                    wait = RETRY_S
            self._wake.wait(wait)
            self._wake.clear()

    def fetch(self) -> dict:
        name, lat, lon = self._location()
        data = _get_json(FORECAST_URL, {
            "latitude": f"{lat:.4f}",
            "longitude": f"{lon:.4f}",
            "current": "temperature_2m,apparent_temperature,relative_humidity_2m,is_day,weather_code,"
                       "wind_speed_10m,wind_direction_10m,precipitation,cloud_cover",
            "hourly": "temperature_2m,weather_code,precipitation_probability,is_day",
            "daily": "weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,"
                     "sunrise,sunset,uv_index_max",
            "timezone": "auto",
            "forecast_days": 7,
            "wind_speed_unit": "kmh",
        })
        if isinstance(data, dict) and data.get("error"):
            raise RuntimeError(str(data.get("reason") or "Open-Meteo-Fehler"))
        view = build_view(data, name, time.time())
        if self._error or self._view is None:
            log.info("Wetter für %s: %s, %s °C", name, view["text"], view["t"])
        self._set(view)
        return view

    def _location(self) -> tuple[str, float, float]:
        city = str(self.config.section("weather").get("city", "")).strip()
        key = city.lower()
        now = time.time()
        if self._loc and self._loc_key == key and (city or now - self._loc_at < IP_CACHE_S):
            return self._loc
        loc = geocode(city) if city else ip_location()
        self._loc, self._loc_key, self._loc_at = loc, key, now
        log.info("Wetter-Ort: %s (%.3f, %.3f)%s", loc[0], loc[1], loc[2], "" if city else " – per IP bestimmt")
        return loc


def geocode(city: str) -> tuple[str, float, float]:
    """„Köln“ / „Springfield, US“ -> (Name, lat, lon) über das Open-Meteo-Geocoding."""
    name, _, cc = city.partition(",")
    params = {"name": name.strip(), "count": 1, "language": "de", "format": "json"}
    cc = cc.strip().upper()
    if len(cc) == 2:
        params["countryCode"] = cc
    res = (_get_json(GEOCODE_URL, params) or {}).get("results") or []
    if not res:
        raise LookupError(f"Ort „{city}“ nicht gefunden")
    r = res[0]
    return str(r.get("name") or name.strip()), float(r["latitude"]), float(r["longitude"])


def ip_location() -> tuple[str, float, float]:
    """Grober Standort über die öffentliche IP (Stadtgenauigkeit reicht fürs Wetter)."""
    last: Exception | None = None
    for url in IP_URLS:
        try:
            d = _get_json(url, timeout=8.0)
            lat = d.get("latitude", d.get("lat"))
            lon = d.get("longitude", d.get("lon"))
            if lat is None or lon is None or d.get("error") or d.get("status") == "fail":
                raise LookupError(str(d.get("reason") or d.get("message") or "keine Koordinaten"))
            return str(d.get("city") or "Hier"), float(lat), float(lon)
        except Exception as exc:  # noqa: BLE001
            last = exc
    raise LookupError(f"Standort per IP nicht bestimmbar ({last}) – bitte Ort im Web-UI eintragen")
