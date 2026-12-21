// =====================================================================
//  Faceted gaming shroud for Logitech Z313 satellites  (v4)
//  Styled after the user's reference render: thick octagon bezel with a
//  fine hex grille, white faceted helmet-like shell, raised side armour
//  plates with recessed channels, slot under the grille, bolt-on
//  splayed legs that lean the speaker back.
//  Removable screw-on back panel.  Units: mm.  OpenSCAD 2021+.
// =====================================================================

/* [What to render] */
part = "assembly"; // [assembly, shell, panel, legs, check, check_panel, check_pad]

/* [Speaker size - measure yours!] */
spk_w = 89.4;     // left-right, widest point
spk_h = 146.2;    // bottom to top
spk_d = 81.0;     // front grille to back, widest point
spk_corner = 8;   // corner chamfer the speaker's rounded corners allow (front view)
clear = 1.5;      // gap around speaker per side
cable_space = 12; // room behind speaker for the cable to bend

/* [Shell] */
base = 24;        // floor under the speaker (takes the leg inserts)
front_wall = 7;   // bezel depth in front of the speaker
panel_t = 4;
lip = 4;
fit = 0.25;

/* [Grille] */
hex_cell = 4.5;
hex_rib = 1.2;
grille_t = 2;

/* [Armour plates and channels] */
plate_t = 2.5;        // how far the side plates stand proud
channel_w = 3;        // recessed channel widths
channel_depth = 2.5;

/* [Legs] */
tilt = 10;        // lean-back angle
stand_h = 30;     // pad centre height above the desk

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
hw = cw/2;  cz0 = base;  T = cz0 + ch;  k = spk_corner;
D = front_wall + cd + panel_t;            // front of bezel y=0, back face y=D

// ---------------- helpers ----------------
module xz(a, b) translate([0, b, 0]) rotate([90, 0, 0]) linear_extrude(b - a) children();
module yz(a, b) translate([a, 0, 0]) rotate([90, 0, 90]) linear_extrude(b - a) children();

// octagon: half width W, bottom zb, top zt, top/bottom corner chamfers
function octo(W, zb, zt, ct, cb) = [[-W+cb, zb], [W-cb, zb], [W, zb+cb], [W, zt-ct],
                                    [W-ct, zt], [-W+ct, zt], [-W, zt-ct], [-W, zb+cb]];

// faceted helmet cross-section: chamfers, a side bulge facet and a top ridge
function helm(W, zb, zt, ct, cb, b, peak) = let(
    R = [[W-cb, zb], [W, zb+cb], [W+b, zb + 0.5*(zt-zb)], [W, zt-ct],
         [W-0.45*ct, zt-0.2*ct], [W-ct, zt]])
    concat(R, [[0, zt + peak]], [for (i = [len(R)-1:-1:0]) [-R[i][0], R[i][1]]]);

// ---------------- shape definition ----------------
// bezel (front frame), y = 0 .. bezel_d
bezel_d = 12;
bezel_W = hw + 13;  bezel_zb = 14;  bezel_zt = T + 12;
module bezel_2d(o = 0) offset(delta = o) polygon(octo(bezel_W, bezel_zb, bezel_zt, 30, 14));

// grille opening: the cavity outline with heavier corners
module opening() polygon(octo(hw - 1, cz0 + 1, T - 1, 26, 16));

// body rings: [y, W, zt, ct, cb, bulge, peak]  (bottom is flat at z = 0)
rings = [
    [8,        hw + 10, T + 12, 26, 26, 2, 2],
    [18,       hw + 14, T + 19, 32, 30, 4, 3],
    [D*0.45,   hw + 18, T + 26, 40, 34, 6, 4],
    [D - 12,   hw + 16, T + 22, 36, 30, 4, 3],
    [D,        hw + 14, T + 16, 28, 26, 2, 2]];
function ring_pts(r) = helm(r[1], 0, r[2], r[3], r[4], r[5], r[6]);

module body_hull(grow = 0) hull()
    for (r = rings) xz(r[0] - 0.01, r[0]) offset(delta = grow) polygon(ring_pts(r));

module back_outline() polygon(ring_pts(rings[len(rings)-1]));

// side armour plate region (side view, y-z): everything behind this curve
plate_edge = [[20, 0.56*T], [31, 0.46*T], [38, 0.30*T], [44, 0.13*T], [58, -10]];
module plate_region() polygon(concat([[20, 500]], plate_edge, [[D - 2, -10], [D - 2, 500]]));

// cavity
module cav_2d(grow = 0) offset(delta = grow) polygon(octo(hw, cz0, T, k, k));
module cavity() xz(front_wall, D + 1) cav_2d();

module hex_holes(w, h) {
    R = hex_cell / sqrt(3);  p = hex_cell + hex_rib;  xs = 1.5 * p / sqrt(3);
    for (i = [-ceil(w/xs/2) - 1 : ceil(w/xs/2) + 1])
        for (j = [-ceil(h/p/2) - 1 : ceil(h/p/2) + 1])
            translate([i*xs, j*p + (i % 2 == 0 ? 0 : p/2)]) circle(r = R, $fn = 6);
}

module polyline(pts, w) for (i = [0:len(pts)-2])
    hull() { translate(pts[i]) circle(d = w, $fn = 12); translate(pts[i+1]) circle(d = w, $fn = 12); }

// fasteners
sx = hw - 22;
screws = [[-sx, cz0 - 12], [sx, cz0 - 12], [-16, T + 6], [16, T + 6]];   // back panel
pad_x = 28;  pad_y0 = 32;  pad_y1 = D - 12;                                 // leg saddle
mounts = [[0, pad_y0 + 12], [0, pad_y1 - 12]];

// ---------------- shell ----------------
module shell_solid() union() {
    // bezel with chamfered front edge
    hull() {
        xz(0, 0.01) bezel_2d(-3);
        xz(3, bezel_d) bezel_2d();
    }
    body_hull();
    // raised side armour plates
    intersection() {
        body_hull(plate_t);
        yz(-500, 500) offset(delta = -channel_w/2) plate_region();
        union() { translate([hw*0.6, -1, -1]) cube(500); mirror([1, 0, 0]) translate([hw*0.6, -1, -1]) cube(500); }
    }
}

module shell() difference() {
    shell_solid();
    cavity();
    xz(D - panel_t, D + 1) offset(delta = -lip) back_outline();          // panel rebate
    hull() {                                                              // bevelled grille opening
        xz(-1, -0.99) offset(delta = 6) opening();
        xz(5, front_wall + 0.01) opening();
    }
    // channel behind the bezel (all round)
    difference() {
        xz(bezel_d, bezel_d + channel_w) offset(delta = 20) bezel_2d();
        body_hull(-channel_depth);
    }
    // channel along the lower edge of the side plates
    intersection() {
        difference() { body_hull(1); body_hull(-channel_depth); }
        yz(hw*0.6, 500) polyline(concat([[bezel_d + 1, 0.56*T]], plate_edge), channel_w);
    }
    mirror([1, 0, 0]) intersection() {
        difference() { body_hull(1); body_hull(-channel_depth); }
        yz(hw*0.6, 500) polyline(concat([[bezel_d + 1, 0.56*T]], plate_edge), channel_w);
    }
    // horizontal slot under the bezel
    translate([-(bezel_W - 18), -5, bezel_zb - 4.5]) cube([2*(bezel_W - 18), bezel_d + 8, 3.5]);
    // cable notch through the bottom rim
    translate([-cable_w/2, D - panel_t - 0.01, -1]) cube([cable_w, panel_t + 1, cz0 + 2]);
    // inserts: back panel
    for (s = screws) translate([s[0], D - panel_t + 0.01, s[1]]) rotate([90, 0, 0])
        cylinder(d = insert_d, h = insert_len);
    // inserts: legs
    for (m = mounts) translate([m[0], m[1], -0.01]) cylinder(d = insert_d, h = insert_len);
}

module grille_mesh() xz(front_wall - grille_t, front_wall + 0.02) difference() {
    offset(delta = 1.5) opening();
    translate([0, (cz0 + T)/2]) hex_holes(cw, ch);
}

module shell_full() union() { shell(); grille_mesh(); }

// ---------------- back panel ----------------
module chevron(w, t) polygon([[-w/2, 0], [0, w*0.22], [w/2, 0], [w/2, t], [0, w*0.22 + t], [-w/2, t]]);

module panel_in_place() difference() {
    xz(D - panel_t, D) offset(delta = -lip - fit) back_outline();
    for (s = screws) {
        translate([s[0], D + 1, s[1]]) rotate([90, 0, 0]) cylinder(d = screw_clear_d, h = panel_t + 2);
        translate([s[0], D + 0.01, s[1]]) rotate([90, 0, 0]) cylinder(d = head_d, h = head_depth);
    }
    xz(D - panel_t - 1, D + 1) {
        translate([-cable_w/2, -10]) square([cable_w, cable_h - cable_w/2 + 10]);
        translate([0, cable_h - cable_w/2]) circle(d = cable_w);
    }
    for (i = [0:3]) xz(D - panel_t - 1, D + 1) translate([0, cz0 + ch*0.45 + i*10]) chevron(hw, 3.5);
}

// ---------------- legs ----------------
pad_yc = (pad_y0 + pad_y1)/2;
module on_stand() translate([0, 0, stand_h]) rotate([-tilt, 0, 0]) translate([0, -pad_yc, 0]) children();

// feet (world x, y) and the pad corner each leg grows from (body frame x, y)
legs = [[[-44, -40], [-pad_x + 10, pad_y0 + 10]], [[44, -40], [pad_x - 10, pad_y0 + 10]],
        [[-40,  34], [-pad_x + 10, pad_y1 - 10]], [[40,  34], [pad_x - 10, pad_y1 - 10]]];

// chunky wedge foot pointing outward
module foot(p) translate([p[0], p[1], 0]) rotate([0, 0, atan2(p[1], p[0])]) hull() {
    linear_extrude(0.01) polygon([[14, 0], [-10, 13], [-14, 0], [-10, -13]]);
    translate([0, 0, 7]) linear_extrude(0.01) polygon([[8, 0], [-10, 10], [-12, 0], [-10, -10]]);
}

module legs_part() difference() {
    union() {
        on_stand() translate([0, 0, -6]) linear_extrude(6)
            polygon(octo(pad_x, pad_y0, pad_y1, 8, 8));
        for (l = legs) hull() {
            on_stand() translate([l[1][0], l[1][1], -6]) cylinder(d = 22, h = 6, $fn = 6);
            foot(l[0]);
        }
    }
    for (m = mounts) on_stand() translate([m[0], m[1], 0]) {
        translate([0, 0, -7]) cylinder(d = screw_clear_d, h = 8);
        translate([0, 0, -80]) cylinder(d = head_d, h = 80 - 7);
    }
}

// legs flipped onto the saddle's flat top for printing
module legs_print() rotate([180, 0, 0])
    translate([0, pad_yc, 0]) rotate([tilt, 0, 0]) translate([0, 0, -stand_h]) legs_part();

// ---------------- output ----------------
if (part == "assembly") {
    on_stand() { color("#eef0f2") shell_full(); color("#9aa0a8") panel_in_place(); }
    color("#e4e6e9") legs_part();
} else if (part == "shell") {
    translate([0, 0, D]) rotate([-90, 0, 0]) shell_full();          // back face on the bed
} else if (part == "panel") {
    translate([0, 0, -(D - panel_t)]) rotate([90, 0, 0]) panel_in_place();
} else if (part == "legs") {
    legs_print();
} else if (part == "check") {          // EMPTY = cavity fully inside the shell
    difference() { xz(front_wall, D - panel_t) cav_2d(2); shell_solid(); }
} else if (part == "check_panel") {    // EMPTY = screw heads fully on the panel
    difference() { for (s = screws) translate(s) circle(d = head_d + 1); offset(delta = -lip - fit) back_outline(); }
} else if (part == "check_pad") {      // EMPTY = leg saddle fully on the flat bottom
    difference() { linear_extrude(0.3) polygon(octo(pad_x, pad_y0, pad_y1, 8, 8)); body_hull(); }
}
