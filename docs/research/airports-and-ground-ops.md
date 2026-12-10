# Airports and ground operations: research notes

Written 2026-12-10 for the airport generator (OSM to runways, taxiways, aprons, stands, jet bridges,
signs, lights, poles, AI traffic, parked airliners).

How to read the confidence tags:

- **[read]** The number or rule was in a page I fetched this session, at the URL given.
- **[std]** The value is the published standard value from the named document. The FAA and ICAO
  PDFs were too large to fetch whole, so check the table in the document before you hard-code it.
- **[practice]** Common industry practice or community testing. There is no single rule behind it.

Main documents (all PDFs, large):

- FAA AC 150/5300-13B Airport Design, Chg 1, 2024:
  https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC-150-5300-13B-Airport-Design-Chg1-w-errata.pdf
- FAA AC 150/5340-1M Airport Markings, Chg 1:
  https://www.faa.gov/documentLibrary/media/Advisory_Circular/150-5340-1M-Chg-1-Airport-Markings.pdf
- FAA AC 150/5340-18H Airport Signs:
  https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC-150-5340-18H-Airport-Signs.pdf
- ICAO Annex 14 Vol I (consolidated copy hosted by the Swiss FOCA):
  https://www.bazl.admin.ch/dam/en/sd-web/PzvzqQpFptul/an14_v1_cons.pdf
- ICAO Doc 9157 Aerodrome Design Manual Part 4, Visual Aids:
  https://www.bazl.admin.ch/dam/en/sd-web/xXpEcvJZxI1S/icao_doc_9157_aerodromedesignmanual-part4.pdf
- Boeing airport planning documents (ACAPs), section 5 "Terminal servicing" in each:
  https://www.boeing.com/commercial/airports/plan-manuals
- Airbus Aircraft Characteristics (A320, June 2024):
  https://aircraft.airbus.com/sites/g/files/jlcbta126/files/2024-06/AC_A320_0624.pdf

---

## 1. Apron layout

### Aircraft size classes

ICAO code letter, set by wingspan (or outer main gear span, whichever is worse). Annex 14 Table 1-1. [std]

| Code | Wingspan | Typical types |
|---|---|---|
| A | under 15 m | C172, small GA |
| B | 15 to under 24 m | ERJ-135, Dash 8-100, King Air |
| C | 24 to under 36 m | 737, A320 family, E190, CRJ900 |
| D | 36 to under 52 m | 757, 767, A310 |
| E | 52 to under 65 m | 777-200/300, 787, A330, A350, 747 |
| F | 65 to under 80 m | 777-9 (wings unfolded), 747-8, A380 |

Code F is confirmed as 65 m to under 80 m span in an ICAO working paper:
https://www.icao.int/sites/default/files/Meetings/AMC/MA/2004/APANPIRG15/wp12.pdf [read]

FAA Airplane Design Group (AC 150/5300-13B, table 1-2). Wingspan bands [std]: I under 49 ft,
II 49 to under 79 ft, III 79 to under 118 ft (737, A320), IV 118 to under 171 ft (757, 767),
V 171 to under 214 ft (777, 787, A330/A350), VI 214 to under 262 ft (747-8, A380).

### Clearance on a stand

- Annex 14 (3.13.6) separation between an aircraft on a stand and anything else (another aircraft,
  a building, a mast) [std]: code A 3 m, B 3 m, C 4.5 m, D/E/F 7.5 m. It may be reduced for nose-in
  stands with visual docking guidance on codes D to F.
- An airport ops manual applies the same numbers as wingtip clearance while moving on and off a stand:
  4.5 m for code C, 7.5 m for D and E. Bournemouth Airport AOI 05:
  https://www.bournemouthairport.com/content/uploads/BAI_AOPS_005_V4.0_GroundHandlingofAircraft_AOI05.pdf [read, search snippet]
- Old FAA rule of thumb for a taxilane past parked aircraft: centreline to object = 0.6 x wingspan
  + 10 ft. 13B replaced the fixed tables with wingspan-based calculation (paragraph 4.5 and appendix J).
  https://www.nap.edu/read/14501/chapter/8 [read, search snippet]
- Practical generator rule: stand box = wingspan + 2 x clearance wide and length + clearance long.
  A code C stand comes out about 45 m wide, code E about 80 m, code F about 95 m. [derived]

### Stand markings

- Lead-in line: yellow, continues the taxilane centreline into the stand and ends at the stop
  position. Annex 14 says the markings must be placed so the clearances hold when the nose wheel
  follows the line. [read, via search of Annex 14 / ACI handbook]
- Stop position: a yellow bar across the lead-in line, often several bars labelled by type
  ("737", "A320", "777") because each type stops with its nose at a different point. On stands
  with visual docking guidance the stop bar is still painted as a backup. [std]
- Stand safety lines are painted in a colour that contrasts with stand markings, which in practice
  means red or white. Annex 14 minimum width is 10 cm. ACI recommends at least 15 cm, and at least
  20 cm for stand safety lines. Source summary in Flight Safety Foundation, Sept 2010:
  https://flightsafety.org/wp-content/uploads/2016/11/asw_sept10_p28-30.pdf [read, search snippet]
- Equipment Restraint Area (ERA) or Equipment Restriction Line: a red line drawn round the space the
  aircraft will occupy. GSE waits outside it until the aircraft has stopped, the anti-collision beacon
  is off and chocks are in. [std, ACI/IATA practice]
- Wingtip clearance lines, no-parking zones (red or yellow hatching), and GSE parking boxes (white
  outlines, often labelled with the equipment type) sit outside the ERA, usually at the side and rear
  of the stand. US practice follows A4A guidance SG 908 for vehicle service roads, no-parking areas
  and equipment parking areas. https://nap.nationalacademies.org/read/26913/chapter/4 [read, search snippet]
- Line meanings used on many aprons: a solid line may be crossed with caution, a dotted line means
  give way. Same source. [read, search snippet]
- Vehicle service roads are white, two lanes each about 3 to 4 m wide, edged with solid white lines,
  with zipper or dashed lines where they cross taxilanes. FAA AC 150/5340-1M covers the
  non-movement area boundary, a solid plus a dashed yellow line with the dashed side on the
  movement area. [std]

### Head-of-stand road and stand rear

- The head-of-stand road runs between the terminal face and the noses of parked aircraft. It is where
  baggage tractors and dollies drive. Pier ends and the area under the jet bridge are often a
  "tunnel" with a height limit painted on the road. [practice]
- A tail-of-stand (airside) road often runs behind the stands along the taxilane edge. [practice]

### Apron floodlights

- ICAO targets: average horizontal illuminance at least 20 lux on stands with uniformity no worse than
  4:1 (average to minimum). Vertical 20 lux at 2 m height. Other apron areas get at least 50 % of the
  stand level. Each stand should be lit from two or more directions to cut shadows.
  https://info.midstreamlighting.com/blog/icao-lights-understanding-the-rules-of-apron-floodlighting-an-faq-guide [read]
- Masts must sit outside the apron separation distances and out of GSE circulation areas. The runway
  transitional surface (1 in 7 from the strip edge) caps mast height, so a mast 70 m beyond the strip
  edge can only be about 10 m tall. On angled stands, a mast can blind a taxiing pilot.
  https://www.airportconsult.com/insights/apron-floodlighting-mos-139-20-lux/ [read]
- US practice (IES RP-37-20, cited at an IFMA conference) sets a minimum mounting height of twice the
  pilot eye height, glare under 25,000 cd at the taxiway and 1,500 cd at the tower.
  https://www.researchgate.net/publication/228696087_APRON_LIGHTING_DESIGN_INCLUDING_AIRCRAFT_SHADOWS and
  IFMA slides https://airport.ifma.org/wp-content/uploads/2023/05/Day1_08_ADB-MUSCO_Apron-Lighting-20230503-Ellen-Crews.pdf [read, search snippet]
- Where they go in practice [practice]: along the terminal face or the head-of-stand road (shining
  outward onto the noses), on the line between two adjacent stands (the gap between wingtips),
  and along the far edge of the apron behind the tails, past the taxilane object free area. Never
  inside a stand box, never inside a taxilane, never at the throat where aircraft turn in.
- Heights: about 20 to 35 m on large aprons (2x pilot eye height for a 777 is about 20 m), 10 to 15 m
  near runways or at small airports where the obstacle surfaces cap them. Spacing about 60 to 120 m,
  which works out to one mast per stand or per pair of stands. [practice]
- Light colour is a warm-to-neutral white (older sodium aprons are orange). Floodlights are aimed down
  and away from the tower and the taxiway. [practice]

---

## 2. Stand sizing and gate assignment

- Stands are built for a maximum code letter. A code C stand cannot take a 777 because the wings would
  hit the next stand or the terminal, and a jet bridge built for a 737 sill height (2.6 m) may not reach
  a 777 door 1 (about 4.8 to 5.1 m, see docs/777-300ER-geometry.md). [derived]
- MARS (Multiple Aircraft Ramp System) stands: one wide position or two narrow ones (left and right)
  on the same piece of apron. Auckland stand 16 example: 16L and 16R each take an A320 or 737, the
  centre position takes a 767 or 777, and pushbacks from neighbouring stands are restricted.
  https://www.scribd.com/document/362487954/AKL1016-Stand-16 and
  https://airportscouncil.org/2024/09/03/enhancing-airport-operations-the-power-of-mars-gates/ [read, search snippet]
- Docking guidance systems can serve two aircraft on a MARS stand at once.
  https://www.tkelevator.com/global-en/products/advanced-visual-docking-guidance-systems-a-vdgs/ [read, search snippet]

### Jet bridges

- Narrowbody: one bridge to door L1. [std]
- Widebody (777, 787, A330, 747): usually two, to L1 and L2. Some airlines use one for premium and one
  for economy. https://en.wikipedia.org/wiki/Jet_bridge [read]
- A380: up to three, two on the main deck and one to the upper deck, whose sill is about 8 m high,
  3 m above other types. Changi built three bridges per A380 gate.
  https://www.aviationpros.com/gse/passenger-loading-systems-boarding-bridges-stairs-jetways/article/10856632/passenger-boarding-bridges-built-just-for-the-a380 [read, search snippet]
- Bridges pivot at a rotunda fixed to the terminal; the cab swings, extends and moves up and down.
  Schiphol used an over-the-wing bridge for the second door on some widebody gates.
  https://en.wikipedia.org/wiki/Jet_bridge [read]

### How MSFS assigns aircraft to stands

- Each parking spot is a circle with a radius in metres, a heading, a number and a type. Types are
  RAMP_GA (SMALL/MEDIUM/LARGE/EXTRA), RAMP_CARGO, RAMP_MIL_CARGO, RAMP_MIL_COMBAT,
  GATE (SMALL/MEDIUM/HEAVY/EXTRA), DOCK_GA, FUEL, VEHICLE and HELICOPTER. Generic GATE or RAMP_GA
  gets its final type from the radius. The radius decides which size of aircraft may use it.
  https://docs.flightsimulator.com/msfs2024/retail/devmode/editors/scenery-editor/objects/taxiwayparking-objects/index.md [read]
- Any GATE_ type must have a jet bridge linked or the editor reports an error. Passenger access can be
  Bus, Ramp (stairs) or Jetway. A parking spot can carry a VDGS. Up to 4 "T offsets" draw nose-wheel
  stop markers for different types. Same page. [read]
- Each jet bridge serves at most one parking spot, and animates for AI traffic too.
  https://docs.flightsimulator.com/html/Content_Configuration/Environment/Airports_And_Facilities/Airport_Definition_Properties.htm [read]
- Airline codes on a spot are matched to `atc_parking_codes` in each aircraft's config, so a gate can be
  reserved for one airline. https://docs.flightsimulator.com/msfs2024/html/5_Content_Configuration/Environment/Airports_And_Facilities/Taxiway_XML_Properties.htm (search summary) [read, search snippet]
- There is no published radius table. Community rule is radius ≈ half the wingspan. Values used by AI
  traffic makers are about 18 to 19 m for narrowbody gates, 24 to 27 m for 757/767 class and 36 to
  37 m for heavies. One developer suggested 19.1 / 24.1 / 31.1 (or 40.1) m for small / medium / large.
  The sim also seems to keep about 6 m of extra space around each spot.
  https://devsupport.flightsimulator.com/t/update-parking-spots/3622 and
  https://www.avsim.com/forums/topic/610066-ai-parking-in-msfs/ [practice]
- Too-small radii are a common bug report, for example a gate set to GATE_SMALL with a 12 m radius
  so the airliner could not use it.
  https://forums.flightsimulator.com/t/wu16-mkjs-parking-too-small-for-players-and-ai/628137 [read, search snippet]

---

## 3. Ground vehicles and the turnaround

### Equipment list

From Wikipedia's GSE article (https://en.wikipedia.org/wiki/Ground_support_equipment) [read] plus
ACAP section 5 servicing diagrams [std]:

| Item | Narrowbody (737/A320) | Widebody (777/787/A330) |
|---|---|---|
| Pushback tug | Towbar tug or towbarless tug at the nose | Larger towbarless tug; 787 shares a tow fitting with 767/777 |
| Bag loading | 2 belt loaders, forward and aft hold doors | 2 ULD container loaders (lower deck, "K-loader"/"Hi-loader") fwd and aft, plus 1 belt loader at the bulk door |
| Bag transport | Tractor + 3 to 6 open or covered baggage carts | Tractor + ULD dollies (flat container carts), plus carts for bulk bags |
| Catering | 1 to 2 high-lift trucks (box on scissor lift) | 2 to 3 trucks, at forward and aft galley doors |
| Fuel | Hydrant dispenser (cart or truck) at busy airports, tanker truck elsewhere | Hydrant dispenser, sometimes two |
| Electric power | GPU (mobile or bridge-mounted 400 Hz) | Same, 787 uses two forward receptacles plus one mid-aft |
| Cabin air | PCA hose from the bridge or a cart | Same, bigger hose |
| Air start | Rare, only if APU is inoperative | Rare; largest engines need three hoses |
| Lavatory | Lav truck or towed lav cart | Lav truck |
| Water | Potable water truck | Potable water truck |
| Stairs | Self-propelled stairs on remote stands | Taller stairs, often two |
| Buses | Apron buses on remote stands | Several apron buses |
| Cleaning | Cabin-cleaning van | Cabin-cleaning van |
| Other | Chocks, cones, tripod tail jack (rare) | Same |
| Seasonal | De-icing trucks (boom) at a pad or on stand | Larger de-icing trucks |
| Airport | Follow-me car, ARFF trucks at the fire station, ops cars | Same |

The 787-8 servicing figure (AERO 2008) places the air-conditioning truck, potable water truck, hydrant
fuel truck, galley truck, cleaning truck and waste truck around the aircraft.
https://www.scribd.com/document/346499098/787-AERO-Q308-article2-pdf [read, search snippet]

### Where each vehicle parks

- General rule: passengers use the left side (L doors, jet bridge). Catering and baggage use the right
  side. https://thepointsguy.com/guide/the-aircraft-turnaround-what-goes-on-between-flights [read]
- Cargo doors: 737-800 forward and aft cargo doors are both on the right (docs/737-800-geometry.md).
  A320 forward, aft and bulk cargo doors are all on the right (docs/A320-200-geometry.md). So belt
  loaders go on the right side, nose-out at 90° to the fuselage. [std, Boeing and Airbus data]
- Catering trucks go to R1 and the aft R door (R2 on a 737, R4 on an A320, R1 and R4/R5 on widebodies).
  [std, ACAP servicing diagrams]
- Fuel: the panel side depends on type. 737 and A320 single-point refuel couplings are under the right
  wing. 787 refuels from the left wing; 777 has stations under both wings. The Points Guy article says
  "left" for its example aircraft. Read the side from each ACAP. The dispenser parks under the wing,
  outboard of the engine, facing so it can drive straight away without reversing (an IATA fuelling
  safety rule). [std]
- GPU and PCA: GPU cable to the receptacle near the nose gear; PCA hose to the belly connection just
  forward of the wing. When the bridge has fixed 400 Hz and PCA, no carts are needed. [std]
- Lav truck and water truck: under the aft fuselage (lav panel aft belly, water panel aft or forward
  depending on type). [std]
- Pushback tug: in front of the nose, waiting off to one side of the lead-in line until the end of the
  turn, then hooked up. [read, Points Guy]
- Cones go at the wingtips, the engines, the nose and the tail after chocks are placed. Chocks go fore
  and aft of a main wheel and the nose wheel.
  https://thepointsguy.com/guide/the-aircraft-turnaround-what-goes-on-between-flights [read]

### Turnaround sequence (narrowbody, about 35 to 50 minutes)

Times are indicative. Planned narrowbody turns are about 35 to 45 minutes, with 50 to 70 common in
practice. Refuelling is usually the critical path. A turn involves 10 to 20 pieces of equipment.
https://kvynlim.github.io/industry-research/70-operations-domains/airside/operations/turnaround-prediction
and https://aerospaceglobalnews.com/news/gse-ground-support [read, search snippet]

1. Before arrival the stand is checked for debris and the ERA is cleared. VDGS or a marshaller guides
   the aircraft in. [read, Points Guy]
2. Aircraft stops, parking brake set, engines off on APU. Beacon goes off. Only then do people
   approach. [read]
3. Chocks, then cones, then GPU. Jet bridge docks to L1 (and L2 on widebodies). [read]
4. Deboarding. At the same time belt loaders or ULD loaders move up to the cargo doors and unloading
   starts. Lav and water trucks connect. [read]
5. Cleaning and catering swap (old carts out, new in) on the right side. [read]
6. Refuelling, often under way about an hour before departure on long turns. [read]
7. Bags and cargo loaded to the load sheet. Boarding. [read]
8. APU start, GPU off, hold doors closed, tug connects, bridge pulled back about 7 minutes before
   departure, chocks and cones removed, pushback with a wing walker at tight stands. [read]

### People

- MSFS 2024 spawns marshallers and idle workers relative to the parking spot, and picks their models by
  the airport's region. Vehicles drive around the airport semi-randomly; when a landing aircraft needs
  a spot and none is free a vehicle is deleted to make room.
  https://docs.flightsimulator.com/msfs2024/html/5_Content_Configuration/Environment/Living_World/Traffic.htm [read, search snippet]
- MSFS services position themselves on "interactive points" defined in each aircraft: 0 main door,
  1 cargo door, 2 emergency exit, 3 fuel hose, 4 ground power cable, 5 air start. Jet bridges and
  catering trucks align to door points, baggage loaders to cargo door points, fuel trucks and GPUs to
  their hose or cable points.
  https://docs.flightsimulator.com/html/Content_Configuration/SimObjects/Aircraft_SimO/flight_model/interactive_points.htm [read]

---

## 4. Airside details

### Holding positions and signs

- Runway holding position: four yellow lines across the taxiway, two solid and two dashed, solid on the
  side where the aircraft waits. Taxiway/taxiway holding: one dashed line. ILS holding position: two
  solid lines 61 cm apart joined by short bars every 3 m (the "ladder").
  https://en.wikipedia.org/wiki/Taxiway [read]
- Enhanced taxiway centreline: dashed yellow lines either side of the centreline for the last 150 ft
  before a runway holding position (FAA Part 139 airports). Same page. [read]
- Surface-painted holding position signs: white runway numbers on red, painted on the taxiway before
  the hold line. Same page. [read]
- Hold line distance from runway centreline is set by runway type and ADG, typically 250 ft (about 75 m)
  for air carrier runways and up to 280 ft for ADG V/VI precision runways. [std, AC 150/5300-13B
  table 3-2]
- Signs: mandatory instruction is white on red (runway, ILS critical area, no entry). Location is yellow
  on black with a yellow border. Direction and destination are black on yellow with arrows.
  https://en.wikipedia.org/wiki/Taxiway [read]
- Runway distance remaining signs: white numerals on black, thousands of feet, at 1000 ft (±50 ft)
  intervals along the runway side, readable both ways. From the old AC 150/5340-18B; check the current 18H. Older edition:
  https://www.faa.gov/documentLibrary/media/Advisory_Circular/150_5340_18D.pdf [read, search snippet]

### Lights

- Taxiway edge lights blue. Centreline lights steady green, alternating green and yellow where the
  taxiway crosses a runway, in ILS critical areas and on lead-off lines. Three yellow clearance bar
  lights at holding positions. https://en.wikipedia.org/wiki/Taxiway [read]
- Runway guard lights ("wig-wags"): pairs of alternately flashing yellow elevated lights each side of
  the taxiway at the runway holding position, or a row of in-pavement yellow lights. Same page. [read]
- Stop bars: a row of steady red in-pavement lights across the taxiway at the holding position plus an
  elevated red light each side; used in low visibility (under 1,200 ft RVR in the US). Same page. [read]
- Red edge lights where a vehicle road meets a taxiway or a usable area ends; yellow edge lights at the
  middle of a four-way intersection. Same page. [read]
- Runway edge lights white; on instrument runways the last 2,000 ft show yellow. Runway centreline
  white, alternating red and white from 3,000 ft to 1,000 ft remaining, then all red. Threshold green
  facing in, runway end red facing the runway. [std, AC 150/5340-30]
- MSFS exposes apron edge lights as polylines (`ApronEdgeLights`, separate from the apron) and has
  painted-line types like HOLD_SHORT_FORWARD_LIGHTED, ILS_HOLD_SHORT_LIGHTED, ENHANCED_CENTER_LIGHTED.
  https://docs.flightsimulator.com/html/Content_Configuration/Environment/Airports_And_Facilities/Airport_Definition_Properties.htm [read]

### Approach lights and PAPI

- ALSF-1/ALSF-2 are high-intensity with sequenced flashers ("the rabbit"). MALSF and MALSR are medium
  intensity; MALSR adds runway alignment indicator lights (RAIL). In the US the decision bar is 1,000 ft
  from the threshold. Bars are 100 ft apart on lower-minimum systems, 200 ft on others.
  https://en.wikipedia.org/wiki/Approach_lighting_system [read]
- Lengths [std, FAA JO 6850.2]: ALSF-2 and MALSR are 2,400 ft (MALSR is 1,400 ft of steady bars plus
  RAIL out to 2,400 ft). ALSF-2 adds red side-row bars in the inner 1,000 ft for CAT II/III. ICAO CAT I
  systems (Calvert) run 900 m with crossbars.
- Rule of use: CAT II/III ILS runways get ALSF-2; ordinary CAT I ILS runways get MALSR or SSALR;
  non-precision and visual runways get MALS/ODALS or nothing. [practice]
- PAPI: normally on the left side of the runway, about 300 m past the threshold. Four boxes, 9 m apart,
  inner box 15 m from the runway edge. Settings for a 3° path are 3°30', 3°10', 2°50', 2°30'. Two-box
  A-PAPI at small airfields. https://en.wikipedia.org/wiki/Precision_approach_path_indicator [read]

### Windsocks, beacon, tower, fire station, fences

- Supplemental wind cones are placed outside the runway OFA, preferably between 0 and 1,000 ft from the
  runway end, on a frangible mount. The primary cone sits near the middle of the field, often in a
  segmented circle at non-towered airports. Lit at night-use airports. AC 150/5340-30D errata:
  https://www.faa.gov/documentLibrary/media/Advisory_Circular/errata_sheet_150_5340_30d.doc [read, search snippet]
  Wind cone equipment spec AC 150/5345-27F:
  https://www.faa.gov/documentLibrary/media/Advisory_Circular/150-5345-27F-Wind-Cone.pdf
- Big airports have one cone near each runway end (so 4 to 8 at a two-runway airport). [practice]
- Airport beacon: rotating white and green for civil land airports, white-white-green for military,
  white-yellow for water. Usually on top of the tower or a separate mast, on from dusk to dawn and in
  daytime IMC. [std, FAA AIM 2-1-10]
- Fire station (ARFF) sits near the runways with a short, direct road to both runway ends (FAA response
  time 3 minutes to the midpoint of the farthest runway). [std, 14 CFR 139.319]
- Tower: placed for a clear view of all runways and taxiways, usually near the middle of the field. MSFS
  has a Tower object with size SMALL/MEDIUM/LARGE. [std / read]
- Blast fences stand behind runway ends and run-up pads, and at apron edges where a jet's exhaust would
  hit a public road. Perimeter security fence 7 to 8 ft chain link with barbed wire, with a perimeter
  road just inside it. [practice]
- MSFS replaced its old BlastFence and BoundaryFence elements with a general `VectorPlacement` that
  repeats a model along a line, with spacing, "follow edge" rotation and random scale.
  https://docs.flightsimulator.com/html/Content_Configuration/Environment/Airports_And_Facilities/Airport_Definition_Properties.htm [read]

---

## 5. How MSFS builds the world and its airports

### Buildings and vegetation (2020)

- Bing Maps 2D aerial imagery is the base. Bing photogrammetry covered about 400 cities in true 3D.
  Blackshark.ai reconstructed about 1.5 billion other buildings from 2D imagery with about 50 people.
  https://techcrunch.com/2020/08/17/meet-the-startup-that-helped-microsoft-build-the-world-of-flight-simulator [read]
- Footprints come from computer vision; machine learning fills in parts hidden by shadows. Heights come
  from GIS data where it exists, otherwise from shadow length. Roof features classify the building type,
  and the type sets a typical height (for example a mall averages three floors). Windows and night
  lights are added from the inferred structure. Same article. [read]
- About 20 % of buildings are visibly off, by Blackshark's own estimate. Same article. [read]
- The world is re-processed on Azure when source data changes and streamed to players.
  https://stormbirds.blog/2020/08/07/how-microsoft-flight-simulators-world-comes-together-with-blackshark-ai/ [read, search snippet]

### Airports (2020)

- About 37,000 airports are procedural, generated from airport data plus imagery. About 30 to 40 (plus
  later World Update additions) are handcrafted with airport-specific buildings, signs and markings
  rather than the generic library.
  https://forums.flightsimulator.com/t/guide-asobo-handcrafted-airports-msfs-2020-2024/409633 and
  https://www.gameinformer.com/preview/2020/07/30/microsoft-flight-simulator-preview-flying-high-again [read, search snippet]
- Taxiway signs are generated from the taxiway graph ("Generate Taxiway Signs" in the editor needs at
  least one taxiway path). https://docs.flightsimulator.com/msfs2024/html/2_DevMode/Scenery_Editor/Objects/Airport_Objects.htm [read, search snippet]
- Keeping autogen off the airport: an exclusion rectangle that covers an airport's centre removes all
  of that airport's objects; an exclusion polygon removes TIN (photogrammetry) data, generated buildings,
  OSM buildings and Microsoft buildings, and polygons can separately force or exclude vegetation.
  https://docs.flightsimulator.com/msfs2024/html/2_DevMode/Scenery_Editor/Objects/Polygon_Objects.htm [read, search snippet]
- Trees on runways and taxiways happen when vegetation is not suppressed by the airport, imagery is
  misread, or two packages conflict. A grass apron alone does not exclude autogen in the older sims.
  https://flyawaysimulation.com/ask/answers/trees-on-runways-microsoft-flight-simulator/ and
  https://forums.flightsimulator.com/t/trees-on-airport-property-where-they-shouldnt-be/685232 [read, search snippet]

### What MSFS 2024 changed

- About 40,000 airports and 80,000 helipads are procedural; more than 150 handcrafted airports in the
  standard edition, plus 2,000 glider fields, 10,000 heliports, 900 oil rigs. 1.5 billion buildings and
  nearly 3 trillion trees in 27 biomes. 500+ photogrammetry cities and 100,000+ km² of photogrammetry
  countryside. Ground has 3D rocks, gravel and grass that touch the wheels. Animals placed from GBIF.
  https://news.xbox.com/en-us/2024/09/19/microsoft-flight-simulator-2024-preview/ [read]
- Airport life: ground vehicles, workers and marshallers as a "Living World" system; services
  (pushback, fuel, baggage, catering, jet bridge, power) requested per stand, defined in a
  Services.xml per airport. https://docs.flightsimulator.com/html/Content_Configuration/Environment/Living_World/Airport_Services/Airport_Services.htm [read, search snippet]
- Sim Update 6 (SU6) added "MastLights", automatic light poles at generic airports of size M to XXL, to light
  parked aircraft at night. They first appeared at third-party airports that had their own (iniBuilds
  KORD) and were placed "randomly" by user accounts; Asobo fixed this in beta 1.8.10.0.
  https://forums.flightsimulator.com/t/su6-adds-light-poles-to-third-party-airports-that-do-not-need-them/771996 [read]
- The same update lit some aprons but not others: at KMIA the terminal was lit but not the jet bridge
  piers, and at KBRL the apron with the parked aircraft stayed dark.
  https://forums.flightsimulator.com/t/apron-night-lighting-partial-coverage-of-aprons/770440 [read]
- Marshallers often do not appear on default airports; one user found character quality must be at
  least Medium. https://forums.flightsimulator.com/t/what-happened-to-the-marshallers-in-2024/686852 [read, search snippet]

### What players say makes an airport feel real

From https://forums.flightsimulator.com/t/can-asobo-please-improve-default-airports/521632,
https://www.avsim.com/forums/topic/570600-what-we-want-airports/ and
https://forums.flightsimulator.com/t/msfs-2020-airports-are-a-mess/503439 [read, search snippets]:

- Correct ground markings. Missing or wrong markings are the most common complaint, even at handcrafted
  airports.
- Clutter: GSE parked in its boxes, containers, cones, barriers, signs, small buildings. Generic airports
  look "too clean and uniform".
- Correct terminal heights (generated terminals are often far too tall).
- Vehicles that behave, stay on service roads, and react to aircraft rather than drive through them.
- Lights that sit where real ones are and light the stands, not random poles.

---

## What to add to FlightSim, in priority order

1. Keep apron floodlight masts out of every stand box, taxilane and taxiway object free area, and place
   them on the head-of-stand road line, on the boundary between adjacent stands, or behind the tails
   beyond the taxilane, since that is where real masts stand and a mast inside a stand is the most
   obvious mistake a pilot sees.
2. Size every stand from a code letter (C/D/E/F) using wingspan plus 4.5 m or 7.5 m clearance, and only
   park or assign aircraft that fit, because a 777 on a 737 stand overlaps neighbours and the terminal.
3. Paint each stand with a yellow lead-in line that continues the taxilane centreline, type-labelled stop
   bars, and a red equipment restraint line round the aircraft footprint, since these markings are the
   main thing that makes an apron read as a working gate.
4. Generate a white-lined head-of-stand service road along the terminal face and a tail-of-stand road,
   with zipper crossings where they cross taxilanes, so ground vehicles have somewhere believable to
   drive and park.
5. Put GSE parking boxes beside and behind each stand and fill some with parked tugs, belt loaders and
   cart trains, because empty clean aprons are the top "looks fake" complaint about generic airports.
6. Dress parked airliners by type and side: belt loaders (narrowbody) or ULD loaders plus a bulk belt
   loader (widebody) at right-side cargo doors, catering trucks at R1 and the aft R door, a fuel
   dispenser under the correct wing facing away, a GPU at the nose, and cones and chocks.
7. Give widebody and code F gates two jet bridges (L1, L2) and A380-capable gates a third upper-deck
   bridge, and keep narrowbody gates to one bridge at L1, because bridge count is the fastest visual cue
   of gate class.
8. Support MARS stands from OSM data (one wide centre stand overlapping two narrow ones) and mark only one
   layout as occupied at a time, so big hubs do not get impossible overlaps.
9. Add stop bars and runway guard lights at every runway holding position, enhanced centreline dashes
   for the last 150 ft, and surface-painted holding signs, since these are what a pilot sees at every
   runway entry.
10. Draw ILS holding ladders and switch taxiway centreline lights to alternating green and yellow inside
    the ILS critical area and runway safety area, which our generator can derive from runway ends with
    an ILS.
11. Pick the approach lighting system per runway end from its approach type (ALSF-2 for CAT II/III,
    MALSR or SSALR for CAT I, none or MALS otherwise) and give each lit runway a four-box PAPI on the
    left side about 300 m past the threshold, 15 m from the edge.
12. Add runway distance remaining signs every 1,000 ft, white on black, on runways used by jets, as they
    are visible in every takeoff and landing.
13. Set runway lights to the standard colour rules (yellow last 2,000 ft of edge lights, red/white then
    red centreline in the last 3,000 ft, green threshold, red end), since wrong colours are noticed at
    night.
14. Place a windsock near each runway end outside the runway OFA (0 to 1,000 ft from the end) and one
    near the middle, and light them at night.
15. Put the rotating white and green beacon on the tower or a mast and run it at night and in low
    visibility, which is the first thing a pilot sees of an airport at night.
16. Generate a perimeter fence with an inside perimeter road, an ARFF station near the runway midpoint,
    and blast fences behind runway ends and where apron exhaust faces a road.
17. Run a vegetation and building exclusion over the whole aerodrome polygon (OSM aeroway=aerodrome)
    plus a margin round runway strips, so Cesium or our own autogen never puts trees or houses on
    movement areas.
18. Cap mast and pole heights near runways with the 1:7 transitional surface, so light poles next to the
    runway strip stay short (about 10 m at 70 m from the strip edge) and do not look like obstacles.
19. Animate a simple turnaround for AI aircraft (beacon off, chocks and cones, bridge docks, vehicles
    arrive, bridge retracts, tug connects, pushback), since moving GSE is what makes a gate feel alive
    and MSFS players buy add-ons mainly to get this.
20. Keep MSFS-style data on each stand (radius, type, airline codes, jet bridge link, VDGS, T-offsets
    for nose-wheel stops) so we can import or compare against MSFS and X-Plane airport data later.
