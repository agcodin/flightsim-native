# Research notes

This folder holds what we learned from watching MSFS footage, real airport and flight deck videos and
published airport planning documents. Each file goes deep on one topic, and this page sums them up and
lists what to build next.

| File | What it covers |
|---|---|
| [airports-and-ground-ops.md](airports-and-ground-ops.md) | Apron layout, stand sizes by code letter, which gates take widebodies, floodlight mast placement, ground vehicles and the turnaround, runway and taxiway lights and signs, how MSFS generates its world and airports |
| [cockpit-boeing.md](cockpit-boeing.md) | 737-800 and 777-300ER flight decks, measured from the captain's eye, with every number tagged by source |
| [cockpit-a320-c172.md](cockpit-a320-c172.md) | A320 flight deck and the Cessna 172S with the G1000, in the same frame |

## What the videos showed

These came from watching gate turnarounds, cockpit walkarounds and MSFS airport flybys.

- Apron floodlight masts never stand inside a stand box. They sit on the head-of-stand road by the
  terminal, on the line between two stands, or behind the tails on the far side of the taxilane.
- A jet bridge stand has a red hatched box for the bridge's wheels, and nothing parks in it. The yellow
  lead-in line carries a row of stop bars, one per aircraft type, so the same stand can take a 737 or
  an A321.
- Widebody stands are wider and deeper and usually have two jet bridges (L1 and L2). Narrowbody gates
  get one bridge at L1. Some big hubs paint one wide stand over two narrow ones (MARS stands), and only
  one layout is used at a time.
- At a remote stand the 777 had airstairs at L1 and L2, a scissor-lift catering truck at the aft right
  door, a lower-deck loader with trains of container dollies, a fuel truck under the right wing, a GPU
  at the nose, cones at the wingtips and engines, and a tug with a towbar waiting at the nose gear.
- On 737s and A320s, passengers board on the left while catering, baggage and fuel all work the right
  side.
- From the seat, the yoke's top bar hides the bottom of the PFD and ND on Boeings. The displays sit in
  deep bezels with knobs above them, under a black foam glareshield.
- MSFS builds its world from aerial photos and map data, and players most often call an airport fake
  when the apron is empty and clean, when trees or houses grow on airport land, and when poles or masts
  stand where an aircraft would park.

## What changed in our flight decks

The four cockpits used to share one generic panel. Each now has its own layout, built in
`Game/Source/FlightSim/CockpitLayouts.cpp` from the build specs in the two cockpit files above.

- **777.** Five displays in one row with the standby instruments and autobrake in a narrow column left
  of the engine display and the gear lever right of it. The sixth display sits on the forward aisle
  stand between the two CDUs. The panel leans back 19 degrees, the overhead is 0.85 m wide, each pilot
  has a tiller and a cursor pad, the fuel control switches sit behind the thrust levers, and there are
  no trim wheels.
- **737.** Four displays in the pilots' row with the upper and lower centre displays stacked between
  them, the standby display and gear lever beside the lower one, and the three green gear lights above
  the lever. The mode control panel is 0.47 m wide with an EFIS panel either side. The fire warning and
  master caution lights sit almost straight ahead of each pilot with the six-pack under them. The
  overhead is two flat panels 0.67 m wide. The pedestal has the CDUs at the front, big trim wheels
  either side of the throttle quadrant, start levers and a parking brake, then the fire panel and
  radios. There is one tiller, on the captain's side.
- **A320.** Three panel blocks with six 7.25 inch displays, the E/WD over the SD in the centre and the
  ISIS, gear lever and autobrake buttons beside them. The FCU is in the middle of the glareshield with
  EFIS panels and warning lights either side. The pedestal has the two MCDUs at the front, then the
  thrust levers, trim wheels, engine master switches, speedbrake and flap levers and the radio panels.
  Side sticks and tillers sit on the outboard consoles. The floor dropped 9 cm to match the real one.
- **Cessna 172 with the G1000.** A 10 inch PFD in front of the pilot, the audio panel, and the MFD just
  right of the centreline. Under them are the standby airspeed, attitude and altimeter, the autopilot,
  the switch row, circuit breakers, a black throttle, a red mixture and the flap switch with its scale.
  The trim wheel and fuel selector sit on the floor between the seats.

Known gaps in the cockpits:

- Knobs are now round and the main controls are lettered, but most panels are still plain blocks
  with rows of buttons, and the displays reuse our HUD drawing. The G1000 screens are 4:3 with the
  radio bar, softkey labels and the MFD's engine strip, but the attitude picture in the middle is
  still our square PFD, and the radio frequencies are fixed.
- Where the nose narrows faster than the real one, the glareshield gets clipped and the warning lights
  move inboard to stay inside it. The fuselage cross-section is an ellipse, and real flight deck
  sections are boxier, so this mostly affects the A320.
- The 777's eye was 4.2 m behind the nose tip. Boeing's airport planning manual (D6-58329-2 Rev G,
  section 4.4) puts it 3.63 m ahead of the nose gear and 0.53 m off the centreline, which is 2.28 m
  behind the tip on our model, so the deck moved 1.9 m forward and its windows now follow the manual's
  vision angles (21 degrees down and 32 up through the windscreen, 125 degrees to the side). Our nose
  matches the manual's side view (2.3.2) to about 0.1 m. The manual's 5.5 m eye height would sit
  0.6 m under the flight deck windows of that same side view, so the eye stays at 6.2 m.
- A pale streak crosses the Cessna's view in front of the panel. It comes from the exterior model and
  was there before these changes.

## What we already do on the airport side

- Every stand has an ICAO code letter from its spacing. It decides which types park there, whether
  it gets one jet bridge or two and where the floodlight mast may stand.
- Parked aircraft and AI traffic use the type that fits the stand, from the 777, 737, A320 and C172.
- Stands have their lead-in line, a stop bar per type, the red equipment restraint line, a hatched
  jet bridge box and a service road along the terminal.
- Parked aircraft have chocks, cones and a GPU, and about 40% have loaders, carts, catering and fuel
  trucks on the right side.
- The player's stand and the AI stands run a turnaround. The bridge docks and retracts, vehicles drive
  in and out, and a tug pushes back.
- Runways have stop bars, guard lights, enhanced centrelines and painted holding signs at every
  holding position, PAPIs, approach lights by
  runway size (ALSF-2, MALSR or strobes), distance remaining signs, windsocks and a beacon.
  Taxiway lights inside a runway strip alternate green and yellow.
- Runways 1,800 m or longer get localizer arrays and glideslope masts, with ILS critical area
  holding positions where taxiways enter their critical areas.
- A perimeter fence runs along the aerodrome outline from OpenStreetMap.
- Trees and buildings from the city scenery are kept off runway strips, taxiways and aprons.
- Floodlight masts stay under the runways' 1:7 transitional surface, so masts near a runway are
  shorter (none under 12 m is built).

## What to build next, in order

Items 1 to 7 were built on 2026-12-10, along with most of item 8 (lettering, round knobs and 4:3
G1000 screens). The 777 eye position check still needs a photo from the seat.

1. Give each stand a code letter from its size or OSM tags, and use it everywhere. It sets which
   aircraft can park there, how many jet bridges it gets (one for C, two for E and F) and where the
   floodlight mast goes (head of stand, between stands, or behind the tail past the taxilane, never
   inside the stand box).
2. Park the right type at each stand, using the 737, A320 and C172 models we now have as well as the
   777, and do the same for AI traffic.
3. Paint the stand markings (lead-in line, a stop bar per type, the red equipment restraint line and
   the hatched jet bridge box) and a service road along the terminal face.
4. Put ground vehicles at parked aircraft on the correct sides, with GPUs, belt loaders or container
   loaders, catering trucks, fuel trucks, cones and chocks. Then park spare vehicles in boxes beside the
   stands so the apron never looks empty.
5. Animate a simple turnaround for our own aircraft and AI ones, with the bridge docking, vehicles
   arriving and leaving, and a tug pushing back.
6. Add stop bars and guard lights at every runway holding position, ILS critical area markings, PAPIs,
   approach lights by runway type, distance-remaining signs, windsocks and a beacon.
7. Keep trees and buildings off the whole airport area and cap pole heights near runways.
8. Add panel lettering and real knob shapes to the cockpits, give the G1000 its own screen layout, and
   check the 777 eye position against a photo from the seat.

The full ranked list of twenty airport items is at the end of
[airports-and-ground-ops.md](airports-and-ground-ops.md).
