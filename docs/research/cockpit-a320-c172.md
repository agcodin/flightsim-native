# A320-200 and C172S (G1000) flight deck layout research

Compiled 2026-12-10 for rebuilding the procedural cockpits in `Game/Source/FlightSim/Cockpit.cpp`.
Only web pages were read (WebSearch and WebFetch). No images, drawings or 3D models were copied.

## How to read this file

Every number carries one tag.

- **PUB** means a manufacturer or regulator printed it (Airbus, Cessna POH, Garmin, Thales, Textron).
- **BLD** means a home-cockpit builder or vendor published it. These people measured real aircraft,
  but none of them guarantees 1:1 accuracy, so treat BLD as good to a few centimetres.
- **FORUM** means a single forum post, unverified.
- **EST** means my own estimate from the known layout, sized to fit the PUB and BLD numbers. Each
  EST is the number to replace first if a better source turns up.

Two frames appear. "Model frame" is the one the exterior docs and `AircraftTypes.cpp` use (x metres
aft of the nose or spinner tip, y right, z up from the ground). The build spec at the end uses the
frame the task asked for, called the **eye frame**: origin at the captain's (or pilot's) design eye,
**x forward, y right, z up, metres**. Converting is x_eye = x_eye_model - x_model,
y_eye = y_model - y_eye_model, z_eye = z_model - z_eye_model.

A practical problem worth stating up front is that published interior dimensions for both aircraft
are scarce on the open web. Airbus and Cessna print the eye point, cabin envelope and equipment
list, while the panel-level geometry lives in maintenance manuals and parts catalogues that are not
public. The best open measurements are builder sites. Where those were only drawings (images), I
could not read the numbers and say so below.

---

## 1. Airbus A320-200

### 1.1 Reference points already in the project

| Item | Value | Tag | Source |
|---|---|---|---|
| Captain design eye, model frame | x 2.41 aft of nose, y -0.53, z 4.56 | PUB | Airbus AC, section 4-4-0, via `docs/A320-200-geometry.md` |
| First officer eye | mirror, y +0.53 | PUB | same |
| Windscreen sill ("pilot view" CP1) | z 4.17 to 4.31 | PUB | Airbus AC 2-3-0 |
| Windscreen in side view | from (1.20, 4.18) up to about x 2.05 | PUB-dwg | `A320-200-geometry.md` |
| Sliding side window | x 1.84 to 2.44, sill 4.13 to 4.22, top 4.64 | PUB-dwg | same |
| Fixed rear side window | x 2.51 to 3.14, same sill and top | PUB-dwg | same |
| Floor used by the current code | z 3.45 (the door sill) | EST | `AircraftTypes.cpp` line 112 |

Airbus fits an eye position indicator (a set of balls) on the centre windshield post so each pilot
can set the seat until the balls line up. Airbus's Safety First article explains that the reference
point is picked to give the best cut-off angle and visual segment on low-visibility approaches
(https://safetyfirst.airbus.com/are-you-properly-seated/). The article body itself did not load, so
no number from it is used here.

**Floor height check.** The current floor at z 3.45 puts the eye 1.11 m above the floor. A seated
eye is normally about 0.78 m above a compressed seat cushion, and airline seat cushions sit about
0.45 m above the floor, which gives 1.20 to 1.25 m. Either the flight deck floor sits roughly 0.1 m
below the door sill, or the seat is set low. I suggest a floor at eye z -1.20 (model z 3.36, EST)
unless the 777 build has already settled a convention.

### 1.2 Main instrument panel

**Displays (PUB).** Six identical display units. The original CRT units and the later Thales LCD
units both use a 7.25 x 7.25 in (0.184 m) square case, and Thales states the LCD gives about
6.25 x 6.25 in (0.159 m) of usable picture, "17% increased useful area" over the CRT
(https://www.thalesgroup.com/en/node/21532). Training material describes the six CRT DUs as 7.25 in
square. Each pilot has a PFD (outboard) and ND (inboard) side by side. The centre panel carries the
E/WD (upper ECAM) above the SD (lower ECAM)
(https://flyawaysimulation.com/ask/answers/airbus-a320-cockpit-controls-displays-explained/).
The E/WD sits on the same row as the PFDs and NDs, and the SD sits directly below it (EST, from the
standard layout).

**Panel blocks (BLD).** The French builder at cockpit-a320.fr lists his main panel as three blocks.
The captain block is 528 mm wide, the centre block 491 mm, the FO block 528 mm, all with side
cheeks 815 x 340 mm whose upper part leans back 20 degrees. That adds up to 1.547 m across the
displays. His glareshield support is 1617 x 487 mm
(https://www.cockpit-a320.fr/projet_dimensions.htm). One AVSIM member recalled the panel as about
2 m wide from memory (FORUM, https://www.avsim.com/forums/topic/134156-a320-glareshield-dimensions/),
which fits if the outboard knee panels that wrap toward the side consoles are counted.

**Centre panel content and order (from the FBW flight-deck index and standard layout).**
The FlyByWire A32NX documentation lists the front panel items as ILCP, PFD, ND, ISIS, DCDU, upper
ECAM, lower ECAM, autobrake and gear, clock and accumulator (triple) pressure indicator
(https://docs.flybywiresim.com/pilots-corner/a32nx/a32nx-briefing/flight-deck/). Its gear page
lists the L/G lever, gear indicator panel (red UNLK and green triangles), A/SKID & N/W STRG switch,
AUTO/BRK LO, MED, MAX pushbuttons with blue ON and green DECEL lights, and BRK FAN with HOT light
(https://docs.flybywiresim.com/pilots-corner/a32nx/a32nx-briefing/flight-deck/front/autobrake-gear/).
The pages give function, not position, so the positions below are EST from the well-known layout.

- ISIS (or the older standby horizon, airspeed and altimeter) sits left of the E/WD on the centre
  panel, roughly in the captain-side gap between the captain's ND and the E/WD.
- The landing gear lever sits left of the SD, with the gear indicator panel above it.
- The AUTO/BRK row (LO, MED, MAX, stacked or in a row) is between the gear lever and the SD, with
  A/SKID & N/W STRG and BRK FAN nearby.
- The brake and accumulator triple indicator sits low on the centre panel, left side.
- The clock sits right of the SD.

**Side consoles and sidesticks.** Each pilot's sidestick sits on the outboard lateral console, the
captain's on the left and the FO's on the right, with no mechanical link between them
(https://en.wikipedia.org/wiki/Sidestick). The FBW console page groups the sidestick and the nose
wheel steering tiller on the same lateral console
(https://docs.flybywiresim.com/pilots-corner/a32nx/a32nx-briefing/flight-deck/pedestal/console/).
The builder's console boxes are 500 to 563 mm long and 453 mm tall with a 722 x 528 mm top
(BLD, cockpit-a320.fr). The tiller is forward and outboard of the stick (EST). A pull-out table is
stowed under the main panel in front of each pilot (EST, general knowledge, no web source found).

### 1.3 Glareshield

FBW lists the glareshield as FCU, EFIS control panels (captain and FO), the warning group (captain
and FO) and light knobs
(https://docs.flybywiresim.com/pilots-corner/a32nx/a32nx-briefing/flight-deck/). Left to right
across the glareshield:

1. Captain warning group, far outboard. MASTER WARN (red), MASTER CAUT (amber), AUTO LAND, SIDE
   STICK PRIORITY arrows, CHRONO pushbutton. FBW confirms the side stick priority lights are on the
   glareshield (console page above).
2. Captain EFIS control panel. Baro knob with STD push and inHg/hPa selector, FD and LS
   pushbuttons, the CSTR, WPT, VOR.D, NDB, ARPT row, ND mode and range knobs, ADF/VOR 1 and 2
   switches.
3. FCU, centred on the aircraft centreline. FBW lists, by function, SPD/MACH knob and window and
   SPD/MACH toggle, HDG/TRK knob and window, LOC pushbutton, HDG V/S - TRK FPA toggle, AP1, AP2,
   A/THR, ALT knob and window with the 100/1000 selector, EXPED, METRIC ALT, V/S-FPA knob and
   window, and APPR
   (https://docs.flybywiresim.com/pilots-corner/a32nx/a32nx-briefing/flight-deck/glareshield/fcu/).
   The left-to-right order is SPD, HDG, (LOC under), AP1 AP2 A/THR in the middle, ALT, (EXPED
   under), V/S, (APPR under), with the windows along the top edge (EST from the standard layout).
4. FO EFIS control panel, mirror of 2.
5. FO warning group, mirror of 1.

The only replica figure found was CP Flight's 1:1 FCU plus captain EFIS set, whose front panel is
260 x 90 mm (BLD, https://www.aviationmegastore.com/en/sim/a320-fcu-captain-efis-set-cp-flight-fcu320cap-171643.html).
That vendor size looks too small for the combined unit, so I take only the 90 mm height from it.

### 1.4 Overhead panel

FBW's index gives the panel names and, read in order, matches the standard arrangement. Positions
below are EST.

- **Left column** (aft to forward): ADIRS, FLT CTL (ELAC 1, SEC 1, FAC 1), EVAC, EMER ELEC PWR,
  GPWS, RCDR, OXYGEN, CALLS, captain WIPER.
- **Centre (wide) column** (aft to forward): FIRE, HYD, FUEL, ELEC, AIR COND, then ANTI ICE and
  CAB PRESS side by side, then EXT LT, then APU, INT LT and SIGNS.
- **Right column**: FLT CTL (ELAC 2, SEC 2, SEC 3, FAC 2), CARGO SMOKE, CARGO VENT, VENT, ENG MAN
  START and N1 MODE, 3rd ACP, FO WIPER.
- **Aft overhead** (behind the main block): circuit breaker panels, maintenance panel, FMS load,
  ELT, cockpit door, jump-seat lights.

The overhead runs from just above the windshield centre post up and aft along the roof curve, so
its forward edge faces the pilots steeply and its aft part is nearly horizontal (EST). A designer
of a 3D-printable full-size overhead gave 652 mm wide and 676 mm tall in a comment
(FORUM, https://cults3d.com/:636009). Rowsfire's desktop overhead is 405 x 270 mm but the maker
says it is not 1:1, so it is not used.

### 1.5 Pedestal

Pedestal panels follow the ARINC DZUS width of 5.75 in (146 mm) per column (EST, industry standard).
The builder's forward pedestal box is 515 mm wide with a 515 x 531 mm top and 518 x 440 mm sides,
and the aft pedestal is 397 to 417 mm wide with a 417 x 280 mm top (BLD, cockpit-a320.fr). Other
builders recommend 515 to 522 mm wide, and one pedestal shell vendor lists 549 x 424 x 838 mm
(BLD, via search summary of okansacli.com and en.cntech.com).

FBW's pedestal list in order is Switching panel, ECAM control panel, MCDU (capt and FO), RMP and
ACP (capt and FO), thrust levers and pitch trim, engine panel, lighting capt, radar, lighting AIDS
DFDR, ATC/TCAS, speed brake, flaps, cockpit door, printer, rudder trim, parking brake, gravity gear
extension. That matches the real front-to-back order:

1. Switching panel and ECAM control panel across the front, just under the SD (EST).
2. MCDU 1 left and MCDU 2 right, side by side, each 146 mm wide (EST) and about 230 mm tall.
3. Left column aft of MCDU 1: RMP 1, ACP 1, captain lighting. Right column aft of MCDU 2: RMP 2,
   ACP 2, weather radar, lighting/AIDS/DFDR, ATC/TCAS (EST).
4. Thrust levers in the middle between those columns. Detents from aft to forward are IDLE, CL,
   FLX/MCT, TOGA, with reverse aft of IDLE. A PPRuNe post gives lever angles of IDLE 0, CL 25 and
   TOGA 45 degrees, with reverse to about -20 degrees (FORUM,
   https://www.pprune.org/3439864-post559.html). FLX/MCT at 35 degrees is only from a hardware mod
   page (FORUM). Each lever carries a red A/THR instinctive disconnect button (PUB-derived, FBW).
5. Pitch trim wheels on both outer faces of the pedestal beside the thrust levers, with the THS
   position scale next to each wheel (EST, layout). FBW confirms the wheel is mechanical and
   overrides electric trim.
6. Speed brake lever on the left of the thrust levers, flap lever on the right
   (https://flyawaysimulation.com/ask/answers/airbus-a320-cockpit-controls-displays-explained/ lists
   both on the pedestal, left/right placement EST).
7. ENG panel aft of the thrust levers: ENG 1 and ENG 2 MASTER switches, ENG MODE selector
   (CRANK, NORM, IGN/START) between them, FIRE/FAULT lights above (EST).
8. Aft end: rudder trim panel, parking brake handle (rotary, labelled PARK BRK), cockpit door
   switch, printer, gravity gear extension handle (EST order from FBW list).

### 1.6 Windows, pedals, seats

Each side has three panes: the main windshield (No. 1), the sliding window (No. 2) and the fixed
rear window (No. 3). Positions are in section 1.1. The windshield centre post carries the eye
position indicator.

Rudder pedals are adjustable fore and aft, one pair per pilot, centred on each pilot's eye line
(EST). Seats move fore-aft and up-down, with an inboard armrest and an outboard armrest that
supports the sidestick forearm (EST, general knowledge).

### 1.7 Colours

No authoritative colour spec was found. A forum post says Airbus uses the RAL colours "Dove Grey or
pigeon blue" (FORUM,
https://forums.flightsimulator.com/t/thrustmaster-airbus-colours-on-throttle-and-quadrant/378570/9).
RAL 5014 Pigeon Blue is about #637D96 in the usual sRGB conversion. The A320ceo panel in daylight
photos reads as a lighter, greyer blue. Suggested values (EST):

| Surface | Hex (EST) |
|---|---|
| Panels, overhead, pedestal faces | #7F8D9B (blue-grey, between RAL 5014 and a light grey) |
| Glareshield top | #3C4148 |
| Knobs | #2A2D31 with a white index line |
| Lettering | white #F2F2F2, with integral lighting at night in warm white |
| Pushbutton legends | white for normal, amber FAULT, green ON/active, blue armed (FMA colours per FlyAway) |
| Floor and lining | #4A4F55 |

---

## 2. Cessna 172S with Garmin G1000 (NAV III)

### 2.1 Reference points already in the project

| Item | Value | Tag | Source |
|---|---|---|---|
| Pilot eye, model frame | x 2.327 aft of spinner, y -0.26, z 1.652 | EST | `docs/C172S-geometry.md` (FS 40) |
| Panel face | x 1.83 to 1.86 (FS about 20) | EST | same, from POH section 6 figure |
| Firewall | x 1.351 (FS 0) | PUB | POH |
| Cabin width at the front seats | 39.5 to 40 in | PUB | POH section 6, Textron |
| Cabin height | 48 in max | PUB | same |
| Floor used by the code | z 0.58 | EST | `AircraftTypes.cpp` line 143 |
| Floor to glareshield | about 0.93 m | FORUM | search summary of a forum post |
| Seat height above floor | about 0.40 m, adjustable | FORUM | same |

### 2.2 Panel layout from the POH (PUB)

The Cessna 172S NAV III POH section 7 describes the panel in words, read on ManualsLib
(https://manualslib.com/manual/1065017/Cessna-172s-Nav-Iii.html?page=204 to 209).

- The panel is all metal, in sections, with a glareshield projecting aft over it.
- The PFD (GDU 1040) is "centered on the instrument panel in front of the pilot".
- STBY BATT switch at the upper left corner of the pilot panel. MASTER (ALT and BAT) and AVIONICS
  rocker switches directly below it. Panel, equipment and pedestal lighting dimmers below those.
- Electrical switches (lights, pitot heat, fuel pump etc.) on a lit sub-panel below the lower left
  corner of the PFD, each ON when up.
- Circuit breakers along the lower edge of the pilot's panel, below the switch panel and the
  control wheel column.
- GMA 1347 audio panel in the upper half of the centre panel immediately right of the PFD, with
  the red DISPLAY BACKUP button on its lower face.
- MFD (GDU 1040) upper centre panel, right of the audio panel.
- Standby instruments in the centre panel below the audio panel, an airspeed indicator and an
  altimeter either side of the vacuum attitude indicator. Plane & Pilot calls them three-inch
  instruments "directly below the G1000"
  (https://planeandpilotmag.com/2005-electronic-skyhawk/).
- KAP 140 autopilot below the standby instruments (if fitted, later aircraft have a GFC 700 in the
  PFD bezel row instead).
- Throttle (with friction lock) and mixture push-pull controls on the lower centre panel, with the
  alternate static valve beside the throttle.
- Wing flap switch lever and indicator on the lower right side of the centre panel. The lever moves
  in a slot with stops at 10, 20 and 30 degrees, shifted right to pass a stop, with the scale and
  pointer to its left (page 216).
- Right panel, upper inboard corner beside the MFD: ELT remote switch (ON/AUTO/RESET) and the
  Hobbs meter to its right.
- Centre pedestal below the centre panel: elevator trim wheel (vertical, forward rotation is nose
  down) and trim indicator, 12 V outlet, aux audio jack, microphone bracket, and the fuel selector
  valve handle at the base. The fuel shutoff valve knob is also at the pedestal base.
- Cabin heat and cabin air are push-pull knobs with locking buttons (page 252). Defroster outlets
  sit at the bottom edge of the windshield.

The Figure 7-2 callout list (page 209), in the figure's numbering order, is 1 MASTER, 2 STBY BATT,
3 STBY BATT test annunciator, 4 AVIONICS, 5 dimming panel, 6 AP/trim disconnect, 7 mic switch,
8 electrical switches, 9 PFD, 10 audio panel, 11 standby airspeed, 12 standby attitude, 13 KAP 140,
14 MFD, 15 standby altimeter, 16 ELT remote switch, 17 flight hour recorder, 18 mic switch,
19 cabin heat, 20 cabin air, 21 flap lever and indicator, 22 mixture, 23 hand mic, 24 fuel shutoff,
25 fuel selector, 26 12 V outlet, 27 aux audio, 28 trim wheel and indicator, 29 throttle, 30 alt
static, 31 ESS bus CBs, 32 yoke chart light dimmer, 33 AVN BUS 1 CBs, 34 AVN BUS 2 CBs, 35 parking
brake handle, 36 and 37 electrical bus 2 and 1 CBs, 38 crossfeed bus CBs, 39 MAGNETOS switch.
Cessna numbers callouts round the panel, so 19 to 25 run right to left along the bottom and 31 to
39 run along the lower left, which puts the cabin heat/air knobs at the lower right, the parking
brake under the lower left, and the magneto key at the far lower left (EST reading of the order).

### 2.3 Unit sizes

| Unit | Size | Tag | Source |
|---|---|---|---|
| GDU 1040 (PFD and MFD) | 11.8 in wide x 7.7 in tall x 3.77 in deep (0.300 x 0.196 x 0.096 m), 6.5 lb | PUB (Textron parts listing) | https://www.seaerospace.com/sales/product/Garmin/GDU-1040A |
| GDU 1040 screen | 10.4 in diagonal, 1024 x 768 (4:3), so about 8.3 x 6.2 in (0.211 x 0.158 m) | PUB | Garmin manuals, Plane & Pilot |
| GMA 1347 audio panel | 7.7 in tall, a narrow vertical strip. A parts listing gives 1.35 in wide but that looks like the rack, not the bezel. Bezel about 2.3 in (0.058 m) | PUB height, EST width | Textron parts search summary |
| Standby instruments | 3 in class (3.125 in cases, about 0.08 m bezels) | PUB size class | Plane & Pilot, Garmin GI 275 page |
| Whole panel | 40.5 x 18.63 in (1.03 x 0.473 m) | FORUM (sales blog, no source) | https://jettly.com/post/cessna-172-instrument-panel |

The panel width matches the 39.5 to 40 in cabin, so I keep it.

### 2.4 Controls, seats, windows

- **Yokes.** Cessna control wheels on a square tube that slides in and out of the panel for
  pitch and turns for roll. The G1000 aircraft have the ram's horn style wheel with the AP
  disconnect and trim switches on the left horn (callout 6). The shaft leaves the panel below the
  PFD level, in line with each seat (EST). Width about 0.33 m tip to tip (EST).
- **Rudder pedals** with toe brakes, one pair per seat, hung near the firewall (EST positions).
- **Fuel selector** handle at the base of the pedestal on the floor between the seats (PUB),
  positions BOTH, LEFT, RIGHT. Fuel shutoff red knob next to it (PUB).
- **Seats** articulating, fore-aft on rails with vertical adjustment (POH section 7, not fetched in
  full).
- **Windshield** one piece, from the glareshield up to the wing root fairing, with the magnetic
  compass at the top centre (EST, standard on the type). Door windows and side windows as in
  `C172S-geometry.md`, which traced them from POH figure 1-1.
- **Ventilation.** Cabin air from adjustable ventilators in the upper corners of the windshield
  near the wing roots (EST). Heat outlets at floor level near the front occupants' feet (PUB, page
  252).

### 2.5 Colours (EST)

| Surface | Hex |
|---|---|
| Panel face (G1000 aircraft) | #2B2E31 dark charcoal |
| Glareshield | #1B1C1E textured black |
| Panel surround and side trim | #8E9196 light grey plastic |
| Throttle knob | black #151515 |
| Mixture knob | red #A51E1E with ribbed edge |
| Fuel shutoff and alt static knobs | red |
| Cabin heat/air knobs | black or grey |
| Lettering | white |
| Seats | grey or tan leather, #6B6560 |

---

## 3. Build spec (eye frame)

Frame: origin at the captain's or pilot's design eye. **x forward, y right, z up, metres.**
"Centre" means the geometric centre of a face. Sizes are width (y) x height (z) x depth (x) unless
stated. Tag column as defined at the top.

### 3.1 A320 (eye = model (2.41, -0.53, 4.56))

**Structure**

| Element | Centre (x, y, z) | Size | Tag |
|---|---|---|---|
| Floor plane | z -1.20 (current code -1.11) | | EST |
| Main panel face (DU row) | x +0.78, y from -0.24 to +1.30 | 1.55 wide (blocks 0.528 + 0.491 + 0.528), leaning back about 20 deg at the top | BLD widths, EST distance |
| Captain panel block | (0.78, +0.02, -0.42) | 0.528 x 0.55 | BLD width, EST height |
| Centre panel block | (0.78, +0.53, -0.47) | 0.491 x 0.65 | BLD width, EST height |
| FO panel block | (0.78, +1.04, -0.42) | 0.528 x 0.55 | BLD width, EST height |
| Glareshield | top lip at x +0.55, z -0.18, spanning y -0.28 to +1.34 | 1.617 wide x 0.487 deep | BLD size, EST place |
| Over-nose cut-off from eye to glareshield lip | about 18 deg down | | EST |
| Overhead main block | forward edge (0.40, +0.53, +0.30), aft edge (-0.55, +0.53, +0.62) | 0.65 wide x 0.95 long along the curve | FORUM width, EST rest |
| Aft overhead (CBs) | (-0.85, +0.53, +0.64) | 0.65 x 0.35 | EST |
| Pedestal, forward part | top from (0.55, +0.53, -0.55) to (0.05, +0.53, -0.60), sloping up toward the panel | 0.515 wide x 0.53 long | BLD |
| Pedestal, aft part | top from (0.05, +0.53, -0.60) to (-0.37, +0.53, -0.60) | 0.41 wide x 0.42 long | BLD |
| Lateral consoles | captain (0.15, -0.55, -0.65), FO mirrored at y +1.61 | 0.25 wide x 0.53 long, top at floor + 0.45 | BLD height, EST rest |

The centreline of the aircraft is at y +0.53 in this frame. Mirror FO items about y +0.53.

**Main panel items** (all on the panel face at x about +0.78)

| Element | Centre y, z | Size | Tag |
|---|---|---|---|
| Captain PFD | y -0.10, z -0.33 | case 0.184 x 0.184, picture 0.159 x 0.159 | PUB size, EST place |
| Captain ND | y +0.12, z -0.33 | same | PUB size, EST place |
| E/WD (upper ECAM) | y +0.53, z -0.33 | same | PUB size, EST place |
| SD (lower ECAM) | y +0.53, z -0.55 | same | PUB size, EST place |
| FO ND | y +0.94, z -0.33 | same | mirror |
| FO PFD | y +1.16, z -0.33 | same | mirror |
| ISIS | y +0.33, z -0.30 | 0.08 x 0.08 face (3 ATI) | EST |
| Gear indicator panel (3 UNLK, 3 triangles) | y +0.34, z -0.44 | 0.07 x 0.04 | EST |
| Landing gear lever (wheel-shaped knob) | y +0.34, z -0.55 | lever travels 0.12 vertically, knob 0.05 dia | EST |
| AUTO/BRK LO, MED, MAX | y +0.40, z -0.62 | three 0.03 square buttons stacked | EST |
| A/SKID & N/W STRG switch | y +0.28, z -0.66 | toggle | EST |
| Brake/accumulator triple indicator | y +0.33, z -0.74 | 0.06 dia | EST |
| Clock | y +0.72, z -0.55 | 0.06 dia | EST |
| Captain ILCP (brightness knobs) | y -0.25, z -0.20 | strip along the block top | EST |
| Pull-out table, stowed | under captain block, (0.55, -0.05, -0.72) | 0.40 x 0.02 x 0.30 | EST |

**Glareshield items** (face tilted toward the pilots, about x +0.62, z -0.13)

| Element | Centre y | Width x height | Tag |
|---|---|---|---|
| Captain warning group | -0.18 | 0.10 x 0.09 | EST |
| Captain EFIS panel | +0.04 | 0.28 x 0.09 | EST, height BLD |
| FCU | +0.53 | 0.48 x 0.09 | EST, height BLD |
| FO EFIS panel | +1.02 | 0.28 x 0.09 | mirror |
| FO warning group | +1.24 | 0.10 x 0.09 | mirror |

Within the FCU, knob centres at y offsets from the FCU centre: SPD -0.19, HDG -0.09, AP1/AP2/A-THR
group 0 (stacked buttons), ALT +0.09, V/S +0.19. LOC under HDG, EXPED under ALT, APPR under V/S.
Windows are 0.05 x 0.018 green on black above each knob (EST).

**Pedestal items** (from front to back, y measured from the aircraft centreline y +0.53)

| Element | x | y offset | z (top surface) | Size | Tag |
|---|---|---|---|---|---|
| Switching panel + ECP | +0.50 | 0 | -0.55 | 0.40 x 0.12 long | EST |
| MCDU 1 / MCDU 2 | +0.33 | -0.16 / +0.16 | -0.57 | 0.146 wide x 0.23 long | EST (ARINC width) |
| RMP 1 / RMP 2 | +0.13 | -0.18 / +0.18 | -0.60 | 0.146 x 0.095 | EST |
| ACP 1 / ACP 2 | +0.02 | -0.18 / +0.18 | -0.60 | 0.146 x 0.10 | EST |
| Thrust levers, pivot | +0.05 | -0.04 / +0.04 | -0.60 | handles 0.30 long, lever angle IDLE 0, CL 25, FLX/MCT 35, TOGA 45 deg forward of vertical-aft reference, reverse latch to -20 | FORUM angles, EST size |
| Speed brake lever | +0.05 | -0.11 | -0.60 | 0.18 handle | EST |
| Flap lever (0, 1, 2, 3, FULL gate) | +0.00 | +0.11 | -0.60 | 0.15 handle | EST |
| Pitch trim wheels | +0.05 | -0.26 / +0.26 (outer faces) | -0.66 axis | 0.20 dia, 0.03 thick, axis along y | EST |
| ENG MASTER 1 / 2 and MODE selector | -0.12 | -0.06 / +0.06, selector 0 | -0.60 | | EST |
| WX radar, lighting, ATC/TCAS (right column) | -0.10 to -0.30 | +0.18 | -0.60 | 0.146 wide | EST |
| Rudder trim panel | -0.28 | 0 | -0.60 | 0.146 x 0.06 | EST |
| Parking brake handle | -0.30 | -0.10 | -0.60 | 0.05 dia rotary | EST |

**Sidesticks, tillers, pedals, seats** (captain, mirror about y +0.53)

| Element | Centre | Size | Tag |
|---|---|---|---|
| Sidestick grip base | (+0.28, -0.42, -0.70) | grip 0.13 tall, neutral tilt 0, travel about 16 deg pitch, 20 deg roll | EST |
| Tiller | (+0.42, -0.55, -0.72) | 0.12 dia handwheel, horizontal | EST |
| Rudder pedals | (+0.95, -0.10 and +0.10, -1.05) | 0.08 x 0.18 pads | EST |
| Seat cushion top | (-0.10, 0, -0.75) | 0.50 x 0.50 | EST |
| Seat back | leaning back 15 deg from (-0.35, 0, -0.75) to (-0.48, 0, +0.05) | | EST |

**Windows** (from the exterior doc converted to the eye frame)

| Pane | x range | z range | Tag |
|---|---|---|---|
| Windshield (No. 1) | sill +1.21 at z -0.38 to top about +0.36 at z +0.34 | | PUB-dwg |
| Sliding window (No. 2) | +0.57 to -0.03 | -0.43 to +0.08 | PUB-dwg |
| Fixed window (No. 3) | -0.10 to -0.73 | -0.43 to +0.08 (current model raised to +0.15) | PUB-dwg |

### 3.2 C172S G1000 (eye = model (2.327, -0.26, 1.652))

The cabin centreline is at y +0.26 in this frame. The pilot is in the left seat at y 0.

**Structure**

| Element | Centre / extent | Size | Tag |
|---|---|---|---|
| Floor | z -1.07 | | EST (code) |
| Firewall | x +0.98 | | PUB |
| Panel face | x +0.50, y from -0.25 to +0.77 | 1.03 x 0.473 (z from -0.60 to -0.13), flat, upright with a slight backward lean of about 5 deg | FORUM size, EST place |
| Glareshield | top at z -0.12, lip at x +0.40, over the full panel width, curved top following the windshield base | 0.12 deep at the lip, rising to the windshield | FORUM height, EST shape |
| Lower panel / knee area | from panel bottom z -0.60 back to the firewall at floor | | EST |
| Pedestal | front face x +0.48 to +0.70, y +0.26 centre, from z -0.60 down to the floor | 0.21 wide | FORUM (21 cm), EST rest |

**Panel items** (all on the panel face at x +0.50)

| Element | y | z | Size (w x h) | Tag |
|---|---|---|---|---|
| PFD (GDU 1040) | 0.00 | -0.24 | 0.300 x 0.196, screen 0.211 x 0.158 offset 0.01 up | PUB size and "in front of pilot", EST z |
| GMA 1347 audio panel | +0.18 | -0.24 | 0.058 x 0.196 | PUB height, EST width |
| MFD (GDU 1040) | +0.36 | -0.24 | 0.300 x 0.196 | PUB order, EST place |
| STBY BATT switch and test light | -0.21 | -0.17 | 0.04 x 0.04 sub-panel | PUB place |
| MASTER (ALT, BAT) rockers | -0.21 | -0.23 | two red rockers 0.02 x 0.04 | PUB place |
| AVIONICS (BUS 1, BUS 2) rockers | -0.21 | -0.28 | two rockers | PUB place |
| Dimming panel (4 knobs) | -0.21 | -0.34 | 0.06 x 0.05 | PUB place |
| Electrical switch row (BCN, LAND, TAXI, NAV, STROBE, PITOT HT, FUEL PUMP etc.) | -0.14 to +0.10 | -0.37 | 0.24 x 0.04 | PUB place (below lower left of PFD) |
| Standby airspeed | +0.11 | -0.42 | 0.08 dia | PUB size class and order |
| Standby attitude | +0.20 | -0.42 | 0.08 dia | same |
| Standby altimeter | +0.29 | -0.42 | 0.08 dia | same |
| KAP 140 autopilot | +0.20 | -0.48 | 0.16 x 0.04 | PUB place (if fitted) |
| Throttle (black, friction lock collar) | +0.17 | -0.55 | knob 0.04 dia, shaft travel 0.10 | PUB "lower centre", EST place |
| Mixture (red ribbed) | +0.27 | -0.55 | 0.035 dia, travel 0.10 | PUB, EST place |
| Alt static knob | +0.10 | -0.56 | 0.02 dia | PUB "adjacent to throttle" |
| Flap switch lever + indicator | +0.40 (indicator +0.37) | -0.50, slot from -0.44 (UP) to -0.58 (30) | lever 0.04 long | PUB lower right of centre, EST place |
| Cabin heat / cabin air knobs | +0.52 / +0.58 | -0.57 | 0.03 dia | EST from callout order |
| ELT switch + Hobbs meter | +0.56 / +0.62 | -0.17 | 0.04 x 0.03 each | PUB place |
| Circuit breaker rows | -0.24 to +0.06 | -0.55 and -0.59 | two rows of 0.012 dia buttons | PUB place (lower edge of pilot panel) |
| MAGNETOS key switch | -0.22 | -0.52 | 0.05 dia | EST from callout 39 |
| Parking brake handle | -0.05 | -0.63 (under panel edge) | T-handle 0.06 | EST from callout 35 |
| Magnetic compass | x +0.45, y +0.26, z +0.10 | 0.07 x 0.06 x 0.07 at the top centre of the windshield | EST |

**Controls**

| Element | Centre | Size | Tag |
|---|---|---|---|
| Pilot yoke shaft exit | (0.50, 0.00, -0.38) | square tube 0.035, sticks out 0.10 to 0.25 with pitch | EST |
| Pilot yoke wheel | (0.32, 0.00, -0.36) at neutral | ram's horn 0.33 wide, 0.12 tall, horns turned up | EST |
| Copilot yoke | (0.32, +0.52, -0.36) | same | EST |
| Rudder pedals with toe brakes, pilot | (0.82, -0.11 and +0.11, -0.92) | pads 0.07 x 0.14, brake hinge at top | EST |
| Rudder pedals, copilot | (0.82, +0.41 and +0.63, -0.92) | same | EST |
| Elevator trim wheel | (0.55, +0.17, -0.80), on the pedestal's left face, axis along y | 0.18 dia, 0.025 thick, indicator above it | PUB on pedestal, EST place |
| Fuel selector (BOTH/LEFT/RIGHT) | (0.45, +0.26, -1.03) on the floor at the pedestal base | 0.10 handle on a 0.12 placard | PUB place |
| Fuel shutoff knob (red, pull to close) | (0.48, +0.26, -0.98) | 0.03 dia | PUB place |
| Pilot seat cushion top | (-0.05, 0.00, -0.67) | 0.45 x 0.45 | FORUM height |
| Seat back | from (-0.25, 0.00, -0.67) up to (-0.38, 0.00, +0.02) | | EST |
| Copilot seat | same at y +0.52 | | EST |

**Windows** (converted from the exterior doc)

| Pane | Extent | Tag |
|---|---|---|
| Windshield | lower edge at the glareshield, x about +0.58, z -0.15, up and back to the roof at x about +0.33, z +0.17 | PUB-dwg via `C172S-geometry.md` |
| Door windows | from about x +0.45 back to x -0.40, sill z -0.30, top z +0.12 | PUB-dwg (traced side view), check against the built hull |
| Overhead | none (high wing), the roof is the wing root at about z +0.17 | PUB-dwg |

---

## 4. Sources

- Airbus, A320 Aircraft Characteristics (May 2023), via `docs/A320-200-geometry.md`.
  https://www.airbus.com/sites/default/files/2023-05/Airbus-techdata-AC-A320_0523.pdf
- Airbus Safety First, "Are you properly seated?" (eye reference indicator).
  https://safetyfirst.airbus.com/are-you-properly-seated/
- Thales, A320 display units, 7.25 in case and 6.25 in useful area. https://www.thalesgroup.com/en/node/21532
- FlyByWire A32NX flight deck documentation (panel names, FCU, gear and autobrake, thrust lever, console).
  https://docs.flybywiresim.com/pilots-corner/a32nx/a32nx-briefing/flight-deck/
- cockpit-a320.fr builder dimensions (panel blocks, glareshield, pedestal, consoles).
  https://www.cockpit-a320.fr/projet_dimensions.htm
- sim-on-a320.com measurement gallery (images only, numbers not readable as text).
  https://sim-on-a320.com/gallery/a320-cockpit-dimensions/
- Simpit A320 dimensions (http only, refused by the fetcher). http://www.simpit.de/a320dim/page_01.htm
- CP Flight FCU/EFIS 1:1 replica size.
  https://www.aviationmegastore.com/en/sim/a320-fcu-captain-efis-set-cp-flight-fcu320cap-171643.html
- AVSIM glareshield thread (2 m from memory). https://www.avsim.com/forums/topic/134156-a320-glareshield-dimensions/
- Cults3D full-size overhead comment. https://cults3d.com/:636009
- PPRuNe thrust lever angles. https://www.pprune.org/3439864-post559.html
- MSFS forum on Airbus RAL colours.
  https://forums.flightsimulator.com/t/thrustmaster-airbus-colours-on-throttle-and-quadrant/378570/9
- FlyAway Simulation A320 cockpit overview.
  https://flyawaysimulation.com/ask/answers/airbus-a320-cockpit-controls-displays-explained/
- Wikipedia, Sidestick. https://en.wikipedia.org/wiki/Sidestick
- Cessna 172S NAV III POH section 7 on ManualsLib, pages 201, 204 to 209, 216, 252.
  https://manualslib.com/manual/1065017/Cessna-172s-Nav-Iii.html?page=204
- GDU 1040 size (Textron parts data as listed by a reseller). https://www.seaerospace.com/sales/product/Garmin/GDU-1040A
- Plane & Pilot, 2005 Electronic Skyhawk (10.4 in displays, three-inch standbys).
  https://planeandpilotmag.com/2005-electronic-skyhawk/
- Jettly, C172 panel 40.5 x 18.63 in (unsourced). https://jettly.com/post/cessna-172-instrument-panel
- FlightSim Times, C172M cockpit measurements (centre console 21 cm wide, numbers mostly in an image).
  https://flightsimtimes.com/2014/01/09/230-c172m-cockpit-measurements/

## 5. Where better numbers would come from

- The Garmin GMA 1347 and GDU 104X installation manuals have outline and cutout drawings. WebFetch
  could not read the PDF text, so the GMA bezel width is still an estimate.
- simpit.de and the sim-on-a320 gallery hold measured A320 drawings, but the numbers are in images.
  Reading them by eye (without copying the images into the repo) would replace most A320 EST rows.
- The C172 parts catalogue panel figures have no dimensions, but scaling them from the 11.8 in
  GDU width would pin down the panel outline.
