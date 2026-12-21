"""Turn the Tripo speaker model into a printable Z313 satellite enclosure.

Keeps the outside and the grille outline of the model. Adds:
  * a cavity shaped like the Z313 satellite (tapered, rounded), leaning back with the grille
  * a real see-through hex grille in the original grille outline
  * a removable back cap (split plane behind the speaker), held by hidden magnets
  * bolt-on legs (split at the top of the feet), joined by a hidden plate and 2 x M3
Usage: python3 build_case.py <model.ply|stl> <fit.npz> <outdir>
"""
import sys, json, numpy as np, trimesh, manifold3d as mf
from manifold3d import Manifold, CrossSection, Mesh, OpType

src, fitf, outdir = sys.argv[1], sys.argv[2], sys.argv[3]
voxf = sys.argv[4] if len(sys.argv) > 4 else None    # solid voxel model + distance field, for hollowing
F = np.load(fitf)
s, theta, xc, yo, zo, gap = [float(v) for v in F['place']]
grille_model = F['grille']          # outline (model mm): rows of x, y(on grille surface), z
z_leg_model = float(F['z_leg'])

# ---------------- parameters (real mm) ----------------
W_bot, W_top, H, Dsp = 89.4, 72.0, 146.2, 81.0      # Z313 satellite (Logitech spec, top width estimated)
clear, cable = 2.0, 12.0
DEPTH = Dsp + clear + cable
split_back = 30.0             # cap holds the last 30 mm of the cavity
plate_t, hex_cell, hex_rib = 3.0, 4.4, 1.2
mag_d, mag_h = 6.2, 3.2       # 6 x 3 mm disc magnets
insert_d, insert_len, screw_d, head_d = 4.0, 6.5, 3.4, 6.4
skin = 6.35                   # outer wall thickness when hollowed (1/4")
sleeve = 3.0                  # wall kept around the speaker so it stays located

def to_man(t):
    return Manifold(Mesh(vert_properties=np.asarray(t.vertices, np.float32), tri_verts=np.asarray(t.faces, np.uint32)))
def to_tri(m):
    me = m.to_mesh(); return trimesh.Trimesh(me.vert_properties[:, :3], me.tri_verts, process=False)
def poly_cs(pts):
    pts = np.asarray(pts, np.float64)
    area = 0.5 * np.sum(pts[:, 0] * np.roll(pts[:, 1], -1) - np.roll(pts[:, 0], -1) * pts[:, 1])
    return CrossSection([pts if area > 0 else pts[::-1]])

# ---------------- load + scale (ground frame, real mm) ----------------
t = trimesh.load(src); t.apply_scale(1000.0 * s)
body = to_man(t)
z_leg = z_leg_model * s
th = np.radians(theta)
O = np.array([xc, yo, zo]) * s
A = np.array([[1, 0, 0], [0, np.cos(th), -np.sin(th)], [0, np.sin(th), np.cos(th)]])   # rows: u, n, w
T_g2c = np.c_[A, -A @ O]                               # ground -> cavity frame
T_c2g = np.c_[A.T, O]                                  # cavity -> ground frame
def xf(m, T): return m.transform(T.astype(np.float64))

# ---------------- legs split (ground frame) ----------------
big = 2000.0
below = Manifold.cube([big, big, z_leg + 1000], True).translate([0, 0, z_leg - (z_leg + 1000) / 2])
legs_raw = body ^ below
main = body - below
legs = legs_raw                       # the feet are already joined at this height
bottom2d = main.slice(z_leg + 0.05)   # flat underside of the body

# ---------------- into the cavity frame ----------------
mainc = xf(main, T_g2c)

def speaker_profile(n=12):
    wb = W_bot / 2 + clear; wt = W_top / 2 + clear; h = H + 2 * clear; rb, rt = 8, 12
    sx = lambda w: wb + (wt - wb) * w / h
    pts = []
    for cx, cw, r, a0, a1 in [(sx(rb) - rb, rb, rb, -90, 0), (sx(h - rt) - rt, h - rt, rt, 0, 90),
                              (-(sx(h - rt) - rt), h - rt, rt, 90, 180), (-(sx(rb) - rb), rb, rb, 180, 270)]:
        for a in np.linspace(a0, a1, n):
            pts.append((cx + r * np.cos(np.radians(a)), cw + r * np.sin(np.radians(a))))
    return np.array(pts)
prof = speaker_profile()
# extrude in cavity frame: profile in (x=u, z=w), along y=n.  Manifold.extrude goes along +z, so build then rotate.
def prism_xz(cs, y0, y1):
    m = Manifold.extrude(cs, y1 - y0)              # along +z, profile in x,y
    # map (x, y, z) -> (x, z_profile->z, extrude->y):  x'=x, y'=z+y0, z'=y
    M = np.array([[1, 0, 0, 0], [0, 0, 1, y0], [0, 1, 0, 0]], np.float64)
    return m.transform(M)
cavity = prism_xz(poly_cs(prof), 0.0, DEPTH)

# grille outline -> cavity frame (u, n, w)
g_real = grille_model * s
g_cav = (A @ (g_real - O).T).T
g_n = float(np.mean(g_cav[:, 1]))
g_uw = g_cav[:, [0, 2]]
g_cs = poly_cs(g_uw)
tunnel = prism_xz(g_cs, g_n - 60.0, 0.5)

# hex grille plate, front face on the original grille's mean surface
R = hex_cell / np.sqrt(3); pitch = hex_cell + hex_rib; xs = 1.5 * pitch / np.sqrt(3)
umin, wmin = g_uw.min(0) - 10; umax, wmax = g_uw.max(0) + 10
hexes = []
for i in range(int((umin) // xs) - 1, int(umax // xs) + 2):
    for j in range(int(wmin // pitch) - 1, int(wmax // pitch) + 2):
        cx = i * xs; cz = j * pitch + (0 if i % 2 == 0 else pitch / 2)
        hexes.append(CrossSection.circle(R, 6).translate([cx, cz]))
holes = CrossSection.batch_boolean(hexes, OpType.Add)
mesh2d = g_cs.offset(1.5, mf.JoinType.Miter) - holes
grille = prism_xz(mesh2d, g_n - 0.8, g_n - 0.8 + plate_t)

shell = (mainc - cavity - tunnel) + grille

# ---------------- back cap split ----------------
y_split = DEPTH - split_back
back_half = Manifold.cube([big, big, big], True).translate([0, y_split + big / 2, big / 2])   # behind split AND above cavity floor (w >= 0)
cap = shell ^ back_half
front = shell - back_half

# ---------------- helpers for picking fastener spots ----------------
from matplotlib.path import Path
import scipy.ndimage as nd
def cs_mask(cs, res=0.5):
    polys = cs.to_polygons()
    allp = np.concatenate(polys); lo = allp.min(0) - 2; hi = allp.max(0) + 2
    gx = np.arange(lo[0], hi[0], res); gy = np.arange(lo[1], hi[1], res)
    X, Y = np.meshgrid(gx, gy, indexing='ij'); P = np.c_[X.ravel(), Y.ravel()]
    inside = np.zeros(len(P), bool)
    for poly in polys:                       # even-odd fill handles holes
        inside ^= Path(poly).contains_points(P)
    return inside.reshape(X.shape), gx, gy
def pick_spots(mask, gx, gy, need_r, n, min_sep, prefer=None):
    d = nd.distance_transform_edt(mask) * (gx[1] - gx[0])
    cand = np.argwhere(d >= need_r)
    if len(cand) == 0: return []
    pts = np.c_[gx[cand[:, 0]], gy[cand[:, 1]]]
    c = pts.mean(0)
    order = np.argsort(-np.linalg.norm(pts - c, axis=1)) if prefer is None else np.argsort(prefer(pts))
    chosen = []
    for q in pts[order]:
        if all(np.linalg.norm(q - r) >= min_sep for r in chosen): chosen.append(q)
        if len(chosen) == n: break
    return chosen

# section of the wall at the split plane: rotate so cavity-frame y becomes z
Ry = np.array([[1, 0, 0, 0], [0, 0, -1, 0], [0, 1, 0, 0]], np.float64)   # x'=x, y'=-z, z'=y
def place_magnets(front, cap, wall_solid):
    wall_sec = wall_solid.transform(Ry).slice(y_split - 0.5)
    wm, gx, gy = cs_mask(wall_sec)
    d_mag = nd.distance_transform_edt(wm) * (gx[1] - gx[0])
    need = mag_d / 2 + 1.0
    ok_m = d_mag >= need
    du = gx[1] - gx[0]
    mag = []
    bands = ((8.0, H * 0.45), (H * 0.55, 1e9)) if not voxf else ((-1e9, H * 0.35), (H * 0.35, H * 0.7), (H * 0.7, 1e9))
    for lo, hi in bands:
        best = None
        for i in range(len(gx)):
            u = gx[i]
            if u < 12: continue
            im = int(round((-u - gx[0]) / du))
            if not (0 <= im < len(gx)): continue
            for j in range(len(gy)):
                w = -gy[j]
                if not (lo < w < hi) or not (ok_m[i, j] and ok_m[im, j]): continue
                score = min(d_mag[i, j], d_mag[im, j]) + 0.02 * u
                if best is None or score > best[0]: best = (score, u, gy[j])
        if best:
            mag += [np.array([best[1], best[2]]), np.array([-best[1], best[2]])]
    print('magnet spots (u, w):', [(round(float(m[0]), 1), round(float(-m[1]), 1)) for m in mag])
    for m in mag:
        u, w = m[0], -m[1]
        cyl = Manifold.cylinder(2 * mag_h, mag_d / 2, mag_d / 2, 32).transform(
            np.array([[1, 0, 0, u], [0, 0, 1, y_split - mag_h], [0, 1, 0, w]], np.float64))
        front = front - cyl; cap = cap - cyl
    return front, cap, mag

if not voxf:
    front, cap, mag = place_magnets(front, cap, shell - cavity)

# cable slot through the bottom of the cap at the joint
slot = Manifold.cube([8, 60, 9]).translate([-4, DEPTH - 5, -0.01])
cap = cap - slot

# ---------------- back to the ground frame ----------------
front_g = xf(front, T_c2g); cap_g = xf(cap, T_c2g)
cav_g = xf(cavity, T_c2g)

# leg screws: 2 x M3 up through the legs into inserts in the body's floor (symmetric pair, front-most that fits)
bm, gx2, gy2 = cs_mask(bottom2d.offset(-6.0, mf.JoinType.Round))
cx_mid = xc * s
def insert_ok(q):
    ins = Manifold.cylinder(insert_len + 2.0, insert_d / 2 + 1.6, insert_d / 2 + 1.6, 24).translate([q[0], q[1], z_leg - 0.01])
    return (ins ^ cav_g).is_empty() and (ins - front_g).volume() < 1.0
def in_mask(q):
    i = int(round((q[0] - gx2[0]) / (gx2[1] - gx2[0]))); j = int(round((q[1] - gy2[0]) / (gy2[1] - gy2[0])))
    return 0 <= i < len(gx2) and 0 <= j < len(gy2) and bm[i, j]
spots = []
for y in np.arange(gy2[0], gy2[-1], 2.0):
    for dx in (32, 28, 24, 20, 16):
        q1, q2 = (cx_mid - dx, y), (cx_mid + dx, y)
        if in_mask(q1) and in_mask(q2) and insert_ok(q1) and insert_ok(q2):
            spots = [q1, q2]; break
    if spots: break
print('leg screw spots (x, y):', [tuple(np.round(q, 1)) for q in spots])
for q in spots:
    front_g = front_g - Manifold.cylinder(insert_len, insert_d / 2, insert_d / 2, 24).translate([q[0], q[1], z_leg - 0.01])
    legs = legs - Manifold.cylinder(z_leg + 2, screw_d / 2, screw_d / 2, 24).translate([q[0], q[1], -1])
    legs = legs - Manifold.cylinder(z_leg - 3.0 + 1, head_d / 2, head_d / 2, 24).translate([q[0], q[1], -1])

# ---------------- hollow out: 1/4" skin + thin sleeve around the speaker ----------------
vol_before = front_g.volume() + cap_g.volume()
if voxf:
    from skimage.measure import marching_cubes
    V = np.load(voxf); edt = V['edt']; vo = V['origin']; vp = float(V['pitch'])
    verts, faces, _, _ = marching_cubes(np.pad(edt, 1), level=skin / s)
    verts = ((verts - 1) * vp + vo) * s
    tin = trimesh.Trimesh(verts, faces, process=True); trimesh.repair.fix_inversion(tin)
    void = to_man(tin)
    void = void.trim_by_plane([0, 0, 1], z_leg + skin)                      # keep a 1/4" bottom
    keep = [xf(prism_xz(poly_cs(prof).offset(sleeve, mf.JoinType.Round), -sleeve, DEPTH + sleeve), T_c2g),
            xf(prism_xz(g_cs.offset(sleeve, mf.JoinType.Round), g_n - 60.0, 1.0), T_c2g),
            xf(Manifold.cube([8 + 2 * sleeve, 60, 9 + 2 * sleeve]).translate([-4 - sleeve, DEPTH - 5, -sleeve]), T_c2g)]
    for q in spots:                                                         # and round the leg inserts
        keep.append(Manifold.cylinder(insert_len + 6, insert_d / 2 + 3.5, insert_d / 2 + 3.5, 32).translate([q[0], q[1], z_leg - 1]))
    void = void - Manifold.batch_boolean(keep, OpType.Add)
    front_g = front_g - void; cap_g = cap_g - void
    front = xf(front_g, T_g2c); cap = xf(cap_g, T_g2c)
    front, cap, mag = place_magnets(front, cap, front)                     # magnets in the hollowed joint ring
    # two more magnets high up, on small pads fused to the inside of the 1/4" skin
    solid_c = shell - cavity
    sec0 = solid_c.transform(Ry).slice(y_split - 0.5)
    wm0, gx0, gy0 = cs_mask(sec0)
    d0 = nd.distance_transform_edt(wm0) * (gx0[1] - gx0[0])
    X0, Y0 = np.meshgrid(gx0, gy0, indexing='ij'); W0 = -Y0
    band = (np.abs(d0 - (mag_d / 2 + 1.6)) < 0.5) & (X0 > 12) & (W0 > H * 0.75)
    if band.any():
        cand = np.argwhere(band); best = None
        for i, j in cand:
            im = int(round((-gx0[i] - gx0[0]) / (gx0[1] - gx0[0])))
            if 0 <= im < len(gx0) and abs(d0[im, j] - (mag_d / 2 + 1.6)) < 0.8:
                sc = W0[i, j] + 0.3 * gx0[i]
                if best is None or sc > best[0]: best = (sc, gx0[i], gy0[j])
        if best:
            for u in (best[1], -best[1]):
                w = -best[2]
                pad = Manifold.cylinder(20, mag_d / 2 + 2.5, mag_d / 2 + 2.5, 32).transform(
                    np.array([[1, 0, 0, u], [0, 0, 1, y_split - 10], [0, 1, 0, w]], np.float64)) ^ solid_c
                front = front + (pad - back_half); cap = cap + (pad ^ back_half)
                cyl = Manifold.cylinder(2 * mag_h, mag_d / 2, mag_d / 2, 32).transform(
                    np.array([[1, 0, 0, u], [0, 0, 1, y_split - mag_h], [0, 1, 0, w]], np.float64))
                front = front - cyl; cap = cap - cyl
                mag.append(np.array([u, best[2]]))
            print('pad magnets (u, w):', [(round(float(best[1]), 1), round(float(-best[2]), 1))])
    front_g = xf(front, T_c2g); cap_g = xf(cap, T_c2g)
    vol_after = front_g.volume() + cap_g.volume()
    print(f'hollowed: body+cap {vol_before/1000:.0f} cm3 -> {vol_after/1000:.0f} cm3; parts body {len(front_g.decompose())}, cap {len(cap_g.decompose())}')

# ---------------- outputs ----------------
import os; os.makedirs(outdir, exist_ok=True)
info = {}
def save(m, name, T=None):
    tm = to_tri(m if T is None else m.transform(T))
    tm.export(os.path.join(outdir, name)); b = tm.bounds
    info[name] = dict(faces=len(tm.faces), size=np.round(b[1] - b[0], 1).tolist(), watertight=bool(tm.is_watertight), parts=len(m.decompose()))
# assembly-frame copies for previews
save(front_g, 'asm_body.stl'); save(cap_g, 'asm_cap.stl'); save(legs, 'asm_legs.stl')
# print orientations
#   body: upright on its flat underside
save(front_g, 'body.stl', np.array([[1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 1, -z_leg]], np.float64))
#   cap: split face down
Pc = np.array([[1, 0, 0, 0], [0, 0, 1, 0], [0, 1, 0, -y_split]], np.float64)
Pc = np.array([[1, 0, 0, 0], [0, 0, -1, 0], [0, 1, 0, -y_split]], np.float64)   # z' = y - y_split
save(cap, 'back_cap.stl', Pc)
#   legs: hidden plate face down (flip)
Pl = np.array([[1, 0, 0, 0], [0, -1, 0, 0], [0, 0, -1, z_leg]], np.float64)
save(legs, 'legs.stl', Pl)
info['scale'] = s; info['tilt_deg'] = theta
print(json.dumps(info, indent=1))
