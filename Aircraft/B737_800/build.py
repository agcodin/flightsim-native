"""Builds a Boeing 737-800 (with blended winglets) from published dimensions, entirely in code, and
exports it for Unreal.

usage: blender -b --factory-startup -P Aircraft/B737_800/build.py -- [out_dir]
       (default out_dir: Aircraft/B737_800/out; writes B737_800.fbx/.glb/.blend and the textures)

All numbers live in the parameter block below, in the frame x aft from the nose tip, y right of the
centreline, z up from the ground with the aircraft at a typical static weight. Sources are listed in
docs/737-800-geometry.md. Nothing here is copied from another 3D model.

Moving parts each ride on their own bone (control surfaces, slats, Krueger flaps, spoilers, gear legs
and doors, fans), with the bone head on the hinge and the bone along the hinge axis.
"""
import math, pathlib, sys
HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import bpy, bmesh
import numpy as np
from mathutils import Vector, Matrix
import kit
from kit import pchip, cosine_space, supercritical, symmetric, section_loop, rigid, mirror, smoothstep

args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
OUT = pathlib.Path(args[0]) if args else HERE / 'out'
OUT.mkdir(parents=True, exist_ok=True)
D2R = math.pi / 180

# ====================================================================== parameters
# Heights: Boeing's 3-view (D6-58325-6 fig 2.2.12) is drawn about 0.18 m lower than the clearance
# table (fig 2.3.5) puts door 1 and the engines, so drawing heights get SH added. The fuselage is
# stretched from the drawing's 3.89 m depth to the 4.02 m of Boeing's cross-section (fig 2.5.5), with
# its keel at 1.13, which puts the cabin floor (1.54 m above the keel) on door 1's sill at 2.67.
SH = 0.18
KEEL, CROWN = 1.13, 5.15
zf = lambda zd: KEEL + (zd - 0.95) * (CROWN - KEEL) / 3.89      # drawing fuselage height -> frame

P = dict(
    length=39.47,           # nose tip to the stabiliser tip's trailing edge (129 ft 6 in)
    fus_len=38.02,          # nose tip to the tail cone's end (APU exhaust), 124 ft 9 in
    span=35.79,             # over the winglets (117 ft 5 in)
    fus_hw=1.88,            # 3.76 m wide
    # Wing planform from the 3-view: leading edge kinks at y 5.5, trailing edge at y 5.6 (inboard
    # TE unswept); the plain wing ends at y 16.3 where the winglet blend starts.
    wing_y0=0.3, sob_y=1.88, tip_y=16.3,
    le=[(0.3, 13.79), (2.0, 15.00), (5.5, 17.55), (16.3, 23.10)],
    te=[(0.3, 21.42), (5.6, 21.42), (16.3, 24.47)],
    cp_z0=2.16, cp_slope=0.093,     # chord plane height at y 2 and its rise per metre (5.3 deg)
    incidence=1.0, washout=-2.0,
    tc=[(0.3, 0.15), (1.88, 0.14), (5.6, 0.12), (16.3, 0.105)],
    # Blended winglet: top at z 6.55 (Boeing E 6.50-6.76) and y 17.895 (half span), leaning out
    # 18 degrees; chord 0.80 m at the top (x 25.15-25.95).
    wl_top_z=6.55, wl_lean=18.0, wl_top_le=25.15, wl_top_te=25.95,
    # Movables (span ranges in y).
    flap_in=(1.95, 5.55), flap_out=(5.65, 12.3), aileron=(12.35, 16.2), flap_frac=0.30, aileron_frac=0.25,
    flight_spoilers=[(5.9, 7.25), (7.3, 8.65), (8.7, 10.05), (10.1, 11.45)],
    ground_spoilers=[(2.3, 5.2), (11.5, 12.25)],
    kruegers=[(2.0, 3.1), (3.15, 4.25)],
    slats=[(5.45, 8.2), (8.25, 11.0), (11.05, 13.75), (13.8, 16.25)], slat_chord=0.14,
    canoes=[6.4, 8.7, 11.4],
    # Engine (CFM56-7B): fan 1.549 m; nacelle 2.25 wide x 1.89 deep with a flattened bottom.
    eng_y=4.83, eng_lip_x=13.36, eng_axis_z=1.54, eng_pitch=2.5, eng_toe=0.0,
    fan_d=1.549, fan_depth=0.62, n_blades=24, fan_exit_x=16.2, core_exit_x=17.0, plug_tip_x=17.65,
    # Horizontal stabiliser: LE and TE lines from the 3-view, tip at y 7.175 (14.35 m span).
    hs_le=(34.2, 0.72), hs_te=(37.74, 0.334), hs_half=7.175, hs_z=4.54, hs_slope=0.15, elevator=0.30,
    # Fin from the 3-view (frame z): see fin_stations below. Rudder chord fraction.
    rudder=0.32, rudder_z0=5.35,
    # Landing gear (D6-58325-6 2.2.12, 7.2.5).
    nose_gear_x=4.09, nose_axle_z=0.32, main_gear_x=19.69, main_track=5.72, main_axle_z=0.53,
    main_trunnion_z=2.19,
    main_tyre_d=1.130, main_tyre_w=0.419, wheel_pitch=0.864,      # H44.5 x 16.5-21, 34 in apart
    nose_tyre_d=0.686, nose_tyre_w=0.197, nose_wheel_pitch=0.406,  # 27 x 7.75-15, 16 in apart
    # Windows, doors and exits (centres x, sizes width x height).
    window_pitch=0.508, window_w=0.254, window_h=0.356, window_z=3.59, window_x=(6.23, 30.85),
    doors_l=[('L1', 5.03, 0.86, 1.83), ('L2', 31.80, 0.86, 1.83)],
    doors_r=[('R1', 5.03, 0.76, 1.65), ('R2', 31.80, 0.76, 1.65)],
    door_sill=2.62,
    exits=[16.70, 17.78], exit_w=0.51, exit_h=0.97,
    cargo_doors=[('FWD', 8.54, 1.30, 1.22, 1.33), ('AFT', 27.95, 1.22, 1.22, 1.68)],
    pilot_eye=(2.49, 0.51, 3.74),
)
L = P['fus_len']
interp = lambda x, xs, vs: float(np.interp(x, xs, vs))

# ====================================================================== fuselage shape
# Side-view crown and keel lines (drawing heights, converted with zf) and plan half-width, read from
# the 3-view's linework.
_fx = [0.0, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0, 1.25, 1.5, 1.75, 2.0, 2.25, 2.5, 2.75, 3.0, 3.5,
       4.0, 4.5, 5.0, 6.0, 7.0, 8.0, 9.0, 10.0,
       26.0, 27.0, 28.0, 29.0, 30.0, 31.0, 32.0, 33.0, 34.0, 35.0, 36.0, 36.5, 37.0, 37.5, 37.8, L]
_fup = [2.38, 2.71, 2.81, 2.89, 2.95, 3.01, 3.06, 3.11, 3.165, 3.22, 3.35, 3.59, 3.75, 3.90, 3.99, 4.16, 4.25, 4.32, 4.44,
        4.51, 4.58, 4.62, 4.73, 4.80, 4.82, 4.83, 4.84,
        4.84, 4.84, 4.84, 4.84, 4.84, 4.84, 4.84, 4.84, 4.84, 4.84, 4.81, 4.76, 4.68, 4.52, 4.36, 4.22]
_flo = [2.38, 2.01, 1.92, 1.86, 1.81, 1.74, 1.68, 1.65, 1.58, 1.54, 1.44, 1.35, 1.25, 1.18, 1.10, 1.05, 1.00, 0.97, 0.95,
        0.95, 0.95, 0.95, 0.95, 0.95, 0.95, 0.95, 0.95,
        0.97, 1.07, 1.17, 1.28, 1.40, 1.59, 1.80, 2.03, 2.27, 2.57, 2.89, 3.05, 3.21, 3.41, 3.53, 3.60]
_fhw = [0.0, 0.16, 0.26, 0.36, 0.45, 0.49, 0.53, 0.57, 0.60, 0.64, 0.74, 0.82, 0.91, 0.99, 1.07, 1.14, 1.21, 1.28, 1.40,
        1.50, 1.59, 1.67, 1.77, 1.82, 1.85, 1.87, 1.88,
        1.88, 1.88, 1.88, 1.88, 1.84, 1.74, 1.61, 1.42, 1.18, 0.92, 0.66, 0.53, 0.40, 0.28, 0.21, 0.17]
_fup = [zf(z) for z in _fup]
_flo = [zf(z) for z in _flo]
_NT = _fup[0]
_n = _fx.index(10.0) + 1
# Round nose: interpolate in squared distance from the tip (see the 777 build).
_nose_w2 = pchip(_fx[:_n], [w * w for w in _fhw[:_n]])
_nose_u2 = pchip(_fx[:_n], [(z - _NT) ** 2 for z in _fup[:_n]])
_nose_l2 = pchip(_fx[:_n], [(_NT - z) ** 2 for z in _flo[:_n]])
_tail = slice(_n, None)
_tx = [10.0] + _fx[_tail]
_tail_u = pchip(_tx, [CROWN] + _fup[_tail])
_tail_l = pchip(_tx, [KEEL] + _flo[_tail])
_tail_w = pchip(_tx, [1.88] + _fhw[_tail])

# Cross-section shape from Boeing fig 2.5.5 (3.76 m wide, 4.02 m deep): half width / 1.88 against
# height above the keel / 4.02. The widest point is 2.10 m above the keel, the floor 1.54.
_sec_t = [0.0, 0.0065, 0.018, 0.039, 0.069, 0.105, 0.150, 0.209, 0.269, 0.328, 0.382, 0.433, 0.478, 0.522,
          0.596, 0.671, 0.745, 0.805, 0.864, 0.909, 0.944, 0.963, 0.978, 0.990, 0.997, 1.0]
_sec_n = [0.0, 0.110, 0.175, 0.278, 0.396, 0.513, 0.617, 0.715, 0.810, 0.877, 0.922, 0.948, 0.973, 0.995,
          0.991, 0.956, 0.891, 0.814, 0.705, 0.595, 0.498, 0.396, 0.312, 0.221, 0.131, 0.0]
# Ratio to a circle's half chord (2 sqrt(t (1 - t))), which is smooth at the keel and crown.
_g = pchip(_sec_t[1:-1], [n / (2 * math.sqrt(t * (1 - t))) for t, n in zip(_sec_t[1:-1], _sec_n[1:-1])])
_G_END0, _G_END1 = _g(_sec_t[1]), _g(_sec_t[-2])


def shape_g(t, x):
    g = _G_END0 if t < _sec_t[1] else _G_END1 if t > _sec_t[-2] else _g(t)
    # The radome is close to elliptical; the double-lobe section comes in behind the flight deck.
    b = smoothstep(1.0, 5.0, x)
    return 1.0 + (g - 1.0) * b


def half_f(x):
    return math.sqrt(max(0.0, _nose_w2(x))) if x < 10.0 else (1.88 if x < 26.0 else _tail_w(x))


def crown_f(x):
    return _NT + math.sqrt(max(0.0, _nose_u2(x))) if x < 10.0 else (CROWN if x < 26.0 else _tail_u(x))


def keel_f(x):
    return _NT - math.sqrt(max(0.0, _nose_l2(x))) if x < 10.0 else (KEEL if x < 26.0 else _tail_l(x))


def section(x):
    """(half width, crown z, keel z) at station x."""
    return half_f(x), crown_f(x), keel_f(x)


def surface_point(x, th):
    """Point on the fuselage at station x and angle th (0 = crown, +90 deg = right side, 180 = keel).
    Height goes as (1 + cos th) / 2 between keel and crown, half width as the section shape."""
    w, zt, zb = section(x)
    t = (1 + math.cos(th)) / 2
    s = math.sin(th)
    y = s * shape_g(t, x) * w
    return Vector((x, y, zb + (zt - zb) * t))


def side_y(x, z):
    """Half width of the fuselage at station x and height z."""
    w, zt, zb = section(x)
    t = min(1.0, max(0.0, (z - zb) / (zt - zb)))
    return 2 * math.sqrt(t * (1 - t)) * shape_g(t, x) * w


NA = 96


def build_fuselage(K):
    f = K.part('Fuselage')
    xs = [0.015 + 9.985 * (i / 70) ** 1.6 for i in range(71)]
    x = 10.0
    while x < 26.0:
        x += 0.5; xs.append(x)
    xs += [26.0 + (L - 26.0) * i / 48 for i in range(1, 49)]
    xs = sorted(set(round(v, 4) for v in xs if v > 0))
    rings = []
    for x in xs:
        rings.append(f.verts([surface_point(x, -math.pi + 2 * math.pi * k / NA) for k in range(NA)]))
    f.grid(rings, 'Paint', uv=lambda i, k: (xs[i] / L, k / NA))
    tip = Vector((0.0, 0.0, _NT))
    for fc in f.fan(rings[0], tip, 'Paint', flip=True):
        if fc:
            for l in fc.loops:
                l[f.uv].uv = (0.0, 0.5)
    f.ngon(rings[-1], 'DarkMetal', flip=False)
    bmesh.ops.reverse_faces(f.bm, faces=f.bm.faces[:])
    # APU exhaust: a short dark tube out of the end face.
    end = Vector((L, 0, (_flo[-1] + _fup[-1]) / 2))
    f.tube(end - Vector((0.2, 0, 0)), end + Vector((0.08, 0, 0)), 0.15, 'DarkMetal', n=20)
    return xs


def build_fairing(K):
    """Wing-body fairing from x 13.0 to 23.5: a shallow belly under the wing box (0.10 m below the
    keel from x 14.5 to 18.2) that fades out ahead of the main wheel wells, and a fillet that wraps
    the wing root up to about the wing's upper surface. Uses the fuselage's texture so the
    cheatline and the painted wheel wells carry on across it."""
    f = K.part('Fairing')
    x0, x1 = 13.0, 23.5
    sm = lambda t: t * t * (3 - 2 * t)
    def belly(x):
        if x < 14.5: return sm(max(0.0, (x - x0) / (14.5 - x0)))
        if x > 18.2: return sm(max(0.0, (18.9 - x) / 0.7))
        return 1.0
    def fillet(x):
        if x < 14.0: return sm(max(0.0, (x - x0) / 1.0))
        if x > 22.0: return sm(max(0.0, (x1 - x) / 1.5))
        return 1.0
    xs = [x0 + (x1 - x0) * i / 70 for i in range(71)]
    nk = 64
    rings = []
    for x in xs:
        b, fl = belly(x), fillet(x)
        ring = []
        for k in range(nk + 1):        # right side (th 70) under the keel to the left (th 290)
            th = math.radians(70 + 220 * k / nk)
            p = surface_point(x, th)
            s, c = math.sin(th), math.cos(th)
            # Belly: flatten the lower lobe to a 0.10 m deeper, flatter bottom.
            low = max(0.0, -c)
            p.z -= 0.10 * b * low ** 1.5
            p.y += math.copysign(0.06 * b * low ** 0.6 * abs(s), s)
            # Wing-root fillet: bulge out around the wing (z 1.7-2.7) on each side.
            zr = P['cp_z0'] - 0.05
            bump = math.exp(-((p.z - zr) / 0.42) ** 2)
            p.y += math.copysign(0.32 * fl * bump * abs(s) ** 2, s)
            p.y += math.copysign(0.004, s)
            ring.append(f.verts([p])[0])
        rings.append(ring)
    def uv(i, k):
        th = math.radians(70 + 220 * k / nk)
        return (xs[i] / L, ((th + math.pi) % (2 * math.pi)) / (2 * math.pi))
    f.grid(rings, 'Paint', closed=False, uv=uv)
    bmesh.ops.reverse_faces(f.bm, faces=f.bm.faces[:])


# ====================================================================== wing
_ley, _lex = [r[0] for r in P['le']], [r[1] for r in P['le']]
_tey, _tex = [r[0] for r in P['te']], [r[1] for r in P['te']]


def cp_z(y):
    return P['cp_z0'] + P['cp_slope'] * (y - 2.0)


def wing_frame(y):
    le_x, te = interp(y, _ley, _lex), interp(y, _tey, _tex)
    th = interp(y, [r[0] for r in P['tc']], [r[1] for r in P['tc']])
    span_t = max(0.0, min(1.0, (y - P['sob_y']) / (P['tip_y'] - P['sob_y'])))
    twist = P['incidence'] + P['washout'] * span_t
    return Vector((le_x, y, cp_z(y))), te - le_x, th, twist


def rear_spar(y):
    """Chord fraction where the fixed wing ends and the trailing-edge surface starts."""
    if y >= P['aileron'][0] - 0.01: return 1 - P['aileron_frac']
    return 1 - P['flap_frac']


def slat_chord(y):
    return P['slat_chord']


def wing_point(y, u, zc, side=1):
    le, c, th, tw = wing_frame(y)
    px, pz = u * c, zc * c
    a = tw * D2R
    cx = 0.4 * c
    rx = cx + (px - cx) * math.cos(a) + pz * math.sin(a)
    rz = -(px - cx) * math.sin(a) + pz * math.cos(a)
    return Vector((le.x + rx, side * le.y, le.z + rz))


_af = {}
def airfoil_at(y):
    th = wing_frame(y)[2]
    key = round(th, 4)
    if key not in _af:
        _af[key] = supercritical(th, n=28, camber=0.014)
    return _af[key]


def wing_panel(part, ys, u0f, u1f, mat, n=16, side=1, close_ends=True):
    f0 = u0f if callable(u0f) else (lambda y, v=u0f: v)
    f1 = u1f if callable(u1f) else (lambda y, v=u1f: v)
    rings = []
    for y in ys:
        up, lo = airfoil_at(y)
        loop = section_loop(up, lo, f0(y), f1(y), n)
        rings.append(part.verts([wing_point(y, u, z) for u, z in loop]))
    m = len(rings[0])
    part.grid(rings, mat, uv=lambda i, k: (k / m, (ys[i] - ys[0]) / max(1e-6, ys[-1] - ys[0])))
    if close_ends:
        part.ngon(rings[0], mat, flip=side > 0)
        part.ngon(rings[-1], mat, flip=side < 0)
    return rings


def span_stations(y0, y1, step=0.6):
    n = max(2, int(math.ceil((y1 - y0) / step)))
    return [y0 + (y1 - y0) * i / n for i in range(n + 1)]


def hinge_bone(K, name, y0, y1, uf, side, parent='Root', below=False):
    f = uf if callable(uf) else (lambda y, v=uf: v)
    def pt(y):
        up, lo = airfoil_at(y)
        zc = 0.0 if not below else pchip([p[0] for p in lo], [p[1] for p in lo])(f(y))
        return wing_point(y, f(y), zc, side)
    a, b = pt(y0), pt(y1)
    return K.bone(name, parent, a, b - a)


SURFACES = lambda: (('FlapIn', P['flap_in']), ('FlapOut', P['flap_out']), ('Aileron', P['aileron']))


def winglet_spine():
    """Spine of the blended winglet in the (y, z) plane: leaves the wing tip along the chord plane,
    turns up on an arc and runs straight, leaning out wl_lean degrees, to the top at the half span.
    Returns a list of (y, z, ny, nz, s) with (ny, nz) the unit normal (the local 'up' of the section)
    and s 0..1 along the spine."""
    y0, z0 = P['tip_y'], cp_z(P['tip_y'])
    a0 = math.atan(P['cp_slope'])
    a1 = math.radians(90 - P['wl_lean'])
    ytop, ztop = P['span'] / 2 - 0.035, P['wl_top_z']     # spine on the mid surface; skin reaches the half span
    def run(R):
        # Arc from angle a0 to a1 with radius R, then straight to z = ztop.
        cy, cz = y0 - R * math.sin(a0), z0 + R * math.cos(a0)
        ya, za = cy + R * math.sin(a1), cz - R * math.cos(a1)
        L2 = (ztop - za) / math.sin(a1)
        return ya + L2 * math.cos(a1), (cy, cz, ya, za, L2)
    lo, hi = 0.05, 2.5
    for _ in range(60):
        R = (lo + hi) / 2
        y_end, _ = run(R)
        if y_end > ytop: hi = R      # a larger radius carries the turn further out
        else: lo = R
    _, (cy, cz, ya, za, L2) = run(R)
    arc = R * (a1 - a0)
    tot = arc + L2
    pts = []
    n_arc, n_line = 10, 6
    for i in range(n_arc + 1):
        a = a0 + (a1 - a0) * i / n_arc
        pts.append((cy + R * math.sin(a), cz - R * math.cos(a), -math.sin(a), math.cos(a), (R * (a - a0)) / tot))
    for i in range(1, n_line + 1):
        d = L2 * i / n_line
        pts.append((ya + d * math.cos(a1), za + d * math.sin(a1), -math.sin(a1), math.cos(a1), (arc + d) / tot))
    return pts


def build_winglet(K, side, sname):
    w = K.part(f'Winglet_{sname}')
    le0, c0 = wing_frame(P['tip_y'])[0].x, wing_frame(P['tip_y'])[1]
    te0 = le0 + c0
    up, lo = airfoil_at(P['tip_y'])
    rings = []
    spine = winglet_spine()
    tw = (P['incidence'] + P['washout']) * D2R
    for y, z, ny, nz, s in spine:
        # LE sweeps back quickly through the blend, chord tapers to the top chord.
        e = s ** 0.8
        le = le0 + (P['wl_top_le'] - le0) * e
        te = te0 + (P['wl_top_te'] - te0) * s
        c = te - le
        loop = section_loop(up, lo, 0.0, 1.0, 14)
        pts = []
        for u, zc in loop:
            # Keep the wing's twist at the root of the blend, fading out up the winglet.
            t = tw * (1 - s)
            px = (u - 0.4) * c
            dx = px * math.cos(t) + zc * c * math.sin(t)
            dn = -px * math.sin(t) + zc * c * math.cos(t)
            pts.append(Vector((le + 0.4 * c + dx, side * (y + ny * dn), z + nz * dn)))
        rings.append(w.verts(pts))
    m = len(rings[0])
    w.grid(rings, 'WingPaint', uv=lambda i, k: (k / m, i / len(rings)))
    w.ngon(rings[-1], 'WingPaint', flip=side < 0)
    if side < 0:
        bmesh.ops.reverse_faces(w.bm, faces=w.bm.faces[:])
    return spine


def build_wings(K):
    tip = P['tip_y']
    all_le = P['kruegers'] + P['slats']
    for side, sname in ((1, 'R'), (-1, 'L')):
        wing = K.part(f'Wing_{sname}')
        cuts = sorted({P['wing_y0'], P['sob_y'], 5.5, 5.6, tip, *[v for s_ in P['slats'] for v in s_],
                       *[v for _, r in SURFACES() for v in r]})
        cuts = [c for c in cuts if c <= tip]
        slat_at = lambda y: any(a <= y <= b for a, b in P['slats'])
        surf_at = lambda y: any(a <= y <= b for _, (a, b) in SURFACES())
        for y0, y1 in zip(cuts, cuts[1:]):
            ym = (y0 + y1) / 2
            u0 = slat_chord if slat_at(ym) else 0.0
            u1 = rear_spar if surf_at(ym) else 1.0
            wing_panel(wing, span_stations(y0, y1), u0, u1, 'WingPaint', n=18)
        # Slats outboard of the engine.
        for i, (y0, y1) in enumerate(P['slats']):
            nm = f'Slat{i + 1}'
            a = wing_point(y0, 0.05, 0, side); bb = wing_point(y1, 0.05, 0, side)
            s = K.part(f'{nm}_{sname}', K.bone(f'{nm}_{sname}', 'Root', a, bb - a))
            wing_panel(s, span_stations(y0, y1), 0.0, lambda y: slat_chord(y) - 0.004, 'BareMetal', n=10)
        # Trailing edge surfaces, hinged just behind the rear spar.
        for nm, (y0, y1) in SURFACES():
            b = hinge_bone(K, f'{nm}_{sname}', y0, y1, lambda y: rear_spar(y) + 0.01, side)
            s = K.part(f'{nm}_{sname}', b)
            wing_panel(s, span_stations(y0, y1), lambda y: rear_spar(y) + 0.006, 1.0, 'WingPaint', n=12)
        # Spoilers: thin plates on the upper surface over the flap leading edges. Flight spoilers
        # move with the speedbrake; the two ground spoilers get bones but no clip.
        sp = [(f'Spoiler{i + 1}', r) for i, r in enumerate(P['flight_spoilers'])] + \
             [(f'GroundSpoiler{i + 1}', r) for i, r in enumerate(P['ground_spoilers'])]
        for nm, (y0, y1) in sp:
            u_from = lambda y: rear_spar(y) - 0.10
            b = hinge_bone(K, f'{nm}_{sname}', y0, y1, u_from, side)
            s = K.part(f'{nm}_{sname}', b)
            rings = []
            for y in span_stations(y0, y1, 0.8):
                up, lo = airfoil_at(y)
                fu = pchip([p[0] for p in up], [p[1] for p in up])
                ua, ub = u_from(y), rear_spar(y) + 0.09
                us = [ua + (ub - ua) * j / 8 for j in range(9)]
                top = [wing_point(y, u, fu(u) + 0.0018) for u in us]
                bot = [wing_point(y, u, fu(u) - 0.005 * (1 - (j / 8) ** 2)) for j, u in enumerate(reversed(us))]
                rings.append(s.verts(top + bot))
            s.grid(rings, 'WingPaint', uv=lambda i, k: (0, 0))
            s.ngon(rings[0], 'WingPaint', flip=True); s.ngon(rings[-1], 'WingPaint')
        # Krueger flaps: panels folded flat into the lower surface at the leading edge, inboard of
        # the engine, hinged at their forward edge.
        for i, (y0, y1) in enumerate(P['kruegers']):
            nm = f'Krueger{i + 1}'
            b = hinge_bone(K, f'{nm}_{sname}', y0, y1, 0.02, side, below=True)
            s = K.part(f'{nm}_{sname}', b)
            rings = []
            for y in span_stations(y0, y1):
                up, lo = airfoil_at(y)
                fl = pchip([p[0] for p in lo], [p[1] for p in lo])
                us = [0.02 + 0.11 * j / 6 for j in range(7)]
                pts = [wing_point(y, u, fl(u) - 0.0015) for u in us] + [wing_point(y, u, fl(u) + 0.004) for u in reversed(us)]
                rings.append(s.verts(pts))
            s.grid(rings, 'BareMetal', uv=lambda i, k: (0, 0))
            s.ngon(rings[0], 'BareMetal', flip=True); s.ngon(rings[-1], 'BareMetal')
        if side < 0:
            for p in K.parts:
                if p.name.endswith('_L') and not getattr(p, 'mirrored', False):
                    for v in p.bm.verts:
                        if v.co.y > 0: v.co.y = -v.co.y
                    bmesh.ops.reverse_faces(p.bm, faces=p.bm.faces[:])
                    p.mirrored = True
        build_winglet(K, side, sname)
        # Flap track fairings ("canoes") under the trailing edge.
        for y in P['canoes']:
            fx = K.part(f'Canoe_{sname}_{y:.0f}')
            le, c, th, tw = wing_frame(y)
            x0 = le.x + c * 0.50
            x1 = le.x + c * 1.22
            up, lo = airfoil_at(y)
            zt = wing_point(y, 0.7, pchip([p[0] for p in lo], [p[1] for p in lo])(0.7)).z
            prof = [(0, 0.03), (0.1, 0.11), (0.35, 0.17), (0.7, 0.15), (0.92, 0.08), (1.0, 0.02)]
            fx.revolve((x0, side * y, zt - 0.12), (1, 0, 0.03), [(s_ * (x1 - x0), r) for s_, r in prof], 'WingPaint', n=14,
                       cap_start='WingPaint', cap_end='WingPaint')
            for v in fx.bm.verts:
                if v.co.z > zt + 0.04: v.co.z = zt + 0.04


# ====================================================================== engine
def nac_ring(o, ax, e1, e2, s, W, up, lo, n, e_lo=3.0):
    """Ring of the nacelle at s along the axis: half width W, top `up` above the axis and bottom `lo`
    below it, the lower half a flatter superellipse (the CFM56-7's flattened bottom). k = 0 at the
    top, running round the right side (e2)."""
    c = o + ax * s
    pts = []
    for k in range(n):
        a = 2 * math.pi * k / n
        ca, sa = math.cos(a), math.sin(a)
        if ca >= 0:
            pts.append(c + e1 * (up * ca) + e2 * (W * sa))
        else:
            ex = 2 / e_lo
            pts.append(c - e1 * (lo * abs(ca) ** ex) + e2 * (W * math.copysign(abs(sa) ** ex, sa)))
    return pts


def build_engines(K):
    lip = P['eng_lip_x']
    s_fan_exit, s_core, s_plug = P['fan_exit_x'] - lip, P['core_exit_x'] - lip, P['plug_tip_x'] - lip
    rfan = P['fan_d'] / 2
    for side, sname in ((1, 'R'), (-1, 'L')):
        y = side * P['eng_y']
        o = Vector((lip, y, P['eng_axis_z']))
        ax = Vector((1, 0, 0))
        ax.rotate(Matrix.Rotation(P['eng_pitch'] * D2R, 3, 'Y'))       # front up: axis tilts down aft
        e1 = Vector((0, 0, 1)); e1 = (e1 - ax * e1.dot(ax)).normalized()
        e2 = ax.cross(e1)           # same handedness as kit.revolve, so the faces point out
        n = 64
        nac = K.part(f'Nacelle_{sname}')
        # Outer cowl stations (s from the lip, half width, top, bottom) from the 3-view.
        outer = [(0.0, 0.90, 0.80, 0.77), (0.04, 0.95, 0.85, 0.82), (0.14, 0.98, 0.88, 0.86), (0.34, 1.0, 0.89, 0.89),
                 (0.64, 1.05, 0.92, 0.93), (1.14, 1.10, 0.94, 0.96), (1.64, 1.125, 0.93, 0.95), (2.14, 1.11, 0.90, 0.92),
                 (2.54, 1.06, 0.86, 0.86), (s_fan_exit - 0.05, 0.92, 0.78, 0.74), (s_fan_exit, 0.88, 0.76, 0.72)]
        rings = [nac.verts(nac_ring(o, ax, e1, e2, s, W, u, l, n)) for s, W, u, l in outer]
        nac.grid(rings, 'EnginePaint', uv=lambda i, k: (0, 0), mat_fn=lambda i, k: 'BareMetal' if i < 2 else 'EnginePaint')
        # Inlet: lip in to the fan face (round at the fan).
        inl = [(0.0, 0.90, 0.80, 0.77), (0.03, 0.84, 0.76, 0.72), (0.18, rfan + 0.04, rfan + 0.04, rfan + 0.0),
               (P['fan_depth'], rfan + 0.01, rfan + 0.01, rfan + 0.01)]
        rings = [nac.verts(nac_ring(o, ax, e1, e2, s, W, u, l, n, e_lo=3.0 if i < 2 else 2.0)) for i, (s, W, u, l) in enumerate(inl)]
        fs = nac.grid(rings, 'Inlet', uv=lambda i, k: (0, 0))
        for fc in fs: fc.normal_flip()
        # Bypass duct inside the cowl.
        duct = [(P['fan_depth'] + 0.25, rfan, rfan, rfan), (s_fan_exit, 0.80, 0.70, 0.66)]
        rings = [nac.verts(nac_ring(o, ax, e1, e2, s, W, u, l, n, e_lo=2.0)) for s, W, u, l in duct]
        fs = nac.grid(rings, 'DarkMetal', uv=lambda i, k: (0, 0))
        for fc in fs: fc.normal_flip()
        # Core cowl to the core nozzle, the nozzle lip and the exhaust plug.
        core = [(P['fan_depth'] + 0.3, 0.42), (s_fan_exit - 0.6, 0.62), (s_fan_exit - 0.1, 0.60), (s_fan_exit + 0.3, 0.52), (s_core, 0.41)]
        nac.revolve(o, ax, core, 'EnginePaint', n=48, ref=(0, 0, 1))
        nac.revolve(o, ax, [(s_core, 0.41), (s_core + 0.03, 0.37)], 'DarkMetal', n=48, ref=(0, 0, 1))
        plug = [(s_core - 0.25, 0.34), (s_core + 0.1, 0.30), (s_plug - 0.2, 0.08), (s_plug, 0.01)]
        nac.revolve(o, ax, plug, 'Exhaust', n=40, ref=(0, 0, 1))
        # Fan: spinner and blades on their own bone.
        fb = K.bone(f'Fan_{sname}', 'Root', o + ax * P['fan_depth'], ax)
        fan = K.part(f'Fan_{sname}', fb)
        fan.revolve(o + ax * (P['fan_depth'] - 0.36), ax, [(0.0, 0.0), (0.03, 0.06), (0.15, 0.17), (0.3, 0.24), (0.38, 0.26), (0.48, 0.27)],
                    'Spinner', n=32, ref=(0, 0, 1))
        hub = o + ax * (P['fan_depth'] + 0.03)
        f1 = Vector((0, 0, 1)); f2 = ax.cross(f1)
        for b in range(P['n_blades']):
            a0 = 2 * math.pi * b / P['n_blades']
            rows = []
            for j in range(7):
                r = 0.27 + (rfan - 0.285) * j / 6
                twist = (55 - 35 * j / 6) * D2R
                sweep = 0.08 * (j / 6) ** 2
                chord = 0.26 + 0.06 * math.sin(math.pi * j / 6)
                ang = a0 + 0.1 * (j / 6) ** 1.5
                radial = f1 * math.cos(ang) + f2 * math.sin(ang)
                tang = ax.cross(radial)
                lead = hub + radial * r + ax * (-0.1 + sweep)
                cdir = (ax * math.cos(twist) + tang * math.sin(twist)) * chord
                thick = radial.cross(cdir).normalized() * 0.006 * (1.5 - j / 6)
                rows.append(fan.verts([lead + cdir * t + thick * math.sin(math.pi * t) for t in (0, 0.25, 0.5, 0.75, 1.0)] +
                                      [lead + cdir * t - thick * math.sin(math.pi * t) for t in (0.75, 0.5, 0.25)]))
            fan.grid(rows, 'FanBlade', uv=lambda i, k: (0, 0))
        # Pylon: a slim strut from the nacelle's top (x 13.9 to the fan cowl's end) up and back into
        # the wing's leading edge and lower surface.
        py = K.part(f'Pylon_{sname}')
        le, c, _, _ = wing_frame(abs(y))
        wz = wing_point(abs(y), 0.05, 0.0).z
        z0 = P['eng_axis_z'] + 0.80
        rings = []
        for t in cosine_space(0.0, 1.0, 8, ends=False):
            z = z0 + (wz + 0.05 - z0) * t
            x0 = 13.95 + t * (le.x - 0.15 - 13.95)
            x1 = P['fan_exit_x'] + 0.2 + t * (le.x + 0.45 * c - P['fan_exit_x'] - 0.2)
            up, lo = symmetric(min(0.2, 0.36 / (x1 - x0)), n=12)
            loop = up + list(reversed(lo))[1:-1]
            rings.append(py.verts([Vector((x0 + u * (x1 - x0), y + side * zz * (x1 - x0), z)) for u, zz in loop]))
        py.grid(rings, 'EnginePaint', uv=lambda i, k: (0, 0))
        py.ngon(rings[-1], 'EnginePaint', flip=False)
        if side < 0:
            bmesh.ops.reverse_faces(py.bm, faces=py.bm.faces[:])
        # Aft pylon fairing under the wing, over the core exhaust, back past the trailing edge.
        af = K.part(f'PylonAft_{sname}')
        lo_z = lambda x: wing_point(abs(y), min(1.0, (x - le.x) / c), -0.05).z
        a0 = Vector((P['fan_exit_x'] + 0.1, y, P['eng_axis_z'] + 0.62))
        a1 = Vector((le.x + c * 0.98, y, lo_z(le.x + c * 0.9) - 0.04))
        d = a1 - a0
        af.revolve(a0, d, [(0, 0.10), (0.6, 0.2), (0.5 * d.length, 0.21), (0.85 * d.length, 0.14), (d.length, 0.03)],
                   'EnginePaint', n=16, cap_start='EnginePaint', cap_end='EnginePaint')
        for v in af.bm.verts:   # flatten the sides a little: it is narrower than it is deep
            v.co.y = y + (v.co.y - y) * 0.75


# ====================================================================== tail
def hs_le(yy): return P['hs_le'][0] + P['hs_le'][1] * (yy - 2.0)
def hs_te(yy): return P['hs_te'][0] + P['hs_te'][1] * (yy - 2.0)


def build_tail(K):
    half = P['hs_half']
    up, lo = symmetric(0.10, n=22)
    for side, sname in ((1, 'R'), (-1, 'L')):
        def hs_pt(yy, u, zc):
            le, te = hs_le(yy), hs_te(yy)
            if yy > half - 0.35:          # rounded leading corner at the tip
                k = (yy - (half - 0.35)) / 0.35
                le = le + (te - le) * 0.55 * (1 - math.sqrt(max(0.0, 1 - k * k)))
            c = te - le
            return Vector((le + u * c, side * yy, P['hs_z'] + (yy - 2.0) * P['hs_slope'] + zc * c))
        def panel(part, ys, u0, u1, mat):
            rings = [part.verts([hs_pt(yy, u, z) for u, z in section_loop(up, lo, u0, u1, 14)]) for yy in ys]
            part.grid(rings, mat, uv=lambda i, k: (0, 0))
            part.ngon(rings[0], mat, flip=True); part.ngon(rings[-1], mat)
        piv = hs_pt(0.8, 0.70, 0)
        st = K.part(f'Stab_{sname}', K.bone(f'Stab_{sname}', 'Root', piv, (0, side, 0)))
        e = 1 - P['elevator']
        y_el0, y_el1 = 0.95, half - 0.3
        panel(st, [0.3, y_el0], 0.0, 1.0, 'WingPaint')
        panel(st, span_stations(y_el0, y_el1, 0.6), 0.0, e, 'WingPaint')
        panel(st, span_stations(y_el1, half, 0.08), 0.0, 1.0, 'WingPaint')
        a = hs_pt(y_el0, e + 0.01, 0); b = hs_pt(y_el1, e + 0.01, 0)
        el = K.part(f'Elevator_{sname}', K.bone(f'Elevator_{sname}', f'Stab_{sname}', a, b - a))
        panel(el, span_stations(y_el0, y_el1, 0.6), e + 0.008, 1.0, 'WingPaint')
        if side < 0:
            for p in (st, el):
                bmesh.ops.reverse_faces(p.bm, faces=p.bm.faces[:])
    # Fin: stations (frame z, LE x, TE x). The 3-view's fin rises 7.71 m above the crown; it is
    # scaled to 7.40 so the tip sits at the published 12.55 m height.
    fs = FIN_STATIONS
    fz = [r[0] for r in fs]; fle = [r[1] for r in fs]; fte = [r[2] for r in fs]
    top = fz[-1]
    def fin_pt(zz, u, zc):
        le, te = interp(zz, fz, fle), interp(zz, fz, fte)
        if zz > top - 0.55:              # rounded leading corner at the tip
            k = (zz - (top - 0.55)) / 0.55
            le = le + (te - le) * 0.45 * (1 - math.sqrt(max(0.0, 1 - k * k)))
        c = te - le
        return Vector((le + u * c, zc * c, zz))
    def fpanel(part, hs, u0, u1, mat):
        rings = []
        for h in hs:
            c = interp(h, fz, fte) - interp(h, fz, fle)
            t = interp(h, [4.6, top], [0.68, 0.24]) / c
            fu, fl = symmetric(min(0.16, t), n=22)
            rings.append(part.verts([fin_pt(h, u, z) for u, z in section_loop(fu, fl, u0, u1, 16)]))
        part.grid(rings, mat, uv=lambda i, k: (0, 0))
        part.ngon(rings[0], mat, flip=True); part.ngon(rings[-1], mat)
    fin = K.part('Fin')
    r0 = P['rudder_z0']
    e = 1 - P['rudder']
    fpanel(fin, span_stations(fz[0], r0, 0.4), 0.0, 1.0, 'TailPaint')
    fpanel(fin, span_stations(r0, top - 0.3, 0.6), 0.0, e, 'TailPaint')
    fpanel(fin, span_stations(top - 0.3, top, 0.1), 0.0, 1.0, 'TailPaint')
    a = fin_pt(r0, e + 0.01, 0); b = fin_pt(top - 0.3, e + 0.01, 0)
    rd = K.part('Rudder', K.bone('Rudder', 'Root', a, b - a))
    fpanel(rd, span_stations(r0, top - 0.3, 0.6), e + 0.008, 1.0, 'TailPaint')
    for p in (fin, rd):
        bmesh.ops.reverse_faces(p.bm, faces=p.bm.faces[:])
    # Dorsal fin: leaves the crown at x 27.8 and curves up into the fin LE at about (33.0, 6.6).
    df = K.part('Dorsal')
    rings = []
    x_a, x_b = 27.8, 33.1
    z_b = interp(x_b, fle, fz)
    for t in cosine_space(0, 1, 16, ends=False):
        x = x_a + (x_b - x_a) * t
        zt = crown_f(x)
        h = 0.01 + (z_b + 0.02 - CROWN) * t ** 2.2
        w = 0.05 + 0.30 * t ** 1.2
        rings.append(df.verts([(x, -w, zt - 0.12), (x, -w * 0.75, zt + h * 0.55), (x, -w * 0.3, zt + h * 0.93), (x, 0, zt + h),
                               (x, w * 0.3, zt + h * 0.93), (x, w * 0.75, zt + h * 0.55), (x, w, zt - 0.12)]))
    df.grid(rings, 'TailPaint', closed=False, uv=lambda i, k: (0, 0))
    bmesh.ops.reverse_faces(df.bm, faces=df.bm.faces[:])


def _fin_stations():
    zs = lambda zd: CROWN + (zd - 4.84) * (12.55 - CROWN) / (12.55 - 4.84)
    # 3-view (drawing z, LE x, TE x); extended below the crown so the root sits inside the tail cone.
    raw = [(4.84, 31.76, 36.96), (6.0, 32.60, 37.19), (8.0, 34.06, 37.58), (10.0, 35.51, 37.98),
           (12.0, 36.96, 38.37), (12.55, 37.36, 38.50)]
    st = [(zs(z), le, te) for z, le, te in raw]
    z0 = 4.55
    k_le = (st[1][1] - st[0][1]) / (st[1][0] - st[0][0]); k_te = (st[1][2] - st[0][2]) / (st[1][0] - st[0][0])
    return [(z0, st[0][1] - k_le * (st[0][0] - z0), st[0][2] - k_te * (st[0][0] - z0))] + st


FIN_STATIONS = _fin_stations()


# ====================================================================== landing gear
def tyre(part, center, d, w):
    r = d / 2
    c = Vector(center)
    prof = [(-w / 2 + 0.02, r * 0.6), (-w / 2, r * 0.74), (-w / 2 + 0.004, r * 0.87), (-w / 2 + 0.03, r * 0.97), (-w / 2 + 0.08, r)]
    tread = w - 0.16
    for g in range(4):
        gc = -tread / 2 + tread * (g + 0.5) / 4
        prof += [(gc - 0.009, r), (gc - 0.006, r - 0.009), (gc + 0.006, r - 0.009), (gc + 0.009, r)]
    prof += [(w / 2 - 0.08, r), (w / 2 - 0.03, r * 0.97), (w / 2 - 0.004, r * 0.87), (w / 2, r * 0.74), (w / 2 - 0.02, r * 0.6)]
    part.revolve(c, (0, 1, 0), prof, 'Tyre', n=36, ref=(1, 0, 0))
    hub = [(-w / 2 + 0.008, 0.0), (-w / 2 + 0.008, r * 0.3), (-w / 2 + 0.035, r * 0.5), (-w / 2 + 0.015, r * 0.6)]
    part.revolve(c, (0, 1, 0), hub, 'Hub', n=24, ref=(1, 0, 0))
    hub2 = [(w / 2 - 0.015, r * 0.6), (w / 2 - 0.035, r * 0.5), (w / 2 - 0.008, r * 0.3), (w / 2 - 0.008, 0.0)]
    part.revolve(c, (0, 1, 0), hub2, 'Hub', n=24, ref=(1, 0, 0))


NOSE_DOOR = dict(x0=2.35, x1=4.45, y_in=0.02, y_out=0.40)


def build_gear(K):
    # Nose gear: vertical leg at x 4.09, twin wheels; retracts forward about a pivot in the well.
    nx = P['nose_gear_x']
    keel = keel_f(nx)
    pivot = Vector((nx, 0, keel + 0.42))
    K.bone('NoseGear', 'Root', pivot, (0, 1, 0))
    ng = K.part('NoseGear', 'NoseGear')
    axle = Vector((nx, 0, P['nose_axle_z']))
    ng.tube(pivot + Vector((0, 0, 0.05)), axle + Vector((0, 0, 0.62)), 0.085, 'GearPaint', n=16)
    ng.tube(axle + Vector((0, 0, 0.66)), axle + Vector((0, 0, 0.05)), 0.055, 'Chrome', n=14)
    ng.tube(axle + Vector((0, -P['nose_wheel_pitch'] / 2 - 0.05, 0)), axle + Vector((0, P['nose_wheel_pitch'] / 2 + 0.05, 0)), 0.04, 'GearPaint', n=10)
    ng.box(axle + Vector((0, 0, 0.08)), (0.16, 0.26, 0.12), 'GearPaint', bevel=0.02)
    ng.tube(pivot + Vector((0.55, 0, 0.0)), axle + Vector((0.02, 0, 0.75)), 0.04, 'GearPaint', n=10)    # drag brace
    ng.box(axle + Vector((0.12, 0, 0.35)), (0.05, 0.1, 0.32), 'GearPaint', rot=Matrix.Rotation(-0.4, 3, 'Y'), bevel=0.01)   # torque links
    for s in (1, -1):
        tyre(ng, axle + Vector((0, s * P['nose_wheel_pitch'] / 2, 0)), P['nose_tyre_d'], P['nose_tyre_w'])
    # Taxi light on the strut.
    ng.box(axle + Vector((-0.12, 0, 0.92)), (0.08, 0.16, 0.1), 'Light', bevel=0.01)
    # Two doors under the well, hinged on their outer edges; open while the gear is down.
    nd = NOSE_DOOR
    def under(x, y, off):
        w, zt, zb = section(x)
        # Height on the lower surface at half width y.
        lo, hi = 0.0, 0.5
        for _ in range(30):
            mid = (lo + hi) / 2
            if side_y(x, zb + (zt - zb) * mid) < y: lo = mid
            else: hi = mid
        z = zb + (zt - zb) * lo
        return Vector((x, y, z - off))
    for s, nm in ((1, 'R'), (-1, 'L')):
        h0, h1 = under(nd['x0'], nd['y_out'], -0.01), under(nd['x1'], nd['y_out'], -0.01)
        b = K.bone(f'NoseDoor_{nm}', 'Root', (h0.x, s * h0.y, h0.z), Vector((h1.x - h0.x, s * (h1.y - h0.y), h1.z - h0.z)).normalized())
        d = K.part(f'NoseDoor_{nm}', b)
        rings = []
        for x in [nd['x0'] + (nd['x1'] - nd['x0']) * i / 14 for i in range(15)]:
            ys = [nd['y_in'] + (nd['y_out'] - nd['y_in']) * j / 6 for j in range(7)]
            pts = [under(x, y, 0.012) for y in ys] + [under(x, y, -0.015) for y in reversed(ys)]
            rings.append(d.verts([Vector((q.x, s * q.y, q.z)) for q in pts]))
        d.grid(rings, 'Paint', uv=lambda i, k: (0.11, 0.02))
        d.ngon(rings[0], 'Paint', flip=True); d.ngon(rings[-1], 'Paint')
        if s < 0:
            bmesh.ops.reverse_faces(d.bm, faces=d.bm.faces[:])

    # Main gear: vertical leg at y +-2.86 from the trunnion in the wing (z 2.19) to the axle, a side
    # brace inboard, two wheels 0.864 m apart. Retracts inboard so the wheels lie flat in the belly;
    # the 737 has no doors over the wheels, only a strut door on the leg.
    for s, nm in ((1, 'R'), (-1, 'L')):
        gx, gy = P['main_gear_x'], s * P['main_track'] / 2
        trunnion = Vector((gx, gy, P['main_trunnion_z']))
        K.bone(f'MainGear_{nm}', 'Root', trunnion, (1, 0, 0))
        mg = K.part(f'MainGear_{nm}', f'MainGear_{nm}')
        axle = Vector((gx, gy, P['main_axle_z']))
        piston_top = axle + Vector((0, 0, 0.72))
        mg.tube(trunnion + Vector((0, 0, 0.1)), piston_top, 0.13, 'GearPaint', n=20)
        mg.tube(piston_top + Vector((0, 0, 0.05)), axle + Vector((0, 0, 0.1)), 0.09, 'Chrome', n=16)
        mg.tube(axle + Vector((0, -P['wheel_pitch'] / 2 - 0.08, 0)), axle + Vector((0, P['wheel_pitch'] / 2 + 0.08, 0)), 0.07, 'GearPaint', n=12)
        mg.box(axle + Vector((0, 0, 0.12)), (0.24, 0.3, 0.2), 'GearPaint', bevel=0.03)
        mg.tube(Vector((gx + 0.05, gy, 1.25)), Vector((gx + 0.05, s * 1.75, 2.0)), 0.05, 'GearPaint', n=10)        # side brace
        mg.tube(trunnion + Vector((0.9, 0, -0.05)), trunnion + Vector((0.05, 0, -0.85)), 0.055, 'GearPaint', n=10)   # drag brace
        mg.box(piston_top + Vector((-0.2, 0, -0.2)), (0.05, 0.12, 0.42), 'GearPaint', rot=Matrix.Rotation(-0.35, 3, 'Y'), bevel=0.01)
        mg.box(piston_top + Vector((-0.2, 0, -0.55)), (0.05, 0.12, 0.38), 'GearPaint', rot=Matrix.Rotation(0.35, 3, 'Y'), bevel=0.01)
        for k in (1, -1):
            tyre(mg, axle + Vector((0, k * P['wheel_pitch'] / 2, 0)), P['main_tyre_d'], P['main_tyre_w'])
        # Strut door on the leg's outer side: it closes the slot in the wing and fairing.
        zt = trunnion.z
        mg.box((gx, gy + s * 0.16, (zt + piston_top.z) / 2 + 0.05), (0.75, 0.03, zt - piston_top.z - 0.15), 'Paint', bevel=0.01)


# ====================================================================== lights
LIGHTS = {}


def light_points():
    """Positions of the external lights in the build frame, also modelled as small lenses."""
    spine = winglet_spine()
    # Wing tip position lights sit on the leading edge of the blend, where the winglet starts to turn.
    y, z, ny, nz, s = spine[2]
    le = wing_frame(P['tip_y'])[0].x
    c0 = wing_frame(P['tip_y'])[1]
    le_s = le + (P['wl_top_le'] - le) * s ** 0.8
    te_s = le + c0 + (P['wl_top_te'] - le - c0) * s
    nav = Vector((le_s + 0.05, y, z))
    aft = Vector((te_s, y, z))       # white aft position light / strobe on the tip trailing edge
    LIGHTS['nav_right_green'] = nav
    LIGHTS['nav_left_red'] = Vector((nav.x, -nav.y, nav.z))
    LIGHTS['strobe_right'] = aft
    LIGHTS['strobe_left'] = Vector((aft.x, -aft.y, aft.z))
    LIGHTS['tail_white'] = Vector((L + 0.02, 0.0, _fup[-1] - 0.05))
    LIGHTS['strobe_tail'] = Vector((L - 0.05, 0.0, _fup[-1] + 0.02))
    LIGHTS['beacon_top'] = Vector((14.8, 0.0, CROWN + 0.12))
    LIGHTS['beacon_bottom'] = Vector((12.6, 0.0, keel_f(12.6) - 0.10))
    # Landing lights in the wing root leading edge, just outboard of the fuselage.
    yl = 2.45
    p = wing_point(yl, 0.0, 0.0)
    LIGHTS['landing_right'] = p + Vector((-0.02, 0, 0))
    LIGHTS['landing_left'] = Vector((p.x - 0.02, -p.y, p.z))
    return LIGHTS


def build_lights(K):
    lp = light_points()
    p = K.part('Lights')
    for nm, mat, r in (('nav_right_green', 'LightGreen', 0.06), ('nav_left_red', 'LightRed', 0.06),
                       ('strobe_right', 'Light', 0.05), ('strobe_left', 'Light', 0.05),
                       ('tail_white', 'Light', 0.05)):
        q = lp[nm]
        p.revolve(q - Vector((0.07, 0, 0)), (1, 0, 0), [(0, 0.0), (0.02, r * 0.8), (0.07, r), (0.12, r * 0.7), (0.14, 0.0)], mat, n=12)
    for nm in ('beacon_top', 'beacon_bottom'):
        q = lp[nm]
        sg = 1 if nm == 'beacon_top' else -1
        p.revolve(q - Vector((0, 0, sg * 0.12)), (0, 0, sg), [(0.0, 0.10), (0.06, 0.10), (0.12, 0.07), (0.16, 0.0)], 'LightRed', n=16)
    for nm in ('landing_right', 'landing_left'):
        q = lp[nm]
        p.revolve(q + Vector((0.04, 0, 0)), (-1, 0, 0), [(0, 0.13), (0.05, 0.11), (0.06, 0.0)], 'Light', n=16)


# ====================================================================== textures
def paint_textures():
    """Fuselage livery (base colour and ORM) in the fuselage's UV space: u along the length, v round
    from the keel over the left side (0) to the crown (0.5). An original house livery: white body,
    teal cheatline with a coral pinstripe under the windows, grey belly, teal tail."""
    W, H = 8192, 2048
    col = np.ones((H, W, 3), np.float32) * np.array([0.93, 0.94, 0.95], np.float32)
    orm = np.zeros((H, W, 3), np.float32); orm[..., 0] = 1.0; orm[..., 1] = 0.32; orm[..., 2] = 0.0
    u = (np.arange(W) + 0.5) / W
    v = (np.arange(H) + 0.5) / H
    xs = u * L
    th = (v * 2 - 1) * math.pi
    X, TH = np.meshgrid(xs, th)
    zt = np.array([crown_f(x) for x in xs]); zb = np.array([keel_f(x) for x in xs])
    hw = np.array([half_f(x) for x in xs])
    T = (1 + np.cos(TH)) / 2
    Z = zb + (zt - zb) * T
    # Section shape factor per pixel.
    tt = np.clip(T, _sec_t[1], _sec_t[-2])
    gfun = np.vectorize(lambda t: _g(t))
    g_t = gfun(np.linspace(_sec_t[1], _sec_t[-2], 512))
    G = np.interp(tt, np.linspace(_sec_t[1], _sec_t[-2], 512), g_t)
    blend = np.array([smoothstep(1.0, 5.0, x) for x in xs])
    G = 1 + (G - 1) * blend
    Y = np.sin(TH) * G * hw
    side = np.sign(np.sin(TH))
    teal = (0.0, 0.18, 0.20)
    coral = (0.95, 0.42, 0.30)
    # Grey belly below the wing-root line.
    belly = Z < KEEL + 0.62
    col[belly] = (0.78, 0.79, 0.80)
    # Cheatline: teal band under the windows, coral pinstripe above it, from behind the flight deck
    # to the tail cone, sweeping up a little at the back.
    rise = np.clip((X - 30.0) / 7.0, 0, 1) ** 2 * 0.55
    zc = 3.05 + rise
    # The band starts as a point at x 3.3 and reaches full depth by x 5.3.
    lead = np.clip((X - 3.3) / 2.0, 0, 1)
    cl = (Z > zc + 0.04 - 0.26 * lead) & (Z < zc + 0.04) & (X > 3.3) & (X < L - 0.4)
    col[cl] = teal
    cl2 = (Z > zc + 0.08) & (Z < zc + 0.13) & (X > 5.8) & (X < L - 0.8)
    col[cl2] = coral
    # Main wheel wells (the wheels sit in them flush with the belly).
    gx, wy = P['main_gear_x'], P['main_track'] / 2 - (P['main_trunnion_z'] - P['main_axle_z'])
    r_well = P['main_tyre_d'] / 2 + 0.06
    well = (((X - gx) ** 2 + (np.abs(Y) - wy) ** 2) < r_well ** 2) & (Z < KEEL + 1.0)
    col[well] = (0.08, 0.08, 0.09); orm[well, 1] = 0.7
    # Cabin windows: rounded rectangles at the window pitch, skipping doors and the overwing exits.
    wz = P['window_z']
    win = np.zeros((H, W), bool)
    for x in window_xs():
        dx = (X - x) / (P['window_w'] / 2); dz = (Z - wz) / (P['window_h'] / 2)
        win |= (np.abs(dx) ** 2.6 + np.abs(dz) ** 2.6 < 1)
    col[win] = (0.05, 0.06, 0.08); orm[win, 1] = 0.08; orm[win, 2] = 0.6
    def outline(x0, x1, z0, z1, wpx=0.016, mask=None):
        inside = (X > x0) & (X < x1) & (Z > z0) & (Z < z1)
        inner = (X > x0 + wpx) & (X < x1 - wpx) & (Z > z0 + wpx) & (Z < z1 - wpx)
        m = inside & ~inner
        return m if mask is None else m & mask
    for _, dx, dw, dh in P['doors_l']:
        z0 = P['door_sill']
        m = outline(dx - dw / 2, dx + dw / 2, z0, z0 + dh, mask=side < 0)
        col[m] = col[m] * 0.45
        dwm = (((X - dx) / 0.11) ** 2 + ((Z - (wz + 0.12)) / 0.15) ** 2 < 1) & (side < 0)
        col[dwm] = (0.05, 0.06, 0.08); orm[dwm, 1] = 0.08
    for _, dx, dw, dh in P['doors_r']:
        z0 = P['door_sill']
        m = outline(dx - dw / 2, dx + dw / 2, z0, z0 + dh, mask=side > 0)
        col[m] = col[m] * 0.45
        dwm = (((X - dx) / 0.10) ** 2 + ((Z - (wz + 0.12)) / 0.14) ** 2 < 1) & (side > 0)
        col[dwm] = (0.05, 0.06, 0.08); orm[dwm, 1] = 0.08
    for x in P['exits']:
        m = outline(x - P['exit_w'] / 2, x + P['exit_w'] / 2, wz - P['exit_h'] / 2 - 0.05, wz + P['exit_h'] / 2 - 0.05)
        col[m] = col[m] * 0.5
        dwm = (np.abs((X - x) / (P['window_w'] / 2)) ** 2.6 + np.abs((Z - wz) / (P['window_h'] / 2)) ** 2.6) < 1
        col[dwm] = (0.05, 0.06, 0.08); orm[dwm, 1] = 0.08; orm[dwm, 2] = 0.6
    for _, dx, dw, dh, sill in P['cargo_doors']:
        m = outline(dx - dw / 2, dx + dw / 2, sill, sill + dh, mask=side > 0)
        col[m] = col[m] * 0.5
    # Flight-deck windows in side view (x, drawing z -> frame z): windscreen panel, then the two
    # side windows, from the 3-view.
    def quad(pts):
        inside = np.ones_like(X, bool)
        n = len(pts)
        for i in range(n):
            (x0, z0), (x1, z1) = pts[i], pts[(i + 1) % n]
            inside &= ((x1 - x0) * (Z - z0) - (z1 - z0) * (X - x0)) >= 0
        return inside
    panes = [
        [(1.30, 3.31), (1.73, 3.27), (1.93, 3.71), (1.62, 3.72)],
        [(1.80, 3.26), (2.30, 3.21), (2.38, 3.66), (2.00, 3.71)],
        [(2.38, 3.21), (2.89, 3.22), (2.83, 3.50), (2.46, 3.64)],
    ]
    for pts in panes:
        q = [(x, zf(z)) for x, z in pts]
        q = list(reversed(q)) if ((q[1][0] - q[0][0]) * (q[2][1] - q[0][1]) - (q[1][1] - q[0][1]) * (q[2][0] - q[0][0])) < 0 else q
        m = quad(q) & (np.abs(Y) > 0.05)
        col[m] = (0.04, 0.05, 0.07); orm[m, 1] = 0.05; orm[m, 2] = 0.75
    # Radome a touch greyer, joint at x 0.89.
    rad = X < 0.89
    col[rad & ~belly] = col[rad & ~belly] * 0.96
    def save(arr, name):
        img = bpy.data.images.new(name, W, H, alpha=False, float_buffer=False)
        rgba = np.concatenate([np.flipud(arr), np.ones((H, W, 1), np.float32)], axis=2)
        img.pixels.foreach_set(rgba.ravel())
        img.filepath_raw = str(OUT / f'{name}.png'); img.file_format = 'PNG'
        if name.endswith('ORM'): img.colorspace_settings.name = 'Non-Color'
        img.save()
        return OUT / f'{name}.png'
    return save(col, 'T_737_Fuselage_BC'), save(orm, 'T_737_Fuselage_ORM')


def window_xs():
    """Cabin window centres: a 0.508 m pitch lined up on the first overwing exit, from behind door 1
    to ahead of door 2, skipping the slots that fall on the overwing exits."""
    pitch = P['window_pitch']
    x0, x1 = P['window_x']
    out = []
    k0 = math.ceil((x0 - P['exits'][0]) / pitch)
    x = P['exits'][0] + k0 * pitch
    while x <= x1 + 1e-6:
        if not any(abs(x - e) < P['exit_w'] / 2 + 0.2 for e in P['exits']):
            out.append(round(x, 3))
        x += pitch
    return out


# ====================================================================== animation clips
def build_animations(K):
    head = lambda n: Vector(K.bones[n][1])
    axis = lambda n: Vector(K.bones[n][2]).normalized()
    def both(poses):
        out = {}
        for n, T in poses.items():
            out[n] = T
            if n.endswith('_R'):
                out[n[:-2] + '_L'] = mirror(T)
        return out
    slats = [f'Slat{i + 1}' for i in range(len(P['slats']))]
    kruegers = [f'Krueger{i + 1}' for i in range(len(P['kruegers']))]
    track = Vector((1, 0, -0.10)).normalized()

    def flaps(p):
        """p = flap angle / 40 (detents 1, 2, 5, 10, 15, 25, 30, 40 at p 0.025 ... 1). Kruegers are
        out from flaps 1; the slats go to EXTEND (sealed) from flaps 1 and to FULL EXTEND (gapped)
        for flaps 30 and 40."""
        fowler = smoothstep(0.0, 0.6, p)
        out_ = smoothstep(0.0, 0.025, p)
        gapped = smoothstep(0.625, 0.75, p)
        pose = {
            'FlapIn_R': rigid(axis('FlapIn_R'), 40 * p, head('FlapIn_R'), track * 0.85 * fowler),
            'FlapOut_R': rigid(axis('FlapOut_R'), 40 * p, head('FlapOut_R'), track * 0.65 * fowler),
        }
        for k in kruegers:
            n = f'{k}_R'
            pose[n] = rigid(axis(n), 125 * out_, head(n))
        for sl in slats:
            n = f'{sl}_R'
            move = Vector((-0.22 * out_ - 0.12 * gapped, 0, -0.08 * out_ - 0.08 * gapped))
            pose[n] = rigid(axis(n), -(15 * out_ + 8 * gapped), head(n), move)
        return both(pose)

    def spoilers(p):
        return both({f'Spoiler{i + 1}_R': rigid(axis(f'Spoiler{i + 1}_R'), -60 * p, head(f'Spoiler{i + 1}_R'))
                     for i in range(len(P['flight_spoilers']))})

    def gear(p):
        """p = gear travel, 0 down and locked, 1 up and locked. Mains swing inboard into the belly;
        the nose gear swings forward and its doors (open while the gear is down) close behind it."""
        leg = smoothstep(0.05, 0.85, p)
        door = 1 - smoothstep(0.8, 1.0, p)
        return both({
            'MainGear_R': rigid((1, 0, 0), -90 * leg, head('MainGear_R')),
            'NoseGear': rigid((0, 1, 0), 102 * leg, head('NoseGear')),
            'NoseDoor_R': rigid(axis('NoseDoor_R'), 85 * door, head('NoseDoor_R')),
        })

    defl = lambda p: 60 * p - 30
    def aileron(side):
        def pose(p):
            T = rigid(axis('Aileron_R'), defl(p), head('Aileron_R'))
            return {'Aileron_R': T} if side > 0 else {'Aileron_L': mirror(T)}
        return pose
    def elevator(p):
        return both({'Elevator_R': rigid(axis('Elevator_R'), defl(p), head('Elevator_R'))})
    def rudder(p):
        return {'Rudder': rigid(axis('Rudder'), defl(p), head('Rudder'))}
    def fans(p):
        return {n: rigid(axis(n), 360 * p, head(n)) for n in ('Fan_R', 'Fan_L')}

    K.action('Flaps', flaps, samples=40)
    K.action('Spoilers', spoilers, samples=4)
    K.action('Gear', gear)
    K.action('AileronL', aileron(-1), samples=4)
    K.action('AileronR', aileron(1), samples=4)
    K.action('Elevator', elevator, samples=4)
    K.action('Rudder', rudder, samples=4)
    K.action('Fans', fans, samples=24)


# ====================================================================== build
def report():
    """Numbers the game needs, printed in the build frame."""
    f = lambda v: '(%.3f, %.3f, %.3f)' % tuple(v)
    print('--- B737_800 report ---')
    print('nose axle', f((P['nose_gear_x'], 0, P['nose_axle_z'])), 'wheels y +-%.3f' % (P['nose_wheel_pitch'] / 2), 'tyre d', P['nose_tyre_d'])
    for s in (1, -1):
        print('main axle', f((P['main_gear_x'], s * P['main_track'] / 2, P['main_axle_z'])), 'wheels y', s * (P['main_track'] / 2 - P['wheel_pitch'] / 2), s * (P['main_track'] / 2 + P['wheel_pitch'] / 2), 'tyre d', P['main_tyre_d'])
    for k, v in LIGHTS.items():
        print('light', k, f(v))
    wx = window_xs()
    print('windows first %.3f last %.3f pitch %.3f count %d' % (wx[0], wx[-1], P['window_pitch'], len(wx)))
    print('window plane y +-%.3f (at z %.2f, x 10-26)' % (side_y(15.0, P['window_z']), P['window_z']))
    print('cross-sections x crown keel halfwidth')
    for i in range(0, 12):
        x = 0.5 * i
        print('  %.2f %.3f %.3f %.3f' % (x, crown_f(max(x, 0.0)), keel_f(max(x, 0.0)), half_f(x)))


def main():
    bc, orm = paint_textures()
    K = kit.Kit('B737_800')
    K.material('Paint', base=(1, 1, 1), rough=0.32, metal=0.0, tex=bc, orm=orm)
    K.material('WingPaint', base=(0.72, 0.74, 0.77), rough=0.4, metal=0.15)
    K.material('TailPaint', base=(0.003, 0.055, 0.065), rough=0.3, metal=0.0)
    K.material('EnginePaint', base=(0.9, 0.91, 0.92), rough=0.3)
    K.material('BareMetal', base=(0.8, 0.81, 0.83), rough=0.22, metal=1.0)
    K.material('Inlet', base=(0.7, 0.72, 0.74), rough=0.35, metal=0.6)
    K.material('DarkMetal', base=(0.12, 0.12, 0.13), rough=0.5, metal=0.6)
    K.material('Exhaust', base=(0.35, 0.3, 0.27), rough=0.6, metal=0.8)
    K.material('Spinner', base=(0.1, 0.1, 0.11), rough=0.35, metal=0.3)
    K.material('FanBlade', base=(0.16, 0.17, 0.19), rough=0.3, metal=0.5)
    K.material('GearPaint', base=(0.78, 0.8, 0.82), rough=0.45, metal=0.1)
    K.material('Chrome', base=(0.95, 0.95, 0.96), rough=0.08, metal=1.0)
    K.material('Tyre', base=(0.03, 0.03, 0.03), rough=0.85)
    K.material('Hub', base=(0.6, 0.62, 0.64), rough=0.35, metal=0.9)
    K.material('Light', base=(0.95, 0.95, 0.9), rough=0.1, emit=(1.0, 1.0, 0.95))
    K.material('LightRed', base=(0.8, 0.05, 0.05), rough=0.1, emit=(1.0, 0.05, 0.05))
    K.material('LightGreen', base=(0.05, 0.8, 0.1), rough=0.1, emit=(0.05, 1.0, 0.1))
    build_fuselage(K)
    build_fairing(K)
    build_wings(K)
    build_engines(K)
    build_tail(K)
    build_gear(K)
    build_lights(K)
    to_blender = lambda p: Vector((-p.x, -p.y, p.z))
    K.build(to_blender)
    build_animations(K)
    K.export(OUT)
    bpy.ops.wm.save_as_mainfile(filepath=str(OUT / 'B737_800.blend'))
    tris = sum(sum(len(p.vertices) - 2 for p in o.data.polygons) for o in K.objs)
    print(f'737-800: {len(K.objs)} parts, {len(K.bones)} bones, {tris} triangles')
    report()


main()
