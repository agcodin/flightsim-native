# What a flight sim still needs

This list covers what FlightSim Native lacks before it feels like a complete flight simulator. Items
already started are marked with the date they landed. The order inside each group is roughly the
order they should be built in, since later items lean on earlier ones.

## Navigation and the autopilot

- A flight plan of waypoints with LNAV flying great-circle legs and turning early onto the next
  leg (done on 2026-12-07 for airports and lat/lon points from `-Route=`). Still to add are navaids
  and named fixes, loading plans from a file, and editing the route in flight.
- VNAV that holds a cruise altitude and plans the top of descent so the aircraft reaches the
  approach at the right height and speed (done on 2026-12-07 for heights; speed limits such as
  250 kt below 10,000 ft are still to add).
- A navigation database of VORs, NDBs, ILS frequencies and named fixes (OurAirports has navaids as
  public domain data), so routes can use real names (navaids done on 2026-12-07; named fixes and ILS
  frequencies have no open source yet).
- SIDs, STARs and published approaches. These need procedure data, and the open sources are thin,
  so this may stay limited to straight-in ILS approaches built from runway data.
- A navigation display showing the route, the aircraft's track, nearby airports and navaids, and
  weather radar later on.
- A simple flight management page on the HUD to see the route, the next waypoint, the distance and
  the time to go (a one-line version under the map done on 2026-12-07).

## Airports and ground operations

- Taxiway maps, a moving map of the airport with taxiway names, runways, stands and the aircraft
  (done on 2026-12-07 as a heading-up HUD map with five ranges). A north-up mode is still to add.
- Taxi routing that finds a path along the taxiway graph from the stand to the runway (done on
  2026-12-07, drawn on the map). Routes to a gate after landing were done the same day. Still
  to add are avoiding runway crossings and drawing the route on the ground.
- Jet bridges and taxiway signs (done on 2026-12-07).
- Red runway end lights, touchdown zone lights and colour-coded centreline lights (done on
  2026-12-07).
- Stop bars, runway guard lights and lit signs at night (stop bars that switch off with
  the take-off clearance and flashing guard lights done on 2026-12-07; signs lit at night and stop
  bars lighting the pavement done on 2026-12-09).
- Ground vehicles such as tugs, fuel trucks, catering trucks and baggage carts parked around stands.
- Doors that open, and the jet bridge docking to the aircraft at the gate.

## Air traffic control

- A tower and ground controller that gives taxi clearances, take-off and landing clearances, and
  holds short instructions, at first as text on screen (done on 2026-12-07 as text and speech, with
  requests on C, read-backs, holds for landing traffic and calls for runway incursions and landings
  without clearance).
- Departure and approach control with vectors, altitude assignments and handoffs between
  frequencies.
- Radio frequencies tuned on the HUD, so the right controller answers on the right frequency.
- Speech for the controllers using the operating system's text to speech (done on 2026-12-07 with
  macOS's `say`), and later speech recognition for the pilot's replies.
- ATIS with the weather, active runway and altimeter setting, built from the sim's own weather
  (done on 2026-12-07; a real altimeter setting needs a pressure model).

## Traffic

- AI aircraft that taxi, take off, fly circuits or simple routes, and land, using the same
  JSBSim model or a much cheaper kinematic model for distant aircraft (done on 2026-12-07 with
  scripted paths at the departure airport; other airports, other types and turns after take-off
  are still to add).
- Parked airliners at stands so busy airports don't look empty (done on 2026-12-07 with our 777 at
  the departure airport; other types and liveries, and cheaper rendering, are still to add).
- Live traffic from public ADS-B feeds as an optional mode, shown as simple models.
- TCAS with traffic symbols on the display and resolution advisories.

## Aircraft systems and the cockpit

- Engine start from cold and dark, with the APU, bleed air and fuel cutoff levers.
- Electrical, hydraulic and fuel systems with failures that can be switched on for training.
- A full 3D cockpit for the 777 with working primary flight displays, the mode control panel and
  the overhead panel, clicked with the mouse (done on 2026-12-09 with live PFD, ND, engine and lower
  displays, the MCP readout and moving controls; clicking switches with the mouse is still to add).
- Aircraft lights (nav lights, strobes, beacon, landing lights and cabin window glow), done on
  2026-12-07.
- Weight and balance with payload and fuel settings, and V-speeds computed for take-off.
- Warnings such as stall warning, overspeed, GPWS callouts ("five hundred", "retard"), and the
  master caution (warnings, spoken radio altitude callouts and "retard" done on 2026-12-07; DON'T
  SINK, TOO LOW FLAPS, GLIDESLOPE, MINIMUMS, the stick shaker and the overspeed clacker done on
  2026-12-09; terrain warnings from a terrain database and the master caution are still to add).
- Sound for the engines, wind, gear, flaps, touchdown and cockpit callouts (done on 2026-12-07,
  synthesized rather than recorded; the APU, switches and cabin chimes are still to add).

## Weather and the world

- Wind, gusts and turbulence (done on 2026-12-07).
- Clouds and fog from the command line (done on 2026-12-07), next driven from live METARs for the
  nearest airport, with several cloud layers.
- Rain and snow, wet runways that lengthen the stopping distance, and icing.
- Live weather download, and weather that changes over a flight.
- Seasons and snow cover on the terrain, and water that moves.
- Autogen buildings and trees outside airports from OpenStreetMap, so cities look like cities (done
  on 2026-12-09 from Overture and OpenStreetMap in the open world; Cesium's photorealistic tiles
  already have their own).

## Simulation and usability

- A choice of aircraft in the start menu (done on 2026-12-10). The menu itself (airport, runway, gate or final, time,
  weather, route and traffic) was done on 2026-12-07.
- Save and load a flight (pause and simulation rate up to 4x were done on 2026-12-07).
- Replay of the last few minutes from any camera.
- Joystick, rudder pedal and throttle quadrant setup with custom bindings and curves (done on
  2026-12-09 through IOKit on macOS, with a Controls panel).
- In-flight panels for ATC, navigation, the autopilot, the aircraft, location, the map and options
  (done on 2026-12-08), next a weather panel that changes the weather without reloading.
- More aircraft, starting with the 737, A320 and C172 that the web sim already has (done on
  2026-12-10 with our own models and cockpits; the A320's autopilot needs tuning, and traffic and
  parked aircraft are still all 777s).
- Multiplayer, where two players can see each other at the same airport.
- A flight log that records each flight's route, times and landing rate (take-offs and landings
  with the landing rate done on 2026-12-07 in Game/Saved/FlightLog.csv; routes and block times are
  still to add).
- VR support.
