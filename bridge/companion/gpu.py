"""GPU-Auslastung herstellerunabhängig ermitteln.

* Windows 10/11: Leistungsindikatoren "GPU Engine" / "GPU Adapter Memory" über
  die PDH-API (ctypes, keine Zusatzpakete). Funktioniert für AMD, NVIDIA und
  Intel – dieselben Werte, die der Task-Manager anzeigt.
* Linux: AMD über ``/sys/class/drm/card*/device/gpu_busy_percent``.
* Überall: ``nvidia-smi`` als Fallback, falls vorhanden.

``GpuMonitor.sample()`` liefert ``{"util": float|None, "vram_gb": float|None,
"name": str|None, "temp": float|None}``.
"""
from __future__ import annotations

import glob
import logging
import os
import re
import shutil
import subprocess
import sys
import time

log = logging.getLogger("companion.gpu")

_CREATE_NO_WINDOW = 0x08000000 if sys.platform == "win32" else 0


# --------------------------------------------------------------------------
# Windows: PDH über ctypes
# --------------------------------------------------------------------------
class _PdhGpu:
    PDH_FMT_DOUBLE = 0x00000200
    PDH_FMT_NOCAP100 = 0x00008000
    PDH_MORE_DATA = 0x800007D2
    REBUILD_S = 15.0  # neue Prozesse tauchen erst nach Neuaufbau der Abfrage auf

    _ENGINE = re.compile(r"luid_(0x[0-9a-fA-F]+_0x[0-9a-fA-F]+)_phys_(\d+)_eng_(\d+)_engtype_(\w+)", re.I)

    def __init__(self):
        import ctypes
        from ctypes import wintypes

        self.ctypes = ctypes
        self.pdh = ctypes.WinDLL("pdh")

        class FmtValue(ctypes.Structure):
            _fields_ = [("CStatus", wintypes.DWORD), ("doubleValue", ctypes.c_double)]

        class FmtItem(ctypes.Structure):
            _fields_ = [("szName", wintypes.LPWSTR), ("FmtValue", FmtValue)]

        self.FmtItem = FmtItem
        self.pdh.PdhOpenQueryW.argtypes = [wintypes.LPCWSTR, ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p)]
        self.pdh.PdhAddEnglishCounterW.argtypes = [ctypes.c_void_p, wintypes.LPCWSTR, ctypes.c_void_p,
                                                   ctypes.POINTER(ctypes.c_void_p)]
        self.pdh.PdhCollectQueryData.argtypes = [ctypes.c_void_p]
        self.pdh.PdhCloseQuery.argtypes = [ctypes.c_void_p]
        self.pdh.PdhGetFormattedCounterArrayW.argtypes = [
            ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD),
            ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p]
        for fn in ("PdhOpenQueryW", "PdhAddEnglishCounterW", "PdhCollectQueryData", "PdhCloseQuery",
                   "PdhGetFormattedCounterArrayW"):
            getattr(self.pdh, fn).restype = wintypes.DWORD
        self.wintypes = wintypes
        self.query = None
        self.c_engine = None
        self.c_mem = None
        self.built_at = 0.0
        self._build()
        if self.c_engine is None:
            raise OSError("GPU-Engine-Leistungsindikator nicht verfügbar")

    def _close(self) -> None:
        if self.query:
            self.pdh.PdhCloseQuery(self.query)
        self.query = self.c_engine = self.c_mem = None

    def _build(self) -> None:
        ctypes = self.ctypes
        self._close()
        query = ctypes.c_void_p()
        if self.pdh.PdhOpenQueryW(None, None, ctypes.byref(query)) != 0:
            return
        self.query = query
        eng = ctypes.c_void_p()
        if self.pdh.PdhAddEnglishCounterW(query, r"\GPU Engine(*)\Utilization Percentage", None,
                                          ctypes.byref(eng)) == 0:
            self.c_engine = eng
        mem = ctypes.c_void_p()
        if self.pdh.PdhAddEnglishCounterW(query, r"\GPU Adapter Memory(*)\Dedicated Usage", None,
                                          ctypes.byref(mem)) == 0:
            self.c_mem = mem
        self.pdh.PdhCollectQueryData(query)  # erste Probe (Raten brauchen zwei)
        self.built_at = time.monotonic()

    def _array(self, counter) -> list[tuple[str, float]]:
        ctypes, wintypes = self.ctypes, self.wintypes
        size, count = wintypes.DWORD(0), wintypes.DWORD(0)
        fmt = self.PDH_FMT_DOUBLE | self.PDH_FMT_NOCAP100
        rc = self.pdh.PdhGetFormattedCounterArrayW(counter, fmt, ctypes.byref(size), ctypes.byref(count), None)
        if rc != self.PDH_MORE_DATA or size.value == 0:
            return []
        buf = (ctypes.c_byte * size.value)()
        rc = self.pdh.PdhGetFormattedCounterArrayW(counter, fmt, ctypes.byref(size), ctypes.byref(count), buf)
        if rc != 0:
            return []
        items = ctypes.cast(buf, ctypes.POINTER(self.FmtItem))
        out = []
        for i in range(count.value):
            it = items[i]
            if it.FmtValue.CStatus in (0, 1) and it.szName:  # VALID_DATA / NEW_DATA
                out.append((it.szName, it.FmtValue.doubleValue))
        return out

    def sample(self) -> tuple[float | None, float | None]:
        if time.monotonic() - self.built_at > self.REBUILD_S:
            self._build()
            time.sleep(0.05)
        if not self.query or self.pdh.PdhCollectQueryData(self.query) != 0:
            return None, None
        engines: dict[tuple, float] = {}
        for name, value in self._array(self.c_engine) if self.c_engine else []:
            m = self._ENGINE.search(name)
            if not m:
                continue
            key = (m.group(1), m.group(2), m.group(3))
            engines[key] = engines.get(key, 0.0) + max(0.0, value)
        util = min(100.0, max(engines.values())) if engines else 0.0
        vram = None
        if self.c_mem:
            mem = [v for _, v in self._array(self.c_mem)]
            if mem:
                vram = max(mem) / (1024 ** 3)
        return util, vram


def _windows_gpu_name() -> str | None:
    """Name der leistungsstärksten Grafikkarte (ohne virtuelle Adapter)."""
    try:
        out = subprocess.run(
            ["powershell", "-NoProfile", "-Command",
             "Get-CimInstance Win32_VideoController | Select-Object -ExpandProperty Name"],
            capture_output=True, text=True, timeout=8, creationflags=_CREATE_NO_WINDOW,
        ).stdout
    except (OSError, subprocess.SubprocessError):
        return None
    names = [n.strip() for n in out.splitlines() if n.strip()]
    real = [n for n in names if not re.search(r"virtual|basic|remote|parsec|meta", n, re.I)]
    for pref in ("NVIDIA", "Radeon", "AMD", "Arc", "Intel"):
        for n in real:
            if pref.lower() in n.lower():
                return n
    return (real or names or [None])[0]


# --------------------------------------------------------------------------
# nvidia-smi (Windows/Linux) und AMD-sysfs (Linux)
# --------------------------------------------------------------------------
class _NvidiaSmi:
    def __init__(self):
        exe = shutil.which("nvidia-smi")
        if not exe and sys.platform == "win32":
            cand = os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32", "nvidia-smi.exe")
            exe = cand if os.path.exists(cand) else None
        if not exe:
            raise OSError("nvidia-smi nicht gefunden")
        self.exe = exe
        self.name = None
        self.sample()

    def sample(self):
        out = subprocess.run(
            [self.exe, "--query-gpu=name,utilization.gpu,memory.used,temperature.gpu",
             "--format=csv,noheader,nounits"],
            capture_output=True, text=True, timeout=5, creationflags=_CREATE_NO_WINDOW,
        )
        if out.returncode != 0 or not out.stdout.strip():
            raise OSError("nvidia-smi lieferte nichts")
        parts = [p.strip() for p in out.stdout.splitlines()[0].split(",")]
        self.name = parts[0]

        def num(s):
            try:
                return float(s)
            except ValueError:
                return None
        util, mem, temp = num(parts[1]), num(parts[2]), num(parts[3])
        return util, (mem / 1024.0 if mem is not None else None), temp


class _AmdSysfs:
    def __init__(self):
        self.paths = sorted(glob.glob("/sys/class/drm/card*/device/gpu_busy_percent"))
        if not self.paths:
            raise OSError("kein gpu_busy_percent")

    def sample(self):
        best, vram = None, None
        for p in self.paths:
            try:
                with open(p) as fh:
                    v = float(fh.read().strip())
                best = v if best is None else max(best, v)
                used = os.path.join(os.path.dirname(p), "mem_info_vram_used")
                if os.path.exists(used):
                    with open(used) as fh:
                        vram = max(vram or 0.0, int(fh.read().strip()) / (1024 ** 3))
            except (OSError, ValueError):
                continue
        return best, vram, None


class GpuMonitor:
    """Wählt beim Start die beste verfügbare Quelle und kapselt deren Fehler."""

    def __init__(self):
        self.backend = None
        self.kind = "none"
        self.name: str | None = None
        self._last = {"util": None, "vram_gb": None, "name": None, "temp": None}
        candidates = []
        if sys.platform == "win32":
            candidates.append(("pdh", _PdhGpu))
        else:
            candidates.append(("amd-sysfs", _AmdSysfs))
        candidates.append(("nvidia-smi", _NvidiaSmi))
        for kind, cls in candidates:
            try:
                self.backend = cls()
                self.kind = kind
                break
            except Exception as exc:  # noqa: BLE001
                log.debug("GPU-Backend %s nicht nutzbar: %s", kind, exc)
        if sys.platform == "win32":
            self.name = _windows_gpu_name()
        if isinstance(self.backend, _NvidiaSmi):
            self.name = self.backend.name or self.name
        log.info("GPU-Quelle: %s (%s)", self.kind, self.name or "unbekannt")

    @property
    def available(self) -> bool:
        return self.backend is not None

    def sample(self) -> dict:
        if not self.backend:
            return self._last
        try:
            if isinstance(self.backend, _PdhGpu):
                util, vram = self.backend.sample()
                temp = None
            else:
                util, vram, temp = self.backend.sample()
            self._last = {"util": util, "vram_gb": vram, "name": self.name, "temp": temp}
        except Exception as exc:  # noqa: BLE001
            log.debug("GPU-Messung fehlgeschlagen: %s", exc)
        return self._last
