# Making FlightSim look more like MSFS

Written 2026-12-11. This compares what Microsoft Flight Simulator does with what our game does now, and lists the changes in the order I'd make them. Baseline pictures came from a 777 departure out of KSFO at 16:00 with scattered clouds at 4,000 ft.

## What MSFS does

- **Photogrammetry cities.** Big cities are full 3D meshes built from aerial photos, streamed from Azure. Outside them, "autogen" places buildings and trees, and machine learning trained on map data decides where. ([MSFS Addons deep dive](https://msfsaddons.com/2024/09/19/microsoft-flight-simulator-2024-fully-detailed-a-comprehensive-look-at-the-next-gen-sim/), [80.lv](https://80.lv/articles/microsoft-flight-simulator-2020-redefining-game-production/), [Asobo terrain talk at GDC](https://80.lv/articles/gdc-designing-the-terrain-system-of-flight-simulator))
- **Ray-marched volumetric clouds.** The clouds are 3D density fields lit by the sun, so each layer catches a different color at sunset and throws real shadows. Weather data comes from Meteoblue. ([MSFS Addons](https://msfsaddons.com/2024/09/19/microsoft-flight-simulator-2024-fully-detailed-a-comprehensive-look-at-the-next-gen-sim/), [PC Gamer](https://www.pcgamer.com/flight-simulators-volumetric-clouds-are-stunning-in-new-images-and-in-motion))
- **Photometric lighting.** Every light, from the sun down to a taxiway lamp, has a real brightness and colour temperature, and the camera exposure covers the whole range from noon to night. ([MSFS Addons](https://msfsaddons.com/2024/09/19/microsoft-flight-simulator-2024-fully-detailed-a-comprehensive-look-at-the-next-gen-sim/))
- **Detailed surfaces.** Runways have tire marks, patches and wear, water has moving waves that reflect the sky and the sun, and aircraft paint has panel lines, decals and a glossy clear coat.

Unreal's Sky Atmosphere and Volumetric Cloud come from the same research line as the physically based sky most sims use today ([Hillaire, SIGGRAPH 2016](https://www.ea.com/frostbite/news/physically-based-sky-atmosphere-and-cloud-rendering)), and we already use both ([Epic docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/volumetric-cloud-component-in-unreal-engine)). The gap is mostly content and tuning, not the engine.

## Where ours falls short (from the baseline shots)

1. **Aircraft paint looks like plastic.** The 777 is flat white with no panel lines, no reflections of the sky, and no dirt or shading where parts meet.
2. **Runway is one flat grey.** There are no tire marks, joints, patches or darker centre line, and motion blur smears the ground on the takeoff roll.
3. **Water is a flat teal sheet.** It has no waves, no sky reflection and no sun glint, which MSFS gets a lot from.
4. **Buildings are grey boxes.** They hide the rooftops in the aerial imagery and all share one colour, so the city reads as a grey carpet.
5. **Haze is milky.** The far distance goes white instead of the blue-grey of real air, and the clouds look soft and smeared with no crisp cumulus tops.
6. **No photogrammetry.** Downtown SF is boxes on a flat photo, not real shapes.

## Plan, cheapest and biggest win first

1. **Tune the look (small).** Less motion blur, a bluer and thinner haze, stronger contrast in the tone curve, and sharper anti-aliasing. One afternoon.
2. **Water shader (medium).** Find water from the terrain and OpenStreetMap coast data, then draw it with animated normal-mapped waves, sky reflection, a sun glint and a Fresnel fade to the shore colour.
3. **Buildings (medium).** Take each roof's colour from the aerial photo under it, add procedural window rows and floor bands on the walls, and vary the materials by building type. Night windows already exist and would stay.
4. **Runways and taxiways (medium).** Layer in asphalt and concrete detail, slab joints, rubber marks in the touchdown zones, and patched areas, all procedural so nothing is copied.
5. **Clouds (medium).** Write our own cloud material with cumulus towers, flat stratus and wispy cirrus, and drive it from live METAR by default so the sky is never empty.
6. **Aircraft paint (medium to large).** Bake panel lines, ambient occlusion and a normal map in Blender, and give the paint a clear coat so it reflects the sky. Add a simple livery.
7. **Photogrammetry (largest, needs you).** Google's Photorealistic 3D Tiles stream real 3D cities into Cesium for Unreal ([Cesium guide](https://cesium.com/learn/unreal/unreal-photorealistic-3d-tiles/), [Google docs](https://developers.google.com/maps/documentation/tile/3d-tiles)). It needs a Google Cloud project with billing and a Map Tiles API key, which you'd have to set up yourself because I can't create accounts. The tiles would also need cutouts around our airports so our own runways and gates stay on top.
