"""Builds a Boeing 777-300ER from published dimensions, entirely in code, and exports it for Unreal.

usage: blender -b --factory-startup -P Aircraft/B777_300ER/build.py -- [out_dir]
       (default out_dir: Aircraft/B777_300ER/out; writes B777_300ER.fbx/.glb/.blend and the textures)

All numbers live in the parameter block below, in the frame x aft from the nose tip, y right of the
centreline, z up from the ground with the aircraft at a typical static weight. Sources are listed in
docs/777-300ER-geometry.md. Nothing here is copied from another 3D model.

Moving parts each ride on their own bone (control surfaces, slats, spoilers, gear legs and doors,
fan and wheels), with the bone head on the hinge and the bone along the hinge axis.
"""
import math, pathlib, sys
HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE))
import bpy, bmesh
import numpy as np
from mathutils import Vector, Matrix
import kit
import livery
from kit import pchip, cosine_space, supercritical, symmetric, section_loop, rigid, mirror, smoothstep

args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
OUT = pathlib.Path(args[0]) if args else HERE / 'out'
OUT.mkdir(parents=True, exist_ok=True)
D2R = math.pi / 180

# ====================================================================== parameters
P = dict(
    length=73.86,           # overall, nose tip to the stabiliser tip's trailing edge
    fus_len=73.08,          # nose tip to the tail cone's end face (APU exhaust)
    # Fuselage: 6.20 m circle centred 5.76 m up (keel 2.66, crown 8.86), constant from x 10 to 55.
    fus_r=3.10, fus_zc=5.76, cyl_x0=10.0, cyl_x1=55.0,
    # Wing planform stations from Boeing's 3-view: (y, leading edge x, trailing edge x).
    wing_stations=[(0.0, 24.68, 40.12), (3.10, 26.89, 40.12), (8.7, 30.68, 40.12), (11.0, 32.26, 40.53),
                   (12.0, 32.95, 40.87), (20.0, 38.47, 43.59), (22.7, 40.33, 44.45), (29.9, 45.29, 47.44),
                   (31.0, 46.05, 48.24), (32.40, 48.50, 49.11)],
    span=64.80, sob_y=3.10,
    root_z=4.25, tip_z=7.70,                 # chord plane height at the side of body and at the tip
    incidence=3.5, washout=-3.0,
    tc=[(3.1, 0.145), (11.0, 0.11), (22.7, 0.10), (32.4, 0.095)],
    # Movables (span ranges in y). Flap chord in metres inboard, then 29% of the local chord.
    flap_in=(3.25, 8.7), flaperon=(8.75, 11.0), flap_out=(11.05, 22.7), aileron=(22.75, 29.9),
    flap_chord=[(3.1, 3.0), (8.7, 2.6), (11.0, 2.4)], flap_frac=0.29, aileron_frac=0.25,
    spoilers=[(3.5, 6.0), (6.1, 8.6), (8.8, 10.9), (11.1, 13.8), (13.9, 16.6), (16.7, 19.3), (19.4, 22.0)],
    slat_in=(3.5, 8.0),
    slats=[(10.8, 13.83), (13.87, 17.08), (17.12, 20.38), (20.42, 23.38), (23.42, 26.58), (26.62, 30.5)],
    slat_chord=0.12, slat_in_chord=0.10, krueger=(8.1, 9.05),
    canoes=[8.5, 13.85, 19.4],
    # Engine (GE90-115B): inlet lip, axis, nacelle size, nozzles.
    eng_y=9.61, eng_lip_x=25.76, eng_axis_z=3.0, eng_toe=-1.0, eng_pitch=-0.75,
    fan_d=3.25, nac_hl_r=1.70, nac_max_r=1.96, fan_depth=1.45, n_blades=22,
    fan_exit_x=30.75, fan_exit_r=1.50, core_exit_x=32.2, core_exit_r=0.70, plug_tip_x=33.4,
    # Horizontal stabiliser stations (y, LE x, TE x), chord plane z at y 2.1 and dihedral.
    hs_stations=[(0.0, 62.57, 69.75), (2.1, 64.33, 70.57), (4.0, 65.93, 71.32), (10.0, 70.97, 73.68), (10.765, 71.56, 73.86)],
    hs_z=6.9, hs_dihedral=7.0, elevator=0.28,
    # Fin stations (z, LE x, TE x) and thickness (z, metres).
    fin_stations=[(7.5, 59.82, 69.0), (8.6, 60.9, 69.4), (10.0, 62.28, 69.92), (14.0, 66.30, 71.39),
                  (17.0, 69.15, 72.49), (18.6, 70.75, 73.05)],
    fin_thick=[(7.5, 0.95), (8.6, 0.9), (18.6, 0.4)], rudder_z0=9.0, rudder=0.32,
    # Landing gear.
    nose_gear_x=5.89, nose_axle_z=0.52, main_gear_x=37.11, main_track=10.97, main_axle_z=0.62, main_trunnion_z=3.95,
    main_tyre_d=1.321, main_tyre_w=0.533, axle_pitch=1.46, wheel_pitch=1.40,
    nose_tyre_d=1.092, nose_tyre_w=0.445, nose_wheel_pitch=0.78,
    # Livery and windows.
    window_pitch=0.56, window_w=0.25, window_h=0.38, window_z=6.15, window_x=(7.9, 64.5),
    doors=[('L1', 6.74, 1.07, 1.88), ('L2', 17.07, 1.07, 1.88), ('L3', 32.92, 1.07, 1.88), ('L4', 46.46, 1.07, 1.88), ('L5', 59.67, 1.07, 1.88)],
    door_sill=5.22,
    # Cargo doors on the right: (name, x centre, width, height, sill z).
    cargo_doors=[('FWD', 11.80, 2.69, 1.70, 3.15), ('AFT', 51.38, 1.78, 1.70, 3.50), ('BULK', 56.45, 0.91, 1.14, 3.70)],
)
R = P['fus_r']
ZC = P['fus_zc']
L = P['fus_len']
interp = lambda x, xs, vs: float(np.interp(x, xs, vs))

# ====================================================================== fuselage shape
# Boeing 3-view: upper and lower lines in side view and plan half-width, by station. The nose is
# drooped (tip 0.55 m below the centreline); the tail cone's lower line sweeps up at 12.9 degrees
# to a tall, narrow end face that holds the APU exhaust.
_fx = [0.0, 0.2, 0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 3.5, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10.0,
       55.0, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73.0, L]
_fup = [5.21, 5.74, 5.97, 6.23, 6.74, 7.03, 7.32, 7.55, 7.74, 7.90, 8.18, 8.40, 8.54, 8.74, 8.81, 8.86,
        8.86, 8.86, 8.86, 8.86, 8.85, 8.72, 8.66, 8.62, 8.58, 8.47, 8.36, 8.25, 8.12, 8.00, 7.87, 7.72, 7.55, 7.35, 7.15, 7.10]
_flo = [5.21, 4.71, 4.45, 4.15, 3.95, 3.76, 3.63, 3.49, 3.34, 3.21, 3.01, 2.82, 2.73, 2.69, 2.66, 2.66,
        2.66, 2.76, 2.90, 3.02, 3.22, 3.43, 3.66, 3.89, 4.12, 4.35, 4.58, 4.80, 5.03, 5.26, 5.49, 5.72, 5.95, 6.17, 6.30, 6.34]
# Plan half-width; the drawing's end face is a sliver, widened to hold the ~0.5 m exhaust.
_fhw = [0.0, 0.47, 0.70, 0.96, 1.22, 1.45, 1.61, 1.82, 1.99, 2.15, 2.42, 2.66, 2.84, 2.98, 3.08, 3.10,
        3.10, 3.06, 3.01, 2.94, 2.84, 2.73, 2.60, 2.45, 2.28, 2.04, 1.75, 1.53, 1.40, 1.33, 1.17, 0.89, 0.64, 0.43, 0.27, 0.25]
# The lower line's first two stations are smoothed to a 0.6 m tip radius; the drawing's line
# weight makes them unreliable that close to the tip.
# The nose is interpolated in squared distance from the tip, which gives a round tip (a sphere's
# half-width grows as the square root of the distance back from it) instead of a flat face.
_NT = _fup[0]
_n = _fx.index(10.0) + 1
_nose_w2 = pchip(_fx[:_n], [w * w for w in _fhw[:_n]])
_nose_u2 = pchip(_fx[:_n], [(z - _NT) ** 2 for z in _fup[:_n]])
_nose_l2 = pchip(_fx[:_n], [(_NT - z) ** 2 for z in _flo[:_n]])
_tail = slice(_n - 1, None)
_tail_u, _tail_l, _tail_w = pchip(_fx[_tail], _fup[_tail]), pchip(_fx[_tail], _flo[_tail]), pchip(_fx[_tail], _fhw[_tail])


def half_f(x):
    return math.sqrt(max(0.0, _nose_w2(x))) if x < 10.0 else _tail_w(x)


def crown_f(x):
    return _NT + math.sqrt(max(0.0, _nose_u2(x))) if x < 10.0 else _tail_u(x)


def keel_f(x):
    return _NT - math.sqrt(max(0.0, _nose_l2(x))) if x < 10.0 else _tail_l(x)


def section(x):
    """(half width, crown z, keel z, z of the widest point) at station x, heights absolute."""
    if P['cyl_x0'] <= x <= P['cyl_x1']:
        return R, ZC + R, ZC - R, ZC
    w, zt, zb = half_f(x), crown_f(x), keel_f(x)
    return w, zt, zb, (zt + zb) / 2


def squareness(x):
    """Superellipse exponent of the cross-section (2 = ellipse)."""
    return 2.0


def surface_point(x, th):
    """Point on the fuselage at station x and angle th (0 = crown, +90 = right side, 180 = keel)."""
    w, zt, zb, zm = section(x)
    s, c = math.sin(th), math.cos(th)
    e = squareness(x)
    ys = math.copysign(abs(s) ** (2 / e), s) * w
    zs = zm + (zt - zm) * abs(c) ** (2 / e) if c >= 0 else zm - (zm - zb) * abs(c) ** (2 / e)
    return Vector((x, ys, zs))


NA = 96   # vertices round the fuselage (3.75 degrees)


def build_fuselage(K):
    f = K.part('Fuselage')
    xs = [0.02 + 9.98 * (i / 70) ** 1.6 for i in range(71)]
    x = 10.0
    while x < 55.0:
        x += 0.5; xs.append(x)
    xs += [55.0 + (L - 55.0) * i / 50 for i in range(1, 51)]
    xs = sorted(set(round(v, 4) for v in xs if v > 0))
    rings = []
    for x in xs:
        rings.append(f.verts([surface_point(x, -math.pi + 2 * math.pi * k / NA) for k in range(NA)]))
    # UV: u along the length (0 nose .. 1 tail), v round from the keel (0) over the crown (0.5).
    f.grid(rings, 'Paint', uv=lambda i, k: (xs[i] / L, k / NA))
    tip = surface_point(0.0, 0.0)
    nose = f.fan(rings[0], tip, 'Paint', flip=True)
    for fc in nose:
        if fc:
            for l in fc.loops:
                l[f.uv].uv = (0.0, 0.5)
    f.ngon(rings[-1], 'DarkMetal', flip=False)
    # Rings run round from the keel over the left side, which makes the faces point inward.
    bmesh.ops.reverse_faces(f.bm, faces=f.bm.faces[:])
    # APU exhaust: a short dark tube out of the end face.
    end = Vector((L, 0, (_flo[-1] + _fup[-1]) / 2))
    f.tube(end - Vector((0.25, 0, 0)), end + Vector((0.1, 0, 0)), 0.21, 'DarkMetal', n=20)
    return xs


def build_fairing(K):
    """Wing-body fairing: x 25 to 44.5, a flat belly 0.42 m under the keel (z 2.24) from x 32 to 41,
    flat across about y +-2 and rounding up to meet the fuselage side near z 3.3. Each section is
    blended from the fuselage surface (at the ends and at its top edge) to the fairing shape."""
    f = K.part('Fairing')
    x0, x1 = 25.0, 44.5
    smooth = lambda t: t * t * (3 - 2 * t)
    def bulge(x):
        if x < 32.0: return smooth(max(0.0, (x - x0) / (32.0 - x0)))
        if x > 41.0: return smooth(max(0.0, (x1 - x) / (x1 - 41.0)))
        return 1.0
    xs = [x0 + (x1 - x0) * i / 60 for i in range(61)]
    nk = 48
    secs = []
    for x in xs:
        b = bulge(x)
        zbot = ZC - R - 0.42 * b
        w = R + 0.10 * b
        e = 2.0 + 3.0 * b
        ring = []
        for k in range(nk + 1):                  # right side (th 102, below the cheatline) under the keel to the left
            th = math.radians(102 + 156 * k / nk)
            pf = surface_point(x, th)
            s, c = math.sin(th), math.cos(th)
            sy = math.copysign(abs(s) ** (2 / e), s) * w
            sz = ZC - (ZC - zbot) * abs(c) ** (2 / e) if c < 0 else ZC + R * abs(c)
            edge = min(1.0, max(0.0, (abs(math.degrees(math.atan2(s, c))) - 102) / 30))
            wgt = b * smooth(edge)
            ring.append(pf + (Vector((x, sy, sz)) - pf) * wgt + Vector((0, math.copysign(0.004, s), 0)))
        secs.append(f.verts(ring))
    f.grid(secs, 'Paint', closed=False, uv=lambda i, k: (0.0, 0.02))
    # Sections run from the right side under the keel, which points the faces inward.
    bmesh.ops.reverse_faces(f.bm, faces=f.bm.faces[:])


# ====================================================================== wing
U_, L_ = {}, {}


_wy = [r[0] for r in P['wing_stations']]
_wle = [r[1] for r in P['wing_stations']]
_wte = [r[2] for r in P['wing_stations']]


def wing_frame(y):
    """Leading edge point, chord, thickness ratio and twist at span station y (right wing). The
    planform is piecewise linear between Boeing's stations: unswept inboard trailing edge, kinks at
    8.7 and 11, and the raked tip from y 29.9 (TE) and 31 (LE)."""
    le_x, te = interp(y, _wy, _wle), interp(y, _wy, _wte)
    th = interp(y, [r[0] for r in P['tc']], [r[1] for r in P['tc']])
    span_t = max(0.0, min(1.0, (y - P['sob_y']) / (P['span'] / 2 - P['sob_y'])))
    twist = P['incidence'] + P['washout'] * span_t ** 0.8
    z = P['root_z'] + (P['tip_z'] - P['root_z']) * (y - P['sob_y']) / (P['span'] / 2 - P['sob_y'])
    # The chord plane height is at 40% chord (the twist axis); the LE sits on it before twisting.
    return Vector((le_x, y, z)), te - le_x, th, twist


def rear_spar(y):
    """Chord fraction where the fixed wing ends and the trailing-edge surface starts."""
    c = wing_frame(y)[1]
    if y >= P['aileron'][0] - 0.01: return 1 - P['aileron_frac']
    if y <= 11.0: return 1 - interp(y, [r[0] for r in P['flap_chord']], [r[1] for r in P['flap_chord']]) / c
    return 1 - P['flap_frac']


def slat_chord(y):
    return P['slat_in_chord'] if y < 9.0 else P['slat_chord']


def wing_point(y, u, zc, side=1):
    """Chord fraction u, thickness coordinate zc (in chords) at span y, twisted about the 40% chord."""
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
        _af[key] = supercritical(th, n=32, camber=0.016)
    return _af[key]


def wing_panel(part, ys, u0f, u1f, mat, n=16, side=1, top_end=None, close_ends=True, offset=0.0):
    """Lofts the wing between span stations ys over chord fractions u0f(y)..u1f(y) (functions or
    constants). Each section is a closed loop; the ends are capped."""
    f0 = u0f if callable(u0f) else (lambda y, v=u0f: v)
    f1 = u1f if callable(u1f) else (lambda y, v=u1f: v)
    rings = []
    for y in ys:
        up, lo = airfoil_at(y)
        loop = section_loop(up, lo, f0(y), f1(y), n)
        pts = [wing_point(y, u, z + (offset if z > 0 else 0)) for u, z in loop]
        rings.append(part.verts(pts))
    m = len(rings[0])
    part.grid(rings, mat, uv=lambda i, k: (k / m, (ys[i] - ys[0]) / max(1e-6, ys[-1] - ys[0])),
              mat_fn=None)
    if close_ends:
        part.ngon(rings[0], mat, flip=side > 0)
        part.ngon(rings[-1], mat, flip=side < 0)
    return rings


def span_stations(y0, y1, step=0.6):
    n = max(2, int(math.ceil((y1 - y0) / step)))
    return [y0 + (y1 - y0) * i / n for i in range(n + 1)]


def hinge_bone(K, name, y0, y1, uf, side, parent='Root', below=False):
    """Bone along a spanwise hinge line at chord fraction uf(y) (or a constant) from y0 to y1."""
    f = uf if callable(uf) else (lambda y, v=uf: v)
    def pt(y):
        up, lo = airfoil_at(y)
        zc = 0.0 if not below else pchip([p[0] for p in lo], [p[1] for p in lo])(f(y))
        return wing_point(y, f(y), zc, side)
    a, b = pt(y0), pt(y1)
    return K.bone(name, parent, a, b - a)


SURFACES = lambda: (('FlapIn', P['flap_in']), ('Flaperon', P['flaperon']), ('FlapOut', P['flap_out']), ('Aileron', P['aileron']))


def build_wings(K):
    tip = P['span'] / 2
    all_slats = [P['slat_in']] + P['slats']
    for side, sname in ((1, 'R'), (-1, 'L')):
        # Fixed structure. Where a slat sits, the fixed wing starts behind it; where a control
        # surface sits, the fixed wing ends at the rear spar. Panels break at every planform station
        # too, so the kinks stay sharp.
        wing = K.part(f'Wing_{sname}')
        cuts = sorted({P['sob_y'] - 1.2, *_wy[1:], *[v for s_ in all_slats for v in s_], *P['krueger'],
                       *[v for _, r in SURFACES() for v in r]})
        cuts = [c for c in cuts if c <= tip]
        slat_at = lambda y: any(a <= y <= b for a, b in all_slats)
        surf_at = lambda y: any(a <= y <= b for _, (a, b) in SURFACES())
        for y0, y1 in zip(cuts, cuts[1:]):
            ym = (y0 + y1) / 2
            u0 = slat_chord if slat_at(ym) else 0.0
            u1 = rear_spar if surf_at(ym) else 1.0
            wing_panel(wing, span_stations(y0, y1), u0, u1, 'WingPaint', n=20)
        # Slats (each its own bone so they can extend down and forward along their tracks).
        for i, (y0, y1) in enumerate(all_slats):
            nm = 'SlatIn' if i == 0 else f'Slat{i}'
            a = wing_point(y0, 0.05, 0, side); bb = wing_point(y1, 0.05, 0, side)
            s = K.part(f'{nm}_{sname}', K.bone(f'{nm}_{sname}', 'Root', a, bb - a))
            wing_panel(s, span_stations(y0, y1), 0.0, lambda y: slat_chord(y) - 0.004, 'WingPaint', n=12)
        # Trailing edge surfaces, hinged just behind the rear spar.
        for nm, (y0, y1) in SURFACES():
            b = hinge_bone(K, f'{nm}_{sname}', y0, y1, lambda y: rear_spar(y) + 0.01, side)
            s = K.part(f'{nm}_{sname}', b)
            wing_panel(s, span_stations(y0, y1), lambda y: rear_spar(y) + 0.006, 1.0, 'WingPaint', n=12)
        # Spoilers: thin plates on the upper surface over the flap leading edges.
        for i, (y0, y1) in enumerate(P['spoilers']):
            u_from = lambda y: rear_spar(y) - 0.08
            b = hinge_bone(K, f'Spoiler{i + 1}_{sname}', y0, y1, u_from, side)
            s = K.part(f'Spoiler{i + 1}_{sname}', b)
            rings = []
            for y in span_stations(y0, y1, 0.8):
                up, lo = airfoil_at(y)
                fu = pchip([p[0] for p in up], [p[1] for p in up])
                ua, ub = u_from(y), rear_spar(y) + 0.10
                us = [ua + (ub - ua) * j / 8 for j in range(9)]
                top = [wing_point(y, u, fu(u) + 0.0015) for u in us]
                bot = [wing_point(y, u, fu(u) - 0.004 * (1 - (j / 8) ** 2)) for j, u in enumerate(reversed(us))]
                rings.append(s.verts(top + bot))
            s.grid(rings, 'WingPaint', uv=lambda i, k: (0, 0))
            s.ngon(rings[0], 'WingPaint', flip=True); s.ngon(rings[-1], 'WingPaint')
        # Krueger flap: a panel under the leading edge just inboard of the pylon.
        y0, y1 = P['krueger']
        b = hinge_bone(K, f'Krueger_{sname}', y0, y1, 0.03, side, below=True)
        s = K.part(f'Krueger_{sname}', b)
        rings = []
        for y in span_stations(y0, y1):
            up, lo = airfoil_at(y)
            fl = pchip([p[0] for p in lo], [p[1] for p in lo])
            us = [0.03 + 0.09 * j / 6 for j in range(7)]
            pts = [wing_point(y, u, fl(u) + 0.002) for u in us] + [wing_point(y, u, fl(u) - 0.002) for u in reversed(us)]
            rings.append(s.verts(pts))
        s.grid(rings, 'BareMetal', uv=lambda i, k: (0, 0))
        # The wing parts were built for the right side; mirror the left ones.
        if side < 0:
            for p in K.parts:
                if p.name.endswith('_L') and not getattr(p, 'mirrored', False):
                    for v in p.bm.verts:
                        if v.co.y > 0: v.co.y = -v.co.y
                    bmesh.ops.reverse_faces(p.bm, faces=p.bm.faces[:])
                    p.mirrored = True
        # Flap track fairings ("canoes"), hanging about 0.5 m under the trailing edge. As on the
        # real aircraft the front half is fixed to the wing and the back half rides on the flap,
        # so the flap doesn't cut through a fixed fairing as it runs aft and down.
        for y in P['canoes']:
            le, c, th, tw = wing_frame(y)
            x0 = le.x + c * 0.55
            x1 = le.x + c * 1.15
            up, lo = airfoil_at(y)
            zt = wing_point(y, 0.7, pchip([p[0] for p in lo], [p[1] for p in lo])(0.7)).z
            prof = [(0, 0.05), (0.1, 0.2), (0.35, 0.3), (0.7, 0.27), (0.92, 0.15), (1.0, 0.03)]
            split = min(0.9, max(0.1, (le.x + c * (rear_spar(y) + 0.03) - x0) / (x1 - x0)))
            r_split = float(np.interp(split, [q[0] for q in prof], [q[1] for q in prof]))
            front = [q for q in prof if q[0] < split] + [(split, r_split)]
            back = [(split, r_split)] + [q for q in prof if q[0] > split]
            flap = next(nm for nm, (a, b) in SURFACES() if a - 0.3 <= y <= b + 0.3)
            for piece, bone in ((front, None), (back, f'{flap}_{sname}')):
                fx = K.part(f'Canoe{"Aft" if bone else ""}_{sname}_{y:.0f}', bone) if bone else K.part(f'Canoe_{sname}_{y:.0f}')
                fx.revolve((x0, side * y, zt - 0.22), (1, 0, 0.04), [(s_ * (x1 - x0), r) for s_, r in piece], 'WingPaint', n=16,
                           cap_start='WingPaint', cap_end='WingPaint')
                # Flatten the top into the wing.
                for v in fx.bm.verts:
                    if v.co.z > zt + 0.05: v.co.z = zt + 0.05


# ====================================================================== engine
def fine(profile, n=40):
    """A revolve profile [(s, r)] resampled smoothly (monotone cubic in s) to about n points, packed
    towards the ends, so the nacelle's silhouette is a curve rather than a few facets."""
    ss = [q[0] for q in profile]; rr = [q[1] for q in profile]
    f = pchip(ss, rr)
    return [(s_, f(s_)) for s_ in cosine_space(ss[0], ss[-1], n)]


def nacelle_outer():
    """The fan cowl's outer profile [(s from the inlet lip, r)]: lip, fan cowl (widest at x
    27.5-28), thrust reverser, fan nozzle exit. Shared with the nacelle texture's UV mapping."""
    hl, mx, rex = P['nac_hl_r'], P['nac_max_r'], P['fan_exit_r']
    s_fan_exit = P['fan_exit_x'] - P['eng_lip_x']
    lip = [(0.0, hl), (0.01, hl + 0.045), (0.03, hl + 0.08), (0.07, hl + 0.12), (0.12, hl + 0.15)]
    body = fine([(0.12, hl + 0.15), (0.45, mx - 0.07), (1.2, mx - 0.01), (2.2, mx), (3.1, mx - 0.06), (4.0, mx - 0.2), (s_fan_exit, rex + 0.03)], 44)
    return lip + body[1:]


def build_engines(K):
    lip = P['eng_lip_x']
    s_fan_exit, s_core, s_plug = P['fan_exit_x'] - lip, P['core_exit_x'] - lip, P['plug_tip_x'] - lip
    for side, sname in ((1, 'R'), (-1, 'L')):
        y = side * P['eng_y']
        o = Vector((lip, y, P['eng_axis_z']))
        ax = Vector((1, 0, 0))
        ax.rotate(Matrix.Rotation(-P['eng_pitch'] * D2R, 3, 'Y'))
        ax.rotate(Matrix.Rotation(side * P['eng_toe'] * D2R, 3, 'Z'))
        n = 64
        nac = K.part(f'Nacelle_{sname}')
        hl, mx = P['nac_hl_r'], P['nac_max_r']
        rfan, rex = P['fan_d'] / 2, P['fan_exit_r']
        # Outer cowl: inlet lip, fan cowl (widest at x 27.5-28), thrust reverser, fan nozzle exit.
        outer = nacelle_outer()
        orings, _ = nac.revolve(o, ax, outer, 'Nacelle', n=n, ref=(0, 0, 1))
        # Accessory bulge under the fan case: the nacelle is about 4.0 m deep and 3.85 m wide.
        for i, ring in enumerate(orings):
            w = math.sin(math.pi * min(1.0, max(0.0, (outer[i][0] - 0.3) / 4.2)))
            for v in ring:
                d = (P['eng_axis_z'] - v.co.z) / outer[i][1]
                if d > 0: v.co.z -= 0.1 * w * d ** 3
        # Inlet: lip back in to the fan face.
        inlet = [(0.0, hl), (0.02, hl - 0.04), (0.06, hl - 0.07)] + fine([(0.06, hl - 0.07), (0.25, rfan + 0.04), (P['fan_depth'], rfan + 0.01)], 16)[1:]
        _, fs = nac.revolve(o, ax, inlet, 'Inlet', n=n, ref=(0, 0, 1))
        for fc in fs: fc.normal_flip()
        # Fan frame: a dark disc just behind the blades (the outlet guide vanes and the frame), so
        # the gaps between the blades don't show the sky through the engine.
        dz = P['fan_depth'] + 0.32
        for ring in ([(dz, 0.5), (dz, rfan + 0.02)], [(dz + 0.01, rfan + 0.02), (dz + 0.01, 0.5)]):
            nac.revolve(o, ax, ring, 'DarkMetal', n=n, ref=(0, 0, 1))
        # Bypass duct (inside of the fan cowl) from the fan to the nozzle exit.
        duct = [(P['fan_depth'] + 0.3, rfan + 0.01), (3.2, rfan - 0.03), (s_fan_exit, rex)]
        _, fs = nac.revolve(o, ax, duct, 'DarkMetal', n=n, ref=(0, 0, 1))
        for fc in fs: fc.normal_flip()
        # Core cowl out to the core nozzle, the nozzle lip and the exhaust plug.
        core = fine([(P['fan_depth'] + 0.35, 0.92), (3.0, 1.2), (s_fan_exit - 0.3, 1.18), (s_fan_exit + 0.4, 1.06), (s_core, P['core_exit_r'] + 0.03)], 24)
        nac.revolve(o, ax, core, 'EnginePaint', n=n, ref=(0, 0, 1))
        nac.revolve(o, ax, [(s_core, P['core_exit_r'] + 0.03), (s_core + 0.04, P['core_exit_r'] - 0.03)], 'DarkMetal', n=n, ref=(0, 0, 1))
        plug = fine([(s_core - 0.3, 0.6), (s_core + 0.25, 0.52), (s_plug - 0.4, 0.2), (s_plug, 0.02)], 16)
        nac.revolve(o, ax, plug, 'Exhaust', n=n, ref=(0, 0, 1))
        # The inlet is scarfed: the bottom lip sits about 0.15 m aft of the top lip.
        for v in nac.bm.verts:
            s_ = (v.co - o).dot(ax)
            if s_ < 1.0:
                v.co += ax * (0.075 * (P['eng_axis_z'] - v.co.z) / hl * (1 - max(0.0, s_) / 1.0))
        # Nacelle chine: a small strake on the inboard side of the fan cowl, about 40 degrees
        # from the top, which keeps the nacelle's vortex over the wing at high angles of attack.
        fo = pchip([q[0] for q in outer], [q[1] for q in outer])
        e1c = Vector((0, 0, 1)); e2c = ax.cross(e1c)
        ang = side * math.radians(40)
        rad = e1c * math.cos(ang) + e2c * math.sin(ang)
        tang = ax.cross(rad).normalized() * 0.012
        pts = [(0.75, 0.0), (1.85, 0.0), (1.85, 0.06), (1.2, 0.24)]
        quad = [o + ax * sc + rad * (fo(sc) - 0.02 + h) for sc, h in pts]
        qa = nac.verts([q + tang for q in quad]); qb = nac.verts([q - tang for q in quad])
        nac.face(qa, 'EnginePaint'); nac.face(list(reversed(qb)), 'EnginePaint')
        for k in range(4):
            nac.face((qa[(k + 1) % 4], qa[k], qb[k], qb[(k + 1) % 4]), 'EnginePaint')
        # Fan face hub (behind the spinner) and the fan blades on their own bone.
        fb = K.bone(f'Fan_{sname}', 'Root', o + ax * P['fan_depth'], ax)
        fan = K.part(f'Fan_{sname}', fb)
        fan.revolve(o + ax * (P['fan_depth'] - 0.75), ax, [(0.0, 0.0), (0.05, 0.12), (0.3, 0.36), (0.6, 0.5), (0.75, 0.54), (0.95, 0.56)],
                    'Spinner', n=40, ref=(0, 0, 1))
        hub = o + ax * (P['fan_depth'] + 0.05)
        e1 = Vector((0, 0, 1)); e2 = ax.cross(e1)
        for b in range(P['n_blades']):
            a0 = 2 * math.pi * b / P['n_blades']
            pts = []
            for j in range(9):
                r = 0.55 + (rfan - 0.57) * j / 8
                twist = (58 - 38 * j / 8) * D2R            # steep at the root, flatter at the tip
                sweep = 0.22 * (j / 8) ** 2                # wide chord, swept at the tip
                chord = 0.62 + 0.18 * math.sin(math.pi * j / 8)
                ang = a0 + 0.12 * (j / 8) ** 1.5
                radial = e1 * math.cos(ang) + e2 * math.sin(ang)
                tang = ax.cross(radial)
                lead = hub + radial * r + ax * (-0.25 + sweep)
                cdir = (ax * math.cos(twist) + tang * math.sin(twist)) * chord
                thick = radial.cross(cdir).normalized() * 0.012 * (1.5 - j / 8)
                pts.append((lead, lead + cdir, thick))
            rows = []
            for lead, trail, thick in pts:
                rows.append(fan.verts([lead + (trail - lead) * t + thick * math.sin(math.pi * t) for t in (0, 0.25, 0.5, 0.75, 1.0)] +
                                      [lead + (trail - lead) * t - thick * math.sin(math.pi * t) for t in (0.75, 0.5, 0.25)]))
            fan.grid(rows, 'FanBlade', uv=lambda i, k: (0, 0))
        # Pylon and aft fairing, one loft from the fan cowl's top to under the flaps: flat sides
        # about 0.9 m apart, a leading edge that climbs from the nacelle top (x 27.1) into the wing's
        # leading edge, a 12 o'clock bifurcation inside the bypass duct down to the core cowl, and
        # behind the core nozzle the tall blade-shaped aft fairing with a titanium heat shield on its
        # underside, its bottom climbing to meet the wing near the flap trailing edge at x 40.3.
        def prof(pts, ss):
            if ss <= pts[0][0]: return pts[0][1]
            for (s0, r0), (s1, r1) in zip(pts, pts[1:]):
                if ss <= s1: return r0 + (r1 - r0) * (ss - s0) / max(s1 - s0, 1e-6)
            return pts[-1][1]
        def axis_at(x):
            return o + ax * ((x - o.x) / ax.x)
        def nac_top(x):
            return axis_at(x).z + prof(outer, x - lip)
        def core_top(x):
            ss = x - lip
            return axis_at(x).z + (prof(core, ss) if ss < s_core else prof(plug, ss))
        fw = wing_frame(abs(y)); le_x, chord = fw[0].x, fw[1]
        lo_z = lambda x: wing_point(abs(y), (x - le_x) / chord, -0.04).z
        x_start, x_end = 27.1, 40.3
        x_bif = lip + P['fan_depth'] + 0.6           # the bifurcation starts just behind the fan frame
        z_heat0 = core_top(lip + s_core) + 0.02      # the fairing's bottom at the core nozzle
        def bottom(x):
            if x < x_bif: return nac_top(x) - 0.14
            if x < lip + s_core: return core_top(x) - 0.06
            t = (x - (lip + s_core)) / (x_end - (lip + s_core))
            return z_heat0 + (lo_z(x_end) - 0.05 - z_heat0) * t ** 1.35
        def top(x):
            if x >= le_x: return lo_z(x) + 0.3
            t = (x - x_start) / (le_x - x_start)
            z0 = nac_top(x_start) - 0.14
            return z0 + (lo_z(le_x) + 0.3 - z0) * math.sin(0.5 * math.pi * min(1.0, t)) ** 0.7
        def half_w(x):
            w = 0.46 * min(1.0, ((x - x_start) / 1.1) ** 0.5)
            if x > 36.0: w *= max(0.1, 1.0 - ((x - 36.0) / (x_end - 36.0)) ** 1.6)
            return max(w, 0.03)
        py = K.part(f'Pylon_{sname}')
        nk = 24
        xs = list(cosine_space(x_start, x_end, 44))
        rings = []
        heat = []
        for x in xs:
            zb, zt = bottom(x), max(top(x), bottom(x) + 0.04)
            zc, hh, w = 0.5 * (zb + zt), 0.5 * (zt - zb), half_w(x)
            cy = axis_at(min(x, lip + s_core)).y
            pts = []
            for k in range(nk):
                th = 2 * math.pi * k / nk
                c, sn = math.cos(th), math.sin(th)
                pw = 2.0 / (5.0 if sn > 0 else 2.6)   # boxy above, rounded underneath
                yy = w * math.copysign(abs(c) ** pw, c)
                zz = hh * math.copysign(abs(sn) ** pw, sn)
                pts.append(Vector((x, cy + side * yy, zc + zz)))
            rings.append(py.verts(pts))
            heat.append(x > lip + s_core - 0.2)
        mat_fn = lambda i, k: 'BareMetal' if heat[i] and math.sin(2 * math.pi * (k + 0.5) / nk) < -0.35 else 'EnginePaint'
        py.grid(rings, 'EnginePaint', uv=lambda i, k: (0, 0), mat_fn=mat_fn)
        py.ngon(rings[0], 'EnginePaint', flip=True)
        py.ngon(rings[-1], 'EnginePaint', flip=False)
        if side < 0:   # built mirrored on the left, which turns its faces inward
            bmesh.ops.reverse_faces(py.bm, faces=py.bm.faces[:])


# ====================================================================== tail
def build_tail(K):
    # Horizontal stabiliser (all-moving for trim, pivoting near its rear spar, so the whole surface
    # rides on one bone per side), elevators on their own hinge bones.
    hy = [r[0] for r in P['hs_stations']]; hle = [r[1] for r in P['hs_stations']]; hte = [r[2] for r in P['hs_stations']]
    half = hy[-1]
    dih = math.tan(P['hs_dihedral'] * D2R)
    up, lo = symmetric(0.10, n=24)
    for side, sname in ((1, 'R'), (-1, 'L')):
        def hs_pt(yy, u, zc):
            le, te = interp(yy, hy, hle), interp(yy, hy, hte)
            c = te - le
            return Vector((le + u * c, side * yy, P['hs_z'] + (yy - 2.1) * dih + zc * c))
        def panel(part, ys, u0, u1, mat):
            rings = [part.verts([hs_pt(yy, u, z) for u, z in section_loop(up, lo, u0, u1, 14)]) for yy in ys]
            part.grid(rings, mat, uv=lambda i, k: (0, 0))
            part.ngon(rings[0], mat, flip=True); part.ngon(rings[-1], mat)
        piv = hs_pt(1.0, 0.65, 0)
        st = K.part(f'Stab_{sname}', K.bone(f'Stab_{sname}', 'Root', piv, (0, side, 0)))
        e = 1 - P['elevator']
        panel(st, [0.6, 1.6], 0.0, 1.0, 'WingPaint')
        panel(st, span_stations(1.6, half - 0.2, 0.8), 0.0, e, 'WingPaint')
        panel(st, [half - 0.2, half], 0.0, 1.0, 'WingPaint')
        a = hs_pt(1.6, e + 0.01, 0); b = hs_pt(half - 0.2, e + 0.01, 0)
        el = K.part(f'Elevator_{sname}', K.bone(f'Elevator_{sname}', f'Stab_{sname}', a, b - a))
        panel(el, span_stations(1.6, half - 0.2, 0.8), e + 0.008, 1.0, 'WingPaint')
        if side < 0:
            for p in (st, el):
                bmesh.ops.reverse_faces(p.bm, faces=p.bm.faces[:])
    # Fin and rudder: sections stacked upward between Boeing's stations, thickness across y.
    fz = [r[0] for r in P['fin_stations']]; fle = [r[1] for r in P['fin_stations']]; fte = [r[2] for r in P['fin_stations']]
    top = fz[-1]
    def fin_pt(zz, u, zc):
        le, te = interp(zz, fz, fle), interp(zz, fz, fte)
        c = te - le
        return Vector((le + u * c, zc * c, zz))
    def fpanel(part, hs, u0, u1, mat):
        rings = []
        for h in hs:
            c = interp(h, fz, fte) - interp(h, fz, fle)
            t = interp(h, [r[0] for r in P['fin_thick']], [r[1] for r in P['fin_thick']]) / c
            fu, fl = symmetric(t, n=24)
            rings.append(part.verts([fin_pt(h, u, z) for u, z in section_loop(fu, fl, u0, u1, 16)]))
        part.grid(rings, mat, uv=lambda i, k: (0, 0))
        part.ngon(rings[0], mat, flip=True); part.ngon(rings[-1], mat)
    fin = K.part('Fin')
    r0 = P['rudder_z0']
    e = 1 - P['rudder']
    fpanel(fin, span_stations(fz[0], r0, 0.7), 0.0, 1.0, 'TailPaint')
    fpanel(fin, span_stations(r0, top - 0.25, 0.8), 0.0, e, 'TailPaint')
    fpanel(fin, [top - 0.25, top], 0.0, 1.0, 'TailPaint')
    a = fin_pt(r0, e + 0.01, 0); b = fin_pt(top - 0.25, e + 0.01, 0)
    rd = K.part('Rudder', K.bone('Rudder', 'Root', a, b - a))
    fpanel(rd, span_stations(r0, top - 0.25, 0.8), e + 0.008, 1.0, 'TailPaint')
    for p in (fin, rd):   # sections stacked upward with +y first point the faces inward
        bmesh.ops.reverse_faces(p.bm, faces=p.bm.faces[:])
    # Dorsal fillet: leaves the crown at x 58.4 and curves up into the fin's leading edge at (62.3, 10).
    df = K.part('Dorsal')
    rings = []
    for t in cosine_space(0, 1, 12, ends=False):
        x = 58.4 + 4.3 * t
        zt = section(x)[1]
        h = 0.02 + (10.0 + 0.15 * t - 8.86) * t ** 2
        w = 0.06 + 0.4 * t ** 1.3
        rings.append(df.verts([(x, -w, zt - 0.15), (x, -w * 0.6, zt + h * 0.6), (x, 0, zt + h), (x, w * 0.6, zt + h * 0.6), (x, w, zt - 0.15)]))
    df.grid(rings, 'TailPaint', closed=False, uv=lambda i, k: (0, 0))
    bmesh.ops.reverse_faces(df.bm, faces=df.bm.faces[:])


# ====================================================================== small external details
def build_details(K):
    """The small parts that make it read as a real 777 up close: pitot probes, angle-of-attack vanes
    and the TAT probe under the flight deck windows, blade antennas top and bottom, the SATCOM
    fairing on the crown, the red beacon lenses, the logo light lenses on the stabiliser, the static
    wicks on the wingtips and tail, and the APU inlet door. Placed from Boeing's airport planning
    document and photographs; sizes are typical, not measured."""
    d = K.part('Details')
    def normal(x, th):
        w, zt, zb, zm = section(x)
        return Vector((0.0, math.sin(th), math.cos(th))).normalized()
    def blade(x, th, h, c0, c1, sweep, t=0.035, mat='EnginePaint'):
        n = normal(x, th)
        base = surface_point(x, th) - n * 0.03
        along = Vector((1, 0, 0))
        side = n.cross(along).normalized() * (t / 2)
        rle, rte = base, base + along * c0
        tle = base + n * h + along * sweep
        tte = tle + along * c1
        quad = [rle, rte, tte, tle]
        a = d.verts([q + side for q in quad]); b = d.verts([q - side for q in quad])
        d.face(a, mat); d.face(list(reversed(b)), mat)
        for k in range(4):
            k2 = (k + 1) % 4
            d.face((a[k2], a[k], b[k], b[k2]), mat)
    def dome(x, th, r, h, mat, along=1.0):
        n = normal(x, th)
        c = surface_point(x, th) - n * 0.02
        d.revolve(c, n, [(0.0, r), (0.45 * h, 0.82 * r), (0.8 * h, 0.5 * r), (h, 0.0)], mat, n=20)
    def pitot(x, th, mast=0.13, tube=0.2):
        n = normal(x, th)
        root = surface_point(x, th) - n * 0.02
        bend = root + n * mast + Vector((-0.04, 0, 0))
        d.tube(root + Vector((0.05, 0, 0)), bend, 0.035, 'BareMetal', n=10, r2=0.02)
        d.tube(bend + Vector((0.03, 0, 0)), bend - Vector((tube, 0, 0)), 0.014, 'BareMetal', n=10, r2=0.011)
    D = math.radians
    # Nose probes: two pitots on the left and one on the right, angle-of-attack vanes on both sides,
    # the total air temperature probe on the left.
    for x, th in ((4.55, -D(104)), (5.15, -D(112)), (4.55, D(104))):
        pitot(x, th)
    for side in (-1, 1):
        blade(6.0, side * D(96), 0.13, 0.16, 0.08, 0.07, t=0.012, mat='DarkMetal')
    blade(6.55, -D(124), 0.12, 0.09, 0.06, 0.05, t=0.03, mat='BareMetal')
    # Antennas: VHF and ATC/TCAS blades on the crown and belly, GPS domes, the SATCOM fairing.
    blade(8.2, 0.0, 0.32, 0.55, 0.28, 0.3)        # TCAS / ATC top
    blade(14.5, 0.0, 0.42, 0.62, 0.3, 0.38)       # VHF 1
    blade(20.5, D(180), 0.36, 0.56, 0.28, 0.32)   # VHF 2 (belly)
    blade(9.2, D(180), 0.22, 0.4, 0.22, 0.2)      # ATC bottom
    blade(52.0, D(180), 0.3, 0.5, 0.26, 0.28)     # VHF 3 (aft belly)
    for x in (16.8, 17.4):
        dome(x, 0.0, 0.11, 0.05, 'EnginePaint')
    # SATCOM: a long low fairing on the crown aft of the wing.
    satc = Vector((35.5, 0, ZC + R - 0.04))
    d.revolve(satc - Vector((1.4, 0, 0)), Vector((1, 0, 0)), [(0.0, 0.0), (0.35, 0.22), (1.0, 0.33), (1.9, 0.33), (2.8, 0.0)],
              'EnginePaint', n=24)
    for v in d.bm.verts:
        if 34.0 < v.co.x < 37.0 and abs(v.co.y) < 0.4 and v.co.z < satc.z:
            v.co.z = satc.z   # flatten its bottom into the crown
    # Beacon lenses (the aircraft's light sits in each): crown aft of the wing box, belly by the wing.
    dome(30.0, 0.0, 0.15, 0.12, 'LensRed')
    dome(22.0, D(180), 0.15, 0.1, 'LensRed')
    # Logo lights: clear lenses on the stabiliser's upper surface, about 4.5 m out each side.
    dih = math.tan(P['hs_dihedral'] * D2R)
    for side in (-1, 1):
        zl = P['hs_z'] + (4.5 - 2.1) * dih + 0.24
        d.revolve(Vector((69.0, side * 4.5, zl - 0.03)), Vector((-0.5, -side * 0.45, 0.75)).normalized(),
                  [(0.0, 0.1), (0.06, 0.09), (0.11, 0.0)], 'LensClear', n=16)
    # Static wicks: thin rods off the trailing edges of the wingtips, the elevators and the rudder.
    for side in (-1, 1):
        for yy in (29.4, 30.6, 31.7):
            te = wing_point(yy, 1.0, 0.0, side)
            d.tube(te - Vector((0.03, 0, 0)), te + Vector((0.32, 0, 0.03)), 0.006, 'DarkMetal', n=6)
        for yy in (8.5, 10.2):
            te_x = interp(yy, [r[0] for r in P['hs_stations']], [r[2] for r in P['hs_stations']])
            zz = P['hs_z'] + (yy - 2.1) * dih
            d.tube(Vector((te_x - 0.03, side * yy, zz)), Vector((te_x + 0.28, side * yy, zz)), 0.006, 'DarkMetal', n=6)
    for zz in (15.0, 16.6, 18.0):
        te_x = interp(zz, [r[0] for r in P['fin_stations']], [r[2] for r in P['fin_stations']])
        d.tube(Vector((te_x - 0.03, 0, zz)), Vector((te_x + 0.28, 0, zz - 0.02)), 0.006, 'DarkMetal', n=6)
    # Windscreen wipers parked along the bottom of each front pane.
    def on_skin(x, y, off=0.012):
        w, zt, zb, zm = section(x)
        t_ = min(0.999, abs(y) / w)
        return Vector((x, y, zm + (zt - zm) * math.sqrt(1 - t_ * t_) + off))
    def sill(y, z=6.16):
        """The point on the upper skin at |y| whose height is z (the front panes' bottom edge)."""
        x = 0.4
        while x < 3.0 and on_skin(x, y, 0.0).z < z:
            x += 0.005
        return on_skin(x, y, 0.025)
    for sgn in (-1, 1):
        base, tip = sill(sgn * 0.82), sill(sgn * 0.2, 6.2)
        d.tube(base, base + (tip - base) * 0.35, 0.016, 'DarkMetal', n=8)
        d.tube(base + (tip - base) * 0.3, tip, 0.01, 'DarkMetal', n=6)
        d.tube(base - Vector((0, 0, 0.02)), base + Vector((0, 0, 0.02)), 0.03, 'DarkMetal', n=10)
    # Navigation lights at the wingtips (red left, green right, facing forward and out) and the
    # white position lights on the tips' trailing edges.
    for sgn, lens in ((1, 'LensGreen'), (-1, 'LensRed')):
        yy = 31.9
        lep = wing_point(yy, 0.04, 0.0, sgn)
        d.revolve(lep + Vector((0.05, 0, 0.02)), Vector((-1, 0.3 * sgn, 0)), [(0.0, 0.07), (0.12, 0.06), (0.22, 0.0)], lens, n=16)
        tep = wing_point(yy, 0.97, 0.0, sgn)
        d.revolve(tep, Vector((1, 0, 0)), [(0.0, 0.05), (0.06, 0.045), (0.12, 0.0)], 'LensClear', n=12)
    # The APU's inlet door, open on the right side of the tail cone.
    w, zt, zb, zm = section(66.6)
    blade(66.2, D(55), 0.16, 0.7, 0.62, 0.05, t=0.03, mat='EnginePaint')


# ====================================================================== landing gear
def tyre(part, center, axis_y, d, w, side):
    """Tyre with rounded shoulders, sidewall and hub, on an axle along y."""
    r = d / 2
    c = Vector(center)
    # Sidewall bulge, rounded shoulders, and four circumferential tread grooves 12 mm deep.
    prof = [(-w / 2 + 0.03, r * 0.6), (-w / 2, r * 0.75), (-w / 2 + 0.005, r * 0.88), (-w / 2 + 0.04, r * 0.97), (-w / 2 + 0.11, r)]
    tread = w - 0.22
    for g in range(4):
        gc = -tread / 2 + tread * (g + 0.5) / 4
        prof += [(gc - 0.012, r), (gc - 0.008, r - 0.012), (gc + 0.008, r - 0.012), (gc + 0.012, r)]
    prof += [(w / 2 - 0.11, r), (w / 2 - 0.04, r * 0.97), (w / 2 - 0.005, r * 0.88), (w / 2, r * 0.75), (w / 2 - 0.03, r * 0.6)]
    part.revolve(c, (0, 1, 0), prof, 'Tyre', n=48, ref=(1, 0, 0))
    # Wheel faces: rim lip, a dished web, and the hub cap in the middle.
    hub = [(-w / 2 + 0.03, 0.0), (-w / 2 + 0.035, r * 0.1), (-w / 2 + 0.07, r * 0.18), (-w / 2 + 0.09, r * 0.3),
           (-w / 2 + 0.075, r * 0.48), (-w / 2 + 0.035, r * 0.55), (-w / 2 + 0.02, r * 0.6)]
    part.revolve(c, (0, 1, 0), hub, 'Hub', n=32, ref=(1, 0, 0))
    hub2 = [(-a, b) for a, b in reversed(hub)]
    part.revolve(c, (0, 1, 0), hub2, 'Hub', n=32, ref=(1, 0, 0))
    # Wheel bolts round the hub on both faces.
    for sgn in (-1, 1):
        for k in range(10):
            a = 2 * math.pi * k / 10
            pc = c + Vector((math.cos(a) * r * 0.24, sgn * (w / 2 - 0.085), math.sin(a) * r * 0.24))
            part.tube(pc, pc + Vector((0, sgn * 0.025, 0)), 0.013, 'DarkMetal', n=6)


def build_gear(K):
    # Nose gear: vertical leg at x 5.89 from the axle up into the fuselage, twin wheels, doors.
    nx = P['nose_gear_x']
    keel = section(nx)[2]
    pivot = Vector((nx - 0.29, 0, keel + 1.1))     # retracts forward about this point
    K.bone('NoseGear', 'Root', pivot, (0, 1, 0))
    ng = K.part('NoseGear', 'NoseGear')
    axle = Vector((nx, 0, P['nose_axle_z']))
    up = lambda h: axle + Vector((0, 0, h))
    # Trunnion: a cross tube at the pivot that the leg hangs from.
    ng.tube(pivot + Vector((0, -0.45, 0)), pivot + Vector((0, 0.45, 0)), 0.09, 'GearPaint', n=16)
    # Shock strut: outer cylinder down to the steering collar, chrome piston below it.
    ng.tube(pivot + Vector((0.02, 0, 0.05)), up(1.12) + Vector((-0.03, 0, 0)), 0.175, 'GearPaint', n=28)
    ng.tube(up(1.30), up(1.42), 0.205, 'GearPaint', n=28)            # gland nut ring
    ng.tube(up(1.00), up(1.14), 0.225, 'GearPaint', n=28)            # steering collar
    ng.tube(up(1.06), up(0.24), 0.12, 'Chrome', n=24)
    # Axle body at the piston's foot, the axle through both wheels.
    ng.box(up(0.14), (0.34, 0.42, 0.30), 'GearPaint', bevel=0.05)
    ng.tube(axle + Vector((0, -P['nose_wheel_pitch'] / 2 - 0.12, 0)), axle + Vector((0, P['nose_wheel_pitch'] / 2 + 0.12, 0)), 0.075, 'GearPaint', n=16)
    # Torque links on the front of the strut, from the collar to the axle body.
    knee = up(0.62) + Vector((-0.36, 0, 0))
    for y_ in (-0.06, 0.06):
        for a_, b_ in ((up(1.02) + Vector((-0.16, y_, 0)), knee + Vector((0, y_, 0))), (knee + Vector((0, y_, 0)), up(0.24) + Vector((-0.16, y_, 0)))):
            ng.tube(a_, b_, 0.035, 'GearPaint', n=10)
    ng.tube(knee + Vector((0, -0.1, 0)), knee + Vector((0, 0.1, 0)), 0.03, 'DarkMetal', n=10)
    # Folding drag brace: a V of two tubes from the strut forward and up to the bay's front.
    top = Vector((nx - 1.55, 0, keel + 0.3))
    mid = up(1.6) + Vector((-0.75, 0, 0.45))
    for y_ in (-0.13, 0.13):
        ng.tube(up(1.28) + Vector((-0.12, y_, 0)), mid + Vector((0, y_ * 0.6, 0)), 0.055, 'GearPaint', n=12)
        ng.tube(mid + Vector((0, y_ * 0.6, 0)), top + Vector((0, y_ * 0.3, 0)), 0.06, 'GearPaint', n=12)
    ng.tube(mid + Vector((0, -0.12, 0)), mid + Vector((0, 0.12, 0)), 0.045, 'DarkMetal', n=10)
    # Steering actuators either side of the collar.
    for y_ in (-1, 1):
        ng.tube(up(1.07) + Vector((0.05, y_ * 0.22, 0)), up(1.25) + Vector((0.38, y_ * 0.18, 0)), 0.045, 'GearPaint', n=10)
    # Taxi and runway turnoff lights on a bracket on the strut, facing forward.
    lamp = up(1.62) + Vector((-0.24, 0, 0))
    ng.box(lamp, (0.16, 0.5, 0.16), 'GearPaint', bevel=0.03)
    for y_, toe in ((-0.14, -0.35), (0.0, 0.0), (0.14, 0.35)):
        c = lamp + Vector((-0.08, y_, 0))
        ng.revolve(c, (-math.cos(toe), math.sin(toe) * 0.6, 0), [(0.0, 0.065), (0.02, 0.06), (0.035, 0.0)], 'LensClear', n=16)
    # Strut doors: two narrow panels on the leg that close the bay's aft slot when it retracts.
    for y_ in (-1, 1):
        ng.box(Vector((nx + 0.15, y_ * 0.36, keel + 0.25)), (0.9, 0.03, 0.62), 'Paint', bevel=0.012)
    for s in (1, -1):
        tyre(ng, axle + Vector((0, s * P['nose_wheel_pitch'] / 2, 0)), 1, P['nose_tyre_d'], P['nose_tyre_w'], s)
    # Two long doors under the well (x 2.0-5.6), shut while the gear is down. Each is a slab
    # following the fuselage's underside, hinged on its outer edge at y +-0.85.
    def under(x, y, off):
        w, zt, zb, zm = section(x); bz = zm - zb
        t = min(0.999, y / w)
        z = zm - bz * math.sqrt(1 - t * t)
        return Vector((x, y, z)) + Vector((0, y / w ** 2, (z - zm) / bz ** 2)).normalized() * off
    dx0, dx1, dy0, dy1 = 2.0, 5.6, 0.22, 0.85
    for s, nm in ((1, 'R'), (-1, 'L')):
        h0, h1 = under(dx0, dy1, 0.012), under(dx1, dy1, 0.012)
        b = K.bone(f'NoseDoor_{nm}', 'Root', (h0.x, s * h0.y, h0.z), (h1 - h0).normalized() * Vector((1, s, 1)))
        d = K.part(f'NoseDoor_{nm}', b)
        rings = []
        for x in [dx0 + (dx1 - dx0) * i / 16 for i in range(17)]:
            ys = [dy0 + (dy1 - dy0) * j / 8 for j in range(9)]
            pts = [under(x, y, 0.012) for y in ys] + [under(x, y, -0.02) for y in reversed(ys)]
            rings.append(d.verts([Vector((q.x, s * q.y, q.z)) for q in pts]))
        d.grid(rings, 'Paint', uv=lambda i, k: (0.0, 0.02))
        d.ngon(rings[0], 'Paint', flip=True); d.ngon(rings[-1], 'Paint')
        if s < 0:
            bmesh.ops.reverse_faces(d.bm, faces=d.bm.faces[:])

    # Main gear: vertical leg at y +-5.485 from the truck (axle z 0.62) to the trunnion at z 3.95,
    # a side brace inboard and up to (y +-4.0, z 3.35), and a six-wheel truck on three axles.
    for s, nm in ((1, 'R'), (-1, 'L')):
        gx, gy = P['main_gear_x'], s * P['main_track'] / 2
        trunnion = Vector((gx - 0.15, gy, P['main_trunnion_z']))
        K.bone(f'MainGear_{nm}', 'Root', trunnion, (1, 0, 0))
        mg = K.part(f'MainGear_{nm}', f'MainGear_{nm}')
        bogie_c = Vector((gx, gy, P['main_axle_z']))
        piston_top = bogie_c + Vector((0, 0, 1.15))
        mg.tube(trunnion + Vector((0, 0, 0.4)), piston_top + Vector((0, 0, 0.1)), 0.26, 'GearPaint', n=24)
        mg.tube(piston_top + Vector((0, 0, 0.12)), bogie_c + Vector((0, 0, 0.18)), 0.17, 'Chrome', n=20)
        # Side brace on its own bone at its top: it folds inboard under the wing as the leg comes
        # up, rather than turning with the leg and swinging up through the wing's upper skin.
        K.bone(f'SideBrace_{nm}', 'Root', Vector((gx - 0.1, s * 4.0, 3.35)), (1, 0, 0))
        sb = K.part(f'SideBrace_{nm}', f'SideBrace_{nm}')
        sb.tube(Vector((gx - 0.1, gy, 1.75)), Vector((gx - 0.1, s * 4.0, 3.35)), 0.09, 'GearPaint', n=12)
        mg.tube(trunnion + Vector((-1.6, 0, 0.1)), trunnion + Vector((-0.1, 0, -1.5)), 0.1, 'GearPaint', n=12)   # drag brace
        # Torque links.
        mg.box(piston_top + Vector((0.32, 0, -0.35)), (0.08, 0.2, 0.75), 'GearPaint', rot=Matrix.Rotation(0.35, 3, 'Y'), bevel=0.02)
        mg.box(piston_top + Vector((0.32, 0, -0.95)), (0.08, 0.2, 0.7), 'GearPaint', rot=Matrix.Rotation(-0.35, 3, 'Y'), bevel=0.02)
        # Truck beam, axles and wheels.
        bp = P['axle_pitch']
        mg.box(bogie_c, (2 * bp + 0.5, 0.26, 0.3), 'GearPaint', bevel=0.06)
        for a in (-1, 0, 1):
            ac = bogie_c + Vector((a * bp, 0, 0))
            mg.tube(ac + Vector((0, -P['wheel_pitch'] / 2 - 0.2, 0)), ac + Vector((0, P['wheel_pitch'] / 2 + 0.2, 0)), 0.09, 'GearPaint', n=12)
            for k in (1, -1):
                tyre(mg, ac + Vector((0, k * P['wheel_pitch'] / 2, 0)), 1, P['main_tyre_d'], P['main_tyre_w'], k)
                # Carbon brake stack and its torque tube, in the wheel's inboard half.
                wc = ac + Vector((0, k * P['wheel_pitch'] / 2, 0))
                mg.tube(wc - Vector((0, k * 0.24, 0)), wc - Vector((0, k * 0.02, 0)), 0.36, 'DarkMetal', n=24)
                mg.box(wc - Vector((0, k * 0.27, -0.28)), (0.12, 0.06, 0.2), 'GearPaint', bevel=0.02)
        # Strut door on the leg's outer side; it closes the slot in the wing's lower surface.
        zt = trunnion.z + 0.25
        mg.box((gx - 0.1, gy + s * 0.34, (zt + piston_top.z) / 2), (1.3, 0.05, zt - piston_top.z), 'Paint', bevel=0.02)
        # Truck bay door in the fairing's flat belly, hinged near the centreline.
        b = K.bone(f'MainDoor_{nm}', 'Root', (gx - 2.2, s * 0.45, 2.24), (1, 0, 0))
        d = K.part(f'MainDoor_{nm}', b)
        d.box((gx - 0.3, s * 1.25, 2.215), (3.9, 1.6, 0.05), 'Paint', bevel=0.02)


# ====================================================================== textures
def assign_uvs(K):
    """Planar UVs and texture materials for the parts that use the painted textures (see skin.py):
    the wings, slats and trailing edge surfaces by plan view, upper and lower faces apart; the
    stabiliser by plan view; the fin, rudder and dorsal by side view; and the fairing and doors in
    the fuselage's own (station, angle round) mapping."""
    import skin
    wx0, wx1, wy1 = skin.WING_WIN
    sx0, sx1, sy1 = skin.STAB_WIN
    fx0, fx1, fz0, fz1 = skin.FIN_WIN
    def fus(co):
        x = min(max(co.x, 0.0), L)
        w, zt, zb, zm = section(x)
        h = (zt - zm) if co.z >= zm else (zm - zb)
        th = math.atan2(co.y / max(w, 1e-3), (co.z - zm) / max(h, 1e-3))
        return x / L, (th + math.pi) / (2 * math.pi)
    def project(part, mat_from, fn, mat_to=None, wrap_v=False):
        if mat_from not in part.slots:
            return
        idx = part.slots.index(mat_from)
        part.bm.normal_update()
        for f in part.bm.faces:
            if f.material_index != idx:
                continue
            if mat_to:
                f.material_index = part.slot(mat_to(f.normal) if callable(mat_to) else mat_to)
            uvs = [list(fn(l.vert.co)) for l in f.loops]
            if wrap_v and max(q[1] for q in uvs) - min(q[1] for q in uvs) > 0.5:
                for q in uvs:
                    if q[1] < 0.5:
                        q[1] += 1.0
            for l, q in zip(f.loops, uvs):
                l[part.uv].uv = q
    wing_parts = ('Wing_', 'Slat', 'FlapIn_', 'Flaperon_', 'FlapOut_', 'Aileron_', 'Spoiler')
    for p in K.parts:
        if p.name.startswith(wing_parts):
            project(p, 'WingPaint', lambda co: ((co.x - wx0) / (wx1 - wx0), abs(co.y) / wy1),
                    lambda n: 'WingUpper' if n.z >= 0 else 'WingLower')
        elif p.name.startswith(('Stab_', 'Elevator_')):
            project(p, 'WingPaint', lambda co: ((co.x - sx0) / (sx1 - sx0), abs(co.y) / sy1), 'Stab')
        elif p.name in ('Fin', 'Rudder', 'Dorsal'):
            project(p, 'TailPaint', lambda co: ((co.x - fx0) / (fx1 - fx0), (co.z - fz0) / (fz1 - fz0)))
        elif p.name == 'Fairing' or p.name.startswith(('NoseDoor_', 'MainDoor_', 'MainGear_')):
            project(p, 'Paint', fus, wrap_v=True)


# ====================================================================== animation clips
def build_animations(K):
    """Clips keyed by position (frame 0 = stowed / down, frame 100 = fully deployed / up), so the
    game scrubs them with the flap lever, speedbrake lever and gear travel."""
    head = lambda n: Vector(K.bones[n][1])
    axis = lambda n: Vector(K.bones[n][2]).normalized()
    def both(poses):
        """Right-side transforms plus their mirror images on the left bones."""
        out = {}
        for n, T in poses.items():
            out[n] = T
            if n.endswith('_R'):
                out[n[:-2] + '_L'] = mirror(T)
        return out
    slats = ['SlatIn'] + [f'Slat{i + 1}' for i in range(len(P['slats']))]
    # Track direction for the flaps: aft and a little down along the wing's lower surface.
    track = Vector((1, 0, -0.12)).normalized()

    def flaps(p):
        """p = flap angle / 30: detents 1, 5, 15, 20, 25 and 30 sit at p 0.03 ... 1."""
        fowler = smoothstep(0.0, 0.6, p)
        sealed, gapped = smoothstep(0.0, 0.15, p), smoothstep(0.75, 0.85, p)
        pose = {
            'FlapIn_R': rigid(axis('FlapIn_R'), 30 * p, head('FlapIn_R'), track * 1.3 * fowler),
            'Flaperon_R': rigid(axis('Flaperon_R'), 20 * p, head('Flaperon_R')),
            'FlapOut_R': rigid(axis('FlapOut_R'), 30 * p, head('FlapOut_R'), track * 0.9 * fowler),
            # The Krueger swings down and forward from under the leading edge.
            'Krueger_R': rigid(axis('Krueger_R'), 125 * smoothstep(0.0, 0.15, p), head('Krueger_R')),
        }
        for sl in slats:
            n = f'{sl}_R'
            # Sealed against the leading edge for take-off, gapped for landing (flaps 25 and 30).
            move = Vector((-0.35 * sealed - 0.2 * gapped, 0, -0.1 * sealed - 0.15 * gapped))
            pose[n] = rigid(axis(n), -(16 * sealed + 8 * gapped), head(n), move)
        return both(pose)

    def spoilers(p):
        """p = speedbrake lever, all spoilers up to 60 degrees."""
        return both({f'Spoiler{i + 1}_R': rigid(axis(f'Spoiler{i + 1}_R'), -60 * p, head(f'Spoiler{i + 1}_R'))
                     for i in range(len(P['spoilers']))})

    def gear(p):
        """p = gear travel, 0 down and locked, 1 up and locked. Doors open, legs retract (mains
        inboard, nose forward), doors close."""
        door = smoothstep(0.0, 0.15, p) * (1 - smoothstep(0.85, 1.0, p))
        leg = smoothstep(0.12, 0.88, p)
        return both({
            'MainDoor_R': rigid((1, 0, 0), -88 * door, head('MainDoor_R')),
            'MainGear_R': rigid((1, 0, 0), -88 * leg, head('MainGear_R')),
            # Down and outboard to inboard and nearly level, sweeping under its pivot, not over it.
            'SideBrace_R': rigid((1, 0, 0), -128 * leg, head('SideBrace_R')),
            'NoseDoor_R': rigid(axis('NoseDoor_R'), 90 * door, head('NoseDoor_R')),
            'NoseGear': rigid((0, 1, 0), 105 * leg, head('NoseGear')),
        })

    # Flight controls: frame = (deflection + 30) / 60 x 100, so frame 50 is neutral. A positive
    # deflection puts the trailing edge down (ailerons, elevator) or to the right (rudder).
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
        """One fan revolution over the clip, for the game to loop with N1."""
        return {n: rigid(axis(n), 360 * p, head(n)) for n in ('Fan_R', 'Fan_L')}

    K.action('Flaps', flaps)
    K.action('Spoilers', spoilers, samples=4)
    K.action('Gear', gear)
    K.action('AileronL', aileron(-1), samples=4)
    K.action('AileronR', aileron(1), samples=4)
    K.action('Elevator', elevator, samples=4)
    K.action('Rudder', rudder, samples=4)
    K.action('Fans', fans, samples=24)


# ====================================================================== build
def main():
    import skin
    tex = skin.paint_all(globals(), OUT)
    K = kit.Kit('B777_300ER')
    # Texture addressing per axis (u, v): the fuselage wraps round but not along, the nacelle and
    # spinner the other way, and the plan and side view windows not at all, so filtering never
    # pulls the tail's soot onto the nose or the lip's metal onto the nozzle.
    address = {'Paint': ('clamp', 'wrap'), 'Nacelle': ('wrap', 'clamp'), 'Spinner': ('wrap', 'clamp')}
    # How many times the skin ripple repeats over each texture (u, v).
    per = lambda w: ((w[1] - w[0]) / livery.RIPPLE_M, w[-1] / livery.RIPPLE_M)
    ripple = {'Paint': (round(L / livery.RIPPLE_M), 4), 'WingUpper': per(skin.WING_WIN), 'WingLower': per(skin.WING_WIN),
              'Stab': per(skin.STAB_WIN), 'TailPaint': ((skin.FIN_WIN[1] - skin.FIN_WIN[0]) / livery.RIPPLE_M, (skin.FIN_WIN[3] - skin.FIN_WIN[2]) / livery.RIPPLE_M),
              'Nacelle': (2, 1)}
    for name, maps in tex.items():
        K.material(name, base=(1, 1, 1), rough=1.0, metal=1.0, tex=maps['BC'], orm=maps['ORM'], normal=maps['N'],
                   address=address.get(name, ('clamp', 'clamp')), coat=1.0, ripple=ripple.get(name))
    K.material('WingPaint', base=(0.27, 0.286, 0.308), rough=0.4, metal=0.04)
    K.material('EnginePaint', base=(0.587, 0.595, 0.604), rough=0.15)
    K.material('BareMetal', base=(0.62, 0.63, 0.66), rough=0.3, metal=0.9)
    K.material('Inlet', base=(0.5, 0.52, 0.55), rough=0.35, metal=0.7)
    K.material('DarkMetal', base=(0.03, 0.03, 0.035), rough=0.5, metal=0.6)
    K.material('Exhaust', base=(0.2, 0.17, 0.15), rough=0.55, metal=0.85)
    K.material('FanBlade', base=(0.05, 0.055, 0.06), rough=0.28, metal=0.6)
    K.material('GearPaint', base=(0.6, 0.62, 0.65), rough=0.42, metal=0.1)
    K.material('Chrome', base=(0.9, 0.9, 0.92), rough=0.06, metal=1.0)
    K.material('Tyre', base=(0.012, 0.012, 0.012), rough=0.82)
    K.material('Hub', base=(0.35, 0.36, 0.38), rough=0.32, metal=0.9)
    K.material('LensRed', base=(0.55, 0.01, 0.01), rough=0.06, metal=0.0)
    K.material('LensGreen', base=(0.01, 0.45, 0.08), rough=0.06, metal=0.0)
    K.material('LensClear', base=(0.7, 0.74, 0.78), rough=0.04, metal=0.2)
    build_fuselage(K)
    build_fairing(K)
    build_wings(K)
    build_engines(K)
    build_tail(K)
    build_gear(K)
    build_details(K)
    # Frame (x aft, y right, z up) -> Blender (x forward, y left, z up), origin at the nose tip.
    to_blender = lambda p: Vector((-p.x, -p.y, p.z))
    assign_uvs(K)
    K.build(to_blender)
    build_animations(K)
    K.export(OUT)
    bpy.ops.wm.save_as_mainfile(filepath=str(OUT / 'B777_300ER.blend'))
    tris = sum(sum(len(p.vertices) - 2 for p in o.data.polygons) for o in K.objs)
    print(f'777-300ER: {len(K.objs)} parts, {len(K.bones)} bones, {tris} triangles')


main()
