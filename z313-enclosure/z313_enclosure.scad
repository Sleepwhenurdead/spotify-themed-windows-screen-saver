// =====================================================================
//  "SHARD" - rounded gaming shroud for Logitech Z313 satellites  (v3)
//  Smooth rounded body and grille, fine hex mesh, accent grooves,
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

// Body = smooth hull of rounded (superellipse) cross-sections.
// rings: [y, side margin, top margin, bottom margin, roundness n (2 = ellipse, higher = squarer), top taper]
rings = [
    [0,         7, 10,  8,  4.0, 2],
    [10,       13, 18, 18,  3.3, 3],
    [D*0.40,   18, 27, 22,  2.9, 5],
    [D*0.75,   16, 25, 22,  2.9, 5],
    [D-6,      13, 21, 22,  3.1, 4],
    [D,        11, 18, 22,  3.3, 3]];
body_fn = 96;
zc = cz0 + ch/2;

// superellipse with separate top/bottom heights and a narrower top half
function se(A, Bt, Bb, n, taper = 0, N = body_fn) = [for (i = [0:N-1])
    let(t = 360*i/N, c = cos(t), s = sin(t),
        ex = sign(c)*pow(abs(c), 2/n), ez = sign(s)*pow(abs(s), 2/n),
        Ax = s > 0 ? A - taper*ez : A)
    [Ax*ex, zc + (s >= 0 ? Bt : Bb)*ez]];

function ring_pts(r) = se(hw + r[1], ch/2 + r[2], ch/2 + r[3], r[4], r[5]);

// ---------------- helpers ----------------
module xz(a, b) translate([0, b, 0]) rotate([90, 0, 0]) linear_extrude(b - a) children();
module yz(a, b) translate([a, 0, 0]) rotate([90, 0, 90]) linear_extrude(b - a) children();

module body_hull(inset = 0) hull()
    for (r = rings) xz(r[0] - 0.01, r[0]) offset(r = -inset) polygon(ring_pts(r));

module cav_2d(grow = 0) offset(delta = grow) polygon([
    [-hw+k, cz0], [hw-k, cz0], [hw, cz0+k], [hw, T-k], [hw-k, T],
    [-hw+k, T], [-hw, T-k], [-hw, cz0+k]]);

module cavity() xz(front_wall, D + 1) cav_2d();

// grille opening: rounded rectangle (superellipse) inside the cavity outline
grille_n = 3.4;   // roundness of the grille outline: 2 = oval, 4+ = squarer
module opening() polygon(se(hw - 4, ch/2 - 4, ch/2 - 4, grille_n));

module back_outline() intersection() { polygon(ring_pts(rings[len(rings)-1])); translate([-500, 0]) square(1000); }

module hex_holes(w, h) {
    R = hex_cell / sqrt(3);  p = hex_cell + hex_rib;  xs = 1.5 * p / sqrt(3);
    for (i = [-ceil(w/xs/2) - 1 : ceil(w/xs/2) + 1])
        for (j = [-ceil(h/p/2) - 1 : ceil(h/p/2) + 1])
            translate([i*xs, j*p + (i % 2 == 0 ? 0 : p/2)]) circle(r = R, $fn = 6);
}

// smooth curve through control points (quadratic B-spline), drawn as a round-ended band
function bspline(P, steps = 12) = [for (i = [0:len(P)-3]) for (j = [0:steps-1])
    let(t = j/steps, a = (P[i] + P[i+1])/2, b = P[i+1], c = (P[i+1] + P[i+2])/2)
    (1-t)*(1-t)*a + 2*(1-t)*t*b + t*t*c];
module polyline(pts, w) let(q = concat([pts[0]], bspline(pts), [pts[len(pts)-1]]))
    for (i = [0:len(q)-2])
        hull() { translate(q[i]) circle(d = w, $fn = 16); translate(q[i+1]) circle(d = w, $fn = 16); }

// screws through the back panel (x, z): above and below the cavity
sx = hw - 22;
screws = [[-sx, cz0 - 6], [sx, cz0 - 6], [-16, T + 5.5], [16, T + 5.5]];

// stand mounting points on the body's flat bottom (x, y)
pad_y0 = 20;  pad_y1 = D - 8;  pad_x = hw - 16;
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
        xz(-2, -1.99) offset(r = bevel + 1) opening();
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
            [ring_y + groove_w + 8, T - 2], [D*0.58, T - 45],
            [D*0.58, cz0 + 45], [D*0.45, cz0 + 12]], swoosh_w);
    }
}

module grille_mesh() if (grille) xz(front_wall - grille_t, front_wall + 0.02) difference() {
    offset(r = 1.5) opening();   // overlaps the frame so it fuses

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

module rrect(x, y0, y1, r) translate([0, (y0 + y1)/2])
    offset(r = r) square([2*x - 2*r, y1 - y0 - 2*r], center = true);

module stand() difference() {
    hull() {
        on_stand() translate([0, 0, -6]) linear_extrude(6) rrect(pad_x, pad_y0, pad_y1, 14);
        linear_extrude(0.01) rrect(foot_x, -foot_y, foot_y, 18);
        translate([0, 0, 7]) linear_extrude(0.01) rrect(foot_x - 3, -foot_y + 3, foot_y - 3, 16);
    }
    // rounded arch front-to-back -> left/right legs
    xz(-200, 200) scale([foot_x - 16, under - 3]) circle(r = 1, $fn = 72);
    // rounded arch side-to-side -> front/back legs
    yz(-200, 200) scale([foot_y - 15, under - 3]) circle(r = 1, $fn = 72);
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
} else if (part == "check_panel") {
    // should be EMPTY: screw heads must sit fully on the panel
    difference() {
        for (s = screws) translate(s) circle(d = head_d + 1);
        offset(delta = -lip - fit) intersection() { back_outline(); translate([-500, 0]) square(1000); }
    }
} else if (part == "check_pad") {
    // should be EMPTY: stand pad must sit on the body's flat bottom
    difference() { linear_extrude(0.3) rrect(pad_x, pad_y0, pad_y1, 14); body_hull(); }
}
