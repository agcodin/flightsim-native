"""Tileable detail textures for the code-built flight decks (Game/Source/FlightSim/Cockpit.cpp).

The cockpit meshes carry their colour in the vertex colour and a surface class in its alpha (see
CockpitDeck::ECockpitMat); these textures add the fine surface the vertex colour can't:

  T_CockpitFine_N   orange-peel paint and pebble-grain plastic, a 0.2 m tile
  T_CockpitCloth_N  woven cloth and carpet pile, a 0.1 m tile
  T_CockpitMask     R colour mottling, G roughness variation, B smudges and wear, a 0.5 m tile
  T_CockpitMatLUT   8 x 1, one texel per surface class: R roughness, G metallic, B fine-grain
                    strength, A cloth strength

Every noise field is filtered white noise made in the frequency domain, so it tiles exactly.

usage: blender -b --factory-startup -P Aircraft/cockpit_textures.py -- [out_dir]
"""
import pathlib, sys
import numpy as np
import bpy

F = np.float32
N = 1024
rng = np.random.default_rng(777)


def band(lo, hi, n=N):
    """Periodic noise with wavelengths between lo and hi pixels, scaled to unit deviation."""
    f = np.fft.fftfreq(n)
    k = np.hypot(f[:, None], f[None, :])
    k[0, 0] = 1.0
    wl = 1.0 / k
    w = np.exp(-0.5 * (np.log(wl / np.sqrt(lo * hi)) / (0.5 * np.log(hi / lo) + 0.3)) ** 2)
    w[0, 0] = 0.0
    spec = np.fft.fft2(rng.standard_normal((n, n))) * w
    out = np.real(np.fft.ifft2(spec))
    return (out / (out.std() + 1e-9)).astype(F)


def normals(h, strength):
    """Tangent-space (OpenGL, +y up the image) normal map from a periodic height field."""
    gx = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) * 0.5 * strength
    gy = (np.roll(h, -1, 0) - np.roll(h, 1, 0)) * 0.5 * strength
    inv = 1.0 / np.sqrt(gx * gx + gy * gy + 1.0)
    return np.stack([-gx * inv, -gy * inv, inv], -1) * 0.5 + 0.5


def save(arr, path, linear=True):
    h, w = arr.shape[:2]
    if arr.ndim == 2:
        arr = np.repeat(arr[..., None], 3, -1)
    if arr.shape[2] == 3:
        arr = np.concatenate([arr, np.ones((h, w, 1), F)], -1)
    img = bpy.data.images.new(path.stem, w, h, alpha=True, float_buffer=False)
    if linear:
        img.colorspace_settings.name = 'Non-Color'
    img.pixels.foreach_set(np.clip(arr, 0, 1).astype(F).ravel())
    img.filepath_raw = str(path)
    img.file_format = 'PNG'
    img.save()
    bpy.data.images.remove(img)
    print('wrote', path)


out = pathlib.Path(sys.argv[sys.argv.index('--') + 1] if '--' in sys.argv else 'Aircraft/Cockpit/textures')
out.mkdir(parents=True, exist_ok=True)

# Fine grain: 0.2 m over 1024 px, so a pixel is 0.2 mm. Pebble grain of about 1.5 to 3 mm (the
# moulded lining) over an orange peel of about 0.6 mm (sprayed panel paint). The bumps are rounded
# by squashing the noise's troughs, as a moulded grain's cells are.
pebble = band(7, 15)
pebble = np.tanh(pebble * 1.4) + 0.35 * band(2.5, 5)
save(normals(pebble, 0.9), out / 'T_CockpitFine_N.png')

# Cloth: 0.1 m over 1024 px, a pixel 0.1 mm. A plain weave of 1 mm threads, each thread rising
# and falling as it crosses over and under the others, with fibre fuzz on top; carpet pile is the
# same weave pushed hard with the fuzz dominant (the LUT's cloth strength).
y, x = np.mgrid[0:N, 0:N].astype(F)
P = 1024 / 100   # threads per tile: 100, so 1 mm each
cx, cy = (x / P) % 1.0, (y / P) % 1.0
over = ((np.floor(x / P) + np.floor(y / P)) % 2).astype(F)
warp = np.sin(np.pi * cx) ** 0.6 * (0.6 + 0.4 * np.cos(np.pi * (cy - 0.5) * 2) * (2 * over - 1))
weft = np.sin(np.pi * cy) ** 0.6 * (0.6 - 0.4 * np.cos(np.pi * (cx - 0.5) * 2) * (2 * over - 1))
cloth = np.maximum(warp * over, weft * (1 - over)) * 1.2 + 0.45 * band(1.5, 4) + 0.25 * band(20, 60)
save(normals(cloth, 1.4), out / 'T_CockpitCloth_N.png')

# Mask: 0.5 m over 1024 px. R a gentle mottle in the paint, G patchy roughness (hand-worn and
# polished areas), B smudges and edge wear as sparse soft blobs.
mott = band(60, 300)
rough = band(80, 400)
smudge = np.clip(band(40, 160) - 1.1, 0, None)
mask = np.stack([0.5 + 0.18 * mott, 0.5 + 0.2 * rough, np.clip(smudge * 1.5, 0, 1)], -1)
save(mask, out / 'T_CockpitMask.png')

# The surface classes, in CockpitDeck::ECockpitMat's order: roughness, metallic, fine strength,
# cloth strength.
lut = np.array([
    [0.50, 0.0, 0.10, 0.0],   # Paint: the satin grey panels
    [0.68, 0.0, 0.40, 0.0],   # Lining: moulded sidewall and ceiling panels, pebble grain
    [0.95, 0.0, 0.10, 0.55],  # Foam: the glareshield's anti-glare cover
    [1.00, 0.0, 0.00, 1.00],  # Carpet
    [0.42, 0.0, 0.45, 0.0],   # Leather: seats, armrests, the yoke grips
    [0.32, 1.0, 0.08, 0.0],   # Metal: tracks, rails, bare fittings
    [0.58, 0.0, 0.20, 0.0],   # Rubber: knobs, boots, black plastic
    [0.98, 0.0, 0.00, 0.80],  # Fabric: seat cloth and sheepskin covers
], F)
save(lut[None, :, :], out / 'T_CockpitMatLUT.png')
