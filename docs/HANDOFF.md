# Handoff, 24 December 2026

The stutter fix is finished. The cause, the numbers and the two settings are in the Performance section of the README. It was pushed on 25 December.

## What is not known

- Nothing shows what asks for the 537 MB blocks of graphics memory. Garbage collection, AI traffic, the moving sun, Metal heaps, the Metal interrupt thread, GPU timing samples and the CSV profiler were each ruled out.
- The smaller terrain cache was not tested by itself. The older flights with the 1 GB cache had a second stall about 61 s after launch, and the flights with 512 MB and Nanite on did not.
- A few frames of 50 to 80 ms are left, about three in four minutes. Their cause has not been looked into.

## What to do next

The best next step for the frame rate is the cost of shadows, about 4 ms of a 15 ms frame. Removing shadows from one group at a time saved about 1.2 ms for airports, 0.6 for the city and 0.5 for terrain. Aircraft made no difference. Distant airports and the thin fence wires are good places to start.

After that, the open items in the older notes are weather (storms, several cloud layers, wind that changes with height, icing), water with waves, airport detail, Airbus style screens for the A320, and larger projects such as live traffic, multiplayer and VR. `TODO.md` and `ROADMAP.md` are partly out of date, so check the code before starting one.

## How to measure

`-LogHitches` logs each frame over 30 ms. Skip the first 8 s after the first drawn frame, which are always rough while the world loads. The first launch in a while can take 18 s to draw a frame, and later ones about 11 s. GPU memory comes from `ioreg -r -d 1 -w 0 -c IOAccelerator`, field "Alloc system memory", read about 15 times a second. Fly one graphical run at a time, and alternate the two settings being compared.

The scripts are in `/private/tmp/claude-501/s/391803732686/scratchpad`, which a restart can clear. `build.sh` builds. `stallfly.sh NAME flags` flies the departure with `-FlightTest -FlightTestSeconds=56 -Time=13 -LogHitches` at 1080p offscreen. `gpumem.py` records memory, `steps.py` lists the jumps and `big.py` lists the stalls. That folder also holds about 5.7 GB of trace files (`fly.utrace` and `tr/`) that are no longer needed.

## Limits the user set

- Push only when the user asks. Commits stay local on main.
- Ask before downloading files.
- Test runs stay silent, with `-nosound -NoRadioCalls`.
- The user said tests may run at full load.
