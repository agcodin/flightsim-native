"""Builds Game/Data/navaids.tsv from OurAirports' navaids.csv (public domain).

Usage: python3 -I make_navaids.py path/to/navaids.csv path/to/Game/Data/navaids.tsv

One navaid per line, tab-separated: ident, type, frequency in kHz, latitude, longitude, elevation
in feet (empty when unknown), ISO country and name.
"""
import csv
import sys

src, dst = sys.argv[1], sys.argv[2]
rows = []
with open(src, encoding="utf-8", newline="") as f:
    for r in csv.DictReader(f):
        try:
            lat, lon = float(r["latitude_deg"]), float(r["longitude_deg"])
        except ValueError:
            continue
        ident = r["ident"].strip().upper()
        if not ident:
            continue
        name = " ".join(r["name"].split())
        rows.append((ident, r["type"].strip(), r["frequency_khz"].strip(), f"{lat:.6f}", f"{lon:.6f}",
                     r["elevation_ft"].strip(), r["iso_country"].strip(), name))
rows.sort()
with open(dst, "w", encoding="utf-8", newline="\n") as f:
    f.write("ident\ttype\tfreq_khz\tlat\tlon\televation_ft\tcountry\tname\n")
    for row in rows:
        f.write("\t".join(row) + "\n")
print(len(rows), "navaids written to", dst)
