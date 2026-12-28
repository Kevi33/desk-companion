// =====================================================================
//  Desk Companion – Pultgehäuse fürs Elecrow CrowPanel Advance 5" (ESP32-P4)
//
//  Vier Teile:
//    front     Frontschale mit Displayfenster, Seitenwänden und LED-Kanal im Kinn.
//              Die Platine wird von hinten mit 4 Schrauben befestigt.
//    base      Boden und Rückwand in einem Stück. Die zwei Lautsprecher liegen darin
//              mit der Membran nach unten; der Schall tritt vorne und hinten durch den
//              Spalt über dem Tisch aus.
//    diffuser  Milchiger Streifen vor der LED-Leiste (weiß drucken)
//    led_lid   Träger für die LED-Leiste, schließt den Kanal von hinten
//    calibration  dünner Rahmen zum Prüfen von Fenster und Schraublöchern
//    all, all_back, explode  Vorschau
//
//  Alle Maße in mm. Platine, Glas, Löcher und Buchsen stammen aus dem STEP-Modell und der
//  Eagle-Datei von Elecrow (V2.0), die Lautsprecher aus dem AZ-Delivery-Datenblatt.
//
//  Koordinaten der Frontschale („schräg“): Blick von HINTEN, x nach rechts, y nach oben,
//  z von der Sichtseite (0) nach hinten. Genau so liegt sie auch auf dem Druckbett.
//  Der Boden ist in Tischkoordinaten gebaut: x wie oben, y = -Abstand von der Vorderkante,
//  z = Höhe über dem Tisch.
// =====================================================================

/* [Allgemein] */
part = "all";            // [all, all_back, explode, front, base, diffuser, led_lid, calibration]
tilt = 65;               // [60:1:72] Neigung des Displays zum Tisch

/* [Platine – CrowPanel Advance 5"] */
pcb_w = 132;
pcb_h = 80.3;
pcb_t = 1.6;
glass_x = [5.91, 126.61];    // Displayglas, von der linken Platinenkante (Blick von hinten)
glass_y = [2.0, 78.3];       // ab Unterkante Platine
glass_t = 5.7;               // Glas-Vorderseite -> Platine
holes = [[3, 3], [129, 3], [3, 77.3], [129, 77.3]];
active_w = 108;
active_h = 65;
active_cx = 66.0;            // Mitte der aktiven Fläche (aus Glasmitte und Produktfoto, ±0,7 mm)
active_cy = 42.6;
usb_y = [31.5, 48.5];        // USB 2.0, UART0
usb_z = 1.6;                 // Buchsenmitte über der Platinen-Rückseite
power_y = 61.5;
buttons = [[4.2, 33.64], [4.2, 27.14]];   // BOOT, RESET
button_z = 4.5;

/* [Lautsprecher – AZ-Delivery 3 W / 8 Ohm] */
spk_l = 70;
spk_w = 30;
spk_h = 16.5;
spk_hole_l = 62.5;
spk_hole_w = 23.5;
spk_mem = [42, 27.5];        // Oval der Membran
spk_mem_off = 4.7;           // Membran sitzt zur Kabelseite versetzt
spk_play = 0.8;              // Luft in Länge und Breite (Toleranz ±0,5)
spk_mid = 4;                 // Platz zwischen den Lautsprechern (Kabelausgang)
spk_x0 = 39;                 // Vorderkante der Lautsprecher ab Gehäuse-Vorderkante (davor: GPIO-Stecker)

/* [LED-Leiste] */
led_w = 12;                  // Breite des Streifens (10 oder 12 mm)
led_slot_h = 6;              // sichtbarer Lichtstreifen
led_slot_l = 138;            // 20 LEDs bei 144/m = 139 mm

/* [Gehäuse] */
wall = 2.4;
front_t = 2.0;               // Frontblende
win_play = 0.8;              // Fenster je Seite größer als die aktive Fläche
win_chamfer = 1.2;
corner_r = 5;
edge_chamfer = 0.8;
pcb_y = 25;                  // Unterkante Platine
glass_gap = 0.2;
gap_h = 4;                   // Schallspalt unter dem Boden
floor_t = 3;
back_t = 2.4;
fit = 0.3;                   // Spiel zwischen den Teilen
usb_open = [14, 9];          // Öffnung für das Steckergehäuse
pilot = 2.6;                 // Kernloch für selbstschneidende M3
$fn = 48;
eps = 0.01;

// ------------------------------------------------------------------ abgeleitet
a = 90 - tilt;                                   // Rücklage gegen die Senkrechte
sa = sin(a);
ca = cos(a);
CW = 2 * (wall + 2 * fit + spk_l + spk_play) + spk_mid;
CH = pcb_y + pcb_h + 0.5 + wall;
R = spk_x0 + spk_w + spk_play + back_t;          // Tiefe am Tisch
px = (CW - pcb_w) / 2;
z_pf = front_t + glass_gap + glass_t;            // Platine Vorderseite
z_pb = z_pf + pcb_t;                             // Platine Rückseite
floor_y = gap_h + floor_t;

led_in = led_w + 1.2;                            // Kanal innen (hinten, für den Träger)
led_z = 11;                                      // Vorderkante Träger
led_lid_t = 1.6;
led_wall = 1.2;
led_x0 = 4.4;
led_end = led_z + led_lid_t + 0.8;               // Kanal-Hinterkante
led_y0 = 7.6;                                    // Kanal innen unten
led_cy = led_y0 + led_in / 2;
flange_t = 1.0;

rail_w = 7;                                      // schmaler als der Spalt neben der Platine
base_x0 = (led_end + floor_y * sa) / ca + 0.6;   // Vorderkante Boden
col_w = px - 0.5 - wall;                         // Schraubsäulen neben der Platine
col_h = 10;
col_x = wall + col_w / 2;
col_yy = CH - wall - col_h / 2;                  // Säulenmitte (schräg)
function tY(y, X) = (y - X * sa) / ca;           // Höhe über Tisch, wo die Linie y=const die Tiefe X hat
col_Y = tY(col_yy, R - back_t);
fix_X = 26;                                      // Schrauben Boden <-> Schiene
fix_x = wall + 4.5;
spk_cX = spk_x0 + (spk_w + spk_play) / 2;
spk_cx = wall + 2 * fit + (spk_l + spk_play) / 2;

// ------------------------------------------------------------------ Hilfen
module rrect(w, h, r) { translate([r, r]) offset(r) square([w - 2 * r, h - 2 * r]); }
module slot2(l, w) { hull() for (s = [-1, 1]) translate([s * (l - w) / 2, 0]) circle(d = w); }
// Tisch -> schräg und zurück
module to_slant() multmatrix([[1, 0, 0, 0], [0, -sa, ca, 0], [0, -ca, -sa, 0], [0, 0, 0, 1]]) children();
module to_table() multmatrix([[1, 0, 0, 0], [0, -sa, -ca, 0], [0, ca, -sa, 0], [0, 0, 0, 1]]) children();
// Quader in Tischkoordinaten: x, Tiefe X (positiv nach hinten), Höhe Y
module tbox(x, X, Y) translate([x[0], -X[1], Y[0]]) cube([x[1] - x[0], X[1] - X[0], Y[1] - Y[0]]);
module both() { children(); translate([CW, 0, 0]) mirror([1, 0, 0]) children(); }

// ================================================================== Frontschale (schräg)
module outer() {
    intersection() {
        hull() {
            translate([edge_chamfer, edge_chamfer, 0]) linear_extrude(eps) rrect(CW - 2 * edge_chamfer, CH - 2 * edge_chamfer, corner_r - edge_chamfer);
            translate([0, 0, edge_chamfer]) linear_extrude(R + 10) rrect(CW, CH, corner_r);
        }
        to_slant() tbox([-1, CW + 1], [-1, R], [0, CH + 5]);
    }
}

module led_channel_outer() {
    translate([led_x0 - led_wall, led_y0 - led_wall, front_t - eps])
        cube([CW - 2 * led_x0 + 2 * led_wall, led_in + 2 * led_wall, led_end - front_t]);
}
module led_channel_inner() {
    // vorne enger: Auflage für den Träger
    translate([led_x0, led_y0 + 0.5, front_t]) cube([CW - 2 * led_x0, led_in - 1, led_end]);
    translate([led_x0, led_y0, led_z]) cube([CW - 2 * led_x0, led_in, 20]);
}
module led_bumps() {   // halten den Träger, 0,45 mm Überstand
    for (x = [20, CW / 2, CW - 20], s = [0, 1])
        translate([x - 4, s ? led_y0 + led_in + eps : led_y0 - eps, led_z + led_lid_t + 0.4]) rotate([90, 0, 90])
            linear_extrude(8) polygon(s ? [[0, -0.35], [-0.45, 0], [0, 0.4]] : [[0, -0.35], [0.45, 0], [0, 0.4]]);
}

module pcb_boss_cut() {   // Freiraum fürs Glas
    translate([px + glass_x[0] - 0.4, pcb_y + glass_y[0] - 0.4, front_t]) cube([glass_x[1] - glass_x[0] + 0.8, glass_y[1] - glass_y[0] + 0.8, glass_t + 5]);
}
module window() {
    w = active_w + 2 * win_play;
    h = active_h + 2 * win_play;
    translate([px + active_cx, pcb_y + active_cy, 0]) {
        translate([0, 0, -1]) linear_extrude(front_t + 2) translate([-w / 2, -h / 2]) rrect(w, h, 1);
        hull() {
            translate([0, 0, -eps]) linear_extrude(eps) translate([-w / 2 - win_chamfer, -h / 2 - win_chamfer]) rrect(w + 2 * win_chamfer, h + 2 * win_chamfer, 1 + win_chamfer);
            translate([0, 0, win_chamfer]) linear_extrude(eps) translate([-w / 2, -h / 2]) rrect(w, h, 1);
        }
    }
}
module pcb_bosses(z0) {
    difference() {
        for (h = holes) translate([px + h[0], pcb_y + h[1], z0]) cylinder(d = 8, h = z_pf - z0);
        pcb_boss_cut();
    }
}
module pcb_pilots() { for (h = holes) translate([px + h[0], pcb_y + h[1], 1.0]) cylinder(d = pilot, h = 20); }

module side_port(y, z, w, h, r) {   // Öffnung in der Seitenwand mit den USB-Buchsen
    translate([CW - wall - 1, y, z]) rotate([90, 0, 90]) linear_extrude(wall + 2) translate([-w / 2, -h / 2]) rrect(w, h, r);
}

module front() {
    difference() {
        union() {
            difference() {
                outer();
                // Innenraum, hinten und unten offen
                translate([wall, -50, front_t]) cube([CW - 2 * wall, 50 + CH - wall, 200]);
            }
            intersection() {
                outer();
                union() {
                    led_channel_outer();
                    // Schienen: tragen den Boden und stehen auf dem Tisch
                    to_slant() both() tbox([wall - eps, wall + rail_w], [0, R], [0, gap_h]);
                    // Säulen für die Schrauben der Rückwand
                    intersection() {
                        both() translate([wall - eps, CH - wall - col_h, front_t - eps]) cube([col_w, col_h + eps, 200]);
                        to_slant() tbox([-1, CW + 1], [-5, R - back_t], [0, 200]);
                    }
                }
            }
            pcb_bosses(front_t - eps);
        }
        led_channel_inner();
        window();
        pcb_pilots();
        // Lichtschlitz
        translate([CW / 2, led_cy, -1]) linear_extrude(front_t + 2) slot2(led_slot_l, led_slot_h);
        // Schallspalt vorne
        translate([16, -1, -1]) linear_extrude(front_t + 2) offset(-1) offset(1) square([CW - 32, gap_h - 0.4 + 1]);
        // USB-C, Power-Schalter
        for (y = usb_y) side_port(pcb_y + y, z_pb + usb_z, usb_open[0], usb_open[1], 2.5);
        side_port(pcb_y + power_y, z_pb + 3, 8, 6.5, 2);
        to_slant() {
            both() {
                // Rückwand-Schrauben
                translate([col_x, -(R - back_t) - 1, col_Y]) rotate([-90, 0, 0]) cylinder(d = pilot, h = 13);
                // Boden-Schrauben, von unten versenkt
                translate([fix_x, -fix_X, -1]) cylinder(d = 3.4, h = 10);
                translate([fix_x, -fix_X, -eps]) cylinder(d1 = 6.6, d2 = 3.4, h = 1.7);
                // Zugang zu den äußeren Lautsprecher-Schrauben
                for (s = [-1, 1]) translate([spk_cx - spk_hole_l / 2, -(spk_cX + s * spk_hole_w / 2), -1]) cylinder(d = 6.8, h = gap_h + 1.5);
                // Mulden für Klebefüße (Ø 8)
                for (X = [13, spk_cX]) translate([wall + 3.8, -X, -1]) cylinder(d = 8.4, h = 1.8);
            }
        }
    }
    led_bumps();
}

// ================================================================== Boden + Rückwand (Tisch)
module grille() {
    n = 9;
    p = 4.6;
    intersection() {
        slot2(spk_mem[0], spk_mem[1] - 1.5);
        for (i = [-n:n]) translate([i * p, 0]) rotate(90) slot2(spk_mem[1] - 1.5, 2.6);
    }
}
back_top = tY(CH - wall, R) - 0.5;
module base_body() {
    x0 = wall + fit;
    x1 = CW - wall - fit;
    tbox([x0, x1], [base_x0, R], [gap_h, floor_y]);
    // Rückwand; unten bis zur Schienen-Oberkante, damit der Spalt offen bleibt
    tbox([x0, x1], [R - back_t, R], [gap_h, back_top]);
    // Leisten vor den Lautsprechern (Ecken frei für die Laschen)
    both() tbox([spk_cx - 21, spk_cx + 21], [spk_x0 - 1.6, spk_x0], [floor_y - eps, floor_y + 6]);
    // Mitte: Anschlag vorn, Versteifung hinten; dazwischen gehen die Kabel hinaus
    tbox([CW / 2 - 1.7, CW / 2 + 1.7], [spk_x0 - 1.6, spk_x0 + 5], [floor_y - eps, floor_y + 6]);
    translate([CW / 2 - 1.7, 0, 0]) rotate([90, 0, 90]) linear_extrude(3.4)
        polygon([[-R + back_t - eps, floor_y - eps], [-R + back_t + 9, floor_y - eps], [-R + back_t + 9, floor_y + 6], [-R + back_t - eps, floor_y + 40]]);
    // Gewindedome für die Schienen-Schrauben
    both() translate([fix_x, -fix_X, floor_y - eps]) cylinder(d = 8, h = 6);
}
module base() {
    difference() {
        base_body();
        both() {
            translate([spk_cx + spk_mem_off, -spk_cX, 0]) {
                translate([0, 0, gap_h - 1]) linear_extrude(floor_t + 2) grille();
                translate([0, 0, floor_y - 0.8]) linear_extrude(2) slot2(spk_mem[0] + 1.5, spk_mem[1] + 0.5);
            }
            // Lautsprecher-Schrauben von unten, Mutter auf der Lasche
            for (i = [-1, 1], s = [-1, 1]) translate([spk_cx + i * spk_hole_l / 2, -(spk_cX + s * spk_hole_w / 2), gap_h]) {
                translate([0, 0, -1]) cylinder(d = 3.4, h = 10);
                translate([0, 0, -eps]) cylinder(d1 = 6.6, d2 = 3.4, h = 1.7);
            }
            translate([fix_x, -fix_X, gap_h - 1]) cylinder(d = pilot, h = 8);
            // Rückwand-Schrauben
            translate([col_x, -R - 1, col_Y]) rotate([-90, 0, 0]) cylinder(d = 3.4, h = 10);
            translate([col_x, -R - eps, col_Y]) rotate([-90, 0, 0]) cylinder(d1 = 6.6, d2 = 3.4, h = 1.7);
        }
        // Lüftung
        for (i = [-6:6]) translate([CW / 2 + i * 7, -R - 1, 58]) rotate([-90, 0, 0]) linear_extrude(back_t + 2) rotate(90) slot2(28, 3);
        // BOOT und RESET mit einem Stift erreichbar
        for (i = [0, 1]) {
            y = pcb_y + buttons[i][1];
            z = z_pb + button_z;
            bX = z * ca + y * sa;
            bY = y * ca - z * sa;
            hY = [34.5, 27.6][i];
            hull() for (t = [0.8, 1.2]) translate([px + buttons[i][0], -bX - t * (R - back_t / 2 - bX), bY + t * (hY - bY)]) sphere(d = 4.4);
        }
        // Beschriftung neben den Tastenlöchern
        for (i = [0, 1]) translate([px + buttons[i][0] + 5, -R + 0.5, [34.5, 27.6][i]]) rotate([90, 0, 0])
            linear_extrude(2) text(["BOOT", "RESET"][i], size = 3.6, valign = "center", font = "Liberation Sans:style=Bold");
    }
}

// ================================================================== Kleinteile
module diffuser() {   // Flansch aufs Bett, sichtbare Fläche oben
    linear_extrude(flange_t) translate([-(led_slot_l + 3) / 2, -(led_in - 1.6) / 2]) rrect(led_slot_l + 3, led_in - 1.6, 1);
    linear_extrude(flange_t + front_t) slot2(led_slot_l - 0.4, led_slot_h - 0.4);
}
module led_lid() {
    l = CW - 2 * led_x0 - 0.8;
    difference() {
        translate([-l / 2, -(led_in - 0.4) / 2, 0]) cube([l, led_in - 0.4, led_lid_t]);
        for (s = [-1, 1]) translate([s * l / 2 - 2.5, -3.5, -1]) cube([5, 7, 5]);   // Kabel
    }
}
module calibration() {
    m = 6;
    difference() {
        union() {
            linear_extrude(1.2) translate([px - m + 3, pcb_y - m + 3]) rrect(pcb_w + 2 * m - 6, pcb_h + 2 * m - 6, 4);
            pcb_bosses(1.2 - eps);
        }
        window();
        for (h = holes) translate([px + h[0], pcb_y + h[1], -1]) cylinder(d = pilot, h = 20);
    }
}

// ================================================================== Vorschau
module dummy_board() {
    translate([px, pcb_y, 0]) {
        color("#111") translate([glass_x[0], glass_y[0], front_t + glass_gap]) cube([glass_x[1] - glass_x[0], glass_y[1] - glass_y[0], glass_t]);
        color("#5a8ec2") translate([active_cx - active_w / 2, active_cy - active_h / 2, front_t + glass_gap - 0.05]) cube([active_w, active_h, 0.1]);
        color("#1d3b2a") translate([0, 0, z_pf]) cube([pcb_w, pcb_h, pcb_t]);
        color("#bbb") for (y = usb_y) translate([124.6, y - 4.5, z_pb]) cube([7.3, 9, 3.2]);
        color("#ddd") for (x = [15, 35]) translate([x, 70.8, z_pb]) cube([12, 6.4, 8]);                 // UART1, I2C1
        color("#ddd") for (x = [30.5, 88, 104]) translate([x, 2.1, z_pb]) cube([8, 8.5, 5.6]);          // SPK-R, BAT, SPK-L
        color("#222") translate([45.6, 4, z_pb]) cube([20, 5.2, 16.5]);                                 // GPIO mit Dupont-Steckern
        color("#ddd") translate([126, 9.5, z_pb]) cube([5.9, 15, 7.8]);                                 // UART3
    }
}
module dummy_speakers() {
    color("#333") both() difference() {
        tbox([spk_cx - spk_l / 2, spk_cx + spk_l / 2], [spk_cX - spk_w / 2, spk_cX + spk_w / 2], [floor_y, floor_y + spk_h]);
        for (i = [-1, 1], s = [-1, 1]) translate([spk_cx + i * 31.5, -(spk_cX + s * 11.8), 0]) {
            translate([-4, -4, floor_y + 3.4]) cube([8, 8, 30]);
            cylinder(d = 3.2, h = 40);
        }
    }
}
module assembly(d = 0) {   // d > 0: Explosionsansicht
    to_table() {
        color("#E8692C") front();
        translate([0, 0, d * 0.7]) dummy_board();
        color("#f4f4f4") translate([CW / 2, led_cy, front_t + flange_t - d * 0.4]) mirror([0, 0, 1]) diffuser();
        color("#999") translate([CW / 2, led_cy, led_z + d * 0.45]) led_lid();
    }
    translate([0, -d * 2.2, 0]) {
        color("#C9561F") base();
        translate([0, 0, d]) dummy_speakers();
    }
}

if (part == "front") front();
else if (part == "base") translate([0, 0, -gap_h]) base();
else if (part == "diffuser") diffuser();
else if (part == "led_lid") led_lid();
else if (part == "calibration") calibration();
else if (part == "explode") assembly(45);
else assembly();

echo(breite = CW, tiefe = R, hoehe = CH * ca, front_hoehe = CH);
