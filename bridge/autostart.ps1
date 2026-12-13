# Autostart der Bridge über die Aufgabenplanung (Trigger: Anmeldung des Nutzers).
# Aufgerufen von autostart_install.bat bzw. autostart_uninstall.bat (-Remove).
#
# Früher lag eine VBS-Datei im Autostart-Ordner. Den arbeitet Windows aber erst ganz am Ende und
# nacheinander ab (jedes Programm bis zu 30 s) – nach einem langsamen Hochfahren startete die Bridge
# so erst 10 Minuten nach der Anmeldung. Eine Aufgabe mit Anmelde-Trigger läuft sofort.
param(
    [switch]$Remove,
    [string]$User = "$env:USERDOMAIN\$env:USERNAME"
)
$ErrorActionPreference = 'Stop'
$TaskName = 'DeskCompanionBridge'
$Here = Split-Path -Parent $PSCommandPath
$OldVbs = Join-Path ([Environment]::GetFolderPath('Startup')) 'DeskCompanionBridge.vbs'

$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
           ).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)

if (-not $isAdmin) {
    # Aufgaben mit Anmelde-Trigger brauchen Adminrechte: dieses Skript erhöht neu starten.
    Write-Host 'Für die Aufgabenplanung sind Adminrechte nötig – bitte die Windows-Abfrage bestätigen.'
    $argv = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"", '-User', "`"$User`"")
    if ($Remove) { $argv += '-Remove' }
    try {
        $p = Start-Process powershell.exe -Verb RunAs -ArgumentList $argv -Wait -PassThru -WindowStyle Hidden
    } catch {
        Write-Host '[FEHLER] Adminrechte wurden nicht erteilt – nichts geändert.'
        exit 1
    }
    if ($p.ExitCode -ne 0) {
        Write-Host "[FEHLER] Aufgabe konnte nicht geändert werden (Code $($p.ExitCode))."
        exit $p.ExitCode
    }
    # Alter Eintrag im Autostart-Ordner gehört dem angemeldeten Nutzer, daher hier und nicht erhöht.
    if (Test-Path $OldVbs) {
        Remove-Item $OldVbs
        Write-Host 'Alten Eintrag im Autostart-Ordner entfernt.'
    }
    if ($Remove) {
        Write-Host 'Autostart entfernt.'
    } else {
        Write-Host "Autostart eingerichtet: Aufgabe „$TaskName“ startet die Bridge bei jeder Anmeldung im Hintergrund."
        Write-Host "Log: $Here\bridge.log  ·  Beenden: stop_bridge.bat"
    }
    exit 0
}

try {
    if ($Remove) {
        if (Get-ScheduledTask -TaskName $TaskName -ErrorAction SilentlyContinue) {
            Unregister-ScheduledTask -TaskName $TaskName -Confirm:$false
        }
        exit 0
    }
    $vbs = Join-Path $Here 'start_hidden.vbs'
    $action = New-ScheduledTaskAction -Execute 'wscript.exe' -Argument "`"$vbs`"" -WorkingDirectory $Here
    $trigger = New-ScheduledTaskTrigger -AtLogOn -User $User
    # Als normaler Nutzer (nicht erhöht) und nur in der angemeldeten Sitzung – wie bisher der Autostart-Ordner.
    $principal = New-ScheduledTaskPrincipal -UserId $User -LogonType Interactive -RunLevel Limited
    $settings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries `
        -ExecutionTimeLimit ([TimeSpan]::Zero) -MultipleInstances IgnoreNew
    Register-ScheduledTask -TaskName $TaskName -Action $action -Trigger $trigger -Principal $principal `
        -Settings $settings -Description 'Desk Companion Bridge bei der Anmeldung starten' -Force | Out-Null
    exit 0
} catch {
    $_ | Out-String | Write-Host
    exit 2
}
