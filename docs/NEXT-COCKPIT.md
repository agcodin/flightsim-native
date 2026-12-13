# 777 cockpit: where it stands and what's next

Written 2026-12-11 when work paused for the night.

## Done and working

- The 777 flight deck is rebuilt from photos of real 777s. It has the right glareshield height and the full panel layout.
- 249 controls are tagged in code with what each one does. The list is in docs/777-cockpit-controls.md.
- The yokes have the real ram's horn shape, and the columns are round.
- A daylight fill light keeps the overhead from going black in the daytime.
- The cockpit light knobs are the only working controls. They are DOME, MASTER BRIGHT, GLARESHIELD FLOOD and STORM on the overhead, plus AISLE FLOOD, MAP and CHART on the aisle stand.
  - Hover the mouse over any control to see its name, its setting and what it does.
  - Left-click or scroll up over a light knob to turn it up. Shift-click or scroll down turns it down. STORM flips on and off.
  - Picking was tested with -CockpitPoke=GLARESHIELD_FLOOD, which turned the knob up to BRIGHT.

## Done on 2026-12-12

- **Dimmer curve:** checked at night. Level 1 is a faint glow, 3 a medium flood and 5 full.
- **Picking:** goes through the same screen-to-world path as the mouse cursor. DOME, MAP and STORM all respond in the test. Picking is at least 2.5 cm wide, so the small knobs are easy to hit. Clicks and hover changes are written to the log as "Cockpit click" and "Cockpit hover".
- **Knob pointers:** each light knob's pointer turns with its setting, from OFF at seven o'clock round to BRIGHT at five o'clock.
- **Overhead:** a tan header and side fairings close the dark gap around it.
- **Seats:** the 777 seat has floor tracks, a cushioned pan, a raked back with bolsters and a sheepskin centre, a headrest and armrests.
- **Side consoles:** each has an armrest pad, an oxygen mask box (tagged, not working) and a chart holder.
- **Yoke hub:** the housing is slimmer, with a logo plate.

## Fixed on 2026-12-12: cockpit lag and in-flight jitter

- **Cockpit lag:** the cockpit view fell to about 7 fps once airborne. The ND's 15 nm map was drawing every taxiway of every airport within 25 nm, thousands of sub-pixel lines a frame. Pavement now draws only at the ground ranges. The cockpit now holds about 52 fps in flight, against 66 fps outside.
- **Jitter:** JSBSim was stepped in whole 1/120 s steps with the rest carried over, so frames got 2 or 3 steps in turn. The aircraft moved by uneven amounts, and its apparent speed jumped 17 to 25% from frame to frame. Now each frame is split into equal steps of at most 1/120 s, and the jump is 0.1%. The change is in the JSBSim plugin's TickComponent.
- **Measuring:** a "Perf:" log line every 5 s gives fps, the worst frame, game time against real time, and the speed jitter. -CockpitScreenTimes, -CockpitSkipScreen=N and -CockpitNoScreens help profile the screens.

## Cold and dark start (working since 2026-12-11)

Tick "Cold and dark (777 at a gate)" in the menu, or pass `-ColdDark` with `-Gate=`. Everything starts off, with ground power plugged in until pushback. Hover a switch to see its position, click to work it (shift-click or the wheel turns a knob back). The order a crew uses:

1. BATTERY on. The lights and the engine display's alert list come alive.
2. EXT PWR PRI on, for AC. That powers the screens and panel lights.
3. APU knob to START (two clicks, OFF to ON to START). It springs back to ON and spools up in about 40 s, until the display shows APU RUNNING.
4. APU GEN and APU BLEED on, then the four main fuel pumps, BEACON and NAV.
5. START R to START. At about 25% N2 put FUEL CONTROL R to RUN, or with AUTOSTART on put it to RUN straight away. The engine lights, the selector drops back at 50%, and it runs at idle (60% N2) after about 30 s.
6. The same for the left engine, then GEN CTRL L and R on.

`-FlightTestColdStart` runs that sequence and logs the state every 5 s. The systems model is `AircraftSystems.cpp`, which is simplified (one AC bus, no load shedding, packs and hydraulic pumps have positions but no effect yet).

## Added on 2026-12-12: the start menu, switch lights and a start checklist

- **Start menu:** redone as one dark screen with the aircraft as cards down the left and departure, weather and the flight plan on the right. The start is a row of buttons, On the runway, At the gate, Gate cold and dark (777 only) and On final. The HUD stays hidden behind it.
- **Checklist:** a cold and dark start shows a 13-item checklist at the top left. It ticks each item off from the switches themselves, highlights the next one and says where to find it. It goes away 15 s after the last item.
- **Switch lights:** the overhead push buttons light their legends from the battery. OFF is white, the fuel pumps show amber PRESS, the bus ties amber ISLN, and ground power shows AVAIL and ON. The APU, START and IGNITION knobs turn to their positions, the exterior and landing light switches flip, and the FUEL CONTROL handles sit up at RUN and down at CUTOFF.
- **AUTOSTART:** with it on, FUEL CONTROL can go to RUN together with START, and the fuel is held back until N2 reaches 22%.
- **Standby display:** the ISFD is now a real screen with attitude, speed, altitude and heading, and it works on the battery alone.
- **HUD:** the panels have a faint edge, the autopilot mode strip only shows while something is engaged, and turbofans show N2 over the N1 bars.
- **Test runs are silent:** -FlightTest, -RenderOffscreen and -unattended runs mute the game and the spoken callouts even without -nosound.

## Done on 2026-12-12 (evening)

- **Windows:** each pane now has a dark frame, clipped as a band round the window so both edges are clean. The No. 2 window's top falls aft, and the No. 3 window is smaller and tapers (`WindowSlope` in the spec). The shell is finer (288 round, 2.5 cm along) and the cockpit still holds about 70 fps on the ground.
- **Circuit breakers:** P11, the overhead circuit breaker panel, sits aft of P5 over the pilots' heads. It has nine labelled groups of 70 breakers.
- **Exterior lights:** the logo, wing, taxi and runway turnoff lights now light the airframe and ground, each on its own switch. Logo lights start on.

## Done on 2026-12-13 (long flights, ground services)

- The world re-centres under the aircraft every 150 km in flight (`-RecentreKm=` for tests). Unreal's
  axes are only level near the georeference origin; at Delhi, 11,000 km from JFK, "up" leaned about
  100 degrees, which turned the chase camera on its side and hung the airport's rebuild. The
  airports, city and night lights move with the change; JSBSim's aircraft follows by itself. A
  JFK to Delhi flight at 100x re-centred 60 times, built Delhi with its taxiways, buildings,
  stands and bridges, and autolanded.
- Ground services panel: jet bridge, ground power, fuel truck, baggage loaders, catering, chocks
  and cones, each called or sent away on its own at a stand, plus Load instantly. At a stand
  boarding waits for the bridge, the holds for the loaders and the tanks for the truck. `-SvcTest`.
- DISPLAY BRIGHT knob on the 777's flight deck lights panel and a slider in Options (each step
  doubles or halves the screens' brightness).
- `-CockpitDump` lists every flight deck control and whether it is wired: 88 of the 777's 292 are.
- Every 777 control now works (AircraftCockpit.cpp). The MCP buttons and knobs set the autopilot,
  the thrust, reverse, flap, speed brake, gear and parking brake levers and the trims move the
  aircraft, EFIS RANGE sets the map, BARO and MINS set the altimeter and decision height callout,
  DISPLAY SELECT picks the lower display's page and CANC/RCL hide and recall cautions. The radio
  panels tune and swap frequencies, the transponder takes a squawk, the fire handles shut off an
  engine or the APU, fuel jettison drains to FUEL TO REMAIN, the RAT switch drops the RAT, the GND
  PROX switches inhibit their warnings and MASTER WARNING silences the warning of the moment.
  Switches with nothing to simulate keep their own position (from the list in what they do), and
  their levers and pointers move. Many add EICAS cautions or memos (window heat off, anti-ice on,
  EEC alternate, stabiliser cutout and others). `-CockpitDump -CockpitWorkAll` clicks each once
  and logs the change: 289 of the 292 report a state and 268 change on a click at the gate (the
  rest are push buttons that do nothing with the autopilot off on the ground).
- Still open: the HUD's moving map is blank on the ground at the arrival airport after an autoland
  at Boston (with or without re-centring). The lower display still shows the route and radio
  page whichever DISPLAY SELECT page is picked.

## Done on 2026-12-13 (centre tanks)

- Every airliner burns its centre tank: the A320 got one (JSBSim's had none), the 777 switches its
  CTR pumps on at lift-off if both are off with centre fuel aboard, the 737 already fed from it.
- The A320 autolands: real elevator travel, a trimmable stabiliser with Airbus-style autotrim, and
  a weight-scaled approach speed. It used to dive through the glideslope with full up elevator.
- Per-type flap placards for the flight logic and the FLAP OVERSPEED warning.
- The managed take-off's acceleration holds about 1,200 fpm instead of dropping the nose (a 737
  sank into DON'T SINK at 1,100 ft).
- `-Tanks=L,C,R` and `-CtrPumpsOff` for feed tests. 777, 737, A320 (normal and 78 t) all flew JFK to
  Boston at 100x and landed with reverse thrust, no warnings.

## Done on 2026-12-13 (later)

- The JFK to Delhi crash, found by the user: the wing tanks emptied while the centre tank stayed
  full, because fuelling never switched the centre pumps on, and the overhead fuel switches couldn't
  be clicked in flight. Fuelling now turns them on, crossfeed balances the wings, the fuel caution
  stops fast time, and cockpit clicks are carried to the current camera.
- Cruise at the type's Mach (0.84 for the 777) instead of 260 kt.
- Managed take-off rotates at a weight-scaled VR with an integral pitch loop, holds VR + 25 to
  1,000 ft and brings the flaps in on schedule. The approach puts the flaps out one at a time
  inside their limits. Neither sets off FLAP OVERSPEED now, which had dropped 100x to 1x.
- Autoland reverse thrust from touchdown to 60 kt.
- Radio range (50 NM, 100 for approach and departure), departure retune at the hand-off, and a
  Mute ATC button.
- World map (F9): drag, scroll zoom, route, track, airports as dots. Coastlines would need outline
  data the project doesn't have yet (Natural Earth is public domain).


- A JFK to Delhi flight at 100x came down near the end of the route. The log had no state to say
  why, and two repeat runs (with and without traffic and ATC) flew it cleanly. Fast time now drops
  to 1x on warnings, autopilot loss, altitude runaway, a low descent, an engine stopping or a fuel
  caution, and flights log their state every 10 minutes. If it happens again, the State lines and
  the "Back to 1x" line will show what went first.
- Day-night cycle: the clock runs with the sim rate, the sun moves, and the lights and exposure
  follow the sun's height at the aircraft. The HUD shows local time in fast time and Options
  freezes the clock. `-FreezeTime` keeps the old fixed time.

## Done on 2026-12-12 (late)

- The passenger view hides the night cabin window boxes, which showed edge-on as dark slabs from a
  cabin window and threw off the exposure at dusk. SetView also reapplies the light brightness.
- Fast time: Tab now goes to 10x and 100x. Above 4x the pawn steps JSBSim in 0.1 s slices with the
  autopilot between them.
- Fuel and load: passengers, cargo and fuel for every aircraft, a load sheet in the Aircraft panel,
  boarding and fuelling on the ground, the 777's centre-first feed, fuel cautions, and a weight-based
  minimum speed in the autothrottle. See "Fuel and load" in the README.

## Done on 2026-12-12 (night)

- **Overhead order:** a 777 systems study guide's scan order gives the columns (navigation and flight controls, electrical, then the second column with the hydraulics). The aft row is now ADIRU and flight controls over the electrical panel on the left, hydraulics in the centre, and air conditioning on the right. Fuel jettison has its own panel left of the fuel pumps.
- **Working breakers:** 32 of P11's breakers are real switches (`CB ...` in `FAircraftSystems`). Each pulls out 8.5 mm to show its white collar and cuts what it powers. Hover picks the breaker the ray passes closest to when several are about as far.
- **Hydraulics and packs:** three hydraulic systems with engine, electric, air driven and demand pumps and the RAT. Controls, flaps, gear retraction, steering and the autopilot depend on them. Packs pressurize a modelled cabin altitude. Pumps and packs light FAULT.
- **Aft wall:** a full bulkhead with the flight deck door (frame, panels, lever, viewer, lock light), the first observer's seat folded against it, a coat closet with the crash axe, flashlight and halon bottle, and the P6 breaker panel on the right sidewall.
- **Side consoles:** a bevelled inboard edge, a darker top plate, a speaker grille, a cup holder, the headset jacks and a map light.

## Next steps, in order

1. **Screens in direct sun.** By day, sunlight on the display glass washes every screen out to white. The display material needs much less reflection.
2. **Seats in sun.** The seats read pale only where direct sun lands on them. Their leather is already near-black, so this is the lighting, the same problem as the screens.
3. **Switch legends by day.** The lit legends are easy to see at night but faint in daylight on the bright overhead.
4. **More switches with effects.** Anti-ice, window heat, recirculation fans, trim air and the outflow valves still only move.
5. **Breakers by hand.** P11's static breakers and P6 are scenery. Only the 32 named ones pull.

## Deferred by the user (exterior)

- Repaint the exterior windshield so it matches the cockpit windows.
- Make the nose gear steer.
- Add the thrust reversers to the exterior model.
- Fix the runway hold-short markings that look wrong.

## Test flags

- `-CockpitLightsAll=0..5` sets every light knob.
- `-CockpitPoke=NAME` aims at a control and clicks it, using `_` for spaces.
- `-CockpitLamps=N` scales the lamps, and `-CockpitFill=N` sets the daylight fill in candelas.
- `-DumpCockpitControls` writes Game/Saved/CockpitControls.csv.
- `-CockpitPitch=N` starts the cockpit camera at that pitch, for screenshots.
- `-SwitchOff=CB_PACK_L,ENG_PUMP_L` turns 777 switches off at the start (a breaker's off is PULLED). The test log then shows a `SysState:` line every 10 s.
- `-CockpitScreenTimes` logs each screen's slowest draw, and `-CockpitSkipScreen=N` skips one (99 skips all).
- `-OverheadView` starts in the overhead view (V reaches it after the flight deck).
- `-PaxView=1..3` starts at a cabin window: behind the left wing, behind the right, ahead of the left.
- `-SwitchOn=WING,TAXI,TURNOFF_L` turns 777 switches on at the start (names as in the hover text, `_` for spaces).
- `-CockpitLook=N` starts the cockpit camera at that yaw, for screenshots.
- `-Flight=KSFO-KSMF` plans and flies a flight 2 s in (add `-Cruise=FL350` for a set level).
  `-Airport=KSMF -Runway=17R -Approach=25 -Flight=KSFO-KSMF` tests only the vectors and landing.

## State on 2026-12-12

- The Flight panel (FlightPlan.cpp, AircraftFlight.cpp) flew KSFO to KSMF end to end in tests.
  The approach captured the localizer at 13.5 NM, captured the glideslope from below and touched
  down at 322 fpm on 35L. Real SIDs, STARs and charts are not in the game's data, so the plan uses
  a straight-out departure, VORs and approach control's vectors.
- Not checked visually yet are the PAPI and approach light directionality, the street lights
  (Overpass was too busy to return roads), and the taxi line on the ND after it was widened.
- The module now builds with `bUseUnity = false`, because unity bundles kept merging files whose
  anonymous-namespace helpers share names.
- Terrain tiles wait at most 15 s for OpenStreetMap before they are served without the taxiway
  flattening. Cesium never re-asks for a tile that timed out after 30 s, which had left holes.
  Airports now spawn once their runway heights are known, and the taxiways follow when OSM answers.
  A runway start waits 20 s for the start airport's OSM data, and a gate start waits 100 s.
- 777 model: the main gear side brace folds on its own bone, the canoes' back halves ride on the
  flaps, and a dark fan frame sits behind the fan blades. Rebuild with build.py and re-import.
- The cockpit frame rate fell from about 80 to 35 fps once the 777 was powered at a big airport.
  The ND's ground map drew some 650 thick canvas lines per redraw, and Canvas draws those one at a
  time, about 100 ms of render time each redraw. ClippedLine now turns lines into triangles and
  DrawMap sends the whole map as one batch, which brought it back to about 73 fps at JFK.
- A crash when OSM data arrived after a terrain tile had already been served at its deadline is
  fixed (the tile's retry callback had been unbound).
- The 777 windscreen opens 20 degrees up instead of 32, with its outer edge leaning in 11 degrees,
  to match the exterior panes.
