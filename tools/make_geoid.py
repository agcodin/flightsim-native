"""Writes Game/Data/egm96_30min.bin: EGM96 geoid heights (NGA, public domain) on a 0.5 degree grid,
read from the 15-minute copy macOS ships in GeoServices.framework.

Layout: 361 rows from latitude -90 to 90, each with 721 columns from longitude 0 to 360, as
little-endian int16 decimetres. The game interpolates bilinearly.

That file ('HGRD' header, then an XZ stream of int16 deltas, one running sum over the whole grid
from the north pole down) holds 721 x 1441 samples; value = minimum + sum x scale.
"""
import lzma, struct, sys, pathlib

src = '/System/Library/PrivateFrameworks/GeoServices.framework/Versions/A/Resources/egm96.bin'
out = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else 'Game/Data/egm96_30min.bin')
d = open(src, 'rb').read()
magic, _, lat0, lat1, dlat, lon0, lon1, dlon, lo, scale = struct.unpack('<4sI8f', d[:40])
assert magic == b'HGRD' and (lat0, lat1, dlat, lon0, lon1, dlon) == (-90, 90, 0.25, 0, 360, 0.25)
rows, cols = 721, 1441
deltas = struct.unpack(f'<{rows * cols}h', lzma.decompress(d[48:]))
acc, grid = 0, []
for v in deltas:
    acc = (acc + v) & 0xFFFF
    grid.append(lo + acc * scale)
def N(lat, lon):   # source rows run from +90 down
    return grid[round((90 - lat) / 0.25) * cols + round((lon % 360) / 0.25)]
for name, lat, lon, want in (('San Francisco', 37.61, -122.36, -32.2), ('Iceland', 64, -20, 66.5), ('New Guinea', -5, 145, 70)):
    assert abs(N(lat, lon) - want) < 2.5, (name, N(lat, lon))
vals = [round(N(-90 + 0.5 * r, 0.5 * c) * 10) for r in range(361) for c in range(721)]
out.write_bytes(struct.pack(f'<{len(vals)}h', *vals))
print(out, len(vals), 'samples')
