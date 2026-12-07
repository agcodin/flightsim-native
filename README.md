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
- `Game/`: the Unreal 5.8 project (`FlightSim.uproject`) with the JSBSim plugin in `Game/Plugins`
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
`break` statements removed so it compiles with Xcode 27's warnings-as-errors.

## Importing an aircraft into Unreal

```bash
"/Users/Shared/Epic Games/UE_5.8/Engine/Binaries/Mac/UnrealEditor-Cmd" "$PWD/Game/FlightSim.uproject" -run=pythonscript \
  -script="$PWD/Game/Scripts/import_aircraft.py $PWD/Aircraft/B777_300ER/out/B777_300ER.fbx /Game/Aircraft/B777_300ER" -unattended -NullRHI
```

This brings in the skeletal mesh, skeleton, materials, the fuselage texture and the clips (as
`AS_Flaps`, `AS_Gear` and `AS_Spoilers`). The mesh lands in centimetres with the nose at the origin
and the aircraft facing +X. The imported assets are not in git, so run this after a fresh clone.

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
georeference on the threshold of runway 28L at San Francisco, a sun and sky, Cesium World Terrain,
Google Photorealistic 3D Tiles and the 777. Run the aircraft import first. The two tilesets stream
from Cesium ion and stay empty until the project has a Cesium ion access token: open the Cesium
panel in the editor and press Connect, or paste a token in Project Settings > Plugins > Cesium.
The Google tiles also need adding to your ion account from its Asset Depot (asset 2275207).

## Licences

- JSBSim: LGPL-2.1, linked dynamically.
- Cesium for Unreal: Apache-2.0.
- Unreal Engine: Epic's EULA.
- Aircraft models and textures: made here.
