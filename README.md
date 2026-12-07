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
- `Game/`: the Unreal project (created once UE 5.8 is installed)

## Building the 777 model

```bash
blender -b --factory-startup -P Aircraft/B777_300ER/build.py
blender -b Aircraft/B777_300ER/out/B777_300ER.blend -P Aircraft/render.py -- Aircraft/B777_300ER/renders
```

The first writes `Aircraft/B777_300ER/out/B777_300ER.fbx` (skeletal mesh for Unreal), a `.glb`, the
`.blend` and the fuselage textures. The second renders side, top and front orthographic views and
close-ups into `renders/`.

Frame used in the build scripts: x aft from the nose tip, y right, z up from the ground at a typical
static weight, metres. Each moving part rides on its own bone, with the bone head on the hinge and
the bone along the hinge axis.

## Building JSBSim for Unreal

```bash
cd ThirdParty/jsbsim && mkdir -p build && cd build
cmake -DBUILD_SHARED_LIBS=ON -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 -DBUILD_PYTHON_MODULE=OFF -DBUILD_DOCS=OFF ..
make -j12 libJSBSim
```

Then copy the headers and `libJSBSim*.dylib` into `UnrealEngine/Plugins/JSBSimFlightDynamicsModel/Source/ThirdParty/JSBSim/`
as JSBSim's `JSBSimForUnrealMac.sh` does.

## Licences

- JSBSim: LGPL-2.1, linked dynamically.
- Cesium for Unreal: Apache-2.0.
- Unreal Engine: Epic's EULA.
- Aircraft models and textures: made here.
