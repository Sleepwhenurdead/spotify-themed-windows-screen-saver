// =====================================================================
//  "RAZORBACK" - aggressive gaming shroud for Logitech Z313 satellites
//  Removable, screw-on back panel. Fully parametric - MEASURE YOUR SPEAKER.
//  Units: mm.   OpenSCAD 2021+.
//
//  part = "shell"  -> main body   (print standing on its flat BACK face)
//  part = "panel"  -> back panel  (print flat, outside face up)
//  part = "both"   -> printable plate with both parts
//  part = "assembly" -> preview with panel fitted
// =====================================================================

/* [What to render] */
part = "assembly"; // [assembly, shell, panel, both]

/* [Speaker size - measure yours!] */
spk_w = 89.4;   // left-right, widest point
spk_h = 146.2;  // bottom to top
spk_d = 81.0;   // front grille to back, widest point
clear = 1.5;    // gap around speaker on each side
cable_space = 12; // extra room behind speaker for the cable to bend

/* [Shell] */
front_wall = 5;   // thickness of front frame
base = 14;        // solid floor under the speaker
panel_t = 4;      // back panel thickness
lip = 4;          // rim the panel sits inside
fit = 0.25;       // panel-to-rebate gap per side

/* [Front grille] */
grille = true;
hex_cell = 10;    // hole size (flat to flat)
hex_rib = 1.8;    // rib width
grille_t = 2.5;

/* [RGB / neon channel around the grille] */
led_channel = true;
led_w = 6.2;      // 6mm silicone neon flex / EL wire
led_depth = 3.5;
led_wire_hole = 4;

/* [Side claw vents (cosmetic recesses)] */
claws = true;
claw_depth = 3.5;

/* [Fasteners] */
use_inserts = true; // true: M3 heat-set inserts, false: self-tap M3 screws
insert_d = 4.0;
insert_len = 6.5;
pilot_d = 2.6;
screw_clear_d = 3.4;
head_d = 6.2;
head_depth = 1.8;

/* [Cable slot in back panel] */
cable_w = 7;
cable_h = 26;

/* [Rubber feet pockets] */
feet = true;
foot_d = 10.5;
foot_depth = 1.2;

$fn = 48;

// ---------------- derived ----------------
cw = spk_w + 2*clear;
ch = spk_h + 2*clear;
cd = spk_d + clear + cable_space;
hw = cw/2;
cz0 = base;
T = cz0 + ch;                       // top of cavity
D = front_wall + cd + panel_t;      // overall depth (front face y=0, back y=D)
back_top = T + 16;

// screw positions on the back face (x, z)
sx = hw - 19;
screws = [[-sx, (lip + cz0)/2 + 0.5], [sx, (lip + cz0)/2 + 0.5],
          [-sx, T + 6.5],             [sx, T + 6.5]];

// ---------------- helpers ----------------
// 2D (x,z) shape extruded along Y from y=a to y=b
module xz(a, b) translate([0, b, 0]) rotate([90, 0, 0]) linear_extrude(b - a) children();
// 2D (y,z) shape extruded along X from x=a to x=b
module yz(a, b) translate([a, 0, 0]) rotate([90, 0, 90]) linear_extrude(b - a) children();

// front silhouette: angular shield with a raised spine
module front_profile() polygon([
    [-(hw-13), 0], [hw-13, 0], [hw+9, 8], [hw+12, T-19],
    [hw+3, T+16], [0, T+25],
    [-(hw+3), T+16], [-(hw+12), T-19], [-(hw+9), 8]]);

// side silhouette: forward chin, raked brow
module side_profile() polygon([
    [-10, 0], [0, 22], [0, T+1], [22, T+29], [D, back_top], [D, 0]]);

module back_outline() intersection() {
    front_profile();
    translate([-200, -1]) square([400, back_top + 1]);
}

// angular grille opening
ox = hw - 4; oz0 = cz0 + 6; oz1 = T - 9;
module opening() polygon([
    [-(ox-7), oz0], [ox-7, oz0], [ox, oz0+12], [ox, oz1-17],
    [ox-11, oz1], [-(ox-11), oz1], [-ox, oz1-17], [-ox, oz0+12]]);

module hex_holes(w, h) {
    R = hex_cell / sqrt(3);
    p = hex_cell + hex_rib;
    xs = 1.5 * p / sqrt(3);
    for (i = [-ceil(w/xs) : ceil(w/xs)])
        for (j = [-ceil(h/p) - 1 : ceil(h/p) + 1])
            translate([i*xs, j*p + (i % 2 == 0 ? 0 : p/2)]) circle(r = R, $fn = 6);
}

module hex_grille_2d() difference() {
    opening();
    translate([0, (oz0 + oz1)/2]) hex_holes(2*ox, oz1 - oz0);
}

module led_ring_2d() difference() {
    offset(delta = 1.8 + led_w) opening();
    offset(delta = 1.8) opening();
}

// three raked claw slashes
module claws_2d() for (i = [0:2]) {
    y0 = D*0.22 + i*13;
    z0 = cz0 + ch*0.22 + i*6;
    z1 = cz0 + ch*0.78 - i*6;
    polygon([[y0, z0], [y0+6, z0], [y0+6+0.45*(z1-z0), z1], [y0+0.45*(z1-z0), z1]]);
}

// ---------------- parts ----------------
module shell() difference() {
    intersection() {
        xz(-20, D) front_profile();
        yz(-200, 200) side_profile();
    }
    // speaker cavity, open to the back
    translate([-hw, front_wall, cz0]) cube([cw, cd + panel_t + 1, ch]);
    // panel rebate
    xz(D - panel_t, D + 1) offset(delta = -lip) back_outline();
    // grille opening
    xz(-30, front_wall + 0.01) opening();
    // cable notch through the bottom lip
    translate([-cable_w/2, D - panel_t - 0.01, -1]) cube([cable_w, panel_t + 1, cz0 + 2]);
    // screw holes
    for (s = screws) {
        translate([s[0], D - panel_t + 0.01, s[1]]) rotate([90, 0, 0])
            cylinder(d = use_inserts ? insert_d : pilot_d, h = use_inserts ? insert_len : 12);
        translate([s[0], D - panel_t + 0.01, s[1]]) rotate([90, 0, 0])
            cylinder(d = pilot_d, h = 12);
    }
    if (led_channel) {
        xz(-30, led_depth) led_ring_2d();
        // wire from the top of the ring into the cavity
        translate([0, -1, oz1 + 1.8 + led_w/2]) rotate([-90, 0, 0])
            cylinder(d = led_wire_hole, h = front_wall + 3);
        // wire groove along the cavity ceiling to the back
        translate([-2.5, front_wall - 1, T - 0.01]) cube([5, cd + panel_t + 2, 3]);
    }
    if (claws) {
        yz(hw + 12 - claw_depth - 2, 200) claws_2d();
        mirror([1, 0, 0]) yz(hw + 12 - claw_depth - 2, 200) claws_2d();
    }
    if (feet)
        for (x = [-(hw-22), hw-22], y = [12, D - 18])
            translate([x, y, -0.01]) cylinder(d = foot_d, h = foot_depth);
}

module grille_insert() if (grille)
    intersection() {
        xz(front_wall - grille_t, front_wall + 0.02) hex_grille_2d();
        translate([-hw, -1, cz0]) cube([cw, front_wall + 2, ch]); // keep inside frame
    }

module shell_full() union() { shell(); grille_insert(); }

// back panel, modelled in place
module panel_in_place() difference() {
    xz(D - panel_t, D) offset(delta = -lip - fit) back_outline();
    for (s = screws) {
        translate([s[0], D + 1, s[1]]) rotate([90, 0, 0]) cylinder(d = screw_clear_d, h = panel_t + 2);
        translate([s[0], D + 0.01, s[1]]) rotate([90, 0, 0]) cylinder(d = head_d, h = head_depth);
    }
    // cable slot from the bottom edge
    xz(D - panel_t - 1, D + 1) {
        translate([-cable_w/2, -1]) square([cable_w, cable_h - cable_w/2 + 1]);
        translate([0, cable_h - cable_w/2]) circle(d = cable_w);
    }
    // aggressive chevron vents
    for (i = [0:3]) xz(D - panel_t - 1, D + 1)
        translate([0, cz0 + ch*0.42 + i*11]) chevron(hw*1.1, 4);
    // engraved slash accents
    for (m = [0, 1]) mirror([m, 0, 0]) xz(D - 0.8, D + 1)
        polygon([[hw*0.55, cz0+20], [hw*0.65, cz0+20], [hw*0.8, cz0+55], [hw*0.7, cz0+55]]);
}

module chevron(w, t) polygon([[-w/2, 0], [0, w*0.22], [w/2, 0], [w/2, t], [0, w*0.22 + t], [-w/2, t]]);

// ---------------- output ----------------
if (part == "assembly") {
    color("#5a5f6a") shell_full();
    color("#e0102a") panel_in_place();
} else if (part == "shell") {
    // flat back face on the bed
    translate([0, 0, D]) rotate([-90, 0, 0]) shell_full();
} else if (part == "panel") {
    panel_flat();
} else if (part == "both") {
    translate([-(hw + 20), 0, D]) rotate([-90, 0, 0]) shell_full();
    translate([hw + 20, 0, 0]) panel_flat();
}

// panel lying flat, outside face up, sitting on z=0
module panel_flat() translate([0, 0, -(D - panel_t)]) rotate([90, 0, 0]) panel_in_place();
