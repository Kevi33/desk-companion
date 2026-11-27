"""Fortschritt anderer Programme automatisch als Task anzeigen.

* **DaVinci Resolve:** Das Skript ``davinci/Desk Companion Render-Balken.lua`` läuft in Resolve und
  schreibt jede Sekunde den Render-Stand nach ``%TEMP%\\desk_companion_resolve.json``. Hier wird
  daraus ein Balken mit Prozent und Restzeit; „fertig“/„Fehler“, sobald der Job endet.
  (Von außen lässt sich die kostenlose Resolve-Version nicht abfragen – deshalb der Weg über
  ein Skript in Resolve und eine Datei.)

Gradle-Builds melden sich selbst (``gradle/desk-progress.gradle``).
"""
from __future__ import annotations

import json
import logging
import os
import tempfile
import threading
import time

log = logging.getLogger("companion.watchers")

STALE_S = 6.0


def resolve_file() -> str:
    return os.path.join(os.environ.get("TEMP") or tempfile.gettempdir(), "desk_companion_resolve.json")


class ResolveWatcher(threading.Thread):
    def __init__(self, tasks, path: str | None = None, interval: float = 1.0):
        super().__init__(name="resolve", daemon=True)
        self.tasks = tasks
        self.path = path or resolve_file()
        self.interval = interval
        self.active = False          # gerade ein Render-Task offen
        self.label = "DaVinci"
        self.last_pct = 0.0
        self._stop = threading.Event()

    def stop(self) -> None:
        self._stop.set()

    def run(self) -> None:
        while not self._stop.wait(self.interval):
            try:
                self.step()
            except Exception:  # noqa: BLE001
                log.debug("Resolve-Status nicht lesbar", exc_info=True)

    def _read(self) -> dict | None:
        try:
            with open(self.path, encoding="utf-8", errors="replace") as fh:
                data = json.load(fh)
        except (OSError, ValueError):
            return None
        return data if isinstance(data, dict) else None

    def step(self, now: float | None = None) -> None:
        now = now or time.time()
        data = self._read()
        fresh = data is not None and now - float(data.get("t") or 0) < STALE_S
        if fresh and data.get("rendering"):
            pct = float(data.get("pct") or 0)
            eta_ms = float(data.get("eta_ms") or -1)
            job = str(data.get("job") or "Render")[:30]
            self.label = f"DaVinci · {job}"
            self.last_pct = pct
            upd = {"id": "davinci", "label": self.label, "progress": pct, "state": "running",
                   "detail": str(data.get("project") or "")[:40]}
            if eta_ms >= 0:
                upd["eta"] = eta_ms / 1000.0
            self.tasks.update(upd)
            if not self.active:
                log.info("DaVinci rendert: %s", job)
            self.active = True
            return
        if not self.active:
            return
        # Render vorbei (oder Resolve/Skript beendet)
        status = str((data or {}).get("status") or "")
        self.active = False
        if status in ("Failed", "Cancelled"):
            self.tasks.update({"id": "davinci", "label": self.label, "progress": self.last_pct, "state": "error",
                               "detail": "abgebrochen" if status == "Cancelled" else "Fehler", "linger": 90})
        elif fresh and status == "Complete":
            self.tasks.update({"id": "davinci", "label": self.label, "state": "done", "detail": "fertig",
                               "linger": 120})
        else:
            self.tasks.update({"id": "davinci", "state": "remove"})
        log.info("DaVinci-Render beendet (%s)", status or "unbekannt")
