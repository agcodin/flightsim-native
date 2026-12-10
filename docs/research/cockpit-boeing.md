# Boeing 737-800 and 777-300ER flight deck layout research

Compiled 2026-12-10 for rebuilding the procedural cockpits in `Game/Source/FlightSim/Cockpit.cpp`.
Only web pages were read. No images, drawings or 3D models were copied. Two PDFs that the fetch tool
cached on its own were read as text for their printed numbers.

## 0. How to read this file

### Source tags

Every number carries one tag.

- **[B]** is printed by Boeing in an Airport Planning (ACAPS) document. These are the eye positions
  already used in `docs/737-800-geometry.md` and `docs/777-300ER-geometry.md`.
- **[M]** comes from "Boeing 737 Measurements for Home Flight Simulator Flight Deck Building" by Mark
  (markuspilot.com). He combined his own measurements of a real 737 with numbers gathered online, and
  he gives about 10 mm accuracy. It does not name the 737 variant, but the panel names match the
  classic/NG flight deck, which kept the same shell and console footprint. This is the main
  dimensional source for the 737.
  https://static1.squarespace.com/static/65adac2e87311231700e4b1e/t/65d026ac39fd0c4a7a73dcda/1708140216573/737+Flight+Deck+Measurements.pdf
- **[F]** is a forum or home-cockpit vendor figure, read through search-engine summaries because
  AVSIM blocks automated fetches. The URL is given each time. These are rougher than [M].
- **[K]** is layout knowledge (which control sits next to which) that matches FCOM panel
  descriptions and common reference photos, but I could not fetch a page that prints it this
  session. The order is reliable. The exact spacing is not. Check each against a real flight deck
  photo before final placement.
- **[E]** is my estimate. Each one says how I got it.

### Frame used in the Build spec

- Origin at the **captain's design eye**.
- **x forward**, **y right**, **z up**, in metres.
- The aircraft centreline is at y = +0.51 (737) or y = +0.53 (777) [B]. The first officer's side is
  the mirror image about that line.
- To convert to the engine's cockpit frame (x aft from the nose, see `FCockpitSpec::Eye`), use
  `code = Spec.Eye + (-x, y, z)`.

### What the current code gets wrong (short list)

- Both types use one generic panel. The 777 panel is 2.5 m wide (`PanelHalfW = 1.25`), against an
  estimated 1.8 m. The 737 panel is close in width but has no lower centre DU stack and no tilt.
- Six screens sit at one height in a single row. In reality five DUs sit in a row and the sixth is
  below the centre (737) or down on the aisle stand (777).
- The overhead is one sloped sheet of random buttons. The real 737 overhead is two flat panels at
  about 26° and 17.5°, 0.67 m wide, starting only 0.10 m aft of the MCP.
- The 777 has no trim wheels. The 737 has big ones on both sides of the throttle quadrant. Both
  should have them modelled per type, not shared.
- `FCockpitSpec::B777()` keeps the header default eye (x 4.2, z 6.2 in its frame). ACAPS puts the eye
  3.63 m ahead of the nose gear (x ≈ 2.26) at 5.5 m ±0.3 above ground. Check that frame before
  placing anything relative to the eye.

---

## 1. Boeing 737-800

### 1.1 Shell and reference heights

All heights are above the flight deck floor. The rudder pedal floor under each pilot's feet is a
raised platform 70 to 75 mm above it [M].

| Item | Value | Tag |
|---|---|---|
| Captain eye from centreline | 0.51 m (1 ft 8 in) | [B] |
| Eye from nose, eye above ground | 2.49 m, 3.74 m | [B] |
| Eye above flight deck floor | about 1.13 m | [E] Boeing's seat-setting check (sight along the glareshield top, see the annunciators and the bottom of the ND, per [pprune](https://www.pprune.org/flight-testing/352026-question-boeing-737-500-design-eye-reference-point.html)) puts the eye just above the glareshield top, which [M] gives as 1.075 m. The code uses 1.12. |
| MIP face to aft bulkhead | 1.325 m (measured at the MIP lower edge) | [M] |
| Aft bulkhead width | 2.40 m at the circuit breaker panels, 2.45 m at the fuselage sidewall | [M] |
| Top of aft overhead, top of door | 1.69 m, 1.89 m | [M] |
| Flight deck door | 0.56 m wide, 1.89 m high | [M] |
| Jump seat | 0.41 wide, 0.42 long, backrest 0.38 m from the aft bulkhead | [M] |

### 1.2 Main instrument panel (MIP)

**Shape.** A nearly flat panel across the cockpit, a bit under 1.5 m wide. [M] and a second
measurement sheet ([Scribd CABINA-B737](https://www.scribd.com/document/405938753/CABINA-B737-pdf),
via search summary) give 1.48 m and 1.49 m. It is split into P1 (captain), P2 (centre) and P3 (first
officer) [K]. The outer ends, outboard of each PFD, follow the sidewall and angle aft a little [K/E].
I estimate a lean back of about 10° at the top [E]. Below the panel there are knee panels down to
about 0.58 m above the floor ([AVSIM thread 132941](https://www.avsim.com/forums/topic/132941-plans-cockpit-dimensions-etc/), via search summary) [F].

**Display units.** There are six identical ARINC D-size LCD units, 8 × 8 in (203 × 203 mm) outside
the bezel ([Scribd B737 measurements](https://www.scribd.com/document/155765738/B737-Measurements),
via search summary) [F]. The visible picture is smaller. I use 170 mm square [E]. Their arrangement:

- Captain outboard DU (normally the PFD) and inboard DU (normally the ND), side by side [K].
- Upper centre DU (engines), on the centreline [K].
- Lower centre DU, directly below the upper DU, still on the MIP [K].
- First officer inboard DU (ND) and outboard DU (PFD), mirrored [K].
- [M] gives the bottom edge of the PFD/ND as 630 mm above the floor (550 mm above the rudder floor).

**A height conflict to resolve with a photo.** [M] puts the top of the forward electronic panel
(CDUs), which meets the MIP lower edge on the centreline, at 505 mm above the rudder floor
(about 0.58 m above the deck). A full 8-in lower DU must sit above that, so the upper DU cannot sit at
the same height as the PFD/ND row. Either the upper and lower DU stack sits about 0.09 m higher than
the PFD/ND row, or one of [M]'s heights is measured from a different floor. The Build spec reads the
CDU heights as above the deck (top 0.505 m) and stacks the lower DU from 0.505 to 0.71 m and the upper
DU from 0.72 to 0.92 m, so the upper DU ends up about 0.09 m above the PFD/ND row. Marked [E].

**Other main panel items** (positions are [K] for order, [E] for numbers):

- Annunciator strip above each PFD/ND pair: A/P, A/T and FMC disconnect lights, speedbrake
  armed/do-not-arm, stab out of trim [K].
- Captain clock at the outboard end of P1, beside the PFD. The first officer clock is mirrored [K].
- Integrated standby flight display (ISFD) in the standby cluster on P2, between the pilots
  ([aviationhunt](https://aviationhunt.com/?p=6918),
  [flaps2approach](https://www.flaps2approach.com/journal/tag/MIP)). I place it left of the lower DU,
  under the captain's ND [K/E]. The standby magnetic compass is on the windshield centre post [K].
- Landing gear lever, the three-position NG lever, on the centre panel right of the lower DU, with
  the gear position lights (three green, three red) above it [K]. The NG handle sits closer to the
  panel than most replicas ([flaps2approach](https://www.flaps2approach.com/journal/tag/MIP)).
- Flap position indicator, autobrake selector, antiskid INOP light and brake pressure gauge on the
  first officer's side, right of the gear lever, under the FO's ND [K]. A home builder lists the
  gear indicator, clock annunciators and brake pressure gauge on the FO side
  ([search summary of a 737 build note](https://www.flaps2approach.com/journal/tag/ISFD)).

### 1.3 Glareshield (P7)

| Item | Value | Tag |
|---|---|---|
| Glareshield aft face (the MCP face) | 0.31 m aft of the MIP | [M], also "depth MCP to main panel 31 cm" [F] |
| Glareshield depth (front to windshield) | 0.495 m at the warning lights, 0.46 m at the EFIS, 0.42 m at the MCP | [M] |
| Width | 1.48 m mid-depth between the window posts, 1.30 m across its aft face | [M] |
| Height of MCP face | 85 mm (75 mm panel + 10 mm light strip) | [M] |
| Floor to MCP front | 0.99 m | [F] [AVSIM 132941](https://www.avsim.com/forums/topic/132941-plans-cockpit-dimensions-etc/) |
| MCP (CPFlight replica) | 471 × 73 mm | [F] [aviationmegastore](https://www.aviationmegastore.com/en/sim/b737-mcp-el-cp-flight-mcp737el-87818.html) |
| EFIS control panel | 115 × 62 mm | [M] |

The glareshield top is textured foam on the real aircraft
([flaps2approach](https://www.flaps2approach.com/journal/tag/MIP)).

**MCP sections, left to right** [K]:

1. Captain COURSE window and knob
2. Captain F/D switch, with the MA light
3. A/T ARM switch
4. N1, SPEED and C/O buttons
5. IAS/MACH window and knob, with SPD INTV
6. VNAV, LVL CHG
7. HEADING window, knob and bank angle selector, HDG SEL
8. APP, VOR LOC, LNAV
9. ALTITUDE window and knob, ALT HLD, ALT INTV
10. VERT SPEED window and thumbwheel, V/S
11. CMD A, CMD B, CWS A, CWS B, with the A/P DISENGAGE bar below
12. First officer F/D switch, FO COURSE window and knob

**Either side of the MCP, inboard to outboard** [K]: the EFIS control panel, then the FIRE WARN and
MASTER CAUTION lights with the six-light system annunciator panel below them. That last group sits
almost straight ahead of each pilot.

### 1.4 Overhead (P5)

Two flat panels, 0.67 m wide, centred on the aircraft centreline [M].

| Panel | Length along the slope | Forward edge above floor | Aft edge above floor | Slope from horizontal | Tag |
|---|---|---|---|---|---|
| Forward overhead | 0.675 m | 1.285 m | 1.585 m | about 25° (26° from the heights) | [M] |
| Aft overhead | 0.370 m | 1.590 m | 1.690 m | about 17.5° | [M] |

The forward overhead's lower forward edge is 0.10 m aft of the MCP [M]. The aft overhead's aft edge
is level with the aft bulkhead [M]. A second set of figures gives 1.30 m and 1.58 m for the forward
overhead and the same tilt ([AVSIM 132941](https://www.avsim.com/forums/topic/132941-plans-cockpit-dimensions-etc/), via search summary) [F].
These two checks agree with each other. 0.31 + 0.10 + 0.675 cos 26° + 0.37 cos 17.5° = 1.37 m
against [M]'s 1.325 m from MIP to bulkhead.

**Forward overhead contents** ([aviationhunt P5 list](https://aviationhunt.com/?p=6918)), laid out in
three columns seen from the seat [K, rough]:

| | Left column | Centre column | Right column |
|---|---|---|---|
| Aft row (top as seen) | Flight controls (A/B, spoilers, ALTN flaps, yaw damper) | Electrical metering, battery, ground power, bus transfer, generators, APU generator | Cabin pressurisation |
| Upper middle | VHF NAV / IRS / FMC transfer, display source | Standby power, generator drive | Bleed air: packs, isolation valve, engine and APU bleeds |
| Lower middle | Fuel: crossfeed, pumps | APU switch, equipment cooling, emergency exit lights, passenger signs | Air conditioning temperature; hydraulic pumps; window and probe heat; anti-ice |
| Forward row (bottom) | Landing, runway turnoff and taxi lights | Engine start switches and ignition, wipers | Logo, position, beacon, wing and wheel-well lights |

**Aft overhead** [aviationhunt, K]: IRS mode selectors and IRS display, engine panel (EEC), oxygen,
leading-edge devices annunciator, stall and Mach warning tests, flight recorder.

### 1.5 Pedestal

The pedestal runs from the MIP lower edge back almost 1.1 m. Front to back [M]:

| Section | Length (x) | Width (y) | Top height | Notes |
|---|---|---|---|---|
| Forward electronic panel (P9): two CDUs side by side | 0.225 m | 0.515 m | 0.505 m at the MIP, 0.39 m at its aft edge, above the rudder floor | Slopes about 30°. Its upper edge abuts the MIP lower edge (0.005 m gap). |
| Control stand (throttle quadrant) | about 0.29 m | about 0.40 m, plus trim wheels | about 0.65 m [E] | Between the CDU panel and the fire panel |
| Fire control panel | 0.078 m | 0.265 m panel, 0.295 m frame | 0.40 m | Forward edge 0.515 m aft of the MIP |
| Aft electronic panel (P8) | 0.485 m | 0.455 m (three 147-mm-wide panel columns) | 0.40 m forward, 0.435 m aft | Radios, audio, transponder, WX radar, ADF, cargo fire, rudder and aileron trim |

**Control stand levers** [M]:

| Lever | Height above the quadrant | Handle | Position [K] |
|---|---|---|---|
| Thrust levers (two) | 0.185 m | 50 mm wide, 30 mm diameter | Either side of the stand centre |
| Reverse thrust levers | 0.135 m | 23 mm wide, 25 mm diameter | Piggy-back on the front of each thrust lever |
| Speedbrake lever | 0.150 m | 25 × 15 mm | Left side (captain) |
| Flap lever | 0.110 m | 40 × 30 mm | Right side (first officer) |
| Start levers (two) | 0.060 m | 25 × 20 mm, track 110 × 10 mm | Behind the thrust levers |
| Stabiliser trim wheels | 0.228 m diameter, 30 mm wide | Axle 0.437 m above the floor, 150/165 mm from the edges | Both outer sides of the stand |

The parking brake lever and its light are on the control stand by the speedbrake, and the stab
trim cutout switches are on the stand's aft end [aviationhunt, K].

### 1.6 Flight controls, windows and sidewalls

| Item | Value | Tag |
|---|---|---|
| Yoke shape | Boeing "ram's horn": two grips joined by a wider top bar, with a clipboard in the middle | [K] |
| Yoke size | 345 mm wide at the top, 260 mm at the bottom, 195 mm tall, grip 32 to 36 mm thick | [M] |
| A/P disconnect | 80 mm above the bottom of the yoke, 60 mm long | [M] |
| Column | 80 mm diameter. Yoke axis 0.81 m above the floor. About 10° forward slope at neutral, ±10° travel | [M] |
| Column position | 0.26 m aft of the MIP at the floor, 0.22 m aft of the MIP at 0.63 m height | [M] |
| Rudder pedals | 150 wide × 230 tall. Bottom of the rudder bar 135 mm above the rudder floor. ±100 mm travel | [M] |
| Tiller | Captain only, on the left sidewall at elbow height beside the yoke, a semicircular handle | [F] [pprune](https://www.pprune.org/tech-log/236994-737-ground-steering.html) |
| Windows | Three per side: No. 1 forward windshield, No. 2 sliding side window (the openable one), No. 3 fixed aft side window. The two No. 1 panes meet at a centre post. Older NGs also have eyebrow windows (No. 4/5), later deleted | [K] |
| Window sizes | [M] lists 0.70 × 0.40 m and 0.90 × 0.60 m, but its labels are unclear | [M] |
| Forward window column | 0.90 m wide, 0.60 m deep | [M] |

---

## 2. Boeing 777-300ER

Published 777 interior dimensions are scarce. The eye position is from Boeing. Most other sizes are
forum figures or scaled from the 737 with stated reasons.

### 2.1 Shell and reference heights

| Item | Value | Tag |
|---|---|---|
| Captain eye from centreline | 0.53 m (21 in) | [B] |
| Eye height above ground | 5.5 m ±0.3 | [B] |
| Eye from nose | about 2.26 m (3.63 m forward of the nose gear) | [B], derived in `docs/777-300ER-geometry.md` |
| Eye above flight deck floor | about 1.13 m | [E] Boeing uses the same seat-setting method on 757, 767 and 777. The code's 777 default has 1.15. |
| MIP bottom above floor | about 0.48 m | [F] [AVSIM 133851](https://www.avsim.com/forums/topic/133851-777-cockpit-measurements/) |
| MIP base to front of seat | about 0.35 m | [F] same thread |
| MIP tilt | 18° to 20° | [F] same thread |
| Glareshield angle relative to the MIP | about 15° | [F] same thread |

### 2.2 Main panel

**Shape.** A wide panel, flatter than an airliner of the 1980s, that leans back more than the 737's
(18° to 20° [F]). It carries five DUs in one row. The sixth DU is on the forward aisle stand
([FlightGlobal](https://www.flightglobal.com/boeing-poised-to-reveal-full-details-of-787-flightdeck-/62355.article)
describes six 200 × 200 mm displays, five across the top and one on the pedestal). The panel is
wider than the 737's because narrow columns sit between the centre DU and each ND [K]. I estimate
1.8 m overall [E].

**Display units.** Six 200 × 200 mm (8 in) LCDs driven by AIMS [FlightGlobal]. Left to right:

1. Captain PFD (outboard), captain ND (inboard) [K]
2. Captain-side centre column: standby instruments. Early aircraft have a standby attitude
   indicator, airspeed and altimeter. Later aircraft have an ISFD. Below them sits the autobrake
   selector [K, verify].
3. Upper centre DU: EICAS [K]
4. FO-side centre column: landing gear lever, with the alternate gear switch nearby [K]. The 777
   shows gear position on EICAS, so there are no gear lights next to the lever. A Boeing systems
   summary says the gear status shows on EICAS
   ([search summary](https://www.slideshare.net/slideshow/207745685-b777oralstudy/52672457)).
5. FO ND, FO PFD [K]
6. Lower centre DU (MFD), on the forward aisle stand between the left and right CDUs [K, FlightGlobal]

Clocks sit at the outboard ends of the panel beside each PFD [K]. Later 777s may add a 10.4-in
side display at the far outboard ends
([Aviation Today](https://aviationtoday.com/2003/06/01/boeing-integrated-avionics-takes-another-step-forward)).

### 2.3 Glareshield

| Item | Value | Tag |
|---|---|---|
| MCP | 383 × 85 mm (FDS replica), or about 17 in wide measured by another builder | [F] [AVSIM 133851](https://www.avsim.com/forums/topic/133851-777-cockpit-measurements/) |
| Display select panel | 90 × 85 mm (FDS replica) | [F] same thread |
| MCP housing interior | 717 × 85 mm | [F] same thread |

The display select panel (DSP, buttons for the MFD synoptic pages) is on the glareshield, per a
Boeing patent ([US7321318](https://patents.google.com/patent/US7321318)). Each pilot has an EFIS
control panel either side of the MCP. The master WARNING and CAUTION lights sit at the outboard
ends, in front of each pilot [K].

**MCP sections, left to right** [K]:

1. Left F/D switch
2. A/T ARM L and R, CLB/CON, A/T
3. IAS/MACH window, knob and IAS/MACH reference switch
4. LNAV, VNAV, FLCH
5. Left A/P engage
6. HDG/TRK window and knob, bank limit, HDG/TRK reference switch, HDG/TRK SEL and HOLD, with the A/P
   DISENGAGE bar under this section
7. V/S-FPA window, thumbwheel and V/S-FPA reference switch
8. ALTITUDE window, knob and ALT HOLD
9. LOC, APP
10. Right A/P engage
11. Right F/D switch

### 2.4 Overhead

The 777 overhead is wider and longer than the 737's and is a single assembly that curves up into the
ceiling. I found no measured dimensions. My estimate is 0.85 m wide, starting about 0.10 m aft of the
MCP and running about 1.0 m along the slope, with the forward 0.6 m at about 20° [E].

Contents [K, rough, verify against a photo]:

| | Left column | Centre column | Right column |
|---|---|---|---|
| Aft row (top as seen) | ADIRU switch, PFC disconnect, thrust asymmetry comp | Electrical: battery, APU generator, external power, bus ties, generators, drive disconnects, backup generators | Pressurisation: outflow valves, landing altitude |
| Upper middle | Hydraulics: primary and demand pumps, RAT | Fuel: jettison, crossfeed, pumps | Air conditioning: packs, trim air, recirc fans, temperature |
| Lower middle | Passenger oxygen, EVAC, emergency lights | Engine start and autostart, ignition | Bleed air: engine bleeds, isolation valves, APU bleed; window heat; wing and engine anti-ice |
| Forward row (bottom) | Landing, runway turnoff and taxi lights, wipers | Passenger signs, cabin and panel lighting | Beacon, navigation, logo, wing and strobe lights, wipers |

A cold-start guide places the ADIRU on the first panel of the overhead flow
([simtuts](https://simtuts.com/guides/pmdg-777-cold-dark-startup)), which agrees with the upper left.

### 2.5 Aisle stand

Front to back [K unless noted]:

1. **Forward aisle stand**: left CDU, lower centre MFD, right CDU side by side
   ([FDS](https://flightdecksolutions.com/trainers/b777/) for one CDU per pilot plus a third CDU).
2. **Control stand**: speedbrake lever on the left, two thrust levers with reverse levers on their
   front, autothrottle disconnect switches on the outboard sides of the levers, flap lever on the
   right, fuel control switches (RUN/CUTOFF) behind the thrust levers, parking brake lever on the left.
   **No stab trim wheels.** The 777 is fly-by-wire and has alternate pitch trim levers and stab
   cutout switches instead.
3. **Cursor control devices**: one per pilot on the aisle stand
   ([FlightGlobal](https://flightglobal.com/news/articles/boeing-selects-ipad-like-touch-screens-for-777x-flig-426890),
   [SAE 942093](https://saemobilus.sae.org/papers/standardizing-interactive-display-functions-777-flight-deck-942093)).
   I place them on each outboard edge level with the aft end of the thrust levers, where the
   pilot's hand rests [E].
4. **Aft aisle stand**: centre CDU, then radio tuning panels (left, centre, right), audio control
   panels, transponder, weather radar, engine and APU fire switches and cargo fire panel
   ([aircraftsystemstech](https://aircraftsystemstech.com/p/boeing-777-aircraft-fire-detection-and.html)
   places the engine fire panel on the aisle stand), rudder and aileron trim at the aft end.

The 777 aisle stand is wider than the 737's because three units sit side by side at its front. I
estimate 0.62 m [E] (two CDUs at about 146 mm plus one 203 mm DU, with gaps and frames).

### 2.6 Flight controls, windows and sidewalls

| Item | Value | Tag |
|---|---|---|
| Yoke | Same Boeing ram's-horn family as the 737, a bit larger, with a chart clip in the centre | [K]. I use 0.38 m wide [E]. |
| Column | Conventional column through the floor, with the tilt and travel of the 737 | [E] |
| Tillers | One for each pilot, on each side console | [K] |
| Windows | Three per side, six in total: No. 1 windshields, No. 2 openable sliding side windows, No. 3 fixed aft side windows | [PPG 777 transparencies](https://ppgaerospace.com/getmedia/16ed6fff-d62d-40cd-a92e-f2fe9ad19d4c/PPG_AS_777_TD_2023.pdf?ext=.pdf) and [Boeing parts listing](https://shop.boeing.com/cpd/bdi_141t4835-52%3Dxs) for the No. 2 openable window. The count of six is my inference from that numbering. |

The brief said the 777 has "2 front + 2 side per side". The numbering above gives one windshield and
two side windows per side.

---

## 3. Colours

| Item | Value | Tag |
|---|---|---|
| Panel grey (737NG) | RAL 7011 "iron grey", flat finish. Shades vary between real panels | [F] [flaps2approach](https://www.flaps2approach.com/journal/tag/MIP) |
| RAL 7011 hex | #555D61 (W3Schools table). Other converters give #545C61, #52595D, #5D6366 | [F] [W3Schools](https://www.w3schools.com/colors/colors_ral.asp) |
| Alternative reference | FS 36231 "dark gull grey", the US cockpit standard. Boeing sells paint in this colour | [F] [Boeing shop](https://shop.boeing.com/cpd/bdi_e99598gl%3Dpt) |
| Glareshield top | Black, textured foam | [F] flaps2approach |
| Lettering | White engraved legends, lit white through the panel at night | [K] |
| Annunciators | Amber caution, red warning, blue for valve or switch position, green for normal state | [K] |

On screen the grey looks blue-grey under the flight deck lights. A linear colour of about
(0.09, 0.11, 0.12) for #555D61 is a start [E]. Use the same grey on both types. The 777's panels are
the same Boeing grey.

---

## 4. Build spec

Frame: origin at the captain's eye, **x forward, y right, z up, metres**. "C" in the y column means
the aircraft centreline (737 y = +0.51, 777 y = +0.53). Sizes are W (along y) × H (along the panel's
up direction) × D (depth), or as stated. Every number is tagged.

### 4.1 737-800

**Reference planes**

| Element | Position | Size | Tag |
|---|---|---|---|
| Flight deck floor | z = -1.13 | | [E] from §1.1 |
| Rudder pedal floor (under each pilot) | z = -1.06 | about 0.45 × 0.45 per pilot | [M] height, [E] area |
| MIP face at the DU row | x = +0.75 | | [E] (code uses 0.73) |
| MIP lean | top 10° aft. x(z) = 0.75 - 0.176 (z + 0.40) | | [E] |
| Aft bulkhead | x = -0.575 | 2.40 m wide at the circuit breaker panels | [M] |
| Door | x = -0.575, y = C | 0.56 × 1.89 | [M] |

**MIP**

| Element | Centre (x, y, z) | Size | Tag |
|---|---|---|---|
| MIP panel | (0.75, C, -0.37) | 1.49 wide. Top z -0.14. Bottom z -0.55 outboard (knee panels) and -0.63 on the centre, where it meets the CDU panel | [M] width, [F] bottom, [E] |
| Outboard ends | at y = C ± 0.70 | 0.05 wide each, angled 20° aft | [E] |
| Capt PFD | (0.75, -0.045, -0.395) | 0.203 × 0.203 bezel, 0.170 picture | [F] size, [M] lower edge, [E] y |
| Capt ND | (0.75, +0.18, -0.395) | same | [E] y |
| Upper centre DU | (0.74, +0.51, -0.31) | same | [E], see the conflict in §1.2 |
| Lower centre DU | (0.76, +0.51, -0.525) | same | [E] |
| FO ND | (0.75, +0.84, -0.395) | same | [E] |
| FO PFD | (0.75, +1.065, -0.395) | same | [E] |
| Annunciator strips over each PFD/ND pair | z = -0.24 | 0.43 × 0.05 | [E] |
| Capt clock | (0.75, -0.20, -0.29) | 0.066 dia | [E] |
| FO clock | (0.75, +1.22, -0.29) | 0.066 dia | [E] |
| ISFD | (0.76, +0.31, -0.50) | 0.09 × 0.09 | [K] place, [E] size |
| Gear lever slot | (0.76, +0.68, -0.53) | 0.03 × 0.16 slot. Lever 0.10 long with a 0.05 wheel-shaped knob | [K] |
| Gear lights (3 green, 3 red) | (0.76, +0.68, -0.42) | 0.08 × 0.06 | [K] |
| Flap position indicator | (0.76, +0.82, -0.46) | 0.066 dia | [K] |
| Autobrake selector | (0.76, +0.82, -0.56) | 0.04 knob | [K] |
| Brake pressure gauge | (0.76, +0.92, -0.46) | 0.05 dia | [K] |

**Glareshield**

| Element | Centre (x, y, z) | Size | Tag |
|---|---|---|---|
| Glareshield hood top | from x = 0.44 to 0.92, z ≈ -0.055 aft edge, dropping 0.03 forward | 1.30 wide at the aft face, 1.48 mid-depth | [M] |
| MCP face | (0.44, C, -0.10) | 0.47 × 0.085, faces aft | [M] [F] |
| Capt EFIS panel | (0.45, C - 0.30, -0.10) | 0.115 × 0.062 | [M] |
| FO EFIS panel | (0.45, C + 0.30, -0.10) | 0.115 × 0.062 | [M] |
| Capt FIRE WARN + MASTER CAUTION | (0.46, C - 0.46, -0.08) | two lights about 0.04 square | [K] place, [E] size |
| Capt six-pack annunciator | (0.46, C - 0.46, -0.12) | 0.08 × 0.035 | [K] [E] |
| FO set | mirror about C | | |
| Standby compass | (0.95, C, +0.10) on the centre post | 0.06 | [K] [E] |

**Overhead**

| Element | Edges | Size | Tag |
|---|---|---|---|
| Forward overhead | forward edge x = 0.34, z = +0.155. Aft edge x = -0.27, z = +0.455 | 0.67 wide, 0.675 along the slope, 26° | [M] |
| Aft overhead | forward edge x = -0.27, z = +0.46. Aft edge x = -0.62, z = +0.56 | 0.67 wide, 0.37 along the slope, 17.5° | [M] |
| Sub-panels | the 4 × 3 grid in §1.4 | | [K] |

**Pedestal**

| Element | Extent / centre | Size | Tag |
|---|---|---|---|
| Forward electronic panel (CDUs) | x 0.745 to 0.55. z -0.63 at the front to -0.74 at the back, 30° slope | 0.515 wide | [M], heights read as above the deck |
| Two CDUs | centres y = C ± 0.13 on that panel | 0.146 × 0.20 each | [E] |
| Control stand | x 0.55 to 0.235. Top z ≈ -0.48 | 0.40 wide | [M] length, [E] |
| Thrust levers | y = C ± 0.04, pivot at x ≈ 0.40 | 0.185 tall, knob 0.05 × 0.03 dia | [M] |
| Reverse levers | on the front of each thrust lever | 0.135 tall | [M] |
| Speedbrake lever | y = C - 0.15, x ≈ 0.45 | 0.15 tall, 0.025 × 0.015 knob | [M] size, [K] place |
| Flap lever | y = C + 0.15, x ≈ 0.40 | 0.11 tall, 0.04 × 0.03 knob | [M] [K] |
| Start levers | y = C ± 0.04, x ≈ 0.27 | 0.06 long, in 0.11 × 0.01 slots | [M] |
| Stab trim wheels | y = C ± 0.215, axle at z = -0.69 (0.437 above floor), x ≈ 0.40 | 0.228 dia, 0.03 wide | [M] |
| Parking brake lever | y = C - 0.15, x ≈ 0.30 | | [K] |
| Fire panel | x 0.235 to 0.157, top z = -0.73 | 0.265 wide | [M] |
| Aft electronic panel | x 0.157 to -0.333, z -0.73 forward to -0.695 aft | 0.455 wide, three 0.147 columns | [M] |

**Controls, seats, sides**

| Element | Position | Size | Tag |
|---|---|---|---|
| Control column | base (0.49, 0, -1.13). Leans 10° with the top forward | 0.08 dia | [M] |
| Yoke hub | (0.53, 0, -0.32) | ram's horn, 0.345 top × 0.26 bottom × 0.195 tall, 0.034 grip | [M] |
| Rudder pedals | (0.85, ±0.16, -0.94) | 0.15 × 0.23 each | [M] size, [E] place |
| Tiller | (0.40, -0.42, -0.38) on the left sidewall | about 0.12 dia semicircle | [F] place, [E] size |
| Captain seat | seat pan centre (-0.10, 0, -0.70). Back up to z ≈ +0.10 | 0.50 wide | [E] |
| Windows | No. 1 forward of x ≈ 0.95. No. 2 sliding, x ≈ 0.3 to -0.2 on the sidewall. No. 3 behind it | | [K] |

### 4.2 777-300ER

**Reference planes**

| Element | Position | Size | Tag |
|---|---|---|---|
| Flight deck floor | z = -1.13 | | [E] |
| MIP face at the DU row | x = +0.80 | | [E], about 0.05 m further than the 737 because of the steeper lean |
| MIP lean | top 19° aft. x(z) = 0.80 - 0.344 (z + 0.32) | | [F] |
| MIP bottom | z = -0.65 | | [F] (0.48 m above the floor) |

**MIP** (DU row centre z = -0.32 [E])

| Element | Centre y | Size | Tag |
|---|---|---|---|
| MIP panel | C, from C - 0.90 to C + 0.90 | 1.80 wide, z -0.65 to -0.16 | [E] |
| Capt PFD | -0.07 | 0.203 × 0.203 | [FlightGlobal] size, [E] y |
| Capt ND | +0.16 | same | [E] |
| Standby column (ISFD over autobrake) | +0.345 | ISFD 0.09 square at z -0.30. Autobrake knob at z -0.45 | [K] [E] |
| EICAS | +0.53 | 0.203 × 0.203 | [K] |
| Gear lever column | +0.715 | lever slot 0.03 × 0.16 centred at z -0.38 | [K] [E] |
| FO ND | +0.90 | same | [E] |
| FO PFD | +1.13 | same | [E] |
| Clocks | -0.24 and +1.30, z -0.25 | 0.066 dia | [K] [E] |

**Glareshield**

| Element | Centre (x, y, z) | Size | Tag |
|---|---|---|---|
| Glareshield hood | x 0.45 to 0.95, aft edge z ≈ -0.07 | about 1.7 wide | [E] |
| MCP | (0.45, C, -0.115) | 0.40 × 0.085 | [F] (383 to 430 mm) |
| Display select panel | next to the MCP, inside the 0.717 MCP housing | 0.09 × 0.085 | [F] |
| EFIS panels | (0.46, C ± 0.36, -0.115) | 0.15 × 0.085 | [E] |
| Master WARNING / CAUTION | (0.47, C ± 0.52, -0.10) | two lights, 0.045 square | [K] [E] |

**Overhead** [E] throughout: 0.85 wide, centred on C. Forward edge at x = 0.35, z = +0.17. Rises at
20° to x = -0.25, z = +0.39, then at 10° to x = -0.65, z = +0.46. Sub-panels follow the grid in §2.4.

**Aisle stand**

| Element | Extent / centre | Size | Tag |
|---|---|---|---|
| Forward aisle stand | x 0.78 to 0.56, sloped about 30° | 0.62 wide | [E] |
| L CDU, lower MFD, R CDU | y = C - 0.20, C, C + 0.20 | CDU 0.146 × 0.20. MFD 0.203 square | [K] [E] |
| Control stand | x 0.56 to 0.20, top z ≈ -0.48 | 0.50 wide | [E] |
| Thrust levers | y = C ± 0.05 | about 0.20 tall, with reverse levers on the front | [E] |
| Speedbrake | y = C - 0.20 | | [K] |
| Flap lever | y = C + 0.20 | | [K] |
| Fuel control switches | y = C ± 0.05, x ≈ 0.25 | | [K] |
| Alternate pitch trim levers | y = C ± 0.22 | small levers, no wheels | [K] |
| CCDs | (0.22, C ± 0.24, -0.47) | 0.10 × 0.12 palm rest with trackpad | [E] |
| Aft aisle stand | x 0.20 to -0.40, top z ≈ -0.70 | 0.50 wide. Centre CDU at the front, radios, audio, transponder, fire panel, trims | [K] [E] |

**Controls, seats, sides**

| Element | Position | Size | Tag |
|---|---|---|---|
| Column and yoke | hub at (0.55, 0, -0.32) | yoke about 0.38 wide | [E] |
| Rudder pedals | (0.90, ±0.16, -0.94) | 0.15 × 0.23 | [E] from the 737 |
| Tillers | captain (0.40, -0.45, -0.40), FO mirrored | about 0.12 semicircle | [K] [E] |
| Windows | No. 1 windshield, No. 2 sliding, No. 3 fixed, per side | | [PPG] |

---

## 5. Open items to check with one good photo of each type

1. 737: whether the upper and lower centre DUs sit higher than the PFD/ND row (§1.2 conflict).
2. 737: the exact side for the ISFD and the gear lever relative to the lower DU.
3. 777: the DSP's side of the MCP, the autobrake knob's column, and the CCD spot on the aisle stand.
4. 777: overall MIP width and overhead size. Nothing measured was found.
5. Both: the eye height above the floor. The ACAPS eye is fixed above the ground, so the floor height
   in the exterior model decides it.

## 6. Sources

- Boeing ACAPS, eye positions, as cited in `docs/737-800-geometry.md` and `docs/777-300ER-geometry.md`.
- Mark (markuspilot.com), "Boeing 737 Measurements for Home Flight Simulator Flight Deck Building":
  https://static1.squarespace.com/static/65adac2e87311231700e4b1e/t/65d026ac39fd0c4a7a73dcda/1708140216573/737+Flight+Deck+Measurements.pdf
- AVSIM home cockpit threads (read through search summaries only):
  https://www.avsim.com/forums/topic/132941-plans-cockpit-dimensions-etc/ ,
  https://www.avsim.com/forums/topic/133851-777-cockpit-measurements/
- Scribd measurement sheets (summaries only): https://www.scribd.com/document/405938753/CABINA-B737-pdf ,
  https://www.scribd.com/document/155765738/B737-Measurements
- CPFlight MCP size: https://www.aviationmegastore.com/en/sim/b737-mcp-el-cp-flight-mcp737el-87818.html
- 737 panel contents: https://aviationhunt.com/?p=6918
- 737 MIP build notes and colour: https://www.flaps2approach.com/journal/tag/MIP
- 737 eye-position check: https://www.pprune.org/flight-testing/352026-question-boeing-737-500-design-eye-reference-point.html
- 737 tiller: https://www.pprune.org/tech-log/236994-737-ground-steering.html
- 777 displays: https://www.flightglobal.com/boeing-poised-to-reveal-full-details-of-787-flightdeck-/62355.article ,
  https://aviationtoday.com/2003/06/01/boeing-integrated-avionics-takes-another-step-forward
- 777 DSP on the glareshield: https://patents.google.com/patent/US7321318
- 777 CDUs and CCDs: https://flightdecksolutions.com/trainers/b777/ ,
  https://flightglobal.com/news/articles/boeing-selects-ipad-like-touch-screens-for-777x-flig-426890 ,
  https://saemobilus.sae.org/papers/standardizing-interactive-display-functions-777-flight-deck-942093
- 777 fire panel on the aisle stand: https://aircraftsystemstech.com/p/boeing-777-aircraft-fire-detection-and.html
- 777 windows: https://ppgaerospace.com/getmedia/16ed6fff-d62d-40cd-a92e-f2fe9ad19d4c/PPG_AS_777_TD_2023.pdf?ext=.pdf ,
  https://shop.boeing.com/cpd/bdi_141t4835-52%3Dxs
- Colour: https://www.w3schools.com/colors/colors_ral.asp , https://shop.boeing.com/cpd/bdi_e99598gl%3Dpt
