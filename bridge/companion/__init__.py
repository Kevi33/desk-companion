"""Desk Companion Bridge – PC-Seite des Xperia-U-Statusdisplays.

Module:
    config        Defaults, Farbpaletten, Validierung, config.json
    metrics       CPU/RAM/Netz (psutil) + GPU (gpu.py)
    gpu           GPU-Auslastung: Windows-PDH, AMD-sysfs, nvidia-smi
    claude_usage  Claude-Nutzungslimits über den OAuth-Usage-Endpunkt
    hooks         Claude-Code-Hooks: Aktivität, Sitzungen, Attention-Alerts
    notifications Windows-Mitteilungen anderer Apps als Alert
    focus         Programme am PC nach vorn holen (Tippen auf einen Alert)
    tasks         Task-Fortschritt (POST /progress)
    state         Idle-Entscheidung, Frame-Aufbau, Geräte-Status, Befehle
    adb_link      adb reverse / forward + Push-Kanal, Root-chmod, Auto-Wake
    keys          Tastendruck-Injektion für die Long-Press-Aktion
    http_api      HTTP-Server (/stats, Web-UI, REST-API)
"""

__version__ = "1.1.0"
PROTOCOL_VERSION = 1
