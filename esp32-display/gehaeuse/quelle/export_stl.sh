#!/usr/bin/env sh
# Nur nötig, wenn du Maße in crowpanel5_case.scad änderst: erzeugt alle STLs neu in gehaeuse/.
set -e
cd "$(dirname "$0")"
OS="$(command -v openscad || true)"
[ -z "$OS" ] && [ -x "/c/Program Files/OpenSCAD/openscad.com" ] && OS="/c/Program Files/OpenSCAD/openscad.com"
[ -z "$OS" ] && [ -x /Applications/OpenSCAD.app/Contents/MacOS/OpenSCAD ] && OS=/Applications/OpenSCAD.app/Contents/MacOS/OpenSCAD
[ -z "$OS" ] && { echo "OpenSCAD nicht gefunden (z. B. 'sudo apt install openscad')"; exit 1; }
one() {
  echo "Exportiere $2.stl ..."
  "$OS" -o "../$2.stl" -D "part=\"$1\"" crowpanel5_case.scad
}
one calibration 1_kalibrierrahmen
one front       2_frontschale
one base        3_boden_mit_rueckwand
one diffuser    4_led_diffusor_weiss
one led_lid     5_led_traeger
echo "Fertig: $(cd .. && pwd)"
