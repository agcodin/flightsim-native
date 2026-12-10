# Cessna 172S Skyhawk exterior geometry spec

Reference data for the procedural Blender build in `Aircraft/C172S/build.py`. Compiled 2026-12-10.

## 0. Conventions and how to read this file

**Build frame (used for every position below unless marked "drawing frame"):**

- **x** is in metres, measured aft from the spinner tip (spinner tip is x = 0).
- **y** is in metres, positive to the aircraft's right, measured from the centreline.
- **z** is in metres, measured up from the ground plane. The tyres touch z = 0 at typical static weight.
- Angles are in degrees. FS is Cessna's fuselage station in inches, where FS 0 is the front face of the firewall (the POH datum).

**Drawing frame and pitch correction.** Most shapes were measured on the POH figure 1-1 side view at 0.003833 m per pixel, with the spinner tip at z 1.41. In that drawing the propeller clears the ground by about 0.40 m, while the POH prints 11.25 in (0.286 m). The drawing aircraft therefore sits about 3.2° nose-up compared with the published static attitude, which also explains why its fin comes out 0.35 m lower than the 8 ft 11 in maximum height. The build measures everything in the drawing frame, then rotates the whole airframe 3.211° nose-down about the main-wheel contact point (x 2.80 in the drawing) so the hub sits at 0.286 + 0.965 = 1.251 m. It finally shifts it 0.075 m aft so the spinner tip lands back on x 0. The propeller, spinner and gear are built straight in the build frame from their published sizes.

**Source tags:**

- **[POH]** Cessna Model 172S Pilot's Operating Handbook (Information Manual), section 1 figure 1-1 "Three View, Normal Ground Attitude" and its dimension notes, section 2 propeller data, section 6 cabin and loading figures and the equipment list. Two public copies were read (text and figures) and gave the same numbers. https://www.befa.org/wp-content/uploads/2019/12/POH-Cessna-172S.pdf and https://www.doylestownairport.com/wp-content/uploads/2023/01/N793SP-POH.pdf
- **[POH-dwg]** A measurement I took from the POH figure 1-1 raster (side, top and front views) or from the section 6 cabin and weighing figures. The scale comes from the printed 27 ft 2 in length and 36 ft 1 in span. The side view reproduces the 65 in wheelbase within 1 cm. Expect about ±3 cm on these values.
- **[TX]** Textron Aviation Cessna Skyhawk product page (length, height, span, wing area, cabin size). https://cessna.txtav.com/piston/cessna-skyhawk
- **[W]** Wikipedia, "Cessna 172" (specifications, NACA 2412 airfoil, aspect ratio). https://en.wikipedia.org/wiki/Cessna_172
- **[TCDS]** Control-surface travel from FAA type certificate data sheet 3A12, as quoted by simtuts. https://simtuts.com/type-rating/c172/airframe-and-flight-controls
- **[NACA]** The NACA 4-digit equations for the 2412 section (2% camber at 40% chord, 12% thick), as used in `naca4()`.
- **EST** marks my own estimate, with the reasoning next to it.

No third-party 3D model was opened or used.

---

## 1. Overall dimensions

| Item | Published | As built | Source |
|---|---|---|---|
| Overall length (spinner tip to rudder TE) | 27 ft 2 in = 8.28 m | 8.229 m | [POH], [TX] |
| Wingspan (over the tip strobes) | 36 ft 1 in = 11.00 m | 10.998 m | [POH], [TX] |
| Height, maximum (fin top with beacon) | 8 ft 11 in = 2.72 m | 2.637 m | [POH] "MAX", [TX] |
| Wheelbase | 65 in = 1.651 m | 1.651 m | [POH] |
| Horizontal tail span | 11 ft 4 in = 3.454 m | 3.454 m | [POH] |
| Propeller ground clearance | 11.25 in = 0.286 m | 0.286 m | [POH] |
| Propeller diameter | 76 in = 1.930 m (McCauley 1A170E/JHA7660, two blades, 60 in pitch) | 1.930 m | [POH] |
| Wing area | 174 ft² = 16.2 m² | about 16.2 m² (constant chord inboard, taper outboard) | [POH], [TX] |
| Aspect ratio | 7.32 | consistent with span and area | [W] |
| Main gear track | not printed | 2.57 m | [POH-dwg] front view |

## 2. Fuselage

### 2.1 Stations

| Item | FS (in) | Build x (m) | Source |
|---|---|---|---|
| Firewall front face (datum) | 0 | 1.351 | [POH] |
| Spinner tip | about -51.6 | 0 | [POH-dwg] weighing figure |
| Instrument panel face | about 20 | 1.83 to 1.86 | EST from the [POH] section 6 cabin figure |
| Pilot and front passenger C.G. | 37 (range 34 to 46) | 2.29 | [POH] loading arrangements |
| Pilot eye point used | 40 | 2.327 | EST (seat C.G. plus 3 in) |
| Rear seat C.G. | 73 | 3.20 | [POH] |
| Baggage area | 82 to 142 | 3.43 to 4.96 | [POH] |
| Wing MAC | LEMAC 25.90, MAC 58.80 | 2.01, 1.49 m chord | [POH] weight and balance |

### 2.2 Cabin

| Item | Value | Source |
|---|---|---|
| Cabin height (floor to headliner) | 41 / 48 / 43 / 34 in at successive stations | [POH] section 6 cabin figure |
| Cabin width | 39.5 / 37.5 / 38.5 / 35 in | [POH] section 6 |
| Cabin height and width (summary) | 48 in high, 40 in wide, 11 ft 10 in long | [TX] |
| Cabin door opening | 32 in wide, 40.5 in high | [POH] section 6 |
| Baggage door opening | about 37 in by 39 in envelope figure (drawn smaller on the skin) | [POH] section 6, EST |

The hull is a superellipse loft. Its top, bottom and half-width tables come from the POH side and top views, with the cabin width held to the published 40 in inside plus skin. Windows (windshield, rear window, door windows, aft side windows) are cut from the hull along outlines traced on the side view.

### 2.3 Cross-sections (build frame, from the built mesh)

| x | top z | bottom z | half width |
|---|---|---|---|
| 0.00 | 1.251 | 1.251 | 0.000 |
| 0.25 | 1.394 | 1.108 | 0.143 |
| 0.50 | 1.391 | 0.867 | 0.395 |
| 0.75 | 1.440 | 0.642 | 0.449 |
| 1.00 | 1.469 | 0.553 | 0.483 |
| 1.25 | 1.486 | 0.502 | 0.507 |
| 1.50 | 1.507 | 0.487 | 0.521 |
| 1.75 | 1.733 | 0.485 | 0.537 |
| 2.00 | 1.822 | 0.479 | 0.555 |
| 2.25 | 1.761 | 0.483 | 0.567 |
| 2.50 | 1.747 | 0.492 | 0.569 |
| 2.75 | 1.740 | 0.506 | 0.567 |
| 3.00 | 1.738 | 0.520 | 0.560 |
| 3.25 | 1.738 | 0.537 | 0.549 |
| 3.50 | 1.739 | 0.560 | 0.524 |
| 3.75 | 1.669 | 0.581 | 0.491 |
| 4.00 | 1.551 | 0.603 | 0.457 |
| 4.25 | 1.438 | 0.626 | 0.432 |
| 4.50 | 1.419 | 0.651 | 0.405 |

Ahead of the cowl (x below 0.5) the values are the spinner and the cowl lip. From x 1.75 to 3.5 the top z is the wing's lower surface, because the cabin roof blends into the wing root.

## 3. Wing

| Item | Value | Source |
|---|---|---|
| Airfoil | NACA 2412 (Cessna calls it modified), used unmodified | [W], [NACA] |
| Planform | constant 1.645 m chord to y 2.55, straight taper to 1.135 m at y 5.25, drooped tip cap to y 5.45 | [POH-dwg] top view, checked against the 174 ft² area |
| Root leading edge | drawing frame x 1.99, z 1.885 | [POH-dwg] |
| Incidence | 7.0° root, 4.0° tip (3° washout) | EST from secondary data (the service manual is quoted at 3°37′ washout) |
| Dihedral | 1.73° (1°44′) | secondary sources only, close to the front-view drawing |
| Flap | single-slotted, y 0.58 to 2.54, hinge below the wing at 70% chord, 0° to 30° | [POH], [TCDS], span from [POH-dwg] |
| Aileron | y 2.58 to 5.08, hinge at 73.5% chord, 20° up and 15° down | [TCDS], span from [POH-dwg] |
| Strut | wing attach at y 2.50, fuselage attach at drawing x 2.00, z 0.66 | [POH-dwg] |
| Landing and taxi lights | left wing leading edge at y -2.70 and -2.84 | [POH-dwg] top view |

## 4. Empennage

| Item | Value | Source |
|---|---|---|
| Horizontal tail span | 11 ft 4 in | [POH] |
| Stabiliser and elevator planform | LE at drawing x 6.37 at the root with 0.20 m sweep to the tip, hinge at x 7.10 | [POH-dwg] |
| Stabiliser height and incidence | drawing z 0.88, -3.2° | [POH-dwg], incidence EST |
| Elevator travel | 28° up, 23° down | [TCDS] |
| Fin and rudder outline | LE from (7.0, 1.79) to the fin top at z 2.285, rudder TE line from (7.88, 1.36) | [POH-dwg] |
| Rudder travel | 16°10′ each way | [TCDS] |

## 5. Propeller, spinner and gear

| Item | Value | Source |
|---|---|---|
| Propeller | 76 in, two blades, 60 in pitch | [POH] |
| Hub height | 0.286 + 0.965 = 1.251 m | [POH] clearance and diameter |
| Main tyres | 6.00-6, outside diameter 17.5 in (0.445 m), width 6.3 in | [POH] equipment list, OD from the tyre size standard |
| Nose tyre | 5.00-5, outside diameter 14.2 in (0.361 m), width 5.0 in | [POH] equipment list, OD from the tyre size standard |
| Static tyre deflection | 12 mm (contact patch flattened onto z 0) | EST |
| Main axles | x 2.863, y ±1.285, z 0.210 | track [POH-dwg], x from the wheelbase |
| Nose axle | x 1.212, y 0, z 0.168 | [POH] 65 in wheelbase |

## 6. Lights (build frame)

| Light | x | y | z |
|---|---|---|---|
| Nav right (green) | 2.308 | 5.489 | 1.957 |
| Nav left (red) | 2.308 | -5.489 | 1.957 |
| Strobe right | 2.506 | 5.489 | 1.954 |
| Strobe left | 2.506 | -5.489 | 1.954 |
| Tail (white, on the rudder TE) | 7.631 | 0 | 0.998 |
| Beacon (fin top) | 7.656 | 0 | 2.607 |
| Landing/taxi pair centre | 1.969 | -2.770 | 1.893 |

The span to the strobe lenses is set by the published 36 ft 1 in. The other light positions are [POH-dwg] placements.

## 7. Livery

White overall with a navy cheat line and an orange pinstripe, plus a navy fin cap. The scheme is my own and copies no operator.

## 8. Biggest uncertainties

- **Length.** The model is 8.229 m against the published 8.28 m. Most of the 5 cm gap comes from the pitch correction, which swings the rudder trailing edge forward slightly. I kept the drawing's fin shape rather than stretching the tail.
- **Height.** The fin top with beacon reaches 2.637 m against 8 ft 11 in (2.72 m) "MAX". The POH number is a maximum, which likely assumes a light aircraft with the nose strut fully extended. A UK CAA listing gives 2.357 m, so published heights disagree. The model follows the propeller clearance instead.
- **Attitude.** The 3.2° correction rests on the POH propeller clearance and the drawing. If the game needs a level-datum pose, rotate about the main contact point.
- **Track, wing planform, strut and light positions** are drawing measurements, good to a few centimetres.
- **Dihedral and washout** come from secondary sources and were not confirmed in a primary document.
- **Tyre diameters** come from the 6.00-6 and 5.00-5 size standards, not from a Cessna drawing.
- **Panel position** (FS 20) is read off the section 6 cabin figure, not a printed number.

## 9. Building and rendering

```sh
blender -b --factory-startup -P Aircraft/C172S/build.py
blender -b Aircraft/C172S/out/C172S.blend -P Aircraft/C172S/render.py -- Aircraft/C172S/renders
```

The build writes `Aircraft/C172S/out/C172S.fbx`, `.glb`, `.blend`, the fuselage BC and ORM textures, and `C172S_points.json` with the axles, lights, eye point, windshield, panel and sections listed above. The animation clips are Flaps, AileronL, AileronR, Elevator, Rudder and Fans. The nose wheel has its own bone (NoseWheel, a child of the NoseGear steering bone).
