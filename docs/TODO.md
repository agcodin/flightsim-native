# What to do next

A hundred tasks for FlightSim Native, grouped by area and roughly ordered inside each group. The
first twenty come from the open items in the README and `docs/research/`. Items marked *(check)*
need a look at the code first, because the feature may already partly exist.

## Testing and performance

1. **Test the new airport work at other airports.** Stands, runway extras, ILS holds and the fence
   were only checked at SFO. Fly a small field (KHAF), an odd layout (KJFK) and a foreign airport
   (EGLL), with screenshots and a log check at each one.
2. *(done)* **Check all four cockpits at night.** Run `-Time=21` in every flight deck and make sure the
   lettering is readable without glowing too much, and that the screens don't drown it.
3. **Measure what the new scenery costs.** Run `-benchmark` at SFO with and without the fence,
   vehicles and turnarounds, and merge meshes or add distance cut-offs if something is slow.
4. **Build a set of test airports.** Pick ten airports that cover big hubs, small fields, water
   runways, mountains and missing OSM data, and run all of them in one overnight script.
5. **Save screenshots per commit and compare them.** Take the same ShotCam shots after each change
   and flag images that differ a lot from the last run, so visual breaks get caught early.
6. **Add take-off and landing tests for all four types.** The 777 and C172 take-off tests pass, so
   add the 737 and A320 and an autoland on each, and make them fail loudly on a bad touchdown.
7. **Profile the OSM building pass.** Time how long the first visit to a big airport takes to build
   taxiways, buildings and stands, and move the slow parts off the game thread.
8. **Limit memory at long sessions.** Fly for an hour across several airports and check that
   airports left behind are freed and memory doesn't keep climbing.
9. *(done)* **Handle Overpass failures cleanly.** Show the player a short note when an airport's map data
   couldn't load, and retry in the background, so they don't just see a bare runway.
10. **Test on a slower Mac.** Find the settings that keep 60 fps on a base M-series laptop, and add
    a low preset that turns off the fence, vehicles and far floodlights.

## Airports

11. *(done)* **Fire station and perimeter road.** Place the station near the runway midpoint from OSM when
    mapped, or a plain generated one, with a road just inside the fence (research item 16).
12. *(done)* **Blast fences.** Take them from OSM where mapped, and place them behind runway ends that have
    a road close behind.
13. *(done)* **A windsock at mid-runway.** Long runways have a third windsock near the middle (research
    item 14), placed with the same spot search as the end windsocks.
14. *(already there)* **Runway light colours.** Edge lights turn yellow for the last 2,000 ft, and
    centreline lights go red and white and then red near the end (research item 13).
15. *(done)* **Stand numbers on the ground.** Paint each stand's name from OSM in yellow at the lead-in line
    so it can be read from the flight deck while turning in.
16. *(done)* **Parking guidance boards.** A board on the terminal wall in front of each jet bridge stand
    counts down the distance to the stop bar for the player and shows STOP at the right spot.
17. **Stand data.** Keep radius, allowed types, jet bridge link and stop positions per stand
    (research item 20), and use it for parking, the guidance boards and traffic.
18. *(already there)* **Runway end and touchdown zone lights.** Make sure every precision runway has its
    green threshold bar, red end bar and the white touchdown zone rows.
19. *(done)* **Taxiway edge lights in blue.** Add blue edge lights on taxiways that have no
    centreline lights, which is most of them at small airports.
20. *(already there)* **Taxiway direction and location signs.** Yellow signs at junctions that point to each taxiway,
    and black location signs naming the one you're on, built from the OSM taxi graph.
21. **Runway exit signs.** Signs before each high-speed exit naming the taxiway, on the side it
    turns to.
22. *(done)* **Taxiway names painted on the ground.** Yellow letters on black at main junctions, the way big
    airports paint them for low visibility.
23. **De-icing pads.** Mark the pads from OSM and park de-icing trucks on them, used in winter
    weather later on.
24. *(done)* **A control tower model.** Build a generic tower where OSM maps one and the building is missing
    or too plain, and put the beacon on it.
25. **Terminal shapes.** Give terminals glass fronts and a roof edge, since the OSM footprint
    alone makes them plain boxes.
26. **Car parks and roads near the terminal.** Fill OSM parking areas with parked cars and put
    moving cars on the kerbside road.
27. **Cargo aprons.** Park cargo 777s and 737s at cargo stands with container loaders instead of
    jet bridges.
28. *(done)* **Helipads.** Paint the H and the circle on OSM helipads, with green edge lights.
29. **Small airport details.** Tie-down rows, fuel pumps and hangars at general aviation fields,
    with Cessnas parked on the grass or ramp.
30. **Grass and dirt runways.** Draw unpaved runways as mown strips with edge markers, and give
    them more rolling friction in JSBSim.

## Cockpits

31. *(done)* **The 777 eye position.** Our eye sits 4.2 m behind the nose and Boeing's numbers suggest about
    2.3 m. Settle it from a photo or a published figure, then move the windows and panel together.
32. **The G1000 attitude display.** Draw a full-width horizon with speed and altitude tapes and the
    compass rose at the bottom, as the real PFD does.
33. **Radios you can tune.** Make NAV1 and COM1 settable, so the ILS only works when tuned and ATC
    only answers on the right frequency.
34. **A320 glareshield clipping.** Make the nose cross-section boxier so the glareshield and warning
    lights stop getting pushed inward.
35. **The Cessna streak.** Find the part of the outside mesh that shows in front of the panel and
    hide it from the cockpit camera.
36. **Clickable switches.** Let the mouse flip the gear lever, flaps, lights and autopilot buttons,
    with a small highlight on what's under the cursor.
37. *(already there)* **Moving levers.** Make the throttles, flap lever, speedbrake and gear handle move with the
    controls, the way the outside model's surfaces already do.
38. **An overhead panel.** Add a simple overhead with lights, fuel pumps, APU and engine start
    switches on the airliners.
39. **An FMC or MCDU screen.** Let the player type a route and see the legs page, tied to the
    existing `-Route=` LNAV and VNAV.
40. **EICAS and ECAM pages.** Show engine numbers, fuel and gear on the airliners' upper centre
    screens with the warnings and cautions they would show.
41. **Real Airbus displays.** Give the A320 its own PFD and ND look rather than reusing the
    Boeing-style drawing.
42. *(already there)* **A yoke and stick that move.** Animate the yokes, side sticks and rudder pedals from the
    player's inputs.
43. **Cockpit lights at night.** Add flood and dome lights the player can turn up and down, and
    panel backlighting on the switches.
44. **Head movement.** Add slight head motion from acceleration and turbulence in the cockpit
    camera, with an option to turn it off.
45. **Window frames and wipers.** Give the windows proper frame thickness and wipers that run in
    rain.

## Flight model and systems

46. **Failures.** Optional engine failures on take-off, stuck flaps, gear that won't extend and a
    dead PFD, with ATC and the autopilot reacting.
47. **Fuel use and weight.** *(check)* Burn fuel from the tanks through the flight, so landing
    weight and approach speeds come out right.
48. **A loading page.** Set passengers, cargo and fuel before the flight, and show the weight and
    balance with the take-off speeds it gives.
49. **Engine start sequence.** Start the engines from cold and dark with the APU, bleed air and
    starter, with N2 and EGT rising the way the real ones do.
50. **The APU.** Run it at the gate for power and air when the GPU isn't connected, with its own
    sound outside.
51. **Electrics and batteries.** A battery that drains, generators on the engines, and screens that
    go dark without power.
52. **Hydraulics.** Lose flight controls or brakes when the matching system fails, for the failure
    training.
53. **Ice on the wings.** Build ice in cloud below freezing and cut lift until anti-ice is on.
54. **Tyres and brakes that heat up.** Hard braking heats the brakes, and the next take-off gets a
    warning if they're too hot.
55. **Better ground handling.** Tune nosewheel steering and tyre friction for each type, and add
    skidding on wet runways.
56. *(done)* **Tail strikes and hard landings.** Detect them, show a message, and add them to the flight log.
57. **Autopilot modes.** *(check)* Add V/S, FLCH or OP CLB, and an approach mode that captures the
    localizer before the glideslope.
58. **Holding patterns.** Let LNAV fly a published hold at a fix, entering it the right way.

## Weather and the world

59. *(done)* **Live weather from METAR.** Fetch the departure airport's report at start and set the wind,
    cloud and visibility from it, with the ATIS reading it out.
60. **Rain and wet runways.** Rain on the windscreen, shiny wet paint and longer braking distances.
61. **Snow.** White ground near the airport, snowy runway edges and lower braking friction.
62. **Thunderstorms.** Tall cumulus clouds with lightning, turbulence inside them and storm cells
    on the weather radar.
63. **Several cloud layers.** Allow two or three layers at once, as a real METAR can report.
64. **Wind that changes with height.** Stronger wind aloft turning with altitude, so the approach
    has to correct as it comes down.
65. *(done)* **Time of day from the clock.** Start at the real local time at the airport by default, with
    `-Time=` still overriding it.
66. **Seasons.** Change tree and grass colour by the month and the latitude.
67. **Water with waves.** Add moving waves and sun glare on the water around SFO and other coastal
    airports.
68. **Landmarks.** Better models for a handful of famous buildings near airports, made by us and not
    copied.

## Traffic and ATC

69. **Airline liveries on AI traffic.** Paint each AI aircraft by its callsign prefix, as the web sim
    already does.
70. **Go-arounds by AI traffic.** Send an arrival around when the runway isn't clear, with the
    radio calls.
71. **Traffic warnings.** ATC tells the player about nearby traffic, and a TCAS display shows it.
72. **Holding when busy.** ATC sends the player to a hold when the arrival line is full.
73. **Departure and arrival procedures.** Clear the player on a named SID or STAR and fly it in LNAV.
74. **Real schedules.** Base AI departures and arrivals on realistic times and types for each
    airport, so a hub is busy at its peak hours.
75. **Traffic between airports.** Let AI aircraft that leave one airport arrive at the next one
    nearby rather than vanishing at 22 km.
76. **Helicopters and small planes.** Add pattern work at small fields and the odd helicopter.
77. **Ground vehicles that move around.** Tugs, buses and fuel trucks driving the service roads all
    the time, not only at turnarounds.
78. **Better readbacks.** Make the player's own readback optional and check it for the runway and
    altitude.
79. **Voice for the player.** Let the player speak the request with the Mac's speech recognition
    as an option.
80. **Multiplayer.** Share positions between players on a small server so friends can fly together.
    *(on hold, not planned for now)*

## Sound

81. **Sound for each type.** The sound is tuned to the 777's 22-blade GE90, so give the 737 and A320
    their CFM56 sound and the Cessna a piston engine and propeller.
82. **Outside sound.** A different mix from outside the aircraft, with the engines louder from
    behind.
83. **Cockpit sounds.** Clicks for switches, the autopilot disconnect tone and the master caution.
84. **Airport sound.** Other aircraft, APUs and vehicles heard at the gate.
85. **Rain and wind noise.** Rain on the windscreen and stronger wind noise at high speed.

## Interface and cameras

86. **A flight planner page.** Pick departure, arrival and route in the start menu and see it on a
    map before flying.
87. **Save and resume.** Save the flight's position, state and weather to continue later.
88. **Replay.** Record the last few minutes and play them back from any camera.
89. **Landing challenges.** Bring over the web sim's challenges with crosswinds and short runways and
    a score at the end.
90. **Free camera.** A drone camera the player can fly around the airport.
91. *(done)* **Tower camera.** A view from the control tower that follows the aircraft.
92. **Settings page.** Graphics quality, sound levels and key bindings in one menu, saved between
    runs.
93. **Joystick setup screen.** *(check)* Show each axis and button as it moves and let the player
    assign them.

## Release and documentation

94. **A build anyone can download.** Package a signed Mac build with caches for a few airports and
    publish it as a GitHub release. *(later)*
95. *(done)* **Licence check.** Go through every asset and library and list its licence, making sure the GPL
    parts and Esri imagery terms are met.
96. **A short video.** Record a take-off, approach and turnaround for the README and the release
    page.
97. *(done)* **A getting-started guide.** One page explaining how to start, take off, land and use ATC, for
    someone who has never flown a sim.
98. **Developer notes.** Explain the airport builder, the turnaround and the traffic code, so a new
    contributor can find their way.
99. **Windows build.** Check whether JSBSim and Cesium build on Windows and fix what doesn't.
100. **A project page.** Add the sim to the personal website with screenshots and the GitHub link.
