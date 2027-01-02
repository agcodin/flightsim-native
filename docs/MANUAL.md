# FlightSim Native manual

Everything the sim does and how to build it. The short version is the [README](../README.md).

New to the sim? [docs/GETTING_STARTED.md](GETTING_STARTED.md) walks through a first flight.

The ground in this manual's older pictures is Esri World Imagery (Esri, Maxar, Earthstar Geographics).
A picture with a credit line along its bottom edge uses the sources named there.

A desktop flight simulator built on Unreal Engine 5.8, with Cesium for Unreal streaming the globe
and JSBSim flying the aircraft. The globe works without any account, from open terrain data, Esri
satellite imagery and runways generated for 10,600 airports, and switches to Cesium World Terrain and
Google Photorealistic 3D Tiles when the project has a Cesium ion token. It is the
successor to the browser sim in `~/flightsim`, which stays as it is.

Every aircraft model here is built from published dimensions by our own Blender scripts, so no
third-party 3D model licence applies. There are four: the Boeing 777-300ER, the Boeing 737-800, the
Airbus A320-200 and the Cessna 172S.

## Layout

- `Aircraft/kit.py`: Blender helpers (lofts, revolves, airfoils, PBR materials, a bone per moving part, FBX/GLB export)
- `Aircraft/render.py`: orthographic and close-up preview renders for checking a model against drawings
- `Aircraft/B777_300ER/build.py`: the 777-300ER, all numbers in one parameter block, and likewise
  `Aircraft/B737_800`, `Aircraft/A320_200` and `Aircraft/C172S`
- `docs/777-300ER-geometry.md`: the published dimensions the model uses, with sources
- `FDM/`: JSBSim aircraft and engine files (the 777 flight model is adapted from JSBSim's 787-8), all treated as GPL as `FDM/README.md` explains
- `ThirdParty/jsbsim/`: JSBSim source, built as a native library for its Unreal plugin
- `Game/`: the Unreal 5.8 project (`FlightSim.uproject`) with the JSBSim plugin in `Game/Plugins` and the aircraft pawn in `Game/Source/FlightSim`
- `tools/stage_jsbsim.sh`: copies JSBSim's headers, library and our `FDM/` files into the plugin
- `tools/install_cesium.sh`: downloads, checks and unpacks Cesium for Unreal into `Game/Plugins`, with the Xcode 27 fix and the faster water tangents
- `Game/Data/`: the airport list with runways and radio frequencies (`runways.json`, from `tools/make_runways.py`) and the EGM96 geoid table (`egm96_30min.bin`, from `tools/make_geoid.py`)

## Building the 777 model

```bash
blender -b --factory-startup -P Aircraft/B777_300ER/build.py
blender -b Aircraft/B777_300ER/out/B777_300ER.blend -P Aircraft/render.py -- Aircraft/B777_300ER/renders
```

The first writes `Aircraft/B777_300ER/out/B777_300ER.fbx` (skeletal mesh for Unreal), a `.glb`, the
`.blend` and the fuselage textures. The second renders side, top and front orthographic views and
close-ups into `renders/`.

The model carries three animation clips, exported in both the FBX and the GLB. Each runs from frame 0
to 100 with linear keys and is keyed by position rather than time, so the game scrubs it from the
sim's state instead of playing it.

- `Flaps`: frame = flap angle / 30 × 100. The inboard and outboard flaps run aft on their tracks and
  turn down to 30°, the flaperons droop to 20° and the Krueger swings out. The slats seal against the
  leading edge by flaps 5 and open a gap for flaps 25 and 30.
- `Spoilers`: frame = speedbrake lever × 100. All 14 panels go up to 60°.
- `Gear`: frame = gear travel × 100, from 0 (down and locked) to 100 (up and locked). The doors open,
  the mains swing inboard and the nose gear swings forward, then the doors close.

```bash
blender -b Aircraft/B777_300ER/out/B777_300ER.blend -P Aircraft/anim_preview.py -- Aircraft/B777_300ER/renders/anim [video]
```

renders stills of each clip, plus numbered frames for a video when `video` is given.

Five more clips drive the flight controls and engines. `AileronL`, `AileronR`, `Elevator` and
`Rudder` run from -30° at frame 0 to +30° at frame 100, with the trailing edge down (or to the right,
for the rudder) positive. `Fans` turns both fans through one revolution, and the game loops it with N1.

Frame used in the build scripts: x aft from the nose tip, y right, z up from the ground at a typical
static weight, metres. Each moving part rides on its own bone, with the bone head on the hinge and
the bone along the hinge axis.

## Building JSBSim for Unreal

```bash
cd ThirdParty/jsbsim && mkdir -p build && cd build
cmake -DBUILD_SHARED_LIBS=ON -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0 -DBUILD_PYTHON_MODULE=OFF -DBUILD_DOCS=OFF ..
make -j12 libJSBSim
```

Then stage it into the game project and build the editor:

```bash
tools/stage_jsbsim.sh
"/Users/Shared/Epic Games/UE_5.8/Engine/Build/BatchFiles/Mac/Build.sh" FlightSimEditor Mac Development -Project="$PWD/Game/FlightSim.uproject"
```

The plugin in `Game/Plugins/JSBSimFlightDynamicsModel` is JSBSim's own, with five unreachable
`break` statements removed so it compiles with Xcode 27's warnings-as-errors, and the crash check
changed as described under Flying the 777. It also runs JSBSim's initial conditions once before
it places the aircraft. Until then JSBSim puts the centre of gravity at the structural origin, so
the aircraft used to jump forward by that distance (15.5 m in the 737) on its first step.

## Importing an aircraft into Unreal

```bash
"/Users/Shared/Epic Games/UE_5.8/Engine/Binaries/Mac/UnrealEditor-Cmd" "$PWD/Game/FlightSim.uproject" -run=pythonscript \
  -script="$PWD/Game/Scripts/import_aircraft.py $PWD/Aircraft/B777_300ER/out/B777_300ER.fbx /Game/Aircraft/B777_300ER" -unattended -NullRHI
```

This brings in the skeletal mesh, skeleton, materials, the fuselage texture and the eight clips (as
`AS_Flaps`, `AS_Gear`, `AS_Elevator` and so on). It empties the folder first, because importing over
existing assets skips clips Unreal hasn't seen before. The mesh lands in centimetres with the nose at
the origin and the aircraft facing +X. The imported assets are not in git, so run this after a fresh
clone. Unreal renames the bones with a trailing `1` (`MainGear_R1`), which the game doesn't mind.

## Flying the 777

`AAircraftPawn` (`Game/Source/FlightSim/AircraftPawn.*`) carries the mesh, JSBSim's movement component
running `FDM/aircraft/777-300ER`, a chase camera and a nose camera. `AFlightSimGameMode` puts the
player in the first aircraft placed in the level. Each frame the pawn reads JSBSim's surface angles,
flap angle, speedbrake and gear positions and N1, and scrubs the matching clips. At startup it samples
every clip and keeps only the bones that clip moves, so all eight pose the mesh at once.

| Control | Keys | Gamepad |
| --- | --- | --- |
| Pitch | W / S or up / down arrows | left stick |
| Roll | A / D or left / right arrows | left stick |
| Rudder and nosewheel | Q / E | shoulder buttons |
| Thrust reversers (on the ground, at idle) | T, then R / F for reverse thrust | |
| Throttle | R / F or Page Up / Page Down | triggers |
| Flaps (0, 1, 5, 15, 20, 25, 30) | `]` / `[` or F7 / F6 | |
| Gear | G (stays down while on the ground) | |
| Speedbrake | `/` | |
| Brakes, parking brake | B (hold), P | |
| Autobrake setting (OFF, 1 to 4, MAX) | Y | |
| Centre the pitch and roll controls | 5 | |
| Pushback tug on / off (Q / E steer it) | U | |
| Landing lights on / off | L | |
| Chase, flight deck and tower cameras | V | |
| Autopilot on / off (holds the present heading, altitude and speed) | Z | |
| Approach to the runway ahead (localizer, glideslope, autoland) | X | |
| LNAV on / off (flies the `-Route=` waypoints) | N | |
| VNAV on / off (climbs and descends along the route) | J | |
| Moving map on / off, map range (auto, 1 km, 3 km, 15 nm, 40 nm) | M, O | |
| Taxi route to the departure runway (to a gate after landing), or clear it | K | |
| Pause, simulation rate (1x, 2x, 4x, 10x, 100x) | Space, Tab | |
| Play the ATIS | I | |
| Call ATC with the next request (pushback, taxi, departure, approach, landing, gate) | C | |
| List of keys on screen (`-Help` shows it from the start) | H | |
| Back to the start menu | F10 | |
| Autopilot heading, altitude, speed (hold to change) | `,` / `.`, `-` / `=`, `;` / `'` | |
| Look around, zoom | mouse with the right button held, mouse wheel | right stick |

The pitch and roll keys move the controls while they're held, and the controls stay where they
are let go, like a yoke that holds its position. Full travel takes about 2 s on the elevator and
1.3 s on the ailerons, so a tap is a small correction. 5 centres them. The rudder and nosewheel
work like pedals instead, and spring back to the centre when Q or E is let go. A magenta dot in a small box between the N1 gauges shows where the elevator and ailerons
sit, with a bar under it for the rudder. A gamepad's sticks still set the controls directly and
spring back as the stick does.

Landings stop the way a 777's do. The autobrake (Y cycles OFF, 1, 2, 3, 4 and MAX, default 3)
and the ground spoilers act once the main gear has been down 0.3 s with the thrust levers at
idle. The autobrake holds 4, 5, 6 or 7.5 ft/s² of deceleration (MAX brakes fully), stays on to
a stop and holds the aircraft there. Pressing B or pushing the thrust levers forward takes it
off. The spoilers stow below 20 kt, and the speedbrake row on the engine panel shows ARMED in
flight. `-FlightTestHandLand` checks this. The autopilot lets go at touchdown, and with only
autobrake 3 and the spoilers the aircraft stops 1,875 m after touching down at 157 kt.

The 777's gear drag was raised from a drag coefficient of 0.0035 to 0.020, which is about what a
widebody's gear gives. `-FlightTestAutopilot -FlightTestDecel` measures deceleration. It levels
at 5,000 ft and 250 kt, then pulls the thrust to idle with the autopilot holding the altitude.
Clean, the aircraft loses about 1 kt a second, which is close to the real 777. The speedbrake
(`-DecelSpeedbrake`) makes that about 2.3 kt a second, and gear down with flaps 5 (`-DecelGear
-DecelFlaps=2`) about 1.5. A 777 doesn't slow down while descending, so plan the descent to be
at about 250 kt by 10,000 ft and near 160 kt on final.

`AFlightSimHUD` draws a primary flight display in the lower left (attitude with pitch ladder and
bank scale, speed and altitude tapes, vertical speed and heading) and an engine and configuration
panel in the lower right (N1, thrust levers, flaps, gear, speedbrake, autobrake, parking brake). Above the
attitude window a mode line shows what the autopilot is doing, with active modes in green, armed
ones in white and targets in magenta. When a runway is selected and still ahead, magenta diamonds
on the window's bottom and right edges show where the localizer and glideslope beams are. Two
dots is full scale, 2.5 degrees for the localizer and 0.7 for the glideslope.

The autopilot flies the elevator, ailerons and rudder, and its autothrottle flies the thrust
levers. Z engages both, holding the heading, altitude (to 100 ft) and speed of that moment. The
heading mode banks up to 25 degrees. Altitude hold climbs or descends at up to about 2,000 fpm by
asking for a vertical speed and holding it with pitch. Moving the stick disconnects the
autopilot, and the thrust keys disconnect the autothrottle. X looks for the runway end that best
lines up ahead among the airports built nearby, within 40 km and 60 degrees of the heading, and
arms the approach to it. The localizer is flown at once, by banking towards a rate of closing on
the centreline, which makes an intercept of up to about 20 degrees. The glideslope is captured
when the aircraft is between 10 m below and 30 m above it with the localizer nearly centred, so
the normal way in is level and below it, as in a real ILS approach. From there it is autoland. The
autopilot flares at 15 m, keeping the pitch under 7.5 degrees, and cuts the thrust at 6 m. On the
ground it raises the speedbrake, lowers the nose, brakes and steers the centreline, and it hands
back at 30 kt.

![Intercepting the localizer for 28L, glideslope armed](screens/ils_intercept_hud.png) The reversers turn each
engine's thrust 2 rad, which gives 42% of forward thrust backwards.

The FDM's structural frame is offset to our mesh in the pawn (`StructuralFrameOrigin`), and its
gear contact points and engines are moved to our model's wheelbase, track and engine positions.
Weights and thrust already match the 777-300ER: 370,000 lb empty, 145.5 t of fuel capacity and
115,300 lbf per GE90-115B.

JSBSim's plugin places the aircraft through Epic's GeoReferencingSystem, so the KSFO level has one
with the same origin as the Cesium georeference. `make_ksfo_level.py` checks that both map Unreal
points to the same ECEF position. At play the game mode moves both origins to the chosen runway.
JSBSim's altitude is height above the WGS84 ellipsoid, so the readout subtracts the EGM96 geoid
height under the aircraft (-32 m at San Francisco, -17 m at Denver). The plugin
counted any negative altitude as a crash, which ended every flight at SFO on the first frame, so
`JSBSimMovementComponent.cpp` now checks only height above ground.

JSBSim finds the ground with a line trace from 15 m above the aircraft. Generated runways have
collision on their own object channel (`Runway`, in `DefaultEngine.ini`), and the plugin's trace now
tries that channel before anything else. Without that, terrain still streaming in at a coarse level
of detail can bulge a few metres above the pavement, and the first hit lifted the ground under the
wheels by 9 m, which the crash check took for a crash.

A headless check flies a scripted take-off from 28L and logs the state once a second:

```bash
"/Users/Shared/Epic Games/UE_5.8/Engine/Binaries/Mac/UnrealEditor-Cmd" "$PWD/Game/FlightSim.uproject" /Game/Maps/KSFO \
  -game -NullRHI -unattended -nosound -FlightTest -FlightTestSeconds=100 -benchmark -fps=60
grep "TEST t\|BONES" ~/Library/Logs/FlightSim/FlightSim.log
```

It holds the brakes off, sets flaps 5 and full thrust, keeps the runway heading with the rudder,
rotates at 155 kt, raises the gear once climbing, then puts in right aileron and right rudder near
the end to check their directions. Add `-FlightTestShots` (without `-NullRHI`) for a screenshot every
6 s, `-RunwayShot` to take those from a still camera over the threshold markings,
`-Airport=KDEN -Runway=34L` to start somewhere else, or `-FlightTestRTO` for a rejected take-off from 120 kt with full brakes, speedbrake and
reversers, which logs the stopping distance (about 1,140 m from brake release).

For looking at the airport, `-FlightTestParked` keeps the aircraft still with the parking brake on,
and `-NoHud` hides the HUD. `-ChaseYaw=`, `-ChasePitch=` and `-ChaseDist=` (degrees and metres) move
the chase camera round the aircraft. `-ShotCam=east,north,up,heading,pitch` (several with semicolons between them take turns, a picture each) holds the camera still
at that many metres from where the aircraft started, looking along that heading and pitch.

`-FlightTestAutopilot` checks the modes after a take-off. From 1,000 ft the autopilot climbs to
5,000 ft at 230 kt while turning 90 degrees right, then turns back through 180. It levels within a
few feet of 5,000 and holds 230 kt.

`-Route=` gives the autopilot a flight plan, with waypoints joined by `+`. Each one is an airport's
four-letter ICAO code (its reference point), a navaid's ident such as `SFO` or `PYE`, or `lat,lon`,
and any of them can end in `@feet` to set the autopilot's altitude once that leg is active, for
example
`-Route=37.70,-122.60@6000+37.85,-122.55+37.78,-122.30@4000+KOAK`. N turns LNAV on (engaging the
autopilot if it was off) and the aircraft flies great-circle legs from waypoint to waypoint. It
steers by L1 guidance, aiming at the point on the leg about two turn radii ahead and correcting the
heading for wind drift, and starts each turn early enough to roll out on the next leg. The mode line
shows LNAV with the next waypoint and its distance. A magenta line under the map gives the next
waypoint with its distance and time at the present ground speed, then the last waypoint with the
distance and time left on the whole route. After the last waypoint it holds the heading it
has, and X still arms the approach. With `-FlightTestAutopilot` and a route, the test flies the route
after take-off and logs the cross-track error every second. On the route above it holds the first
leg within 15 m and rolls out of the 81 and 94 degree turns within 36 m and 12 m of the new legs.
The early turn stops growing at 120 degrees of turn and 8 km, so a near reversal swings wide instead
of cutting the corner by miles.

The navaids are OurAirports' 11,008 VORs, VORTACs, TACANs, DMEs and NDBs (public domain), in
`Game/Data/navaids.tsv`, made by `Game/Scripts/make_navaids.py` from their `navaids.csv`. Idents
repeat around the world, so each route ident takes the navaid nearest the waypoint before it,
starting from the departure airport. At the 15 and 40 nm map ranges the map shows VORs as hexagons
and NDBs as dotted circles, with their idents.

J turns VNAV on (and LNAV with it). VNAV sets the autopilot's altitude from the route. It climbs to
the cruise altitude, which is `-Cruise=` (feet or `FL350`), else the highest altitude in the route,
else the one the autopilot holds. A climb to the active waypoint's altitude levels off there. On
the way down each later altitude is an "at or below" limit, with a 3 degree path (318 ft per nm)
back from it, and a destination airport without one counts as 1,500 ft above its field. VNAV flies
the lowest of these, aiming 10 s ahead so the altitude hold doesn't lag the path. The mode line
shows VNAV with the target, and the map marks the top of descent (T/D) in green, with its distance
on the route line. With `-Vnav` the autopilot test turns VNAV on with LNAV. On
`-Route=SAU@8000+PYE+OAK@4000+KOAK -Cruise=12000` it levels at 12,000 ft after Point Reyes, starts
down 33 nm before Oakland and follows the path within about 30 ft, levelling at 1,510 ft over
the field. The log gets a `VNAV` line every 20 s.

![VNAV at 12,000 ft, with the top of descent on the map](screens/vnav_top_of_descent.png)

**Constraints, holds and direct-to.** A waypoint can carry more than an altitude. `@6000A` means
at or above, which VNAV treats as a floor with no path down to it. `@6000B` means at or below, so a
climb levels under it until the waypoint is passed. `/250` limits the speed until the waypoint, and
VNAV also keeps to 250 kt below 10,000 ft. The autothrottle never goes under the minimum
manoeuvring speed for the weight and flaps, so a clean, heavy 777 can't fly a 210 kt limit. `/H`
holds at the waypoint, in a standard right-hand pattern with one-minute legs (1.5 minutes above
14,000 ft). The ND draws the racetrack, and the Navigation panel's Hold button starts or ends a
hold at the active waypoint. On `-Aircraft=737 -Route=OSI@6000B/210/H+SAU -Vnav` the autopilot test
climbs at 210 kt, levels at 6,000 ft and enters the hold over Woodside.

The Navigation panel's legs list shows each constraint. Its Direct field flies straight to a
waypoint, either one already on the route (the legs before it are dropped) or any navaid or
airport, which is put in ahead. `-DirectTo=OSI -DirectToAt=110` does this in a test. The Arrival
runway field moves a planned flight to another runway at the destination, and approach control
vectors to that runway from then on.

**RNAV approaches.** The game has no approach procedure data. A runway at least 1,800 m long and
paved, at an airport with a tower frequency, is taken to have an ILS. Every other runway gets an
RNAV (GPS) approach with the same 3 degree path, which the PFD shows as LNAV and VNAV PTH instead of
LOC and G/S. ATC clears "RNAV runway 13", and the minimums go from 200 to 250 ft, the usual
LNAV/VNAV decision altitude.

**Vertical situation display.** The Options panel turns on a side view along the track under
the ND's map in MAP mode (`-Vsd` at the start). It shows the ground ahead (amber within 500 ft of
the aircraft's height), the flight path, the selected altitude dashed in magenta, the route's
altitude constraints with bars for at-or-above and at-or-below, and the 3 degree final path.

**G1000 flight plan.** The Cessna's MFD has FPL, D->, CLR and ENT keys on its right bezel with the
FMS knob under them. FPL shows the active flight plan (waypoint, desired track, distance and
altitude, the active leg in magenta), the FMS knob moves the cursor, and D-> or ENT flies direct
to the waypoint under it.

Headings are magnetic. The game works out the magnetic variation where the aircraft is from NOAA's
World Magnetic Model (`Game/Data/WMM2025.COF`, public domain) every 2 s, so at SFO the tape reads
285 on a true heading of 298. The PFD, ND, MCP windows, ATC vectors and the winds in tower calls and
ATIS all use magnetic headings. With HDG REF on the 777's ground proximity panel set to TRUE, the
PFD and ND show true headings instead.

### The overhead view

On the airliners, V now stops at an overhead view between the flight deck and the cabin windows.
It puts the flight deck camera on the centreline between the seats, a little below eye height,
looking nearly straight up with a wide lens. The whole overhead panel fits on screen, with the
windshield end at the bottom so the labels read the right way up. Clicks and the scroll wheel
work the switches as they do from the seat, and the mouse look still turns the view.
`-OverheadView` starts there.

![The 777 overhead panel from the overhead view](screens/overhead_view.png)

### Planned flights (the Flight panel)

The Flight button, under ATC in the left-hand bar, plans and flies a whole trip between two
airports. You type the departure and arrival codes and, if you want one, a cruise level. Leave the
cruise blank and the planner picks one from the distance, using odd thousands going east and even
going west, up to FL390. `-Flight=KSFO-KLAX` (with `-Cruise=` if wanted) does the same from the
command line. The plan is built in `FlightPlan.cpp` from the data the game already has, which is
OurAirports for runways and the navaid list for VORs.

- The departure goes straight out from the runway you're on (or the longest one facing the
  destination) to a fix 6 NM past its far end, climbing to 4,000 ft above the field.
- En route it uses the VOR nearest the great circle roughly every 100 NM.
- The arrival fix is the VOR nearest a point 35 NM short of the destination, crossed at up to
  9,000 ft above the field. After it, approach control takes over and vectors you onto the ILS.

Real SIDs, STARs and approach charts are licensed procedure data the game doesn't have, so the
straight-out departure and the vectors stand in for them.

Once you line up on a runway at the departure airport and stop, the tower clears you and the
take-off starts after 3 seconds. The rotation speed grows with the square root of the weight over
the landing weight (about 172 kt for a 310 t 777), and the elevator loop has an integral term,
since a proportional loop alone left a heavy 777 on the runway to 215 kt. Airborne, it holds
VR + 25 kt with pitch to 1,000 ft, then lets the speed build and brings the flaps in a step at a
time, each 25 kt before its limit. At 1,500 ft the autopilot takes over with LNAV and VNAV. Moving the
yoke during the roll hands the controls back, and so does the Hand back button. Started in the
air, the flight engages the autopilot straight away.

Approach control's vectors are spoken and written on the radio like the other ATC calls, with
read-backs. A downwind leg comes first if you arrive from the far side, then a base leg to 3 NM
from the 12 NM gate. After that comes a 30 degree intercept with "maintain 3,000 until
established, cleared ILS approach". The autopilot flies each heading and slows to 220 and then 180
kt, setting flaps 1, 5 and 20 on the way, each only once the speed is 5 kt inside its limit (they
used to go out together and set off FLAP OVERSPEED). Each type has its own flap placards
(`FlapLimitsKts` in `AircraftTypes.cpp`), which the HUD's FLAP OVERSPEED warning uses as well.
They had been the 777's, looked up by flap angle, for every type. On the glideslope it lowers the gear and sets landing
flaps, and the autoland lands the aircraft. On the jets it deploys the reversers at touchdown
with the levers at 70% in reverse and stows them at 60 kt, then brakes to 30 kt and hands back. With the autopilot off, the calls still come and you
fly the headings yourself.

The yaw damper used to damp all yaw, including the yaw a coordinated turn needs, so a 23 degree
bank turned the aircraft at only 1.3 degrees a second. It now damps only the yaw beyond that (except
on the approach, where the bank holds a wing low rather than turning). The flight tests also stopped
holding the runway heading with the rudder once the autopilot is on, which had fought every turn.

The HUD has a heading-up moving map in the upper right, which M hides and shows. On the ground and
below 300 ft it covers 1 km around the aircraft, with OpenStreetMap's taxiways drawn to scale in
yellow and labelled with their names, apron and building outlines, the stands with their refs and
the runways with their numbers. In the air it covers 15 nm with the runways, airport codes and the
route in magenta, the active leg brighter than the rest. O steps the range through automatic, 1 km,
3 km, 15 nm and 40 nm (`-MapRange=0` to `4` sets it from the start), and the airport detail shows at
1 and 3 km.

A gate start also plans a taxi route to the departure runway. The taxiway centrelines from
OpenStreetMap become a graph where ways that share a node join, and a shortest-path search runs
from the node nearest the stand to the node nearest the runway's end. The map draws the route in
green with the taxiways to follow along the bottom, such as "TAXI 28L VIA Y A G L F" (2.8 km from
B12 at SFO). K plans a new route from wherever the aircraft is, and pressing it again clears it.
After a landing K plans the route to a gate at the nearest airport instead. It picks a free stand at
random from those the aircraft fits, never the one the flight started from, and keeps to it for the
rest of the flight so the map, the tower and the AI traffic agree. `-TaxiToGate` makes K do this before landing
too, and with `-FlightTest` it plans one a second in. From 28L at SFO one run gave "TAXI GATE C3 VIA F
L W A 5B".

Routes vary from flight to flight. Each taxiway gets a random extra cost of up to 60%, so the search
may take a parallel one, and the result is dropped for the shortest route if it comes out more than a
third longer. `-VaryTaxi=N` repeats one choice of route and gate. Scripted tests (`-FlightTest`) keep
the shortest route and the start gate unless they pass it.

Space pauses the aircraft and Tab steps the simulation rate through 1x, 2x, 4x, 10x and 100x
(`-SimRate=` sets it from the start, anywhere from 0.25x to 100x). Both work through the pawn's time
dilation, so JSBSim takes more or fewer of its 120 Hz steps per frame and the camera can still look
around while paused. The HUD shows PAUSED or the rate at the top. At 4x the route above flies the
same way, within 36 m of each leg after the turns.

Above 4x one frame covers too much flight for the autopilot to correct in one go (at 100x about
1.4 s, and the aircraft porpoised into the ground in the first try). So the pawn steps JSBSim itself
(`UJSBSimMovementComponent::bManualStep` and `Advance`) in slices of at most 0.1 s of flight, each
followed by the wind, autopilot and control updates, and only the view, sound and lights update
once a frame. A heavy 777 at 100x holds 5,000 ft within 20 ft. `-FastAfterAp=N` switches a test to
N times once the autopilot engages.

The managed flight climbs at 310 kt above 10,000 ft until that reaches the type's cruise Mach
(0.84 for the 777, 0.785 for the 737, 0.78 for the A320), then holds the Mach. At FL350 that is
about 288 kt indicated and 485 kt true for the 777. It used to hold 260 kt indicated, about Mach 0.77.

Cockpit clicks in flight used to land behind the cursor, because the mouse was deprojected through
the view of the last frame, drawn from where the aircraft was a frame earlier (a metre or more at
speed). The ray is now carried from that camera to the cockpit camera as it is now. A click test on
the overhead XFEED FWD switch at 220 kt hits it (0.0 cm off) and missed by about a metre before,
pulling the beacon circuit breaker instead. `-CockpitPokeAt=` sets when that test clicks, and
`-NoRayFix` turns the correction off for comparison.

Above 4x the sim drops back to 1x by itself when something needs the pilot, and says why under the
rate: a cockpit warning, the autopilot letting go, the altitude running away from the selected one
(500 ft off and moving away faster than 500 fpm), a descent below 2,500 ft with the flaps up off an
approach, an engine stopping, or FUEL LOW or FUEL IMBALANCE in flight. At 100x a minute of trouble
passes in under a second, which is too fast to catch. Every flight also logs a `State:` line every
10 minutes of game time (altitude, speeds, N1, each tank, fuel flow, weight, autopilot modes and AC
power), and a line when the systems drop the autopilot, so a long flight leaves a record. Two
JFK to Delhi runs at 100x (6,347 nm, about 13 hours of game time) held FL350 and landed on 11R.

Cockpit warnings show in a flashing red box at the top of the screen, the most urgent first. They
are PULL UP, STALL (JSBSim's stall warning), SINK RATE, TOO LOW GEAR, FLAP OVERSPEED, OVERSPEED and
BANK ANGLE, then DON'T SINK (losing height after take-off), TOO LOW FLAPS (gear down below 245 ft
with less than flaps 20) and an amber GLIDESLOPE caution when more than 1.3 dots low on an ILS
below 1,000 ft. A stick shaker rattles with the stall warning, an overspeed clacker clicks above
the limit speed, and MINIMUMS is called at the decision height. The sink rate envelope is roughly GPWS mode 1, from 1,500 fpm at 50 ft to 5,000 fpm at
2,450 ft, with pull up 30% beyond it. Flap limits run from 255 kt at flaps 1 to 170 kt at flaps 30,
and the clean limit is 330 kt. On the way down the radio altitude is called at 2,500, 1,000, 500,
100, 50, 40, 30, 20 and 10 ft, and an autoland calls "retard" at 25 ft as the autothrottle closes. On a Mac the callouts and warnings are also spoken through the
system's text to speech (`/usr/bin/say`), except in unattended runs or with `-nosound`. Normal ILS
landings, with or without a 20 kt crosswind, get every callout and no warnings, while the
`-FlightTestAutopilot` climb gets a real FLAP OVERSPEED because it climbs at 267 kt before raising
flaps 5.

![FLAP OVERSPEED during the autopilot test's climb](screens/flap_overspeed_warning.png)

Air traffic control talks to "FLIGHTSIM 123" in a box along the bottom of the screen. On a Mac it
speaks too, with the controllers in the Samantha voice and the pilot in Eddy's, reading runways,
winds and headings digit by digit and taxiways in the phonetic alphabet. Transmissions queue, so
the AI traffic and you never talk over each other.

The radio is two-way. C makes the request that fits the moment, shown under the box as "C: ready to
taxi" and so on. The controller answers and the pilot reads the clearance back.

- At a `-Gate=` stand, "request pushback" gets "pushback approved, expect runway 28L". Starting the
  tug with U without asking still gets it approved.
- Away from the runway, "ready to taxi" gets the taxi route ("runway 28L, taxi via Y A G L F, hold
  short of runway 28L"), and the route appears on the map.
- Near the departure runway, "ready for departure" gets the take-off clearance with the wind, and
  the stop bars within 250 m switch off. They light again once you're airborne. If an AI aircraft
  is landing on that runway, tower tells you to hold short and clears you once it has gone by.
- Passing 1,500 ft, tower hands you to departure, and "check in" gets "radar contact, climb and
  maintain" the autopilot's altitude (or 5,000 ft).
- In the air with a runway ahead, "request the ILS" gets the approach clearance (arming X without
  asking gets it too). Established on the localizer, approach hands you to tower, and "call tower"
  gets the landing clearance.
- After landing, below 40 kt, tower asks you to turn off, and "request taxi to the gate" plans the
  route to a free gate and reads it out.

Each station is heard within 50 NM of its airport (ground, tower, ATIS and the AI traffic's calls),
or 100 NM for approach and departure. On auto-tune the radio moves to departure at the hand-off, so
JFK tower's traffic no longer follows you up the coast.

The stations use their real frequencies from OurAirports (7,171 airports have them), and the
hand-offs read them out ("contact tower 119.1"). The radio and VHF L on the 777's radio panel
follow each other. Each hand-off or station picked in the ATC panel sets VHF L to that station, and
a frequency dialled on VHF L (TUNE, then TRANSFER) tunes the nearest station in range that uses it.
At SFO, swapping in 121.9 tunes Concord ground. A frequency no station in range uses shows as "no
station in range", and nothing is heard. With auto-tune off in the ATC panel, your calls go out
on whatever VHF L is set to. If that isn't the station's frequency, nobody answers and the radio
says which frequency the station is on, and a controller calling you is only heard on their own
frequency. With auto-tune on, each call sets VHF L to the station first. VOL VHF L on the radio
panel sets how loud the radio is. Where an untowered field lists no tower or ground, its
CTAF stands in. On a planned flight, the ILS request waits
for the arrival, and it needs the runway within 50 NM anyway. **Mute ATC** in the ATC panel
silences the radio but keeps the messages on screen.

Tower also calls out moving onto the departure runway without a take-off clearance ("stop... hold
position") and landing without a landing clearance. The flight tests press C every 6 s, so they
work through the whole exchange (`-NoRadioCalls` stops that). The `ATC` lines in the log record
every transmission.

![The taxi clearance and read-back at B12](screens/atc_taxi_readback.png)

I plays the ATIS of the nearest airport within 40 km (`-Atis` plays it at the start). It is built
from the sim's own weather: the wind from `-Wind=` and `-Gust=`, visibility from `-Visibility=` (10
statute miles without it), the cloud layer from `-Clouds=` and the departure runway in use. The
information letter changes every hour. The altimeter is always 29.92 because the sim has no pressure
model yet. For example, "San Francisco information Bravo, 0120Z. Wind 250 at 12, visibility 5,
ceiling broken 1500, altimeter 2992. Landing and departing runway 28L."

![Approach and tower on a 3 nm final](screens/atc_cleared_to_land.png)

The controllers also do the following:

- **Clearance and squawk.** The first call to ground brings the departure clearance with a squawk
  code. The 777's XPDR CODE knob or the Radio panel's Squawk field sets it. Departure checks the
  code on check-in and calls "reset transponder, squawk 4521" if it is wrong, or that it isn't
  receiving the transponder if the mode is STBY.
- **ATIS letter.** After the ATIS has been played, the first calls end "with information Kilo". If
  the player hasn't heard the current one (the letter moves on every hour), ground gives the
  current letter and the altimeter.
- **Missed calls.** A call to the player made while VHF L is on another frequency is said again,
  starting "how do you read? I say again", once the radio is back on that station.
- **Go-arounds.** If the AI traffic is still on the runway or on short final ahead when the
  player is between 900 and 150 ft, tower sends the aircraft round: runway heading, 3,000 ft. With
  the autopilot on, or on a planned flight, it flies the go-around, and approach vectors the
  aircraft round again.
- **Speed.** Inside 14 nm, an airliner over 200 kt is told to slow to 180 until a 5 mile final,
  and gets a reminder if it is still fast a minute later.
- **Giving way.** While taxiing, ground has the player hold for AI traffic crossing ahead within
  220 m, then calls "continue taxi" once it has passed.
- **Requests.** The Radio panel can request another runway (approach approves it and the ILS or RNAV
  approach moves there) or a visual approach. A visual is granted within 25 nm when the visibility
  is 8 km or more and there is no ceiling below 3,000 ft.

**TCAS.** TCAS watches the AI traffic and the cruise traffic. A traffic advisory ("TRAFFIC,
TRAFFIC", amber on the ND) comes when an aircraft is under 40 s from its closest point and will
pass within 850 ft vertically. A resolution advisory ("CLIMB, CLIMB" or "DESCEND, DESCEND", red on
the ND, with the vertical speed to fly in green at the top of the PFD) comes at under 25 s and 600
ft. The advisory climbs if the intruder will pass below and descends if it will pass above, and it
keeps that sense until clear of conflict. Below 1,000 ft above the ground, or with the transponder
at TA ONLY, there are traffic advisories only. With the autopilot on, it flies the advisory at
1,500 fpm (the TCAS mode that newer airliners have) and then returns to the selected altitude.
The light aircraft have no TCAS.

**Cruise traffic.** Above 10,000 ft an airliner appears every two or three minutes 25 to 40 nm
ahead. It flies the other way 1,000 or 2,000 ft above or below and is gone once 60 nm off, so TCAS and
the ND have traffic away from the airports. `-NoCruiseTraffic` turns it off. `-TcasTest` sends one
head on 7 nm ahead once the aircraft is 3,000 ft above the ground, aimed at where the aircraft will
be, which gives a TA, a CLIMB RA and "clear of conflict" on the hand-flown take-off test.
Cruise traffic above 26,000 ft leaves contrails behind its two engines. They are stretched white
puffs laid every half second, which form a little behind the engines, then spread from 2 m to
60 m across and fade over 45 s, about 5 nm of trail at cruise speed. They use the material from
`Game/Scripts/make_contrail_material.py`. `-ContrailFt=` sets the height they start at, and with
`-ContrailFt=0 -TcasTest` the test aircraft lays 1.9 km of trail in its first 15 s.

Every touchdown shows its landing rate at the top for 15 s, which is the sink rate in the last
frame before the main gear touched. It is green below 360 fpm, amber below 600 and red above, with
the speed and, on a runway, how far past the threshold and off the centreline the aircraft landed.
At 600 fpm or more it reads HARD LANDING, the rate at which airliner makers call for an
inspection. A main wheel on the ground with the pitch past the type's tail strike angle (about
8.5 degrees for the 777-300ER, 11 for the 737-800, 11.5 for the A320 and 14 for the Cessna) shows
TAIL STRIKE for 10 s. Each take-off, landing, hard landing and tail strike is also added to `Game/Saved/FlightLog.csv` with the time, runway,
position, sink rate and speed. Measured this way the autoland touched down at about 480 fpm, which
led to the softer flare described above. The flight test's TOUCHDOWN line reads the sink rate one
frame after contact, when the gear has already slowed it, so it shows less than the readout.

![The landing rate after an autoland on 28L](screens/touchdown_rate.png)

## Session: recorder, replay, score, debrief, logbook, saving, training

The Session panel (the last button on the left) gathers what happens around a flight.

- **Recorder.** Every flight is recorded twice a second: position, height, attitude, speeds,
  gear, flaps and thrust. The recording goes to `Game/Saved/Flights/Last.fsrec`, with a dated
  copy, after the landing and again when the flight ends. It is plain CSV whose first line holds
  the setup flags.
- **Replay.** "Replay last flight" restarts with the recording's setup and flies it back. The
  flight model is stopped, and the aircraft, the instruments and the gear and flaps follow the
  file. The sim rate keys speed it up, pause holds it, and -30 s and +30 s move through it. From
  the command line `-FlightReplay=path` does the same.
- **Landing score.** Each landing is scored out of 100. The sink rate is worth 40 points (full
  marks to 150 fpm, none at 700). Where it touched down is worth 30 (150 to 550 m past the
  threshold is ideal). The centreline is worth 20, and the speed against the type's approach
  speed is worth 10 (3 kt slow to 8 kt fast is ideal). A landing off the runway scores 0. The
  grades are A from 90, B from 80, C from 65 and D from 50.
- **Debrief.** Once the aircraft has landed and slowed below 30 kt, the panel shows the flight
  time and airborne time, the fuel used, the load factor range and steepest bank. It also lists
  the alerts that sounded, with counts, and the touchdown, score and notes. The same lines go
  to the log as `Debrief:` lines.
- **Logbook.** Each landed flight adds a row to `Game/Saved/Logbook.csv` with the date,
  aircraft, from, to, block and air time, fuel, landing rate, score and grade. The panel shows the
  last six and the total hours. The flight tests write to `LogbookTest.csv` instead.
- **Save and resume.** "Save flight" writes the setup, position, heading, speed, vertical speed,
  fuel, flaps, gear, thrust and autopilot targets to `Game/Saved/Flights/Saved.flight`. "Resume
  saved" restarts there, in the air or on the ground. JSBSim trims for the saved speed and
  climb or descent, and the autopilot comes back with its targets. An armed approach is not
  restored, so it has to be armed again.
- **Training.** Seven scenarios each start a set-up flight with one thing to practise:
  - an engine failure near V1 in the 737
  - an engine fire on the take-off roll in the 777, for a rejected take-off
  - a gusty crosswind landing
  - a low-visibility autoland (300 m, overcast at 200 ft)
  - a microburst on final
  - a TCAS resolution advisory in the climb
  - a night landing in the Cessna in gusty air

  Each one also adds the debrief and the score to the logbook.

In a test on a 5 nm final the 737's autoland scored 82 (B). It touched down at 366 fpm and 140 kt,
463 m past the threshold and 0.6 m right of the centreline. A replay of that flight followed the
recording to five decimal places of latitude. A flight saved at 3,200 ft on approach resumed at
the same spot and trimmed at 143 kt.

| Taxi map and route at SFO's B12 | LNAV turning onto the second leg |
| --- | --- |
| ![](screens/ksfo_taxi_map.png) | ![](screens/lnav_route.png) |

`-Approach=5` starts the aircraft 5 nm out on a 3 degree final instead (`-ApproachSpeed=`, default
160 kt), with the gear down, flaps 30, and JSBSim's trim setting pitch and thrust for the glide path.
With `-FlightTest` the autopilot's approach mode lands it, aiming at the point 305 m past the
threshold, and the test adds reversers to 60 kt and the brakes to a stop.
`-ApproachOffset=-2000` starts 2 km left of the centreline instead, 300 m below the glideslope
and turned 30 degrees towards it, which tests the intercept and the capture.
It logs `LAND` once a second and then `TOUCHDOWN` and `LANDED` lines. On 28L at SFO the main
gear touches down about 390 m past the threshold at roughly 100 fpm, 157 kt and 6 degrees of
pitch, 0.5 m off the centreline. The aircraft stops about 1,150 m later with 1,840 m of runway
left. From the offset start it rolls out on the localizer within about 70 s, captures the
glideslope 12.9 km out and touches down 0.5 m off the centreline.

| Short final over the bay | Crossing the threshold in the flare |
| --- | --- |
| ![](screens/ksfo_28L_final.png) | ![](screens/ksfo_28L_flare.png) |

`-Wind=208/20` sets a wind from 208 degrees at 20 kt, `-Gust=35` lets it gust up to 35 kt, and
`-Turbulence=light` (or `moderate` or `severe`) turns on JSBSim's MIL-spec Dryden turbulence. The
wind follows a log profile over the ground, so it is weaker near the runway than at 1,000 ft, and
the gusts wander smoothly between the steady speed and the gust speed over a few seconds. The HUD
shows the wind under the attitude display as direction and speed. In a crosswind the autopilot
flies the final crabbed into the wind, and from 30 m it yaws the nose round to the runway heading
at up to 1.5 degrees a second while the localizer loop holds a wing low against the drift. On the
ground it steers by the centreline and by how fast the aircraft is drifting across it, with an
integrator on the rudder that learns how much it takes to stop the aircraft weathervaning.

The 777's rudder used to reach only 3.6 degrees, because the command was clipped to a quarter of
its travel before it was scaled to a quarter of a radian. Full pedal now gives 27 degrees up to
about 170 kt, and a rudder ratio schedule cuts that to a third by 250 psf of dynamic pressure, as
the real aircraft's ratio changer does. On 28L with 20 kt straight across from the left the main
gear touches down 0.1 m off the centreline with 1.6 degrees of crab left, and the rollout stays
within 8 m of it. With 25 kt gusting 35 and light turbulence it lands 1.4 m off with 3.6 degrees
of crab and stays within 6.5 m. The same wind from the right lands 0.6 m off. (These numbers are
from before the flare change below.)

The flare now starts at 17 m instead of 15 and asks for a sink rate of 0.22 m/s per metre of height
with a floor of 0.6 m/s, because the landing rate readout showed the autoland touching down at
about 480 fpm. It now lands at 357 fpm in calm air, 395 fpm with 20 kt straight across and 290 fpm
with 25 gusting 35 and light turbulence, about 380 to 400 m past the threshold. The rollout wanders
a little more than before, staying within 10.9 m of the centreline in the 20 kt crosswind and 9.8 m
in the gusts.

`-Clouds=BKN015` adds one cloud layer, written as in a METAR, with FEW, SCT, BKN or OVC and the
base in hundreds of feet above the runway. Unreal's volumetric clouds draw it with the engine's
simple cloud material. Scattered and broken layers are 1,500 m deep and an overcast is 600 m.
Thicker cover lets less direct sun through and lets the cameras expose up to three stops darker,
while the sky light is captured in real time so the clouds dim the ambient light as well.
`-Visibility=800` (metres) adds height fog thick enough that a dark object fades to 2% contrast at
that distance. It thins with height and takes its light from the sky, so it is grey by day and
dark at night.

| SCT025 with 1,500 m visibility | OVC005 with 800 m visibility |
| --- | --- |
| ![](screens/ksfo_28L_fog_sct.png) | ![](screens/ksfo_28L_ovc005.png) |

`-Time=H` sets the local solar time in hours, and `-Time=now` uses the real time and date at the
departure airport, with its sun. The start menu uses now when the time box is left blank.

The clock then runs: the sun moves, dusk and dawn come, and the airport, city and street lights,
the aircraft's lights and the camera exposure follow the sun's height where the aircraft is, not at
the departure airport. It runs with the sim rate (a day passes in under 15 minutes at 100x), stops
while paused, and rolls the date over at midnight. The sun is worked out for the georeference
origin, and since it shines from the same direction in the world from anywhere, that one clock
stays right on a flight across the world. Above 1x the HUD shows the local solar time next to the
rate, and the Options panel has a button that shows the time and freezes or restarts the clock.
`-FreezeTime` starts with it frozen, as the time used to be.

`-Weather=` picks a kind of weather instead of each number: `CLEAR`, `FEW`, `SCATTERED`, `BROKEN`,
`OVERCAST`, `RAIN`, `STORM`, `SNOW`, `FOG`, or `RANDOM` for one that suits the airport's latitude and
the time of year. It fills in only the flags left out, and the filled-in flags replace it on the
command line, so a saved flight or a replay gets the same weather back (`FlightWeather.cpp`). The start
menu offers the same list and starts on "Surprise me".

Rain and snow also fall round the camera, as 1,100 thin streaks in a 26 m box that moves with it. A
streak is as long as the drop moves past in a blink, so rain falls straight at the gate and comes at
the windscreen in flight. None is drawn inside the aircraft or above the clouds. The rain eases to
about half and picks up again every six minutes. A thunderstorm adds lightning every 7 to 26 s, 2 to
9 km away, with thunder that arrives three seconds later for each kilometre. Lightning does not
strike the aircraft, and there is no icing. Broken and thinner cloud layers open and close slowly over
about ten minutes. `-LightningTest` holds each flash, for pictures.

![Lightning beyond gate B11 in a thunderstorm](screens/gate_b11_storm.jpg)

`-LiveWeather` (or Live weather on the start menu) fetches the departure airport's latest
METAR from aviationweather.gov and fills in the wind, gusts, cloud, visibility, altimeter and
temperature the command line or the menu leaves empty, so anything typed still wins. Reports are
cached in `Game/Saved/MetarCache` for 30 minutes, and a stale one up to six hours old is used if
the fetch fails. Only one cloud layer is drawn, so the sim takes the ceiling (the lowest broken or
overcast layer) or else the lowest layer. The ATIS reads the report's temperature and altimeter.
`-MetarTest` logs the parse of seven sample reports, with variable winds, miles and metres, CAVOK,
an obscured sky and gusts.

![SFO's real broken layer at 3,200 ft from its METAR](screens/ksfo_live_metar.png)

`-Gate=B12` starts at a stand instead of on the runway, with the nose on the stop mark, the
engines idling and the parking brake set. It lists the stands it knows if the ref isn't one.
U connects the pushback tug, which releases the parking brake and pushes on the nose gear
through a JSBSim external force (`external_reactions/pushback`, up to 40,000 lbf) to hold 3 kt
backwards. Q and E steer the nosewheel as the tug turns it, and pressing U again disconnects the
tug and sets the parking brake. `-FlightTestPushback` checks this from a gate. It pushes straight
back for 23 s, then with full left steering for 30 s, which turns the aircraft about 150 degrees
as its tail swings left, then straight again until the tug disconnects at 65 s. From B12 at SFO
the aircraft breaks away after about 8 s, holds 1.5 to 1.75 m/s and ends 90 m from the stand.

![Pushing back from B12 at SFO](screens/ksfo_b12_pushback.png)

The 777 carries its lights. The nav lights sit on the wingtips (red on the left, green on the
right) and white on the tail cone. The wingtip and tail strobes double-flash every 1.2 s once the
aircraft is moving faster than 30 kt or is airborne, and the red beacons on top and underneath
flash once a second, half a second apart, from the moment the engines run. At night the strobes
and beacons also light the ground and the aircraft around them, and the cabin windows glow warm
along both sides with gaps at the doors. L switches the two landing lights in the wing roots on
and off, and the approach test turns them on. All of these follow the time of day like the
airport lights, so they glow faintly by day and stand out at night.

![The 777 at B12 at 21:00 with its cabin windows lit, and a 737 on the next stand](screens/ksfo_b12_night_lights.png)

The sun now fades out as it sets. Below the horizon Unreal's sun still lit every surface turned
down towards it, such as the jet bridges and the aircraft's belly, and the night exposure turned
those into a white glare that hid the whole airport.

Clouds had the same fault and turned solid white after sunset. Their light is now followed through the
air to each part of the cloud, so they go gold, then red, then dark against the last of the sky. That
made no measurable difference to the frame time. The cameras' upper exposure limit also starts to fall
at sunset instead of 4 degrees before it, because the sky used to wash out for a few minutes. The lower
limit now stays within 3 EV of the upper one at dusk (3.7 EV on the flight deck), because the cameras
opened up for the dark ground and deck and turned the sky white. Under an overcast it doesn't, since
there is no bright sky.

JSBSim measures height with a ground trace. Where the trace hits nothing, such as over water or
terrain that hasn't streamed in yet, the plugin now asks the game for the ground height. The game
answers from the terrain server's tiles (sea level plus the geoid where it has none), so the
radio altitude stays right on a long final over San Francisco Bay.

The yaw keys (Q and E) steer the nosewheel as well as the rudder. They act like the tiller and the
pedals together, and full deflection gives the sharpest turn the tyres can hold at that speed,
about 0.08 g sideways. That allows the full 70 degrees below about 5 kt, 22 degrees at 15 kt and
the pedals' 7 degrees from 27 kt up. With full steering at every speed the nose tyre slid at 56
degrees of slip and the aircraft ploughed straight on. `-FlightTestTaxi` checks this by taxiing at
15 kt and holding full right steering from 25 s to 45 s at `-TaxiTurnKts=` (default 10). The
turn settles in about 3 s, with a radius of 15 m at 5 kt, 58 m at 13 kt and 110 m at 18 kt, and
the nose tyre slips 1 to 2 degrees. `-FlightTestHandsOff` runs the take-off with nobody on the
rudder. It holds the runway heading to within 0.1 degree up to 150 kt at both 30 and 60 fps.
An earlier build drifted a few degrees, but that was the coarse terrain under the wheels, which
the runway collision channel has since fixed.

Rendering needs Xcode's Metal toolchain (839 MB from Apple), which Xcode 27 no longer installs by
default: `xcodebuild -downloadComponent MetalToolchain`. Screenshots land in
`Game/Saved/Screenshots/MacEditor`.

## The world and airports

`FlightSimGameMode` sets the world up before anything begins play.

- **Start.** `-Airport=` takes an ICAO code (default KSFO) and `-Runway=` a runway end (default 28L,
  else the airport's longest runway). `-Runway=AUTO`, which the menu shows as Any, picks one at random
  from those long enough for the aircraft and within 60 degrees of the wind. The aircraft is lined up 70 m in from that end, and both
  georeferences move to the threshold so flying starts near Unreal's origin.
- **Terrain.** With no Cesium ion token, or with `-OpenWorld`, the ion tilesets are replaced by a
  tileset loading `http://127.0.0.1:8517/terrain/layer.json`. `OpenTerrainServer.cpp` serves Cesium
  quantized-mesh tiles (65 x 65 vertices, levels 0 to 15, with vertex normals) from inside the game.
  It builds them from AWS Terrain Tiles, Mapzen's open terrarium elevation PNGs, which it caches in
  `Game/Saved/TerrainCache`. Heights below sea level are clamped to the sea, and the geoid is added
  to give the ellipsoid heights Cesium expects. Some coastal tiles at zoom 12 and up carry blocks
  of garbage, specks thousands of metres deep beside sea-level water fringed by false ramps up to
  50 m high (Jamaica Bay beside JFK has several). Each speck is grown through the ground around it
  that isn't at sea level, out to 60 m, and the patch is filled in from the ground around it, which
  took away the mounds that stood on the bay shore. The coarser tiles (zoom 7 to 11) hold single
  readings hundreds of metres too high, which stood on the horizon as pyramids near Trenton. A bump
  at most three samples wide on ground that is flat all round it is filled in. If the port is taken it tries the next nine.
- **Imagery.** Esri World Imagery tiles drape over that terrain through a URL template overlay. Where
  Esri has no close-up photo, the next one up is stretched over the ground. Sept-Îles used to get
  white tiles reading "Map data not yet available" there. With
  `-OpenImagery` the pictures come from `OpenImageryServer.cpp` instead, at `/imagery` on the terrain
  server's port. They need no licence from Esri, but they are softer. In the US they are the USGS
  National Map's aerial photos at about 2 m a pixel, so grass and pavement look soft from close up.
  The rest of the world has only EOX's Sentinel-2 mosaic at about 10 m a pixel, so the ground there
  looks soft below a few thousand feet. The files are cached in `Game/Saved/ImageryCache`, so a place loads faster the second time.
- **Runways.** `AirportActor.cpp` builds every runway of 3,000 ft or more from OurAirports' data,
  and paved ones down to 1,500 ft, which brings in 663 small GA fields such as Palo Alto and San
  Carlos. Grass, gravel and dirt strips from 1,500 ft (4,164 of them) come too, grass mown in
  lengthwise stripes and gravel a packed brown, with no paint, lights, PAPIs or ILS. A surface is
  classed by the material named first, and a blank or unknown one counts as paved from 3,000 ft and
  as grass below that. Rebuild the list with `python3 -I tools/make_runways.py runways.csv airports.csv
  airport-frequencies.csv Game/Data/runways.json` from OurAirports' CSV files.
  Each gets a paved surface with collision and FAA-style paint, which means threshold keys, the
  number and L/C/R letter, centreline dashes, aiming points, touchdown zone bars and edge lines.
  The paint follows the Earth's curve between the two ends. The terrain server flattens the ground
  30 cm under each runway and blends back to the real terrain over 150 m. Runway ends that
  OurAirports gives no elevation for (a quarter of them) take one from the terrain.
- **Taxiways and aprons.** Each airport's taxiways, taxilanes and aprons come from OpenStreetMap
  through the Overpass API, one query at a time. The game tries two public servers and two
  fallbacks, goes round them again up to three times when they are busy (502 and 504 are common),
  and caches each answer in `Game/Saved/OsmCache/<ICAO>.json`. A big airport is 0.4 to 0.6 MB and
  can take 10 to 45 s the first time. If no answer has come 12 s in, or no server answers at all,
  the airport is built from the OpenFreeMap vector tiles meanwhile (see City scenery): their
  taxiway centrelines at the default width, aprons, the buildings inside the aerodrome outline, and
  a stand 20 m out from the wall at each mapped gate, facing it, with the gate's building drawn as a
  terminal, along with any building touching it. Big, low halls (over 1,500 m² and up to 25 m
  high) at an apron's edge are drawn as hangars, and unnamed taxiways across an apron are drawn as
  taxilanes at two thirds of the usual width. At KATL that joined 5 buildings to the terminals and
  made 17 hangars. The tiles still have no real taxiway widths or stop lines, so this is a stand-in.
  At KATL, KDEN and RJTT during an Overpass outage it gave 482 to 1182 pieces and 87 to 184 stands
  with jet bridges. The game asks Overpass again after 1, 2 and 4 minutes and then every 10, and
  rebuilds the airport once an answer comes. `-OverpassOfflineFor=S`
  acts as if the servers and the cache are gone for the first S seconds, which is how this was
  tested. At SFO the retry came 60 s in and brought back all 115 stands. Taxiways become asphalt bands at their OSM width (else 23, 15
  or 10.5 m by the longest runway) with yellow centrelines and hold-short lines 76 m (60 m on narrow
  runways) from any runway they cross. Each hold-short line has a red stop bar of in-pavement lights
  just before it and a pair of raised amber runway guard lights either side of the taxiway, which
  flash in turn about 50 times a minute. The stop bars switch off with the take-off clearance (see
  air traffic control) and throw a red glow on the pavement at night. For the last 45 m before each
  one the centreline has dashed yellow lines either side (the enhanced centreline), and the runway's
  name is painted across the taxiway in white on red, 9 m before the line. The centreline is a smooth
  curve through the mapped points (`TaxiwayShape.cpp`), with a black border, and it runs on into the
  next taxiway without a corner. Curves that cross a holding line together share one line, sign and
  stop bar. The outer edges have a double yellow line, and at the big airports yellow bars cross the
  shoulder every 30 m. Corners between taxiways are paved on a curve. Each stand's lead-in line joins
  the taxilane behind it with a curve each way, where that lane is straight enough. Aprons are triangulated as concrete, and a gap of up to 30 m between an apron and the taxiway beside it is paved. So are holes that aprons and buildings enclose, up to about 7,000 m², or 19,000 m² where the edge is mostly apron. The ground is level for 25 m round an apron, since it stood through that paving before. Everything sits on one
  surface height per airport, blended from the runways' profiles, a few centimetres below the
  runways so they stay on top. The terrain server flattens the ground under these too, from level
  12 tiles up, so only airports near the camera cost a query. The start waits up to 100 s for the
  departure airport. An airport built before its data arrived is rebuilt when it does.
- **Buildings.** The same Overpass query asks for every building inside an aerodrome outline in
  the box, plus anything tagged as a terminal or hangar. Each closed outline is extruded with
  walls and an ear-clipped flat roof. The height comes from OSM's `height` tag, else 3.2 m per
  `building:levels`, else a guess by use: 18 m for terminals, 20 m for hangars, 40 m for towers,
  12 m for car parks and 8 m otherwise.
  Control towers (`TowerBuild.cpp`) get a round shaft with stair windows, a railed walkway and a cab
  whose dark glass leans outward under a wide roof. The shape is the game's own, sized from the map,
  and is not a copy of the real tower. A mapped height over 20 m is taken as the roof's, so the cab floor
  sits 5.5 m below it. Towers mapped as radar, radio or cooling towers stay plain buildings.
  Where no tower is mapped at all, one slender building over 45 m that stands 1.6 times as tall as
  anything else at the airport is taken for it, which is how JFK and LaGuardia get theirs.
  Hangars are built up by `HangarBuild.cpp`: ribbed metal walls with a coloured trim, sliding doors in
  leaves on the sides that face an apron or a taxiway, and a gabled or arched metal roof with
  skylights where the outline is close to a rectangle. A third of the wider doorways stand open, and
  the material draws the lit inside in perspective. The colours, roof and door style come from the
  building's OpenStreetMap id, so a hangar looks the same every time but is not a copy of the real one.
  Terminals over 5 m tall are built up in parts (`TerminalBuild.cpp`): a solid service level with
  roller doors and louvres, a ledge, a glass hall between upright fins, and a pale roof that
  overhangs by 2.2 m and carries solar panels, skylights and air handlers. The hall's lights, floor
  and back wall are drawn behind the glass in perspective. The parts are placed by a hash of the
  OpenStreetMap id, after aerial photos of SFO, so they are typical and not a copy of each building.
  Walls run 3 m into the ground, and the terrain is flattened under the outlines as it is under
  aprons. Canopies (`building=roof`), carports and ruins are left out, and so are holes in
  multipolygons. A multipolygon's outline is often split over several ways (SFO's International
  Terminal main hall over 18), so the pieces are joined end to end until they close. Before that
  the main hall, Harvey Milk Terminal 1 and two garages were missing. SFO gets 133 buildings. The buildings have no
  collision. Adding buildings changed the query, so the cache files are now `<ICAO>.v2.json`.
- **Stands and gates.** A second, smaller Overpass query per airport asks for stands
  (`aeroway=parking_position`) and gates (`aeroway=gate`), cached in `<ICAO>.stands.json` so the
  bigger pavement cache stays valid. Most stands are mapped as lead-in lines. The nose stops at the
  end nearer the stand's gate, which is the gate with the same ref or else the nearest one, and
  faces along the last 15 m of the line. A stand mapped as a point faces its gate. SFO has 115
  stands. Each one also gets a concrete pad from 5 m ahead of the nose, because OpenStreetMap's
  aprons often stop short of the terminal. The pad is as wide as the aircraft the stand is for, up to
  70 m wide where that reaches more apron, and runs back to the taxiway behind if that is within
  115 m. A stand
  wholly on a mapped apron with no gap to close gets none. The vector tile stand-in gets the pads too. It
  had none until 1 January 2027, and a 777 at KATL's T4 started 300 m under the ground. Without the pad, the nose
  gear's ground trace found raw terrain a metre above the apron and threw the aircraft into the
  air as soon as the terrain tiles loaded.
- **Stand sizes.** `FAirport::LayOutStands` in `StandLayout.cpp` makes every stand one of three sizes.
  Large stands take the 777, small ones take a 737 or an A320, and light ones take the C172. A stand is
  large only if a 777 parked on it clears its neighbours and the walls by 7.5 and 4.5 m and stays off
  named taxiways. Stands drawn on top of each other become one, and pairs of small stands that are too
  close move apart by up to 4 m each. Over the 43 saved airports that have gates, 5,147 mapped stands
  became 1,424 large, 2,278 small and 368 light ones, with no pair too close. KSFO has 39 large and 62
  small. `-StandReport` logs this for every saved airport.
- **Who parks where.** The start menu lists only the stands built for the chosen aircraft. `-Gate=` with a stand of
  another size starts at the nearest one that fits, and the log says so. After landing, ground sends the
  aircraft only to a stand of its own size, or to the ramp if none is free. Both prefer a gate
  whose jet bridge can reach the aircraft's door. AI and parked aircraft follow
  the same rule.
- **Repeated numbers.** Terminals at one airport reuse gate numbers, and JFK has ten stands called 3. The
  repeats are `3#2`, `3#3` and so on in `-Gate=` and the log, with the ones at a gate counted first. The
  menu shows "3 (number 2)". The paint, the signs and the radio just say 3.
- **Wingtip room.** OpenStreetMap's stand lines are not always drawn for the aircraft the game puts
  on them. At JFK's gate 7 the 777's right wingtip was 2.6 m from Terminal 8, and the 777 at gate 5
  overlapped its left wing. `FAirport::ClearStandsOfBuildings` now moves a code E or F gate stand up
  to 8 m sideways, with its taxilane, until the wingtip is 7.5 m from the wall. If that leaves less
  than 2 m, the stand drops to code D. Parked and AI aircraft then keep 4.5 m from each other and
  7.5 m from the player, whose straight pushback of 60 m counts too. An aircraft that doesn't fit
  becomes a 737 or an A320, and if that doesn't fit either the stand stays empty. At JFK this moved 3 stands,
  gave 2 a smaller aircraft and left 5 empty, with 56 still parked. SFO keeps its 46.
- **Parked airliners.** About 45% of the departure airport's gates (chosen by a hash of the stand
  ref, so the same ones each time) get an aircraft that fits the stand. Small stands get a 737
  or an A320, large ones a 777 and light ones the C172. None is scaled. The player's `-Gate=` stand stays empty. SFO gets 46 (17 737s,
  4 777s and 25 A320s). They render as static meshes without shadows, and `-NoParked` leaves them
  out.
- **Stand markings.** Each stand has its yellow lead-in line and a stop bar for each type that fits,
  labelled with the type and placed so that type's nose wheel stops on it. A red line marks the
  equipment restraint area round the nose, and a red and white hatched box shows where the jet
  bridge's wheels run. Where the terminal is more than 14 m from the nose, a white service road runs
  along the head of the stands.
- **Ground vehicles.** Every parked aircraft has chocks at its nose wheel, cones at its wingtips and
  tail, and a ground power unit under its nose. About 40% are in the middle of a turnaround, with
  belt loaders or container loaders and their baggage carts at the forward and aft holds, catering
  trucks lifted to the right-hand doors and a fuel truck under the right wing. Everything is on the
  right side, away from the jet bridge. Empty gates have a spare tug or cart train beside them. SFO
  gets about 600 vehicles, all built from boxes.

- **Nearby airports.** Every two seconds the game mode builds the airports within 40 km of the
  aircraft and removes those beyond 60 km. Starting at SFO brings in Oakland, Moffett, Hayward and
  Half Moon Bay.
- **Runway lights.** Each light is a small unlit sphere that grows with distance so it keeps its
  size on screen. Runways get white edge lights every 60 m and a green threshold bar, and those 45 m
  wide or more also get centreline lights every 15 m, touchdown zone lights (rows of three either
  side of the centreline every 30 m for the first 900 m), an approach light system on runways of
  2,400 m or more, and PAPIs. Real fixtures show different colours each way, so these lights come in
  two sets per runway and the camera's heading picks one. Looking down a runway, the far end shows
  the red end bar, the centreline turns red and white in turn from 900 m to go and red over the
  last 300 m, and the edge lights turn amber over the last 600 m. The threshold bar is green from
  the approach, and the touchdown zone lights only face the pilot landing on them. `-Time=21` shows
  them at night.
- **Approach lights by runway size.** Runways of 2,400 m or more at big airports get ALSF-2, with
  a crossbar at 300 m and another at 150 m, red side rows over the inner 270 m and a flashing
  "rabbit" running in towards the runway twice a second. Other runways 30 m wide and 1,500 m long
  get MALSR (bars every 60 m out to 420 m, a crossbar at 300 m and five flashers). Smaller ones get
  a pair of white strobes beside the threshold.
- **Taxiway lead-off lights.** Taxiway centreline lights that are within a runway's strip
  alternate green and yellow, so a pilot can see when they are on or near a runway. The stand-in
  airports built from the vector tiles get them too.
- **Distance remaining signs.** Runways 1,500 m or longer and 30 m or wider get a black sign with a
  white number every 1,000 ft along the left side, giving the thousands of feet left. The back face
  gives the count for the other direction. None stands where a taxiway joins. SFO gets 31.
- **Windsocks and beacon.** An orange and white windsock stands 150 m in from each runway end and
  110 m to the side, with a third near the middle of runways of 2,400 m or more. It blows downwind
  and hangs lower in light wind, from the `-Wind=` setting, and has a light on top. The beacon flashes white and green in turn on top of the tower, or on the
  tallest building if the tower isn't mapped (as at SFO).
- **Stands without mapped gates.** Many airports have their stands on the map but not the gates in
  the terminal. Hartford has 46 stands and Liverpool 61, and the game used to drop them all. Such
  a stand now faces the nearest wall within 70 m, or away from the taxiway where no wall is near. A
  building with three or more stands nosed up to it is taken for a terminal and gets jet bridges.
  The start menu lists these stands too. A stand mapped as a lone point in the open is still left
  out, as it could face any way.
- **Stand names.** Each stand's name from OpenStreetMap is painted in yellow on a black box across
  its lead-in line, where a pilot turns in from the taxilane. The painted font now covers the whole
  alphabet as well as the digits.
- **Blue taxiway edge lights.** Airports without a runway of 2,400 m or more get blue edge lights
  1 m outside each taxiway every 30 m instead of green centreline lights, left out at junctions,
  on aprons and near runways. Half Moon Bay gets 535 of them.
- **Fire stations.** Buildings mapped as fire stations get red bay doors on the wall facing the
  nearest runway and up to three lime yellow airport fire trucks in front. SFO has three stations
  and nine trucks. An airport with a runway of 2,400 m or more and no station mapped gets one of
  its own 250 m beside the longest runway's middle.
- **Tower camera.** V's third view watches from the nearest airport's control tower cab roof,
  or from the corner of its tallest building nearest the runways when no tower is mapped. At SFO
  the tower is drawn from the obstacle data, and the beacon and this camera use that one. It turns
  to follow the aircraft and zooms so it stays about the same size on screen. Full ground detail
  through so narrow a lens is about 14 times the tiles of the chase view and never finished
  loading, so Cesium is given a smaller screen size there. The ground is then complete in about 5 s.
  `-TowerCam` starts in it.

![A 777 rotating off 28L, seen from SFO's tower camera](screens/ksfo_tower_view.png)

- **Docking guidance boards.** Each jet bridge stand has a dark board on the centreline ahead of
  the nose, on the terminal wall or on a pole. When the player lines up with a stand, its board
  shows the stand and the aircraft type, then inside 25 m the metres left to the stop mark with
  arrows to steer by, then STOP, or TOO FAR in red. `-GateBack=M` starts M metres short of the
  stop mark to try it.
- **Control tower cabs.** A mapped tower 15 m or taller gets an eight-sided glass cab on top of its
  shaft, wider than the shaft, with a frame below, an overhanging roof and an antenna mast.
- **Painted taxiway names.** Where a junction gets its location sign, the taxiway's name is also
  painted in yellow on a black box across the centreline 45 m before the junction, up to 3.5 m tall,
  for pilots who can't see the signs in fog.
- **Helipads.** The boundary query also asks for `aeroway=helipad`, now cached as
  `<ICAO>.boundary2.json`. Each pad gets a 22 m concrete disc, a white ring, a white H and eight
  green edge lights, unless it sits inside a building's outline (a roof pad). SFO has five.
- **Blast fences.** Runway ends of runways 1,500 m or longer whose airport boundary lies within
  320 m behind them get a 3.6 m screen of stepped panels 20 m inside the boundary, as wide as the
  runway plus 20 m each side. SFO gets six and JFK two.
- **Perimeter fence.** A third small Overpass query per airport fetches its `aeroway=aerodrome`
  outline, cached in `<ICAO>.boundary.json`. A fence of 2.4 m posts every 3 m, with a top rail and
  three strands, runs along it, left open where it crosses a runway strip or a taxiway. A 6 m perimeter road runs
  9 m inside it, left out on aprons, beside buildings and near runways and taxiways. A stretch under
  200 m is left out too, as it would lead nowhere. SFO gets
  about 5,000 posts.
- **ILS antennas.** Each end of runways 1,800 m or longer gets a localizer array (16 masts on a
  frame 40 m wide, 300 m past the far end, with red lights on its ends) and a red and white
  glideslope mast with its hut, 300 m in from the threshold and 120 m to whichever side is clear of
  taxiways. Where a taxiway enters one of their critical areas (120 m wide and 600 m long in front
  of the localizer, 250 m by 130 m in front of the glideslope), it gets the yellow ladder marking
  across it and a red ILS sign on the left. SFO gets six.

| A distance remaining sign beside 28L | The 28L glideslope mast, with a windsock beyond |
| --- | --- |
| ![](screens/ksfo_distance_sign.png) | ![](screens/ksfo_glideslope_windsock.png) |

| An ILS critical area holding position near the 28L glideslope | The painted holding sign and enhanced centreline before 28L, from above |
| --- | --- |
| ![](screens/ksfo_ils_hold.png) | ![](screens/ksfo_hold_paint.png) |

![Short of SFO's 28L at 21:00](screens/ksfo_28L_night_lights.png)

At night the airport is lit as well as dotted with lights.

- **Lit windows.** `M_Building` (from `make_building_material.py`) draws the walls of every building
  and decides which windows are lit. A terminal's hall glows through its glass, its skylights glow on
  the roof, and lamps under the ledge throw a scallop of light down each bay of the service level.
  Jet bridge windows glow warm. Offices light some of their windows, mostly warm and some cool white.
  The walls' vertex alpha carries the kind of wall to the material, and the `Spill` parameter, which
  only airports set, adds a little of the lamps' light to their walls and roofs.
- **Apron floodlights.** Each jet bridge stand has a lamp over its gate that reaches out to the tail.
  Hangars and terminals have lamps on the walls that face an apron or a taxiway, and so does any other
  building right on an apron, such as a cargo shed. Stands without a bridge get a mast with three
  lamps at the nose end, and aprons with no stands mapped get masts round their edges (22 m tall and
  85 m apart where a runway is 45 m wide or more, 12 m tall and 60 m apart elsewhere). A mast is only
  built with its back to a building or to open ground. It is refused with a taxiway or runway within
  150 m behind it, and out on an apron with no building within 50 m behind it, because those masts
  shone at the terminal from behind the aircraft. The middle of a wide apron is darker for it. A mast
  is also refused inside a building, near a taxiway, a jet bridge or another mast, and within 14 m of
  a stand or 20 m of its lead-in line. Near a runway it is cut down to stay under the 1:7
  transitional surface. An airport has at
  most 800 lights, and they fade out from 10 to 14 km away. Lamps close together are dimmed so a
  widebody stand with two bridges isn't washed out. Each airport has white, neutral or sodium lamps,
  picked from its code. The lights cast no shadows.
  Each lamp's light fades all the way from the middle of its pool to the edge and reaches the next
  pool, so an apron is lit evenly instead of in scallops.
  `r.UseClusteredDeferredShading_ToBeRemoved=1` draws them all in one pass. At KLAX from the air that
  took the view from 56 to 70 fps, the same as with the floodlights off.
- **Light thrown back by the apron.** The lamps only reach an aircraft from one side, which left the
  other side black beside a bright apron. The aircraft paint now has an `ApronBounce` light, strongest
  on the belly and sides, that the game sets on parked aircraft and on yours. It is full within 45 m
  of a lamp and gone by 90 m. `add_apron_bounce.py` adds it to an aircraft material built earlier.
  Ground vehicles get the same light, parked ones through the building material (vertex alpha 0.85)
  and moving ones through `M_VertexColor`.
- **The dark itself.** A light of 0.1 lux with no shadow shines straight down at night, standing in
  for the glow of towns and stars, so fields and unlit taxiways are just visible instead of pure
  black. `-NightGlow=` changes it.
- **Glow on the ground.** Every runway edge, centreline, approach and taxiway light has a soft
  pool of its colour on the pavement under it (`M_LightPool`, additive quads). Together they make
  the lines of lights glow and look as though the pavement reflects them.
- **Bloom.** The cameras use more bloom at night, so the lights bleed a little into the dark.

![Gate B12 at 21:00](screens/ksfo_apron_night.png)

Stands whose gate is mapped on the terminal get a jet bridge, and code E and F stands get a second
one to the aircraft's second door. Each bridge is a round hub on a column at the gate, a sloped
two-part telescoping tunnel with windows, two columns on a wheeled bogie, an eight-sided cab with a
folded canopy, and stairs down to the apron. The gate's number is on a lit sign above the hub. A bridge at an empty stand waits drawn back from where its door would be. At a parked aircraft
it is docked at the door, with the cab floor at the door sill, so it slopes up or down to suit the
type. SFO gets 122.

The player's `-Gate=` stand starts mid-turnaround, with the bridge docked and the vehicles parked
round the aircraft. Asking for pushback (or starting to move) ends it. The bridge pulls back, the
vehicles go, and a tug appears under the nose wheel while it pushes. AI departures do the same.
Their trucks drive off along the service road 50 s before pushback, their bridge retracts and a tug
pushes them back. AI arrivals are met by the bridge and the vehicles, which drive in one at a time.
`-TrafficGate=B14` sends the first AI departure to that stand to watch it.

![The 777 mid-turnaround at B12, with a 737 on the next stand](screens/ksfo_stands_turnaround.png) Taxiway signs follow FAA colours. A red runway holding position sign such

![Stand names on the lead-in lines at SFO's B gates](screens/ksfo_stand_names.png)

![An SFO fire station with its bay doors and three airport fire trucks](screens/ksfo_fire_station.png)

![Blue taxiway edge lights at Half Moon Bay at night](screens/khaf_blue_taxi_lights.png)
as `10R-28L` stands 9 m to the left of the taxiway at every hold-short line, naming first the
runway end whose threshold is to the pilot's left, with the black and yellow location sign for the
taxiway outboard of it. Thirty metres before each junction of differently named taxiways a sign
array shows the taxiway's own name with yellow direction signs for the taxiways turning off, left
turns to its left and right turns to its right. The legends are text on both faces, drawn out to
1.5 km. SFO gets 96 sign arrays. At night the boards and their legends glow, as real signs are
lit from inside. The HUD credits the open data along
the bottom of the screen. `-RunwayShotHeight=400` raises the still camera to see a whole airfield,
and `-ShotCamera=lat,lon,height,lat,lon` puts it anywhere. Its height is in metres above the start
threshold, and it looks at the second point.

![SFO's terminals from OpenStreetMap](screens/ksfo_terminals.png)

| Jet bridges at SFO's B gates | A direction sign array at SFO |
| --- | --- |
| ![](screens/ksfo_jet_bridges.png) | ![](screens/ksfo_taxiway_signs.png) |

The runway material (`make_materials.py`) feeds vertex colours into the base colour. An earlier
version named a pin that doesn't exist, which left the colour unconnected, and the triangles were
wound the wrong way, so before this the generated runways were invisible and only the photo's
own paint showed. Rendered checks now look for the dark asphalt to tell the two apart.

### Worn pavement

`M_Pavement` draws the wear in world space, and the vertex alpha says what the surface is. Taxiways
have paving lanes of different ages, rectangular repairs and sealed cracks. Concrete has slabs of
slightly different tones with dirty joints, a crack across some, and oil spots. Everything has a
bumpy normal. Lines thinner than a pixel are widened and faded to match, so they don't shimmer.
`M_PavementStain` multiplies what is under it, and draws the rubber on the runways, the wheel tracks
along the taxiways and the oil on the stands. Both come from `make_pavement_material.py`.

The concrete is paler than it was (0.18 of the light, from 0.13), so the apron floodlights were cut
from 22,000 to 15,500 lumens. Together with the terminals this costs about 1.3 ms a frame at
SFO's gate B12 (114 fps before, 100 after) and under 2 fps in flight.

### Buildings and trees outside the airports

`ACityScenery` (`CityScenery.*`) fills the land round the aircraft with buildings and trees, in tiles
of 0.025 degrees (about 2.8 km) loaded within 7 km while below 6,000 m and dropped past 10 km.
Buildings come from Overture's prebuilt tiles in `Game/Data/Buildings` where there is one
(OpenStreetMap with Microsoft's and Google's footprints, most with heights; these were made for the
browser sim and are copied from it). Everywhere else they come from OpenFreeMap's vector tiles
(`VectorTiles.*`): zoom 14 Mapbox Vector Tiles from https://tiles.openfreemap.org, built from
OpenStreetMap, with building heights, woods and parks, cached in `Saved/VectorCache`. Overpass is
only the fallback when those tiles can't be fetched. Near Boston that gives about 100,000 buildings
in 42 tiles within two minutes, where Overpass managed 2 tiles. They are extruded
from their outlines in a spread of wall colours with windows lit at night. Woods, parks and single
trees mapped in OpenStreetMap become instanced broadleaf and conifer trees. Buildings the airport
already drew are left out, and so is any tree or building on a runway strip (105 m either side and
300 m past each end), within 20 m of a taxiway or on an apron. It runs only in the open world (no Cesium ion token), where the terrain
heights under the buildings match the globe. `-NoCity` turns it off.

## Start menu

Started with no flags, the game opens on a start menu (`StartMenu.*`, a Slate widget) over a paused
world. It fills the screen with a picture of the chosen aircraft, taken in the game.

- **Airport.** The list holds every airport with saved gates, the biggest first. Typing searches all
  the airports by code, name or city, and Enter takes the first one found.
- **Start from.** A runway, a gate built for the chosen aircraft, a gate cold and dark (the 777) or
  1 to 20 nm out on final.
- **Map.** It draws the runways, taxiways and terminals (`MenuMap.*`), with a dot for each gate the
  aircraft can use. Click a gate to start there or a runway number to use it, and click the number
  again to go back to any runway. The wheel zooms and a drag moves the map.
- **Time and weather.** Buttons for now, sunrise, midday, sunset and night with a slider for any
  other hour, and a button for each kind of weather.
- **More options.** The wind, gusts, clouds, visibility, a `-Route=` and a cruise level. Whatever is
  left blank comes from the kind of weather picked.

Enter flies, and the left and right arrows change the aircraft. The menu checks the airport, the
runway and the numbers first, then turns the choices into the same command-line flags the rest of
this manual describes and reloads the level with them. F10 in flight comes back to the menu with the
last flight's settings filled in. `-ShowMenu` forces the menu even when other flags are given, and
`-NoMenu` skips it. Test runs (`-FlightTest`, `-unattended`) never show it unless asked.

`-MenuAutoFly` takes a screenshot of the menu and presses Fly by itself. `-MenuTest=` works it through
Slate's own input, such as `-MenuTest="click 0.17,0.14|type KORD|key Enter|shot list"`, with places as
fractions of the window. It can also `move`, and `wheel 0.8,0.8,3` scrolls.

The pictures are in `Game/Data/menu`, one for each aircraft. They were taken with `-OpenImagery`, and
the menu carries the credit line.

![The start menu, with a 777 at a San Francisco gate](screens/start_menu.png)

## Cockpit

At night the flight decks stay dark apart from the screens, the panel legends and a dim flood
light. The fire, master warning and caution lenses are unlit until the HUD has a real warning to
show. From inside, the aircraft's own beacons and strobes light the outside at a tenth, because at
full strength the Cessna's beacon flooded its cabin red.

![The 737 flight deck at night on 28L](screens/b737_cockpit_night.png)

V switches to the cockpit, a flight deck built in code (`Cockpit.*`) round the nose camera from the
same fuselage table the exterior model uses. The shell is inset from the skin, and the windshield and
side windows are cut from it by direction from each pilot's eye, with the edges found by bisection so
they come out straight. Each aircraft has its own flight deck layout (`CockpitLayouts.cpp`), placed
from the pilot's eye with the sizes and positions in `docs/research/cockpit-boeing.md` and
`docs/research/cockpit-a320-c172.md`. Each one has the main panel, glareshield, overhead, pedestal,
seats, yokes or side sticks, pedals and tillers where the real one has them. The screens are render targets the HUD draws
its own instruments into, the PFD every frame and the others in turn, so the HUD's flat PFD and
engine gauges hide in this view. Yokes, rudder pedals, thrust levers, flap and speedbrake levers and
the gear handle follow the controls. The right mouse button looks round and the wheel zooms from 35
to 100 degrees. Knobs are round, with a knurled cap on a wider skirt and a white index line. The
main controls carry white lettering (text components on the panel faces), such as LANDING GEAR,
FLAPS, AUTO BRAKE, MINS and BARO on the EFIS panels, FIRE and CAUTION on the Boeing warning lights,
WARN and CAUT on the Airbus ones, ENG 1 and ENG 2 on the A320's engine masters, and the Cessna's
MASTER, AVIONICS, THROTTLE, MIXTURE and flap detents. The Cessna's G1000 screens are 4:3. Each has
a radio bar along the top and the softkey labels along the bottom, and the MFD has an engine strip
on its left with rpm, fuel, throttle and flaps. At night the switch legends and the lettering
light and a dim flood light comes on. The 777's eye sits 2.28 m behind the nose tip and 0.53 m off
the centreline, from Boeing's airport planning manual, and its windows follow that manual's vision
angles (21 degrees down over the nose, 32 up, and 125 to the side).
`-Cockpit` starts in it, `-CockpitLook=` and `-CockpitPitch=` aim it and `-CockpitFov=` zooms it, and
`-ScreenBrightness=` sets the screens' daytime brightness (600 by default). From day to night they
dim in steps of exposure, as the camera's exposure does, to 0.35 in the dark, so they stay readable
at dusk instead of burning out white.

![The 777 flight deck on runway 28L at SFO](screens/cockpit_777.png)

![The 777's centre panel and pedestal, with round knobs and lettering](screens/cockpit_777_lettering.png)

### Fuel and load

Every aircraft carries passengers, cargo and fuel, and JSBSim flies the weight. Passengers count
100 kg each with bags (77 kg in the Cessna) and go into JSBSim point masses spread along the cabin.
On the 777 these are first, business and two economy zones, plus the two holds for cargo. The 737
and A320 got a cabin and a hold station each in their JSBSim files. Fuel fills the wing tanks first
and the 777's centre tank last, the order airlines use.

- **Load sheet:** the Aircraft panel shows what is aboard and takes passengers, cargo and fuel.
  Load sends the plan over. On the ground and stopped, passengers board or leave at 20 a minute,
  cargo moves at 1.5 t a minute and the truck pumps fuel at a tonne or so a minute (a raised sim rate
  speeds it up). Fuel for the route works out the trip at the type's cruise burn and speed, plus 5%,
  45 minutes' reserve and taxi fuel. Full cabin fills every seat and the holds.
- **Command line:** `-Pax=`, `-CargoKg=` and `-FuelKg=` set the load at the start, aboard at once.
  Without them each airliner starts with a typical load (320 passengers and 9 t of cargo on the 777).
  `-Board` starts empty with a tenth of the fuel and loads it all on the ground, like a turnaround.
- **Readouts:** the HUD (and the 777's EICAS) show the total fuel, each tank, the gross weight, the
  fuel flow with the time it lasts, and LOADING while boarding or fuelling.
- **Long flights:** the world re-centres under the aircraft every 150 km in flight, so the scenery,
  the chase camera and the airports stay level anywhere on Earth (Unreal's axes only point up near
  the origin, which used to be the departure runway).
- **Ground services:** the Ground panel calls or sends away the jet bridge, ground power, fuel truck,
  baggage loaders, catering, and chocks and cones one by one at a stand. Boarding waits for the
  bridge, the holds for the loaders and the tanks for the truck. Load instantly finishes the load
  plan at once. Moving off the stand sends everything away.
- **Every flight deck control works:** the MCP, levers, trims, EFIS, radios, transponder, fire
  handles, fuel jettison, GND PROX inhibits, MASTER WARNING and the rest. Hover a control to see
  its state. Switches with no system behind them still move and keep their position, and many
  show an EICAS caution or memo.
- **Display brightness:** the 777's DISPLAY BRIGHT knob (flight deck lights panel) or the slider in
  Options. Step 3 of 5 is normal and each step doubles or halves it.
- **Centre tanks:** the 777, 737 and A320 all have one, burned before the wings. JSBSim's A320 had
  only wing tanks, so it got the real one (about 6.5 t, in the centre wing box at the CG) with the
  wing tanks set to about 6.9 t each. The 737 and A320 feed from it by themselves. The 777 needs a
  CTR pump running, and if both are off at lift-off with centre fuel aboard, they switch on (once
  a flight, so turning them off by hand sticks). `-Tanks=L,C,R` sets each tank in kg and
  `-CtrPumpsOff` starts with the pumps off, for tests.
- **Feed:** the 777's engines take from the centre tank first while it has fuel and one of its pumps
  runs, then from the wing tanks. A ready start with centre fuel switches its pumps on, and so does
  fuelling it on the ground (it didn't before, which left centre fuel stranded while the wings
  emptied). The checklist asks for the CTR pumps whenever the centre tank holds more than a tonne.
  With a crossfeed valve open (and AC power), fuel moves from the fuller wing tank to the other at up
  to 4 kg a second until they match. A fuel caution stops fast time when it appears and every 2
  minutes while it stays. The EICAS
  shows FUEL LOW under a tonne in a main tank, FUEL IMBALANCE beyond 1.5 t, and FUEL IN CENTER when
  centre fuel sits unused in flight.
- **Weight and speed:** the autothrottle never flies slower than the approach speed scaled by the
  square root of the weight over the landing weight, times 1.4 clean (less with flaps). A full 777
  at 327 t climbs at 255 kt instead of sinking at the 230 kt picked for a light one.

The maximum takeoff, landing and zero-fuel weights are the published ones for the
[777-300ER](https://en.wikipedia.org/wiki/Boeing_777), [737-800](https://en.wikipedia.org/wiki/Boeing_737_Next_Generation),
[A320](https://en.wikipedia.org/wiki/Airbus_A320_family) and [172S](https://en.wikipedia.org/wiki/Cessna_172).
The cruise burns are round numbers for planning, not book figures.

### The 777's systems

`FAircraftSystems` (`AircraftSystems.*`) runs the 777's switches. Click one in the cockpit to work
it, and hover to see its name, position and what it does. `-ColdDark` with `-Gate=` starts with
everything off, and `-FlightTestColdStart` runs a crew's start from there and logs it.

- **Electrics and engines:** the battery, ground power, the APU, the generators, the fuel pumps and
  crossfeed, the bleed air, and the engine start selectors and fuel control switches. The left and
  right AC buses are separate. Each engine's generator (or its backup) feeds its own side, and
  through BUS TIE L and R the tie bus, which ground power, the APU or either engine feeds, powers
  both. With one bus dead the engine display shows ELEC AC BUS L or R. Each pilot's PFD and ND run
  off their own side's bus, and DSPL CTRL moves them to the other side. Each pilot's map takes the
  route from their own side's FMC, and FMC SEL picks the other one. The standby display runs off
  the battery.
- **Doors:** the DOOR page shows the doors open to what is at them on the stand, 1L and 2L to the
  jet bridges docked there, 1R and 4R to the catering trucks and the holds to the loaders.
  `-LowerPage=DOOR` opens a lower display page at the start, for tests.
- **Hydraulics:** three systems, left, centre and right, each at 3,000 psi when it is driven. The
  left and right ones run off their engine's pump, with an electric demand pump that AUTO starts
  when the engine pump isn't delivering. The centre one has two electric pumps, two air driven
  demand pumps on bleed air, and the ram air turbine, which drops out by itself in flight with both
  engines out. A system with nothing driving it bleeds down over about 20 s. The flight controls
  need any one system, and with all three flat they trail to neutral. The flaps, the gear's
  retraction and the nosewheel steering need the centre system (the gear always comes down).
- **Air conditioning:** each pack runs on bleed air and AC and shuts while an engine starts. Either
  pack holds the cabin at the airfield's height up to 6,000 ft, then 8,000 ft at 43,000 ft, at no
  more than 1,500 fpm. With both off the cabin leaks up towards the outside, and CABIN ALTITUDE shows
  above 10,000 ft.
- **Circuit breakers:** P11, over and behind the pilots, has 32 working breakers among its
  static ones. Pulling one cuts what it powers, such as a fuel or hydraulic pump, a pack, the
  igniters, the APU starter, the flap control, the gear lever, the autopilot computers or a set of
  exterior lights. A pulled breaker shows its white collar.
- **Lights:** pumps and packs light FAULT when they are on but not delivering. The engine display
  lists the cautions (HYD PRESS SYS L, C or R, PACK L or R, FLAPS PRIMARY FAIL, AUTOPILOT, ENG FAIL,
  FUEL PRESS and the rest) and memos such as APU RUNNING and RAM AIR TURBINE.

`-SwitchOn=WING,TAXI` and `-SwitchOff=CB_PACK_L,ENG_PUMP_L` set switches by name at the start, for
tests (`_` for spaces).

### Failures

The **Failures** panel switches each failure on and off by hand. A random setting (every 60, 30 or
10 minutes on average) picks one in flight from those the aircraft can have. The failures are:

- **Engine fire** (left, right or APU). The fire handle shuts off the fuel when pulled and fires a
  bottle when turned, and the fire goes out about 4 s later. An engine fire left burning for 90 s
  fails the engine. On the ground the APU shuts itself down and fires its own bottle.
- **Engine failure** and **generator failure**. With one generator left in flight, the 777 sheds
  the galleys and the C2 demand pump (ELEC UTIL BUS L and R).
- **Hydraulic system** loss (L, C or R). The pressure bleeds away and HYD QTY LOW shows.
- **Decompression**. The cabin climbs to the outside altitude, and above 14,000 ft the masks drop
  (PASS OXYGEN ON), which calls for an emergency descent.
- **Gear stuck up**. The lever does nothing and GEAR DISAGREE shows. ALTN GEAR on the 777, or the
  panel's gravity button, drops it.
- **Fuel leak** from either wing, at about 3 t an hour on the jets. It only shows as an imbalance.
- **ADIRU**. The captain's PFD loses speed, altitude and attitude behind red flags until AIR DATA
  ATT goes to ALTN. NAV SOURCE ALTN keeps the map's route if the FMC is lost.

The APU overheats if it carries the bleed air and the electrics alone with both packs and an engine
start for more than 30 s. It then drops its bleed (APU LIMIT).

The brakes heat with the energy they absorb and cool over a few minutes. The GEAR page shows each
side's temperature, amber over 300 C. Above 500 C the fuse plugs melt and the tyres go flat (TIRE
PRESS), which a hard rejected take-off can do.

`-Fail=FIRE_ENG_L,GEN_R` sets failures `-FailAfter=` seconds in (5 by default), and
`-RandomFailures=30` turns on random ones, for tests.

### Altimeter, terrain and windshear

The altimeter reads against its baro setting, and the METAR's QNH sets the real one (`-Altimeter=`
for tests). The autopilot and the PFD tapes fly the indicated altitude, so a wrong setting puts the
aircraft too high or too low by about 925 ft per inch. The PFD shows the setting under the
altitude tape, boxed in amber when it should change. That is STD above the transition altitude
(18,000 ft in the Americas, 6,000 ft elsewhere) and QNH below it. The Autopilot panel has STD and
Set QNH buttons.

The GPWS looks 10 to 40 s ahead along the flight path for ground within 100 ft. It calls TERRAIN,
then PULL UP when the ground is 20 s away or less. It stays quiet with the gear and landing flaps
out.

Gusty approaches (15 kt or more in the METAR) meet a microburst about a third of the time. Passing
1,000 ft, the headwind grows for 10 s, then turns into a 25 kt loss. The WINDSHEAR warning comes
when the headwind falls faster than 1.5 kt a second below 1,500 ft. `-Windshear` forces one.

![The Cessna's G1000 screens, 4:3 with softkey labels and the engine strip](screens/cockpit_c172_g1000.png)


### Rain on the windshield, normal checklists and the fifth door pair

**Rain.** In rain, drizzle, showers, thunderstorms or snow (`-Precip=`, from the METAR) drops
gather on the 777's windshield. They come faster the harder it rains (`+` heavy, `-` light) and
the faster the aircraft goes. In flight the airflow drives them across the glass and off the
far side. The wiper blade clears the drops it passes over, so they stay thin with the wipers on.
They are flattened spheres in a clear, glossy material made by `Game/Scripts/make_rain_material.py`.
In a heavy rain take-off test there were about 340 to 480 drops with the wipers off and 60 with
them on HIGH. `-Wipers=INT|LOW|HIGH` sets both wiper knobs for tests.

**Normal checklists.** Each phase of the flight has its checklist: before start, before take-off,
after take-off, approach, landing and after landing. The lines tick themselves from the aircraft's
state, such as the flaps set for take-off, the autobrake, the speedbrake armed, the transponder on
TA/RA, the landing lights and the strobes, the seatbelt sign, the gear and flaps up after
take-off, the altimeters on QNH for the approach, and the gear down and landing flaps on final.
Lines a type doesn't have (an autobrake on the C172, the 777's switches on the others) are left
out. The list shows at the top right until it is done and for 6 s after, and the 777's CHKL
lower page shows the same list. A go-around takes the landing list back to after take-off. The
log has `CHECKLIST <name> open items:` when a list comes up and `CHECKLIST <name> complete`.
`-NoChecklists` hides them.

**The 777-300ER's fifth door pair.** The DOOR page lists all five pairs of entry doors, 1L to 5R,
and the lit cabin windows now run the length of the cabin, from 7.9 to 64.5 m, as the skin paints
them. They skip all five door pairs (L1 at 6.74 m to L5 at 59.67 m) and follow the fuselage in
where it narrows to the tail.

### Performance

The target is 60 fps everywhere. These are medians on the development MacBook on 1 January 2027, over about
10 s each with AI traffic on. The picture is 1512 by 982, which is as large as the laptop's screen lets
the window get. The older figures further down say 1080p but were taken at this size too.

| Where | Before | After |
| --- | --- | --- |
| KSFO gate, clear | 65 fps | 106 fps |
| KSFO gate, scattered cloud | 53 | 89 |
| KSFO gate, storm | 49 | 111 |
| 777 flight deck at 4 nm, clear | 77 | 92 |
| 777 flight deck at 4 nm, rain | 64 | 116 |
| Outside view at 2 nm, scattered cloud, low sun | not measured | 68 |
| KSFO take-off, 75 s, scattered cloud | not measured | 70 |
| KATL, KORD and KJFK gates, cloud | not measured | 74, 87 and 92 |
| KLAX gate at night | not measured | 103 |
| KBOS gate, snow | not measured | 120 |

The first few seconds after loading still have frames of 30 to 180 ms. After those, the 75 s take-off
had two frames over 30 ms, and the worst was 59 ms. What changed:

- The HUD drew each box, line and label as its own pass over the whole screen, 174 a frame, which took
  about 5 ms. `AFlightSimHUD::BatchFor` gathers them into about 5 batches, and the flight deck's screens
  use the same code. Anything new on the HUD should go through its `DrawLine`, `DrawRect` and `DrawText`,
  not the canvas. `-HudBatches` logs the count.
- Under a solid deck the sun casts no shadows, which saved 3 ms. Overcast, rain and storms are now
  quicker to draw than a clear sky.
- Clouds take at most 48 steps along each ray (1.5 ms), follow the sun's light through the air only
  while the sun is below 15 degrees, and no longer have the engine's second map of blocked sky light (1 ms).
- TSR keeps its history at the screen's size instead of twice that (1 ms).
- `HoldFrameRate` is a safety net. When the GPU takes more than 16 ms a frame for a few seconds, the world
  is drawn at 75% and then 55% of its usual pixels, and goes back once there is room. None of the situations
  above needed it. At 4K it took the outside view from 59 to 63 fps. `-NoAutoRes` turns it off, and
  test runs need `-AutoRes` to use it.

To find what something costs, `fs.Hide ActorClass 1 [ComponentName]` hides part of the scene while a
CSV profile runs.

**Earlier measurements.** Measured at 1080p with AI traffic on a KSFO take-off, 23 December 2026, on the development MacBook. The GPU
takes about 15 ms a frame and sets the frame rate, at a median near 62 fps. Shadow maps are the
largest part of it at 5 ms. The game thread is idle for most of each frame. With graphics off, the
flight model, systems, traffic and ATC together use under a tenth of a 60 fps frame, so moving
them to other threads would not raise the frame rate.

The stutters on the game thread came from scenery being made in one go, 240 ms at worst. The worst
game thread frame on the same departure is now 25 ms:

- `AFlightSimGameMode::BuildNextAirport` builds one neighbouring airport at a time. The sign legends
  wait until the camera is within 2 km of them, and a distant airport's buildings go in a frame
  later. KOAK, the largest, takes about 55 ms headless, and its "built in N ms" log line says where
  the time went.
- `ACityScenery` adds a loaded city tile one piece a frame.
- Every aircraft model is loaded at the start (about 150 ms), so AI traffic never waits on the disk.

`-LogHitches` logs each frame over 30 ms with its game, render, RHI and GPU times. Frames where all
four are short, or only render is long, were waiting on the GPU.

Take-offs also had a stall of about 100 ms. In each one the graphics memory reported by `ioreg` grew by
537 MB (512 MiB) in one step, and the GPU stopped until it was done. The step comes in every flight, so
the fix is to have it come while the world is still loading. Three settings do that:

- `r.Nanite=0` in `DefaultEngine.ini`. Only the tree crowns and light dots were built for Nanite, with
  80 and 20 triangles, and their ordinary versions have the same triangles.
- A terrain cache of 512 MB (`MaximumCachedBytes`), which was 1 GB.
- `r.Shadow.Virtual.MaxPhysicalPages=2048`, half the engine's 4096, which also saves 256 MB. The step
  now comes 5 to 6 s after the first frame, and at 4 s on a flight that starts in the air.

What asks for the memory is not known. It needs both the city and the shadows, because with either one
off there was no step after loading. Drawing the shadows in several passes, a smaller buffer for culled
instances, city tiles in 600 m cells and an early burst of extra trees or shadow redraws did not move it
into loading. If the stall comes back, look for that step first, because a change in graphics memory
use, up or down, can move it.

The smaller stutters of 30 to 75 ms were the render thread waiting for Cesium. Terrain tiles with water
had full tangents computed for them, which took up to 29 ms on one of the two background workers, and
the engine's shader work queued behind it. The water only needs one direction for its ripples, so
`tools/patch_cesium.py` now gives each tile a single one. This made the stall worse at first. It used
about 0.5 GB less graphics memory, which moved the step to just after lift-off until the shadow
pages were halved as well.

Three take-offs with both changes, alternating with three without, on 25 and 27 December 2026, had 0, 3
and 3 frames over 30 ms after the first 8 s. The ones without had 10, 7 and 11. The worst frame was
51 ms, where it had been 60 ms, and the frame rate was about 2 fps higher.

**Shadows** cost 4.3 ms of the frame until 24 December 2026. Nearly all of that comes from how far they
reach and how sharp they are. `DefaultEngine.ini` now draws them out to 5.2 km instead of 42 km, at half
the default sharpness, which
brings them to 2.3 ms. The median frame on a KSFO take-off went from 14.6 to 12.6 ms, about 68 to 79 fps
(two flights each, alternating). Beyond 5.2 km the ground still has the shading of its
slopes, but nothing casts a shadow on it, so there are no cast shadows on the ground above about
17,000 ft. Cascaded shadow maps cost 2.9 ms on the same take-off, and the coarse page, size
threshold and receiver mask settings made no real difference. When the sun is below about 20 degrees
the aircraft's long shadow showed the lower sharpness as saw teeth, so `ApplySun` brings the default
back by 8 degrees. That costs about 0.9 ms while the sun is low.

Checked in motion on 25 December 2026, frame by frame at a fixed 60 fps. On a fast take-off roll the
edge of the wing's shadow shimmers by about a pixel. It did so equally at the engine's default
sharpness, with no texel dither, and with 16 rays of 16 samples. Rendering at 100% resolution made it
only slightly finer. The likely cause is that the ground moves quickly under a shadow that stays still
on the screen, so TSR has no earlier frames to smooth its edge with. The cloud clips had no sudden
steps in brightness. To record such frames, use
`-benchmark -fps=60 -ExecAt="32:r.DumpingMovie 60"`, and make `-FlightTestSeconds` long enough that the
recording ends more than 25 s before it, because the test then moves the ailerons and later the rudder.

**Clouds** with `-Clouds=SCT035` took the frame to 21.8 ms (46 fps) until 25 December 2026. Of that, 7.5 ms
went on two maps, the clouds' shadow on the ground and the sky light they block. The shadow map now
covers 50 km each way with 256 pixels instead of 150 km with 512, at half the samples, and the sky light
map has half the pixels across. The two cost 1.5 ms and the frame takes 15.5 ms (65 fps). Beyond 50 km
the clouds cast no shadow on the ground.

`-ExecAt="25:stat unit|45:stat none"` runs console commands at those seconds since launch.
End a profile before the flight test quits, because the shutdown shows up as a 300 ms frame.
To profile a flight, add `-csvCaptureFrames=3500 -csvGpuStats` to a
graphical run. The CSV goes to `~/Library/Application Support/Epic/UnrealEngine/5.8/Saved/Profiling/CSV`.

`tools/suite.py --fast --jobs=3` runs the headless checks three at a time.

### The 737 and A320 overheads

The 737's and A320's overheads are working system panels, laid out like the real ones and
labelled as each type labels them. The 737 has landing, turnoff and taxi lights, the APU and
engine start, the exterior lights, electrical (BAT, GRD PWR, GEN 1, APU GEN, GEN 2), six fuel
pumps and crossfeed, wipers and signs, hydraulics (ENG 1, ELEC 2, ELEC 1, ENG 2), packs and
bleeds, anti-ice and the landing altitude, and on the aft overhead the IRS, EEC and emergency
lights. The A320 has EXT LT, APU MASTER SW and signs, wipers and anti-ice, ADIRS and oxygen,
ELEC, AIR COND and cabin pressurization, HYD (ENG 1 PUMP, ENG 2 PUMP, BLUE and YELLOW ELEC PUMP),
the six fuel pumps and X FEED, the engines, window heat, EVAC and CARGO SMOKE. The switches drive
the same systems model as the 777's under these labels (`FAircraftSystems::Find` maps them), so
the electrical, fuel, hydraulic, bleed and pressurization systems, their cautions and the failures
work on both types. Turning GEN 1 and GEN 2 off on the 737 gives ELEC GEN OFF cautions, for
example. A cold and dark start is still 777 only, because only its deck has the FUEL CONTROL
switches the start sequence needs.

## Other aircraft

`-Aircraft=777`, `737`, `A320` or `C172` (or the row of choices at the top of the start menu) picks
the aircraft. `FAircraftType` (`AircraftTypes.*`) holds each one's mesh, JSBSim model, where the
JSBSim frame sits in the mesh, flap detents, rotate and approach speeds, light and cabin window
positions, and its cockpit. The pawn applies it in BeginPlay before JSBSim loads. Each model is
built like the 777, by its own script from published drawings:

```bash
blender -b --factory-startup -P Aircraft/B737_800/build.py
blender -b --factory-startup -P Aircraft/A320_200/build.py
blender -b --factory-startup -P Aircraft/C172S/build.py
```

The paint is drawn by the same scripts (`livery.py`, `airliner_skin.py` and each `skin.py`), as base
colour, roughness and metal, and normal maps:

- The master material `M_AircraftPBR` has a clear coat over the paint, which mirrors the sky and the sun.
  Bare metal has none, and it wears off where the texture is rough, as on walkways and soot. After
  changing the master in `import_aircraft.py`, import one aircraft with `--rebuild-master` at the end
  of the script's arguments.
- `Gloss` (0.3 on the fuselage, engines and tail, `GLOSSY` in `kit.py`) is the least metal the body
  paint has. It trades some of the flat white for a reflection, so the body matches the wings. At
  0.4 and above a white aircraft turns to dark silver. The white itself reflects 59% of the light,
  because at 69% its own glare hid what it mirrored.
- The sky light's lower half shows sunlit ground (`ApplySun`). The captured sky has only near darkness
  below the horizon, so bellies, slats and engines used to mirror black. The colour is a fifth of the
  light falling on the ground, and follows the sun, the clouds and dusk. It also lights the undersides and shaded walls of everything else.
- `T_SkinRipple_N` is a tiling normal map of thin skin between frames, scaled to about a degree at most. It
  bends reflections a little, as real panels do.
- Airliner wings have a gloss grey edge, a darker, faintly metallic box between the spars, polished
  slats, dark gaps round the spoilers, and panels that differ slightly in shade (`wing_paint`).
- The C172 has rivet rows on its wing, tail and tail cone, and pressed beads on the flaps, ailerons,
  elevator and rudder.
- `r.SSR.Temporal=1` keeps screen-space reflections from looking grainy on the gloss.

Until 31 December 2026 none of the aircraft showed its roughness, metal or normal maps. The importer
changed copies of the mesh's material slots, so the meshes kept the FBX importer's plain materials.
It now reads the slots back and stops with an error if one kept a plain material. In four short
flights that alternated the old and new aircraft, the old averaged 70.7 fps and the new 71.1.

The models are then imported with `import_aircraft.py` to `/Game/Aircraft/B737_800`, `A320_200` and `C172S`. The
geometry and its sources are in `docs/737-800-geometry.md`, `docs/A320-200-geometry.md` and
`docs/C172S-geometry.md`. The flight models are JSBSim's own 737, A320 and c172p (GPL, from its
`aircraft` folder) with small changes marked in the files. The 737 outputs its flap angle in
degrees, and the 737's and A320's nose gear moved to the 3D models' wheelbases. The A320's and the
C172's nose gear also sits level with the mains, as the models do.

- **737-800.** Flaps 1, 2, 5, 10, 15, 25, 30 and 40, CFM56-7B engines, rotate at 145 kt and
  approach at 145 kt. The flight deck has the stacked upper and lower centre displays, the 737's
  glareshield and two-panel overhead, and a pedestal with the CDUs, trim wheels and start levers.
- **A320-200.** Flaps as CONF 1+F, 2, 3 and FULL (10, 15, 20 and 40 degrees), side sticks
  instead of yokes, rotate at 145 kt and approach at 140 kt. The flight deck has six displays on
  three panel blocks, the FCU, and a pedestal with the two MCDUs ahead of the thrust levers.
- **C172S.** A G1000 cabin with the PFD in front of the left seat, the audio panel, and the MFD
  right of the centreline, standby instruments and the autopilot under them, push-pull yokes,
  throttle and mixture knobs, the flap switch, and the trim wheel and fuel selector on the floor. The outside model stays visible from inside with its own cabin parts hidden, so the
  cowling, propeller, wing and struts show. The HUD gauge reads engine rpm as a share of 2,700, and
  the synth plays a flat-four engine instead of fans. Flaps 10, 20 and 30, rotate at 55 kt and
  approach at 65 kt.

Test runs take off with all three and fly a 5 nm ILS approach on the autopilot. The 737 and the
C172 hold the glideslope. The A320 used to dive below it with the elevator at full nose-up,
because JSBSim's A320 had only 25 degrees of up elevator and summed the pitch trim into the
elevator's own clip, so trim added nothing. It now has the real 30 up and 17 down, and a trimmable
horizontal stabiliser (13.5 degrees nose up to 4 down) worked by the pitch trim, which the game
trims automatically in flight as Airbus fly-by-wire does. It flies the glideslope and autolands. All of them bank
a little right just after lift-off, the 737 most (about 15 degrees hands off).

| 737-800 from the chase camera | 737-800 pedestal |
| --- | --- |
| ![](screens/b737_chase.png) | ![](screens/b737_cockpit.png) |

| A320 pedestal and centre panel | |
| --- | --- |
| ![](screens/a320_cockpit.png) | |

| C172S on 28L | C172S cabin |
| --- | --- |
| ![](screens/c172_chase.png) | ![](screens/c172_cockpit.png) |

## Panels

`SFlightPanels` (`FlightPanels.*`) puts a column of buttons down the left edge in flight. Each
opens a panel beside it, and clicking it again closes it. The cursor stays on screen for them.
The mouse turns the camera only while the right button is held, and the keys keep flying the
aircraft after a click.

- **ATC** has the last ten radio calls, a button for the next request (the same as C) and the ATIS.
- **Nav** takes a route and cruise level and loads them in flight, then lists the waypoints with
  distances and altitudes, the top of descent, and LNAV, VNAV and APP buttons.
- **Autopilot** turns it on and off and has buttons for the heading, altitude and speed targets.
- **Aircraft** has the gear, flaps, speedbrake, spoiler arming, autobrake, parking brake, tug,
  landing lights, camera and a button that centres the controls.
- **Location** shows the position, height, heading, ground speed and nearest airport, and can
  start again at another airport, runway or gate and time.
- **Map** turns the map on and off, switches to a big map in the middle of the screen and sets
  its range. It can also plan the taxi route, and opens the world map.

The **world map** (F9, or the button in the Map and Flight panels) fills the screen beside the
panel buttons. It is north-up Mercator: drag to move it, scroll to zoom about the cursor, and
double-click or Follow aircraft to keep the aircraft in the middle. It draws a latitude and
longitude grid, and the 10,600 airports of the runway database as dots, which is enough to trace
the continents. The long-runway airports get their names as you zoom in. The planned route is
drawn as great-circle legs (the active one brighter) with the departure and destination airports,
along with the track flown and the aircraft. A readout gives the position, altitude, ground speed,
next waypoint, distance to go and time at the present speed. Whole route fits the trip on screen.
`-WorldMap` opens it at the start. The widget is `SWorldMap` (`WorldMap.*`).
- **Options** has the volume, pause, simulation rate, key list and the start menu.

The layout borrows the toolbar-and-panels idea that browser flight sims such as GeoFS use. The
look and the code are this project's own. `-Panel=Nav` opens a panel at the start (for
screenshots), `-BigMap` starts with the big map, and `-NoPanels` leaves the panels out.

| Nav panel with a route | Aircraft panel |
| --- | --- |
| ![](screens/panel_nav.png) | ![](screens/panel_aircraft.png) |

## Joysticks, throttles and rudder pedals

`FFlightJoystick` (`FlightJoystick.*`) reads every HID joystick, throttle quadrant, rudder pedal set
and multi-axis controller through IOKit on its own thread. Pitch, roll, rudder, throttle and the two
toe brakes each bind to any axis with invert, a deadzone and a response curve, and six buttons bind
to gear, flaps up and down, speedbrake, brakes and autopilot disconnect. A new device binds itself
the usual way (pedals to rudder and toe brakes, a throttle to the throttle, a stick to pitch and roll).
The Controls panel on the left shows each axis live, with Bind (move the axis you want within 8 s),
Invert, Dead %, Curve and Clear. Bindings are saved in `Game/Saved/Controls.json`. The throttle axis
only takes over once it moves, so the keys still work with a quadrant plugged in. `-FakeJoystick`
adds a test stick that sweeps its axes, and `-Panel=Controls` opens the panel at start.

![The Controls panel with the test stick bound](screens/controls_panel.png)

## Sound

`UFlightSoundComponent` (`Game/Source/FlightSim/FlightSound.*`) makes the aircraft's sound from
oscillators and filtered noise, with no recordings. Its balance was tuned against spectrograms and
band levels of GE90 start and take-off recordings (analysed only). Each engine's loudest part at
start and idle is the fan's moan, resonant noise round its blade-passing frequency (22 blades on the
GE90, so it climbs from about 100 Hz to 240 Hz at idle and sits near 770 Hz at take-off thrust), with
a second harmonic. Light-off brings a deep roar that fades over about 10 s, the starter and core
whines are 30 to 40 dB down, and a sub-70 Hz rumble swells and fades with thrust. In the cockpit or
the cabin the whole mix is muffled by a 240 Hz filter. Above 85% N1 it adds the buzz-saw tones of the fan tips, and its roar opens up
with thrust and gets louder with the reversers out. The left engine sits a little to the left. Wind
noise rises with airspeed, the wheels rumble on the runway with the odd bump, the gear and flap
motors hum while they move, and touchdown gives a thump that is stronger the harder the landing.
Pausing mutes it. `-Volume=0.5` sets the level (0 to 2), and `-nosound` turns it off.

`-SoundTest` renders about 60 s of it (a 40 s start from cold, then from the cabin idle, take-off roll, climb with the gear coming up, cruise, the
approach with the gear going down, and a 400 fpm touchdown with reversers) to
`Game/Saved/SoundTest.wav` without needing an audio device. Its band levels (40-150, 150-400,
400-1000 and 1000-4000 Hz) read 0, -9, -19 and -21 dB at light-off against 0, -8, -21 and -27 dB in a
recording, and 0, -8, -14 and -20 dB for the cabin take-off against 0, -5, -15 and -22 dB.

## Runway condition, seasons, low fog, obstacles and landmarks

**Wet, snow and ice.** The runways' condition comes from the weather. Rain, drizzle, showers or
thunderstorms in `-Precip=` (the live METAR fills it) make them wet. Snow, snow grains or ice
pellets cover them, and freezing rain or drizzle glazes them with ice. `-RunwayCondition=dry|wet|snow|ice`
sets it directly. JSBSim's ground friction factor drops to 0.6 when wet, 0.35 on snow and 0.15
on ice, and snow also doubles the rolling drag. In the rejected take-off test the 777 stopped in
1,142 m dry, 1,352 m wet and 1,578 m on snow. The ATIS adds "runway condition wet, braking action
good to medium", and the landing clearance passes on the braking action. The pavement material
has `Wet` and `Snow` parameters. Wet pavement is darker and glossy, with shinier puddles, and
snow covers it in patches. `Game/Scripts/make_pavement_material.py` makes the material. These
parameters have not been seen on screen yet, because the Metal toolchain is missing.

**Tree shapes.** A crown is a lumpy 80-triangle ball and a conifer is a cone, and `M_Foliage` cuts
them into trees. Leaves get ragged edges and gaps, conifers hang in tiers, and north or south of 39
degrees bare winter trees are open twigs. Far off, the grain coarsens to the size of the pixels so
it doesn't shimmer. Flying out of Trenton and New Haven it costs about 3 to 5 fps of 75 to 80.
Moving the surface in the material as well cost about 20, so the lumps are in the mesh.

**Seasons.** The broadleaf trees take their colour from the date and the departure airport's
latitude. They are spring green, summer green, autumn colours or bare brown branches, and the
change comes about two days earlier in autumn (and later in spring) for each degree further
north. The southern hemisphere runs half a year apart. The tropics stay green, and 25 to 45
degrees turn part way. With snow falling the trees, conifers included, are dusted white. The log
line `CITY trees:` gives the season picked.

**Low fog.** `-GroundFog=D` lays a fog layer D metres deep at the runway's height. It grows
denser below that height, so the bay and the low valleys fill first. The live METAR sets it for
shallow, patchy or partial fog (MIFG, BCFG, PRFG, 30 m) and for mist (BR, 80 m). It also comes by
itself on about one calm, clear morning in three, between 4 and 9 local time, the same for a
given airport and day. `-NoGroundFog` turns that off.

**AI traffic lights.** The AI aircraft have nav lights, red beacons from start-up to parking,
and strobes on the runway and in the air, at the same rates as the player's aircraft. At night
their cabin windows are lit as well.

**Apron traffic.** Tugs with baggage carts, fuel and catering trucks drive the service road in
front of the stands. They go from each stand to a neighbouring one, sometimes stopping a while,
and wait when the player's aircraft is in the way. KSFO gets five of them. `-NoApronTraffic`
leaves them out. Every stand, the vector tile stand-ins included, has its lead-in line and stop
bars, and the log counts them.

**Obstacles.** Radio masts, communication towers, chimneys and wind turbines within 15 km of the
departure airport come from OpenStreetMap and are cached under `Saved/OsmCache/Obstacles`. Each
is built at its tagged height. Without a height tag, a guyed lattice mast is taken as 100 m, other
radio masts as 35 m and chimneys as 40 m. Floodlight masts are left out. Anything over 60 m is
banded orange and white, and anything over 45 m has a steady red light on top at night. From
150 m the top light flashes 30 times a minute and there is a steady light half way up, and wind
turbines all flash together. Control towers that the map doesn't tag as buildings, such as the
one at SFO, arrive with this data and are drawn in the same style as the airports' own.
KSFO has 56 obstacles in all. `-NoObstacles` leaves them out.

**Landmarks.** The Golden Gate Bridge is built from boxes at its real size, with the tower and
anchorage positions taken from OpenStreetMap. It has 227 m towers 1,283 m apart, the deck 67 m
above the water, the main cables, a suspender every 15 m and red lights on the tower tops at
night, all in International Orange. It appears when the flight starts within 100 km of it.
`-NoLandmarks` leaves it out.

## AI traffic

`ATrafficActor` (`Game/Source/FlightSim/Traffic.*`) runs AI aircraft at the departure airport. Each
gate departure and arrival is the type that fits its stand (a 777 at most code E and F stands, a
737 or A320 elsewhere), and about a quarter of the taxiing departures and a fifth of the arrivals
are C172s. The Cessnas use N-numbers, spoken as "Cessna" and the registration, and the arrivals
among them do touch-and-goes instead of taxiing in. Every type uses its own rotation, approach and
climb speeds. They follow scripted paths instead of JSBSim, so each costs about as much as a parked one. They use the
runway parallel to the player's departure runway when there is one (28R when you leave from 28L at
SFO), so they don't land on top of you.

- Departures wait at a free gate with their turnaround under way, then the trucks leave, the bridge
  pulls back and a tug pushes them back 60 m, start up for 20 s, then taxi at up to 20 kt along
  OpenStreetMap's taxiways. They slow to 8 kt for turns and stop at the hold-short line. Tower clears
  them once the runway is clear, with no arrival inside 7 km and nobody else on it, the player
  included. They roll at 2 m/s², rotate at about 150 kt, retract the gear and climb out at 2,000 fpm
  until they are 22 km past the runway.
- Arrivals start 8 nm out on a 3 degree glide path at 140 kt, flare at 9 m and touch down about
  500 m past the threshold. They brake to taxi speed and taxi to a free gate, where the bridge docks
  and the vehicles come out to them. After 2.5 to 4 minutes they become a departure from that
  gate.
- A taxiing aircraft stops for anyone within 75 m ahead of it, the player too. If two meet nose to
  nose, one goes ahead after 30 s.
- Ground and tower call them on the radio with the same voice as your controllers. The pilots read
  back in other voices, and the HUD queues every transmission so no two talk at once.
- The map shows them as cyan arrows with their callsigns and, in the air, their height in hundreds
  of feet.

The first departure starts already taxiing, 300 m from the hold-short line, so the first take-off
comes within two minutes. After that there is a departure every 90 to 150 s and an arrival every
120 to 180 s, with at most seven aircraft at once. The airlines are made up. `-NoTraffic` turns
the traffic off, `-NoTrafficRadio` keeps it off the radio, and `-TrafficSeed=` repeats the same
callsigns and gates. The log gets a `TRAFFIC` line for each aircraft every 30 s.

![An AI 777 rotating off 28R, seen from 28L](screens/ai_departure_28r.png)

## Cesium for Unreal

Cesium for Unreal 2.32.0 (the UE 5.8 build) is not in git because it unpacks to 5.6 GB. Install it with

```bash
tools/install_cesium.sh
```

which downloads the 1.2 GB release zip from GitHub, checks its SHA-256 against the one GitHub
publishes, unpacks it into `Game/Plugins/CesiumForUnreal` and applies `tools/patch_cesium.py`.
Unreal compiles plugins that live in a project, and one Cesium editor file fails under Xcode 27's
`-Werror,-Wuninitialized`; three lines of the patch
fix that and change no behaviour. The rest of it makes terrain tiles with water load faster (see
Performance).

`Game/Scripts/make_ksfo_level.py` builds `/Game/Maps/KSFO` (the startup map): a Cesium
georeference on the threshold of runway 28L at San Francisco, Epic's georeference at the same
origin, a sun and sky, Cesium World Terrain, Google Photorealistic 3D Tiles and the 777. Run the
aircraft import and `Game/Scripts/make_materials.py` (the runways' vertex colour material and the airport light material) first.
The two tilesets stream from Cesium ion, which needs an access token. Without one the game uses the
open world above. To use ion, open the Cesium panel in the editor and press Connect, or paste a
token in Project Settings > Plugins > Cesium.
The Google tiles also need adding to your ion account from its Asset Depot (asset 2275207).

## Licences

- JSBSim: LGPL-2.1, linked dynamically.
- JSBSim's Unreal plugin (`Game/Plugins/JSBSimFlightDynamicsModel`): MIT, with our changes marked
  `FlightSim` in the source.
- Cesium for Unreal: Apache-2.0.
- Unreal Engine: Epic's EULA.
- Aircraft models and textures: made here, from published dimensions.
- Flight models: JSBSim's aircraft files and our 777-300ER, all treated as GPL-2.0-or-later. The
  licence text is in `FDM/COPYING`, and `FDM/README.md` lists where each file came from and how its
  changes are marked.
- Live weather: METAR reports from the US National Weather Service's aviationweather.gov, US
  government data in the public domain. The game asks for one airport at a time, caches the answer
  for 30 minutes and names itself with a plain User-Agent, as the service asks.
- Boeing's airport planning documents and other published dimensions: used for measurements only.
  No drawing or text from them is copied into the project.
- Airports and navaids: OurAirports, public domain.
- Sound: synthesized in code, no recordings.
- Geoid: EGM96 from the US National Geospatial-Intelligence Agency, public domain, read from the
  copy in macOS's GeoServices framework.
- Terrain: AWS Terrain Tiles (Mapzen terrarium), open data built from SRTM, GMTED, ETOPO1 and
  others; see the dataset's attribution page.
- Taxiways and aprons: © OpenStreetMap contributors, under the Open Database License (ODbL). The
  cached copies in `Game/Saved` stay local and aren't committed.
- Imagery: Esri World Imagery (Esri, Maxar, Earthstar Geographics), under Esri's terms of use,
  which require the credit the HUD shows. Read them again before any public or commercial release.
- Imagery with `-OpenImagery`, in the US: USGS The National Map (USGSImageryOnly), public domain.
- Imagery with `-OpenImagery`, elsewhere: Sentinel-2 cloudless 2016, "EOxCloudless https://cloudless.eox.at by EOX IT
  Services GmbH (contains modified Copernicus Sentinel data 2016)", CC BY 4.0. Its colours are
  brightened a little here to sit beside the aerial photos. The mosaics for later years don't allow
  commercial use, so keep to 2016 unless that is settled.
- Cesium World Terrain and Google Photorealistic 3D Tiles, when an ion token is set: the Cesium ion
  and Google Map Tiles terms, with the credits Cesium for Unreal shows on screen.
