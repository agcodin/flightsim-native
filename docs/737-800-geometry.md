# Boeing 737-800 (with blended winglets) exterior geometry spec

Reference data behind `Aircraft/B737_800/build.py`. Compiled 2026-12-10. No third-party 3D model was
downloaded, opened or used. Every number comes from the sources below or is marked as an estimate.

## 0. Conventions and sources

**Frame:** x in metres aft from the nose tip (nose tip at x 0), y to the right, z up from the ground
with the tyres touching z 0. Angles are in degrees.

**Source tags:**

- **[B]** Boeing, *737 Airplane Characteristics for Airport Planning*, D6-58325-6, Sept 2013. This
  is a number Boeing prints in the document.
  https://www.boeing.com/content/dam/boeing/v2/airports/acaps/737.pdf
- **[B-dwg]** My measurement from the vector linework of [B] fig 2.2.12 (737-800 with winglets
  3-view). I read the PDF's paths with PyMuPDF and scaled each view by Boeing's own callouts. Length
  39.47 m gives 0.10928 m per PDF point, span 35.79 m gives 0.10913, and height 12.55 m gives
  0.10917. The scales agree to 0.1%. Each check landed on Boeing's printed number: nose gear 4.06
  (Boeing 4.09), door 1 centre 5.045 (5.03), door 1 width 0.85 (0.86), forward cargo door centre
  8.54 (8.54), fuselage width 3.78 (3.76). The lines are drawn about 0.12 m thick, and I took their
  centres. Expect about ±0.1 m on [B-dwg] values.
- **[B-xs]** My measurement of the cabin cross-section in [B] fig 2.5.5, scaled by the printed
  3.76 m width.
- **[W]** Wikipedia, "CFM International CFM56" (CFM56-7B specification table).
  https://en.wikipedia.org/wiki/CFM_International_CFM56
- **[WIN]** Secondary sources for the passenger window, from a web search: 10 × 14 in (theflightclub.it,
  2023), with Boeing windows about 20 in apart (jalopnik.com). No primary Boeing source was found.
- **EST** marks my own estimate. Each one says how I got it.

## 1. Overall dimensions

| Item | Value | Source | As built |
|---|---|---|---|
| Overall length (nose to stabiliser tip TE) | 39.47 m (129 ft 6 in) | [B] 2.2.12 | 39.47 |
| Fuselage length (nose to tail-cone end) | 38.02 m (124 ft 9 in) | [B] 2.2.12 | 38.02 |
| Span over winglets | 35.79 m (117 ft 5 in) | [B] 2.2.12 | 35.79 |
| Height (fin tip) | 12.55 m (41 ft 2 in) | [B] 2.2.12. Table 2.3.5 J gives 12.37–12.62 | 12.55 |
| Fuselage width | 3.76 m (148 in, 12 ft 4 in) | [B] 2.2.12, 2.5.5 | 3.76 |
| Fuselage depth | 4.02 m | [B-xs] | 4.02 |
| Nose to nose gear | 4.09 m (13 ft 5 in) | [B] 2.2.12, 4.4 | 4.09 |
| Wheelbase | 15.60 m (51 ft 2 in) | [B] 2.2.12, 7.2.5 | 15.60 |
| Main gear track (strut centrelines) | 5.72 m (18 ft 9 in) | [B] 2.2.12, 7.2.5 | 5.72 |
| Outside of main tyres | 7.00 m (22 ft 11.5 in) | [B] 7.2.5 | 7.00 |
| Engine centreline from aircraft centreline | 4.83 m (15 ft 10 in) | [B] 2.2.12 | 4.83 |
| Nose to engine inlet lip | 13.36 m (43 ft 10 in) | [B] 2.2.12 | 13.36 |
| Horizontal stabiliser span | 14.35 m (47 ft 1 in) | [B] 2.2.12 | 14.35 |
| Winglet height | about 2.44 m (8 ft), approximate | [B] 2.2.12 | 2.8 from the wing chord plane to the top (see §8) |
| Nose to winglet tip LE / TE | 23.88 m approx / 26.01 m | [B] 2.2.12 | top chord 25.15–25.95 (from [B-dwg] plan) |

## 2. Ground clearances ([B] table 2.3.5, 737-800 with winglets)

| Dim | Item | Max (OEW) | Min (MTW) | As built |
|---|---|---|---|---|
| A | Top of fuselage | 5.56 | 5.41 | 5.15 (see §8) |
| B | Entry door 1 sill | 2.74 | 2.59 | 2.62 |
| C | Forward cargo door sill | 1.45 | 1.30 | 1.33 (painted) |
| D | Engine nacelle bottom | 0.64 | 0.48 | 0.56 |
| E | Winglet top | 6.76 | 6.50 | 6.55 |
| F | Aft cargo door sill | 1.80 | 1.65 | 1.68 (painted) |
| G | Entry door 2 sill | 3.12 | 2.97 | 2.62 (see §8) |
| H | Stabiliser tip | 5.64 | 5.49 | 5.32 |
| J | Fin tip | 12.62 | 12.37 | 12.55 |
| K | Bottom of winglet (approx) | 4.32 | 4.06 | about 3.6 (see §8) |
| E (no winglets, table 2.3.4) | Wingtip | 3.91 | 3.66 | wing chord plane 3.49 at y 16.3 |

**Pose:** the 3-view draws everything about 0.18 m lower than the clearance table puts door 1 and the
engines. The build adds SH = 0.18 m to every drawing height. The fuselage depth is stretched from the
drawing's 3.89 m to the 4.02 m of the cross-section, with the keel at z 1.13. That puts the cabin
floor, 1.54 m above the keel per [B-xs], at z 2.67, on door 1's sill.

## 3. Fuselage

### 3.1 Cross-section ([B-xs], fig 2.5.5)

The section is a double lobe, 3.76 m wide and 4.02 m deep. The widest point sits 2.10 m above the
keel and the floor 1.54 m above it. Interior trim to trim is 3.54 m and the cabin height is 2.20 m
(both [B]). The build uses this outline, normalised, as the section all along the body. It blends to
an ellipse ahead of x 1–5 m, where the radome is close to round.

| height above keel (m) | half width (m) |
|---|---|
| 0.008 | 0.206 |
| 0.074 | 0.523 |
| 0.278 | 0.965 |
| 0.602 | 1.345 |
| 1.081 | 1.650 |
| 1.537 | 1.784 (floor) |
| 2.101 | 1.881 (widest) |
| 2.700 | 1.797 |
| 3.240 | 1.531 |
| 3.659 | 1.119 |
| 3.875 | 0.745 |
| 3.983 | 0.415 |
| 4.025 | 0 (crown) |

### 3.2 Side and plan lines ([B-dwg])

Drawing heights are shown here. The frame height is `1.13 + (z - 0.95) × 4.02 / 3.89`.

| x | crown z | keel z | half width |
|---|---|---|---|
| 0 | 2.38 (tip) | 2.38 | 0 |
| 0.2 | 2.71 | 2.01 | 0.16 |
| 0.5 | 2.95 | 1.81 | 0.45 |
| 1.0 | 3.22 | 1.54 | 0.64 |
| 1.25 | 3.35 | 1.44 | 0.74 |
| 1.5 | 3.59 (windscreen kink) | 1.35 | 0.82 |
| 2.0 | 3.90 | 1.18 | 0.99 |
| 3.0 | 4.32 | 0.97 | 1.28 |
| 4.0 | 4.51 | 0.95 | 1.50 |
| 5.0 | 4.62 | 0.95 | 1.67 |
| 7.0 | 4.80 | 0.95 | 1.82 |
| 10–26 | 4.84 | 0.95 | 1.88 |
| 28 | 4.84 | 1.17 | 1.88 |
| 30 | 4.84 | 1.40 | 1.84 |
| 32 | 4.84 | 1.80 | 1.61 |
| 34 | 4.84 | 2.27 | 1.18 |
| 36 | 4.81 EST | 2.89 | 0.66 |
| 37 | 4.68 EST | 3.21 | 0.40 |
| 38.02 (end) | 4.22 EST | 3.60 | 0.17 |

- The nose tip sits about 0.5 m below the section centre (a drooped nose). The radome joint is at
  x 0.89 [B-dwg].
- The lower aft body rises from x 26.
- The tail-cone end is a tall, narrow face with the APU exhaust, 0.3 m across in the build (EST).
- The drawing hides the tail cone's upper line under the stabiliser and fin. I let it drop from
  x 35.5 to the end face (EST).

### 3.3 Doors, exits and windows

| Item | x centre | Size W × H | Sill z | Source |
|---|---|---|---|---|
| L1 entry door | 5.03 (16 ft 6 in) | 0.86 × 1.83 (34 × 72 in) | 2.62 | [B] 2.7.1, 2.3.5 B |
| L2 aft entry door | 31.80 | 0.86 × 1.83 | 2.62 | [B-dwg] x 31.37–32.23 |
| R1 / R2 service doors | 5.03 / 31.80 | 0.76 × 1.65 | 2.62 | EST. Position matches the L doors |
| Overwing exits (2 per side) | 16.70, 17.78 | 0.51 × 0.97 | centred on the window line | [B-dwg] x 16.47–16.92 and 17.55–18.00. Size EST |
| Forward cargo door (right) | 8.54 (28 ft 0.25 in) | 1.30 × 1.22 (51 × 48 in) | 1.33 | [B] 2.7.8, 2.3.5 C |
| Aft cargo door (right) | 27.95 (91 ft 8.5 in) | 1.22 × 1.22 (48 × 48 in) | 1.68 | [B] 2.7.8, 2.3.5 F |
| Passenger windows | 6.54 to 30.42, 45 per side | 0.254 × 0.356 (10 × 14 in), 0.508 m (20 in) pitch | centre z 3.59 | [WIN]. Grid aligned on the first overwing exit (EST) |
| Flight-deck windows | windscreen x 1.30–1.93, side windows 1.80–2.38 and 2.38–2.89, z 3.56–3.98 | | | [B-dwg] |
| Pilot eye | x 2.49 (8 ft 2 in from the nose), y ±0.51 (1 ft 8 in), z 3.74 (12 ft 3 in) | | | [B] 4.4 |

The window centre comes from the overwing exit outline in [B-dwg], which centres on z 3.59. That is
0.92 m above the floor.

## 4. Wing ([B-dwg] plan and front views)

| y | LE x | TE x | Note |
|---|---|---|---|
| 0.3 (inside the body) | 13.79 | 21.42 | extrapolated |
| 2.0 | 15.00 | 21.42 | |
| 5.5 | 17.55 | 21.42 | LE kink. Inboard TE is unswept |
| 5.6 | 17.60 | 21.42 | TE kink |
| 8 | 18.85 | 22.10 | |
| 12 | 20.91 | 23.26 | |
| 16 | 22.95 | 24.40 | |
| 16.3 | 23.10 | 24.47 | start of the winglet blend |

- **Sweep:** the LE is swept 35.4° inboard of y 5.5 and 27.2° outboard.
- **Area check:** the planform gives about 124 m², against the 124.6 m² usually quoted for the
  737-800.
- **Chord plane height:** z 1.98 at y 2 in the drawing (2.16 in the frame), rising 0.093 per metre
  (5.3°), from the mid-thickness in the front view [B-dwg]. The 737's often-quoted 6° dihedral is
  close.
- **Thickness, incidence, twist:** t/c 0.15 at the root, 0.12 at y 5.6 and 0.105 at the tip.
  Incidence +1°, washout −2°. All EST. The front view shows roughly 13% inboard and 11% outboard
  once the line thickness is taken off.
- **Winglet:** leaves the wing at y 16.3 on an arc and runs straight, leaning 18° outboard
  ([B-dwg] front view outer line). The top is at z 6.55 and y 17.895, with top chord 25.15–25.95
  ([B-dwg] plan view at y 17.85).

**Control and high-lift surfaces** (EST, general 737NG references; Boeing's drawings don't show them):

| Surface | y range per side |
|---|---|
| Inboard flap | 1.95–5.55, 30% chord |
| Outboard flap | 5.65–12.3, 30% chord |
| Aileron | 12.35–16.2, 25% chord |
| Flight spoilers (4) | 5.9–11.45 |
| Ground spoilers (2) | 2.3–5.2 and 11.5–12.25. They have bones but no clip |
| Krueger flaps (2) | 2.0–3.1 and 3.15–4.25 |
| Slats (4) | 5.45–16.25, 14% chord |
| Flap-track fairings | y 6.4, 8.7, 11.4 |

**Flap schedule:** detents 1, 2, 5, 10, 15, 25, 30 and 40. The Kruegers deploy from flaps 1. The
slats go to EXTEND (sealed) from flaps 1 and to FULL EXTEND (gapped) at flaps 30 and 40. From general
737NG references, EST.

## 5. Engines: CFM56-7B

| Item | Value | Source |
|---|---|---|
| Fan diameter | 1.549 m (61 in) | [W] |
| Bare engine length / width / height | 2.508 / 2.118 / 1.829 m | [W] |
| Fan blades | 24 (Wikipedia gives both 22 and 24 in different sections) | [W] |
| Nacelle at the inlet lip | 1.88 wide × 1.64 deep | [B-dwg] |
| Nacelle max | 2.25 wide × 1.89 deep at x 14.5–15, flattened bottom | [B-dwg] |
| Inlet centre | z 1.36 at the lip in the drawing (1.54 in the frame) | [B-dwg] |
| Engine axis | tilted 2.5° nose up | [B-dwg] |
| Fan cowl end | x 16.2 | [B-dwg] |
| Core nozzle | x 17.0, radius 0.41 | [B-dwg], EST |
| Plug tip | x 17.65 | [B-dwg] |
| Nacelle bottom | z 0.38 in the drawing, 0.56 in the frame | [B-dwg], [B] D 0.48–0.64 |

The nacelle sits ahead of the wing leading edge. The pylon and its aft fairing run under the wing
(shape EST).

## 6. Empennage ([B-dwg])

**Horizontal stabiliser:**

- LE x = 34.20 + 0.72 (y − 2), a 35.8° sweep.
- TE x = 37.74 + 0.334 (y − 2).
- The tip at y 7.175 has a rounded leading corner. The TE slope is set so the tip TE lands on the
  39.47 m overall length.
- The chord plane is at z 4.36 at y 2 in the drawing and rises 0.15 per metre (8.5°).
- Elevator chord is 30% (EST).

**Fin**, as (z in the drawing, LE x, TE x): (4.84, 31.76, 36.96), (6, 32.60, 37.19),
(8, 34.06, 37.58), (10, 35.51, 37.98), (12, 36.96, 38.37), (12.55, 37.36, 38.50).

- The LE is swept 35.9° and the TE 11°.
- The dorsal fin leaves the crown at x 27.8 and joins the fin LE at about z 6.4 in the drawing.
- The rudder covers 32% of the chord, from z 5.35 to the tip (EST). Thickness is 0.68 m at the root
  and 0.24 m at the tip (EST).

## 7. Landing gear

| Item | Value | Source |
|---|---|---|
| Nose tyres | 27 × 7.75-15, 12 PR: diameter 0.686 m, width 0.197 m | [B] 7.2.5 |
| Nose wheel spacing | 0.41 m (16 in) | [B] 7.2.5 |
| Main tyres | H44.5 × 16.5-21, 28 PR: diameter 1.130 m, width 0.419 m | [B] 7.2.5 |
| Main wheel spacing | 0.86 m (34 in), so wheels sit at y ±2.43 and ±3.29 | [B] 7.2.5 |
| Nose axle | (4.09, 0, 0.32) | [B]. Axle height EST, tyre 23 mm deflected |
| Main axle | (19.69, ±2.86, 0.53) | [B]. Axle height EST, tyre 35 mm deflected |
| Main gear trunnion | z 2.19, at the wing rear spar | EST. Chosen so the retracted wheels sit flush in the belly |

**Retraction:**

- The mains swing 90° inboard about a fore-aft axis. The wheels end up lying flat in the belly at
  y ±1.2, where the fuselage texture has dark wheel wells. The 737 has no doors over the main
  wheels, so the build has only a strut door on each leg.
- The nose gear swings 102° forward into a well under the flight deck. Its two doors, hinged on
  their outer edges at y ±0.40 from x 2.35 to 4.45, stand open while the gear is down. They close
  once it is up.

All of this is general 737 reference, EST.

## 8. What doesn't match, and why

1. **Top of fuselage (A, 5.41–5.56) and door 2 sill (G, 2.97–3.12).** Boeing's clearance table
   implies the aircraft sits about 0.8° nose down. Under that reading door 2's sill is 0.38 m higher
   than door 1's, and A is measured over the aft crown. The 3-view in the same document draws the
   fuselage level, and fitting that pitch would push the fin tip to about 13.3 m, which contradicts
   J (12.37–12.62) and the printed 12.55 m height. The build keeps the 3-view's level datum. The
   results:
   - door 1 sill 2.62 (in range)
   - nacelle bottom 0.56 (in range)
   - fin tip 12.55 (in range)
   - crown 5.15, 0.26–0.41 below A
   - door 2 sill 2.62, 0.35 below G
2. **Fin height.** The drawing's fin rises 7.71 m above its crown. The build stretches the fuselage
   to the cross-section's 4.02 m depth, so I scaled the fin heights by 0.96 to keep the tip at the
   printed 12.55 m.
3. **Stabiliser tip at 5.32,** against H 5.49–5.64. I kept the stabiliser height and dihedral the
   3-view shows.
4. **Winglet bottom (K, about 4.06–4.32, marked approximate).** The build's wing reaches the winglet
   blend at z about 3.5–3.6, the height the 3-view's front view and table 2.3.4's no-winglet wingtip
   (3.66–3.91) give. I kept the wing's dihedral from the drawing rather than bend it up to meet K.
5. **Winglet height:** 2.8 m from the wing chord plane to the top, against Boeing's "approx 8 ft
   (2.44 m)". The top height follows E, and the root follows the drawing's wing height (item 4).
6. **Estimates.** Control-surface spans, slat and Krueger counts, t/c and twist, the tail-cone upper
   line, door R1/R2 sizes, gear trunnion height and light positions are estimates, not Boeing data.
