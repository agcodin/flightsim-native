# Getting started

This page takes you through a first flight, from the start menu to a gate at the other end. It
assumes the game is already built as the [manual](MANUAL.md) describes, with Unreal Engine 5.8 on a Mac with
Apple silicon. Every key is also listed in the manual and on screen when you press H.

## Starting the game

Run the game from the project folder with this command.

```bash
"/Users/Shared/Epic Games/UE_5.8/Engine/Binaries/Mac/UnrealEditor" "$PWD/Game/FlightSim.uproject" -game
```

The start menu opens over a paused world. Click the airport to choose another from the list, or type
part of its code, name or city to search for it. Pick the aircraft at the bottom. The 737-800 is the
easiest airliner to start with, and the Cessna 172 is slower and more forgiving still. Then choose
where to start. A runway puts you lined up for take-off, a gate puts you at a stand with the jet
bridge on, and On final puts you on the approach with the gear down. You can also click a gate or a
runway number on the map.

Now starts the flight at the real local time at that airport, and Live uses the airport's latest
METAR for the wind, cloud and visibility. Press Fly when you are ready, and F10 brings you back to
the menu at any time.

## Your first take-off

Start on a runway in the 737 and follow these steps in order.

1. Press `]` once for flaps 1 and again for flaps 5, the usual take-off setting.
2. If the aircraft won't roll later, the parking brake is on, and P releases it.
3. Hold R to bring the throttle up to full. The engines take a few seconds to spool.
4. Keep the aircraft on the centreline with Q and E, which steer the nosewheel and the rudder.
5. At about 145 knots pull back gently with S or the down arrow until the nose rises.
6. Once the radio altitude climbs past a few hundred feet, press G to raise the gear.
7. Above 200 knots press `[` to bring the flaps up one step at a time.

If you want help, Z turns on the autopilot, which holds the heading, height and speed you have
now. The `,` and `.` keys change the heading it holds, `-` and `=` the altitude and `;` and `'`
the speed.

## Your first landing

The simplest landing is to start 10 nm out on final from the menu. The aircraft starts on the
glide path with the gear down and the flaps set. Press X and the autopilot flies the localizer and
glideslope down to the runway and lands by itself. Pull the throttle back with F after touchdown
and hold B to brake, or press Y before landing to choose an autobrake setting.

To land by hand, keep the runway ahead of you and the four lights beside the touchdown zone at two
white and two red. Two of either colour means you are on the glide path, and more white means you
are high. Hold about 145 knots in the 737. Over the runway, close the throttle and raise the nose
slightly so the aircraft settles onto its main wheels.

The landing rate shows at the top of the screen after every touchdown. Under 360 feet per minute
is green, under 600 is amber, and 600 or more is a hard landing. Lifting the nose too far on the
ground scrapes the tail, which the HUD shows as TAIL STRIKE.

## Talking to air traffic control

Press C whenever you are ready for the next step, and the pilot makes the request that fits. At a
gate it asks for pushback, on the apron it asks to taxi, at the runway it asks to take off, and in
the air it checks in or asks for the approach. The controller's answer appears in the box at the
bottom of the screen and on a Mac it is spoken aloud. Press I to hear the airport's ATIS, with the
wind, the visibility and the runway in use.

## From the gate and back

Start at a gate, then press C to ask for pushback and U to start the tug. Q and E steer the tug,
and U again sends it away. Press C to ask for taxi, then K to draw the taxi route on the map. M
shows or hides the map, and O changes its range.

After landing, slow below 40 knots and press C to ask for a gate. The controller reads the route
and K shows it. As you turn onto the stand's yellow lead-in line, the board on the terminal ahead
counts down the metres to the stop mark. Arrows on it tell you which way to steer, and it shows
STOP when the nose is in the right place. Set the parking brake with P.

## Cameras and other keys

V cycles through the chase camera, the flight deck and the control tower. Hold the right mouse
button to look around and use the wheel to zoom. Space pauses the game and Tab runs it at two or
four times the normal rate, which helps on a long cruise. L turns the landing lights on and off.
