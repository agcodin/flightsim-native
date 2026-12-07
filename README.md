# FlightSim Native

A desktop flight simulator built on Unreal Engine 5.8, with Cesium for Unreal streaming the globe
(terrain, imagery, Google Photorealistic 3D Tiles) and JSBSim flying the aircraft. It is the
successor to the browser sim in `~/flightsim`, which stays as it is.

Every aircraft model here is built from published dimensions by our own Blender scripts, so no
third-party 3D model licence applies. The first is the Boeing 777-300ER.

## Layout

- `Aircraft/kit.py`: Blender helpers (lofts, revolves, airfoils, PBR materials, a bone per moving part, FBX/GLB export)
- `Aircraft/render.py`: orthographic and close-up preview renders for checking a model against drawings
- `Aircraft/B777_300ER/build.py`: the 777-300ER, all numbers in one parameter block
- `docs/777-300ER-geometry.md`: the published dimensions the model uses, with sources
- `FDM/`: JSBSim aircraft, engine and system files (the 777 flight model is adapted from JSBSim's 787-8, LGPL-2.1)
- `ThirdParty/jsbsim/`: JSBSim source, built as a native library for its Unreal plugin
- `Game/`: the Unreal 5.8 project (`FlightSim.uproject`) with the JSBSim plugin in `Game/Plugins` and the aircraft pawn in `Game/Source/FlightSim`
- `tools/stage_jsbsim.sh`: copies JSBSim's headers, library and our `FDM/` files into the plugin
- `tools/install_cesium.sh`: downloads, checks and unpacks Cesium for Unreal into `Game/Plugins`, with the Xcode 27 fix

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
changed as described under Flying the 777.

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
| Chase / nose camera | V | |
| Look around, zoom | mouse with the right button held, mouse wheel | right stick |

`AFlightSimHUD` draws a primary flight display in the lower left (attitude with pitch ladder and
bank scale, speed and altitude tapes, vertical speed and heading) and an engine and configuration
panel in the lower right (N1, thrust levers, flaps, gear, speedbrake, parking brake).

The pedals steer the nosewheel through its full 70° only up to 10 kt, fading to 7° by 40 kt, so
taxiing turns tightly and the take-off roll doesn't swerve. The plugin's steering command is now its
own (`Commands.Steer`) instead of the rudder's, so the game can scale it. The reversers turn each
engine's thrust 2 rad, which gives 42% of forward thrust backwards.

The FDM's structural frame is offset to our mesh in the pawn (`StructuralFrameOrigin`), and its
gear contact points and engines are moved to our model's wheelbase, track and engine positions.
Weights and thrust already match the 777-300ER: 370,000 lb empty, 145.5 t of fuel capacity and
115,300 lbf per GE90-115B.

JSBSim's plugin places the aircraft through Epic's GeoReferencingSystem, so the KSFO level has one
with the same origin as the Cesium georeference. `make_ksfo_level.py` checks that both map Unreal
points to the same ECEF position. JSBSim's altitude is height above the WGS84 ellipsoid, so the
readout subtracts the geoid height at the origin (`GeoidHeightM`, -32 m at San Francisco). The plugin
counted any negative altitude as a crash, which ended every flight at SFO on the first frame, so
`JSBSimMovementComponent.cpp` now checks only height above ground.

JSBSim finds the ground with line traces. Until Cesium's tiles stream in there is nothing to hit, so
the level has an invisible 8 km slab at the runway's height around the airport.

A headless check flies a scripted take-off from 28L and logs the state once a second:

```bash
"/Users/Shared/Epic Games/UE_5.8/Engine/Binaries/Mac/UnrealEditor-Cmd" "$PWD/Game/FlightSim.uproject" /Game/Maps/KSFO \
  -game -NullRHI -unattended -nosound -FlightTest -FlightTestSeconds=100 -benchmark -fps=60
grep "TEST t\|BONES" ~/Library/Logs/FlightSim/FlightSim.log
```

It holds the brakes off, sets flaps 5 and full thrust, keeps the runway heading with the rudder,
rotates at 155 kt, raises the gear once climbing, then puts in right aileron and right rudder near
the end to check their directions. Add `-FlightTestShots` (without `-NullRHI`) for a screenshot every
6 s, or `-FlightTestRTO` for a rejected take-off from 120 kt with full brakes, speedbrake and
reversers, which logs the stopping distance (about 1,140 m from brake release).

Without anyone on the rudder the inherited FDM can wander a few degrees off the runway heading above
120 kt, depending on frame rate. Its ground handling needs tuning.

Rendering needs Xcode's Metal toolchain (839 MB from Apple), which Xcode 27 no longer installs by
default: `xcodebuild -downloadComponent MetalToolchain`. Screenshots land in
`Game/Saved/Screenshots/MacEditor`.

## Cesium for Unreal

Cesium for Unreal 2.32.0 (the UE 5.8 build) is not in git because it unpacks to 5.6 GB. Install it with

```bash
tools/install_cesium.sh
```

which downloads the 1.2 GB release zip from GitHub, checks its SHA-256 against the one GitHub
publishes, unpacks it into `Game/Plugins/CesiumForUnreal` and applies `tools/patch_cesium.py`.
Unreal compiles plugins that live in a project, and one Cesium editor file fails under Xcode 27's
`-Werror,-Wuninitialized`; the patch is three lines and changes no behaviour.

`Game/Scripts/make_ksfo_level.py` builds `/Game/Maps/KSFO` (the startup map): a Cesium
georeference on the threshold of runway 28L at San Francisco, Epic's georeference at the same
origin, a sun and sky, Cesium World Terrain, Google Photorealistic 3D Tiles, a collision floor and
the 777, ready to fly. Run the aircraft import first. The two tilesets stream
from Cesium ion and stay empty until the project has a Cesium ion access token: open the Cesium
panel in the editor and press Connect, or paste a token in Project Settings > Plugins > Cesium.
The Google tiles also need adding to your ion account from its Asset Depot (asset 2275207).

## Licences

- JSBSim: LGPL-2.1, linked dynamically.
- Cesium for Unreal: Apache-2.0.
- Unreal Engine: Epic's EULA.
- Aircraft models and textures: made here.
