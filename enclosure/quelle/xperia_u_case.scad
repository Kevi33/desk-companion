// =====================================================================
//  Desk Companion – minimalistische Hülle für das Sony Xperia U (ST25i)
//
//  Zwei Teile, keine Schrauben:
//    front   Hülle mit Frontblende: nur das Display und die LED-Leiste sind sichtbar.
//            Das Handy sitzt oben bündig, unten bleibt ein Kinn für den USB-Stecker.
//            Oben 2 feste Nasen (Rahmen dort zuerst einhaken), unten 2 federnde
//            Rastzungen (Rahmen eindrücken, bis es klickt).
//    back    Offener Rückrahmen (fast komplett frei) mit 4 Dreiecksfüßen:
//            2 fürs Querformat (Kabel unten), je 1 für beide Hochformat-Richtungen.
//    back_flat  Rückrahmen ohne Füße (liegend/Wand)
//    calibration, diffuser, plate (front + back auf einer Platte), all (Vorschau)
//
//  Alle Maße in mm. Positionen am Handy aus Sonys maßstäblichen Renderings
//  im offiziellen White Paper vermessen (±0,7 mm).
// =====================================================================

/* [Allgemein] */
part = "all";            // [all, all_hoch_links, all_hoch_rechts, front, back, back_flat, calibration, diffuser, plate]
tilt = 60;               // [55:1:80] Neigung Display zum Tisch (alle Standrichtungen)

/* [Handy – Sony Xperia U] */
phone_l = 112.0;
phone_w = 54.0;
phone_t = 12.0;
disp_w = 77.5;           // aktive Fläche (Querformat)
disp_h = 43.6;
disp_from_top = 11.6;    // Oberkante Handy -> aktive Fläche
disp_from_side = (54.0 - 43.6) / 2;
led_from_bottom = 11.3;  // Unterkante Handy -> Mitte transparentes Band (Band ~2,8 mm hoch)
// Tasten an der rechten Längsseite (im Querformat oben), ab Oberkante Handy:
btn_power = [9.1, 18.0];
btn_volume = [37.4, 62.8];
btn_camera = [81.0, 89.8];

/* [Hülle] */
clear = 0.3;             // Spiel rundum ums Handy
wall = 1.8;              // Wandstärke
front_t = 1.6;           // Frontblende
chin = 13;               // Platz unter dem Handy für den Micro-USB-Stecker
corner_r = 3;            // Außenradius
edge_chamfer = 0.6;      // Fase an der Vorderkante
disp_overlap = 0.6;      // Blende überdeckt die aktive Fläche je Seite
window_chamfer = 1.0;    // 45°-Fase am Displayfenster
led_slot = true;         // false: geschlossene Front ohne LED-Schlitz (z. B. ohne Root -> LEDs bleiben aus)
led_slot_w = 2.4;        // schmaler Lichtschlitz vorne
led_slot_len = 40;
led_side_slot = true;    // LED-Band auch an der Oberkante sichtbar (nur mit led_slot)
cable_notch = true;      // Kerbe unten rechts hinten für das Kabel
diffuser_pocket = true;

/* [Rückrahmen & Haken] */
frame_t = 2.0;           // Dicke Rückrahmen
frame_gap = 0.2;         // Spiel Rahmen <-> Wand
z_gap = 0.3;             // Luft zwischen Handy-Rückseite und Rahmen (wackelt es: Klebeband auf die Streben)
hook_h = 1.2;            // Platz für die Haken hinter dem Rahmen
hook_p = 0.8;            // Hakentiefe ab Wand (greift hook_p - frame_gap über den Rahmen)
hook_clear = 0.1;        // Luft zwischen Rahmen-Rückseite und Hakenkante (sicheres Einrasten)
tab_w = 10;              // Breite eines Hakens / einer Nase
tab_len = 12;            // federnde Länge der unteren Rastzungen (Schlitztiefe)
chin_block = 10;         // Auflage im Kinn an beiden Handy-Enden
ring_w = 4;              // Randbreite des Rahmens
bar_w = 6;               // Breite der Streben (tragen die Füße)

/* [Füße] */
foot_len = 40;           // Aufstandslänge auf dem Tisch
foot_t = 3.5;            // Dicke der Dreiecke
foot_x = 27;             // Abstand der Querformat-Füße vom Rand (rechts)
foot_x_l = 31;           // linker Querformat-Fuß: weiter innen, damit das Kabel daneben Platz hat

/* [USB-Winkelstecker] */
// Der Micro-USB-Port sitzt an der Unterkante nahe der Hörmuschel (Frontansicht links).
// Ein 90°-Stecker mit Kabel nach hinten: Kopf ~10,7 mm breit, Knickschutz Ø ~8 mm.
// Der Stecker drückt die linke untere Rastzunge nach außen, dieser Haken greift also nicht
// zuverlässig. Der Rückrahmen ist dort deshalb bis zur Kante offen und liegt flach auf;
// er hält an den zwei oberen Nasen und der rechten unteren Rastzunge.
usb_cutout = true;
usb_strip = 0;           // > 0: Reststeg unten im Rahmen stehen lassen (mm)

/* [Hidden] */
$fn = 40;
eps = 0.01;

// ------------------------------------------------------------------ abgeleitet
pocket_l = phone_l + 2 * clear;
pocket_w = phone_w + 2 * clear;
CX = 2 * wall + pocket_l;
CY = wall + chin + pocket_w + wall;
T = front_t + phone_t + z_gap + frame_t + hook_h;     // Tiefe der Hülle
z_ff = front_t + phone_t + z_gap;                     // Rahmen-Vorderseite
z_fb = z_ff + frame_t;                                // Rahmen-Rückseite (Hakenkante)
px0 = wall;
py0 = wall + chin;
ph_x = px0 + clear;                                    // Handy-Oberkante (Querformat links)
ph_y = py0 + clear;
win_x0 = ph_x + disp_from_top + disp_overlap;
win_y0 = ph_y + disp_from_side + disp_overlap;
win_w = disp_w - 2 * disp_overlap;
win_h = disp_h - 2 * disp_overlap;
led_x = ph_x + phone_l - led_from_bottom;
led_y = ph_y + phone_w / 2;
fx0 = wall + frame_gap;                                // Rahmen-Umriss
fy0 = wall + frame_gap;
fw = CX - 2 * fx0;
fh = CY - 2 * fy0;
y_cog = ph_y + phone_w / 2;                            // Höhe der Hochformat-Füße (Schwerpunkt)
// Haken: [Wand (0 = unten, 1 = oben), x-Mitte]
//  unten: federnde Zungen zwischen Kinn-Auflage und Fuß (Schlitze links/rechts)
//  oben:  feste Nasen mittig zwischen den Tastenkerben (die Wandstücke federn ohnehin)
tab_bx = px0 + chin_block + 1.5 + tab_w / 2;
tabs = [[0, tab_bx], [0, CX - tab_bx],
        [1, ph_x + (btn_power[1] + btn_volume[0]) / 2], [1, ph_x + (btn_volume[1] + btn_camera[0]) / 2]];
assert(min(foot_x, foot_x_l) - foot_t / 2 > tab_bx + tab_w / 2 + 1, "Querformat-Fuß kollidiert mit unterem Haken");
assert(hook_p - frame_gap >= 0.5, "Haken greifen zu wenig über den Rahmen");

echo(str("Hülle: ", CX, " x ", CY, " x ", T, " mm"));

// ------------------------------------------------------------------ Grundformen
module rrect(x, y, r) {
    r2 = max(0.01, min(r, x / 2 - eps, y / 2 - eps));
    translate([r2, r2]) offset(r = r2) square([x - 2 * r2, y - 2 * r2]);
}

module outer_body(h) {
    hull() {
        linear_extrude(eps) offset(delta = -edge_chamfer) rrect(CX, CY, corner_r);
        translate([0, 0, edge_chamfer]) linear_extrude(h - edge_chamfer) rrect(CX, CY, corner_r);
    }
}

module chamfered_hole(x, y, w, h, r, depth, ch) {
    hull() {
        translate([x - ch, y - ch, -eps]) linear_extrude(eps) rrect(w + 2 * ch, h + 2 * ch, r + ch);
        translate([x, y, ch]) linear_extrude(depth) rrect(w, h, r);
    }
}

// ================================================================== HÜLLE (front)
module front_fvc() {
    difference() {
        union() {
            difference() {
                outer_body(T);
                translate([wall, wall, front_t]) linear_extrude(T) rrect(CX - 2 * wall, CY - 2 * wall, corner_r - wall);
            }
            // Auflage im Kinn: nur an den beiden Handy-Enden -> dazwischen ist Platz für den Stecker
            // (je 0,5 mm in Wand und Blende eingebettet -> keine deckungsgleichen Flächen im Netz)
            for (x = [px0 - 0.5, px0 + pocket_l - chin_block])
                translate([x, wall - 0.5, front_t - 0.5]) cube([chin_block + 0.5, chin + 0.5, phone_t + 0.5]);
            // Schnapphaken (Innenseite, über der Rahmen-Rückseite)
            for (tb = tabs) hook(tb[0], tb[1]);
        }
        // Displayfenster (rahmenlos) und Lichtschlitz
        chamfered_hole(win_x0, win_y0, win_w, win_h, 0.6, front_t + 1, min(window_chamfer, front_t - 0.4));
        if (led_slot)
            chamfered_hole(led_x - led_slot_w / 2, led_y - led_slot_len / 2, led_slot_w, led_slot_len, led_slot_w / 2 - eps,
                           front_t + 1, min(0.8, front_t - 0.5));
        if (led_slot && diffuser_pocket)
            translate([led_x - led_slot_w / 2 - 2, led_y - led_slot_len / 2 - 2, front_t - 0.8])
                cube([led_slot_w + 4, led_slot_len + 4, 1]);
        // Tasten an der Oberkante freistellen (nichts drückt drauf, Power bleibt erreichbar)
        for (b = [btn_power, btn_volume, btn_camera])
            translate([ph_x + b[0] - 1, CY - wall - 1, front_t + 2.2]) cube([b[1] - b[0] + 2, wall + 2, T]);
        // LED-Band seitlich sichtbar
        if (led_slot && led_side_slot)
            translate([led_x - led_slot_w / 2, CY - wall - 1, front_t + 3]) cube([led_slot_w, wall + 2, phone_t - 5]);
        // Schlitze links/rechts neben den unteren Haken -> federnde Rastzungen
        for (tb = tabs) if (tb[0] == 0)
            for (sx = [tb[1] - tab_w / 2 - 1, tb[1] + tab_w / 2]) translate([sx, -1, T - tab_len]) cube([1, wall + 2, tab_len + 1]);
        // Kabel nach unten hinten rechts
        if (cable_notch) translate([CX - foot_x - bar_w / 2 - 11, -1, T - 7]) cube([9, wall + 2, 8]);
    }
}

// Haken an einer Längswand: Fangkante bei z_fb, Einführschräge bis knapp unter die Oberkante.
// Etwas schmaler als die Zunge und in die Wand eingebettet -> sauberes, geschlossenes Netz.
module hook(side, xc) {
    yi = side == 0 ? wall : CY - wall;       // Wand-Innenseite
    dir = side == 0 ? 1 : -1;                 // Richtung ins Innere
    w = tab_w - 0.6;
    translate([xc - w / 2, 0, 0]) rotate([90, 0, 90]) linear_extrude(w)
        polygon([[yi - dir * 0.6, z_fb + hook_clear], [yi + dir * hook_p, z_fb + hook_clear],
                 [yi + dir * hook_p, z_fb + hook_clear + 0.2],
                 [yi - dir * 0.1, T - 0.05], [yi - dir * 0.6, T - 0.05]]);
}

// ================================================================== RÜCKRAHMEN (back)
module frame_fvc() {
    translate([0, 0, z_ff]) linear_extrude(frame_t) difference() {
        translate([fx0, fy0]) rrect(fw, fh, max(0.5, corner_r - wall - frame_gap));
        // große Öffnungen: alles außer Rand, zwei senkrechten und einer waagrechten Strebe
        xs = [fx0 + ring_w, foot_x_l - bar_w / 2, foot_x_l + bar_w / 2, CX - foot_x - bar_w / 2,
              CX - foot_x + bar_w / 2, fx0 + fw - ring_w];
        ys = [fy0 + ring_w, y_cog - bar_w / 2, y_cog + bar_w / 2, fy0 + fh - ring_w];
        for (i = [0, 2, 4]) for (j = [0, 2])
            translate([xs[i], ys[j]]) rrect(xs[i + 1] - xs[i], ys[j + 1] - ys[j], 2);
        // unten in der Mitte offen: dort geht das Kabel nach hinten raus
        translate([xs[2], fy0 - 1]) square([xs[3] - xs[2], ring_w + 1 + 2]);
        // USB-Stecker (links unten): Fach nach unten verlängern, ohne Steg bis durch die Kante
        if (usb_cutout) {
            y0 = usb_strip > 0 ? fy0 + usb_strip : fy0 - 1;
            translate([xs[0], y0]) rrect(xs[1] - xs[0], ys[1] - y0, 1);
        }
    }
}

// Dreieck senkrecht zur Rückseite. u = Richtung entlang der Rückseite ab der Standkante,
// Unterkante liegt exakt auf der Tischebene (Standkante = Hinterkante der Hülle bei z = T).
module foot_profile(u0, u1) {
    fu = foot_len * cos(tilt);
    fz = T + foot_len * sin(tilt);
    polygon([[u0, z_ff + eps], [u1, z_ff + eps], [fu + 3, fz], [fu, fz], [u0, T + u0 * tan(tilt)]]);
}

module feet_fvc() {
    // Querformat (Kabel unten): zwei Dreiecke links und rechts
    for (x = [foot_x_l, CX - foot_x])
        translate([x - foot_t / 2, 0, 0]) rotate([90, 0, 90]) linear_extrude(foot_t) foot_profile(fy0, 50);
    // Hochformat, beide Richtungen: je ein Dreieck an linker und rechter Schmalseite
    portrait_foot();
    translate([CX, 0, 0]) mirror([1, 0, 0]) portrait_foot();
}

module portrait_foot() {
    translate([0, y_cog + foot_t / 2, 0]) rotate([90, 0, 0]) linear_extrude(foot_t)
        foot_profile(fx0, foot_x - bar_w / 2 - 0.5);
}

module back_fvc(with_feet = true) {
    union() {
        frame_fvc();
        if (with_feet) feet_fvc();
    }
}

// ================================================================== Zubehör
module calibration_fvc() {
    difference() {
        linear_extrude(1.2) rrect(CX, CY, corner_r);
        translate([win_x0, win_y0, -1]) linear_extrude(4) rrect(win_w, win_h, 0.6);
        if (led_slot)
            translate([led_x - led_slot_w / 2, led_y - led_slot_len / 2, -1]) linear_extrude(4) rrect(led_slot_w, led_slot_len, 1.1);
        translate([0, 0, 0.6]) linear_extrude(1) difference() {      // Handy-Umriss als Rille
            translate([ph_x - 0.3, ph_y - 0.3]) rrect(phone_l + 0.6, phone_w + 0.6, 5);
            translate([ph_x + 0.3, ph_y + 0.3]) rrect(phone_l - 0.6, phone_w - 0.6, 4.4);
        }
    }
}

module diffuser() {
    linear_extrude(0.8) rrect(led_slot_w + 3.6, led_slot_len + 3.6, 1);
    translate([1.95, 1.95, 0]) linear_extrude(0.8 + front_t - 0.3)
        rrect(led_slot_w - 0.3, led_slot_len - 0.3, (led_slot_w - 0.3) / 2 - eps);
}

// ================================================================== Spiegelung & Druck
// Maße oben gelten in Frontansicht (X nach rechts, Hörmuschel links, USB unten).
// OpenSCAD blickt von hinten (rechtshändig) -> an X spiegeln, damit die Teile stimmen.
module asview() { translate([CX, 0, 0]) mirror([1, 0, 0]) children(); }

module front_print() { asview() front_fvc(); }                         // Sichtseite aufs Bett
module back_print(with_feet = true) { translate([0, 0, -z_ff]) asview() back_fvc(with_feet); } // Innenseite aufs Bett

module phone_dummy() {
    color("#222", 0.9) translate([ph_x, ph_y, front_t]) cube([phone_l, phone_w, phone_t]);
    color("#5a8ec2") translate([ph_x + disp_from_top, ph_y + disp_from_side, front_t - 0.05]) cube([disp_w, disp_h, 0.1]);
}

// Vorschau: steht auf den Füßen – quer (Kabel unten) oder hochkant (beide Richtungen)
module case_parts() {
    color("#E8692C") asview() front_fvc();
    color("#C9561F") asview() back_fvc(true);
    asview() phone_dummy();
}

module assembly(orient = "quer") {
    t = tilt;
    translate([0, 0, T * cos(t)]) multmatrix([[-1, 0, 0, 0], [0, cos(t), sin(t), 0], [0, sin(t), -cos(t), 0], [0, 0, 0, 1]]) {
        if (orient == "hoch_links") multmatrix([[0, 1, 0, 0], [-1, 0, 0, CX], [0, 0, 1, 0], [0, 0, 0, 1]]) case_parts();
        else if (orient == "hoch_rechts") multmatrix([[0, -1, 0, CY], [1, 0, 0, 0], [0, 0, 1, 0], [0, 0, 0, 1]]) case_parts();
        else case_parts();
    }
}

if (part == "front") front_print();
else if (part == "back") back_print(true);
else if (part == "back_flat") back_print(false);
else if (part == "calibration") asview() calibration_fvc();
else if (part == "diffuser") diffuser();
else if (part == "plate") {
    front_print();
    translate([0, CY + 8, 0]) back_print(true);
}
else if (part == "all_hoch_links") assembly("hoch_links");
else if (part == "all_hoch_rechts") assembly("hoch_rechts");
else assembly("quer");
