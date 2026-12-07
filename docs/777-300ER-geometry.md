# Boeing 777-300ER exterior geometry spec

Reference data for building the 777-300ER procedurally in Blender. Compiled 2026-12-07.

## 0. Conventions and how to read this file

**Coordinate frame (used everywhere below):**

- **x** is in metres, measured aft from the nose tip (nose tip is x = 0).
- **y** is in metres, positive to the aircraft's right (starboard), measured from the centreline.
- **z** is in metres, measured up from the ground plane (z = 0 is the tyre contact plane).
- Angles are in degrees.

**Weight and attitude:** The z values come from Boeing's general-arrangement drawing (D6-58329-2 fig. 2.2.2). In that drawing the fuselage is level (pitch within ~0.05°), and every clearance falls at the light end of Boeing's published ranges (fin tip 18.6, nacelle bottom ~0.95, wingtip ~7.8). So treat the default pose as **near operating empty weight, fuselage datum level**. At MTOW the aircraft sits up to about 0.3 m lower. Boeing's MINIMUM clearance column (section 1.3) is the heavy case.

**Source tags:**

- **[B]** Boeing, *777-200LR/-300ER/777F Airplane Characteristics for Airport Planning*, D6-58329-2 Rev G, Dec 2024. This is a number printed by Boeing.
  https://www.boeing.com/content/dam/boeing/v2/airports/acaps/777-200LR-300ER-F_Rev_G.pdf
- **[B-dwg]** A measurement I took from the vector linework of Boeing fig. 2.2.2 (3-view, page 2-4 of [B]). I extracted the PDF's vector paths with PyMuPDF and scaled them by the drawing's own dimension lines (0.238088 m per PDF point, from the 73.86 m length callout). I checked the result against callouts Boeing prints. Nose-gear x came out at 5.894 m against Boeing's 5.89. Main-gear axle pitch came out at 1.45 m against 1.45. Outboard quarter-chord sweep came out at 31.3° against the published 31.6°. The drawing is not perfect, though. Plan-view lateral dimensions run about 0.6–2% large (fuselage width measures ~6.3 m instead of 6.20). I corrected plan-view y by ×0.9936 so that the wingtip lands at 32.40 m, and I scaled fuselage half-widths so the constant section equals 3.10 m. **Expect about ±0.15 m on [B-dwg] values.** These are estimates, not Boeing numbers.
- **[EASA]** EASA Type Certificate Data Sheet IM.A.003 (Boeing 777), Issue 20.0, 13 May 2026, Section 4 (-300ER).
  https://www.easa.europa.eu/sites/default/files/dfu/TCDS_EASA_IM_A_003_B777__Iss_20_0_2026-05-13.pdf
- **[W]** Wikipedia, "Boeing 777" (specifications, 777-300ER). https://en.wikipedia.org/wiki/Boeing_777
- **[W-GE]** Wikipedia, "General Electric GE90". https://en.wikipedia.org/wiki/General_Electric_GE90
- **[J]** Jenkinson, Simpkin & Rhodes, *Civil Jet Aircraft Design*, Data A table 4 (Boeing), Elsevier companion site. It covers the 777-200/-300, not the ER, but the tail geometry is shared.
  https://booksite.elsevier.com/9780340741528/appendices/data%2Da/table-4/table.htm
- **[AI]** aircraftinvestigation.info, 777-200 page. Its numbers came from a script and from scaled drawings, and the site calls them "indicative". Low confidence.
  https://aircraftinvestigation.info/airplanes/Boeing_777-200.html
- **[BR02]** Boeing release, 2002-10-01, about the first 777-300ER receiving raked wingtips.
  https://boeing.mediaroom.com/2002-10-01-First-Boeing-777-a-777-300ER-Receives-Raked-Wing-Tips
- **[BR03]** Boeing release, 2003-06-18, about semi-levered gear on the 777-300ER.
  https://boeing.mediaroom.com/2003-06-18-Semi-Levered-Gear-Performs-During-Boeing-777-300ER-Flight-Tests
- **[MOOG]** Moog 777 actuator datasheet, used to count control surfaces.
  https://www.moog.com/content/dam/moog/literature/Aircraft/commercial_aftermarket/moog-boeing777-datasheet.pdf
- **EST** marks my own estimate. Each one says how I got it. Treat these as modelling guesses.

---

## 1. Overall dimensions

### 1.1 Main dimensions

| Item | Value | Source |
|---|---|---|
| Overall length (nose tip to horizontal-stabiliser tip TE) | 73.86 m (242 ft 4 in) | [B] fig 2.2.2, [W] |
| Fuselage length (nose tip to tail-cone / APU exhaust end) | 73.08 m (239 ft 9 in) | [B] fig 2.2.2 |
| Wingspan (raked tips) | 64.80 m (212 ft 7 in) | [B], [W], [EASA] |
| Height to fin tip | 18.24–18.85 m (min–max). The drawing pose gives ≈18.6 | [B] table 2.3.2 dim K, [B-dwg] |
| Height (EASA nominal) | 18.5 m (60 ft 8 in) | [EASA] |
| Fuselage max width | 6.20 m (20 ft 4 in) | [B], [W] |
| Fuselage depth | 6.20 m. Side-view band centres run from z 2.66 to z 8.86, so treat the section as a circle | [B-dwg], [J] (6.20 × 6.20) |
| Cabin width (at armrest/shoulder line) | 5.82 m (229 in) | [B] fig 2.5.1 |
| Wheelbase (nose gear to main-gear centre axle) | 31.22 m (102 ft 5.3 in) | [B] fig 2.2.2 and §7.2 |
| Nose tip to nose-gear axle | 5.89 m (19 ft 4 in) | [B] fig 2.2.2 |
| Main gear track (strut centreline to centreline) | 10.97 m (36 ft 0 in) | [B] |
| Main gear outer-tyre width | 12.90 m (42 ft 4 in) | [B] §7.2 |
| Horizontal stabiliser span | 21.53 m (70 ft 7.5 in) | [B] fig 2.2.2 |
| Engine centreline spacing | 2 × 9.61 m = 19.22 m (31 ft 6.5 in each side) | [B] fig 2.2.2 |
| Nose tip to engine inlet lip | 25.76 m (84 ft 6 in) | [B] fig 2.2.2 |
| Nose tip to wing root LE (at side of body) | 26.89 m (88 ft 2.5 in) | [B] fig 2.2.2 |
| Nose tip to wingtip, forward point | 48.50 m (159 ft 1.4 in) | [B] fig 2.2.2 |
| Nose tip to wingtip, aft point | 49.11 m (161 ft 1.4 in) | [B] fig 2.2.2 |
| Wing area (reference) | 436.8 m² (4,702 ft²) | [W]. [EASA] prints 427.8 m², the legacy non-raked figure |
| Aspect ratio | 9.61 (from 64.80²/436.8) | [W] |
| Quarter-chord sweep | 31.6° | [W], [J] |
| Reference MAC | 7.08 m (278.5 in) | [EASA] §16. [J] gives 8.75 m under a different definition |

### 1.2 Clearance positions not printed as dimensions

These are read from the Boeing drawing and from the clearances figure:

| Point | x (m) | z (m), drawing pose | Source |
|---|---|---|---|
| Nose tip | 0 | ≈5.21. The nose tip sits about 0.55 m below the fuselage centreline (z 5.76) | [B-dwg] |
| Fuselage bottom, constant section | 10–55 | 2.66 | [B-dwg] |
| Fuselage top, constant section | 10–58 | 8.86 | [B-dwg] |
| Wing-body fairing lowest point | 32–41 | 2.24 | [B-dwg] |
| Nacelle lowest point | ≈27.5 | ≈0.94 | [B-dwg] |
| Wingtip | 48.5–49.1 | ≈7.75–7.88 | [B-dwg] front view |
| Stabiliser tip | ≈73.9 | ≈7.95 | [B-dwg] |
| Tail-cone lower surface at APU exhaust | 73.0 | ≈6.30 | [B-dwg] |

### 1.3 Boeing ground-clearance table (D6-58329-2 table 2.3.2, 777-300ER)

The min and max columns span the loading and attitude range. Letters are mapped from the figure on page 2-7.

| Dim | What it is (from the figure) | Min (m) | Max (m) |
|---|---|---|---|
| A | Top of fuselage at the flight deck | 8.46 | 8.78 |
| B | Door 1 sill | 4.80 | 5.13 |
| C | Forward cargo door sill | 2.88 | 3.19 |
| D | Door 2 sill | 4.92 | 5.20 |
| E | Engine nacelle bottom | 0.73 | 0.99 |
| F | Door 4 sill | 5.11 | 5.32 |
| G | Aft cargo door sill (large or small door) | 3.19 | 3.58 |
| H | Bulk cargo door sill | 3.32 | 3.76 |
| J | Door 5 sill | 5.19 | 5.66 |
| K | Fin tip | 18.24 | 18.85 |
| L | Wingtip | 7.29 | 7.90 |
| M | Horizontal stabiliser tip | 7.79 | 8.43 |

Door 3 is over the wing and Boeing does not list its sill. The drawing puts it at z ≈ 5.2, the same as door 2.

The tail-cone and aft-body clearance is not tabulated. The lower aft body rises at about 12.9° (see section 2.4).

---

## 2. Fuselage

### 2.1 Cross-section

- **Shape:** circular, outside diameter 6.20 m, radius 3.10 m [B][J]. The user brief gave about 6.19 m. Boeing and Jenkinson both give 6.20 × 6.20, so use a 3.10 m radius.
- **Centreline height:** the centre of the section sits at z ≈ 5.76 in the drawing pose [B-dwg].
- **Cabin floor:** about z 5.15–5.2, which is near the door sills (B/D/F in section 1.3). That puts the floor roughly 0.6 m below the section centre. EST.

### 2.2 Constant section

- **Starts:** x ≈ 9.8–10.0 m. Top, bottom and sides all reach their constant values at about this station [B-dwg].
- **Ends at the bottom:** x ≈ 55.0 m, where the aft-body upsweep begins.
- **Ends at the sides:** x ≈ 55.2 m in plan view.
- **Ends at the top:** x ≈ 58.5–59 m, where the dorsal fin fillet starts. The true upper skin starts to descend at about x 60.

All three stations are [B-dwg].

### 2.3 Nose profile

All values are [B-dwg] band centres. Side-view z is in the drawing pose. Plan half-width is scaled so the constant section equals 3.10.

| x (m) | z upper (m) | z lower (m) | half-width (m) |
|---|---|---|---|
| 0.05 | 5.58 | 4.85 | 0.30 |
| 0.2 | 5.74 | 4.60 | 0.47 |
| 0.5 | 5.97 | 4.43 | 0.70 |
| 1.0 | 6.23 | 4.15 | 0.96 |
| 1.5 | 6.74 | 3.95 | 1.22 |
| 2.0 | 7.03 | 3.76 | 1.45 |
| 2.5 | 7.32 | 3.63 | 1.61 |
| 3.0 | 7.55 | 3.49 | 1.82 |
| 3.5 | 7.74 | 3.34 | 1.99 |
| 4.0 | 7.90 | 3.21 | 2.15 |
| 5.0 | 8.18 | 3.01 | 2.42 |
| 6.0 | 8.40 | 2.82 | 2.66 |
| 7.0 | 8.54 | 2.73 | 2.84 |
| 8.0 | 8.74 | 2.69 | 2.98 |
| 9.0 | 8.81 | 2.66 | 3.08 |
| ≥10 | 8.86 | 2.66 | 3.10 |

The nose is drooped. The upper line climbs faster than the lower line falls, so the nose tip sits about 0.55 m below the body centreline.

**Radome:** the drawing shows a vertical joint line at x ≈ 1.1 m (z 4.2–5.95). That suggests a radome about 1.1 m long. EST, and low confidence, because Boeing's planning drawings simplify panel lines. Photos suggest the real radome is longer, possibly 1.5–2 m. Check against photos before committing.

**Flight-deck windows:**

- The drawing shows two side windows at x 1.9–2.5 and 2.5–3.05 m, with sills at z ≈ 6.15 and tops at z ≈ 6.75 [B-dwg].
- The windscreen panels sit on the nose curve ahead of them, at about x 1.0–1.9 (EST from the drawing outline).
- The 777 has 6 flight-deck windows: 2 windscreens, plus 2 side windows on each side. Taken from general reference, not verified this session.

**Pilot eye position:**

- [B] §4.4 gives the eye height as 5.5 m (18 ft 1 in, ±0.3 m) and the eye as 0.53 m (21 in) either side of the centreline.
- The eye is 3.63 m (11 ft 11 in) forward of the nose gear, so x ≈ 2.26 m. This x is derived.
- This eye height sits about 0.6 m below where the drawing places the side windows. One of the two is off. Use photos to place the window line.

### 2.4 Aft body, tail cone and APU exhaust

All values are [B-dwg].

| x (m) | z lower (m) | z upper (m) | half-width (m) |
|---|---|---|---|
| 55 | 2.66 | 8.86 | 3.10 |
| 56 | 2.76 | 8.86 | 3.06 |
| 57 | 2.90 | 8.86 | 3.01 |
| 58 | 3.02 | 8.86 | 2.94 |
| 59 | 3.22 | 8.85 | 2.84 |
| 60 | 3.43 | 8.72 | 2.73 |
| 61 | 3.66 | 8.66 | 2.60 |
| 62 | 3.89 | 8.62 | 2.45 |
| 63 | 4.12 | 8.58 | 2.28 |
| 64 | 4.35 | 8.47 | 2.04 |
| 65 | 4.58 | 8.36 | ≈1.72 |
| 66 | 4.80 | 8.25 | 1.49 |
| 67 | 5.03 | 8.12 | 1.35 |
| 68 | 5.26 | 8.00 | 1.28 |
| 69 | 5.49 | 7.87 | 1.13 |
| 70 | 5.72 | 7.72 | 0.85 |
| 71 | 5.95 | ≈7.55 | ≈0.60 |
| 72 | 6.17 | ≈7.35 | 0.33 |
| 73.0 (end) | 6.30 | ≈7.15 | ≈0.07 |

How to read this table:

- **Upsweep:** from x 60 to 72 the lower line is almost straight. Its slope is 0.228, which is a **12.9° upsweep**.
- **Plan taper:** in plan view the sides run nearly straight from (x 68.4, y ±1.33) to the tip at x 73.05.
- **Tail-cone shape:** Wikipedia calls it "blade-shaped". It is tall and narrow at the end.
- **APU exhaust:** the exhaust is the tail-cone end face at x ≈ 73.0. The drawing shows the face about 0.85 m tall (z 6.30 to about 7.15) and very narrow in plan.
- **Upper values from x 71 on:** these are EST, because the stabiliser hides the upper aft line in side view. I interpolated from x 69 to the end face.
- **Real exhaust size:** the actual exhaust duct is a round-ish nozzle about 0.5–0.6 m across, set in that face. EST from photos.

### 2.5 Doors

**Passenger doors:**

- Type A doors, 5 per side. Left doors are L1–L5 at −y, right doors are R1–R5 at +y [B][EASA].
- Size: [B] gives 1.07 m × 1.88 m (42 × 74 in), opening and door. [EASA] gives 1.067 × 1.829 m (42 × 72 in).
- The doors translate outward when opened [B]. The corners are well rounded.
- Door x positions (centres, measured from the nose) [B] fig 2.7.1:

| Door | x centre (m) | Sill z (m), [B] min–max | Drawing outline |
|---|---|---|---|
| L1/R1 | 6.74 | 4.80–5.13 | x 6.2–7.25, z 5.22–7.10 |
| L2/R2 | 17.07 | 4.92–5.20 | same height |
| L3/R3 | 32.92 | ≈5.2 (drawing) | over the wing |
| L4/R4 | 46.46 | 5.11–5.32 | |
| L5/R5 | 59.67 | 5.19–5.66 | |

**Cargo doors:** all on the **right (+y) side**. Clear-opening width × height [B] fig 2.7.5:

| Door | x centre (m) | Size W × H (m) | Sill z (m) [B] |
|---|---|---|---|
| Forward cargo | 11.80 | 2.69 × 1.70 (106 × 67 in) | 2.88–3.19 |
| Aft cargo (standard) | 51.38 | 1.78 × 1.70 (70 × 67 in) | 3.19–3.58 |
| Aft cargo (optional large) | 51.83 | 2.69 × 1.70 (106 × 67 in) | 3.19–3.58 |
| Bulk cargo | 56.45 | 0.91 × 1.14 (36 × 45 in) | 3.32–3.76 |

In the drawing the forward cargo door outline spans x 10.45–13.25 and z 3.1–5.05 [B-dwg].

### 2.6 Passenger windows

- **Window size:** 0.38 × 0.25 m (15 × 10 in, height × width) [W]. The Boeing drawing simplifies them to about 0.30 m wide.
- **Window line:** window centres sit at z ≈ 6.15 in the drawing pose [B-dwg]. That is about 0.39 m above the fuselage centreline, or about 1.0 m above the cabin floor.
- **Pitch:** 0.56 m (about 22 in) in the Boeing drawing [B-dwg]. I found no published frame pitch. EST: use 0.56 m and check spacing against a high-resolution side photo.
- **Count:** about 80–90 per side on the -300ER. EST from the drawing, which shows about 68 windows on the visible side plus gaps behind the wing and doors. Real counts vary with options, and airlines blank some windows.
- **Gaps:** windows stop around each door (about 0.6 m clear either side) and are absent over the wing-box region in the drawing. Real aircraft have windows over the wing. Only the drawing hides them.

---

## 3. Wing

### 3.1 Planform

All values are [B-dwg], aligned to the Boeing anchors (LE at side of body 26.89, tip forward point 48.50, tip aft point 49.11, span 64.80).

| Station | y (m) | LE x (m) | TE x (m) | Chord (m) | Note |
|---|---|---|---|---|---|
| Centreline (extrapolated) | 0 | 24.68 | 40.12 | 15.44 | Straight LE and unswept inboard TE extended inside the body. EST |
| Side of body (root) | 3.10 | 26.89 [B] | 40.12 | 13.23 | |
| TE kink 1 (inboard flap / flaperon) | 8.7 | 30.68 | 40.12 | 9.44 | Inboard TE is unswept, 0° |
| TE kink 2 (flaperon / outboard flap) | 11.0 | 32.26 | 40.53 | 8.27 | |
| — | 12.0 | 32.95 | 40.87 | 7.92 | |
| — | 20.0 | 38.47 | 43.59 | 5.12 | |
| Outboard flap / aileron | 22.7 | 40.33 | 44.45 | 4.12 | |
| Raked-tip TE break | 29.9 | 45.29 | 47.44 | 2.15 | |
| Raked-tip LE break | 31.0 | 46.05 | 48.24 | 2.19 | |
| Tip | 32.40 | 48.50 [B] | 49.11 [B] | 0.61 | |

**Sweep angles** (measured in plan view):

| Line | Angle | Source |
|---|---|---|
| LE, root to y 31 | **34.6°** | [B-dwg] |
| Quarter chord, outboard (y 12–28) | 31.3° measured, **31.6° published** | [B-dwg], [W][J] |
| TE, y 3.1–8.7 | 0° | [B-dwg] |
| TE, y 8.7–11 | ≈10° | [B-dwg] |
| TE, y 11–22 | ≈19° | [B-dwg] |
| TE, y 22–29.9 | ≈22.6° | [B-dwg] |
| Raked tip LE, y 31–32.4 | ≈60° | [B-dwg] |
| Raked tip TE, y 29.9–32.4 | ≈36° | [B-dwg] |

**Raked wingtip:**

- Boeing says the raked tip adds "6.5 ft (2 m)" per side [BR02].
- The span grows from 60.93 m (777-200/-300) to 64.80 m, which is 1.94 m per side.
- In the drawing the rake starts at y ≈ 29.9 on the TE and about 31.0 on the LE.
- The tip itself is a short streamwise edge about 0.6 m long at y 32.40.
- The outer corners are rounded slightly, with a radius of about 0.2 m. EST.

**Planform area check:** my planform polygon gives 457 m² including the body section, 368 m² exposed, and a geometric MAC of 9.2 m. Boeing's 436.8 m² and 7.08 m use a reference trapezoid, so these numbers should differ. Use them only as a sanity check.

### 3.2 Vertical placement, dihedral, thickness and incidence

| Item | Value | Source / derivation |
|---|---|---|
| Dihedral | **≈6°** on the chord plane | EST. In the Boeing front view the upper-surface line rises at 5.3° and the lower line at about 7° outboard. The mean of those gives the chord-plane value of about 6–6.5°. [AI] says 7° (low confidence). |
| Root chord plane height at side of body | z ≈ 4.25 | [B-dwg] front view shows upper ≈5.2 and lower ≈3.3 at y 3.5. It is a low wing, so the chord plane is about 1.5 m below the fuselage centreline. |
| Tip chord-plane height | z ≈ 7.7 | [B-dwg]. Agrees with [B] L of 7.29–7.90. |
| t/c at root (side of body) | ≈14–15% | EST from the visible depth in the front view (about 1.9 m on a 13.2 m chord) and typical supercritical transport values. |
| t/c at TE kink (y ≈ 11) | ≈11% | EST. Same method: about 0.86 m depth on a 7.9 m chord at y 12. |
| t/c at tip region | ≈9–10% | EST |
| Average t/c | 10% | [AI] (low confidence) |
| Incidence (root, relative to body datum) | ≈3.5° | [AI] (low confidence). Not published by Boeing. |
| Twist (washout) | ≈ −3° at the tip relative to the root | EST, typical for this wing class. Not published. |
| Airfoil | Boeing supercritical section | [W]. Use a supercritical-style section such as NASA SC(2)-0714 inboard to SC(2)-0710 outboard. EST, a modelling choice. |

### 3.3 Wing-body fairing

Source for the extents is [B-dwg]. The shape is EST.

- **Extent:** x ≈ 25.0 to 44.5 m.
- **Belly:** a flat bulge at z ≈ 2.24 (about 0.42 m below the fuselage bottom) from x 32 to 41. It blends back to the fuselage line by x ≈ 44.5 and starts at x ≈ 25.
- **Width:** in front view the belly is flat across about y ±2.0. It rounds up to meet the fuselage side near (y ±3.1, z ≈ 3.3).
- **Upper part:** it wraps the wing root up to about the wing upper surface. In plan view it stands about 0.1 m proud of the fuselage side between x 26.8 and 40.6.
- **Main gear wells:** these sit inside the fairing behind the wing box.

### 3.4 Control and high-lift surfaces

Spanwise extents come from drawing linework [B-dwg]. Surface types and counts come from [MOOG] and general 777 references. All of this is EST.

| Surface | y range (m) per side | Notes |
|---|---|---|
| Inboard LE slat | ≈3.5 to ≈8.0 | 1 per side ([MOOG] lists 4 inboard slat actuators for the whole aircraft) |
| Krueger flap | short span next to the pylon, inboard side (≈8–9) | 1 per side ([MOOG] lists 2 Krueger actuators) |
| Outboard LE slats | breaks at ≈10.8, 13.85, 17.1, 20.4, 23.4, 26.6, ending ≈30.5 | 6 per side. Break ticks are drawn on the Boeing plan view. [MOOG] lists 24 outboard slat actuators, which is 2 per slat. |
| Inboard flap (double-slotted) | 3.1 to 8.7 | Unswept TE |
| Flaperon | 8.7 to 11.0 | Behind the engine exhaust |
| Outboard flap (single-slotted) | 11.0 to 22.7 | |
| Aileron | 22.7 to 29.9 | Chord ≈ 25% of local chord. EST |
| Spoilers | about 3.5 to 22, ahead of the flaps | 7 per side (14 total), from general reference, unverified. The drawing shows a line about 1.15 m ahead of the inboard TE (x 38.97, y 3.5–10.4, then running to (44.3, 22.7)). It is probably the spoiler TE or flap shroud line. |
| Flap-track fairings (canoes) | y ≈ 13.8–13.9 and 19.2–19.6, plus one at y ≈ 8.5 | Front and plan views of [B-dwg]. They hang about 0.5 m below the lower surface. |

---

## 4. Empennage

### 4.1 Horizontal stabiliser

| Item | Value | Source |
|---|---|---|
| Span | 21.53 m (tip at y ±10.77) | [B] |
| Area | 101.26 m² | [J] |
| Chord at centreline (extrapolated) | LE 62.57, TE 69.75, chord 7.18 m | [B-dwg] |
| Chord at exposed root (y 2.1) | LE 64.33, TE 70.57, chord 6.24 m | [B-dwg] |
| Chord at y 4 | LE 65.93, TE 71.32, chord 5.39 m | [B-dwg] |
| Chord at y 10 | LE 70.97, TE 73.68, chord 2.71 m | [B-dwg] |
| Tip chord (y ≈ 10.6–10.77) | ≈2.3 m. LE corner rounded, radius ≈0.6 m | [B-dwg] |
| LE sweep | 40.0° | [B-dwg] |
| TE sweep | 21.5° | [B-dwg] |
| Quarter-chord sweep | 36° measured, 35° per [J] | [B-dwg], [J] |
| Dihedral | ≈7° | [B-dwg] front view. Root chord plane z ≈ 6.9 at y 2.1, tip z ≈ 7.95. EST |
| Elevator | full span of the TE, chord ≈ 25–30% | EST. Not shown in Boeing drawings. |
| Root fillet | small fillet curve into the tail cone at x 63.8–65 | [B-dwg] |

The stabiliser is an all-moving trimmable surface, pivoting near its rear spar. EST, from general reference.

### 4.2 Vertical fin

| Item | Value | Source |
|---|---|---|
| Tip height | z ≈ 18.6 in the drawing pose (Boeing K range 18.24–18.85) | [B][B-dwg] |
| Height above the local fuselage top | ≈9.9 m. [J] gives 9.24 m for its "VT height", measured from a different root | [B-dwg], [J] |
| Area | 53.23 m² | [J] |
| Chord at z 10 | LE 62.28, TE 69.92, chord 7.64 m | [B-dwg] |
| Chord at z 14 | LE 66.30, TE 71.39, chord 5.09 m | [B-dwg] |
| Chord at z 17 | LE 69.15, TE 72.49, chord 3.34 m | [B-dwg] |
| Root chord at fuselage top (z ≈ 8.6, extrapolated) | LE 60.9, TE 69.4, chord ≈8.5 m | [B-dwg] |
| Tip chord (z ≈ 18.4) | ≈2.4 m (LE ≈70.6, TE ≈73.0). The tip's leading corner is rounded with radius ≈0.6 m | [B-dwg] |
| LE sweep | 44.5° | [B-dwg] |
| TE sweep | 20.2° | [B-dwg] |
| Quarter-chord sweep | 39.6° measured, 46° per [J] | Conflict. The Boeing drawing is the better geometric source. |
| Dorsal fillet | starts on the fuselage top at x ≈ 58.4 and curves up into the fin LE at about (62.3, 10.0) | [B-dwg] |
| Thickness | ≈0.9 m at the root, ≈0.4 m near the tip | [B-dwg] front view. EST |
| Rudder | full span of the fin TE, chord ≈ 30–35% of local chord, with a tab on the lower portion | EST, general reference. Not shown in Boeing drawings. |

---

## 5. Engines: GE90-115B(L)

Engine **position** comes from [B]. Nacelle **shape** comes from [B-dwg] side and plan views.

| Item | Value | Source |
|---|---|---|
| Engine centreline y | ±9.61 m | [B] |
| Inlet lip (highlight) x | 25.76 m | [B] |
| Engine centreline z | ≈3.0 in the drawing pose | [B-dwg] |
| Nacelle bottom clearance | 0.73–0.99 m | [B] E |
| Fan diameter | 3.25 m (128 in) | GE / [W-GE]. A GE 2000 release says the fan grew from 123 to 128 in. |
| Inlet lip outer height in the drawing | ≈3.15 m (z 1.45 to 4.6). The inlet face is slightly scarfed, with the bottom lip about 0.15 m aft of the top lip | [B-dwg] |
| Inlet highlight diameter | ≈3.4 m | EST. It must clear the 3.25 m fan. The drawing is schematic here. |
| Nacelle max outer size | ≈3.85 m wide (plan) × ≈4.0 m deep (side, includes the lower accessory bulge) at x ≈ 27.5–28 | [B-dwg] |
| Nacelle max diameter, other source | 4.2 m (166 in) | [W-GE]. Larger than the Boeing drawing shows; ±0.2 m uncertainty. |
| Bare engine max width / height | 3.769 m / 3.926 m | [W-GE] |
| Bare engine length (spinner to centre-body) | 7.28 m (286.67 in) | [W-GE] |
| Fan cowl / thrust-reverser aft edge (fan nozzle exit) | x ≈ 30.75, exit diameter ≈3.0 m | [B-dwg] |
| Core cowl | tapers from x 30.75 to the core nozzle at x ≈ 32.2. Core nozzle exit diameter ≈1.4 m | [B-dwg], EST |
| Exhaust plug | conical, tip at x ≈ 33.4, z ≈ 2.9. Plug length about 1.2 m beyond the core nozzle | [B-dwg] |
| Overall nacelle + plug length | ≈7.7 m (x 25.7 → 33.4) | [B-dwg] |
| Pylon | sits on the nacelle top from x ≈ 26.3 and rises about 0.8 m to the wing lower surface (z ≈ 5.75 at y 9.8). The aft pylon fairing runs under the wing to x ≈ 40.2 at z ≈ 3.9–4.25. Width ≈1.0 m | [B-dwg], width EST |
| Fan blades | 22 wide-chord swept composite blades | [W-GE] |
| Spinner | conical, about 1.0 m base diameter | EST |

---

## 6. Landing gear

### 6.1 Positions and sizes

| Item | Value | Source |
|---|---|---|
| Nose gear axle x | 5.89 m | [B] |
| Main gear centre axle x | 37.11 m (5.89 + 31.22) | [B] |
| Main gear forward axle x | 35.66 m (axle spacing 1.45 m, 57.2 in) | [B] §7.2 |
| Main gear aft axle x | 38.58 m (axle spacing 1.47 m, 58.0 in; truck length 2.93 m, 115.2 in) | [B] §7.2 |
| Main gear strut y | ±5.485 m (track 10.97) | [B] |
| Main wheel lateral spacing (centre to centre) | 1.40 m (55 in), so wheel centres sit at y ≈ ±4.79 and ±6.18 | [B] §7.2 |
| Nose wheel lateral spacing | 0.78 m (30.8 in) | [B] §7.2 |
| Nose tyres | 43 × 17.5R17, 32PR. Diameter 1.092 m, width 0.445 m | [B][EASA] |
| Main tyres | 52 × 21.0R22, 36PR. Diameter 1.321 m, width 0.533 m. 12 main wheels | [B][EASA] |
| Tyre pressure | nose 1.50 MPa, main 1.52 MPa | [B] |
| Axle height (static) | ≈0.6 m. The tyres are deflected, so the axle sits slightly below the free radius | [B-dwg], EST |

### 6.2 Struts

- **Main gear leg:** in front view it is vertical at y ±5.49, running from the truck beam at z ≈ 0.62 up into the wing and fairing at z ≈ 3.9 [B-dwg]. That makes the visible shock strut and leg about 3.3 m from axle to trunnion. EST.
- **Main gear side brace:** runs from the leg at z ≈ 1.75 inboard and up to (y ±4.0, z ≈ 3.35) [B-dwg].
- **Main gear truck:** 6 wheels on 3 axles. On the ground the truck is level.
- **Semi-levered gear (-300ER only):** this design adds a hydraulic actuator from the front of the truck to the strut. It locks during takeoff so the aircraft rotates about the aft axle [BR03].
- **Truck tilt:** the truck tilts about 13° nose-up for landing, per a forum post (low confidence). For gear-up, model it at about 5° nose-down.
- **Nose gear:** a vertical leg at x 5.89 from the axle (z ≈ 0.6) to the fuselage bottom (z ≈ 2.75), with twin wheels [B-dwg]. Flight International (2002) reported an extendable nose-gear feature added on the -300ER to adjust attitude.

### 6.3 Retraction and doors

These are EST, from general 777 references and not verified against a primary source this session:

- **Nose gear:** retracts **forward** into a well under the flight deck. It has two long side doors that close after retraction, plus a small forward door pair.
- **Main gear:** each leg retracts **inboard** (sideways) into wells in the wing-body fairing and lower fuselage. Before retraction the truck tilts so it fits the well.
- **Main gear doors:** a strut door is hinged to the leg's outer side and closes the wing-lower-surface slot. A large fairing door covers each truck bay. Shape the doors from photos.

---

## 7. Livery reference (plain generic, no logos)

All colours below are EST, for appearance only. They are not paint specifications.

| Area | Colour |
|---|---|
| Fuselage | gloss white, about #F4F5F2 |
| Lower fuselage / belly (optional band below the window line or from about the wing-root line) | light grey, about #C9CCCF. Many operators use all-white instead. |
| Wing and horizontal-stabiliser upper surfaces, fairings | Boeing grey (the BAC 707 family), about #A5A8AB. Lower surfaces are the same grey. |
| Wing and stabiliser leading edges, slat noses | silver-grey metallic with bare erosion strips, about #C5C9CD, metallic 0.8 |
| Engine nacelles | white, or the airline colour. Inlet lip polished aluminium (metallic, rough 0.2). Fan face and blades dark grey, about #2B2E31. |
| Spinner | dark grey with the white spiral marking GE spinners carry. EST, from photos. |
| Exhaust plug and core nozzle | heat-tarnished grey-brown metal, about #6E6A64 |
| Fin and rudder | white, or the airline colour |
| Landing gear legs and wheels | light grey or white legs, silver wheels, black tyres |
| Windows | very dark, about #111418, slightly reflective |
| Flight-deck window frames | painted black surround is common. Optional. |

Walkway and no-step stencils on the wing are thin black or dark-grey lines.

---

## 8. Free three-view drawings with dimensions

No 3D models were downloaded or used.

| Drawing | URL | Licence / terms |
|---|---|---|
| Boeing D6-58329-2 Rev G (fig. 2.2.2 is a vector 3-view with dimensions, plus door, cargo-door, gear-footprint and clearance figures). This file is the main source for this spec. | https://www.boeing.com/content/dam/boeing/v2/airports/acaps/777-200LR-300ER-F_Rev_G.pdf | © 2024 Boeing, All Rights Reserved. Posted free for airport planning. It carries no open licence, so use it for measurements and do not copy the artwork. |
| Boeing CAD 3-view (AutoCAD .dwg/.dxf in a .zip), 777-300ER. Boeing says it is accurate to within ±6 in. Not downloaded. It is probably the most precise free planform source, so the next step is to pull its coordinates directly. | https://www.boeing.com/content/dam/boeing/v2/airports/dwgs/7773er.zip (index: https://www.boeing.com/commercial/airports/3-view) | Boeing copyright, provided "for airport planning purposes". No explicit licence. Same caution as above. |
| Boeing D6-58329 Rev E (777-200/-200ER/-300) | https://www.boeing.com/content/dam/boeing/v2/airports/acaps/777-200-200ER-300_Rev_E.pdf | Same as Boeing above |
| Wikimedia Commons "Boeing 777 family v1.0.png" by Julien.scavini (777-200/-300 side, top, front and section; not the ER; 1200×2220 px) | https://commons.wikimedia.org/wiki/File:Boeing_777_family_v1.0.png | CC BY-SA 3.0, which requires attribution and share-alike if you redistribute a derivative image |
| the-blueprints.com 777-300ER | https://the-blueprints.com/blueprints/modernplanes/boeing/42131/view/boeing_777-300er | Free to view. The vector version is paid. Site terms restrict reuse, so use it for viewing only. |

---

## 9. Biggest uncertainties

1. **Wing section data** has no published Boeing source: t/c distribution, incidence, twist, and exact dihedral. The values here are estimates (14–15% / 11% / 9–10%, about 3.5°, about −3°, about 6°).
2. **Nacelle outer diameter:** the Boeing drawing shows about 3.85–4.0 m. Wikipedia says 4.2 m. The fan is a firm 3.25 m.
3. **Vertical-fin quarter-chord sweep:** 39.6° from the Boeing drawing against 46° in Jenkinson. I trust the drawing.
4. **Radome length and flight-deck window placement:** the drawing is simplified. Boeing's eye height of 5.5 m sits about 0.6 m below the drawn side-window band.
5. **Plan-view lateral scale of the Boeing drawing** runs 0.6–2% large. I corrected it here, but the residual error is about ±0.1 m on lateral values. Getting the Boeing DXF (±6 in) would settle most [B-dwg] numbers.
6. **Control-surface spanwise breaks, gear-door shapes and retraction details** are estimates from drawing linework and general references.
