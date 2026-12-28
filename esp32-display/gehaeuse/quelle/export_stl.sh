#!/usr/bin/env sh
# Nur nötig, wenn du Maße in crowpanel5_case.scad änderst: erzeugt alle STLs neu in gehaeuse/.
set -e
cd "$(dirname "$0")"
OS="$(command -v openscad || true)"
[ -z "$OS" ] && [ -x "/c/Program Files/OpenSCAD/openscad.com" ] && OS="/c/Program Files/OpenSCAD/openscad.com"
[ -z "$OS" ] && [ -x /Applications/OpenSCAD.app/Contents/MacOS/OpenSCAD ] && OS=/Applications/OpenSCAD.app/Contents/MacOS/OpenSCAD
[ -z "$OS" ] && { echo "OpenSCAD nicht gefunden (z. B. 'sudo apt install openscad')"; exit 1; }
one() {
  part="$1"; name="$2"; shift 2
  echo "Exportiere $name.stl ..."
  "$OS" -o "../$name.stl" -D "part=\"$part\"" "$@" crowpanel5_case.scad
}
one calibration 1_kalibrierrahmen
one front       2_frontschale
one base        3_boden_mit_rueckwand
one diffuser    4_led_diffusor_weiss
one led_lid     5_led_traeger
# Variante mit zusätzlichen seitlichen Öffnungen für gerade USB-C-Stecker
one front       2_frontschale_usb_seitlich -D usb_side=true
echo "Fertig: $(cd .. && pwd)"
