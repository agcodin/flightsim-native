"""Painted textures shared by the airliner builders: fuselage, wings (upper and lower), horizontal
stabiliser and fin, each a base colour, an occlusion/roughness/metal map and a normal map, drawn
from the builder's own geometry so every line lands where the model's parts are (see livery.py).

Each builder passes a config: its fuselage surface as a vectorised function, its doors, windows and
flight deck panes, its livery as callbacks, and the plan and side view windows its planar UVs use.
The liveries are original ones for this sim, not any airline's.
"""
import math
import numpy as np
import livery
from livery import WHITE, WING_GREY, WING_LOWER, BARE, wing_paint, Tex, fill, stroke, rrect, ellipse, superellipse, polygon, value_noise, fbm, F

GLASS = (0.04, 0.05, 0.065)
FONT_TITLE = '/System/Library/Fonts/Supplemental/Arial Black.ttf'
FONT_REG = '/System/Library/Fonts/Supplemental/Arial Bold.ttf'


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


# ------------------------------------------------------------------ fuselage
def fuselage(cfg, out, W=8192, H=2048):
    """cfg: L, surf(xs (W,), th (H, 1)) -> (Y, Z) arrays (H, W) with th from -pi (keel, left side
    first) over the crown (0) to pi, as the builders' surface_point; white, belly (z line, colour);
    livery(t, c) for bands; titles; splices, laps, frames; radome_x; doors, exits, cargo; windows,
    window; deck(Xs, Zs, AY) signed distance and deck_x; ports; grime; extra(t, c)."""
    L = cfg['L']
    u = (np.arange(W, dtype=F) + 0.5) / W
    v = (np.arange(H, dtype=F) + 0.5) / H
    xs = (u * L).astype(F)
    th = (v * 2 * np.pi - np.pi)[:, None].astype(F)
    Y, Z = cfg['surf'](xs, th)
    Y, Z = np.asarray(Y, F), np.asarray(Z, F)
    X = np.broadcast_to(xs[None, :], (H, W))
    gZ, gY = np.gradient(Z, axis=0), np.gradient(Y, axis=0)
    dv = (np.hypot(gZ, gY) + 1e-5).astype(F)
    du = L / W
    aaz = (np.abs(gZ) + 1e-5).astype(F)
    aa = np.maximum(du, aaz)
    A = np.cumsum(dv, axis=0)
    A = np.abs(A - A[H // 2][None, :])
    right = np.sin(th) > 0
    del gZ, gY
    cols = lambda x0, x1: slice(max(0, int(x0 / du)), min(W, int(x1 / du) + 2))
    c = dict(X=X, Y=Y, Z=Z, A=A, aa=aa, aaz=aaz, du=du, dv=dv, right=right, cols=cols, xs=xs, H=H, W=W)

    t = Tex(W, H, cfg.get('white', WHITE), rough=0.13)
    n = fbm(X, A, 4.0, 3, seed=3)
    t.rough += (n - 0.5) * 0.05
    t.col *= (0.985 + 0.03 * n)[..., None]
    del n
    if cfg.get('belly'):
        zl, colour = cfg['belly']
        zl = zl(X) if callable(zl) else zl
        t.paint(fill(Z - zl, aaz), colour, rough=0.18)
    if cfg.get('livery'):
        cfg['livery'](t, c)

    # Titles and registration, laid out along the skin (arc length from the crown).
    def text(txt, x0, z_base, cap, color, font=FONT_TITLE, spacing=1.0):
        tris, w = livery.text_shapes(txt, font, spacing)
        cs = cols(x0 - 0.1, x0 + w * cap + 0.1)
        mid = (cs.start + cs.stop) // 2
        left_rows = np.nonzero(~right[:, 0])[0]
        a_base = float(A[left_rows[np.argmin(np.abs(Z[left_rows, mid] - z_base))], mid])
        for sgn in (-1, 1):
            rows = np.nonzero((right[:, 0] if sgn > 0 else ~right[:, 0]) &
                              (A[:, mid] > a_base - cap * 1.3) & (A[:, mid] < a_base + cap * 0.4))[0]
            rs = slice(rows.min(), rows.max() + 1)
            lx = (xs[cs] - x0) / cap if sgn < 0 else (x0 + w * cap - xs[cs]) / cap
            lz = (a_base - A[rs, mid]) / cap
            t.paint(livery.text_cover(lx, lz, tris), color, rough=0.2, height=0.00008, sub=(rs, cs))
    for tt in cfg.get('titles', ()):
        text(*tt)

    # Panel lines: skin splices, lap joints, frame rivet rows.
    for xc in cfg.get('splices', ()):
        cs = cols(xc - 0.05, xc + 0.05)
        t.paint(stroke(X[:, cs] - xc, 0.005, du), mul=0.80, height=-0.0005, sub=(slice(None), cs))
    if cfg.get('laps'):
        lx0, lx1 = cfg['lap_range']
        lap = np.zeros((H, W), F)
        for zl in cfg['laps']:
            lap = np.maximum(lap, stroke(Z - zl, 0.0045, aaz))
            lap = np.maximum(lap, 0.25 * stroke(Z - zl - 0.022, 0.003, aaz))
        lap *= smooth(lx0, lx0 + 1.0, X) * (1 - smooth(lx1 - 1.0, lx1, X))
        t.paint(lap, mul=0.82, height=-0.0004)
        del lap
    if cfg.get('frames'):
        f0, f1, pitch = cfg['frames']
        x = f0
        while x < f1:
            cs = cols(x - 0.03, x + 0.03)
            t.paint(stroke(X[:, cs] - x, 0.0025, du), mul=0.965, height=-0.0001, sub=(slice(None), cs))
            x += pitch
    if cfg.get('radome_x'):
        rx = cfg['radome_x']
        cs = cols(0, rx + 0.2)
        t.paint(fill(X[:, cs] - rx, du) * (Z[:, cs] > (cfg['belly'][0] if cfg.get('belly') and not callable(cfg['belly'][0]) else -1e9)),
                mul=0.975, rough=0.3, sub=(slice(None), cs))
        t.paint(stroke(X[:, cs] - rx, 0.005, du), mul=0.8, height=-0.0005, sub=(slice(None), cs))
    if cfg.get('extra'):
        cfg['extra'](t, c)

    wz, ww, wh, wp = cfg['window']
    # Doors: gap, seal line, window, handle. sides: 'both', 'left' or 'right'.
    for dx, dw, dh, z0, sides in cfg.get('doors', ()):
        cs = cols(dx - dw / 2 - 0.1, dx + dw / 2 + 0.1)
        sub = (slice(None), cs)
        Xs, Zs, As = X[sub], Z[sub], aa[sub]
        side = np.ones_like(Xs) if sides == 'both' else np.broadcast_to((right if sides == 'right' else ~right).astype(F), Xs.shape)
        side = side * (np.abs(Y[sub]) > 0.5)
        sd = rrect(Xs, Zs, dx, z0 + dh / 2, dw / 2, dh / 2, min(0.17, dw * 0.18))
        t.paint(stroke(sd, 0.014, As) * side, mul=0.3, height=-0.0015, sub=sub)
        t.paint(stroke(sd + 0.05, 0.005, As) * side, mul=0.88, height=-0.0003, sub=sub)
        win = superellipse(Xs, Zs, dx, wz + 0.1, min(0.11, dw * 0.14), 0.15, 2.6)
        t.paint(fill(win, As) * side, GLASS, rough=0.05, sub=sub)
        t.paint(stroke(win - 0.02, 0.03, As) * side, mul=0.8, sub=sub)
        hd = rrect(Xs, Zs, dx + dw * 0.2, z0 + dh * 0.55, min(0.14, dw * 0.16), 0.045, 0.02)
        t.paint(fill(hd, As) * side, mul=0.72, height=-0.0006, sub=sub)
        t.paint(stroke(hd, 0.006, As) * side, mul=0.5, sub=sub)
    # Overwing exits (both sides): an outline round a window in the row.
    for dx, dw, dh, z0 in cfg.get('exits', ()):
        cs = cols(dx - dw / 2 - 0.1, dx + dw / 2 + 0.1)
        sub = (slice(None), cs)
        Xs, Zs, As = X[sub], Z[sub], aa[sub]
        side = (np.abs(Y[sub]) > 0.5).astype(F)
        sd = rrect(Xs, Zs, dx, z0 + dh / 2, dw / 2, dh / 2, 0.08)
        t.paint(stroke(sd, 0.012, As) * side, mul=0.35, height=-0.0012, sub=sub)
        hd = rrect(Xs, Zs, dx, z0 + dh - 0.12, 0.08, 0.035, 0.015)
        t.paint(fill(hd, As) * side, (0.75, 0.1, 0.08), sub=sub)
    for dx, dw, dh, sill in cfg.get('cargo', ()):
        cs = cols(dx - dw / 2 - 0.1, dx + dw / 2 + 0.1)
        sub = (slice(None), cs)
        Xs, Zs, As = X[sub], Z[sub], aa[sub]
        side = np.broadcast_to(right.astype(F), Xs.shape)
        sd = rrect(Xs, Zs, dx, sill + dh / 2, dw / 2, dh / 2, 0.12)
        t.paint(stroke(sd, 0.014, As) * side, mul=0.3, height=-0.0015, sub=sub)
        for hx in (dx - dw * 0.25, dx + dw * 0.25):
            hd = rrect(Xs, Zs, hx, sill + 0.2, 0.11, 0.045, 0.02)
            t.paint(stroke(hd, 0.006, As) * side, mul=0.5, height=-0.0004, sub=sub)
    # Cabin windows.
    for x in cfg.get('windows', ()):
        cs = cols(x - 0.2, x + 0.2)
        sub = (slice(None), cs)
        sd = superellipse(X[sub], Z[sub], x, wz, ww / 2, wh / 2, wp)
        side = (np.abs(Y[sub]) > 0.5).astype(F)
        t.paint(fill(sd, aa[sub]) * side, GLASS, rough=0.04, metal=0.0, height=-0.002, sub=sub)
        t.paint(stroke(sd - 0.016, 0.024, aa[sub]) * side, mul=0.8, height=0.0003, sub=sub)
    # Flight deck windows.
    if cfg.get('deck'):
        dx0, dx1 = cfg['deck_x']
        cs = cols(dx0, dx1)
        sub = (slice(None), cs)
        Xs, Zs, AY, As = X[sub], Z[sub], np.abs(Y[sub]), aa[sub]
        deck = cfg['deck'](Xs, Zs, AY)
        aad = np.maximum(As, np.abs(np.gradient(AY, axis=0)) + 1e-5)
        away = smooth(dx0 + 0.25, dx0 + 0.5, Xs)
        t.paint(stroke(deck - 0.018, 0.03, aad) * away, (0.1, 0.105, 0.11), rough=0.45, sub=sub)
        t.paint(fill(deck, aad) * away, GLASS, rough=0.03, metal=0.0, sub=sub)
    if cfg.get('ports'):
        px, pzs = cfg['ports']
        cs = cols(px - 0.4, px + 0.4)
        sub = (slice(None), cs)
        for zp in pzs:
            sd = rrect(X[sub], Z[sub], px, zp, 0.11, 0.07, 0.03)
            t.paint(stroke(sd, 0.006, aa[sub]), mul=0.75, height=-0.0003, sub=sub)
            t.paint(fill(ellipse(X[sub], Z[sub], px, zp, 0.018, 0.018), aa[sub]), (0.2, 0.2, 0.22), sub=sub)
    # Weathering.
    g = cfg.get('grime', {})
    if g:
        cs = cols(g['belly_from'], L)
        sub = (slice(None), cs)
        streak = value_noise(X[sub] / 20.0, A[sub], 0.12, seed=7)
        low = smooth(g['zmid'] - 0.25 * g['depth'], g['zmid'] - 0.85 * g['depth'], Z[sub])
        t.paint(low * smooth(g['belly_from'], g['belly_from'] + 10.0, X[sub]) * (0.3 + 0.7 * streak), mul=0.94, rough=0.4, sub=sub)
        soot = smooth(g['soot_from'], L, X[sub]) * (0.5 + 0.5 * fbm(X[sub], A[sub], 0.6, 3, seed=9))
        t.paint(soot, mul=0.45, rough=0.6, sub=sub)
    paths = t.save(out, f"T_{cfg['prefix']}_Fuselage", du, dv, bump=5.0)
    del t
    return paths


# ------------------------------------------------------------------ wings
def wings(cfg, out, N=4096):
    """cfg: window (x0, x1, y1); geom(ys) -> (le, chord, rear spar fraction) arrays; root_y; slat
    (leading edge bare metal chord fraction); joints [y]; spoilers [(y0, y1)] and spoiler_u (see
    livery.wing_paint); walkway (y0, y1, u0, u1); access (y0, y1,
    step, [(skip0, skip1)]); engines [y]; soot_x (x0, x1)."""
    x0, x1, y1 = cfg['window']
    xs = (x0 + (np.arange(N, dtype=F) + 0.5) / N * (x1 - x0)).astype(F)
    ys = ((np.arange(N, dtype=F) + 0.5) / N * y1).astype(F)
    du, dv = (x1 - x0) / N, y1 / N
    le, ch, rs = (np.asarray(a, F) for a in cfg['geom'](ys))
    X = np.broadcast_to(xs[None, :], (N, N))
    Yw = np.broadcast_to(ys[:, None], (N, N))
    LE, CH, RS = le[:, None], ch[:, None], rs[:, None]
    uc = (X - LE) / CH
    on = ((uc > -0.02) & (uc < 1.02) & (Yw > cfg['root_y'] - 0.3)).astype(F)
    box = ((uc > 0.15) & (uc < RS)).astype(F) * on
    rib = np.mod(Yw - cfg['root_y'], 0.62)
    rib = np.minimum(rib, 0.62 - rib)
    streaks = value_noise(X / 5.0, Yw, 0.4, seed=11)
    paths = {}
    for name, lower in (('WingUpper', False), ('WingLower', True)):
        t = Tex(N, N, WING_LOWER if lower else cfg.get('grey', WING_GREY), rough=0.44 if lower else 0.4, metal=0.04)
        n = fbm(X, Yw, 3.0, 3, seed=21 + lower)
        t.rough += (n - 0.5) * 0.08
        t.col *= (0.985 + 0.03 * n)[..., None]
        wing_paint(t, lower, uc, CH, RS, Yw, du, dv, on, cfg['root_y'], cfg.get('joints', ()),
                   cfg.get('spoilers', ()), cfg.get('spoiler_u', (0.08, 0.10)))
        t.paint(fill((uc - cfg['slat']) * CH, du), BARE, metal=1.0, rough=0.3)
        for f_, w_, m_, h_ in ((0.15, 0.006, 0.8, -0.0006), (0.34, 0.004, 0.9, -0.0003), (0.53, 0.004, 0.9, -0.0003)):
            t.paint(stroke((uc - f_) * CH, w_, du) * on, mul=m_, height=h_)
        t.paint(stroke((uc - (RS - 0.004)) * CH, 0.006, du) * on, mul=0.78, height=-0.0006)
        t.paint(stroke(rib, 0.003, dv) * box, mul=0.975, height=-0.0001)
        for yj in cfg.get('joints', ()):
            t.paint(stroke(Yw - yj, 0.005, dv) * box, mul=0.82, height=-0.0005)
        if not lower:
            if cfg.get('walkway'):
                wy0, wy1, wu0, wu1 = cfg['walkway']
                wk = np.maximum.reduce([wy0 - Yw, Yw - wy1, (wu0 - uc) * CH, (uc - wu1) * CH])
                t.paint(fill(wk, du), mul=0.93, rough=0.62)
                t.paint(stroke(wk, 0.035, du), (0.06, 0.06, 0.07), rough=0.5)
            t.paint(on * streaks, mul=0.96)
        else:
            if cfg.get('access'):
                a0, a1, step, skips = cfg['access']
                for yd in np.arange(a0, a1, step):
                    if any(s0 < yd < s1 for s0, s1 in skips):
                        continue
                    k = int(yd / dv)
                    rows = slice(max(0, k - 40), min(N, k + 40))
                    cx = le[k] + 0.42 * ch[k]
                    cs = slice(max(0, int((cx - x0 - 0.5) / du)), min(N, int((cx - x0 + 0.5) / du)))
                    sub = (rows, cs)
                    rx = min(0.27, 0.09 * ch[k])
                    sd = ellipse(X[sub], Yw[sub], cx, yd, rx, rx * 0.63)
                    t.paint(stroke(sd, 0.008, du), mul=0.55, height=-0.0008, sub=sub)
                    t.paint(stroke(sd - 0.03, 0.003, du), mul=0.9, height=-0.0001, sub=sub)
            sx0, sx1 = cfg['soot_x']
            for ey in cfg.get('engines', ()):
                soot = smooth(sx0, sx1, X) * (1 - smooth(0.6, 1.6, np.abs(Yw - ey))) * (0.5 + 0.5 * streaks)
                t.paint(soot * on, mul=0.72, rough=0.55)
            t.paint(on * streaks, mul=0.95)
        paths[name] = t.save(out, f"T_{cfg['prefix']}_{name}", du, dv, bump=4.0)
        del t
    return paths


def stab(cfg, out, N=2048):
    """cfg: window (x0, x1, y1); le(ys), te(ys); elevator (chord fraction); prefix."""
    x0, x1, y1 = cfg['window']
    xs = (x0 + (np.arange(N, dtype=F) + 0.5) / N * (x1 - x0)).astype(F)
    ys = ((np.arange(N, dtype=F) + 0.5) / N * y1).astype(F)
    du, dv = (x1 - x0) / N, y1 / N
    le = np.asarray(cfg['le'](ys), F)[:, None]
    te = np.asarray(cfg['te'](ys), F)[:, None]
    CH = te - le
    X = np.broadcast_to(xs[None, :], (N, N))
    Yw = np.broadcast_to(ys[:, None], (N, N))
    uc = (X - le) / CH
    t = Tex(N, N, cfg.get('grey', WING_GREY), rough=0.4, metal=0.04)
    t.paint(fill((uc - 0.08) * CH, du), BARE, metal=1.0, rough=0.3)
    for f_ in (0.12, 0.70, 1 - cfg['elevator'] - 0.005):
        t.paint(stroke((uc - f_) * CH, 0.005, du), mul=0.8, height=-0.0005)
    rib = np.mod(Yw, 0.5)
    rib = np.minimum(rib, 0.5 - rib)
    t.paint(stroke(rib, 0.003, dv) * ((uc > 0.12) & (uc < 0.7)), mul=0.975, height=-0.0001)
    return t.save(out, f"T_{cfg['prefix']}_Stab", du, dv, bump=4.0)


def fin(cfg, out, N=4096):
    """cfg: window (x0, x1, z0, z1); le(zs), te(zs); rudder fraction and rudder_z0; base colour;
    design(t, X, Z, aa) for the tail art; prefix."""
    x0, x1, z0, z1 = cfg['window']
    xs = (x0 + (np.arange(N, dtype=F) + 0.5) / N * (x1 - x0)).astype(F)
    zs = (z0 + (np.arange(N, dtype=F) + 0.5) / N * (z1 - z0)).astype(F)
    du, dv = (x1 - x0) / N, (z1 - z0) / N
    X = np.broadcast_to(xs[None, :], (N, N))
    Z = np.broadcast_to(zs[:, None], (N, N))
    aa = max(du, dv)
    t = Tex(N, N, cfg['base'], rough=cfg.get('rough', 0.2))
    n = fbm(X, Z, 3.0, 3, seed=31)
    t.rough += (n - 0.5) * 0.06
    if cfg.get('design'):
        cfg['design'](t, X, Z, aa)
    le = np.asarray(cfg['le'](zs), F)[:, None]
    te = np.asarray(cfg['te'](zs), F)[:, None]
    uc = (X - le) / (te - le)
    t.paint(stroke((uc - (1 - cfg['rudder'] - 0.005)) * (te - le), 0.005, du) * (Z > cfg['rudder_z0']), mul=0.75, height=-0.0005)
    t.paint(stroke((uc - 0.12) * (te - le), 0.004, du), mul=0.85, height=-0.0004)
    return t.save(out, f"T_{cfg['prefix']}_Fin", du, dv, bump=4.0)


def star(t, X, Z, aa, cx, cz, r, ring_colour, colour=WHITE):
    """The fleet's compass star: four long points, four short ones, in a thin ring."""
    pts = []
    for k in range(16):
        rr = (r if k % 4 == 0 else r * 0.46) if k % 2 == 0 else r * 0.22
        a = math.pi / 2 + k * math.pi / 8
        pts.append((cx + rr * math.cos(a), cz + rr * math.sin(a)))
    t.paint(stroke(np.hypot(X - cx, Z - cz) - r * 0.68, r * 0.052, aa), ring_colour, rough=0.2)
    t.paint(fill(polygon(X, Z, pts), aa), colour, rough=0.2)


# ------------------------------------------------------------------ UVs
def assign_uvs(K, wing_win, stab_win, fin_win, fus_uv, wing_parts=('Wing_', 'Slat', 'FlapIn_', 'Flaperon_', 'FlapOut_', 'Aileron_', 'Spoiler'),
               stab_parts=('Stab_', 'Elevator_'), fin_parts=('Fin', 'Rudder', 'Dorsal'), fus_parts=('Fairing', 'NoseDoor_', 'MainDoor_', 'MainGear_'),
               wing_mat='WingPaint', stab_mat='WingPaint', fin_mat='TailPaint'):
    """Planar UVs and texture materials for the painted parts: wings by plan view (upper and lower
    faces apart), stabiliser by plan view, fin by side view, and the fairing and doors in the
    fuselage's own mapping (fus_uv(co) -> (u, v), v wrapping at the keel)."""
    wx0, wx1, wy1 = wing_win
    sx0, sx1, sy1 = stab_win
    fx0, fx1, fz0, fz1 = fin_win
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
    for p in K.parts:
        if p.name.startswith(wing_parts):
            project(p, wing_mat, lambda co: ((co.x - wx0) / (wx1 - wx0), abs(co.y) / wy1),
                    lambda n: 'WingUpper' if n.z >= 0 else 'WingLower')
        elif p.name.startswith(stab_parts):
            project(p, stab_mat, lambda co: ((co.x - sx0) / (sx1 - sx0), abs(co.y) / sy1), 'Stab')
        elif p.name.startswith(fin_parts):
            project(p, fin_mat, lambda co: ((co.x - fx0) / (fx1 - fx0), (co.z - fz0) / (fz1 - fz0)))
        elif p.name.startswith(fus_parts):
            project(p, 'Paint', fus_uv, wrap_v=True)
