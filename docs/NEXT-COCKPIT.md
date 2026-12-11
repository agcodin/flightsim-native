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
5. START R to START. At about 25% N2 put FUEL CONTROL R to RUN. The engine lights, the selector drops back at 50%, and it runs at idle (60% N2) after about 30 s.
6. The same for the left engine, then GEN CTRL L and R on.

`-FlightTestColdStart` runs that sequence and logs the state every 5 s. The systems model is `AircraftSystems.cpp`, which is simplified (one AC bus, no load shedding, packs and hydraulic pumps have positions but no effect yet).

## Next steps, in order

1. **Switches that show their state.** The pushbuttons should light ON/OFF (and the APU, START and IGNITION knobs and the FUEL CONTROL levers should move), as the light knobs' pointers do. Right now only the hover tag shows a switch's position.
2. **AUTOSTART.** With AUTOSTART on, the real 777 puts fuel in by itself; here FUEL CONTROL must still be moved by hand.
3. **Standby instrument on battery.** The small standby screen stays lit with no power.
4. **Seats in sun.** The seats read pale only where direct sun lands on them. Their leather is already near-black, so this is the lighting.

Done on 2026-12-12: the STORM switch's lever flips with the switch, forward (toward the panel's top) for ON.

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
