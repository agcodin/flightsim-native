"""The 777-300ER's textures: fuselage, wings (upper and lower), horizontal stabiliser, fin and
nacelles, each a base colour, an occlusion/roughness/metal map and a normal map, painted from the
builder's own geometry so every line sits where the model's parts are.

The livery is an original one for this sim (navy and sky blue, a compass star on the fin), not any
airline's. Panel lines, door and window positions follow Boeing's airport planning document and
photographs; their exact layout is typical rather than measured.

paint_all(B) takes the build script's globals (section, wing_frame, P, ...) and returns
{material name: {'BC': path, 'ORM': path, 'N': path}}.
"""
import math
import numpy as np
import livery
from livery import WHITE, WING_GREY, WING_LOWER, BARE, wing_paint, Tex, fill, stroke, rrect, ellipse, superellipse, polygon, value_noise, fbm, F

NAVY = (0.035, 0.105, 0.26)
SKY = (0.20, 0.53, 0.85)
BELLY = (0.75, 0.765, 0.78)
GLASS = (0.04, 0.05, 0.065)

# The texture windows the builder's planar UVs use (metres in the build frame).
WING_WIN = (23.0, 51.0, 33.0)          # x from, x to, |y| to
STAB_WIN = (62.0, 74.5, 11.0)
FIN_WIN = (58.0, 74.5, 7.0, 19.2)      # x from, x to, z from, z to


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def fuselage(B, out):
    section, P, L, ZC = B['section'], B['P'], B['L'], B['ZC']
    W, H = 8192, 2048
    u = (np.arange(W, dtype=F) + 0.5) / W
    v = (np.arange(H, dtype=F) + 0.5) / H
    xs = u * L
    secs = np.array([section(float(x)) for x in xs], F)
    hw, zt, zb, zm = (secs[:, i][None, :] for i in range(4))
    th = (v * 2 * np.pi - np.pi)[:, None]
    C, S = np.cos(th), np.sin(th)
    X = np.broadcast_to(xs[None, :], (H, W))
    Z = np.where(C >= 0, zm + (zt - zm) * C, zm + (zm - zb) * C).astype(F)
    Y = (S * hw).astype(F)
    gZ, gY = np.gradient(Z, axis=0), np.gradient(Y, axis=0)
    dv = (np.hypot(gZ, gY) + 1e-5).astype(F)       # metres per row, round the section
    du = L / W                                      # metres per column, along it
    aaz = (np.abs(gZ) + 1e-5).astype(F)
    aa = np.maximum(du, aaz)
    A = np.cumsum(dv, axis=0)
    A = np.abs(A - A[H // 2][None, :])              # arc length from the crown, either side
    right = (S > 0)                                  # (H, 1)
    del gZ, gY
    cols = lambda x0, x1: slice(max(0, int(x0 / du)), min(W, int(x1 / du) + 2))

    t = Tex(W, H, WHITE, rough=0.24)
    # Paint isn't perfectly even: a little roughness and shade variation over metres.
    n = fbm(X, A, 4.0, 3, seed=3)
    t.rough += (n - 0.5) * 0.08
    t.col *= (0.985 + 0.03 * n)[..., None]
    del n
    # Belly in light grey below the wing root line.
    t.paint(fill(Z - (ZC - 1.62), aaz), BELLY, rough=0.32)

    # The navy band under the windows, which sweeps up the tail cone into the fin, with a sky-blue
    # pinstripe under it. It starts as a point just behind the flight deck.
    taper = smooth(8.6, 11.2, X)
    zlo = ZC - 0.34 + 1.05 * smooth(47.0, 71.0, X)
    zhi = ZC - 0.07 + 3.3 * smooth(47.0, 67.0, X) ** 1.4
    zmid = 0.5 * (zlo + np.minimum(zhi, ZC + 0.5))
    lo = zmid - (zmid - zlo) * taper
    hi = zmid + (zhi - zmid) * taper
    band = np.maximum(lo - Z, Z - hi)
    band = np.where(X < 8.6, 1.0, band)
    t.paint(fill(band, aaz), NAVY, rough=0.2)
    pin = np.abs(Z - (lo - 0.105)) - 0.032 * taper
    pin = np.where(X < 9.0, 1.0, pin)
    t.paint(fill(pin, aaz), SKY, rough=0.2)
    del taper, zlo, zhi, zmid, lo, hi, band, pin

    # Titles above the windows on both sides, and the registration on the aft lower fuselage, laid
    # out along the skin (arc length) so they keep their proportions on the curve.
    def text(txt, x0, a_base, cap, color, font='/System/Library/Fonts/Supplemental/Arial Black.ttf', spacing=1.0):
        tris, w = livery.text_shapes(txt, font, spacing)
        cs = cols(x0 - 0.1, x0 + w * cap + 0.1)
        mid = (cs.start + cs.stop) // 2
        for sgn in (-1, 1):
            rows = np.nonzero((right[:, 0] if sgn > 0 else ~right[:, 0]) &
                              (A[:, mid] > a_base - cap * 1.3) & (A[:, mid] < a_base + cap * 0.4))[0]
            rs = slice(rows.min(), rows.max() + 1)
            lx = (xs[cs] - x0) / cap if sgn < 0 else (x0 + w * cap - xs[cs]) / cap
            lz = (a_base - A[rs, mid]) / cap
            t.paint(livery.text_cover(lx, lz, tris), color, rough=0.2, height=0.00008, sub=(rs, cs))
    arc_at = lambda z: math.acos(max(-1.0, min(1.0, (z - ZC) / B['R']))) * B['R']
    text('FLIGHTSIM', 13.2, arc_at(6.72), 0.92, NAVY, spacing=1.08)
    text('FS-777X', 50.0, arc_at(4.55), 0.36, (0.14, 0.15, 0.17), font='/System/Library/Fonts/Supplemental/Arial Bold.ttf')

    # Panel lines: skin splices round the fuselage, lap joints along it, and the faint rivet rows
    # of the frames between the windows.
    for xc in (2.1, 5.2, 9.3, 14.6, 20.4, 26.2, 31.1, 36.9, 42.8, 49.0, 54.6, 59.4, 63.8, 67.6, 70.8):
        cs = cols(xc - 0.05, xc + 0.05)
        t.paint(stroke(X[:, cs] - xc, 0.005, du), mul=0.80, height=-0.0005, sub=(slice(None), cs))
    lap = np.zeros((H, W), F)
    for zl in (ZC + 2.55, ZC + 1.30, ZC - 0.95, ZC - 2.05):
        lap = np.maximum(lap, stroke(Z - zl, 0.0045, aaz))
        lap = np.maximum(lap, 0.25 * stroke(Z - zl - 0.022, 0.003, aaz))
    lap *= smooth(5.0, 6.0, X) * (1 - smooth(66.0, 67.0, X))
    t.paint(lap, mul=0.82, height=-0.0004)
    del lap
    x = 6.0
    while x < 68.0:
        cs = cols(x - 0.03, x + 0.03)
        t.paint(stroke(X[:, cs] - x, 0.0025, du), mul=0.965, height=-0.0001, sub=(slice(None), cs))
        x += P['window_pitch']
    # The radome, a shade off the fuselage's white and a little rougher.
    cs = cols(0, 2.3)
    t.paint(fill(X[:, cs] - 2.1, du), (0.83, 0.835, 0.84), rough=0.3, sub=(slice(None), cs))

    # Doors (both sides): the gap round each, the seal line inside it, its window and handle.
    wz = P['window_z']
    for _, dx, dw, dh in P['doors']:
        z0 = P['door_sill']
        cs = cols(dx - dw / 2 - 0.1, dx + dw / 2 + 0.1)
        sub = (slice(None), cs)
        Xs, Zs, As = X[sub], Z[sub], aa[sub]
        sd = rrect(Xs, Zs, dx, z0 + dh / 2, dw / 2, dh / 2, 0.17)
        t.paint(stroke(sd, 0.014, As), mul=0.3, height=-0.0015, sub=sub)
        t.paint(stroke(sd + 0.055, 0.005, As), mul=0.88, height=-0.0003, sub=sub)
        win = superellipse(Xs, Zs, dx, wz + 0.12, 0.115, 0.16, 2.6)
        t.paint(fill(win, As), GLASS, rough=0.05, height=-0.0015, sub=sub)
        t.paint(stroke(win - 0.02, 0.03, As), mul=0.8, sub=sub)
        hd = rrect(Xs, Zs, dx + 0.18, z0 + 1.02, 0.14, 0.045, 0.02)
        t.paint(fill(hd, As), mul=0.72, height=-0.0006, sub=sub)
        t.paint(stroke(hd, 0.006, As), mul=0.5, sub=sub)
    # Cargo doors, right side only.
    for _, dx, dw, dh, sill in P['cargo_doors']:
        cs = cols(dx - dw / 2 - 0.1, dx + dw / 2 + 0.1)
        sub = (slice(None), cs)
        Xs, Zs, As, side = X[sub], Z[sub], aa[sub], right.astype(F)
        sd = rrect(Xs, Zs, dx, sill + dh / 2, dw / 2, dh / 2, 0.12)
        t.paint(stroke(sd, 0.014, As) * side, mul=0.3, height=-0.0015, sub=sub)
        for hx in (dx - dw * 0.25, dx + dw * 0.25):
            hd = rrect(Xs, Zs, hx, sill + 0.22, 0.12, 0.05, 0.02)
            t.paint(stroke(hd, 0.006, As) * side, mul=0.5, height=-0.0004, sub=sub)

    # Cabin windows: dark glass, slightly recessed, in a grey reveal.
    doors_x = [(dx, dw) for _, dx, dw, _ in P['doors']]
    x = P['window_x'][0]
    while x < P['window_x'][1]:
        if not any(abs(x - dx) < dw / 2 + 0.6 for dx, dw in doors_x):
            cs = cols(x - 0.2, x + 0.2)
            sub = (slice(None), cs)
            sd = superellipse(X[sub], Z[sub], x, wz, P['window_w'] / 2, P['window_h'] / 2, 3.2)
            t.paint(fill(sd, aa[sub]), GLASS, rough=0.04, metal=0.0, height=-0.002, sub=sub)
            t.paint(stroke(sd - 0.018, 0.026, aa[sub]), mul=0.8, height=0.0003, sub=sub)
        x += P['window_pitch']

    # Flight deck windows. The front panes face forward, so they are laid out as seen from ahead
    # (|y|, z); the side windows face sideways and are laid out in side view (x, z).
    cs = cols(0.0, 3.3)
    sub = (slice(None), cs)
    Xs, Zs, AY, As = X[sub], Z[sub], np.abs(Y[sub]), aa[sub]
    edge = 0.98 - 0.30 * np.clip((Zs - 6.12) / 0.62, 0, 1)
    front = np.maximum.reduce([0.07 - AY, AY - edge, 6.12 - Zs, Zs - (6.74 - 0.03 * AY), Xs - 2.3])
    side1 = np.maximum(polygon(Xs, Zs, [(1.0, 6.13), (2.46, 6.15), (2.46, 6.76), (1.0, 6.80)]), edge + 0.10 - AY)
    side2 = polygon(Xs, Zs, [(2.55, 6.15), (3.05, 6.17), (2.98, 6.66), (2.55, 6.75)])
    deck = np.minimum.reduce([front, side1, side2])
    aad = np.maximum(As, np.abs(np.gradient(AY, axis=0)) + 1e-5)
    # Only behind the radome's tip, where the section has a real width.
    away = smooth(0.6, 0.9, Xs)
    t.paint(stroke(deck - 0.018, 0.03, aad) * away, (0.1, 0.105, 0.11), rough=0.45, sub=sub)
    t.paint(fill(deck, aad) * away, GLASS, rough=0.03, metal=0.0, sub=sub)
    # Static ports and their plates, just behind the flight deck on both sides.
    cs = cols(7.9, 8.8)
    sub = (slice(None), cs)
    for zp in (5.18, 5.52):
        sd = rrect(X[sub], Z[sub], 8.35, zp, 0.11, 0.07, 0.03)
        t.paint(stroke(sd, 0.006, aa[sub]), mul=0.75, height=-0.0003, sub=sub)
        t.paint(fill(ellipse(X[sub], Z[sub], 8.35, zp, 0.018, 0.018), aa[sub]), (0.2, 0.2, 0.22), sub=sub)

    # Weathering: grime streaks on the belly behind the wing, soot round the APU exhaust, a little
    # dirt along the lower lobe.
    cs = cols(36.0, L)
    sub = (slice(None), cs)
    streak = value_noise(X[sub] / 20.0, A[sub], 0.12, seed=7)
    low = smooth(ZC - 0.8, ZC - 2.6, Z[sub])
    t.paint(low * smooth(36.0, 48.0, X[sub]) * (0.3 + 0.7 * streak), mul=0.94, rough=0.4, sub=sub)
    soot = smooth(70.0, 73.0, X[sub]) * (0.5 + 0.5 * fbm(X[sub], A[sub], 0.6, 3, seed=9))
    t.paint(soot, mul=0.45, rough=0.6, sub=sub)
    del streak, low, soot
    paths = t.save(out, 'T_777_Fuselage', du, dv, bump=5.0)
    del t
    return paths


def wing_geom(B, ys):
    """Leading edge x, chord and rear spar chord fraction for each |y| (arrays)."""
    le = np.interp(ys, B['_wy'], B['_wle']).astype(F)
    te = np.interp(ys, B['_wy'], B['_wte']).astype(F)
    rs = np.array([B['rear_spar'](max(float(y), B['P']['sob_y'])) for y in ys], F)
    return le, te - le, rs


def wings(B, out):
    x0, x1, y1 = WING_WIN
    N = 4096
    xs = (x0 + (np.arange(N, dtype=F) + 0.5) / N * (x1 - x0)).astype(F)
    ys = ((np.arange(N, dtype=F) + 0.5) / N * y1).astype(F)
    du, dv = (x1 - x0) / N, y1 / N
    le, ch, rs = wing_geom(B, ys)
    X = np.broadcast_to(xs[None, :], (N, N))
    Yw = np.broadcast_to(ys[:, None], (N, N))
    LE, CH, RS = le[:, None], ch[:, None], rs[:, None]
    uc = (X - LE) / CH
    on = ((uc > -0.02) & (uc < 1.02) & (Yw > 2.8)).astype(F)
    box = ((uc > 0.15) & (uc < RS)).astype(F) * on
    rib = np.mod(Yw - 3.1, 0.62)
    rib = np.minimum(rib, 0.62 - rib)
    streaks = value_noise(X / 5.0, Yw, 0.4, seed=11)
    paths = {}
    for name, lower in (('WingUpper', False), ('WingLower', True)):
        t = Tex(N, N, WING_LOWER if lower else WING_GREY, rough=0.44 if lower else 0.4, metal=0.04)
        n = fbm(X, Yw, 3.0, 3, seed=21 + lower)
        t.rough += (n - 0.5) * 0.08
        t.col *= (0.985 + 0.03 * n)[..., None]
        wing_paint(t, lower, uc, CH, RS, Yw, du, dv, on, 3.1, (8.7, 11.0, 16.0, 22.7, 27.3), B['P']['spoilers'])
        # Bare aluminium leading edge (the slats and the fixed edge ahead of the front spar).
        t.paint(fill((uc - 0.125) * CH, du), BARE, metal=1.0, rough=0.3)
        # Spars, skin joints, rib rows and the panel joints at the planform's breaks.
        for f_, w_, m_, h_ in ((0.15, 0.006, 0.8, -0.0006), (0.34, 0.004, 0.9, -0.0003), (0.53, 0.004, 0.9, -0.0003)):
            t.paint(stroke((uc - f_) * CH, w_, du) * on, mul=m_, height=h_)
        t.paint(stroke((uc - (RS - 0.004)) * CH, 0.006, du) * on, mul=0.78, height=-0.0006)
        t.paint(stroke(rib, 0.003, dv) * box, mul=0.975, height=-0.0001)
        for yj in (8.7, 11.0, 16.0, 22.7, 27.3):
            t.paint(stroke(Yw - yj, 0.005, dv) * box, mul=0.82, height=-0.0005)
        if not lower:
            # Walkway over the inboard wing: a black outline round a rougher, darker area.
            y0, y1w = 3.7, 8.3
            wk = np.maximum.reduce([y0 - Yw, Yw - y1w, (0.20 - uc) * CH, (uc - 0.58) * CH])
            t.paint(fill(wk, du), mul=0.93, rough=0.62)
            t.paint(stroke(wk, 0.035, du), (0.06, 0.06, 0.07), rough=0.5)
            t.paint(on * streaks, mul=0.96)
        else:
            # Fuel tank access doors along the lower skin, clear of the pylon.
            for yd in np.arange(4.2, 28.6, 1.22):
                if 8.3 < yd < 11.0:
                    continue
                k = int(yd / dv)
                rows = slice(max(0, k - 40), min(N, k + 40))
                cx = le[k] + 0.42 * ch[k]
                cs = slice(max(0, int((cx - x0 - 0.5) / du)), min(N, int((cx - x0 + 0.5) / du)))
                sub = (rows, cs)
                sd = ellipse(X[sub], Yw[sub], cx, yd, 0.27, 0.17)
                t.paint(stroke(sd, 0.008, du), mul=0.55, height=-0.0008, sub=sub)
                t.paint(stroke(sd - 0.035, 0.003, du), mul=0.9, height=-0.0001, sub=sub)
            # Exhaust staining on the flaps behind each engine.
            soot = smooth(34.0, 37.5, X) * (1 - smooth(1.0, 2.2, np.abs(Yw - B['P']['eng_y']))) * (0.5 + 0.5 * streaks)
            t.paint(soot * on, mul=0.72, rough=0.55)
            t.paint(on * streaks, mul=0.95)
        paths[name] = t.save(out, f'T_777_{name}', du, dv, bump=4.0)
        del t
    return paths


def stab(B, out):
    P = B['P']
    x0, x1, y1 = STAB_WIN
    N = 2048
    xs = (x0 + (np.arange(N, dtype=F) + 0.5) / N * (x1 - x0)).astype(F)
    ys = ((np.arange(N, dtype=F) + 0.5) / N * y1).astype(F)
    du, dv = (x1 - x0) / N, y1 / N
    hy = [r[0] for r in P['hs_stations']]
    le = np.interp(ys, hy, [r[1] for r in P['hs_stations']])[:, None]
    te = np.interp(ys, hy, [r[2] for r in P['hs_stations']])[:, None]
    CH = te - le
    X = np.broadcast_to(xs[None, :], (N, N))
    Yw = np.broadcast_to(ys[:, None], (N, N))
    uc = (X - le) / CH
    t = Tex(N, N, WING_GREY, rough=0.4, metal=0.04)
    t.paint(fill((uc - 0.08) * CH, du), BARE, metal=1.0, rough=0.3)
    for f_ in (0.12, 0.70, 1 - P['elevator'] - 0.005):
        t.paint(stroke((uc - f_) * CH, 0.005, du), mul=0.8, height=-0.0005)
    rib = np.mod(Yw, 0.5)
    rib = np.minimum(rib, 0.5 - rib)
    t.paint(stroke(rib, 0.003, dv) * ((uc > 0.12) & (uc < 0.7)), mul=0.975, height=-0.0001)
    return t.save(out, 'T_777_Stab', du, dv, bump=4.0)


def fin(B, out):
    x0, x1, z0, z1 = FIN_WIN
    N = 4096
    xs = (x0 + (np.arange(N, dtype=F) + 0.5) / N * (x1 - x0)).astype(F)
    zs = (z0 + (np.arange(N, dtype=F) + 0.5) / N * (z1 - z0)).astype(F)
    du, dv = (x1 - x0) / N, (z1 - z0) / N
    X = np.broadcast_to(xs[None, :], (N, N))
    Z = np.broadcast_to(zs[:, None], (N, N))
    aa = max(du, dv)
    t = Tex(N, N, NAVY, rough=0.2)
    n = fbm(X, Z, 3.0, 3, seed=31)
    t.rough += (n - 0.5) * 0.06
    # A sky-blue field in the upper aft part of the fin, cut by a white arc.
    d = np.hypot(X - 80.0, Z - 24.0)
    t.paint(fill(d - 17.0, aa), SKY, rough=0.2)
    t.paint(stroke(d - 17.32, 0.5, aa), WHITE, rough=0.2)
    # The compass star, white in a thin sky-blue ring, on the navy.
    cx, cz = 63.7, 11.3
    pts = []
    for k in range(16):
        r = (1.35 if k % 4 == 0 else 0.62) if k % 2 == 0 else 0.30
        a = math.pi / 2 + k * math.pi / 8
        pts.append((cx + r * math.cos(a), cz + r * math.sin(a)))
    star = polygon(X, Z, pts)
    t.paint(stroke(np.hypot(X - cx, Z - cz) - 0.92, 0.07, aa), SKY, rough=0.2)
    t.paint(fill(star, aa), WHITE, rough=0.2)
    # Rudder hinge line and a few rib rows.
    P = B['P']
    fz = [r[0] for r in P['fin_stations']]
    le = np.interp(zs, fz, [r[1] for r in P['fin_stations']])[:, None]
    te = np.interp(zs, fz, [r[2] for r in P['fin_stations']])[:, None]
    uc = (X - le) / (te - le)
    t.paint(stroke((uc - (1 - P['rudder'] - 0.005)) * (te - le), 0.005, du) * (Z > P['rudder_z0']), mul=0.75, height=-0.0005)
    t.paint(stroke((uc - 0.12) * (te - le), 0.004, du), mul=0.85, height=-0.0004)
    return t.save(out, 'T_777_Fin', du, dv, bump=4.0)


def nacelle(B, out):
    """In the nacelle's own UVs: u round from the top, v along the outer cowl's profile path."""
    prof = B['nacelle_outer']()
    s_ = np.array([p[0] for p in prof], F)
    r_ = np.array([p[1] for p in prof], F)
    acc = np.concatenate([[0.0], np.cumsum(np.abs(np.diff(s_)) + np.abs(np.diff(r_)))]).astype(F)
    frac = acc / acc[-1]
    W, H = 4096, 2048
    uu = (np.arange(W, dtype=F) + 0.5) / W
    vv = (np.arange(H, dtype=F) + 0.5) / H
    Srow = np.interp(vv, frac, s_).astype(F)
    Rrow = np.interp(vv, frac, r_).astype(F)
    S = np.broadcast_to(Srow[:, None], (H, W))
    U = np.broadcast_to(uu[None, :], (H, W))
    du = (2 * np.pi * Rrow / W)[:, None]
    dv = np.abs(np.gradient(Srow))[:, None] + 1e-5
    top = np.minimum(U, 1 - U) * 2 * np.pi * Rrow[:, None]          # metres round from the top line
    bot = np.abs(U - 0.5) * 2 * np.pi * Rrow[:, None]               # from the bottom line
    t = Tex(W, H, WHITE, rough=0.27)
    n = fbm(U * 12.0, S, 1.5, 3, seed=41)
    t.rough += (n - 0.5) * 0.06
    t.paint(fill(S - 0.16, dv), (0.84, 0.85, 0.87), metal=1.0, rough=0.15)
    # The fan cowl's navy band and sky pinstripe.
    t.paint(fill(np.abs(S - 2.51) - 0.11, dv), NAVY, rough=0.2)
    t.paint(fill(np.abs(S - 2.68) - 0.02, dv), SKY, rough=0.2)
    # Joints: inlet cowl to fan cowl, fan cowl to reverser, reverser sleeve to the fixed aft cowl;
    # the fan cowls' hinge line on top and latch line underneath.
    for sj in (0.95, 2.78, 3.95):
        t.paint(stroke(S - sj, 0.008, dv), mul=0.55, height=-0.001)
    cowl = ((S > 0.95) & (S < 3.95)).astype(F)
    t.paint(stroke(top, 0.008, du) * cowl, mul=0.6, height=-0.0008)
    t.paint(stroke(bot, 0.008, du) * cowl, mul=0.6, height=-0.0008)
    for sl in (1.3, 1.85, 2.4, 3.3):
        sd = rrect(bot, S, 0.0, sl, 0.12, 0.05, 0.02)
        t.paint(stroke(sd, 0.006, du), mul=0.5, height=-0.0005)
    # Small vents on the fan cowls.
    for uc_ in (0.3, 0.7):
        arc = np.abs(U - uc_) * 2 * np.pi * Rrow[:, None]
        sd = rrect(arc, S, 0.0, 1.75, 0.16, 0.06, 0.02)
        t.paint(fill(sd, du), (0.1, 0.1, 0.11), rough=0.6, height=-0.001)
    # Exhaust grime towards the nozzle.
    t.paint(smooth(3.3, float(s_[-1]), S) * (0.5 + 0.5 * n), mul=0.8, rough=0.45)
    return t.save(out, 'T_777_Nacelle', du, dv, bump=4.0)


def spinner(B, out):
    """The fan spinner in its revolve UVs (u round, v from the tip): gloss black with the white
    swirl that shows the fan turning."""
    N = 1024
    uu = (np.arange(N, dtype=F) + 0.5) / N
    vv = (np.arange(N, dtype=F) + 0.5) / N
    U = np.broadcast_to(uu[None, :], (N, N)); V = np.broadcast_to(vv[:, None], (N, N))
    t = Tex(N, N, (0.015, 0.015, 0.017), rough=0.22, metal=0.0)
    d = np.mod(U - 0.6 * V ** 0.8, 1.0)
    d = np.minimum(d, 1 - d)
    wid = 0.035 * smooth(0.05, 0.25, V) * (1 - smooth(0.7, 0.85, V))
    t.paint(fill((d - wid) * 4.0, 2.0 / N * 4.0), (0.95, 0.95, 0.95), rough=0.25)
    return t.save(out, 'T_777_Spinner', 1.0 / N, 1.0 / N, bump=1.0)


def paint_all(B, out):
    tex = {'Paint': fuselage(B, out)}
    tex.update(wings(B, out))
    tex['Stab'] = stab(B, out)
    tex['TailPaint'] = fin(B, out)
    tex['Nacelle'] = nacelle(B, out)
    tex['Spinner'] = spinner(B, out)
    return tex
