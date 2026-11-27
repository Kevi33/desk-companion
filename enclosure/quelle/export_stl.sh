#!/usr/bin/env sh
# Nur nötig, wenn du Maße in xperia_u_case.scad änderst: erzeugt alle STLs neu in enclosure/.
set -e
cd "$(dirname "$0")"
OS="$(command -v openscad || true)"
[ -z "$OS" ] && [ -x /Applications/OpenSCAD.app/Contents/MacOS/OpenSCAD ] && OS=/Applications/OpenSCAD.app/Contents/MacOS/OpenSCAD
[ -z "$OS" ] && { echo "OpenSCAD nicht gefunden (z. B. 'sudo apt install openscad')"; exit 1; }
BACKEND=""
"$OS" --help 2>&1 | grep -q backend && BACKEND="--backend=manifold"
one() {
  echo "Exportiere $2.stl ..."
  "$OS" $BACKEND -o "../$2.stl" -D "part=\"$1\"" xperia_u_case.scad
}
one calibration 1_kalibrierblende
one front       2_huelle
one back        3_rueckrahmen_mit_fuessen
one plate       komplett_platte
one back_flat   optional_rueckrahmen_ohne_fuesse
one diffuser    optional_led_lichtleiter
echo "Fertig: $(cd .. && pwd)"
