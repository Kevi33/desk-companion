"""Task-Fortschritt, gemeldet per ``POST /progress`` (Builds, Downloads, KI-Jobs …).

Body (JSON)::

    {"id": "build", "label": "Gradle Build", "progress": 42.5,
     "state": "running", "eta": 30, "detail": ":app:compileDebugJava"}

* ``progress`` 0–100 (Prozent). Fehlt er oder ist er ``null``, gilt der Task
  als "unbestimmt" (Lauflicht statt Balken).
* ``state``: ``running`` (Standard) | ``done`` | ``error`` | ``remove``.
* ``eta`` in Sekunden (optional) – sonst schätzt die Bridge sie aus der Rate.
* ``idle``: ``false`` hält das Display zusätzlich aktiv (siehe server/state).

Laufende Tasks ohne Update verfallen nach ``ttl`` Sekunden (Standard 900),
fertige/fehlgeschlagene bleiben 8 s sichtbar.
"""
from __future__ import annotations

import re
import threading
import time

DONE_LINGER_S = 8.0
DEFAULT_TTL_S = 900.0
MAX_TASKS = 12
_ID = re.compile(r"[^A-Za-z0-9_.:-]")


class TaskBoard:
    def __init__(self, on_finish=None):
        self._lock = threading.Lock()
        self._tasks: dict[str, dict] = {}
        self.on_finish = on_finish      # (task) -> None, z. B. Glocke am Handy, wenn etwas fertig ist

    def update(self, data: dict) -> dict:
        if not isinstance(data, dict):
            raise ValueError("JSON-Objekt erwartet")
        tid = _ID.sub("", str(data.get("id") or data.get("label") or "task"))[:40] or "task"
        state = str(data.get("state") or "running").lower()
        if state not in ("running", "done", "error", "remove"):
            raise ValueError("state muss running|done|error|remove sein")
        now = time.time()
        with self._lock:
            if state == "remove":
                self._tasks.pop(tid, None)
                return {"id": tid, "state": "removed"}
            task = self._tasks.get(tid)
            if task is None:
                if len(self._tasks) >= MAX_TASKS:
                    oldest = min(self._tasks.values(), key=lambda t: t["updated"])
                    self._tasks.pop(oldest["id"], None)
                task = {"id": tid, "label": tid, "progress": None, "state": "running", "started": now,
                        "updated": now, "eta": None, "detail": "", "samples": [], "ttl": DEFAULT_TTL_S}
                self._tasks[tid] = task
            if "label" in data and data["label"]:
                task["label"] = str(data["label"])[:48]
            if "detail" in data:
                task["detail"] = str(data.get("detail") or "")[:64]
            if "progress" in data:
                prog = data["progress"]
            elif "percent" in data:
                prog = data["percent"]
            else:
                prog = task["progress"]
            if prog is not None:
                try:
                    prog = max(0.0, min(100.0, float(prog)))
                except (TypeError, ValueError):
                    raise ValueError("progress muss eine Zahl 0–100 sein") from None
            task["progress"] = prog
            if "eta" in data:
                try:
                    task["eta_given"] = None if data["eta"] is None else max(0.0, float(data["eta"]))
                except (TypeError, ValueError):
                    task["eta_given"] = None
            if "ttl" in data:
                try:
                    task["ttl"] = max(10.0, min(86400.0, float(data["ttl"])))
                except (TypeError, ValueError):
                    pass
            if "linger" in data:
                try:
                    task["linger"] = max(2.0, min(3600.0, float(data["linger"])))
                except (TypeError, ValueError):
                    pass
            finished_now = state in ("done", "error") and task["state"] == "running"
            task["state"] = state
            task["updated"] = now
            if state in ("done", "error"):
                task["finished"] = now
                if state == "done":
                    task["progress"] = 100.0
            if prog is not None:
                task["samples"].append((now, prog))
                task["samples"] = task["samples"][-20:]
            result = self._public(task, now)
        if finished_now and self.on_finish:
            self.on_finish(dict(result))
        return result

    def _eta(self, task: dict, now: float) -> float | None:
        if task.get("eta_given") is not None:
            elapsed = now - task["updated"]
            return max(0.0, task["eta_given"] - elapsed)
        s = task["samples"]
        if task["progress"] is None or len(s) < 2:
            return None
        (t0, p0), (t1, p1) = s[0], s[-1]
        if p1 <= p0 or t1 <= t0:
            return None
        rate = (p1 - p0) / (t1 - t0)
        return max(0.0, (100.0 - p1) / rate - (now - t1))

    def _public(self, task: dict, now: float) -> dict:
        eta = self._eta(task, now) if task["state"] == "running" else None
        return {
            "id": task["id"],
            "label": task["label"],
            "progress": None if task["progress"] is None else round(task["progress"], 1),
            "state": task["state"],
            "eta": None if eta is None else int(eta),
            "detail": task["detail"],
            "elapsed": int(now - task["started"]),
        }

    def remove(self, tid: str) -> bool:
        with self._lock:
            return self._tasks.pop(tid, None) is not None

    def view(self) -> list[dict]:
        """Alle sichtbaren Tasks, laufende zuerst (zuletzt aktualisiert oben)."""
        now = time.time()
        with self._lock:
            for tid in list(self._tasks):
                t = self._tasks[tid]
                if t["state"] == "running" and now - t["updated"] > t["ttl"]:
                    del self._tasks[tid]
                elif t["state"] in ("done", "error") and now - t.get("finished", now) > t.get("linger", DONE_LINGER_S):
                    del self._tasks[tid]
            items = sorted(self._tasks.values(),
                           key=lambda t: (t["state"] != "running", -t["updated"]))
            return [self._public(t, now) for t in items]

    def running(self) -> bool:
        return any(t["state"] == "running" for t in self.view())
