"""Erkennt, ob Windows einen Port für Hyper-V/WinNAT reserviert hat (WinError 10013 beim Binden).

WSL, Docker und Hyper-V reservieren über WinNAT Blöcke von je 100 Ports aus dem dynamischen Portbereich. Steht
dieser Bereich auf 1024 statt dem Standard 49152, können die Blöcke jeden Port treffen – nach jedem Neustart einen
anderen, z. B. 8075–8174 und damit den Bridge-Port 8080.
"""
from __future__ import annotations

import re
import subprocess
import sys

DEFAULT_DYNAMIC_START = 49152


def parse_excluded_ranges(text: str) -> list[tuple[int, int]]:
    """Ausgabe von ``netsh interface ipv4 show excludedportrange protocol=tcp`` -> [(start, ende), …].
    Die Überschriften sind übersetzt, deshalb nur Zeilen mit genau zwei Zahlen (optional mit ``*``)."""
    ranges = []
    for line in text.splitlines():
        m = re.fullmatch(r"\s*(\d+)\s+(\d+)\s*\*?\s*", line)
        if m:
            ranges.append((int(m.group(1)), int(m.group(2))))
    return ranges


def parse_dynamic_start(text: str) -> int | None:
    """Ausgabe von ``netsh int ipv4 show dynamicport tcp`` -> Startport (erste Zahl nach einem Doppelpunkt)."""
    m = re.search(r":\s*(\d+)", text)
    return int(m.group(1)) if m else None


def build_hint(port: int, ranges: list[tuple[int, int]], dynamic_start: int | None) -> str:
    """Erklärung für das Log oder ``""``, wenn der Port in keinem gesperrten Bereich liegt."""
    hit = next(((a, b) for a, b in ranges if a <= port <= b), None)
    if hit is None:
        return ""
    msg = f"Windows hat Port {port} für Hyper-V/WinNAT (WSL, Docker) reserviert (Bereich {hit[0]}–{hit[1]})."
    if dynamic_start is not None and dynamic_start < DEFAULT_DYNAMIC_START:
        msg += (f" Ursache: Der dynamische Portbereich beginnt bei {dynamic_start} statt {DEFAULT_DYNAMIC_START}."
                " Abhilfe in einer Admin-PowerShell: netsh int ipv4 set dynamic tcp start=49152 num=16384;"
                " netsh int ipv6 set dynamic tcp start=49152 num=16384; net stop winnat; net start winnat"
                " – danach die Bridge neu starten.")
    else:
        msg += (" Abhilfe in einer Admin-PowerShell: net stop winnat; net start winnat"
                " – danach die Bridge neu starten.")
    return msg


def _netsh(*args: str) -> str:
    try:
        out = subprocess.run(["netsh", *args], capture_output=True, timeout=5,
                             creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    except (OSError, subprocess.SubprocessError):
        return ""
    return out.stdout.decode("cp850", errors="replace")


def reserved_port_hint(port: int) -> str:
    """Auf Windows prüfen, ob ``port`` reserviert ist, und dann eine Erklärung liefern; sonst ``""``."""
    if sys.platform != "win32":
        return ""
    ranges = parse_excluded_ranges(_netsh("interface", "ipv4", "show", "excludedportrange", "protocol=tcp"))
    if not ranges:
        return ""
    return build_hint(port, ranges, parse_dynamic_start(_netsh("int", "ipv4", "show", "dynamicport", "tcp")))
