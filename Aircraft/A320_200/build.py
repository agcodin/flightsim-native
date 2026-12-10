"""Builds an Airbus A320-200 (CFM56-5B, wingtip fences) from published dimensions, entirely in code,
and exports it for Unreal.

usage: blender -b --factory-startup -P Aircraft/A320_200/build.py -- [out_dir]
       (default out_dir: Aircraft/A320_200/out; writes A320_200.fbx/.glb/.blend and the textures)

All numbers live in the parameter block below, in the frame x aft from the nose tip, y right of the
centreline, z up from the ground with the aircraft at a typical static weight. Sources are listed in
docs/A320-200-geometry.md. Nothing here is copied from another 3D model.

Moving parts each ride on their own bone (control surfaces, slats, spoilers, gear legs and doors,
fans), with the bone head on the hinge and the bone along the hinge axis.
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
P = dict(
    length=37.57,           # overall = fuselage length, nose tip to the tail cone's end face
    # Fuselage: 3.95 m wide, 4.14 m deep. Keel 1.80, crown 5.94, widest at z 3.90 (upper lobe 2.04 m
    # tall, lower lobe 2.10 m). Constant from x 6.0 to 24.0.
    fus_hw=1.975, fus_keel=1.80, fus_crown=5.94, fus_zm=3.90, cyl_x0=6.0, cyl_x1=24.0,
    # Wing planform (y, leading edge x, trailing edge x): straight leading edge, unswept inboard
    # trailing edge to the kink at y 6.45, tip chord 1.50 ending at x 22.08.
    wing_stations=[(0.0, 11.88, 18.95), (1.975, 12.894, 18.95), (6.45, 15.193, 18.95), (17.0, 20.58, 22.08)],
    span=34.10, tip_y=17.0, sob_y=1.975,
    root_z=3.00, dihedral=5.0,               # chord plane height at the side of body, dihedral (deg)
    incidence=2.5, washout=-3.0,
    tc=[(1.975, 0.150), (6.45, 0.125), (17.0, 0.105)],
    # Movables (span ranges in y). Flap chord in metres inboard, then a fraction of the local chord.
    flap_in=(2.15, 6.42), flap_out=(6.48, 12.70), aileron=(12.75, 16.40),
    flap_chord=[(1.975, 1.45), (6.45, 1.05)], flap_frac=0.28, aileron_frac=0.24,
    spoilers=[(2.45, 5.05), (6.60, 8.10), (8.15, 9.65), (9.70, 11.15), (11.20, 12.60)],
    slats=[(2.85, 4.75), (6.75, 9.30), (9.34, 11.90), (11.94, 14.45), (14.49, 16.85)],
    slat_chord=0.13,
    canoes=[4.40, 8.40, 12.10],
    # Wingtip fence: chord 1.82 ending at x 22.40; 0.97 m tall in all.
    fence_x=(20.58, 22.40), fence_up=0.47, fence_dn=0.50,
    # Engine (CFM56-5B): inlet lip x, y, axis height, nacelle stations (s aft of the lip, outer r).
    eng_y=5.75, eng_lip_x=11.19, eng_axis_z=1.78, eng_pitch=-1.0, eng_toe=0.0,
    fan_d=1.735, nac_hl_r=0.90, nac_max_r=1.05, fan_depth=0.62, n_blades=36,
    fan_exit_s=3.43, fan_exit_r=0.90, core_exit_s=4.63, core_exit_r=0.40, plug_tip_s=5.05,
    # Horizontal stabiliser stations (y, LE x, TE x), chord-plane z at the centreline and dihedral.
    hs_stations=[(0.0, 31.55, 35.36), (1.5, 32.51, 35.69), (6.225, 35.53, 36.74)],
    hs_z=4.62, hs_dihedral=6.0, elevator=0.30,
    # Fin stations (z, LE x, TE x) and thickness (z, metres).
    fin_stations=[(5.40, 29.47, 35.32), (11.77, 34.91, 36.73)],
    fin_thick=[(5.4, 0.60), (11.77, 0.20)], rudder_z0=6.15, rudder=0.31,
    # Landing gear.
    nose_gear_x=5.07, nose_axle_z=0.35, nose_pivot_z=2.35, nose_rake=9.0,
    main_gear_x=17.71, main_track=7.59, main_axle_z=0.544, main_trunnion_z=3.20,
    main_tyre_d=1.168, main_tyre_w=0.432, wheel_pitch=0.927,
    nose_tyre_d=0.762, nose_tyre_w=0.224, nose_wheel_pitch=0.50,
    main_door_x=(16.36, 18.19), main_door_hinge_y=0.49, main_door_w=1.76,
    # Livery and windows. Two window groups either side of the overwing exits.
    window_groups=[(6.17, 15), (15.94, 23)], window_pitch=0.535, window_w=0.22, window_h=0.32, window_z=4.55,
    doors=[('L1', 5.04, 0.81, 1.85, 3.45), ('L4', 29.53, 0.81, 1.85, 3.45)],      # name, x centre, w, h, sill
    exits=[('E1', 14.43, 0.51, 1.02, 3.90), ('E2', 15.28, 0.51, 1.02, 3.90)],
    # Cargo doors on the right: (name, x centre, width, height, sill z).
    cargo_doors=[('FWD', 8.16, 1.82, 1.24, 1.92), ('AFT', 22.69, 1.82, 1.23, 2.02), ('BULK', 26.29, 0.95, 0.77, 2.25)],
)
HW = P['fus_hw']
ZM = P['fus_zm']
L = P['length']
UP_R = (P['fus_crown'] - ZM) / (P['fus_crown'] - P['fus_keel'])    # share of the depth above the widest line
interp = lambda x, xs, vs: float(np.interp(x, xs, vs))

# ====================================================================== fuselage shape
# Side-view crown and keel lines and plan half-width, read from the vector linework of the AC's
# general-arrangement figure (2-2-0-991-004). Nose to x 6.0, then the tail cone from x 24.0. The
# drawing's half-width (1.955 constant) is scaled up to the published 1.975.
_nx = [0.0, 0.1, 0.2, 0.3, 0.4, 0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 3.5, 4.0, 4.5, 5.0, 5.5, 6.0]
_nup = [3.14, 3.44, 3.57, 3.66, 3.75, 3.82, 4.10, 4.41, 4.90, 5.21, 5.42, 5.58, 5.71, 5.80, 5.87, 5.92, 5.94]
_nlo = [3.14, 2.80, 2.68, 2.59, 2.52, 2.46, 2.25, 2.10, 1.98, 1.90, 1.85, 1.82, 1.80, 1.80, 1.80, 1.80, 1.80]
_nhw = [w * 1.975 / 1.955 for w in
        [0.0, 0.25, 0.36, 0.46, 0.55, 0.635, 0.96, 1.18, 1.365, 1.525, 1.655, 1.765, 1.85, 1.91, 1.94, 1.95, 1.955]]
_tx = [24.0, 25.0, 26.0, 27.0, 28.0, 28.5, 29.0, 29.5, 30.0, 31.0, 32.0, 33.0, 34.0, 35.0, 35.5, 36.0, 36.5, 37.0, 37.4, L]
_tup = [5.94, 5.94, 5.94, 5.94, 5.94, 5.935, 5.93, 5.92, 5.91, 5.89, 5.86, 5.82, 5.76, 5.69, 5.64, 5.58, 5.52, 5.45, 5.35, 5.27]
_tlo = [1.80, 1.86, 1.93, 2.05, 2.22, 2.33, 2.44, 2.55, 2.66, 2.88, 3.10, 3.37, 3.64, 3.92, 4.06, 4.20, 4.34, 4.50, 4.67, 4.78]
_thw = [1.975, 1.975, 1.975, 1.97, 1.955, 1.915, 1.855, 1.78, 1.705, 1.545, 1.355, 1.17, 1.0, 0.84, 0.765, 0.69, 0.55, 0.39, 0.255, 0.17]
# The nose is interpolated in squared distance from the tip, which gives a round tip (a sphere's
# half-width grows as the square root of the distance back from it) instead of a flat face.
_NT = _nup[0]
_nose_w2 = pchip(_nx, [w * w for w in _nhw])
_nose_u2 = pchip(_nx, [(z - _NT) ** 2 for z in _nup])
_nose_l2 = pchip(_nx, [(_NT - z) ** 2 for z in _nlo])
_tail_u, _tail_l, _tail_w = pchip(_tx, _tup), pchip(_tx, _tlo), pchip(_tx, _thw)


def section(x):
    """(half width, crown z, keel z, z of the widest point) at station x, heights absolute."""
    if P['cyl_x0'] <= x <= P['cyl_x1']:
        return HW, P['fus_crown'], P['fus_keel'], ZM
    if x < P['cyl_x0']:
        w = math.sqrt(max(0.0, _nose_w2(x)))
        zt = _NT + math.sqrt(max(0.0, _nose_u2(x)))
        zb = _NT - math.sqrt(max(0.0, _nose_l2(x)))
    else:
        w, zt, zb = _tail_w(x), _tail_u(x), _tail_l(x)
    return w, zt, zb, zt - (zt - zb) * UP_R


def surface_point(x, th):
    """Point on the fuselage at station x and angle th (0 = crown, +90 = right side, 180 = keel).
    Two half-ellipses: the upper lobe is a little shorter than the lower one."""
    w, zt, zb, zm = section(x)
    s, c = math.sin(th), math.cos(th)
    zs = zm + (zt - zm) * c if c >= 0 else zm + (zm - zb) * c
    return Vector((x, s * w, zs))


def surface_y(x, z):
    """Half-width of the fuselage at station x and height z (0 outside the section)."""
    w, zt, zb, zm = section(x)
    h = (zt - zm) if z >= zm else (zm - zb)
    t = (z - zm) / h
    return w * math.sqrt(max(0.0, 1 - t * t))


NA = 96   # vertices round the fuselage (3.75 degrees)


def build_fuselage(K):
    f = K.part('Fuselage')
    xs = [0.01 + 5.99 * (i / 56) ** 1.7 for i in range(57)]
    x = P['cyl_x0']
    while x < P['cyl_x1']:
        x += 0.3; xs.append(min(x, P['cyl_x1']))
    xs += [P['cyl_x1'] + (L - P['cyl_x1']) * i / 56 for i in range(1, 57)]
    xs = sorted(set(round(v, 4) for v in xs if v > 0))
    rings = [f.verts([surface_point(x, -math.pi + 2 * math.pi * k / NA) for k in range(NA)]) for x in xs]
    # UV: u along the length (0 nose .. 1 tail), v round from the keel (0) over the crown (0.5).
    f.grid(rings, 'Paint', uv=lambda i, k: (xs[i] / L, k / NA))
    nose = f.fan(rings[0], surface_point(0.0, 0.0), 'Paint', flip=True)
    for fc in nose:
        if fc:
            for l in fc.loops:
                l[f.uv].uv = (0.0, 0.5)
    f.ngon(rings[-1], 'DarkMetal', flip=False)
    # Rings run round from the keel over the left side, which makes the faces point inward.
    bmesh.ops.reverse_faces(f.bm, faces=f.bm.faces[:])
    # APU exhaust: a short dark tube out of the end face.
    end = Vector((L, 0, (_tlo[-1] + _tup[-1]) / 2))
    f.tube(end - Vector((0.25, 0, 0)), end, 0.13, 'DarkMetal', n=20)
    return xs


def build_fairing(K):
    """Belly (wing-body) fairing: x 10.6 to 21.3, flat 0.14 m under the keel (z 1.66) from x 13.5 to
    19.8, a little wider than the fuselage, rounding up to meet its side near z 3.25 (above the wing
    root). Each section is blended from the fuselage surface (at the ends and at its top edge) to the
    fairing shape."""
    f = K.part('Fairing')
    x0, x1, b0, b1 = 10.6, 21.3, 13.5, 19.8
    smooth = lambda t: t * t * (3 - 2 * t)
    def bulge(x):
        if x < b0: return smooth(max(0.0, (x - x0) / (b0 - x0)))
        if x > b1: return smooth(max(0.0, (x1 - x) / (x1 - b1)))
        return 1.0
    xs = [x0 + (x1 - x0) * i / 64 for i in range(65)]
    nk = 48
    secs = []
    for x in xs:
        b = bulge(x)
        zbot = P['fus_keel'] - 0.14 * b
        w = HW + 0.16 * b
        e = 2.0 + 2.2 * b
        ring = []
        for k in range(nk + 1):                  # right side (th 108) under the keel to the left
            th = math.radians(108 + 144 * k / nk)
            pf = surface_point(x, th)
            s, c = math.sin(th), math.cos(th)
            sy = math.copysign(abs(s) ** (2 / e), s) * w
            sz = ZM - (ZM - zbot) * abs(c) ** (2 / e)
            edge = min(1.0, max(0.0, (abs(math.degrees(math.atan2(s, c))) - 108) / 30))
            wgt = b * smooth(edge)
            ring.append(pf + (Vector((x, sy, sz)) - pf) * wgt + Vector((0, math.copysign(0.004, s), 0)))
        secs.append(f.verts(ring))
    # UVs from each vertex's own station and angle, so the livery runs on across the fairing.
    def uv_of(v):
        w, zt, zb, zm = section(v.x)
        h = (zt - zm) if v.z >= zm else (zm - zb)
        th = math.atan2(v.y / w, (v.z - zm) / h)       # same angle convention as surface_point
        if th < 0: th += 2 * math.pi                    # keep v continuous under the keel (the texture repeats)
        return (v.x / L, (th + math.pi) / (2 * math.pi))
    f.grid(secs, 'Paint', closed=False, uv=lambda i, k: uv_of(secs[i][k].co))
    bmesh.ops.reverse_faces(f.bm, faces=f.bm.faces[:])


# ====================================================================== wing
_wy = [r[0] for r in P['wing_stations']]
_wle = [r[1] for r in P['wing_stations']]
_wte = [r[2] for r in P['wing_stations']]
TIP = P['tip_y']


def wing_frame(y):
    """Leading edge point, chord, thickness ratio and twist at span station y (right wing)."""
    le_x, te = interp(y, _wy, _wle), interp(y, _wy, _wte)
    th = interp(y, [r[0] for r in P['tc']], [r[1] for r in P['tc']])
    span_t = max(0.0, min(1.0, (y - P['sob_y']) / (TIP - P['sob_y'])))
    twist = P['incidence'] + P['washout'] * span_t ** 0.8
    z = P['root_z'] + (y - P['sob_y']) * math.tan(P['dihedral'] * D2R)
    return Vector((le_x, y, z)), te - le_x, th, twist


def rear_spar(y):
    """Chord fraction where the fixed wing ends and the trailing-edge surface starts."""
    c = wing_frame(y)[1]
    if y >= P['aileron'][0] - 0.01: return 1 - P['aileron_frac']
    if y <= 6.45: return 1 - interp(y, [r[0] for r in P['flap_chord']], [r[1] for r in P['flap_chord']]) / c
    return 1 - P['flap_frac']


def slat_chord(y):
    return P['slat_chord']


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
        _af[key] = supercritical(th, n=28, camber=0.016)
    return _af[key]


def lower_z(y, u):
    up, lo = airfoil_at(y)
    return pchip([p[0] for p in lo], [p[1] for p in lo])(u)


def upper_z(y, u):
    up, lo = airfoil_at(y)
    return pchip([p[0] for p in up], [p[1] for p in up])(u)


def wing_panel(part, ys, u0f, u1f, mat, n=16, side=1, close_ends=True):
    """Lofts the wing between span stations ys over chord fractions u0f(y)..u1f(y) (functions or
    constants). Each section is a closed loop; the ends are capped."""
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
    """Bone along a spanwise hinge line at chord fraction uf(y) (or a constant) from y0 to y1."""
    f = uf if callable(uf) else (lambda y, v=uf: v)
    def pt(y):
        zc = 0.0 if not below else lower_z(y, f(y))
        return wing_point(y, f(y), zc, side)
    a, b = pt(y0), pt(y1)
    return K.bone(name, parent, a, b - a)


SURFACES = lambda: (('FlapIn', P['flap_in']), ('FlapOut', P['flap_out']), ('Aileron', P['aileron']))


def build_wings(K):
    for side, sname in ((1, 'R'), (-1, 'L')):
        n_before = len(K.parts)
        # Fixed structure. Where a slat sits, the fixed wing starts behind it; where a control
        # surface sits, the fixed wing ends at the rear spar. Panels break at every planform station
        # too, so the kinks stay sharp.
        wing = K.part(f'Wing_{sname}')
        cuts = sorted({P['sob_y'] - 1.1, *_wy[1:], *[v for s_ in P['slats'] for v in s_],
                       *[v for _, r in SURFACES() for v in r]})
        cuts = [c for c in cuts if c <= TIP]
        slat_at = lambda y: any(a <= y <= b for a, b in P['slats'])
        surf_at = lambda y: any(a <= y <= b for _, (a, b) in SURFACES())
        for y0, y1 in zip(cuts, cuts[1:]):
            ym = (y0 + y1) / 2
            u0 = slat_chord if slat_at(ym) else 0.0
            u1 = rear_spar if surf_at(ym) else 1.0
            wing_panel(wing, span_stations(y0, y1, 0.5), u0, u1, 'WingPaint', n=20)
        # Slats (each its own bone so they can run down and forward on their tracks).
        for i, (y0, y1) in enumerate(P['slats']):
            nm = f'Slat{i + 1}'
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
            u_from = lambda y: rear_spar(y) - 0.09
            b = hinge_bone(K, f'Spoiler{i + 1}_{sname}', y0, y1, u_from, side)
            s = K.part(f'Spoiler{i + 1}_{sname}', b)
            rings = []
            for y in span_stations(y0, y1, 0.8):
                ua, ub = u_from(y), rear_spar(y) + 0.10
                us = [ua + (ub - ua) * j / 8 for j in range(9)]
                top = [wing_point(y, u, upper_z(y, u) + 0.0015) for u in us]
                bot = [wing_point(y, u, upper_z(y, u) - 0.004 * (1 - (j / 8) ** 2)) for j, u in enumerate(reversed(us))]
                rings.append(s.verts(top + bot))
            s.grid(rings, 'WingPaint', uv=lambda i, k: (0, 0))
            s.ngon(rings[0], 'WingPaint', flip=True); s.ngon(rings[-1], 'WingPaint')
        # Wingtip fence: a thin arrowhead plate across the tip, 0.47 m above the chord plane and
        # 0.50 m below it, from x 20.58 (with the tip's leading edge) to 22.40.
        fe = K.part(f'Fence_{sname}')
        zt = wing_point(TIP, 0.3, 0.0).z
        fx0, fx1 = P['fence_x']
        up_, dn_ = P['fence_up'], P['fence_dn']
        outline = [(fx0 - 0.05, zt + 0.02), (fx0 + 0.55, zt + 0.17), (fx1 - 0.30, zt + up_), (fx1 - 0.04, zt + up_ - 0.03),
                   (fx1, zt + up_ - 0.12), (fx1, zt - dn_ + 0.10), (fx1 - 0.05, zt - dn_), (fx1 - 0.28, zt - dn_ + 0.02),
                   (fx0 + 0.55, zt - 0.17)]
        def ring(dy):
            return fe.verts([Vector((x, TIP + 0.025 + dy, z)) for x, z in outline])
        a, b = ring(-0.025), ring(0.025)
        fe.grid([a, b], 'WingPaint', uv=lambda i, k: (0, 0), smooth=False)
        fe.ngon(a, 'WingPaint', flip=False); fe.ngon(b, 'WingPaint', flip=True)
        # Flap track fairings ("canoes"), hanging under the trailing edge.
        for y in P['canoes']:
            fx = K.part(f'Canoe_{sname}_{y:.0f}')
            le, c, th, tw = wing_frame(y)
            x0 = le.x + c * 0.50
            x1 = le.x + c * 1.22
            zt_ = wing_point(y, 0.7, lower_z(y, 0.7)).z
            prof = [(0, 0.03), (0.1, 0.12), (0.35, 0.19), (0.7, 0.17), (0.92, 0.09), (1.0, 0.02)]
            fx.revolve((x0, y, zt_ - 0.12), (1, 0, 0.03), [(s_ * (x1 - x0), r) for s_, r in prof], 'WingPaint', n=16,
                       cap_start='WingPaint', cap_end='WingPaint')
            for v in fx.bm.verts:
                if v.co.z > zt_ + 0.03: v.co.z = zt_ + 0.03
        # Everything was built for the right side; mirror this side's parts onto the left.
        if side < 0:
            for p in K.parts[n_before:]:
                for v in p.bm.verts:
                    v.co.y = -v.co.y
                bmesh.ops.reverse_faces(p.bm, faces=p.bm.faces[:])


# ====================================================================== engine
def build_engines(K):
    lip = P['eng_lip_x']
    s_fan_exit, s_core, s_plug = P['fan_exit_s'], P['core_exit_s'], P['plug_tip_s']
    for side, sname in ((1, 'R'), (-1, 'L')):
        y = side * P['eng_y']
        o = Vector((lip, y, P['eng_axis_z']))
        ax = Vector((1, 0, 0))
        ax.rotate(Matrix.Rotation(-P['eng_pitch'] * D2R, 3, 'Y'))
        ax.rotate(Matrix.Rotation(side * P['eng_toe'] * D2R, 3, 'Z'))
        n = 56
        nac = K.part(f'Nacelle_{sname}')
        hl, mx = P['nac_hl_r'], P['nac_max_r']
        rfan, rex = P['fan_d'] / 2, P['fan_exit_r']
        # Outer cowl: AC fig 2-12-0-991-028: 2.10 m at 0.93 m aft of the lip, 2.07 at 2.23, 1.90
        # at the reverser (about 2.9) and 1.80 at the fan nozzle exit (3.43).
        outer = [(0.0, hl), (0.02, hl + 0.05), (0.10, hl + 0.10), (0.35, mx - 0.03), (0.93, mx), (1.6, mx - 0.005),
                 (2.23, mx - 0.015), (2.9, 0.95), (s_fan_exit, rex)]
        orings, _ = nac.revolve(o, ax, outer, 'EnginePaint', n=n, ref=(0, 0, 1), mat_fn=lambda i, k: 'BareMetal' if i < 2 else 'EnginePaint')
        # Accessory bulge under the fan case: the nacelle is 2.3 m deep and 2.1 m wide.
        for i, ring in enumerate(orings):
            w = math.sin(math.pi * min(1.0, max(0.0, (outer[i][0] - 0.15) / 3.0)))
            for v in ring:
                d = (P['eng_axis_z'] - v.co.z) / outer[i][1]
                if d > 0: v.co.z -= 0.13 * w * d ** 3
        inlet = [(0.0, hl), (0.05, hl - 0.04), (0.2, rfan + 0.02), (P['fan_depth'], rfan + 0.005)]
        _, fs = nac.revolve(o, ax, inlet, 'Inlet', n=n, ref=(0, 0, 1))
        for fc in fs: fc.normal_flip()
        duct = [(P['fan_depth'] + 0.25, rfan + 0.005), (2.4, rfan - 0.04), (s_fan_exit, rex - 0.03)]
        _, fs = nac.revolve(o, ax, duct, 'DarkMetal', n=n, ref=(0, 0, 1))
        for fc in fs: fc.normal_flip()
        # Core cowl (1.20 m across at the fan nozzle), primary nozzle and centrebody plug.
        core = [(P['fan_depth'] + 0.3, 0.45), (2.0, 0.62), (s_fan_exit - 0.2, 0.61), (s_fan_exit + 0.33, 0.56), (s_core, P['core_exit_r'] + 0.02)]
        nac.revolve(o, ax, core, 'EnginePaint', n=n, ref=(0, 0, 1))
        nac.revolve(o, ax, [(s_core, P['core_exit_r'] + 0.02), (s_core + 0.03, P['core_exit_r'] - 0.02)], 'DarkMetal', n=n, ref=(0, 0, 1))
        plug = [(s_core - 0.25, 0.32), (s_core + 0.1, 0.27), (s_plug - 0.2, 0.08), (s_plug, 0.01)]
        nac.revolve(o, ax, plug, 'Exhaust', n=n, ref=(0, 0, 1))
        # The inlet is scarfed: the bottom lip sits about 0.12 m aft of the top lip.
        for v in nac.bm.verts:
            s_ = (v.co - o).dot(ax)
            if s_ < 0.6:
                v.co += ax * (0.06 * (P['eng_axis_z'] - v.co.z) / hl * (1 - max(0.0, s_) / 0.6))
        # Spinner and fan on their own bone.
        fb = K.bone(f'Fan_{sname}', 'Root', o + ax * P['fan_depth'], ax)
        fan = K.part(f'Fan_{sname}', fb)
        fan.revolve(o + ax * (P['fan_depth'] - 0.42), ax, [(0.0, 0.0), (0.06, 0.05), (0.25, 0.17), (0.45, 0.27), (0.55, 0.30)],
                    'Spinner', n=32, ref=(0, 0, 1))
        hub = o + ax * (P['fan_depth'] + 0.05)
        e1 = Vector((0, 0, 1)); e2 = ax.cross(e1)
        for b in range(P['n_blades']):
            a0 = 2 * math.pi * b / P['n_blades']
            rows = []
            for j in range(7):
                r = 0.29 + (rfan - 0.30) * j / 6
                twist = (55 - 35 * j / 6) * D2R
                chord = 0.20 + 0.05 * math.sin(math.pi * j / 6)
                ang = a0 + 0.06 * (j / 6) ** 1.5
                radial = e1 * math.cos(ang) + e2 * math.sin(ang)
                tang = ax.cross(radial)
                lead = hub + radial * r + ax * (-0.09 + 0.04 * (j / 6) ** 2)
                cdir = (ax * math.cos(twist) + tang * math.sin(twist)) * chord
                thick = radial.cross(cdir).normalized() * 0.006 * (1.5 - j / 6)
                rows.append(fan.verts([lead + cdir * t + thick * math.sin(math.pi * t) for t in (0, 0.33, 0.66, 1.0)] +
                                      [lead + cdir * t - thick * math.sin(math.pi * t) for t in (0.66, 0.33)]))
            fan.grid(rows, 'FanBlade', uv=lambda i, k: (0, 0))
        # Pylon: an airfoil-section strut from the nacelle top (from x 12.3) up into the wing.
        py = K.part(f'Pylon_{sname}')
        le = wing_frame(abs(y))[0]
        wz = wing_point(abs(y), 0.0, 0.0).z
        z0 = P['eng_axis_z'] + mx - 0.12
        rings = []
        for t in cosine_space(0.0, 1.0, 8, ends=False):
            z = z0 + (wz + 0.25 - z0) * t
            x0 = lip + 1.0 + t * (le.x - 0.5 - lip - 1.0)
            x1 = lip + s_fan_exit - 0.2 + t * (le.x + 1.6 - (lip + s_fan_exit - 0.2))
            up, lo = symmetric(min(0.2, 0.42 / (x1 - x0)), n=12)
            loop = up + list(reversed(lo))[1:-1]
            rings.append(py.verts([Vector((x0 + u * (x1 - x0), y + side * zz * (x1 - x0), z)) for u, zz in loop]))
        py.grid(rings, 'EnginePaint', uv=lambda i, k: (0, 0))
        py.ngon(rings[-1], 'EnginePaint', flip=False)
        if side < 0:
            bmesh.ops.reverse_faces(py.bm, faces=py.bm.faces[:])
        # Aft pylon fairing: from behind the fan nozzle, under the wing, to just past the trailing edge.
        af = K.part(f'PylonAft_{sname}')
        c = wing_frame(abs(y))[1]
        a0 = Vector((lip + s_fan_exit - 0.15, y, P['eng_axis_z'] + 0.62))
        a1 = Vector((le.x + c + 0.75, y, wing_point(abs(y), 1.0, 0.0).z - 0.12))
        d = a1 - a0
        af.revolve(a0, d, [(0, 0.17), (0.5, 0.24), (0.55 * d.length, 0.24), (0.85 * d.length, 0.16), (d.length, 0.02)],
                   'EnginePaint', n=16, cap_start='EnginePaint', cap_end='EnginePaint')


# ====================================================================== tail
def build_tail(K):
    # Horizontal stabiliser (trimmable, pivoting near its rear spar, so the whole surface rides on
    # one bone per side), elevators on their own hinge bones.
    hy = [r[0] for r in P['hs_stations']]; hle = [r[1] for r in P['hs_stations']]; hte = [r[2] for r in P['hs_stations']]
    half = hy[-1]
    dih = math.tan(P['hs_dihedral'] * D2R)
    up, lo = symmetric(0.10, n=22)
    for side, sname in ((1, 'R'), (-1, 'L')):
        def hs_pt(yy, u, zc):
            le, te = interp(yy, hy, hle), interp(yy, hy, hte)
            c = te - le
            return Vector((le + u * c, side * yy, P['hs_z'] + yy * dih + zc * c))
        def panel(part, ys, u0, u1, mat):
            rings = [part.verts([hs_pt(yy, u, z) for u, z in section_loop(up, lo, u0, u1, 12)]) for yy in ys]
            part.grid(rings, mat, uv=lambda i, k: (0, 0))
            part.ngon(rings[0], mat, flip=True); part.ngon(rings[-1], mat)
        piv = hs_pt(0.8, 0.62, 0)
        st = K.part(f'Stab_{sname}', K.bone(f'Stab_{sname}', 'Root', piv, (0, side, 0)))
        e = 1 - P['elevator']
        e0 = 1.25
        panel(st, [0.4, e0], 0.0, 1.0, 'WingPaint')
        panel(st, span_stations(e0, half - 0.12, 0.6), 0.0, e, 'WingPaint')
        panel(st, [half - 0.12, half], 0.0, 1.0, 'WingPaint')
        a = hs_pt(e0, e + 0.01, 0); b = hs_pt(half - 0.12, e + 0.01, 0)
        el = K.part(f'Elevator_{sname}', K.bone(f'Elevator_{sname}', f'Stab_{sname}', a, b - a))
        panel(el, span_stations(e0, half - 0.12, 0.6), e + 0.008, 1.0, 'WingPaint')
        if side < 0:
            for p in (st, el):
                bmesh.ops.reverse_faces(p.bm, faces=p.bm.faces[:])
    # Fin and rudder: sections stacked upward between the stations, thickness across y.
    fz = [r[0] for r in P['fin_stations']]; fle = [r[1] for r in P['fin_stations']]; fte = [r[2] for r in P['fin_stations']]
    top = fz[-1]
    def fin_le(zz):
        x = interp(zz, fz, fle)
        # Round the top of the leading edge over the last 0.35 m.
        k = max(0.0, (zz - (top - 0.35)) / 0.35)
        return x + 0.22 * k * k
    def fin_pt(zz, u, zc):
        le, te = fin_le(zz), interp(zz, fz, fte)
        c = te - le
        return Vector((le + u * c, zc * c, zz))
    def fpanel(part, hs, u0, u1, mat):
        rings = []
        for h in hs:
            c = interp(h, fz, fte) - fin_le(h)
            t = interp(h, [r[0] for r in P['fin_thick']], [r[1] for r in P['fin_thick']]) / c
            fu, fl = symmetric(t, n=22)
            rings.append(part.verts([fin_pt(h, u, z) for u, z in section_loop(fu, fl, u0, u1, 14)]))
        part.grid(rings, mat, uv=lambda i, k: (0, 0))
        part.ngon(rings[0], mat, flip=True); part.ngon(rings[-1], mat)
    fin = K.part('Fin')
    r0 = P['rudder_z0']
    e = 1 - P['rudder']
    rtop = top - 0.2
    fpanel(fin, span_stations(fz[0], r0, 0.4), 0.0, 1.0, 'TailPaint')
    fpanel(fin, span_stations(r0, rtop, 0.5), 0.0, e, 'TailPaint')
    fpanel(fin, [rtop, top], 0.0, 1.0, 'TailPaint')
    a = fin_pt(r0, e + 0.01, 0); b = fin_pt(rtop, e + 0.01, 0)
    rd = K.part('Rudder', K.bone('Rudder', 'Root', a, b - a))
    fpanel(rd, span_stations(r0, rtop, 0.5), e + 0.008, 1.0, 'TailPaint')
    for p in (fin, rd):
        bmesh.ops.reverse_faces(p.bm, faces=p.bm.faces[:])
    # Dorsal fillet: leaves the crown at x 28.6 and curves up into the fin's leading edge near
    # (30.8, 6.95), following the AC side view (crown 6.02 at x 29, 6.38 at 30).
    df = K.part('Dorsal')
    rings = []
    zf = pchip([28.6, 29.0, 29.5, 30.0, 30.5, 31.0], [5.935, 6.02, 6.16, 6.38, 6.71, 7.19])
    for t in cosine_space(0, 1, 12, ends=False):
        x = 28.6 + 2.4 * t
        zt = section(x)[1]
        h = max(0.01, zf(x) - zt)
        w = 0.04 + 0.30 * t ** 1.2
        rings.append(df.verts([(x, -w, zt - 0.12), (x, -w * 0.6, zt + h * 0.6), (x, 0, zt + h), (x, w * 0.6, zt + h * 0.6), (x, w, zt - 0.12)]))
    df.grid(rings, 'TailPaint', closed=False, uv=lambda i, k: (0, 0))
    bmesh.ops.reverse_faces(df.bm, faces=df.bm.faces[:])


# ====================================================================== landing gear
def tyre(part, center, d, w):
    """Tyre with rounded shoulders, sidewall and hub, on an axle along y."""
    r = d / 2
    c = Vector(center)
    sh = min(0.08, w * 0.25)
    prof = [(-w / 2 + 0.02, r * 0.6), (-w / 2, r * 0.75), (-w / 2 + 0.004, r * 0.88), (-w / 2 + sh * 0.4, r * 0.97), (-w / 2 + sh, r)]
    tread = w - 2 * sh
    for g in range(3):
        gc = -tread / 2 + tread * (g + 0.5) / 3
        prof += [(gc - 0.01, r), (gc - 0.007, r - 0.01), (gc + 0.007, r - 0.01), (gc + 0.01, r)]
    prof += [(w / 2 - sh, r), (w / 2 - sh * 0.4, r * 0.97), (w / 2 - 0.004, r * 0.88), (w / 2, r * 0.75), (w / 2 - 0.02, r * 0.6)]
    part.revolve(c, (0, 1, 0), prof, 'Tyre', n=36, ref=(1, 0, 0))
    hub = [(-w / 2 + 0.01, 0.0), (-w / 2 + 0.01, r * 0.28), (-w / 2 + 0.04, r * 0.5), (-w / 2 + 0.02, r * 0.6)]
    part.revolve(c, (0, 1, 0), hub, 'Hub', n=24, ref=(1, 0, 0))
    hub2 = [(w / 2 - 0.02, r * 0.6), (w / 2 - 0.04, r * 0.5), (w / 2 - 0.01, r * 0.28), (w / 2 - 0.01, 0.0)]
    part.revolve(c, (0, 1, 0), hub2, 'Hub', n=24, ref=(1, 0, 0))


def under(x, y, off):
    """Point on the fuselage's underside at station x, half-breadth y, pushed off the surface."""
    w, zt, zb, zm = section(x); bz = zm - zb
    t = min(0.999, y / w)
    z = zm - bz * math.sqrt(1 - t * t)
    return Vector((x, y, z)) + Vector((0, y / w ** 2, (z - zm) / bz ** 2)).normalized() * off


def build_gear(K):
    # Nose gear: leg raked 9 degrees (axle ahead of the pivot), twin wheels; retracts forward 92
    # degrees into the bay between FR9 and FR20.
    nx = P['nose_gear_x']
    axle = Vector((nx, 0, P['nose_axle_z']))
    rk = P['nose_rake'] * D2R
    leg = P['nose_pivot_z'] - P['nose_axle_z']
    pivot = axle + Vector((math.tan(rk) * leg, 0, leg))
    K.bone('NoseGear', 'Root', pivot, (0, 1, 0))
    ng = K.part('NoseGear', 'NoseGear')
    dirv = (axle - pivot).normalized()
    ng.tube(pivot, pivot + dirv * (leg / math.cos(rk) * 0.62), 0.085, 'GearPaint', n=18)
    ng.tube(pivot + dirv * (leg / math.cos(rk) * 0.6), axle + Vector((0, 0, 0.1)), 0.055, 'Chrome', n=16)
    ng.tube(axle + Vector((0, -P['nose_wheel_pitch'] / 2 - 0.05, 0)), axle + Vector((0, P['nose_wheel_pitch'] / 2 + 0.05, 0)), 0.04, 'GearPaint', n=10)
    ng.box(axle + Vector((0, 0, 0.08)), (0.16, 0.30, 0.12), 'GearPaint', bevel=0.02)
    ng.tube(pivot + Vector((-0.05, 0, -0.15)), pivot + Vector((-1.05, 0, 0.12)), 0.035, 'GearPaint', n=10)     # drag strut, forward
    ng.box(pivot + dirv * 0.75 + Vector((0.16, 0, 0)), (0.05, 0.42, 0.95), 'BellyPaint', rot=Matrix.Rotation(-rk, 3, 'Y'), bevel=0.01)   # leg door
    for s in (1, -1):
        tyre(ng, axle + Vector((0, s * P['nose_wheel_pitch'] / 2, 0)), P['nose_tyre_d'], P['nose_tyre_w'])
    # Two forward doors under the bay (x 2.75-5.0), shut while the gear is down. Each is a slab
    # following the fuselage's underside, hinged on its outer edge at y +-0.52.
    dx0, dx1, dy0, dy1 = 2.75, 5.0, 0.03, 0.52
    for s, nm in ((1, 'R'), (-1, 'L')):
        h0, h1 = under(dx0, dy1, 0.01), under(dx1, dy1, 0.01)
        b = K.bone(f'NoseDoor_{nm}', 'Root', (h0.x, s * h0.y, h0.z), (h1 - h0).normalized() * Vector((1, s, 1)))
        d = K.part(f'NoseDoor_{nm}', b)
        rings = []
        for x in [dx0 + (dx1 - dx0) * i / 14 for i in range(15)]:
            ys = [dy0 + (dy1 - dy0) * j / 6 for j in range(7)]
            pts = [under(x, y, 0.01) for y in ys] + [under(x, y, -0.02) for y in reversed(ys)]
            rings.append(d.verts([Vector((q.x, s * q.y, q.z)) for q in pts]))
        d.grid(rings, 'Paint', uv=lambda i, k: (0.0, 0.02))
        d.ngon(rings[0], 'Paint', flip=True); d.ngon(rings[-1], 'Paint')
        if s < 0:
            bmesh.ops.reverse_faces(d.bm, faces=d.bm.faces[:])

    # Main gear: vertical leg at y +-3.795 from the axle up to the trunnion in the wing, folding side
    # stay inboard, drag strut forward, twin wheels 0.927 m apart. Retracts inboard 80.5 degrees.
    for s, nm in ((1, 'R'), (-1, 'L')):
        gx, gy = P['main_gear_x'], s * P['main_track'] / 2
        trunnion = Vector((gx, gy, P['main_trunnion_z']))
        K.bone(f'MainGear_{nm}', 'Root', trunnion, (1, 0, 0))
        mg = K.part(f'MainGear_{nm}', f'MainGear_{nm}')
        axle = Vector((gx, gy, P['main_axle_z']))
        piston_top = axle + Vector((0, 0, 0.85))
        mg.tube(trunnion + Vector((0, 0, 0.1)), piston_top + Vector((0, 0, 0.05)), 0.15, 'GearPaint', n=20)
        mg.tube(piston_top + Vector((0, 0, 0.08)), axle + Vector((0, 0, 0.1)), 0.10, 'Chrome', n=18)
        mg.tube(Vector((gx, gy, 1.75)), Vector((gx, s * 2.35, 2.55)), 0.055, 'GearPaint', n=10)        # side stay
        mg.tube(trunnion + Vector((-1.0, 0, 0.05)), trunnion + Vector((-0.05, 0, -0.95)), 0.06, 'GearPaint', n=10)   # drag strut
        mg.box(piston_top + Vector((0.2, 0, -0.25)), (0.05, 0.12, 0.5), 'GearPaint', rot=Matrix.Rotation(0.35, 3, 'Y'), bevel=0.015)
        mg.box(piston_top + Vector((0.2, 0, -0.65)), (0.05, 0.12, 0.45), 'GearPaint', rot=Matrix.Rotation(-0.35, 3, 'Y'), bevel=0.015)
        mg.tube(axle + Vector((0, -P['wheel_pitch'] / 2 - 0.1, 0)), axle + Vector((0, P['wheel_pitch'] / 2 + 0.1, 0)), 0.07, 'GearPaint', n=12)
        for k in (1, -1):
            tyre(mg, axle + Vector((0, k * P['wheel_pitch'] / 2, 0)), P['main_tyre_d'], P['main_tyre_w'])
        # Hinged fairing on the leg's outer side; it closes the slot in the wing's lower surface.
        zt = trunnion.z - 0.1
        mg.box((gx + 0.05, gy + s * 0.2, (zt + piston_top.z) / 2), (0.75, 0.04, zt - piston_top.z), 'WingPaint', bevel=0.015)
        # Main gear door in the belly fairing, x 16.36-18.19, hinged near the centreline and 1.76 m
        # wide; it opens down 84 degrees while the gear moves and is shut when the gear is down or up.
        x0, x1 = P['main_door_x']
        hy = P['main_door_hinge_y']
        b = K.bone(f'MainDoor_{nm}', 'Root', (x0, s * hy, P['fus_keel'] - 0.155), (1, 0, 0))
        d = K.part(f'MainDoor_{nm}', b)
        # A curved slab on the fairing's underside (flat 1.66 bottom, superellipse sides).
        def belly(y, off):
            e, w, zb = 4.2, HW + 0.16, P['fus_keel'] - 0.14
            sn = min(0.999, (y / w) ** (e / 2))
            return ZM - (ZM - zb) * (1 - sn * sn) ** (1 / e) - off
        ys = [hy + (P['main_door_w'] - 0.45) * j / 8 for j in range(9)]
        rings = []
        for x in [x0 + (x1 - x0) * i / 6 for i in range(7)]:
            pts = [(x, y, belly(y, 0.012)) for y in ys] + [(x, y, belly(y, -0.025)) for y in reversed(ys)]
            rings.append(d.verts([Vector((q[0], s * q[1], q[2])) for q in pts]))
        d.grid(rings, 'BellyPaint', uv=lambda i, k: (0, 0))
        d.ngon(rings[0], 'BellyPaint', flip=True); d.ngon(rings[-1], 'BellyPaint')
        if s < 0:
            bmesh.ops.reverse_faces(d.bm, faces=d.bm.faces[:])


# ====================================================================== textures
def paint_textures():
    """Fuselage livery (base colour and an ORM map: occlusion, roughness, metal) painted in the
    fuselage's UV space: u along the length, v round from the keel. An original house scheme: white
    upper body, a deep teal belly below a thin amber pinstripe, teal fin."""
    W, H = 8192, 2048
    col = np.ones((H, W, 3), np.float32) * np.array([0.93, 0.94, 0.95], np.float32)
    orm = np.zeros((H, W, 3), np.float32); orm[..., 0] = 1.0; orm[..., 1] = 0.32; orm[..., 2] = 0.0
    u = (np.arange(W) + 0.5) / W
    v = (np.arange(H) + 0.5) / H
    xs = u * L
    th = (v * 2 - 1) * math.pi        # -pi .. pi, 0 = crown
    X, TH = np.meshgrid(xs, th)
    secs = [section(x) for x in xs]
    zt = np.array([q[1] for q in secs]); zb = np.array([q[2] for q in secs]); zm = np.array([q[3] for q in secs])
    hw = np.array([q[0] for q in secs])
    C = np.cos(TH)
    Z = np.where(C >= 0, zm + (zt - zm) * C, zm + (zm - zb) * C)
    Y = np.sin(TH) * hw
    side = np.sign(np.sin(TH))
    # Belly: deep teal below a line that runs at z 3.05 along the cabin, sweeps up to the nose tip
    # and rises gently along the tail cone.
    teal = (0.02, 0.27, 0.30)
    line = np.interp(X, [0.0, 1.2, 4.0, 26.0, 37.6], [3.14, 2.95, 3.05, 3.05, 4.95])
    col[Z < line] = teal
    amber = (0.95, 0.55, 0.10)
    pin = (Z >= line + 0.04) & (Z < line + 0.10) & (X > 1.6)
    col[pin] = amber
    # Cabin windows: rounded rectangles in two groups, plus one in each overwing exit.
    wz = P['window_z']
    win = np.zeros((H, W), bool)
    wx = [x0 + k * P['window_pitch'] for x0, n in P['window_groups'] for k in range(n)] + [e[1] for e in P['exits']]
    for x in wx:
        m = np.abs(X - x) < 0.2
        dx = (X[m] - x) / (P['window_w'] / 2); dz = (Z[m] - wz) / (P['window_h'] / 2)
        win[m] |= (np.abs(dx) ** 3 + np.abs(dz) ** 3 < 1)
    win &= np.abs(Y) > 1.0
    col[win] = (0.05, 0.06, 0.08); orm[win, 1] = 0.08; orm[win, 2] = 0.6
    def outline(x0, x1, z0, z1, wpx=0.016):
        inside = (X > x0) & (X < x1) & (Z > z0) & (Z < z1)
        inner = (X > x0 + wpx) & (X < x1 - wpx) & (Z > z0 + wpx) & (Z < z1 - wpx)
        return inside & ~inner & (np.abs(Y) > 0.8)
    for _, dx, dw, dh, sill in P['doors']:
        m = outline(dx - dw / 2, dx + dw / 2, sill, sill + dh)
        col[m] = col[m] * 0.45
        dwm = (((X - dx) / 0.1) ** 2 + ((Z - (wz + 0.12)) / 0.14) ** 2 < 1) & (np.abs(Y) > 1.0)
        col[dwm] = (0.05, 0.06, 0.08); orm[dwm, 1] = 0.08
    for _, dx, dw, dh, sill in P['exits']:
        m = outline(dx - dw / 2, dx + dw / 2, sill, sill + dh, 0.012)
        col[m] = col[m] * 0.5
    for _, dx, dw, dh, sill in P['cargo_doors']:
        m = outline(dx - dw / 2, dx + dw / 2, sill, sill + dh) & (side > 0)
        col[m] = col[m] * 0.5
    # Flight-deck windows in side view (x, z), from the AC side view: windscreen panes on the nose
    # curve, then the sliding window and the fixed rear side window. Tops raised 0.07 m over the
    # drawing so they clear the published eye height (4.56 m, AC 4-4-0) by about 0.15 m.
    def quad(pts):
        inside = np.ones_like(X, bool)
        n = len(pts)
        for i in range(n):
            (x0, z0), (x1, z1) = pts[i], pts[(i + 1) % n]
            inside &= ((x1 - x0) * (Z - z0) - (z1 - z0) * (X - x0)) >= 0
        return inside
    panes = [
        [(1.20, 4.18), (1.76, 4.23), (2.08, 4.70), (1.72, 4.68)],      # windscreen
        [(1.84, 4.22), (2.44, 4.14), (2.44, 4.71), (2.14, 4.71)],      # sliding window
        [(2.51, 4.13), (3.14, 4.15), (3.14, 4.62), (3.05, 4.71), (2.51, 4.71)],   # fixed side window
    ]
    for pts in panes:
        m = quad(pts) & (np.abs(Y) > 0.06)
        col[m] = (0.04, 0.05, 0.07); orm[m, 1] = 0.05; orm[m, 2] = 0.75
    # Nose radome a touch greyer above the belly colour.
    rad = (X < 1.1) & (Z >= line)
    col[rad] = col[rad] * 0.96
    def save(arr, name):
        img = bpy.data.images.new(name, W, H, alpha=False, float_buffer=False)
        # Blender's pixel buffer starts at the bottom row, which is v = 0 here, so no flip (a flip would
        # mirror the livery left to right and put the cargo doors on the left).
        rgba = np.concatenate([arr, np.ones((H, W, 1), np.float32)], axis=2)
        img.pixels.foreach_set(rgba.ravel())
        img.filepath_raw = str(OUT / f'{name}.png'); img.file_format = 'PNG'
        if name.endswith('ORM'): img.colorspace_settings.name = 'Non-Color'
        img.save()
        return OUT / f'{name}.png'
    return save(col, 'T_A320_Fuselage_BC'), save(orm, 'T_A320_Fuselage_ORM')


# ====================================================================== animation clips
def build_animations(K):
    """Clips keyed by position (frame 0 = stowed / down, frame 100 = fully deployed / up), so the
    game scrubs them with the flap lever, speedbrake lever and gear travel."""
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
    track = Vector((1, 0, -0.10)).normalized()

    def flaps(p):
        """p = flap angle / 40. Slats follow the flap angle through the A320's configurations:
        1 (slats 18, flaps 0-10), 2 (22/15), 3 (22/20), FULL (27/40)."""
        f = 40 * p
        sl = interp(f, [0, 10, 15, 20, 40], [0, 18, 22, 22, 27])
        fowler = smoothstep(0.0, 0.55, p)
        pose = {
            'FlapIn_R': rigid(axis('FlapIn_R'), f, head('FlapIn_R'), track * 0.95 * fowler),
            'FlapOut_R': rigid(axis('FlapOut_R'), f, head('FlapOut_R'), track * 0.75 * fowler),
        }
        k = sl / 27
        for s in slats:
            n = f'{s}_R'
            move = Vector((-0.30 * k, 0, -0.16 * k))
            pose[n] = rigid(axis(n), -sl, head(n), move)
        return both(pose)

    def spoilers(p):
        """p = speedbrake lever, all spoilers up to 50 degrees."""
        return both({f'Spoiler{i + 1}_R': rigid(axis(f'Spoiler{i + 1}_R'), -50 * p, head(f'Spoiler{i + 1}_R'))
                     for i in range(len(P['spoilers']))})

    def gear(p):
        """p = gear travel, 0 down and locked, 1 up and locked. Doors open, legs retract (mains
        inboard 80.5 degrees, nose forward 92), doors close."""
        door = smoothstep(0.0, 0.15, p) * (1 - smoothstep(0.85, 1.0, p))
        leg = smoothstep(0.12, 0.88, p)
        return both({
            'MainDoor_R': rigid((1, 0, 0), -84 * door, head('MainDoor_R')),
            'MainGear_R': rigid((1, 0, 0), -80.5 * leg, head('MainGear_R')),
            'NoseDoor_R': rigid(axis('NoseDoor_R'), 90 * door, head('NoseDoor_R')),
            'NoseGear': rigid((0, 1, 0), 92 * leg, head('NoseGear')),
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

    K.action('Flaps', flaps)
    K.action('Spoilers', spoilers, samples=4)
    K.action('Gear', gear)
    K.action('AileronL', aileron(-1), samples=4)
    K.action('AileronR', aileron(1), samples=4)
    K.action('Elevator', elevator, samples=4)
    K.action('Rudder', rudder, samples=4)
    K.action('Fans', fans, samples=24)


# ====================================================================== report
def report(K):
    """Prints the positions the game needs (lights, gear, windows, flight deck) in the build frame."""
    tip_z = wing_point(TIP, 0.3, 0.0).z
    nav = (P['fence_x'][0] + 0.05, TIP + 0.06, tip_z + 0.02)
    strobe = (P['fence_x'][1] - 0.02, TIP + 0.06, tip_z)
    print('REPORT nose axle', (P['nose_gear_x'], 0, P['nose_axle_z']), 'd', P['nose_tyre_d'])
    print('REPORT main axle', (P['main_gear_x'], P['main_track'] / 2, P['main_axle_z']), 'd', P['main_tyre_d'],
          'wheels at y +-', P['main_track'] / 2 - P['wheel_pitch'] / 2, P['main_track'] / 2 + P['wheel_pitch'] / 2)
    print('REPORT nav R', nav, 'L', (nav[0], -nav[1], nav[2]))
    print('REPORT strobe wing R', strobe)
    end = (L + 0.02, 0.0, (_tlo[-1] + _tup[-1]) / 2)
    print('REPORT tail', end)
    print('REPORT beacon top', (14.6, 0, P['fus_crown'] + 0.08), 'bottom', (17.0, 0, P['fus_keel'] - 0.14 - 0.08))
    le, c, _, _ = wing_frame(2.75)
    print('REPORT landing light', (le.x + 0.25 * c, 2.75, wing_point(2.75, 0.25, lower_z(2.75, 0.25)).z - 0.02))
    print('REPORT captain eye (AC 4-4-0)', (2.41, -0.53, 4.56))
    print('REPORT window y at z', P['window_z'], surface_y(10.0, P['window_z']))
    print('REPORT sections')
    for i in range(12):
        x = 0.5 * i
        w, zt, zb, zm = section(x)
        print(f'REPORT  x {x:4.1f} crown {zt:5.2f} keel {zb:5.2f} halfw {w:4.2f}')


# ====================================================================== build
def main():
    bc, orm = paint_textures()
    K = kit.Kit('A320_200')
    K.material('Paint', base=(1, 1, 1), rough=0.32, metal=0.0, tex=bc, orm=orm)
    K.material('WingPaint', base=(0.72, 0.74, 0.77), rough=0.4, metal=0.15)
    # Flat colours are linear; the texture's teal (0.02, 0.27, 0.30) is sRGB.
    K.material('TailPaint', base=(0.0015, 0.06, 0.074), rough=0.3, metal=0.0)
    K.material('BellyPaint', base=(0.0015, 0.06, 0.074), rough=0.32, metal=0.0)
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
    build_fuselage(K)
    build_fairing(K)
    build_wings(K)
    build_engines(K)
    build_tail(K)
    build_gear(K)
    report(K)
    # Frame (x aft, y right, z up) -> Blender (x forward, y left, z up), origin at the nose tip.
    to_blender = lambda p: Vector((-p.x, -p.y, p.z))
    K.build(to_blender)
    build_animations(K)
    K.export(OUT)
    bpy.ops.wm.save_as_mainfile(filepath=str(OUT / 'A320_200.blend'))
    tris = sum(sum(len(p.vertices) - 2 for p in o.data.polygons) for o in K.objs)
    print(f'A320-200: {len(K.objs)} parts, {len(K.bones)} bones, {tris} triangles')


main()
