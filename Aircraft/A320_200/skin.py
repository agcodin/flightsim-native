"""The A320-200's painted textures (see airliner_skin.py): an original house scheme, white over a
deep teal belly with an amber pinstripe, titles in teal, and a teal fin with an amber sweep and the
fleet's compass star. Every station and height comes from the builder's own numbers."""
import math
import numpy as np
import airliner_skin as AS
from livery import fill, stroke, polygon, F

TEAL = (0.02, 0.27, 0.30)
AMBER = (0.95, 0.55, 0.10)

WING_WIN = (11.7, 22.7, 17.3)
STAB_WIN = (31.3, 37.0, 6.4)
FIN_WIN = (28.8, 37.2, 5.0, 12.0)


def paint_all(B, out):
    P, L = B.P, B.L
    smooth = AS.smooth

    def surf(xs, th):
        secs = [B.section(x) for x in xs]
        hw = np.array([q[0] for q in secs], F)[None, :]
        zt = np.array([q[1] for q in secs], F)[None, :]
        zb = np.array([q[2] for q in secs], F)[None, :]
        zm = np.array([q[3] for q in secs], F)[None, :]
        C = np.cos(th)
        return np.sin(th) * hw, np.where(C >= 0, zm + (zt - zm) * C, zm + (zm - zb) * C)

    # The belly line: down to the nose tip, level along the cabin, rising in a smooth curve up the
    # tail cone.
    line = lambda X: (np.interp(X, [0.0, 1.2, 4.0], [3.14, 2.95, 3.05]) + 1.9 * smooth(24.0, 37.6, X) ** 1.7).astype(F)

    def pin(t, c):
        X, Z, aaz = c['X'], c['Z'], c['aaz']
        lz = line(X)
        p = np.maximum(np.abs(Z - (lz + 0.07)) - 0.03 * smooth(1.6, 2.6, X), 1.6 - X)
        t.paint(fill(p, aaz), AMBER, rough=0.2)

    panes = [
        [(1.20, 4.18), (1.76, 4.23), (2.08, 4.70), (1.72, 4.68)],
        [(1.84, 4.22), (2.44, 4.14), (2.44, 4.71), (2.14, 4.71)],
        [(2.51, 4.13), (3.14, 4.15), (3.14, 4.62), (3.05, 4.71), (2.51, 4.71)],
    ]

    def deck(Xs, Zs, AY):
        d = np.minimum.reduce([polygon(Xs, Zs, p) for p in panes])
        return np.where(AY > 0.06, d, 1.0)

    wz = P['window_z']
    wx = [x0 + k * P['window_pitch'] for x0, n in P['window_groups'] for k in range(n)] + [e[1] for e in P['exits']]
    cfg = dict(
        prefix='A320', L=L, surf=surf, belly=(line, TEAL), livery=pin,
        titles=[('FLIGHTSIM', 8.2, wz + 0.42, 0.55, TEAL, AS.FONT_TITLE, 1.06),
                ('FS-320X', 27.0, 4.2, 0.24, (0.14, 0.15, 0.17), AS.FONT_REG)],
        splices=(1.1, 3.6, 6.0, 10.6, 14.0, 18.9, 24.0, 28.4, 32.5),
        laps=(5.55, 5.0, 4.05, 3.4), lap_range=(3.5, 30.0), frames=(5.9, 28.9, 0.535),
        window=(wz, P['window_w'], P['window_h'], 3.0), windows=wx,
        doors=[(x, w, h, sill, 'both') for _, x, w, h, sill in P['doors']],
        exits=[(x, w, h, sill) for _, x, w, h, sill in P['exits']],
        cargo=[(x, w, h, sill) for _, x, w, h, sill in P['cargo_doors']],
        deck=deck, deck_x=(0.6, 3.3), ports=(3.6, [3.9, 3.65]),
        grime=dict(belly_from=12.0, zmid=P['fus_zm'], depth=2.0, soot_from=34.5),
    )
    tex = {'Paint': AS.fuselage(cfg, out)}

    def wgeom(ys):
        le = np.interp(ys, B._wy, B._wle)
        te = np.interp(ys, B._wy, B._wte)
        rs = np.array([B.rear_spar(float(y)) for y in ys], F)
        return le, te - le, rs
    tex.update(AS.wings(dict(prefix='A320', window=WING_WIN, geom=wgeom, root_y=P['sob_y'], slat=0.05,
                             joints=[6.45], spoilers=P['spoilers'], spoiler_u=(0.09, 0.10), walkway=(2.2, 5.1, 0.2, 0.6), access=(2.6, 16.3, 1.1, [(5.0, 6.6)]),
                             engines=[P['eng_y']], soot_x=(15.4, 19.0)), out))
    hy = [r[0] for r in P['hs_stations']]; hle = [r[1] for r in P['hs_stations']]; hte = [r[2] for r in P['hs_stations']]
    tex['Stab'] = AS.stab(dict(prefix='A320', window=STAB_WIN, le=lambda y: np.interp(y, hy, hle),
                               te=lambda y: np.interp(y, hy, hte), elevator=P['elevator']), out)
    (z0, l0, t0), (z1, l1, t1) = P['fin_stations']
    fle = lambda z: l0 + (l1 - l0) * (z - z0) / (z1 - z0)
    fte = lambda z: t0 + (t1 - t0) * (z - z0) / (z1 - z0)

    def fin_art(t, X, Z, aa):
        sweep = np.hypot(X - 39.5, Z - 4.0) - 6.6
        t.paint(fill(sweep, aa), AMBER, rough=0.25)
        t.paint(stroke(sweep + 0.18, 0.09, aa), AS.WHITE, rough=0.25)
        AS.star(t, X, Z, aa, 34.3, 9.3, 0.95, AMBER)
    tex['TailPaint'] = AS.fin(dict(prefix='A320', window=FIN_WIN, le=fle, te=fte, rudder=P['rudder'],
                                   rudder_z0=P['rudder_z0'], base=TEAL, design=fin_art, rough=0.3), out)
    return tex


def fus_uv(B):
    def fn(co):
        x = min(max(co.x, 0.0), B.L)
        w, zt, zb, zm = B.section(x)
        h = (zt - zm) if co.z >= zm else (zm - zb)
        th = math.atan2(co.y / max(w, 1e-3), (co.z - zm) / max(h, 1e-3))
        return x / B.L, (th + math.pi) / (2 * math.pi)
    return fn
