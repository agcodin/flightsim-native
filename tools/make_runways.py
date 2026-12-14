"""Builds Game/Data/runways.json from OurAirports (public domain).

Usage: python3 -I tools/make_runways.py runways.csv airports.csv airport-frequencies.csv Game/Data/runways.json

Takes every open runway with both ends located that is 1,500 ft or longer, except water, snow and
ice. The thirteenth field of each runway is its surface: 0 paved, 1 grass or turf, 2 gravel, dirt
or sand.
Each airport also gets "f", its radio frequencies in MHz by the game's channel names (the first
one OurAirports lists for each).
"""
import csv, json, sys

runways_csv, airports_csv, freqs_csv, out = sys.argv[1:5]
names = {r['ident']: (r['name'], r['iata_code'], r['municipality']) for r in csv.DictReader(open(airports_csv, encoding='utf-8'))}


PAVED = ('ASP', 'CON', 'PEM', 'BIT', 'PAV', 'TAR', 'MAC', 'COP', 'BRI')
GRASS = ('TURF', 'GRASS', 'GRS', 'GRE', 'GRAS')
GRAVEL = ('GRV', 'GVL', 'GRAVEL', 'DIRT', 'SAND', 'SOIL', 'CLAY', 'COR', 'LAT', 'ROCK', 'EARTH', 'EAR')


def surface_code(surface, length):
    """0 paved, 1 grass, 2 gravel or dirt, by the material named first ("ASPH-TURF" is asphalt with
    grass beside it). A blank surface counts as paved from 3,000 ft, grass below."""
    s = surface.upper()
    if s.startswith('UNPAV'):
        return 2
    first = {}
    for code, keys in ((0, PAVED), (1, GRASS), (2, GRAVEL)):
        hits = [s.find(k) for k in keys if k in s]
        if hits:
            first[code] = min(hits)
    if not first:
        return 0 if length >= 3000 else 1
    return min(first, key=first.get)


def f(x, d=0.0):
    try:
        return float(x)
    except ValueError:
        return d


db = {}
for r in csv.DictReader(open(runways_csv, encoding='utf-8')):
    try:
        length = int(r['length_ft'] or 0)
        s = r['surface'].upper()
        if r['closed'] == '1' or length < 1500 or any(k in s for k in ('WATER', 'WAT', 'SNOW', 'ICE')):
            continue
        le = [float(r['le_latitude_deg']), float(r['le_longitude_deg'])]
        he = [float(r['he_latitude_deg']), float(r['he_longitude_deg'])]
    except ValueError:
        continue
    n = names.get(r['airport_ident'], ('', '', ''))
    a = db.setdefault(r['airport_ident'], {'name': n[0], 'iata': n[1], 'city': n[2], 'rwy': []})
    a['rwy'].append([r['le_ident'], *le, f(r['le_elevation_ft']), f(r['le_displaced_threshold_ft']),
                     r['he_ident'], *he, f(r['he_elevation_ft']), f(r['he_displaced_threshold_ft']),
                     length, int(f(r['width_ft'], 150)), surface_code(r['surface'], length)])

# OurAirports' frequency types, as the game names its stations. A/D is a combined approach and
# departure; it fills whichever of the two the airport doesn't list on its own.
CHANNELS = [('TOWER', ('TWR',)), ('GROUND', ('GND',)), ('APPROACH', ('APP', 'A/D', 'ARR')), ('DEPARTURE', ('DEP', 'A/D')),
            ('CLEARANCE', ('CLD', 'DEL', 'CLNC')), ('ATIS', ('ATIS',)), ('CTAF', ('CTAF',)), ('UNICOM', ('UNIC', 'UNICOM'))]
listed = {}
for r in csv.DictReader(open(freqs_csv, encoding='utf-8')):
    if r['airport_ident'] in db:
        mhz = f(r['frequency_mhz'])
        if 118.0 <= mhz <= 137.0:   # the comm band (some ATIS is on a VOR, which the VHF radios can't tune)
            listed.setdefault(r['airport_ident'], []).append((r['type'].strip().upper(), round(mhz, 3)))
for ident, rows in listed.items():
    freq = {}
    for channel, types in CHANNELS:
        for t in types:   # the channel's own type before the combined one
            hit = next((mhz for typ, mhz in rows if typ == t), None)
            if hit is not None:
                freq[channel] = hit
                break
    if freq:
        db[ident]['f'] = freq

json.dump(db, open(out, 'w'), separators=(',', ':'))
print(len(db), 'airports,', sum('f' in a for a in db.values()), 'with frequencies,',
      sum(r[12] > 0 for a in db.values() for r in a['rwy']), 'unpaved runways')
