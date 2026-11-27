"""Systemmetriken: CPU, RAM, Netzwerk (psutil) und GPU (gpu.py).

Ein Hintergrund-Thread misst alle 0,5 s; ``snapshot()`` gibt den letzten
Stand ohne Blockieren zurück. Netzwerkraten werden über ~1 s geglättet.
"""
from __future__ import annotations

import logging
import threading
import time
from collections import deque

from .gpu import GpuMonitor

log = logging.getLogger("companion.metrics")

try:
    import psutil  # type: ignore
except ImportError:  # pragma: no cover - wird beim Start gemeldet
    psutil = None


class MetricsSampler(threading.Thread):
    INTERVAL = 0.5
    GPU_INTERVAL = 1.0

    def __init__(self):
        super().__init__(name="metrics", daemon=True)
        if psutil is None:
            raise RuntimeError("psutil fehlt – bitte 'pip install -r requirements.txt' ausführen")
        self._stop = threading.Event()
        self._lock = threading.Lock()
        self.gpu = GpuMonitor()
        self._gpu_last = {"util": None, "vram_gb": None, "name": self.gpu.name, "temp": None}
        self._gpu_at = 0.0
        self._snap: dict = {}
        self.history = {"cpu": deque(maxlen=120), "gpu": deque(maxlen=120), "down": deque(maxlen=120)}
        self._hist_at = 0.0
        psutil.cpu_percent(interval=None)  # Basismessung
        self._net_prev = self._net_counters()
        self._net_prev_t = time.monotonic()
        self._down_ema = 0.0
        self._up_ema = 0.0
        self._sample()

    @staticmethod
    def _net_counters() -> tuple[int, int]:
        """Summe aller physischen Schnittstellen (ohne Loopback)."""
        try:
            per = psutil.net_io_counters(pernic=True)
        except Exception:  # noqa: BLE001
            return 0, 0
        rx = tx = 0
        for name, c in per.items():
            low = name.lower()
            if low.startswith(("lo", "loopback")) or "pseudo" in low:
                continue
            rx += c.bytes_recv
            tx += c.bytes_sent
        return rx, tx

    def _cpu_temp(self) -> float | None:
        fn = getattr(psutil, "sensors_temperatures", None)
        if not fn:
            return None
        try:
            temps = fn()
        except Exception:  # noqa: BLE001
            return None
        for key in ("coretemp", "k10temp", "zenpower", "cpu_thermal", "acpitz"):
            entries = temps.get(key)
            if entries:
                vals = [e.current for e in entries if e.current]
                if vals:
                    return max(vals)
        return None

    def _sample(self) -> None:
        now = time.monotonic()
        cpu = psutil.cpu_percent(interval=None)
        vm = psutil.virtual_memory()
        rx, tx = self._net_counters()
        dt = max(1e-3, now - self._net_prev_t)
        down = max(0.0, (rx - self._net_prev[0]) / dt)
        up = max(0.0, (tx - self._net_prev[1]) / dt)
        self._net_prev, self._net_prev_t = (rx, tx), now
        alpha = 0.5
        self._down_ema = alpha * down + (1 - alpha) * self._down_ema
        self._up_ema = alpha * up + (1 - alpha) * self._up_ema
        if now - self._gpu_at >= self.GPU_INTERVAL:
            self._gpu_last = self.gpu.sample()
            self._gpu_at = now
        g = self._gpu_last
        snap = {
            "cpu": round(cpu, 1),
            "cores": psutil.cpu_count(logical=True) or 1,
            "ram": round(vm.percent, 1),
            "ram_used_gb": round((vm.total - vm.available) / (1024 ** 3), 2),
            "ram_total_gb": round(vm.total / (1024 ** 3), 2),
            "gpu": None if g.get("util") is None else round(g["util"], 1),
            "gpu_name": g.get("name"),
            "vram_gb": None if g.get("vram_gb") is None else round(g["vram_gb"], 2),
            "gpu_temp": g.get("temp"),
            "down": int(self._down_ema),
            "up": int(self._up_ema),
            "cpu_temp": self._cpu_temp(),
            "at": time.time(),
        }
        with self._lock:
            self._snap = snap
            if now - self._hist_at >= 1.0:
                self._hist_at = now
                self.history["cpu"].append(snap["cpu"])
                self.history["gpu"].append(snap["gpu"] if snap["gpu"] is not None else 0)
                self.history["down"].append(snap["down"])

    def snapshot(self) -> dict:
        with self._lock:
            return dict(self._snap)

    def history_lists(self) -> dict:
        with self._lock:
            return {k: list(v) for k, v in self.history.items()}

    def run(self) -> None:
        while not self._stop.wait(self.INTERVAL):
            try:
                self._sample()
            except Exception:  # noqa: BLE001
                log.exception("Metrik-Messung fehlgeschlagen")

    def stop(self) -> None:
        self._stop.set()
