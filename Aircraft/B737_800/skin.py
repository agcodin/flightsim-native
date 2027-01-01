"""The 737-800's painted textures (see airliner_skin.py): an original house scheme in the fleet's
colours, white over a light grey belly, a teal cheatline with a coral pinstripe, and a teal fin
carrying the compass star. Every station and height comes from the builder's own numbers."""
import math
import numpy as np
import airliner_skin as AS
from livery import fill, stroke, polygon, F

TEAL = (0.0, 0.18, 0.20)
CORAL = (0.88, 0.33, 0.22)
BELLY = (0.68, 0.69, 0.70)

WING_WIN = (13.4, 26.2, 18.2)
STAB_WIN = (33.4, 40.0, 7.4)
FIN_WIN = (31.0, 39.0, 4.4, 12.7)


def paint_all(B, out):
    """B is the build module; returns {material: {'BC', 'ORM', 'N'}}."""
    P, L = B.P, B.L
    smooth = AS.smooth
    tt = np.linspace(B._sec_t[1], B._sec_t[-2], 512)
    gt = np.array([B._g(t) for t in tt], F)

    def surf(xs, th):
        zt = np.array([B.crown_f(x) for x in xs], F)
        zb = np.array([B.keel_f(x) for x in xs], F)
        hw = np.array([B.half_f(x) for x in xs], F)
        blend = np.array([B.smoothstep(1.0, 5.0, x) for x in xs], F)
        T = (1 + np.cos(th)) / 2
        G = np.interp(np.clip(T, tt[0], tt[-1]), tt, gt).astype(F)
        G = 1 + (G - 1) * blend[None, :]
        return np.sin(th) * G * hw[None, :], zb[None, :] + (zt - zb)[None, :] * T

    wz = P['window_z']

    def cheatline(t, c):
        X, Z, aaz = c['X'], c['Z'], c['aaz']
        rise = smooth(30.0, 37.0, X) ** 2 * 0.55
        zc = 3.05 + rise
        lead = np.clip((X - 3.3) / 2.0, 0, 1)
        band = np.maximum.reduce([zc + 0.04 - 0.26 * lead - Z, Z - (zc + 0.04), 3.3 - X, X - (L - 0.4)])
        t.paint(fill(band, aaz), TEAL, rough=0.2)
        pin = np.maximum.reduce([np.abs(Z - (zc + 0.105)) - 0.025 * smooth(5.8, 7.0, X), 5.8 - X, X - (L - 0.8)])
        t.paint(fill(pin, aaz), CORAL, rough=0.2)

    # Flight deck panes in side view (drawing z), as the old flat texture had them.
    panes = [
        [(1.30, 3.31), (1.73, 3.27), (1.93, 3.71), (1.62, 3.72)],
        [(1.80, 3.26), (2.30, 3.21), (2.38, 3.66), (2.00, 3.71)],
        [(2.38, 3.21), (2.89, 3.22), (2.83, 3.50), (2.46, 3.64)],
    ]
    panes = [[(x, B.zf(z)) for x, z in p] for p in panes]

    def deck(Xs, Zs, AY):
        d = np.minimum.reduce([polygon(Xs, Zs, p) for p in panes])
        return np.where(AY > 0.05, d, 1.0)

    ds = P['door_sill']
    cfg = dict(
        prefix='737', L=L, surf=surf, belly=(B.KEEL + 0.62, BELLY), livery=cheatline,
        titles=[('FLIGHTSIM', 9.6, wz + 0.36, 0.5, TEAL, AS.FONT_TITLE, 1.06),
                ('FS-738X', 31.0, 2.45, 0.22, (0.14, 0.15, 0.17), AS.FONT_REG)],
        splices=(0.89, 3.0, 6.4, 11.8, 16.9, 22.7, 27.6, 32.6, 35.4),
        laps=(wz + 0.62, wz - 0.48, B.KEEL + 1.0, B.CROWN - 0.35), lap_range=(3.2, 33.5),
        frames=(6.0, 31.5, 0.508), radome_x=None,
        window=(wz, P['window_w'], P['window_h'], 2.6), windows=B.window_xs(),
        doors=[(x, w, h, ds, 'left') for _, x, w, h in P['doors_l']] + [(x, w, h, ds, 'right') for _, x, w, h in P['doors_r']],
        exits=[(x, P['exit_w'], P['exit_h'], wz - P['exit_h'] / 2 - 0.05) for x in P['exits']],
        cargo=[(x, w, h, sill) for _, x, w, h, sill in P['cargo_doors']],
        deck=deck, deck_x=(0.7, 3.1), ports=(3.3, [2.95, 2.72]),
        grime=dict(belly_from=14.0, zmid=(B.KEEL + B.CROWN) / 2, depth=(B.CROWN - B.KEEL) / 2, soot_from=35.0),
    )
    tex = {'Paint': AS.fuselage(cfg, out)}

    ley, lex = B._ley, B._lex
    tey, tex_ = B._tey, B._tex

    def wgeom(ys):
        le = np.interp(ys, ley, lex)
        te = np.interp(ys, tey, tex_)
        rs = np.where(ys >= P['aileron'][0] - 0.01, 1 - P['aileron_frac'], 1 - P['flap_frac'])
        return le, te - le, rs
    tex.update(AS.wings(dict(prefix='737', window=WING_WIN, geom=wgeom, root_y=B.P['sob_y'], slat=0.05,
                             joints=[5.55], spoilers=B.P['flight_spoilers'] + B.P['ground_spoilers'], spoiler_u=(0.10, 0.09), walkway=(2.1, 5.0, 0.18, 0.62), access=(2.6, 15.8, 1.05, [(4.1, 5.6)]),
                             engines=[P['eng_y']], soot_x=(17.4, 21.4)), out))
    tex['Stab'] = AS.stab(dict(prefix='737', window=STAB_WIN, le=B.hs_le, te=B.hs_te, elevator=P['elevator']), out)
    fz = [s[0] for s in B.FIN_STATIONS]
    fle = [s[1] for s in B.FIN_STATIONS]
    fte = [s[2] for s in B.FIN_STATIONS]

    def fin_art(t, X, Z, aa):
        # A coral sweep up the leading edge side and the white compass star high on the fin.
        sweep = np.hypot(X - 41.0, Z - 4.0) - 6.4
        t.paint(fill(sweep, aa) * (Z > 4.6), CORAL, rough=0.2)
        t.paint(stroke(sweep + 0.18, 0.09, aa) * (Z > 4.6), AS.WHITE, rough=0.2)
        AS.star(t, X, Z, aa, 36.2, 8.8, 0.95, CORAL)
    tex['TailPaint'] = AS.fin(dict(prefix='737', window=FIN_WIN, le=lambda z: np.interp(z, fz, fle),
                                   te=lambda z: np.interp(z, fz, fte), rudder=P['rudder'], rudder_z0=P['rudder_z0'],
                                   base=TEAL, design=fin_art, rough=0.3), out)
    return tex


def fus_uv(B):
    def fn(co):
        x = min(max(co.x, 0.0), B.L)
        w, zt, zb = B.section(x)
        t = min(1.0, max(0.0, (co.z - zb) / max(zt - zb, 1e-3)))
        th = math.acos(2 * t - 1) * (1 if co.y >= 0 else -1)
        return x / B.L, (th + math.pi) / (2 * math.pi)
    return fn
