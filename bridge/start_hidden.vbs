' Startet start_bridge.bat ohne Konsolenfenster (fuer den Autostart, siehe autostart.ps1).
Set fso = CreateObject("Scripting.FileSystemObject")
dir = fso.GetParentFolderName(WScript.ScriptFullName)
Set sh = CreateObject("WScript.Shell")
sh.CurrentDirectory = dir
sh.Environment("PROCESS")("DC_HIDDEN") = "1"
sh.Run """" & dir & "\start_bridge.bat""", 0, False
