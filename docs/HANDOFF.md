# Handoff, 25 December 2026

The stutter fix and the shadow change are both finished and pushed. Their causes, numbers and settings are in the Performance section of [MANUAL.md](MANUAL.md). On a KSFO take-off the shadow change took the median frame from 14.6 to 12.6 ms, about 68 to 79 fps.

After those measurements the ground pictures changed from Esri to USGS and Sentinel-2, and clouds began to redden at sunset. The suite report of 25 December, 16:30, shows 23 of 23 passed.

## What is not known

- Nothing shows what asks for the 537 MB blocks of graphics memory. Garbage collection, AI traffic, the moving sun, Metal heaps, the Metal interrupt thread, GPU timing samples and the CSV profiler were each ruled out.
- The smaller terrain cache was not tested by itself. The older flights with the 1 GB cache had a second stall about 61 s after launch, and the flights with 512 MB and Nanite on did not.
- A few frames of 50 to 80 ms are left, about three in four minutes. Their cause has not been looked into.
- No stall or shadow measurement is on record since the imagery changed. The new pictures could use a different amount of graphics memory, which is what brought the stall on before.
- The shadow settings were compared in still pictures only. There is no record of a check for flicker in motion, or of pictures from above about 17,000 ft, where nothing casts a shadow on the ground any more.

## What to do next

1. Fly the KSFO take-off with `stallfly.sh` two or three times to see whether the stall has stayed away with the new imagery, and record graphics memory with `gpumem.py`.
2. Profile the same take-off with `gpu.sh` and compare it with 12.6 ms a frame and 2.3 ms of shadows.
3. Look at the shadows in motion and from high up. If they need to be better, the three settings are in `DefaultEngine.ini`. The manual lists what the alternatives cost.
4. If shadows still need to be cheaper, distant airports and the thin fence wires are the places to start. Before the change, airports were about 1.2 ms of the cost, the city 0.6 and terrain 0.5.

After that, the open items in the older notes are weather (storms, several cloud layers, wind that changes with height, icing), water with waves, airport detail, Airbus style screens for the A320, and larger projects such as live traffic, multiplayer and VR. `docs/TODO.md` and `ROADMAP.md` are partly out of date, so check the code before starting one.

## How to measure

`-LogHitches` logs each frame over 30 ms. Skip the first 8 s after the first drawn frame, which are always rough while the world loads. The first launch in a while can take 18 s to draw a frame, and later ones about 11 s. GPU memory comes from `ioreg -r -d 1 -w 0 -c IOAccelerator`, field "Alloc system memory", read about 15 times a second. Fly one graphical run at a time, and alternate the two settings being compared.

The scripts are in `/private/tmp/claude-501/s/391803732686/scratchpad`, which a restart can clear. `build.sh` builds. `stallfly.sh NAME flags` flies the departure with `-FlightTest -FlightTestSeconds=56 -Time=13 -LogHitches` at 1080p offscreen. `gpu.sh NAME SECONDS FRAMES flags` makes a GPU profile and `sg.py NAME` prints its shadow cost. `shotv.sh NAME SECONDS CVARS flags` takes screenshots with other settings. `gpumem.py` records memory, `steps.py` lists the jumps and `big.py` lists the stalls. That folder also holds about 5.7 GB of trace files (`fly.utrace` and `tr/`) that are no longer needed.

## Limits the user set

- Push only when the user asks.
- Ask before downloading files.
- Test runs stay silent, with `-nosound -NoRadioCalls`.
- The user said tests may run at full load.
