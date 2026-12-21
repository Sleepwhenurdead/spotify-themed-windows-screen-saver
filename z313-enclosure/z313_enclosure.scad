// =====================================================================
//  "SHARD" - faceted gaming shroud for Logitech Z313 satellites  (v2)
//  Low-poly rounded body, fine hex grille, accent grooves,
//  leaned-back pose on a separate splayed-leg stand.
//  Removable screw-on back panel. Fully parametric - MEASURE YOUR SPEAKER.
//  Units: mm.   OpenSCAD 2021+.
// =====================================================================

/* [What to render] */
part = "assembly"; // [assembly, shell, panel, stand, plate, check]

/* [Speaker size - measure yours!] */
spk_w = 89.4;     // left-right, widest point
spk_h = 146.2;    // bottom to top
spk_d = 81.0;     // front grille to back, widest point
spk_corner = 8;   // corner chamfer the speaker's rounded corners allow (front view)
clear = 1.5;      // gap around speaker per side
cable_space = 12; // room behind speaker for the cable to bend

/* [Shell] */
front_wall = 5;
base = 14;        // floor under speaker (holds stand inserts)
panel_t = 4;
lip = 4;          // rim the panel sits inside
fit = 0.25;       // panel clearance per side

/* [Front grille] */
grille = true;
hex_cell = 4.5;   // hole size (flat to flat)
hex_rib = 1.2;
grille_t = 2;
bevel = 5;        // angled frame around the grille

/* [Accent grooves] */
ring_groove = true;     // groove that wraps the whole body behind the bezel
ring_y = 15;            // its distance from the front face
groove_w = 6.2;         // fits 6 mm neon flex / EL wire
groove_depth = 3.5;
side_swoosh = true;     // diagonal groove on each side
swoosh_w = 5;
swoosh_depth = 3;
led_wire_hole = 4;      // from ring groove into the cavity

/* [Stand] */
tilt = 10;        // lean-back angle
stand_h = 30;     // height of the pad centre
stand_screws = true;

/* [Fasteners (M3)] */
insert_d = 4.0;
insert_len = 6.5;
screw_clear_d = 3.4;
head_d = 6.4;
head_depth = 1.8;

/* [Back panel cable slot] */
cable_w = 7;
cable_h = 28;

$fn = 40;

// ---------------- derived ----------------
cw = spk_w + 2*clear;  ch = spk_h + 2*clear;  cd = spk_d + clear + cable_space;
hw = cw/2;  cz0 = base;  T = cz0 + ch;
D = front_wall + cd + panel_t;
k = spk_corner;

// rings: [y, side margin, top margin, bottom margin, top chamfer, bottom chamfer, side bulge]
rings = [
    [0,         8,  8,  8,  24, 14, 3],
    [10,       14, 15, 14,  32, 18, 6],
    [D*0.38,   19, 26, 14,  48, 22, 10],
    [D*0.72,   17, 23, 14,  44, 20, 8],
    [D-6,      13, 17, 14,  32, 16, 5],
    [D,        11, 14, 14,  26, 14, 3]];

function ring_pts(r) = let(
    X = hw + r[1], Zt = T + r[2], Zb = cz0 - r[3], ct = r[4], cb = r[5], b = r[6],
    zm = Zb + (Zt - Zb)*0.42,
    R = [[X-cb, Zb], [X-0.3*cb, Zb+0.3*cb], [X, Zb+cb], [X+b, zm],
         [X, Zt-ct], [X-0.3*ct, Zt-0.3*ct], [X-ct, Zt]])
    concat(R, [for (i = [len(R)-1:-1:0]) [-R[i][0], R[i][1]]]);

// ---------------- helpers ----------------
module xz(a, b) translate([0, b, 0]) rotate([90, 0, 0]) linear_extrude(b - a) children();
module yz(a, b) translate([a, 0, 0]) rotate([90, 0, 90]) linear_extrude(b - a) children();

module body_hull(inset = 0) hull()
    for (r = rings) xz(r[0] - 0.01, r[0]) offset(delta = -inset) polygon(ring_pts(r));

module cav_2d(grow = 0) offset(delta = grow) polygon([
    [-hw+k, cz0], [hw-k, cz0], [hw, cz0+k], [hw, T-k], [hw-k, T],
    [-hw+k, T], [-hw, T-k], [-hw, cz0+k]]);

module cavity() xz(front_wall, D + 1) cav_2d();

// grille opening: cavity outline inset 3, with heavier corners
module opening() offset(delta = -3) polygon([
    [-hw+k+4, cz0], [hw-k-4, cz0], [hw, cz0+k+4], [hw, T-k-10], [hw-k-10, T],
    [-hw+k+10, T], [-hw, T-k-10], [-hw, cz0+k+4]]);

module back_outline() polygon(ring_pts(rings[len(rings)-1]));

module hex_holes(w, h) {
    R = hex_cell / sqrt(3);  p = hex_cell + hex_rib;  xs = 1.5 * p / sqrt(3);
    for (i = [-ceil(w/xs/2) - 1 : ceil(w/xs/2) + 1])
        for (j = [-ceil(h/p/2) - 1 : ceil(h/p/2) + 1])
            translate([i*xs, j*p + (i % 2 == 0 ? 0 : p/2)]) circle(r = R, $fn = 6);
}

module polyline(pts, w) for (i = [0:len(pts)-2])
    hull() { translate(pts[i]) circle(d = w, $fn = 8); translate(pts[i+1]) circle(d = w, $fn = 8); }

// screws through the back panel (x, z): above and below the cavity
sx = hw - 22;
screws = [[-sx, cz0 - 6], [sx, cz0 - 6], [-sx, T + 6], [sx, T + 6]];

// stand mounting points on the body's flat bottom (x, y)
pad_y0 = 20;  pad_y1 = D - 8;  pad_x = hw - 10;
mounts = [[0, pad_y0 + 14], [0, pad_y1 - 14]];

// ---------------- shell ----------------
module skin(depth) difference() { body_hull(); body_hull(depth); }

module shell() difference() {
    intersection() {
        body_hull();
        translate([-500, -500, 0]) cube(1000);          // flat bottom
    }
    cavity();
    xz(D - panel_t, D + 1) offset(delta = -lip) back_outline();      // panel rebate
    // bevelled grille opening
    hull() {
        xz(-2, -1.99) offset(delta = bevel + 1) opening();
        xz(bevel - 1, front_wall + 0.01) opening();
    }
    // cable notch through the bottom rim
    translate([-cable_w/2, D - panel_t - 0.01, -1]) cube([cable_w, panel_t + 1, cz0 + 2]);
    // inserts for the back panel
    for (s = screws) translate([s[0], D - panel_t + 0.01, s[1]]) rotate([90, 0, 0])
        cylinder(d = insert_d, h = insert_len);
    // inserts for the stand
    if (stand_screws) for (m = mounts) translate([m[0], m[1], -0.01])
        cylinder(d = insert_d, h = insert_len);
    // wrap-around groove behind the bezel
    if (ring_groove) {
        intersection() {
            skin(groove_depth);
            translate([-500, ring_y, 1]) cube([1000, groove_w, 1000]);
        }
        // wire hole from the top of the groove into the cavity
        translate([0, ring_y + groove_w/2, T - 1]) cylinder(d = led_wire_hole, h = 40);
        // channel along the cavity ceiling to the back
        translate([-2.5, ring_y, T - 0.01]) cube([5, D, 3]);
    }
    // diagonal side swooshes
    if (side_swoosh) intersection() {
        skin(swoosh_depth);
        for (m = [0, 1]) mirror([m, 0, 0]) yz(hw + 2, 500) polyline([
            [ring_y + groove_w + 6, T + 40], [D*0.58, T - 45],
            [D*0.58, cz0 + 40], [D*0.42, cz0 + 8], [D*0.42, -5]], swoosh_w);
    }
}

module grille_mesh() if (grille) xz(front_wall - grille_t, front_wall + 0.02) difference() {
    offset(delta = 1.5) opening();   // overlaps the frame so it fuses

    translate([0, (cz0 + T)/2]) hex_holes(cw, ch);
}

module shell_full() union() { shell(); grille_mesh(); }

// ---------------- back panel (in place) ----------------
module chevron(w, t) polygon([[-w/2, 0], [0, w*0.22], [w/2, 0], [w/2, t], [0, w*0.22 + t], [-w/2, t]]);

module panel_in_place() difference() {
    xz(D - panel_t, D) offset(delta = -lip - fit) back_outline();
    for (s = screws) {
        translate([s[0], D + 1, s[1]]) rotate([90, 0, 0]) cylinder(d = screw_clear_d, h = panel_t + 2);
        translate([s[0], D + 0.01, s[1]]) rotate([90, 0, 0]) cylinder(d = head_d, h = head_depth);
    }
    xz(D - panel_t - 1, D + 1) {                                   // cable slot
        translate([-cable_w/2, -10]) square([cable_w, cable_h - cable_w/2 + 10]);
        translate([0, cable_h - cable_w/2]) circle(d = cable_w);
    }
    for (i = [0:3]) xz(D - panel_t - 1, D + 1)                       // chevron vents
        translate([0, cz0 + ch*0.45 + i*10]) chevron(hw*1.0, 3.5);
}

// ---------------- stand ----------------
// places body-frame geometry onto the stand: leaned back by `tilt`
pad_yc = (pad_y0 + pad_y1)/2;
module on_stand() translate([0, 0, stand_h]) rotate([-tilt, 0, 0]) translate([0, -pad_yc, 0]) children();

L = (pad_y1 - pad_y0)/2;                // half pad length
foot_x = pad_x + 12;  foot_y = L + 14;
under = stand_h - 6 - L*sin(tilt);     // lowest underside of the pad (world z)

module stand() difference() {
    hull() {
        on_stand() translate([-pad_x, pad_y0, -6]) cube([2*pad_x, pad_y1 - pad_y0, 6]);
        translate([-foot_x, -foot_y, 0]) cube([2*foot_x, 2*foot_y, 0.01]);
        translate([-foot_x + 6, -foot_y + 6, 8]) cube([2*foot_x - 12, 2*foot_y - 12, 0.01]);
    }
    // front-to-back pointed arch -> left/right legs
    xz(-200, 200) polygon([[-(foot_x - 16), -1], [foot_x - 16, -1], [3, under - 3], [-3, under - 3]]);
    // side-to-side pointed arch -> front/back legs
    yz(-200, 200) polygon([[-(foot_y - 14), -1], [foot_y - 14, -1], [6, under - 3], [-6, under - 3]]);
    // screw holes into the body's inserts
    if (stand_screws) on_stand() for (m = mounts) translate([m[0], m[1], 0]) {
        translate([0, 0, -9]) cylinder(d = screw_clear_d, h = 10);
        translate([0, 0, -80]) cylinder(d = head_d, h = 80 - 9);
    }
}

// stand flipped onto its flat top pad: arches open upward, no supports
module stand_print() rotate([180, 0, 0])
    translate([0, pad_yc, 0]) rotate([tilt, 0, 0]) translate([0, 0, -stand_h]) stand();

// ---------------- output ----------------
if (part == "assembly") {
    on_stand() { color("#eceef0") shell_full(); color("#9aa0a8") panel_in_place(); }
    color("#d8dadd") stand();
} else if (part == "shell") {
    translate([0, 0, D]) rotate([-90, 0, 0]) shell_full();      // back face on the bed
} else if (part == "panel") {
    translate([0, 0, -(D - panel_t)]) rotate([90, 0, 0]) panel_in_place();
} else if (part == "stand") {
    stand_print();
} else if (part == "plate") {
    translate([-80, 0, D]) rotate([-90, 0, 0]) shell_full();
    translate([80, 0, -(D - panel_t)]) rotate([90, 0, 0]) panel_in_place();
    translate([80, -140, 0]) stand_print();
} else if (part == "check") {
    // should be EMPTY: any output means the cavity pokes through the body
    difference() { xz(front_wall, D - panel_t) cav_2d(1.5); body_hull(); }
}
