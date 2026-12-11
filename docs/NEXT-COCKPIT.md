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

## Next steps, in order

1. **Check the dimmer curve at night.** Look at the night shots for light levels 1 and 3 that were rendered just before the pause. The knobs now use a power-2.5 curve so that low settings stay dim after night exposure adjusts. If the low settings are still too bright, try a steeper curve, or narrow the night exposure range while in the cockpit (FlightSimGameMode.cpp, ExposureMin/Max).
2. **Test it by hand.** In the game, press V for the cockpit view, hover over the overhead light knobs and click them.
   - Confirm that the hover tag follows the cursor.
   - Confirm that holding the right mouse button to look around still works.
   - Confirm that the scroll wheel still zooms when the cursor is not over a knob.
3. **Make the knobs turn.** Each knob's pointer should rotate with its setting. Right now the knobs are part of the static mesh, so each one would need its own small pivot part.
4. **Overhead shape.** In real photos the overhead is a flat, sloped panel that meets the ceiling cleanly. Ours hangs down with a dark gap in front of it. Close the gap and check it against the photos.
5. **Smaller polish.** Shape the seats, side consoles and glareshield ends, give the yoke hub a slimmer housing, and add knob caps that match the 777's cream-coloured light knobs.
6. **Later, after the user's OK.** Wire the rest of the cold and dark switches (battery, APU, fuel pumps, engine start) using the tags in docs/777-cockpit-controls.md.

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
