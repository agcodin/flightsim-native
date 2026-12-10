# Airbus A320-200 exterior geometry spec

Reference data for building the A320-200 (CFM56-5B, wingtip fences) procedurally in Blender
(`Aircraft/A320_200/build.py`). Compiled 2026-12-10. No third-party 3D model was used, opened or
consulted. Every number below is either printed in one of the sources or measured from the vector
linework of Airbus's own general-arrangement drawing, as marked.

## 0. Conventions and sources

**Frame:** x metres aft of the nose tip, y metres to the right of the centreline, z metres up from the
ground (tyre contact plane). Angles in degrees.

**Pose:** the AC general-arrangement drawing (fig. 2-2-0-991-004) shows the fuselage level, with the
fin tip at 11.77 m, the published height. The ground-clearance table (2-3-0) puts that pose between
its light (OEW) and maximum-ramp-weight columns, so treat the default pose as a typical static
weight with the cabin floor level.

**Source tags:**

- **[AC]** Airbus, *A320 Aircraft Characteristics – Airport and Maintenance Planning*, rev. May 01/23
  (airbus.com, `Airbus-techdata-AC-A320_0523.pdf`). A number printed by Airbus.
- **[AC-dwg]** My measurement of the vector paths of AC fig. 2-2-0-991-004 sheets 1 and 2 (side, front
  and plan views, wingtip-fence version), extracted with PyMuPDF. The aircraft silhouette is one filled
  path per view. Scale: 37.57 m / 302.0 pt = 0.1244 m/pt, from the overall length. That scale also
  reproduces the published span (34.10 → 34.0–34.1), height (11.77 vs 11.76), fuselage depth (4.14 →
  4.15) and fuselage width (3.95 → 3.91). The drawing's gear and engine callouts (5.07, 12.64, 11.19,
  5.75) do not sit at that scale; they read about 2 % long, so for those the printed numbers win.
  Expect about ±0.1 m on [AC-dwg] values.
- **[W]** Wikipedia, "Airbus A320 family" (length 37.57/37.6 m, 3.95 m fuselage, 25° sweep, fences on
  the -200). https://en.wikipedia.org/wiki/Airbus_A320_family
- **[W-CFM]** Wikipedia, "CFM International CFM56" (-5B: 68.3 in / 1.735 m fan, 36 blades for the -5
  family, 2.60 m engine length). https://en.wikipedia.org/wiki/CFM_International_CFM56
- **[J]** Jenkinson, Simpkin & Rhodes, *Civil Jet Aircraft Design*, Data A table 1 (A320-200 column).
  https://booksite.elsevier.com/9780340741528/appendices/data-a/table-1/table.htm
- **EST** my own modelling estimate; each says how it was chosen.

## 1. Overall dimensions

| Item | Value | Source | As built |
|---|---|---|---|
| Overall length = fuselage length | 37.57 m | [AC] 2-2-0, [J] | 37.57 |
| Span over wingtip fences | 34.10 m | [AC] 2-2-0, [W] | 34.10 |
| Span without fences | 33.91 m | [J], [W] | wing tip at y ±17.0 |
| Height (drawing pose) | 11.77 m | [AC-dwg]; 11.76 [W] | 11.77 |
| Fin tip height, light / MRW | 12.08 / 11.81–12.00 m | [AC] 2-3-0 VT | |
| Fin height above fuselage top line | 5.87 m | [AC] 2-2-0 | 5.83 |
| Fuselage width / depth | 3.95 / 4.14 m | [AC] 2-2-0, [J] | 3.95 / 4.14 |
| Cabin width (floor level, side wall) | 3.63 m | [AC] 2-5-0 | |
| Nose tip to nose-gear axle | 5.07 m | [AC] 2-2-0 | 5.07 |
| Wheelbase | 12.64 m (12.63 [J]) | [AC] 2-2-0 | 12.64 |
| Main gear track | 7.59 m (7.60 [J]) | [AC] 2-2-0 | 7.59 |
| Main gear width over tyres | 8.95 m | [AC] 2-2-0 | 8.95 |
| Main wheel spacing | 0.93 m (927.10 mm) | [AC] 2-2-0, 2-9-0 | 0.927 |
| Nose wheel spacing | 0.50 m | [AC] 2-2-0, 2-9-0 | 0.50 |
| Engine centreline y | ±5.75 m | [AC] 2-2-0 | 5.75 |
| Nose to CFM56 inlet lip | 11.19 m | [AC] 2-2-0 (11 m approx. in 2-12-0) | 11.19 |
| Horizontal tail span | 12.45 m | [AC] 2-2-0, [J] | 12.45 |
| HT tip chord | 1.24 m | [AC] 2-2-0 | 1.21 |
| Wing root chord at side of body | 6.07 m | [AC] 2-2-0 | 6.06 |
| Wing tip chord | 1.50 m | [AC] 2-2-0 | 1.50 |
| Wingtip fence chord | 1.82 m | [AC] 2-2-0 | 1.82 |
| Nose to wingtip fence trailing point | 22.40 m | [AC] 2-2-0 | 22.40 |
| Quarter-chord sweep | 25° | [W], [J] | 24.6 (from planform) |
| Wing area / MAC / taper | 122.4 m² / 4.29 m / 0.24 | [J] | not used directly |
| HT sweep / area | 29° / 31.0 m² | [J] | LE 32.6° from drawing |
| Fin sweep / area / height | 34° / 21.5 m² / 6.26 m | [J] | LE 40.5° from drawing |

## 2. Fuselage

### 2.1 Cross-section

Two half-ellipses sharing a 1.975 m half-width at z 3.90: upper lobe 2.04 m tall (crown 5.94), lower
lobe 2.10 m (keel 1.80), so the depth is the published 4.14 m and the width 3.95 m. The split is EST:
the A320 section is slightly taller than wide, with the widest line near window-sill height; the AC
cross-section (2-5-0) shows the cabin's widest point a little above the floor. Crown 5.94 and keel 1.80
come from [AC-dwg] (5.92–5.96 and 1.78–1.81) and agree with [AC] 2-3-0 F1/F3 (fuselage bottom/top fwd
1.72–1.83 / 5.87–5.97 across the weight columns).

Constant section from x 6.0 to 24.0 [AC-dwg].

### 2.2 Nose profile [AC-dwg]

The drawing's half-width (1.955 in the constant section) is scaled by 1.975/1.955.

| x | crown z | keel z | half-width (drawing) |
|---|---|---|---|
| 0.0 | 3.14 | 3.14 | 0 |
| 0.1 | 3.44 | 2.80 | 0.25 |
| 0.2 | 3.57 | 2.68 | 0.36 |
| 0.3 | 3.66 | 2.59 | 0.46 |
| 0.5 | 3.82 | 2.46 | 0.635 |
| 1.0 | 4.10 | 2.25 | 0.96 |
| 1.5 | 4.41 | 2.10 | 1.18 |
| 2.0 | 4.90 | 1.98 | 1.365 |
| 2.5 | 5.21 | 1.90 | 1.525 |
| 3.0 | 5.42 | 1.85 | 1.655 |
| 3.5 | 5.58 | 1.82 | 1.765 |
| 4.0 | 5.71 | 1.80 | 1.85 |
| 5.0 | 5.87 | 1.80 | 1.94 |
| 6.0 | 5.94 | 1.80 | 1.955 |

The nose is interpolated in squared distance from the tip (as on the 777), which gives the rounded
A320 nose. The steeper crown between x 1.5 and 2.0 is the windscreen.

**Flight deck** [AC-dwg] side view: windscreen from (1.20, 4.18) up to about x 2.05; sliding window
x 1.84–2.44; fixed window x 2.51–3.14; sills 4.13–4.22, tops 4.64. [AC] 2-3-0 CP1 ("pilot view",
the windscreen sill) is 4.17–4.31 m, matching. The window tops were raised to 4.71 (EST) so that they
sit above the published eye height.

**Captain eye** [AC] 4-4-0: 2.41 m aft of the nose tip, 4.56 m above the ground, 0.53 m either side
of the centreline. Built eye point: (2.41, −0.53, 4.56).

### 2.3 Tail cone [AC-dwg]

| x | crown z | keel z | half-width |
|---|---|---|---|
| 24.0 | 5.94 | 1.80 | 1.975 |
| 26.0 | 5.94 | 1.93 | 1.975 |
| 28.0 | 5.94 | 2.22 | 1.955 |
| 29.0 | 5.93 | 2.44 | 1.855 |
| 30.0 | 5.91 | 2.66 | 1.705 |
| 31.0 | 5.89 | 2.88 | 1.545 |
| 32.0 | 5.86 | 3.10 | 1.355 |
| 34.0 | 5.76 | 3.64 | 1.00 (EST, hidden by the HT in plan) |
| 35.5 | 5.64 | 4.06 | 0.765 |
| 36.5 | 5.52 | 4.34 | 0.55 |
| 37.0 | 5.45 | 4.50 | 0.39 |
| 37.57 | 5.27 | 4.78 | 0.17 |

The crown under the fin is hidden by the fin in side view; 29–35 m is interpolated between the
visible crown ahead of the fin and the visible cone top behind it. [AC] 2-3-0 AP (APU exhaust) is
4.56–4.84 m; the built end-face centre is 5.03 m.

### 2.4 Doors, exits and windows

| Item | x centre | size (w × h) | sill z | Source |
|---|---|---|---|---|
| Fwd pax door (1L/1R) | 5.04 | 0.81 × 1.85 | 3.45 | [AC] 2-7-0 figs 003, 022; sill [AC] 2-3-0 D1 3.38–3.48 |
| Overwing exit 1 | 14.43 | 0.51 × 1.02 (EST from 0.50 in fig 023) | 3.90 | [AC] 2-7-0; sill D2 3.86–3.97 |
| Overwing exit 2 | 15.28 | same | 3.90 | [AC] 2-7-0; D3 |
| Aft pax door (4L/4R) | 29.53 | 0.81 × 1.85 | 3.45 (level floor) | [AC] 2-7-0 figs 003, 024 |
| Fwd cargo door (R) | 8.16 | 1.82 × 1.24 | 1.92 | [AC] 2-7-0 fig 025; sill C1 |
| Aft cargo door (R) | 22.69 | 1.82 × 1.23 | 2.02 | [AC] 2-7-0 fig 027; sill C2 |
| Bulk cargo door (R) | 26.29 | 0.95 × 0.77 | 2.25 | [AC] 2-7-0 fig 028; sill C3 |

Cabin windows [AC-dwg]: centres in two groups, 15 windows from x 6.17 and 23 from x 15.94, pitch
0.535 m (the drawing gives 0.539 forward and 0.532 aft), plus one window in each overwing exit.
Centre z 4.55, drawn 0.19 × 0.34; built 0.22 × 0.32 (EST, typical A320 window).

### 2.5 Belly fairing

x 10.6–21.3, flat bottom at z 1.66 from x 13.5 to 19.8 (EST from [AC-dwg] lowest line 1.70 at x
18.3–19.8 and [AC] 2-3-0 BF1 1.60–1.72), 0.16 m wider than the fuselage each side, meeting the
fuselage side at z ≈ 3.25.

## 3. Wing

Planform [AC-dwg], straight leading edge and unswept inboard trailing edge:

| y | LE x | TE x | Note |
|---|---|---|---|
| 0 | 11.88 | 18.95 | extended to centreline |
| 1.975 | 12.89 | 18.95 | side of body; chord 6.06 ([AC] 6.07) |
| 6.45 | 15.19 | 18.95 | trailing-edge kink |
| 17.0 | 20.58 | 22.08 | tip; chord 1.50 [AC]; LE 20.58 = 22.40 − 1.82 [AC] |

The drawing's LE line is x = 11.88 + 0.5136 y (27.2° LE sweep), TE outboard of the kink 0.30 m per m.
The tip lands within 0.05 m of the [AC] callouts.

Vertical: chord plane at z 3.00 at the side of body, dihedral 5.0° (EST: the front-view silhouette
of [AC-dwg] gives about 4.3° on the upper surface line and an upper tip at z ≈ 4.42; 5° reproduces
that tip height). Built wing tip chord plane z 4.33. Thickness 15 % at the root, 12.5 % at the kink,
10.5 % at the tip, incidence 2.5° washing out 3° (all EST, typical for the type; the A320 sections are
not published).

**Wingtip fence:** 1.82 m chord from x 20.58 to 22.40 [AC]; top and bottom at z 4.80 and 3.83 as
built. [AC] 2-3-0 W1/W2 (fence top/bottom) 4.71–4.86 / 3.74–3.89.

**Movables (EST, from the A320's known layout, positions read from the drawing's panel lines where
visible):** 5 slats per side (one inboard of the pylon at y 2.85–4.75, four outboard 6.75–16.85, 13 %
chord); inboard flap y 2.15–6.42 (1.45–1.05 m chord), outboard flap 6.48–12.70 (28 % chord); aileron
12.75–16.40 (24 % chord); 5 spoilers (one inboard of the engine, four outboard); flap-track fairings
at y 4.4, 8.4 and 12.1 ([AC] 2-3-0 T2–T4 bottoms 2.6–3.5 m; the drawing's front view shows the
outer two at z ≈ 3.03 and 3.37).

## 4. Empennage [AC-dwg]

**Horizontal stabiliser:** LE x = 32.83 + 0.64 (y − 2), TE x = 35.80 + 0.222 (y − 2); stations
(0, 31.55, 35.36), (1.5, 32.51, 35.69), (6.225, 35.53, 36.74). Chord plane z 4.62 at the centreline,
dihedral 6° (EST; the front view shows about 5.7° on the upper line). Built tip z 4.48–5.33; [AC]
2-3-0 HT tip 5.29–5.56. Elevator 30 % chord (EST).

**Fin:** LE z = 7.19 + 1.17 (x − 31) (40.5° LE sweep), TE z = 8.47 + 4.52 (x − 36), tip at z 11.77 from
x 34.91 to 36.73 (tip chord 1.82). Root section at z 5.4: x 29.47–35.32. Dorsal fillet leaves the
crown at x 28.6 (crown 6.02 at x 29, 6.38 at 30, 7.19 at 31). Thickness 0.60 m at the root, 0.20 m at
the tip, rudder 31 % chord from z 6.15 (EST).

## 5. Engines: CFM56-5B

| Item | Value | Source |
|---|---|---|
| Inlet lip x | 11.19 m | [AC] 2-2-0 |
| Centreline y | ±5.75 m | [AC] 2-2-0 |
| Centreline z | 1.78 m | [AC-dwg] front view (nacelle circle centre) |
| Nacelle outside diameter, 0.93 m aft of lip | 2.10 m | [AC] 2-12-0 fig 028 A-A |
| ... at 2.23 m | 2.07 m | fig 028 B-B |
| ... at the fan reverser | 1.90 m | fig 028 C-C |
| ... at the fan nozzle exit (3.43 m) | 1.80 m outer, 1.20 m core cowl | fig 028 D-D |
| Primary nozzle exit | about 1.2 m aft of the fan nozzle | fig 028 |
| Overall nacelle depth | 2.30 m (accessory bulge underneath) | fig 028 |
| Nacelle lowest point | 0.57–0.67 m | [AC] 2-3-0 N1 (CFM 5B); built 0.57 |
| Fan diameter / blades | 1.735 m / 36 | [W-CFM] |
| Engine length | 2.60 m | [AC] 2-12-0 fig 027, [W-CFM] |

Pylon and aft pylon fairing shapes are EST.

## 6. Landing gear

| Item | Value | Source |
|---|---|---|
| Nose tyres | 30 × 8.8 R15 (762 × 224 mm) | [AC] 7-2-0 standard tyres |
| Main tyres | 46 × 17 R20 (1168 × 432 mm) | [AC] 7-2-0 standard tyres |
| Main gear trunnion y | ±3.795 m | [AC] 2-9-0 fig 011 |
| Main leg length, extended / stroke | 2.869 m / 0.470 m | [AC] 2-9-0 fig 011 |
| Main retraction | inboard, 80.5° | [AC] 2-9-0 fig 011 |
| Nose leg pivot to axle, extended / stroke | 1.957 m / 0.430 m | [AC] 2-9-0 fig 015 |
| Nose leg rake / retraction | 9° / forward 92°, bay FR9–FR20 | [AC] 2-9-0 figs 014, 015 |
| Main gear door | x 16.36–18.19, hinged near the centreline (0.49 m), 1.76 m wide, opens 84° | [AC] 2-7-0 fig 029 |
| Axle heights (static) | nose 0.35, main 0.544 | EST: tyre radius less about 0.03–0.04 m deflection |
| Main trunnion z | 3.20 | EST: static leg 2.66 m, inside the stroke; keeps the retracted wheels inside the fairing |
| Nose pivot z | 2.35 | EST: keeps the retracted wheels above the keel |

## 7. Lights (positions from [AC] 2-10-0 fig 009, placed on the built surfaces)

Nav lights at the fence leading edge, wing strobes at the fence trailing edge, white tail light and
tail strobe on the tail-cone end, upper beacon on the crown above the wing, lower beacon under the
belly fairing, retractable landing lights under the wing root just outboard of the fairing.

## 8. Livery

Original house scheme, not any airline's: white upper body, deep teal belly (sRGB 0.02, 0.27, 0.30)
below z 3.05, a thin amber pinstripe above it, teal fin and rudder, grey wings, white nacelles.

## 9. Known differences from the published data

- The drawing's gear and engine callouts read about 2 % long against its own outline scale. The model
  follows the printed numbers for those and the outline for the shapes, so the wing sits about
  0.3 m further aft of the engine lip than the drawing shows.
- The A320's main wheels are open to the airflow when retracted. Here the 1.76 m main door, sized from
  [AC] fig 029, closes under them.
- Movable surface spans, airfoil thickness, twist, flap chords, the section split and the dihedral are
  estimates.
