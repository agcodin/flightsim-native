"""Builds a Cessna 172S Skyhawk from published dimensions, entirely in code, and exports it for Unreal.

usage: blender -b --factory-startup -P Aircraft/C172S/build.py -- [out_dir]
       (default out_dir: Aircraft/C172S/out; writes C172S.fbx/.glb/.blend, the fuselage textures and
       C172S_points.json with the positions the game needs)

Sources are listed in docs/C172S-geometry.md. Nothing here is copied from another 3D model.

Most of the shape comes from Cessna's own three-view (172S POH figure 1-1), measured in what this
file calls the drawing frame: x aft from the spinner tip, z up from the drawing's ground line,
metres. That drawing sits about 3.2 degrees more nose-up than the POH's own notes allow (11.25 in
of propeller clearance with a 76 in propeller), so once everything is built it is pitched nose-down
about the main-wheel contact point until the propeller clearance is right, and moved so the
spinner tip is at x 0. The result is the build frame the game uses: x aft from the spinner tip,
y right, z up from the ground at a typical static weight. The landing gear, propeller and spinner
are built straight in the build frame afterwards.

Moving parts each ride on their own bone (flaps, ailerons, elevator, rudder, propeller, wheels and
the steerable nose gear), with the bone head on the hinge and the bone along the hinge axis.
"""
import json, math, pathlib, sys
HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import bpy, bmesh
import numpy as np
from mathutils import Vector, Matrix
import kit
import livery
from livery import Tex, fill, stroke, fbm, WHITE
from kit import pchip, cosine_space, symmetric, section_loop, rigid, mirror, smoothstep

args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
OUT = pathlib.Path(args[0]) if args else HERE / 'out'
OUT.mkdir(parents=True, exist_ok=True)
D2R = math.pi / 180
IN = 0.0254

# ====================================================================== parameters
P = dict(
    # Published numbers (POH figure 1-1 and its notes, Textron spec page).
    length=27 * 12 * IN + 2 * IN,       # 8.28 m, spinner tip to rudder trailing edge
    span=36 * 12 * IN + 1 * IN,         # 11.00 m, over the wingtip strobes
    height_max=8 * 12 * IN + 11 * IN,   # 2.72 m, "MAX"
    wheelbase=65 * IN,                  # 1.651 m
    prop_d=76 * IN,                     # 1.930 m, McCauley 1A170E/JHA7660, two blades
    prop_pitch=60 * IN,                 # the 60 in pitch in the model number
    prop_clear=11.25 * IN,              # 0.286 m propeller ground clearance
    # Tyres (POH equipment list: 6.00 x 6 main, 5.00 x 5 nose; diameters from the size standard).
    main_tyre_d=17.5 * IN, main_tyre_w=6.3 * IN, nose_tyre_d=14.2 * IN, nose_tyre_w=5.0 * IN,
    tyre_squash=0.012,                  # static deflection, metres (EST)
    # Measured on the POH three-view, drawing frame (metres).
    spinner_tip_z=1.41, main_x=2.80, track=2.57,
    firewall_x=1.33,                    # FS 0 (front face of the firewall), see the doc
    # Wing: NACA 2412, constant chord to y 2.55, tapered to the tip; drooped tip to y 5.45.
    wing_le=1.99, wing_le_z=1.885, root_chord=1.645, break_y=2.55, tip_y=5.25, tip_le=2.115,
    tip_chord=1.135, cap_y=5.45, root_inc=7.0, tip_inc=4.0, dihedral=1.73, body_half=0.56,
    flap=(0.58, 2.54), aileron=(2.58, 5.08), flap_u=0.70, shroud_u=0.80, aileron_u=0.735,
    strut_wing_y=2.50, strut_body=(2.00, 0.66),
    landing_light_y=2.77,
    # Horizontal tail: span 11 ft 4 in (POH), planform from the drawing.
    hs_half=136 * IN / 2, hs_le0=6.37, hs_le_sweep=0.20, hs_hinge=7.10, hs_z=0.88, hs_inc=-3.2,
    # Fin and rudder (drawing frame lines z(x) / x(z)).
    fin_le=(7.0, 1.79, 0.93), rudder_te=(7.88, 1.36, 0.476), rudder_hinge=(7.50, 1.45, 0.63),
    fin_top=2.285, rudder_z0=0.70, rudder_top=2.215,
    # Cabin (POH section 6): pilot occupant C.G. at FS 37 (34 to 46), rear seat FS 73, panel ~FS 20.
    eye=(40.0, -0.26, 1.68), panel_fs=20.0, panel_top=1.47, panel_bot=0.98, panel_w=1.00, floor_z=0.645,
)
L_TAIL = 7.05            # tail cone end face (just ahead of the rudder's lower hinge), drawing frame
X_NOSE = 0.42            # cowl nose ring, drawing frame


# ====================================================================== NACA 2412
def naca4(m, p, t, n=40):
    """Upper and lower surfaces [(u, z)] of a NACA 4-digit section, u 0..1, closed trailing edge."""
    out_u, out_l = [], []
    for u in cosine_space(0.0, 1.0, n):
        yt = t / 0.2 * (0.2969 * math.sqrt(u) - 0.126 * u - 0.3516 * u**2 + 0.2843 * u**3 - 0.1036 * u**4)
        if u < p:
            yc = m / p**2 * (2 * p * u - u * u); dy = 2 * m / p**2 * (p - u)
        else:
            yc = m / (1 - p)**2 * ((1 - 2 * p) + 2 * p * u - u * u); dy = 2 * m / (1 - p)**2 * (p - u)
        th = math.atan(dy)
        out_u.append((u - yt * math.sin(th), yc + yt * math.cos(th)))
        out_l.append((u + yt * math.sin(th), yc - yt * math.cos(th)))
    # Keep u monotonic (the nose points move a hair ahead of u = 0); clamp so the loft stays tidy.
    out_u = [(max(0.0, min(1.0, a)), b) for a, b in out_u]; out_l = [(max(0.0, min(1.0, a)), b) for a, b in out_l]
    out_u[0] = out_l[0] = (0.0, 0.0)
    return out_u, out_l


AF = naca4(0.02, 0.4, 0.12)
AF_UP = pchip([p[0] for p in AF[0]], [p[1] for p in AF[0]])
AF_LO = pchip([p[0] for p in AF[1]], [p[1] for p in AF[1]])


# ====================================================================== wing (drawing frame)
def wing_frame(y):
    """Leading edge x, chord, incidence (deg) and chord-plane lift (dihedral) at |y|."""
    y = abs(y)
    if y <= P['break_y']:
        le, c = P['wing_le'], P['root_chord']
    else:
        t = (y - P['break_y']) / (P['tip_y'] - P['break_y'])
        le = P['wing_le'] + (P['tip_le'] - P['wing_le']) * t
        c = P['root_chord'] + (P['tip_chord'] - P['root_chord']) * t
    inc = P['root_inc'] + (P['tip_inc'] - P['root_inc']) * max(0.0, y - P['body_half']) / (P['cap_y'] - P['body_half'])
    dz = max(0.0, y - P['body_half']) * math.tan(P['dihedral'] * D2R)
    return le, c, inc, dz


# Quarter-chord height at the root, from the leading edge the drawing shows.
WING_ZQ = P['wing_le_z'] - 0.25 * P['root_chord'] * math.sin(P['root_inc'] * D2R)


def wing_point(y, u, zc, side=1, le=None, c=None):
    """Chord fraction u, thickness coordinate zc (chords) at span station y, twisted about 25% chord."""
    le0, c0, inc, dz = wing_frame(y)
    le = le0 if le is None else le
    c = c0 if c is None else c
    a = inc * D2R
    px, pz = (u - 0.25) * c, zc * c
    rx = px * math.cos(a) + pz * math.sin(a)
    rz = -px * math.sin(a) + pz * math.cos(a)
    return Vector((le + 0.25 * c + rx, side * abs(y), WING_ZQ + dz + rz))


def wing_lower_root(x):
    """z of the wing's lower surface on the centreline at station x (the cabin roof sits under it)."""
    c, a = P['root_chord'], P['root_inc'] * D2R
    u = min(1.0, max(0.0, (x - P['wing_le']) / (c * math.cos(a))))
    for _ in range(3):
        u = min(1.0, max(0.0, u - (wing_point(0.0, u, AF_LO(u)).x - x) / (c * math.cos(a))))
    return wing_point(0.0, u, AF_LO(u)).z


# ====================================================================== fuselage (drawing frame)
WING_TE_X = wing_point(0.0, 1.0, 0.0).x
# Side-view top line (forward of the windshield top and aft of the wing) and bottom line, and
# plan-view half-width, measured on the POH three-view.
_TX1 = [0.42, 0.46, 0.50, 0.60, 0.75, 1.00, 1.25, 1.50, 1.60, 1.75, 1.90, 2.00]
_TZ1 = [1.47, 1.50, 1.52, 1.537, 1.556, 1.572, 1.575, 1.578, 1.645, 1.775, 1.860, 1.892]
_TX2 = [WING_TE_X, 3.75, 4.00, 4.18, 4.50, 5.00, 5.50, 6.00, 6.50, 6.85, L_TAIL]
_TZ2 = [wing_lower_root(WING_TE_X - 0.01) + 0.012, 1.625, 1.49, 1.375, 1.326, 1.265, 1.207, 1.142, 1.085, 1.026, 0.990]
_BX = [0.42, 0.46, 0.50, 0.60, 0.75, 1.00, 1.25, 1.50, 1.75, 2.00, 2.50, 3.00, 3.50, 4.00, 4.50, 5.00, 5.50, 6.00, 6.50, 6.85, L_TAIL]
_BZ = [1.07, 1.01, 0.985, 0.85, 0.74, 0.645, 0.585, 0.56, 0.544, 0.525, 0.512, 0.512, 0.525, 0.54, 0.56, 0.575, 0.594, 0.609, 0.629, 0.640, 0.648]
_WX = [0.42, 0.46, 0.50, 0.60, 0.80, 1.00, 1.20, 1.40, 1.60, 1.80, 2.00, 2.40, 3.00, 3.50, 4.00, 4.40, 4.80, 5.20, 5.60, 6.00, 6.50, 6.85, L_TAIL]
_WW = [0.30, 0.37, 0.40, 0.42, 0.46, 0.485, 0.505, 0.515, 0.53, 0.54, 0.555, 0.565, 0.56, 0.52, 0.455, 0.415, 0.365, 0.318, 0.27, 0.22, 0.16, 0.12, 0.10]
# Shape of the section: superellipse exponents above and below the widest line, and the widest
# line's height as a fraction of the depth. The cabin top is square so the wing sits on a flat roof.
_EX = [0.42, 1.40, 1.80, 2.12, 2.30, 3.50, 3.75, 4.30, 5.0, L_TAIL]
_ET = [2.3, 2.3, 2.5, 3.5, 8.0, 8.0, 5.0, 2.4, 2.2, 2.2]
_EB = [2.4, 2.6, 3.6, 4.0, 4.0, 4.0, 3.6, 3.0, 2.6, 2.4]
_FX = [0.42, 1.50, 2.50, 4.00, 5.00, L_TAIL]
_FF = [0.50, 0.50, 0.49, 0.52, 0.60, 0.60]
_top1, _top2, _bot, _half = pchip(_TX1, _TZ1), pchip(_TX2, _TZ2), pchip(_BX, _BZ), pchip(_WX, _WW)
_et, _eb, _ff = pchip(_EX, _ET), pchip(_EX, _EB), pchip(_FX, _FF)


def crown(x):
    if x <= 2.0: return _top1(x)
    if x < WING_TE_X:
        # Under the wing the roof follows the wing's lower surface; blend the last few centimetres
        # of the windshield's top line into it.
        step = _top1(2.0) - (wing_lower_root(2.0) + 0.012)
        return wing_lower_root(x) + 0.012 + step * max(0.0, 1 - (x - 2.0) / 0.06)
    return _top2(x)


_sec = {}
def section(x):
    """(half width, crown z, keel z, z of the widest line, top exponent, bottom exponent)."""
    k = round(x, 5)
    if k not in _sec:
        zt, zb = crown(x), _bot(x)
        _sec[k] = (_half(x), zt, zb, zb + _ff(x) * (zt - zb), _et(x), _eb(x))
    return _sec[k]


def surf_np(x, th):
    """Points (N, 3) on the hull at station x and angles th (0 crown, +90 right side, +-180 keel)."""
    w, zt, zb, zm, et, eb = section(x)
    s, c = np.sin(th), np.cos(th)
    e = np.where(c >= 0, et, eb)
    y = np.sign(s) * np.abs(s) ** (2 / e) * w
    z = np.where(c >= 0, zm + (zt - zm) * np.abs(c) ** (2 / e), zm - (zm - zb) * np.abs(c) ** (2 / e))
    return np.stack([np.full_like(th, x), y, z], axis=1)


_NT = 1441
_TH = np.linspace(-math.pi, math.pi, _NT)
_tab = {}
def table(x):
    """Arc-length table of the section at x: (theta grid, fraction of perimeter from the keel
    round the left side, perimeter). Hull vertices are spaced evenly in arc length."""
    k = round(x, 4)
    if k not in _tab:
        p = surf_np(x, _TH)
        d = np.linalg.norm(np.diff(p[:, 1:], axis=0), axis=1)
        acc = np.concatenate([[0.0], np.cumsum(d)])
        _tab[k] = (_TH, acc / acc[-1], acc[-1])
    return _tab[k]


def theta_of(x, phi):
    th, f, _ = table(x)
    return np.interp(phi, f, th)


def _hp(x, s):
    _, _, per = table(x)
    th = float(theta_of(x, s / per + 0.5))
    return Vector(surf_np(x, np.array([th]))[0])


def hull_point(x, s, off=0.0):
    """Point at station x, signed arc length s from the crown (negative = left side), moved off
    metres along the outward normal."""
    p = _hp(x, s)
    if off:
        h = 0.004
        xa, xb = max(X_NOSE, x - h), min(L_TAIL, x + h)
        # d/dx x d/ds points outward (at the crown: x cross y = z).
        n = (_hp(xb, s) - _hp(xa, s)).cross(_hp(x, s + h) - _hp(x, s - h)).normalized()
        p = p + n * off
    return p


def s_at_z(x, z, side=-1):
    """Signed arc length from the crown of the point at height z on one side of station x."""
    th, f, per = table(x)
    half = th <= 0 if side < 0 else th >= 0
    pts = surf_np(x, th[half])
    zs, fs = pts[:, 2], f[half]
    order = np.argsort(zs)
    phi = float(np.interp(z, zs[order], fs[order]))
    return (phi - 0.5) * per


# ---------------------------------------------------------------- 2D outlines in (x, s)
def fillet(poly, r, n=5):
    """Rounds the corners of a closed polygon with quadratic arcs of about radius r."""
    out = []
    m = len(poly)
    for i in range(m):
        p0, p1, p2 = np.array(poly[i - 1]), np.array(poly[i]), np.array(poly[(i + 1) % m])
        a, b = p0 - p1, p2 - p1
        la, lb = np.linalg.norm(a), np.linalg.norm(b)
        ra, rb = min(r, 0.45 * la), min(r, 0.45 * lb)
        q0, q2 = p1 + a / la * ra, p1 + b / lb * rb
        for j in range(n + 1):
            t = j / n
            out.append(tuple((1 - t) ** 2 * q0 + 2 * (1 - t) * t * p1 + t * t * q2))
    return out


def resample(poly, step):
    pts = np.array(poly + [poly[0]])
    seg = np.linalg.norm(np.diff(pts, axis=0), axis=1)
    acc = np.concatenate([[0.0], np.cumsum(seg)])
    n = max(12, int(acc[-1] / step))
    ts = np.linspace(0, acc[-1], n, endpoint=False)
    return np.stack([np.interp(ts, acc, pts[:, 0]), np.interp(ts, acc, pts[:, 1])], axis=1)


def ccw(pts):
    a = 0.5 * np.sum(pts[:, 0] * np.roll(pts[:, 1], -1) - np.roll(pts[:, 0], -1) * pts[:, 1])
    return pts if a > 0 else pts[::-1].copy()


def inset(pts, d):
    """Moves each point of a counter-clockwise outline d inward along its normal."""
    t = np.roll(pts, -1, axis=0) - np.roll(pts, 1, axis=0)
    t /= np.linalg.norm(t, axis=1)[:, None]
    nrm = np.stack([-t[:, 1], t[:, 0]], axis=1)   # left normal = inward for CCW
    return pts + nrm * d


def inside(poly, px, py):
    """Ray-cast point-in-polygon, vectorised over the points (px, py)."""
    res = np.zeros(len(px), bool)
    x0, y0 = poly[:, 0], poly[:, 1]
    x1, y1 = np.roll(x0, -1), np.roll(y0, -1)
    for a, b, c, d in zip(x0, y0, x1, y1):
        cond = (b > py) != (d > py)
        xi = a + (py - b) * (c - a) / ((d - b) + 1e-12)
        res ^= cond & (px < xi)
    return res


# ---------------------------------------------------------------- windows
FRAME_W = 0.05       # window frame (rubber seal) width; the hull holes hide under it
OFF_OUT, OFF_GLASS, OFF_IN = 0.004, 0.002, -0.014
LINING = 0.012       # cabin lining, inside the skin


def window_outlines():
    """Window outlines in (x, s): windshield, both door windows, both rear side windows and the
    rear top window, from the POH three-view (left side, mirrored for the right)."""
    def side_pts(pts, side):
        return [(x, s_at_z(x, z, side)) for x, z in pts]
    # Windshield: bottom edge from the cowl deck on the centreline (x 1.52) round to the side at
    # z 1.42, rear edge up the door post to the wing leading edge.
    ws_side = [(1.585, 1.52), (1.65, 1.475), (1.75, 1.445), (1.90, 1.425), (2.07, 1.425),
               (2.115, 1.60), (2.105, 1.78)]
    left = side_pts(ws_side, -1)
    ws = [(1.535, 0.0)] + left + [(2.035, -0.10), (2.02, 0.0), (2.035, 0.10)] + \
         [(x, -s) for x, s in reversed(left)]
    rear_side = [(3.72, 1.62), (3.80, 1.46), (3.86, 1.34), (3.95, 1.318), (4.08, 1.342), (4.15, 1.372)]
    left = side_pts(rear_side, -1)
    lt = [(WING_TE_X + 0.03, left[0][1] * 0.6)] + left
    rt = [(WING_TE_X + 0.03, 0.0)] + lt + [(4.175, 0.0)] + [(x, -s) for x, s in reversed(lt)]
    out = {'Windshield': (fillet(ws, 0.03), 0), 'RearTop': (fillet(rt, 0.03), 0)}
    door = [(2.20, 1.37), (2.30, 1.70), (2.96, 1.655), (2.99, 1.60), (2.99, 1.33), (2.95, 1.29)]
    aft = [(3.06, 1.27), (3.05, 1.57), (3.10, 1.592), (3.50, 1.535), (3.62, 1.47), (3.765, 1.325), (3.73, 1.268)]
    for side, nm in ((-1, 'L'), (1, 'R')):
        out[f'Door{nm}'] = (fillet(side_pts(door, side), 0.045), side)
        out[f'Aft{nm}'] = (fillet(side_pts(aft, side), 0.05), side)
    return out


def build_fuselage(K):
    f = K.part('Fuselage')
    xs = [X_NOSE + (1.40 - X_NOSE) * (1 - math.cos(math.pi / 2 * i / 26)) for i in range(26)]
    x = 1.40
    while x < 4.32:
        xs.append(x); x += 0.03
    x = 4.32
    while x < L_TAIL - 0.01:
        xs.append(x); x += 0.06
    xs.append(L_TAIL)
    xs = sorted(set(round(v, 4) for v in xs))
    NA = 112
    phis = np.arange(NA) / NA
    rings, ring_s = [], []
    for x in xs:
        th = theta_of(x, phis)
        rings.append(f.verts([tuple(p) for p in surf_np(x, th)]))
        ring_s.append((np.arange(NA + 1) / NA - 0.5) * table(x)[2])
    wins = window_outlines()
    mids = {n: inset(ccw(resample(poly, 0.01)), FRAME_W / 2) for n, (poly, _) in wins.items()}
    # Faces whose centre falls inside a window (inset by half the frame) are left out: the hole.
    cx, cs, idx = [], [], []
    for i in range(len(xs) - 1):
        for k in range(NA):
            s_avg = (ring_s[i][k] + ring_s[i][k + 1] + ring_s[i + 1][k] + ring_s[i + 1][k + 1]) / 4
            cx.append((xs[i] + xs[i + 1]) / 2); cs.append(s_avg); idx.append((i, k))
    cx, cs = np.array(cx), np.array(cs)
    hole = np.zeros(len(cx), bool)
    for m in mids.values():
        hole |= inside(m, cx, cs)
    L = xs[-1] - xs[0]
    uv = lambda i, k: ((xs[i] - xs[0]) / L, k / NA)
    for (i, k), h in zip(idx, hole):
        if h: continue
        k2 = (k + 1) % NA
        f.face((rings[i][k], rings[i][k2], rings[i + 1][k2], rings[i + 1][k]), 'Paint',
               [uv(i, k), uv(i, k + 1), uv(i + 1, k + 1), uv(i + 1, k)])
    # Rings run from the keel over the left side, which points the quads inward.
    bmesh.ops.reverse_faces(f.bm, faces=f.bm.faces[:])
    nose = f.ngon(rings[0], 'Paint')
    for l in nose.loops: l[f.uv].uv = (0.002, 0.5)
    tail = f.ngon(rings[-1], 'Paint', flip=True)
    for l in tail.loops: l[f.uv].uv = (0.998, 0.5)

    # Cabin lining: the same rings, 12 mm in, facing into the cabin, with the same holes.
    lin = K.part('Cabin')
    li = [i for i, x in enumerate(xs) if 1.50 <= x <= 4.25]
    lrings = {}
    for i in li:
        x = xs[i]
        th = theta_of(x, phis)
        pts = surf_np(x, th)
        # Move inward toward the section's centre line (close enough to the normal at 12 mm).
        w, zt, zb, zm, _, _ = section(x)
        cen = np.array([x, 0.0, zm])
        d = pts - cen; d[:, 0] = 0
        d /= np.linalg.norm(d, axis=1)[:, None]
        lrings[i] = lin.verts([tuple(p) for p in pts - d * LINING])
    holes = {(i, k) for (i, k), h in zip(idx, hole) if h}
    for i in li[:-1]:
        for k in range(NA):
            if (i, k) in holes: continue
            k2 = (k + 1) % NA
            lin.face((lrings[i][k], lrings[i][k2], lrings[i + 1][k2], lrings[i + 1][k]), 'Interior')
    # Bulkheads facing into the cabin: below the panel at the front, behind the baggage area.
    lin.ngon(lrings[li[0]], 'Interior', flip=True)
    lin.ngon(lrings[li[-1]], 'Interior')
    return xs, wins


def build_windows(K, wins):
    """Each window: an outer seal band over the hole's edge, a reveal through the skin, an inner
    band, and the glass (concentric rings so it follows the hull's curvature)."""
    g = K.part('Windows')
    for name, (poly, side) in wins.items():
        outer = ccw(resample(poly, 0.02))
        inner = inset(outer, FRAME_W)
        def ring(pts, off):
            return g.verts([hull_point(float(x), float(s), off) for x, s in pts])
        o_out, i_out = ring(outer, OFF_OUT), ring(inner, OFF_OUT)
        o_in, i_in = ring(outer, OFF_IN), ring(inner, OFF_IN)
        g.grid([o_out, i_out], 'WindowFrame', uv=lambda i, k: (0, 0))
        g.grid([i_out, i_in], 'WindowFrame', uv=lambda i, k: (0, 0))
        g.grid([i_in, o_in], 'WindowFrame', uv=lambda i, k: (0, 0))
        c = inner.mean(axis=0)
        glass = [ring(c + (inner - c) * (1 - j / 6), OFF_GLASS) for j in range(6)]
        g.grid(glass, 'Glass', uv=lambda i, k: (0, 0))
        g.fan(glass[-1], hull_point(float(c[0]), float(c[1]), OFF_GLASS), 'Glass')
    # Outlines run counter-clockwise in (x, s), and (x, s) maps onto the hull with the normal
    # outward, so the seal and glass face out, the reveal faces into the opening and the inner
    # band faces the cabin as built.


def build_cowl_front(K):
    """The two round cooling-air inlets either side of the spinner, on the cowl's nose face."""
    c = K.part('CowlFront')
    for s in (-1, 1):
        ctr = Vector((X_NOSE - 0.004, s * 0.215, P['spinner_tip_z'] - 0.02))
        ring = c.verts([ctr + Vector((0, 0.085 * math.cos(a), 0.075 * math.sin(a)))
                        for a in np.linspace(0, 2 * math.pi, 24, endpoint=False)])
        c.fan(ring, ctr, 'Inlet', flip=True, smooth=False)   # faces forward (-x)


# ====================================================================== wing
def wing_panel(part, ys, u0, u1, mat, n=18, side=1, caps=(True, True), zoff=0.0, shrink=None):
    rings = []
    for y in ys:
        loop = section_loop(AF[0], AF[1], u0, u1, n)
        pts = [wing_point(y, u, z + zoff) for u, z in loop]
        if shrink:
            pts = [shrink(y, u, p) for (u, _), p in zip(loop, pts)]
        rings.append(part.verts([(p.x, side * p.y, p.z) for p in pts]))
    m = len(rings[0])
    part.grid(rings, mat, uv=lambda i, k: (k / m, i / max(1, len(ys) - 1)))
    if caps[0]: part.ngon(rings[0], mat, flip=True)
    if caps[1]: part.ngon(rings[-1], mat)
    return rings


def stations(y0, y1, step=0.3):
    n = max(1, int(math.ceil((y1 - y0) / step)))
    return [y0 + (y1 - y0) * i / n for i in range(n + 1)]


def outward(part):
    """Points every face of a part made of closed shells outward."""
    bmesh.ops.recalc_face_normals(part.bm, faces=part.bm.faces[:])


def build_wings(K):
    fu, au = P['flap_u'], P['aileron_u']
    (f0, f1), (a0, a1) = P['flap'], P['aileron']
    for side, sn in ((1, 'R'), (-1, 'L')):
        w = K.part(f'Wing_{sn}')
        # Fixed wing: full chord over the cabin, between flap and aileron and outboard of the aileron;
        # forward of the flap and aileron elsewhere.
        wing_panel(w, stations(0.0, f0), 0.0, 1.0, 'WingPaint', side=side, caps=(False, True))
        wing_panel(w, stations(f0, f1), 0.0, fu, 'WingPaint', side=side)
        wing_panel(w, stations(f1, a0), 0.0, 1.0, 'WingPaint', side=side)
        wing_panel(w, stations(a0, a1), 0.0, au - 0.005, 'WingPaint', side=side)
        wing_panel(w, stations(a1, P['tip_y']), 0.0, 1.0, 'WingPaint', side=side)
        # Flap shroud: the upper skin carried aft over the flap's nose (single-slotted flap).
        rings = []
        for y in stations(f0, f1):
            us = [fu + (P['shroud_u'] - fu) * j / 6 for j in range(7)]
            top = [wing_point(y, u, AF_UP(u) + 0.0008) for u in us]
            bot = [wing_point(y, u, AF_UP(u) - 0.006 * (1 - (j / 6) ** 1.5)) for j, u in reversed(list(enumerate(us)))]
            rings.append(w.verts([(p.x, side * p.y, p.z) for p in top + bot]))
        w.grid(rings, 'WingPaint', uv=lambda i, k: (0, 0))
        w.ngon(rings[0], 'WingPaint', flip=True); w.ngon(rings[-1], 'WingPaint')
        # Drooped ("conical camber") wingtip from y 5.25 to 5.45: chord closes up, lower skin droops.
        le, c, inc, dz = wing_frame(P['tip_y'])
        def tip_shape(y, u, p):
            t = (y - P['tip_y']) / (P['cap_y'] - P['tip_y'])
            k = math.sqrt(max(0.0, 1 - t ** 2.2))
            mid = wing_point(y, 0.45, 0.0)
            q = Vector((mid.x + (p.x - mid.x) * (0.25 + 0.75 * k), p.y, mid.z + (p.z - mid.z) * (0.2 + 0.8 * k)))
            if p.z < mid.z: q.z -= 0.03 * t * math.sin(math.pi * min(1.0, u * 1.3))
            return q
        tys = [P['tip_y'] + (P['cap_y'] - P['tip_y']) * (1 - math.cos(math.pi / 2 * i / 6)) for i in range(7)]
        wing_panel(w, tys, 0.0, 1.0, 'WingPaint', side=side, caps=(False, True), shrink=tip_shape)

        # Flap: hinged on a pivot below the wing so it runs aft and down as it turns.
        piv = lambda y: wing_point(y, fu - 0.02, -0.09)
        a, b = piv(f0 + 0.01), piv(f1 - 0.01)
        a.y *= side; b.y *= side
        fl = K.part(f'Flap_{sn}', K.bone(f'Flap_{sn}', 'Root', a, b - a))
        wing_panel(fl, stations(f0 + 0.01, f1 - 0.01), fu + 0.004, 1.0, 'WingPaint', side=side, zoff=-0.004)
        outward(fl)
        # Aileron, hinged on its leading edge.
        a, b = wing_point(a0 + 0.01, au, 0.0), wing_point(a1 - 0.01, au, 0.0)
        a.y *= side; b.y *= side
        ai = K.part(f'Aileron_{sn}', K.bone(f'Aileron_{sn}', 'Root', a, b - a))
        wing_panel(ai, stations(a0 + 0.01, a1 - 0.01), au + 0.002, 1.0, 'WingPaint', side=side)
        outward(ai)

        # Lift strut: streamlined tube from the door-post fitting to the wing at y 2.5.
        st = K.part(f'Strut_{sn}')
        bx, bz = P['strut_body']
        lo = Vector((bx, side * hull_y_at(bx, bz), bz))
        le_s, c_s = wing_frame(P['strut_wing_y'])[:2]
        uw = (2.27 - le_s) / c_s
        hi = wing_point(P['strut_wing_y'], uw, AF_LO(uw) + 0.004); hi.y *= side
        d = hi - lo
        ax_ = d.normalized()
        cdir = (Vector((1, 0, 0)) - ax_ * ax_.x).normalized()
        tdir = ax_.cross(cdir).normalized()
        up, dn = symmetric(0.32, n=10)
        loop = up + list(reversed(dn))[1:-1]
        rings = []
        for t in np.linspace(0, 1, 9):
            cpt = lo + d * t
            chord = 0.15 if 0.06 < t < 0.94 else 0.12
            rings.append(st.verts([cpt + cdir * ((u - 0.5) * chord) + tdir * (zz * chord) for u, zz in loop]))
        st.grid(rings, 'WingPaint', uv=lambda i, k: (0, 0))
        st.ngon(rings[0], 'WingPaint'); st.ngon(rings[-1], 'WingPaint')
        outward(st)
        # Fuel filler cap on the top of each wing.
        outward(w)
        cap = wing_point(1.95, 0.30, AF_UP(0.30) - 0.004); cap.y *= side
        w.revolve(cap, (0, 0, 1), [(0, 0.05), (0.012, 0.045), (0.014, 0.0)], 'Metal', n=16)


def hull_y_at(x, z):
    """Half-width of the hull at station x and height z."""
    s = s_at_z(x, z, 1)
    return hull_point(x, s).y


# ====================================================================== tail
def build_tail(K):
    # Horizontal stabiliser (fixed on the C172) and a one-piece elevator on one bone.
    half = P['hs_half']
    hle = lambda y: P['hs_le0'] + P['hs_le_sweep'] * abs(y)
    def hte(y):
        return float(np.interp(abs(y), [0.0, 0.30, 0.80, 1.20, 1.55, half], [7.56, 7.42, 7.35, 7.32, 7.34, 7.30]))
    slope = math.tan(-P['hs_inc'] * D2R)          # chord plane falls aft (drawing frame)
    up, lo = symmetric(0.09, n=24)
    hinge = P['hs_hinge']
    tip0 = half - 0.15
    def hs_panel(part, ys, x0f, x1f, mat, side):
        rings = []
        for y in ys:
            le, te = hle(y), hte(y)
            c = te - le
            t = max(0.0, (y - tip0) / (half - tip0))
            k = math.sqrt(max(0.0, 1 - t * t))       # rounded tip: chord and thickness close up
            mid = le + 0.4 * c
            u0, u1 = (x0f(y) - le) / c, (x1f(y) - le) / c
            u0 = 0.0 if abs(u0) < 1e-9 else u0
            pts = []
            for u, zc in section_loop(up, lo, u0, u1, 14):
                xx = mid + (le + u * c - mid) * (0.15 + 0.85 * k)
                pts.append((xx, side * y, P['hs_z'] - (xx - le) * slope + zc * c * (0.2 + 0.8 * k)))
            rings.append(part.verts(pts))
        part.grid(rings, mat, uv=lambda i, k: (0, 0))
        part.ngon(rings[0], mat); part.ngon(rings[-1], mat)
        outward(part)
    a = Vector((hinge + 0.01, -tip0, P['hs_z'] - (hinge - hle(0.5)) * slope))
    el_bone = K.bone('Elevator', 'Root', a, (0, 1, 0))
    for side, sn in ((1, 'R'), (-1, 'L')):
        st = K.part(f'Stab_{sn}')
        hs_panel(st, [0.0, 0.12], hle, lambda y: hinge - 0.004, 'WingPaint', side)   # through the tail cone
        inner = stations(0.12, tip0, 0.25)
        hs_panel(st, inner, hle, lambda y: hinge - 0.004, 'WingPaint', side)
        tip = [tip0 + (half - tip0) * math.sin(math.pi / 2 * i / 6) for i in range(7)]
        hs_panel(st, tip, hle, hte, 'WingPaint', side)
        el = K.part(f'Elevator_{sn}', el_bone)
        hs_panel(el, inner, lambda y: hinge + 0.004, hte, 'WingPaint', side)

    # Fin and rudder: sections stacked upward between the drawing's leading-edge, hinge and
    # trailing-edge lines, thickness across y.
    x0, z0, k_le = P['fin_le']
    fin_le = lambda z: x0 + (max(z, 1.25) - z0) / k_le      # below z 1.25 it is inside the dorsal
    xt, zt_, k_te = P['rudder_te']
    rud_te = lambda z: xt + k_te * (z - zt_)
    xh, zh, k_h = P['rudder_hinge']
    rud_h = lambda z: xh + k_h * (z - zh)
    top, zr0, zrt = P['fin_top'], P['rudder_z0'], P['rudder_top']
    def fin_loft(part, zs, u0f, u1f, mat, te_f=rud_te, thick=0.11):
        rings = []
        for z in zs:
            le = fin_le(z); c = te_f(z) - le
            fu, fl = symmetric(min(0.14, thick / c), n=22)
            u0 = u0f(z, le, c); u0 = 0.0 if abs(u0) < 1e-9 else u0
            rings.append(part.verts([(le + u * c, zc * c, z) for u, zc in section_loop(fu, fl, u0, u1f(z, le, c), 14)]))
        part.grid(rings, mat, uv=lambda i, k: (0, 0))
        part.ngon(rings[0], mat); part.ngon(rings[-1], mat)
    fin = K.part('Fin')
    fin_loft(fin, stations(0.90, zrt, 0.12), lambda z, le, c: 0.0, lambda z, le, c: (rud_h(z) - 0.004 - le) / c, 'TailPaint')
    # Fin cap over the rudder's top, tapering in thickness to the top.
    cap_te = lambda z: rud_h(zrt) + 0.03
    caps = [zrt + (top - zrt) * t for t in (0.0, 0.5, 0.85, 1.0)]
    rings = []
    for i, z in enumerate(caps):
        le = fin_le(z); c = cap_te(z) - le
        th = [0.095, 0.08, 0.05, 0.012][i]
        fu, fl = symmetric(th / c, n=22)
        rings.append(fin.verts([(le + u * c, zc * c, z) for u, zc in section_loop(fu, fl, 0.0, 1.0, 14)]))
    fin.grid(rings, 'TailPaint', uv=lambda i, k: (0, 0))
    fin.ngon(rings[0], 'TailPaint'); fin.ngon(rings[-1], 'TailPaint')
    outward(fin)
    # Rudder on its hinge bone (axis up the hinge line).
    a = Vector((rud_h(zr0), 0, zr0)); b = Vector((rud_h(zrt), 0, zrt))
    rd = K.part('Rudder', K.bone('Rudder', 'Root', a, b - a))
    fin_loft(rd, stations(zr0, zrt, 0.12), lambda z, le, c: (rud_h(z) + 0.004 - le) / c, lambda z, le, c: 1.0, 'TailPaint')
    outward(rd)
    # Accent colour on the fin's top band.
    for p in (fin, rd):
        for f_ in p.bm.faces:
            if f_.calc_center_median().z > 2.02:
                f_.material_index = p.slot('Accent')
    # Dorsal fin: from behind the rear window, low and flat, curving up into the fin's leading edge.
    df = K.part('Dorsal')
    # Ridge line from the drawing; aft of x 6.6 it runs up under the fin's leading edge and ends
    # inside the fin, tapering to the fin's thickness so nothing shows ahead of the fin.
    dz = pchip([4.30, 5.0, 6.0, 6.45, 6.62, 6.78, 6.95], [1.37, 1.355, 1.392, 1.43, 1.48, 1.56, 1.62])
    rings = []
    for x in cosine_space(4.30, 6.95, 28, ends=False):
        zt = section(x)[1]
        h = max(0.0, dz(x) - zt)
        taper = 1 - 0.5 * smoothstep(6.5, 6.95, x)
        w = (0.025 + 0.05 * min(1.0, (x - 4.3) / 1.5)) * taper
        wt = 0.012 + 0.03 * smoothstep(5.9, 6.5, x) - 0.02 * smoothstep(6.6, 6.95, x)
        base = zt - 0.04
        rings.append(df.verts([(x, -w - 0.03 * taper, base), (x, -w, zt + 0.3 * h), (x, -wt, zt + h), (x, wt, zt + h),
                               (x, w, zt + 0.3 * h), (x, w + 0.03 * taper, base)]))
    df.grid(rings, 'TailPaint', closed=False, uv=lambda i, k: (0, 0))
    # Profiles run left to right over the top and rings run aft, which points the faces inward.
    bmesh.ops.reverse_faces(df.bm, faces=df.bm.faces[:])
    df.ngon(rings[-1], 'TailPaint')
    df.ngon(rings[0], 'TailPaint', flip=True)


# ====================================================================== cabin interior
def build_interior(K):
    c = K.part('Interior')
    fz = P['floor_z']
    fwx = P['firewall_x']
    px = fwx + P['panel_fs'] * IN
    c.box((2.85, 0, fz - 0.01), (2.70, 0.98, 0.02), 'Interior')                       # floor
    # Instrument panel: its face (aft side) at FS 20, with the glareshield on top.
    pw, pt, pb = P['panel_w'], P['panel_top'], P['panel_bot']
    c.box((px - 0.06, 0, (pt + pb) / 2), (0.12, pw, pt - pb), 'Panel', bevel=0.01)
    c.box((px - 0.12, 0, pt + 0.015), (0.30, pw, 0.03), 'Interior', bevel=0.01)
    # Front seats (pilot C.G. FS 37) and the rear bench (FS 73).
    for y in (-0.26, 0.26):
        sx = fwx + 37 * IN
        c.box((sx, y, fz + 0.30), (0.46, 0.44, 0.10), 'Seat', bevel=0.03)
        c.box((sx + 0.25, y, fz + 0.62), (0.10, 0.44, 0.62), 'Seat', rot=Matrix.Rotation(0.25, 3, 'Y'), bevel=0.03)
        # Control wheel on its column.
        cc = Vector((px + 0.20, y, pt - 0.20))
        c.tube(Vector((px, y, pt - 0.20)), cc, 0.012, 'Panel', n=8)
        ring = [cc + Vector((0, 0.13 * math.cos(a), 0.09 * math.sin(a))) for a in np.linspace(0, 2 * math.pi, 17)]
        for p0, p1 in zip(ring, ring[1:]):
            c.tube(p0, p1, 0.011, 'Panel', n=6)
    rx = fwx + 73 * IN
    c.box((rx, 0, fz + 0.28), (0.48, 0.98, 0.10), 'Seat', bevel=0.03)
    c.box((rx + 0.26, 0, fz + 0.62), (0.10, 0.98, 0.62), 'Seat', rot=Matrix.Rotation(0.25, 3, 'Y'), bevel=0.03)


# ====================================================================== lights and antennas (drawing frame)
LIGHTS = {}


def build_lights_drawing(K):
    lp = K.part('Lights')
    for side, sn, mat in ((1, 'R', 'NavGreen'), (-1, 'L', 'NavRed')):
        # Nav light and strobe in one lens at the front of the drooped tip.
        le, c, inc, dz = wing_frame(P['cap_y'])
        p = wing_point(P['cap_y'] - 0.02, 0.20, 0.0); p.y = side * (P['span'] / 2 - 0.03)
        lp.revolve(p, (0, side, 0), [(-0.03, 0.035), (0.0, 0.035), (0.02, 0.025), (0.03, 0.0)], mat, n=16)
        LIGHTS[f'nav_{sn}'] = p + Vector((0, side * 0.02, 0))
        q = wing_point(P['cap_y'] - 0.02, 0.38, 0.0); q.y = side * (P['span'] / 2 - 0.03)
        lp.revolve(q, (0, side, 0), [(-0.03, 0.025), (0.0, 0.025), (0.02, 0.018), (0.03, 0.0)], 'Strobe', n=12)
        LIGHTS[f'strobe_{sn}'] = q + Vector((0, side * 0.02, 0))
    # Beacon on the fin cap (red), from the drawing at x 7.72.
    x0, z0, k_le = P['fin_le']
    bx = 7.72
    lp.revolve((bx, 0, P['fin_top'] - 0.01), (0, 0, 1), [(0, 0.035), (0.06, 0.03), (0.085, 0.015), (0.09, 0.0)], 'Beacon', n=16)
    LIGHTS['beacon'] = Vector((bx, 0, P['fin_top'] + 0.05))
    # Landing and taxi lights in the left wing's leading edge (one recess, two lamps).
    y = P['landing_light_y']
    rings = []
    for yy in (y - 0.14, y + 0.14):
        pts = [wing_point(yy, u, AF_UP(u) + 0.001) for u in (0.02, 0.008, 0.002)] + [wing_point(yy, 0.0, 0.0)] + \
              [wing_point(yy, u, AF_LO(u) - 0.001) for u in (0.002, 0.008, 0.02)]
        rings.append(lp.verts([(p.x, -p.y, p.z) for p in pts]))
    lp.grid(rings, 'LandingLens', closed=False, uv=lambda i, k: (0, 0))
    LIGHTS['landing'] = Vector(wing_point(y, 0.0, 0.0)) * Vector((1, -1, 1))
    LIGHTS['landing_taxi_pair'] = [Vector(wing_point(y + d, 0.0, 0.0)) * Vector((1, -1, 1)) for d in (-0.07, 0.07)]
    # Antennas: comm blade on the wing centre section and one behind the rear window (drawing).
    an = K.part('Antennas')
    for (xa, za), (xb, zb) in (((3.08, 1.99), (3.37, 2.22)), ((4.46, 1.34), (4.61, 1.58))):
        a, b = Vector((xa, 0, za - 0.02)), Vector((xb, 0, zb))
        an.tube(a, b, 0.008, 'Antenna', n=6)
        an.box(a + Vector((0.02, 0, 0.01)), (0.10, 0.03, 0.02), 'Antenna')


def build_tail_light(K):
    """White position light at the rudder's bottom trailing edge (rides on the rudder)."""
    xt, zt_, k_te = P['rudder_te']
    z = P['rudder_z0'] + 0.03
    x = xt + k_te * (z - zt_)
    p = K.part('TailLight', 'Rudder')
    p.revolve((x - 0.02, 0, z), (1, 0, 0), [(0, 0.022), (0.03, 0.02), (0.045, 0.0)], 'NavWhite', n=12)
    LIGHTS['tail'] = Vector((x + 0.025, 0, z))


# ====================================================================== drawing frame -> build frame
def solve_pitch():
    """Nose-down pitch (radians) about the main-wheel contact point that puts the propeller hub
    (on the spinner's axis) at prop clearance + radius."""
    target = P['prop_clear'] + P['prop_d'] / 2
    dx, dz = -P['main_x'], P['spinner_tip_z']
    a, b = 0.0, 0.2
    for _ in range(60):
        m = (a + b) / 2
        if dz * math.cos(m) + dx * math.sin(m) > target: a = m
        else: b = m
    return (a + b) / 2


THETA = solve_pitch()
_PIV = Vector((P['main_x'], 0, 0))
_R = Matrix.Rotation(-THETA, 4, 'Y')
_M0 = Matrix.Translation(_PIV) @ _R @ Matrix.Translation(-_PIV)
_SHIFT = -(_M0 @ Vector((0, 0, P['spinner_tip_z']))).x
M = Matrix.Translation((_SHIFT, 0, 0)) @ _M0
R3 = _R.to_3x3()


def F(p):
    """Drawing frame -> build frame."""
    return M @ Vector(p)


# ====================================================================== build frame parts
SPIN_PROF = [(0.0, 0.0), (0.03, 0.055), (0.08, 0.090), (0.15, 0.120), (0.24, 0.142), (0.33, 0.152), (0.42, 0.153), (0.44, 0.0)]
SPIN_TIP = None


def build_prop(K):
    tip = F((0, 0, P['spinner_tip_z']))
    fwd = Vector((-1, 0, 0))
    hub = tip + Vector((0.36, 0, 0))
    K.bone('Propeller', 'Root', hub, fwd)
    pr = K.part('Propeller', 'Propeller')
    global SPIN_TIP
    SPIN_TIP = tip
    pr.revolve(tip, (1, 0, 0), SPIN_PROF, 'Accent', n=32, ref=(0, 0, 1))
    R_ = P['prop_d'] / 2
    for bnum in range(2):
        a0 = math.pi / 2 + math.pi * bnum
        rows = []
        for j in range(15):
            t = j / 14
            r = 0.13 + (R_ - 0.13) * t
            beta = math.atan(P['prop_pitch'] / (2 * math.pi * max(r, 0.15)))
            chord = 0.085 + 0.08 * math.sin(math.pi * min(1.0, t / 0.8) * 0.7) - (0.06 * ((t - 0.85) / 0.15) ** 2 if t > 0.85 else 0)
            radial = Vector((0, math.cos(a0), math.sin(a0)))
            tang = fwd.cross(radial)              # direction of motion, clockwise seen from behind
            mid = hub + radial * r
            cdir = (-tang * math.cos(beta) + Vector((1, 0, 0)) * math.sin(beta)).normalized()
            nrm = cdir.cross(radial).normalized()
            th = (0.035 - 0.026 * t) * chord / 0.12 * 0.5 + 0.003
            le, te = mid - cdir * chord * 0.4, mid + cdir * chord * 0.6
            pts = [le + (te - le) * u + nrm * th * math.sin(math.pi * u ** 0.7) for u in (0, 0.15, 0.35, 0.6, 0.85, 1.0)] + \
                  [le + (te - le) * u - nrm * th * 0.3 * math.sin(math.pi * u ** 0.7) for u in (0.85, 0.6, 0.35, 0.15)]
            rows.append(pr.verts(pts))
        pr.grid(rows, 'PropBlade', uv=lambda i, k: (0, 0), mat_fn=lambda i, k: 'PropTip' if i >= 12 else 'PropBlade')
        pr.ngon(rows[-1], 'PropTip')
    return hub


def tyre(part, center, d, w, n=32):
    r = d / 2
    prof = [(-w / 2 + 0.01, r * 0.55), (-w / 2, r * 0.72), (-w / 2 + 0.008, r * 0.88), (-w / 2 + 0.03, r * 0.98), (-w / 2 + 0.05, r),
            (w / 2 - 0.05, r), (w / 2 - 0.03, r * 0.98), (w / 2 - 0.008, r * 0.88), (w / 2, r * 0.72), (w / 2 - 0.01, r * 0.55)]
    part.revolve(center, (0, 1, 0), prof, 'Tyre', n=n, ref=(1, 0, 0))
    hub = [(-w / 2 + 0.012, 0.0), (-w / 2 + 0.012, r * 0.3), (-w / 2 + 0.03, r * 0.5), (-w / 2 + 0.012, r * 0.56)]
    part.revolve(center, (0, 1, 0), hub, 'Hub', n=20, ref=(1, 0, 0))
    hub2 = [(w / 2 - 0.012, r * 0.56), (w / 2 - 0.03, r * 0.5), (w / 2 - 0.012, r * 0.3), (w / 2 - 0.012, 0.0)]
    part.revolve(center, (0, 1, 0), hub2, 'Hub', n=20, ref=(1, 0, 0))


def fairing(part, axle, lf, la, top, bottom, half_w, mat, n=20):
    """Wheel speed fairing round an axle: rounded nose, deepest over the axle, tapering to a point
    at the tail, which rides a little higher."""
    span = lf + la
    tm = lf / span
    mid0 = (top + bottom) / 2
    rings, ends = [], []
    for t in cosine_space(0.0, 1.0, 24)[1:-1]:
        k = math.sqrt(max(0.0, 1 - ((tm - t) / tm) ** 2)) if t < tm else max(0.0, 1 - ((t - tm) / (1 - tm)) ** 1.7)
        k = max(k, 0.02)
        x = axle.x - lf + span * t
        mid = mid0 + 0.08 * max(0.0, t - tm)
        hz = (top - bottom) / 2 * k ** 0.85
        w = half_w * k ** 0.75
        ring = []
        for j in range(n):
            a = 2 * math.pi * j / n
            s, c = math.sin(a), math.cos(a)
            ring.append(Vector((x, axle.y + math.copysign(abs(s) ** 0.8, s) * w, mid + math.copysign(abs(c) ** 0.8, c) * hz)))
        rings.append(part.verts(ring))
    part.grid(rings, mat, uv=lambda i, k: (0, 0))
    part.fan(rings[0], (axle.x - lf, axle.y, mid0), mat)
    part.fan(rings[-1], (axle.x + la, axle.y, mid0 + 0.08 * (1 - tm)), mat)


def flatten(part):
    """Static tyre deflection: the bit of the round tyre below the ground becomes a flat patch."""
    for v in part.bm.verts:
        if v.co.z < 0.0: v.co.z = 0.0


def build_gear(K):
    rm = P['main_tyre_d'] / 2 - P['tyre_squash']
    rn = P['nose_tyre_d'] / 2 - P['tyre_squash']
    mx = F((P['main_x'], 0, rm)).x
    nx = mx - P['wheelbase']
    axles = {}
    for side, sn in ((1, 'R'), (-1, 'L')):
        ax = Vector((mx, side * P['track'] / 2, rm))
        axles[f'main_{sn}'] = ax
        wp = K.part(f'MainWheel_{sn}', K.bone(f'MainWheel_{sn}', 'Root', ax, (0, 1, 0)))
        tyre(wp, ax, P['main_tyre_d'], P['main_tyre_w'])
        flatten(wp)
        # Tubular spring-steel leg from the fuselage bottom out to the axle, inside its fairing.
        g = K.part(f'MainGear_{sn}')
        top = F((P['main_x'] - 0.02, side * 0.40, 0.56))
        foot = ax + Vector((0, -side * (P['main_tyre_w'] / 2 + 0.05), 0.05))
        g.tube(top, foot, 0.034, 'GearPaint', n=12, r2=0.026)
        g.tube(foot, ax, 0.02, 'Hub', n=10)
        fairing(g, ax, 0.44, 0.51, rm + 0.27, rm - 0.15, 0.12, 'WingPaint')
        outward(g)
    # Nose gear: oleo strut from under the cowl down to the fork. Strut, fork and fairing turn
    # together on the steering bone (along the strut); the wheel spins on its own bone.
    ax = Vector((nx, 0, rn))
    axles['nose'] = ax
    strut_top = F((1.24, 0, 0.66))
    fork_top = ax + Vector((0.02, 0, 0.26))
    up = (strut_top - fork_top).normalized()
    ng = K.part('NoseGear', K.bone('NoseGear', 'Root', fork_top, up))
    ng.tube(strut_top + up * 0.05, fork_top + (strut_top - fork_top) * 0.45, 0.045, 'GearPaint', n=14)
    ng.tube(fork_top + (strut_top - fork_top) * 0.5, fork_top, 0.032, 'Chrome', n=12)
    for s in (-1, 1):
        ng.box(fork_top + Vector((0.0, s * 0.085, -0.12)), (0.05, 0.015, 0.26), 'GearPaint')
    ng.box(fork_top, (0.08, 0.19, 0.03), 'GearPaint')
    ng.tube(ax + Vector((0, -0.095, 0)), ax + Vector((0, 0.095, 0)), 0.012, 'Hub', n=8)
    ng.box(fork_top + (strut_top - fork_top) * 0.35 + Vector((-0.06, 0, 0)), (0.03, 0.03, 0.14), 'GearPaint', rot=Matrix.Rotation(0.5, 3, 'Y'))
    fairing(ng, ax, 0.38, 0.42, rn + 0.18, rn - 0.11, 0.095, 'WingPaint')
    outward(ng)
    nw = K.part('NoseWheel', K.bone('NoseWheel', 'NoseGear', ax, (0, 1, 0)))
    tyre(nw, ax, P['nose_tyre_d'], P['nose_tyre_w'], n=28)
    flatten(nw)
    # Exhaust stack under the cowl, right side.
    ex = K.part('Exhaust')
    ex.tube(F((1.10, 0.20, 0.68)), F((1.24, 0.21, 0.55)), 0.024, 'Exhaust', n=12)
    return axles


# ====================================================================== textures
def paint_textures(xs):
    """Fuselage base colour and ORM, painted in the hull's UV space (u along x, v round the
    section from the keel over the left side). Livery: white, a navy band under the windows that
    sweeps up the tail cone, and an orange pinstripe over it. Panel lines for the doors and cowl."""
    W, H = 4096, 2048
    x0, x1 = xs[0], xs[-1]
    col = np.ones((H, W, 3), np.float32) * np.array(WHITE, np.float32)
    orm = np.zeros((H, W, 3), np.float32); orm[..., 0] = 1.0; orm[..., 1] = 0.18
    us = (np.arange(W) + 0.5) / W
    vs = (np.arange(H) + 0.5) / H
    X = np.zeros((H, W), np.float32); Y = np.zeros((H, W), np.float32); Z = np.zeros((H, W), np.float32)
    for j, u in enumerate(us):
        x = x0 + (x1 - x0) * u
        th = theta_of(x, vs)
        p = surf_np(x, th)
        X[:, j] = x; Y[:, j] = p[:, 1]; Z[:, j] = p[:, 2]
    side = np.sign(Y)
    navy, orange = np.array([0.04, 0.10, 0.27]), np.array([0.86, 0.36, 0.08])
    E = 0.004    # edge softness, metres (about two texels round the section)
    soft = lambda d: np.clip(d / E + 0.5, 0.0, 1.0)
    def paint(alpha, rgb):
        col[:] = col * (1 - alpha[..., None]) + np.array(rgb, np.float32) * alpha[..., None]
    lo = np.interp(X, [0.4, 1.4, 2.2, 4.2, 5.5, 6.6, 7.2], [0.95, 0.93, 0.90, 0.88, 0.86, 0.86, 0.84])
    hi = lo + np.interp(X, [0.4, 1.0, 4.5, 6.0, 7.2], [0.07, 0.13, 0.13, 0.10, 0.09])
    paint(soft(Z - lo) * soft(hi - Z) * soft(X - 0.45), navy)
    paint(soft(Z - hi - 0.025) * soft(hi + 0.045 - Z) * soft(X - 0.9) * soft(7.0 - X), orange)
    def line_mask(pts, w=0.004, sides=(-1, 1)):
        m = np.zeros_like(X)
        for (xa, za), (xb, zb) in zip(pts, pts[1:]):
            d = np.array([xb - xa, zb - za]); L = np.linalg.norm(d); d /= L
            t = np.clip((X - xa) * d[0] + (Z - za) * d[1], 0, L)
            px, pz = xa + t * d[0], za + t * d[1]
            m = np.maximum(m, soft(w - np.sqrt((X - px) ** 2 + (Z - pz) ** 2)) * np.isin(side, sides))
        return m
    # Cabin doors (both sides), baggage door (left), cowl seam.
    door = [(2.10, 0.73), (2.25, 1.74), (2.98, 1.715), (3.02, 1.68), (3.02, 0.77), (2.97, 0.72), (2.10, 0.73)]
    bag = [(3.63, 0.66), (3.66, 1.16), (3.70, 1.19), (4.02, 1.18), (4.05, 1.15), (4.03, 0.66), (3.99, 0.63), (3.66, 0.63), (3.63, 0.66)]
    seam = [(1.41, 1.60), (1.40, 1.20), (1.30, 1.07), (1.25, 0.58)]
    m = np.maximum(np.maximum(line_mask(door), line_mask(bag, sides=(-1,))), line_mask(seam))
    col[:] = col * (1 - 0.45 * m[..., None])
    hd = ((X - 2.80) ** 2 / 0.06 ** 2 + (Z - 1.22) ** 2 / 0.012 ** 2) < 1
    col[hd] = (0.75, 0.76, 0.78); orm[hd, 2] = 1.0; orm[hd, 1] = 0.2
    per = np.array([table(x0 + (x1 - x0) * u)[2] for u in us], np.float32)     # metres round each section
    t = Tex(W, H, (1, 1, 1), rough=0.3)
    t.col, t.rough, t.metal = col.astype(np.float32), orm[..., 1].copy(), orm[..., 2].copy()
    n = fbm(X, vs[:, None].astype(np.float32) * per[None, :], 1.2, 3, seed=3)
    t.rough += (n - 0.5) * 0.08
    t.col *= (0.98 + 0.04 * n)[..., None]
    t.height -= 0.0008 * m
    # The riveted tail cone: a row round each frame and along each stringer behind the cabin.
    arc = vs[:, None].astype(np.float32) * per[None, :]
    du, dv = (x1 - x0) / W, per / H
    for xf in (3.38, 4.18, 4.55, 4.92, 5.29, 5.66, 6.03, 6.40, 6.77):
        cs = slice(int((xf - 0.03 - x0) / du), int((xf + 0.03 - x0) / du) + 1)
        rivets(t, X[:, cs] - xf, arc[:, cs], 0.0022, (slice(None), cs))
    cs = slice(int((3.38 - x0) / du), int((6.95 - x0) / du))
    for v0 in (0.14, 0.27, 0.40, 0.60, 0.73, 0.86):
        rs = slice(int(v0 * H) - 14, int(v0 * H) + 15)
        rivets(t, arc[rs, cs] - v0 * per[None, cs], X[rs, cs], 0.0022, (rs, cs))
    return t.save(OUT, 'T_C172S_Fuselage', du, dv[None, :], bump=3.0)


RIVET_STEP = 0.030      # metres between rivets in a row


def rivets(t, off, along, aa, sub):
    """A row of domed rivet heads: off is the distance from the row's line, along the distance down it."""
    d = np.hypot(off, np.mod(along, RIVET_STEP) - RIVET_STEP / 2) - 0.0026
    t.paint(fill(d, aa), mul=0.90, height=0.0004, sub=sub)


def beads(t, along, where, pitch, height=0.0011):
    """The stiffening beads pressed into the control surfaces' thin skins."""
    t.height += (height * np.exp(-((np.mod(along, pitch) - pitch / 2) / (pitch * 0.16)) ** 2) * where).astype(np.float32)


# The texture windows of the wing (x, |y|), tailplane (x, |y|) and fin (x, z), drawing frame.
WING_WIN = (1.90, 3.75, 0.0, 5.50)
STAB_WIN = (6.30, 7.65, 0.0, 1.80)
FIN_WIN = (6.80, 8.30, 0.60, 2.35)


def sheet(win, name, draw, W=2048, H=2048):
    x0, x1, y0, y1 = win
    du, dv = (x1 - x0) / W, (y1 - y0) / H
    X, V = np.meshgrid((x0 + (np.arange(W) + 0.5) * du).astype(np.float32), (y0 + (np.arange(H) + 0.5) * dv).astype(np.float32))
    t = Tex(W, H, WHITE, rough=0.18)
    n = fbm(X, V, 1.0, 3, seed=len(name))
    t.rough += (n - 0.5) * 0.06
    t.col *= (0.97 + 0.05 * n)[..., None]
    draw(t, X, V, max(du, dv))
    return t.save(OUT, f'T_C172S_{name}', du, dv, bump=3.0)


def paint_surfaces():
    """Riveted wing, tailplane and fin skins, with the ribbed skins of the moving surfaces."""
    ALL = np.s_[:, :]
    def wing(t, X, V, aa):
        fr = [wing_frame(float(y)) for y in V[:, 0]]
        le = np.array([q[0] for q in fr], np.float32)[:, None]
        c = np.array([q[1] for q in fr], np.float32)[:, None]
        u = (X - le) / c
        flap = (V > P['flap'][0]) & (V < P['flap'][1]) & (u > P['shroud_u'])
        ail = (V > P['aileron'][0]) & (V < P['aileron'][1]) & (u > P['aileron_u'])
        fixed = ~(flap | ail)
        beads(t, V, flap | ail, 0.115)
        for y in np.arange(0.62, 5.3, 0.39):              # ribs
            k = slice(max(0, int(y / 5.5 * 2048) - 8), int(y / 5.5 * 2048) + 9)
            rivets(t, np.where(fixed[k] & (u[k] > 0.03), V[k] - y, 1.0), X[k], aa, (k, slice(None)))
        for uf in (0.10, 0.28, 0.50, 0.68):               # spars and stringers
            off = np.where(fixed, (u - uf) * c, 1.0)
            rivets(t, off, V, aa, ALL)
        for y in (0.58, 2.52, 5.24):                      # skin laps
            t.paint(stroke(V - y, 0.003, aa) * fixed, mul=0.75, height=-0.0005)
        t.paint(stroke((u - 0.28) * c + 0.012, 0.002, aa) * fixed, mul=0.80, height=-0.0004)
    def stab(t, X, V, aa):
        elev = X > P['hs_hinge']
        beads(t, V, elev, 0.105)
        for y in np.arange(0.2, 1.6, 0.28):
            rivets(t, np.where(elev, 1.0, V - y), X, aa, ALL)
        for x in (6.62, 6.86, 7.05):
            rivets(t, X - x, V, aa, ALL)
    def fin(t, X, V, aa):
        xh, zh, k_h = P['rudder_hinge']
        rud = X > xh + k_h * (V - zh)
        beads(t, V, rud, 0.11)
        for z in np.arange(0.98, 2.2, 0.24):
            rivets(t, np.where(rud, 1.0, V - z), X, aa, ALL)
        for back in (0.05, 0.25):
            rivets(t, X - (xh + k_h * (V - zh)) + back, V, aa, ALL)
    return {'WingSkin': sheet(WING_WIN, 'Wing', wing), 'StabSkin': sheet(STAB_WIN, 'Stab', stab), 'FinSkin': sheet(FIN_WIN, 'Fin', fin)}


def assign_uvs(K):
    """Plan-view UVs for the wing and tailplane skins and side-view ones for the fin and rudder."""
    plan = lambda w: lambda co: ((co.x - w[0]) / (w[1] - w[0]), abs(co.y) / w[3])
    side = lambda co: ((co.x - FIN_WIN[0]) / (FIN_WIN[1] - FIN_WIN[0]), (co.z - FIN_WIN[2]) / (FIN_WIN[3] - FIN_WIN[2]))
    for names, old, new, fn in ((('Wing_', 'Flap_', 'Aileron_'), 'WingPaint', 'WingSkin', plan(WING_WIN)),
                                (('Stab_', 'Elevator_'), 'WingPaint', 'StabSkin', plan(STAB_WIN)),
                                (('Fin', 'Rudder'), 'TailPaint', 'FinSkin', side)):
        for p in K.parts:
            if p.name.startswith(names) and old in p.slots:
                idx, to = p.slots.index(old), p.slot(new)
                for f in p.bm.faces:
                    if f.material_index == idx:
                        f.material_index = to
                        for l in f.loops:
                            l[p.uv].uv = fn(l.vert.co)


# ====================================================================== measurements for the game
def slice_parts(parts, x):
    """(top z, bottom z, half width) of the given parts' surfaces cut by the plane at x."""
    zs, ys = [], []
    for p in parts:
        for e in p.bm.edges:
            a, b = e.verts[0].co, e.verts[1].co
            if (a.x - x) * (b.x - x) <= 0 and a.x != b.x:
                t = (x - a.x) / (b.x - a.x)
                q = a + (b - a) * t
                zs.append(q.z); ys.append(abs(q.y))
    return (max(zs), min(zs), max(ys)) if zs else None


def build_animations(K):
    head = lambda n: Vector(K.bones[n][1])
    axis = lambda n: Vector(K.bones[n][2]).normalized()
    aft = (R3 @ Vector((1, 0, 0))).normalized()

    def flaps(p):
        """p = flap angle / 30. The slotted flaps turn down about a pivot below the wing and run aft."""
        T = rigid(axis('Flap_R'), 30 * p, head('Flap_R'), aft * 0.05 * p)
        return {'Flap_R': T, 'Flap_L': mirror(T)}
    defl = lambda p: 60 * p - 30
    def aileron(side):
        def pose(p):
            T = rigid(axis('Aileron_R'), defl(p), head('Aileron_R'))
            return {'Aileron_R': T} if side > 0 else {'Aileron_L': mirror(T)}
        return pose
    def elevator(p):
        return {'Elevator': rigid(axis('Elevator'), defl(p), head('Elevator'))}
    def rudder(p):
        return {'Rudder': rigid(axis('Rudder'), defl(p), head('Rudder'))}
    def fans(p):
        return {'Propeller': rigid(axis('Propeller'), 360 * p, head('Propeller'))}
    K.action('Flaps', flaps)
    K.action('AileronL', aileron(-1), samples=4)
    K.action('AileronR', aileron(1), samples=4)
    K.action('Elevator', elevator, samples=4)
    K.action('Rudder', rudder, samples=4)
    K.action('Fans', fans, samples=24)


# ====================================================================== build
def main():
    K = kit.Kit('C172S')
    xs, wins = build_fuselage(K)
    build_windows(K, wins)
    build_cowl_front(K)
    build_wings(K)
    build_tail(K)
    build_interior(K)
    build_lights_drawing(K)
    build_tail_light(K)
    assign_uvs(K)
    # Drawing frame -> build frame for everything so far (meshes and bones).
    for p in K.parts:
        for v in p.bm.verts:
            v.co = M @ v.co
    for n, (parent, head, axis) in list(K.bones.items()):
        if n == 'Root': continue
        K.bones[n] = (parent, tuple(M @ Vector(head)), tuple(R3 @ Vector(axis)))
    for k, v in list(LIGHTS.items()):
        LIGHTS[k] = [M @ q for q in v] if isinstance(v, list) else M @ v
    hub = build_prop(K)
    axles = build_gear(K)

    # Points and sections the game needs, in the build frame.
    parts = {p.name: p for p in K.parts}
    hull = [parts['Fuselage'], parts['Windows']]
    secs = []
    for i in range(19):
        x = 0.25 * i
        r = slice_parts(hull, x)
        if r is None or x < F((X_NOSE, 0, P['spinner_tip_z'])).x:
            # Ahead of the cowl only the spinner: radius from its profile (axis along x).
            rs = float(np.interp(x - SPIN_TIP.x, [q[0] for q in SPIN_PROF], [q[1] for q in SPIN_PROF]))
            r = (SPIN_TIP.z + rs, SPIN_TIP.z - rs, rs)
        if r: secs.append({'x': round(x, 3), 'top_z': round(r[0], 3), 'bottom_z': round(r[1], 3), 'half_width': round(r[2], 3)})
    fw = P['firewall_x']
    eye_fs, eye_y, eye_z = P['eye']
    eye = F((fw + eye_fs * IN, eye_y, eye_z))
    px = fw + P['panel_fs'] * IN
    ws_poly = wins['Windshield'][0]
    ws3 = [F(hull_point(x, s)) for x, s in ws_poly]
    centre = sorted([q for q in ws3 if abs(q.y) < 0.05], key=lambda q: q.x)
    pts = {
        'frame': 'metres; x aft from the spinner tip, y right, z up from the ground at static weight',
        'pitch_from_drawing_deg': round(math.degrees(THETA), 3),
        'firewall_FS0_x': round(F((fw, 0, 1.0)).x, 3),
        'axles': {k: [round(c, 3) for c in v] for k, v in axles.items()},
        'tyre_diameter': {'main': round(P['main_tyre_d'], 3), 'nose': round(P['nose_tyre_d'], 3)},
        'propeller_hub': [round(c, 3) for c in hub], 'propeller_diameter': round(P['prop_d'], 3),
        'lights': {k: ([[round(c, 3) for c in q] for q in v] if isinstance(v, list) else [round(c, 3) for c in v]) for k, v in LIGHTS.items()},
        'eye_left_seat': [round(c, 3) for c in eye],
        'windshield': {
            'bottom_centre': [round(c, 3) for c in min(ws3, key=lambda q: q.x)],
            'top_centre': [round(c, 3) for c in max(centre, key=lambda q: q.x)] if centre else None,
            'outline': [[round(c, 3) for c in q] for q in ws3[::3]],
        },
        'panel': {
            'face_x_top': round(F((px, 0, P['panel_top'])).x, 3), 'face_x_bottom': round(F((px, 0, P['panel_bot'])).x, 3),
            'top_z': round(F((px, 0, P['panel_top'])).z, 3), 'bottom_z': round(F((px, 0, P['panel_bot'])).z, 3),
            'width': P['panel_w'],
        },
        'sections': secs,
    }

    fus = paint_textures(xs)
    skins = paint_surfaces()
    per = lambda w: ((w[1] - w[0]) / 2.5, (w[3] - w[2]) / 2.5)     # light skins ripple in small bays
    for name, maps, ripple in (('Paint', fus, (3, 2)), ('WingSkin', skins['WingSkin'], per(WING_WIN)),
                               ('StabSkin', skins['StabSkin'], per(STAB_WIN)), ('FinSkin', skins['FinSkin'], per(FIN_WIN))):
        K.material(name, base=(1, 1, 1), rough=1.0, metal=1.0, tex=maps['BC'], orm=maps['ORM'], normal=maps['N'], coat=1.0, ripple=ripple)
    K.material('WingPaint', base=(0.587, 0.595, 0.604), rough=0.2, gloss=0.3)
    K.material('TailPaint', base=(0.587, 0.595, 0.604), rough=0.2)
    K.material('Accent', base=(0.04, 0.10, 0.27), rough=0.3, coat=1.0)
    K.material('Glass', base=(0.06, 0.08, 0.09), rough=0.04, alpha=0.3)
    K.material('WindowFrame', base=(0.05, 0.05, 0.055), rough=0.6)
    K.material('Interior', base=(0.32, 0.31, 0.30), rough=0.85)
    K.material('Panel', base=(0.07, 0.07, 0.08), rough=0.6)
    K.material('Seat', base=(0.17, 0.16, 0.15), rough=0.9)
    K.material('Inlet', base=(0.02, 0.02, 0.02), rough=0.9)
    K.material('PropBlade', base=(0.10, 0.10, 0.11), rough=0.45, metal=0.6)
    K.material('PropTip', base=(0.95, 0.95, 0.95), rough=0.4)
    K.material('Metal', base=(0.7, 0.71, 0.72), rough=0.3, metal=1.0)
    K.material('GearPaint', base=(0.587, 0.595, 0.604), rough=0.35)
    K.material('Chrome', base=(0.95, 0.95, 0.96), rough=0.08, metal=1.0)
    K.material('Tyre', base=(0.03, 0.03, 0.03), rough=0.85)
    K.material('Hub', base=(0.6, 0.62, 0.64), rough=0.35, metal=0.9)
    K.material('Exhaust', base=(0.3, 0.27, 0.25), rough=0.6, metal=0.8)
    K.material('Antenna', base=(0.05, 0.05, 0.05), rough=0.5)
    K.material('NavRed', base=(0.8, 0.05, 0.05), rough=0.1, emit=(1.0, 0.05, 0.05))
    K.material('NavGreen', base=(0.05, 0.8, 0.2), rough=0.1, emit=(0.05, 1.0, 0.2))
    K.material('NavWhite', base=(0.9, 0.9, 0.9), rough=0.1, emit=(1.0, 1.0, 1.0))
    K.material('Strobe', base=(0.85, 0.85, 0.9), rough=0.1)
    K.material('Beacon', base=(0.8, 0.05, 0.03), rough=0.1, emit=(1.0, 0.05, 0.02))
    K.material('LandingLens', base=(0.85, 0.87, 0.9), rough=0.05, metal=0.3)

    to_blender = lambda p: Vector((-p.x, -p.y, p.z))
    K.build(to_blender)
    build_animations(K)
    K.export(OUT)
    bpy.ops.wm.save_as_mainfile(filepath=str(OUT / 'C172S.blend'))
    tris = sum(sum(len(p.vertices) - 2 for p in o.data.polygons) for o in K.objs)
    allp = [o.matrix_world @ Vector(c) for o in K.objs for c in o.bound_box]
    pts['built'] = {
        'length': round(max(-p.x for p in allp) - min(-p.x for p in allp), 3),
        'x_min': round(min(-p.x for p in allp), 3), 'x_max': round(max(-p.x for p in allp), 3),
        'span': round(max(p.y for p in allp) - min(p.y for p in allp), 3),
        'height': round(max(p.z for p in allp), 3), 'z_min': round(min(p.z for p in allp), 4),
        'triangles': tris, 'parts': len(K.objs), 'bones': len(K.bones),
    }
    (OUT / 'C172S_points.json').write_text(json.dumps(pts, indent=1))
    print(json.dumps(pts['built']))
    print(f'C172S: {len(K.objs)} parts, {len(K.bones)} bones, {tris} triangles')


main()
