"""Turn the Tripo speaker model into a printable Z313 satellite enclosure.

Keeps the outside and the grille outline of the model. Adds:
  * a cavity shaped like the Z313 satellite (tapered, rounded), leaning back with the grille
  * a real see-through hex grille in the original grille outline
  * a removable back cap (split plane behind the speaker), held by 4 x M3 screws into heat-set inserts
  * bolt-on legs (split at the top of the feet), 2 x M3 into heat-set inserts
  * optional hollowing to a 1/4" skin (give the voxel distance-field file as the 4th argument)
Usage: python3 build_case.py <model.ply|stl> <fit.npz> <outdir> [vox.npz]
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
clear, cable = [float(v) for v in F['clear_cable']] if 'clear_cable' in F else (2.0, 12.0)
DEPTH = Dsp + clear + cable
split_back = 30.0             # cap holds the last 30 mm of the cavity
plate_t, hex_cell, hex_rib = 3.0, 4.4, 1.2
mag_d, mag_h = 6.2, 3.2       # 6 x 3 mm disc magnets
insert_d, insert_len, screw_d, head_d = 4.0, 6.5, 3.4, 6.4
skin = 6.35                   # outer wall thickness when hollowed (1/4")
min_wall = 3.0                # thinnest wall allowed where the inside is smoothed over grooves
close_r = 16.0                # size of the ridges smoothed away inside
floor_t = 4.0                 # solid floor under the speaker
boss_r = 4.5                  # back-cap screw bosses (M3 insert OD 4 inside)
head_sink = 3.5               # screw head sinks this far into the cap's back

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
# the plate follows the curved grille surface of the model (the dish curves back toward the sides)
import scipy.ndimage as _nd
gst = 1.0
gu = np.arange(umin - 5, umax + 5, gst); gw = np.arange(wmin - 5, wmax + 5, gst)
NS = np.full((len(gu), len(gw)), np.nan)
for i, u in enumerate(gu):
    for j, w in enumerate(gw):
        h = mainc.ray_cast([u, g_n - 80, w], [u, g_n + 80, w])
        if h: NS[i, j] = h[0].position[1]
NS = np.where(np.isnan(NS), np.nanmax(NS), NS)
NS = _nd.gaussian_filter(_nd.grey_erosion(NS, size=(5, 5)), 1.0)       # ride on the rib tops, not the dimples
def heightfield_solid(gu, gw, top, thick):
    nu, nw = top.shape; idx = lambda i, j, k: k * nu * nw + i * nw + j
    U, W = np.meshgrid(gu, gw, indexing='ij')
    V = np.r_[np.c_[U.ravel(), top.ravel(), W.ravel()], np.c_[U.ravel(), (top + thick).ravel(), W.ravel()]]
    F = []
    for i in range(nu - 1):
        for j in range(nw - 1):
            a, b, c, d = idx(i, j, 0), idx(i + 1, j, 0), idx(i + 1, j + 1, 0), idx(i, j + 1, 0)
            F += [[a, b, c], [a, c, d]]
            a, b, c, d = idx(i, j, 1), idx(i + 1, j, 1), idx(i + 1, j + 1, 1), idx(i, j + 1, 1)
            F += [[a, c, b], [a, d, c]]
    ring = [(i, 0) for i in range(nu)] + [(nu - 1, j) for j in range(1, nw)] + [(i, nw - 1) for i in range(nu - 2, -1, -1)] + [(0, j) for j in range(nw - 2, 0, -1)]
    for k in range(len(ring)):
        (i0, j0), (i1, j1) = ring[k], ring[(k + 1) % len(ring)]
        a, b, c, d = idx(i0, j0, 0), idx(i1, j1, 0), idx(i1, j1, 1), idx(i0, j0, 1)
        F += [[a, d, c], [a, c, b]]
    tm = trimesh.Trimesh(V, np.array(F), process=True); trimesh.repair.fix_inversion(tm)
    return to_man(tm)
curved = heightfield_solid(gu, gw, NS, plate_t)
grille = (curved ^ prism_xz(g_cs.offset(1.5, mf.JoinType.Miter), g_n - 80, 40)) - prism_xz(holes, g_n - 80, 40)
# solid rim joining the plate to the frame all round, inside the original outside shape
rim = prism_xz(g_cs.offset(2.5, mf.JoinType.Round) - g_cs.offset(-2.0, mf.JoinType.Round), g_n - 80, 0.5) ^ mainc
grille = grille + rim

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

# ---------------- hollow out: 1/4" skin, open inside ----------------
vol_before = front_g.volume() + cap_g.volume()
if voxf:
    from skimage.measure import marching_cubes
    V = np.load(voxf); edt = V['edt']; vo = V['origin']; vp = float(V['pitch'])
    import scipy.ndimage as _nd
    vr = vp * s                                                             # voxel size in real mm
    void0 = edt * s > skin
    # fill the lumpy ridges that the outside grooves leave inside: close the void with an 8 mm ball,
    # but never let the wall get thinner than min_wall
    r = close_r / vr
    dil = _nd.distance_transform_edt(~void0) <= r
    closed = _nd.distance_transform_edt(np.pad(dil, 1))[1:-1, 1:-1, 1:-1] > r
    vfield = (closed | void0) & (edt * s > min_wall)
    vfield = _nd.binary_opening(vfield, iterations=2)                       # drop slivers
    fld = _nd.gaussian_filter(np.pad(vfield.astype(np.float32), 2), 1.2)
    verts, faces, _, _ = marching_cubes(fld, level=0.5)
    verts = ((verts - 2) * vp + vo) * s
    tin = trimesh.Trimesh(verts, faces, process=True)
    trimesh.smoothing.filter_taubin(tin, iterations=30)
    tin = max(tin.split(only_watertight=True), key=lambda m: m.volume) if len(tin.split(only_watertight=True)) else tin
    trimesh.repair.fix_inversion(tin)
    void = to_man(tin)
    void = void.trim_by_plane([0, 0, 1], z_leg + skin)                      # keep a 1/4" bottom
    keep = [xf(prism_xz(g_cs.offset(3.0, mf.JoinType.Round), g_n - 60.0, 1.0), T_c2g),          # wall round the grille
            xf(Manifold.cube([big, big, floor_t], True).translate([0, 0, -floor_t / 2]), T_c2g),     # floor under the speaker
            xf(Manifold.cube([8 + 6, 60, 9 + 6]).translate([-7, DEPTH - 5, -3]), T_c2g)]          # round the cable slot
    for q in spots:                                                         # and round the leg inserts
        keep.append(Manifold.cylinder(insert_len + 6, insert_d / 2 + 3.5, insert_d / 2 + 3.5, 32).translate([q[0], q[1], z_leg - 1]))
    void = void - Manifold.batch_boolean(keep, OpType.Add)
    front_g = front_g - void; cap_g = cap_g - void
    front = xf(front_g, T_g2c); cap = xf(cap_g, T_g2c)
    front_g = xf(front, T_c2g); cap_g = xf(cap, T_c2g)
    vol_after = front_g.volume() + cap_g.volume()
    print(f'hollowed: body+cap {vol_before/1000:.0f} cm3 -> {vol_after/1000:.0f} cm3; parts body {len(front_g.decompose())}, cap {len(cap_g.decompose())}')

# ---------------- back cap screws: 4 x M3 along the slide direction ----------------
solid_c = shell - cavity - slot
ang = np.linspace(0, 2 * np.pi, 10, endpoint=False)
def bore_ok(u, w):
    """line along +n at (u, w) stays in solid wall with room for an insert, from 12 mm in front of the joint to the cap's back"""
    hits = solid_c.ray_cast([u, y_split - 12, w], [u, y_split + 300, w]) if hasattr(solid_c, 'ray_cast') else []
    n_back = None
    ring = np.c_[u + 3.8 * np.cos(ang), np.zeros_like(ang), w + 3.8 * np.sin(ang)]
    for n in np.arange(y_split - 12, y_split + 150, 1.0):
        P = ring.copy(); P[:, 1] = n
        inside = np.array(solid_c.winding_number(np.r_[P, [[u, n, w]]])) != 0
        if not inside.all():
            if n < y_split + 8 or not inside[-1] and (n - head_sink) < y_split + 8: return None
            # walk to the back surface on the axis
            m = n
            while solid_c.winding_number([[u, m, w]])[0] != 0: m += 0.5
            return m
    return None
from manifold3d import Manifold as _M
sec = solid_c.slice  # unused helper guard
bands = [(H * 0.08, H * 0.45, 'low'), (H * 0.6, H + 10, 'high')]
screws = []
for w0, w1, nm in bands:
    best = None
    for w in np.arange(w1, w0, -2.0) if nm == 'high' else np.arange(w0, w1, 2.0):
        for u in np.arange(70, 6, -2.0):
            nb = bore_ok(u, w)
            if nb is not None and bore_ok(-u, w) is not None:
                best = (u, w, nb); break
        if best: break
    if best: screws.append(best)
print('cap screws (u, w, back n):', [tuple(np.round(b, 1)) for b in screws])
screw_info = []
for u0, w, nb in screws:
    nbs = {u: (bore_ok(u, w) or nb) for u in (u0, -u0)}
    # one standard screw length per pair; tip stops 0.5 mm short of the insert bottom
    room = min(nbs.values()) - head_sink - (y_split - insert_len)
    L = max([l for l in (10, 12, 16, 20, 25, 30, 35, 40) if l + 0.5 <= room] or [10])
    seat = y_split - insert_len - 0.5 + L + 0.5
    for u in (u0, -u0):
        nb_u = nbs[u]
        M = lambda y: np.array([[1, 0, 0, u], [0, 0, 1, y], [0, 1, 0, w]], np.float64)
        boss = Manifold.cylinder(nb_u + 5 - (y_split - 14), boss_r, boss_r, 32).transform(M(y_split - 14)) ^ solid_c
        front = front + (boss - back_half); cap = cap + (boss ^ back_half)
        front = front - Manifold.cylinder(insert_len + 0.5, insert_d / 2, insert_d / 2, 24).transform(M(y_split - insert_len - 0.5))
        cap = cap - Manifold.cylinder(seat - y_split + 1, screw_d / 2, screw_d / 2, 24).transform(M(y_split - 0.5))
        cap = cap - Manifold.cylinder(200, head_d / 2, head_d / 2, 32).transform(M(seat))
    screw_info.append(dict(u=round(float(u0), 1), w=round(float(w), 1), screw=f'M3x{L}'))
print('cap screws:', screw_info)
front_g = xf(front, T_c2g); cap_g = xf(cap, T_c2g)
for q in spots:   # re-cut the leg inserts (bosses may have touched nothing, but keep it exact)
    front_g = front_g - Manifold.cylinder(insert_len, insert_d / 2, insert_d / 2, 24).translate([q[0], q[1], z_leg - 0.01])
print('parts: body', len(front_g.decompose()), 'cap', len(cap_g.decompose()), f'volume body {front_g.volume()/1000:.0f} cm3, cap {cap_g.volume()/1000:.0f} cm3')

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
save(xf(cap_g, T_g2c), 'back_cap.stl', Pc)
#   legs: hidden plate face down (flip)
Pl = np.array([[1, 0, 0, 0], [0, -1, 0, 0], [0, 0, -1, z_leg]], np.float64)
save(legs, 'legs.stl', Pl)
info['scale'] = s; info['tilt_deg'] = theta
print(json.dumps(info, indent=1))
