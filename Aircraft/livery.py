"""Texture painting for the aircraft builders: anti-aliased shapes, panel lines, text, weathering
noise, and a height field that becomes a tangent-space normal map. Everything is drawn in numpy in
the texture's own (u, v) space from coordinates the builder supplies per pixel, so lines and
decals land exactly where the geometry is.

Arrays are indexed [row, column] with row = v and column = u, row 0 at v = 0 (the bottom of the
image, which is where Blender puts UV 0). Colours are sRGB values 0..1, as stored in the PNG.
"""
import math, pathlib
import numpy as np
import bpy

F = np.float32


# ------------------------------------------------------------------ coverage from signed distances
def fill(sd, aa):
    """Coverage of the inside (sd < 0) of a shape whose signed distance is sd, softened over aa."""
    return np.clip(0.5 - sd / np.maximum(aa, 1e-6), 0.0, 1.0).astype(F)


def stroke(sd, width, aa):
    """Coverage of a line of the given width along the shape's edge (|sd| < width / 2)."""
    return np.clip(0.5 + (width * 0.5 - np.abs(sd)) / np.maximum(aa, 1e-6), 0.0, 1.0).astype(F)


def rrect(x, z, cx, cz, hw, hh, r):
    """Signed distance to a rounded rectangle centred (cx, cz), half sizes hw, hh, corner radius r."""
    r = min(r, hw, hh)
    qx = np.abs(x - cx) - (hw - r)
    qz = np.abs(z - cz) - (hh - r)
    out = np.hypot(np.maximum(qx, 0), np.maximum(qz, 0))
    return out + np.minimum(np.maximum(qx, qz), 0) - r


def ellipse(x, z, cx, cz, rx, rz):
    """Approximate signed distance to an ellipse (exact for circles, good for mild ellipses)."""
    k = np.hypot((x - cx) / rx, (z - cz) / rz)
    return (k - 1.0) * min(rx, rz)


def superellipse(x, z, cx, cz, rx, rz, p=3.0):
    k = (np.abs((x - cx) / rx) ** p + np.abs((z - cz) / rz) ** p) ** (1.0 / p)
    return (k - 1.0) * min(rx, rz)


def polygon(x, z, pts):
    """Signed distance to a convex or concave simple polygon [(x, z), ...]."""
    d = np.full(np.shape(x), np.inf, F)
    s = np.ones(np.shape(x), F)
    n = len(pts)
    for i in range(n):
        (x0, z0), (x1, z1) = pts[i], pts[(i + 1) % n]
        ex, ez = x1 - x0, z1 - z0
        wx, wz = x - x0, z - z0
        t = np.clip((wx * ex + wz * ez) / (ex * ex + ez * ez), 0, 1)
        d = np.minimum(d, np.hypot(wx - ex * t, wz - ez * t))
        c1 = z >= z0; c2 = z < z1; c3 = ex * wz > ez * wx
        flip = (c1 & c2 & c3) | (~c1 & ~c2 & ~c3)
        s = np.where(flip, -s, s)
    return s * d


# ------------------------------------------------------------------ noise
def value_noise(x, z, scale, seed=0):
    """Smooth value noise, 0..1, with features about `scale` metres across."""
    rng = np.random.default_rng(seed)
    g = rng.random((257, 257)).astype(F)
    gx, gz = x / scale, z / scale
    ix, iz = np.floor(gx).astype(np.int64), np.floor(gz).astype(np.int64)
    fx, fz = (gx - ix).astype(F), (gz - iz).astype(F)
    fx, fz = fx * fx * (3 - 2 * fx), fz * fz * (3 - 2 * fz)
    ix, iz = ix % 256, iz % 256
    a, b = g[iz, ix], g[iz, ix + 1]
    c, d = g[iz + 1, ix], g[iz + 1, ix + 1]
    return (a + (b - a) * fx) * (1 - fz) + (c + (d - c) * fx) * fz


def fbm(x, z, scale, octaves=4, seed=0):
    out = np.zeros(np.shape(x), F); amp, tot = 1.0, 0.0
    for o in range(octaves):
        out += amp * value_noise(x, z, scale / 2 ** o, seed + o * 17)
        tot += amp; amp *= 0.5
    return out / tot


# ------------------------------------------------------------------ text
_font_cache = {}


def text_shapes(text, font='/System/Library/Fonts/Supplemental/Arial Bold.ttf', spacing=1.0):
    """The text as 2D triangles in units of its cap height (baseline at 0, left edge at 0), and its
    width. Built from Blender's own font outline, so no images are needed."""
    key = (text, font, spacing)
    if key in _font_cache:
        return _font_cache[key]
    cu = bpy.data.curves.new('Text', 'FONT')
    cu.body = text
    cu.font = bpy.data.fonts.load(font, check_existing=True)
    cu.space_character = spacing
    cu.fill_mode = 'BOTH'
    cu.resolution_u = 6
    ob = bpy.data.objects.new('Text', cu)
    bpy.context.scene.collection.objects.link(ob)
    dg = bpy.context.evaluated_depsgraph_get()
    me = ob.evaluated_get(dg).to_mesh()
    me.calc_loop_triangles()
    vs = np.array([v.co[:2] for v in me.vertices], F)
    tris = np.array([[vs[i] for i in t.vertices] for t in me.loop_triangles], F)
    ob.evaluated_get(dg).to_mesh_clear()
    bpy.data.objects.remove(ob); bpy.data.curves.remove(cu)
    # Arial's cap height is about 0.716 em.
    tris /= 0.716
    width = float(tris[..., 0].max()) if len(tris) else 0.0
    _font_cache[key] = (tris, width)
    return tris, width


def text_cover(lx, lz, tris, ss=3):
    """Coverage of text triangles over a grid whose columns sit at lx and rows at lz (1D arrays,
    cap-height units, each monotonic), supersampled ss x ss per pixel. Returns (len(lz), len(lx))."""
    lx, lz = np.asarray(lx, F), np.asarray(lz, F)
    cov = np.zeros((len(lz), len(lx)), F)
    dx, dz = np.abs(np.gradient(lx)), np.abs(np.gradient(lz))
    for (ax, az), (bx, bz), (cx, cz) in tris:
        ci = np.nonzero((lx >= min(ax, bx, cx) - dx) & (lx <= max(ax, bx, cx) + dx))[0]
        ri = np.nonzero((lz >= min(az, bz, cz) - dz) & (lz <= max(az, bz, cz) + dz))[0]
        if not len(ci) or not len(ri):
            continue
        cs, rs = slice(ci.min(), ci.max() + 1), slice(ri.min(), ri.max() + 1)
        LX, LZ, DX, DZ = lx[cs][None, :], lz[rs][:, None], dx[cs][None, :], dz[rs][:, None]
        acc = np.zeros((rs.stop - rs.start, cs.stop - cs.start), F)
        for i in range(ss):
            for j in range(ss):
                px = LX + (i + 0.5 - ss / 2) / ss * DX
                pz = LZ + (j + 0.5 - ss / 2) / ss * DZ
                d1 = (px - bx) * (az - bz) - (ax - bx) * (pz - bz)
                d2 = (px - cx) * (bz - cz) - (bx - cx) * (pz - cz)
                d3 = (px - ax) * (cz - az) - (cx - ax) * (pz - az)
                neg = (d1 < 0) | (d2 < 0) | (d3 < 0)
                pos = (d1 > 0) | (d2 > 0) | (d3 > 0)
                acc += ~(neg & pos)
        cov[rs, cs] += acc / (ss * ss)
    return np.minimum(cov, 1.0)


# ------------------------------------------------------------------ the texture set
class Tex:
    """A base colour, an occlusion/roughness/metal map and a height field over a W x H texture.
    X and Z (or whatever 2D coordinates the builder uses) are per-pixel arrays in metres, and
    du, dv the metres per pixel along u and v (scalars or arrays), used for anti-aliasing and the
    normal map's slopes."""

    def __init__(self, W, H, base, rough=0.35, metal=0.0):
        self.W, self.H = W, H
        self.col = np.empty((H, W, 3), F); self.col[:] = base
        self.rough = np.full((H, W), rough, F)
        self.metal = np.full((H, W), metal, F)
        self.ao = np.ones((H, W), F)
        self.height = np.zeros((H, W), F)

    def paint(self, cover, color=None, rough=None, metal=None, height=None, ao=None, mul=None, sub=np.s_[:, :]):
        """Blends a layer in where cover (0..1) says, over the whole texture or the window sub."""
        c = np.broadcast_to(np.asarray(cover, F), self.rough[sub].shape)
        if color is not None:
            self.col[sub] += (np.asarray(color, F) - self.col[sub]) * c[..., None]
        if mul is not None:
            self.col[sub] *= 1 - (1 - np.asarray(mul, F)) * c[..., None]
        if rough is not None:
            self.rough[sub] += (rough - self.rough[sub]) * c
        if metal is not None:
            self.metal[sub] += (metal - self.metal[sub]) * c
        if height is not None:
            self.height[sub] += height * c
        if ao is not None:
            self.ao[sub] *= 1 - (1 - ao) * c

    def save(self, out, name, du, dv, bump=1.0):
        """Writes <name>_BC, _ORM and _N PNGs to out. bump scales the height field's slopes."""
        out = pathlib.Path(out)
        gy, gx = np.gradient(self.height)
        sx = -gx / np.asarray(du, F) * bump
        sy = -gy / np.asarray(dv, F) * bump
        inv = 1.0 / np.sqrt(sx * sx + sy * sy + 1.0)
        nrm = np.stack([sx * inv, sy * inv, inv], axis=-1) * 0.5 + 0.5
        orm = np.stack([self.ao, np.clip(self.rough, 0.02, 1), np.clip(self.metal, 0, 1)], axis=-1)
        paths = {}
        for suffix, arr, linear in (('BC', np.clip(self.col, 0, 1), False), ('ORM', orm, True), ('N', nrm, True)):
            img = bpy.data.images.new(f'{name}_{suffix}', self.W, self.H, alpha=False, float_buffer=False)
            # The colour space first: changing it afterwards reloads the image and loses the pixels.
            if linear:
                img.colorspace_settings.name = 'Non-Color'
            rgba = np.concatenate([arr, np.ones((self.H, self.W, 1), F)], axis=2)
            img.pixels.foreach_set(rgba.ravel())
            p = out / f'{name}_{suffix}.png'
            img.filepath_raw = str(p); img.file_format = 'PNG'
            img.save()
            bpy.data.images.remove(img)
            paths[suffix] = p
        return paths


# ------------------------------------------------------------------ skin ripple
RIPPLE_M = 5.0      # metres one repeat of the ripple covers


def skin_ripple(out, N=1024, bays=8):
    """T_SkinRipple_N.png: a tiling normal map of thin skin pulled slightly in or out between its
    frames and stringers, with longer waves under that. The slopes fill the whole range, and the
    material scales them down to a fraction of a degree, which an 8-bit aircraft map can't hold."""
    rng = np.random.default_rng(5)
    x = (np.arange(N, dtype=F) + 0.5) / N
    X, Y = np.meshgrid(x, x)
    amp = rng.uniform(-1.0, 1.0, (bays, bays)).astype(F)
    h = amp[(Y * bays).astype(int), (X * bays).astype(int)] * (np.sin(np.pi * bays * X) * np.sin(np.pi * bays * Y)) ** 2 / bays
    for _ in range(14):
        kx, ky = rng.integers(-5, 6, 2)
        k = math.hypot(kx, ky)
        if k:
            h += 0.10 / k * np.sin(2 * np.pi * (kx * X + ky * Y) + rng.uniform(0, 6.28)).astype(F) / 2
    gx = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) * N / 2
    gy = (np.roll(h, -1, 0) - np.roll(h, 1, 0)) * N / 2
    s = 0.7 / max(np.abs(gx).max(), np.abs(gy).max())
    sx, sy = -gx * s, -gy * s
    nrm = np.stack([sx, sy, np.sqrt(np.maximum(0.0, 1 - sx * sx - sy * sy))], axis=-1) * 0.5 + 0.5
    img = bpy.data.images.new('T_SkinRipple_N', N, N, alpha=False)
    img.colorspace_settings.name = 'Non-Color'
    img.pixels.foreach_set(np.concatenate([nrm, np.ones((N, N, 1), F)], axis=2).astype(F).ravel())
    img.filepath_raw = str(pathlib.Path(out) / 'T_SkinRipple_N.png'); img.file_format = 'PNG'
    img.save()
    bpy.data.images.remove(img)


# ------------------------------------------------------------------ wing paint
WHITE = (0.79, 0.795, 0.80)             # about 0.59 of the light: any whiter and its own glare hides what it mirrors
WING_GREY = (0.555, 0.57, 0.59)        # gloss grey on the edges, flaps and spoilers
WING_BOX = (0.45, 0.465, 0.485)         # the darker, faintly metallic coating between the spars
WING_LOWER = (0.58, 0.595, 0.61)
BARE = (0.86, 0.865, 0.875)             # polished aluminium


def wing_paint(t, lower, uc, CH, RS, Yw, du, dv, on, root_y, joints=(), spoilers=(), spoiler_u=(0.08, 0.10)):
    """What every airliner wing here shares: a gloss grey wing whose box between the spars has a
    darker metallic coating, panels that differ a little in shade, and dark gaps round the
    spoilers. uc is the chord fraction and CH the chord per pixel, RS the rear spar's fraction."""
    # The upper box stops at the spoilers' front edge.
    back = RS - (0.0 if lower else spoiler_u[0] + 0.004)
    box = np.maximum((0.15 - uc) * CH, (uc - back) * CH)
    inside = fill(box, du) * on
    if not lower:
        t.paint(inside, WING_BOX, rough=0.46, metal=0.35)
    # Each panel was painted, patched and polished on its own.
    span = np.floor((Yw - root_y) / 1.24).astype(np.int64)
    chord = np.digitize(uc, [0.15, 0.34, 0.53]) + 4 * (uc > back)
    shade = np.random.default_rng(23 + lower).random((64, 8)).astype(F)[span % 64, chord % 8]
    t.col *= (1 + (shade - 0.5) * 0.06 * on)[..., None]
    t.rough += (shade - 0.5) * 0.06 * on
    # Dirt gathers along the spars and joints and trails aft from them.
    for f_ in (0.15, 0.34, 0.53):
        aft = (uc - f_) * CH
        t.paint(((aft > 0) * np.exp(-np.maximum(aft, 0) / 0.12)).astype(F) * on, mul=0.93)
    for yj in joints:
        t.paint(np.exp(-np.abs(Yw - yj) / 0.05).astype(F) * inside, mul=0.92)
    if not lower:
        for y0, y1 in spoilers:
            sd = np.maximum.reduce([y0 - Yw, Yw - y1, (RS - spoiler_u[0] - uc) * CH, (uc - RS - spoiler_u[1]) * CH])
            t.paint(np.exp(-np.abs(sd) / 0.06).astype(F), mul=0.86, ao=0.8)
            t.paint(stroke(sd, 0.022, du), mul=0.35, height=-0.0015, ao=0.5)
