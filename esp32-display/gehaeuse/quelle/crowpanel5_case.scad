// =====================================================================
//  Desk Companion – Pultgehäuse fürs Elecrow CrowPanel Advance 5" (ESP32-P4)
//
//  Vier Teile, alles geklemmt, keine Schrauben und kein Kleber:
//    front     Frontschale mit Displayfenster, Seitenwänden und LED-Kanal im Kinn.
//              Die Platine wird oben unter drei Nasen geschoben und unten auf zwei Zapfen gedrückt.
//    base      Boden und Rückwand in einem Stück, wird von hinten eingeschoben. Vier federnde
//              Zungen in der Rückwand rasten in den Seitenwänden ein, zwei Stützen halten die
//              Platine unten auf den Zapfen. Die Lautsprecher klicken mit der Membran nach unten
//              ein; der Schall tritt vorne und hinten durch den Spalt über dem Tisch aus.
//              Das USB-C-Kabel (90°-Stecker) läuft innen und kommt hinten durch eine Kerbe heraus.
//    diffuser  Milchiger Streifen vor der LED-Leiste (weiß drucken)
//    led_lid   Träger für die LED-Leiste, rastet von hinten im Kanal ein
//    calibration  dünner Rahmen zum Prüfen von Fenster und Zapfen
//    all, explode  Vorschau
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
part = "all";            // [all, explode, front, base, diffuser, led_lid, calibration]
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
buttons = [[4.2, 33.64], [4.2, 27.14]];   // BOOT, RESET
button_z = 4.5;

/* [Lautsprecher – AZ-Delivery 3 W / 8 Ohm] */
spk_l = 70;
spk_w = 30;
spk_h = 16.5;
spk_mem = [42, 27.5];        // Oval der Membran
spk_mem_off = 4.7;           // Membran sitzt zur Kabelseite versetzt
spk_play = 0.8;              // Luft in Länge und Breite (Toleranz ±0,5)
spk_mid = 4;                 // Platz zwischen den Lautsprechern (Kabelausgang)
spk_clip_h = 15.9;           // Höhe, ab der die Klemmschrägen greifen (größer = lockerer)
spk_x0 = 39;                 // Vorderkante der Lautsprecher ab Gehäuse-Vorderkante (davor: GPIO-Stecker)

/* [LED-Leiste] */
led_w = 12;                  // Breite des Streifens (10 oder 12 mm)
led_slot_h = 6;              // sichtbarer Lichtstreifen
led_slot_l = 140;            // 20 LEDs bei 144/m = 139 mm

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
lip = 1.6;                   // Rand der Seitenwände hinter der Rückwand (hält die Rastzungen)
snap = 0.9;                  // Eingriff der Rastzungen

/* [USB-C-Kabel] */
usb_room = 12;               // Platz innen neben der Platine für den 90°-Stecker
usb_side = false;            // true: zusätzlich Öffnungen in der Seitenwand für gerade Stecker
usb_open = [14, 9];
cable_w = 11;                // Kerbe in der Rückwand für das Flachkabel
cable_t = 4;
$fn = 48;
eps = 0.01;

// ------------------------------------------------------------------ abgeleitet
a = 90 - tilt;                                   // Rücklage gegen die Senkrechte
sa = sin(a);
ca = cos(a);
CW = pcb_w + 2 * (usb_room + wall);
CH = pcb_y + pcb_h + 0.5 + wall;
Xi = spk_x0 + spk_w + spk_play;                  // Rückwand innen
Xr = Xi + back_t;                                // Rückwand außen
R = Xr + lip;                                    // Tiefe am Tisch
px = (CW - pcb_w) / 2;
z_pf = front_t + glass_gap + glass_t;            // Platine Vorderseite
z_pb = z_pf + pcb_t;                             // Platine Rückseite
floor_y = gap_h + floor_t;

led_in = led_w + 1.2;                            // Kanal innen (hinten, für den Träger)
led_z = 11;                                      // Vorderkante Träger
led_lid_t = 1.6;
led_wall = 1.2;
led_x0 = wall + 4.2;                             // innerhalb der Schienen, sonst ginge der Träger nicht hinein
led_end = led_z + led_lid_t + 0.8;               // Kanal-Hinterkante
led_y0 = 7.6;                                    // Kanal innen unten
led_cy = led_y0 + led_in / 2;
flange_t = 1.0;

rail_w = 3.5;
base_x0 = (led_end + floor_y * sa) / ca + 0.6;   // Vorderkante Boden
function tY(y, X) = (y - X * sa) / ca;           // Höhe über Tisch, wo die Linie y=const die Tiefe X hat
spk_cX = spk_x0 + (spk_w + spk_play) / 2;
spk_cx = CW / 2 - spk_mid / 2 - (spk_l + spk_play) / 2;
xe = wall + fit;                                 // Seitenkante der Rückwand
arm_t = 1.8;                                     // Rastzungen: Dicke, Schlitz
arm_s = 1.6;
arm_up = [46, 68];                               // obere Zunge: Wurzel, Spitze (Höhe über Tisch)
arm_lo = [25, floor_y + 1.2];                    // untere Zunge
hook_up = [59, 66.5];                            // Haken daran
hook_lo = [floor_y + 1.6, floor_y + 8.6];
cable_y = 30;                                    // Unterkante Kabelkerbe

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
module bump_pair(y0, h, z) {   // kleine Rastkeile oben und unten im Kanal
    for (x = [CW * 0.15, CW * 0.38, CW * 0.62, CW * 0.85], s = [0, 1])
        translate([x - 4, s ? y0 + h + eps : y0 - eps, z]) rotate([90, 0, 90])
            linear_extrude(8) polygon(s ? [[0, 0], [-0.45, 0.35], [0, 0.9]] : [[0, 0], [0.45, 0.35], [0, 0.9]]);
}
module led_bumps() {
    bump_pair(led_y0, led_in, led_z + led_lid_t + 0.1);
    bump_pair(led_y0 + 0.5, led_in - 1, front_t + flange_t + 0.1);   // halten den Diffusor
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
module pcb_pins() {   // unten: Zapfen durch die Platinenlöcher
    for (h = [holes[0], holes[1]]) translate([px + h[0], pcb_y + h[1], z_pf - eps]) {
        cylinder(d = 2.9, h = pcb_t - 0.4);
        translate([0, 0, pcb_t - 0.4]) cylinder(d1 = 2.9, d2 = 1.9, h = 0.5);
    }
}
module pcb_lugs() {   // oben: Nasen an der Decke, die Platine liegt an der 45°-Schräge an
    y = CH - wall;
    z = z_pb + 0.1 - 0.5;
    for (x = [20, 66, 108]) translate([px + x - 6, 0, 0]) rotate([90, 0, 90])
        linear_extrude(12) polygon([[y + eps, z], [y - 1.9, z + 1.9], [y - 1.9, z + 2.6], [y + eps, z + 4.5]]);
}

module side_port(y, z, w, h, r) {   // Öffnung in der Seitenwand mit den USB-Buchsen
    translate([CW - wall - 1, y, z]) rotate([90, 0, 90]) linear_extrude(wall + 2) translate([-w / 2, -h / 2]) rrect(w, h, r);
}

// Rasttasche in der Seitenwand (links; rechts per both())
module latch_pocket(Y) { tbox([wall - 1.3, wall + 1], [Xi - 0.6, Xr + 0.1], [Y[0] - 0.7, Y[1] + 0.7]); }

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
                    to_slant() both() {
                        // Schienen: tragen den Boden und stehen auf dem Tisch
                        tbox([wall - eps, wall + rail_w], [0, R], [0, gap_h]);
                        // Leisten über dem Boden: er kann vorne nicht abheben
                        hull() {
                            tbox([wall - eps, wall + eps], [base_x0 - 5, 35], [floor_y + 0.25, floor_y + 2.4]);
                            tbox([wall - eps, wall + 2.6], [base_x0 + 1, 33], [floor_y + 0.25, floor_y + 2]);
                        }
                        // Anschläge für die Rückwand
                        for (Y = [[38, 43], [70, 74]]) translate([0, 0, Y[0]]) linear_extrude(Y[1] - Y[0])
                            polygon([[wall - eps, -(Xi - 7)], [wall + 3.2, -(Xi - 2)], [wall + 3.2, -Xi], [wall - eps, -Xi]]);
                    }
                    pcb_lugs();
                }
            }
            pcb_bosses(front_t - eps);
            pcb_pins();
        }
        led_channel_inner();
        window();
        // Lichtschlitz
        translate([CW / 2, led_cy, -1]) linear_extrude(front_t + 2) slot2(led_slot_l, led_slot_h);
        // Schallspalt vorne
        translate([16, -1, -1]) linear_extrude(front_t + 2) offset(-1) offset(1) square([CW - 32, gap_h - 0.4 + 1]);
        if (usb_side) for (y = usb_y) side_port(pcb_y + y, z_pb + usb_z, usb_open[0], usb_open[1], 2.5);
        to_slant() both() { latch_pocket(hook_up); latch_pocket(hook_lo); }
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
// Haken einer Rastzunge: vorn flach ansteigend, hinten gerade, unten angeschrägt
module latch_hook(Y) {
    o = fit + snap;
    prof = [[xe + eps, -Xi], [xe - o, -(Xr - 0.8)], [xe - o, -Xr], [xe + eps, -Xr]];
    hull() {
        translate([0, 0, Y[0] + o]) linear_extrude(Y[1] - Y[0] - o) polygon(prof);
        translate([xe, -Xr, Y[0]]) cube([eps, back_t, eps]);
    }
}
module latch_cut() {   // Schlitze, die die Zungen freistellen
    x = [xe + arm_t, xe + arm_t + arm_s];
    tbox(x, [Xi - 1, Xr + 1], [arm_up[0], arm_up[1] + 1.2]);
    tbox([-1, x[1]], [Xi - 1, Xr + 1], [arm_up[1], arm_up[1] + 1.2]);
    tbox(x, [Xi - 1, Xr + 1], [floor_y, arm_lo[0]]);
    tbox([-1, x[1]], [Xi + eps, Xr + 1], [floor_y, arm_lo[1]]);
}
// Klemme am Lautsprecher, Profil (Abstand von der Anlagefläche, Höhe)
module clip_nose() { polygon([[-eps, spk_clip_h], [1.4, spk_clip_h + 1.4], [1.4, spk_clip_h + 1.9], [-eps, spk_clip_h + 4.4]]); }
module speaker_clips() {
    both() {
        // vorn zwei federnde Arme
        for (x = [-22, 9]) translate([spk_cx + x - 5, -spk_x0, floor_y - eps]) rotate([90, 0, 90]) linear_extrude(10) {
            translate([0, 0]) square([1.5, spk_clip_h + 3.4]);
            polygon([[1.4, 0], [3.5, 0], [1.4, 2.5]]);
            mirror([1, 0]) clip_nose();
        }
        // hinten feste Nase an der Rückwand
        translate([spk_cx - 25, -Xi, floor_y]) rotate([90, 0, 90]) linear_extrude(50) clip_nose();
        // außen Anschläge an den Ecken
        for (X = [[spk_x0 + 0.5, spk_x0 + 6], [Xi - 6, Xi + eps]])
            tbox([spk_cx - (spk_l + spk_play) / 2 - 1.8, spk_cx - (spk_l + spk_play) / 2], X, [floor_y - eps, floor_y + 6]);
        // Leiste vorn zwischen den Armen
        tbox([spk_cx - 11, spk_cx - 2], [spk_x0 - 1.5, spk_x0], [floor_y - eps, floor_y + 5]);
    }
    // Mitte: Anschlag vorn, Versteifung hinten; dazwischen gehen die Kabel hinaus
    tbox([CW / 2 - 1.7, CW / 2 + 1.7], [spk_x0 - 1.6, spk_x0 + 5], [floor_y - eps, floor_y + 6]);
    translate([CW / 2 - 1.7, 0, 0]) rotate([90, 0, 90]) linear_extrude(3.4)
        polygon([[-Xi - eps, floor_y - eps], [-Xi + 9, floor_y - eps], [-Xi + 9, floor_y + 6], [-Xi - eps, floor_y + 40]]);
}
// Stützen vom Boden bis an die Platinen-Rückseite (untere Ecken)
module pcb_posts() {
    zc = z_pb + 0.15;
    for (x = [px + 0.8, px + pcb_w - 5.8]) intersection() {
        to_table() translate([x, 0, 0]) rotate([90, 0, 90]) linear_extrude(5)
            polygon([[pcb_y + 0.6, zc], [pcb_y + 5.5, zc], [pcb_y + 5.5, zc + 60], [-40, zc + 60], [-40, 14.4], [pcb_y - 2.4, 14.4]]);
        tbox([0, CW], [0, 33], [floor_y - eps, 60]);
    }
}
module base() {
    difference() {
        union() {
            tbox([xe, CW - xe], [base_x0, Xr], [gap_h, floor_y]);
            // Rückwand; unten bis zur Schienen-Oberkante, damit der Spalt offen bleibt
            tbox([xe, CW - xe], [Xi, Xr], [gap_h, back_top]);
            both() { latch_hook(hook_up); latch_hook(hook_lo); }
            speaker_clips();
            pcb_posts();
        }
        both() {
            translate([spk_cx + spk_mem_off, -spk_cX, 0]) {
                translate([0, 0, gap_h - 1]) linear_extrude(floor_t + 2) grille();
                translate([0, 0, floor_y - 0.8]) linear_extrude(2) slot2(spk_mem[0] + 1.5, spk_mem[1] + 0.5);
            }
            latch_cut();
        }
        // Kabelkerbe, zur Seite offen: Kabel einlegen, dann Boden einschieben
        hull() {
            tbox([CW - xe - cable_w, CW], [Xi - 1, Xr + 1], [cable_y + 1, cable_y + cable_t - 1]);
            tbox([CW - xe - cable_w + 1, CW], [Xi - 1, Xr + 1], [cable_y, cable_y + cable_t]);
        }
        // Lüftung
        for (i = [-6:6]) translate([CW / 2 + i * 7, -R - 1, 58]) rotate([-90, 0, 0]) linear_extrude(10) rotate(90) slot2(28, 3);
        // BOOT und RESET mit einem Stift erreichbar
        for (i = [0, 1]) {
            y = pcb_y + buttons[i][1];
            z = z_pb + button_z;
            bX = z * ca + y * sa;
            bY = y * ca - z * sa;
            hY = [35, 28.2][i];
            hull() for (t = [0.88, 1.12]) translate([px + buttons[i][0], -bX - t * (Xi + back_t / 2 - bX), bY + t * (hY - bY)]) sphere(d = 4.4);
            translate([px + buttons[i][0] + 5, -Xr + 0.5, hY]) rotate([90, 0, 0])
                linear_extrude(2) text(["BOOT", "RESET"][i], size = 3.6, valign = "center", font = "Liberation Sans:style=Bold");
        }
    }
}

// ================================================================== Kleinteile
module diffuser() {   // Flansch aufs Bett, sichtbare Fläche oben
    linear_extrude(flange_t) translate([-(led_slot_l + 3) / 2, -(led_in - 1.3) / 2]) rrect(led_slot_l + 3, led_in - 1.3, 1);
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
    }
    pcb_pins();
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
        color("#fff") translate([132.2, usb_y[1] - 19, z_pb + usb_z - 3.3]) cube([10.9, 24, 6.6]);        // 90°-Stecker an UART0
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
