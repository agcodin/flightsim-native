# Handoff, 1 January 2027

Overnight work on every airport is under way, with the night lighting as part of it. The user asked for it to go on until they say stop, without heating the laptop. So far gates, aprons, terminals and jet bridges are lit at night everywhere, hangars have real doors and roofs (`HangarBuild.cpp`), gaps between aprons and taxiways are paved, and false hills and one false 400 m tower were taken out. Control towers have proper shafts and glass cabs (`TowerBuild.cpp`). SFO's tower is drawn with the obstacles, and the beacon and the tower camera there are moved to it (`AAirportActor::UseTower`). The tower view has its own detail setting for the ground (`AAircraftPawn::UpdateTowerDetail`). At KVNY by day the game still freezes for 50 to 110 ms about 30 s in, on most flights. The version before this work (b4c5b58) does the same. Traces show the graphics chip idle for 40 to 70 ms before it starts the frame after a city tile's mesh is uploaded, with the render thread waiting on its occlusion queries. A larger tile 5 s later causes no freeze. Cutting the mesh into pieces did not help. `rhi.Metal.ForceNoHeap=1` did not cure it either (52, 58 and 69 ms with it, 69, 83 and 75 ms without). Parked aircraft pick up light from a floodlit apron. On a checkout whose aircraft were imported before this, run `Game/Scripts/add_apron_bounce.py` once. An airport can have 800 floodlights where it had 400, which Atlanta and JFK needed. Burbank shows no building at its new terminal, as the cached map data is from July 2026, before it opened. Stand pads are sized to the aircraft and stop at the taxiway, which ended the saw teeth at London City. Bare patches beside terminals at LAX and Denver are paved. Ground vehicles pick up the apron's light too, and a faint light from above keeps fields from going pure black at night. The manual has the details. Stands with no gate mapped are faced by the nearest wall (`FaceStands` in `GeoData.cpp`), which gave Hartford, Liverpool and others their gates. Trees are cut into shape by `M_Foliage`. Pictures were checked at KSFO, KLAX, KORD, KDEN, KBOS, KTTN, KVNY, KHVN, 39N, EGLL, EDDF, EHAM, LSZH, RJTT, VIDP, EGCC, EGLC, KLGA, KSMF, KJFK, KEWR, KATL, KMDW, KOAK, KBUR, KSJC, KHAF, KPAO, KTEB, KMIA, KBDL, KHPN, KABE, KLGB, KHWD, KAPA, KRHV, KSQL, EGGP, CYZV and UKHH. Light poles now keep clear of stands and lead-in lines. Runway, taxi route and arrival gate vary from flight to flight, and `FlightWeather.cpp` does the kinds of weather, falling rain and snow, and lightning.

The aircraft now look painted instead of matte, and big gates have room for the wings. The meshes had never used their glossy materials because of a fault in `import_aircraft.py`, which is fixed. The paint also has a clear coat, better wing greys, polished slats and rivets on the C172. The fuselage, engines and tail mirror the sky above and sunlit ground below. The manual has the details under wingtip room and in the section on the four aircraft. The imported assets are not in git, so a fresh clone has to build and import all four.

Gates are built for large, small or light aircraft, and the menu, ground control, AI traffic and parked aircraft all keep to that. The layout is in `StandLayout.cpp`. The same day every situation measured came out above 60 fps at the median, mostly by drawing the HUD in batches. The Performance section of the manual has the figures. Still over 16.7 ms now and then are the outside view on approach with cloud and a low sun (about 10% of frames) and the first seconds after loading.

Both stutter fixes and the shadow change are finished and pushed. Their causes, numbers and settings are in the Performance section of [MANUAL.md](MANUAL.md). On a KSFO take-off the shadow change took the median frame from 14.6 to 12.6 ms, about 68 to 79 fps.

The ground is Esri World Imagery again, because the user wants sharp ground detail. The USGS and Sentinel-2 pictures that replaced it for part of 25 December are still there with `-OpenImagery`. Clouds now redden at sunset.

Also on 25 December, a scattered cloud layer went from 21.8 to 15.5 ms a frame, the view at dusk stopped washing out, and the saw teeth on the aircraft's shadow under a low sun were smoothed. The manual has the details.

The second stutter fix has two parts. A patch to Cesium stops it computing tangents that the water does not need, and `r.Shadow.Virtual.MaxPhysicalPages=2048` keeps the 537 MB memory step inside loading. Three take-offs with both had 0, 3 and 3 frames over 30 ms after the first 8 s, the worst 51 ms. Three without had 10, 7 and 11, the worst 60 ms. Run `tools/install_cesium.sh` or `tools/patch_cesium.py` and rebuild on any machine that has the older plugin, because the plugin is not in git.

## What is not known

- The ground colour in the reflections fills everything below the world's own horizon. It fades out when a long flight has tilted the real horizon by more than about 11 to 26 degrees, and that has not been checked in a picture.
- Nothing shows what asks for the 537 MB blocks of graphics memory. Garbage collection, AI traffic, the moving sun, Metal heaps, the Metal interrupt thread, GPU timing samples, the CSV profiler, single pass shadow drawing, the culled instance buffer and large city tiles were each ruled out. It needs both the city and the shadows to be on.
- The smaller terrain cache was not tested by itself. The older flights with the 1 GB cache had a second stall about 61 s after launch, and the flights with 512 MB and Nanite on did not.
- The step still causes one freeze of about 0.1 s while the world loads, 5 to 6 s after the first frame. It has only been checked at KSFO, on the 777, for flights of about a minute.
- The stall was not measured with `-OpenImagery`.
- There are no pictures of the shadow settings from above about 17,000 ft, where nothing casts a shadow on the ground any more.

- One run at VIDP on 1 January crashed 46 frames in, on a worker thread, with a stack trace that names no function. It did not come back in six tries or in any run since. At the time `DefaultEngine.ini` used the outdated name of the clustered shading setting, which logged an error at every start. That is fixed, but nothing shows it was the cause.
- Terminal and hangar shapes are typical ones placed on the mapped outlines, not copies of the real buildings.
- The README and manual pictures of the airports still show the older look.

## What to do next

1. Look at the shadows from high up. In motion they were checked on 25 December and nothing needed changing (the manual has the details), but no clip had a sharp cloud shadow edge crossing the ground. If the aircraft's need to be better, the three settings are in `DefaultEngine.ini`, and `ApplySun` sharpens them under a low sun. The manual lists what the alternatives cost.
2. If shadows still need to be cheaper, distant airports and the thin fence wires are the places to start. Before the change, airports were about 1.2 ms of the cost, the city 0.6 and terrain 0.5.

After that, the open items in the older notes are weather (several cloud layers, wind that changes with height, icing, lightning strikes), water with waves, airport detail, Airbus style screens for the A320, and larger projects such as live traffic, multiplayer and VR. `docs/TODO.md` and `ROADMAP.md` are partly out of date, so check the code before starting one.

## How to measure

`-LogHitches` logs each frame over 30 ms. Skip the first 8 s after the first drawn frame, which are always rough while the world loads. The first launch in a while can take 18 s to draw a frame, and later ones about 11 s. GPU memory comes from `ioreg -r -d 1 -w 0 -c IOAccelerator`, field "Alloc system memory", read about 15 times a second. Fly one graphical run at a time, and alternate the two settings being compared.

The scripts are in `/private/tmp/claude-501/s/391803732686/scratchpad`, which a restart can clear. `build.sh` builds. `stallfly.sh NAME flags` flies the departure with `-FlightTest -FlightTestSeconds=56 -Time=13 -LogHitches` at 1080p offscreen. `gpu.sh NAME SECONDS FRAMES flags` makes a GPU profile and `sg.py NAME` prints its shadow cost. `shotv.sh NAME SECONDS CVARS flags` takes screenshots with other settings. `gpumem.py` records memory, `steps.py` lists the jumps and `big.py` lists the stalls. That folder also holds about 5.7 GB of trace files (`fly.utrace` and `tr/`) that are no longer needed.

## Limits the user set

- Push only when the user asks.
- Ask before downloading files.
- Test runs stay silent, with `-nosound -NoRadioCalls`.
- One heavy job at a time, and keep the laptop under 180 °F. This came through another session on 25 December and replaces the earlier word that tests may run at full load. The suite runs with `--jobs=2`.
