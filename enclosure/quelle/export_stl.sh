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
  out="$2"; part="$1"; shift 2
  "$OS" $BACKEND -o "../$out.stl" -D "part=\"$part\"" "$@" xperia_u_case.scad
}
one calibration 1_kalibrierblende
one front       2_huelle
one back        3_rueckrahmen_mit_fuessen
one plate       komplett_platte
one back_flat   optional_rueckrahmen_ohne_fuesse
one diffuser    optional_led_lichtleiter
one front       2_huelle_ohne_schlitz        -D led_slot=false
one plate       komplett_platte_ohne_schlitz -D led_slot=false
echo "Fertig: $(cd .. && pwd)"
