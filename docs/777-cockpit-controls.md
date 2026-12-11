# 777 flight deck controls

Every control the 777 cockpit builds is tagged in code (`K.Control` in `Game/Source/FlightSim/CockpitLayouts.cpp`) with its panel, kind, position and what it does. Hovering the mouse over one in the game shows its tag. The controls that work are marked **working** below. They are the flight deck lights and the switches a cold and dark start needs (battery, ground power, APU, generators, bleed air, fuel pumps, engine start and fuel control, hydraulic pumps, exterior lights), run by `Game/Source/FlightSim/AircraftSystems.cpp`. Start cold and dark with the menu's checkbox or `-ColdDark` with `-Gate=`. Regenerate this list with `-DumpCockpitControls`, which writes `Game/Saved/CockpitControls.csv`.

252 controls.


## CAPTAIN PANEL

| Control | Kind | What it does |
|---|---|---|
| CLOCK CHR | button | starts, stops and resets the chronograph; ET and date buttons round the dial |
| INBOARD DSPL | knob | picks what the inboard display shows, ND, NAV, MFD or EICAS |
| AIR DATA ATT | button | switches to the alternate air data and attitude source |
| NAV SOURCE | button | switches the navigation source |
| FMC SEL | button | picks the left or right FMC |
| DSPL CTRL | button | switches display control to the alternate source |

## FIRST OFFICER PANEL

| Control | Kind | What it does |
|---|---|---|
| CLOCK CHR | button | starts, stops and resets the chronograph; ET and date buttons round the dial |
| INBOARD DSPL | knob | picks what the inboard display shows, ND, NAV, MFD or EICAS |
| AIR DATA ATT | button | switches to the alternate air data and attitude source |
| NAV SOURCE | button | switches the navigation source |
| FMC SEL | button | picks the left or right FMC |
| DSPL CTRL | button | switches display control to the alternate source |

## STANDBY

| Control | Kind | What it does |
|---|---|---|
| ISFD BARO | knob | sets the standby display's altimeter setting; push for STD |

## GND PROX

| Control | Kind | What it does |
|---|---|---|
| FLAP OVRD | button | silences the too low flaps alert |
| GEAR OVRD | button | silences the too low gear alert |
| TERR OVRD | button | turns off the look-ahead terrain alerts |
| ALTN GEAR | button | lowers the gear by the alternate system |
| HDG REF | button | heading reference NORM or TRUE |
| G/S INHB | button | silences the below glideslope alert |

## CENTER PANEL

| Control | Kind | What it does |
|---|---|---|
| LANDING GEAR | lever | raises or lowers the landing gear, UP or DN |
| AUTOBRAKE | knob | autobrake setting, RTO, OFF, DISARM, 1, 2, 3, 4 or MAX AUTO |

## MCP

| Control | Kind | What it does |
|---|---|---|
| IAS/MACH | knob | sets the target speed; push to open the speed window in VNAV |
| HDG/TRK | knob | sets the target heading; push for HDG SEL, outer ring is the bank limit |
| ALTITUDE | knob | sets the target altitude; push to step VNAV or level off, outer ring picks 100 or 1000 ft |
| V/S WHEEL | knob | sets the vertical speed or flight path angle |
| A/P DISENGAGE | lever | bar pulled down to disconnect the autopilot and block its engagement |
| F/D | button | flight director switch, ON or OFF |
| A/T | button | engages the autothrottle in the speed mode |
| LNAV | button | arms lateral navigation along the FMC route |
| VNAV | button | arms vertical navigation on the FMC profile |
| FLCH | button | flight level change, climbs or descends at the set speed |
| A/P | button | engages the autopilot |
| HOLD | button | heading or track hold |
| LOC | button | arms the localizer |
| APP | button | arms the localizer and glideslope for an approach |

## EFIS CONTROL L

| Control | Kind | What it does |
|---|---|---|
| MINS | knob | sets the decision height or altitude; outer ring picks RADIO or BARO, push resets |
| BARO | knob | sets the altimeter setting; outer ring picks IN or HPA, push selects STD |
| MODE | knob | navigation display mode, APP, VOR, MAP or PLN; push for the centred view |
| RANGE | knob | navigation display range, 10 to 640 nm; push for TFC |
| VOR/ADF L | toggle | shows the VOR or ADF pointer on the navigation display, or turns it off |
| VOR/ADF R | toggle | shows the VOR or ADF pointer on the navigation display, or turns it off |
| WXR | button | weather radar on the ND |
| STA | button | stations |
| WPT | button | waypoints |
| ARPT | button | airports |
| DATA | button | route data |
| POS | button | position data |
| TERR | button | terrain on the ND |

## EFIS CONTROL R

| Control | Kind | What it does |
|---|---|---|
| MINS | knob | sets the decision height or altitude; outer ring picks RADIO or BARO, push resets |
| BARO | knob | sets the altimeter setting; outer ring picks IN or HPA, push selects STD |
| MODE | knob | navigation display mode, APP, VOR, MAP or PLN; push for the centred view |
| RANGE | knob | navigation display range, 10 to 640 nm; push for TFC |
| VOR/ADF L | toggle | shows the VOR or ADF pointer on the navigation display, or turns it off |
| VOR/ADF R | toggle | shows the VOR or ADF pointer on the navigation display, or turns it off |
| WXR | button | weather radar on the ND |
| STA | button | stations |
| WPT | button | waypoints |
| ARPT | button | airports |
| DATA | button | route data |
| POS | button | position data |
| TERR | button | terrain on the ND |

## DISPLAY SELECT

| Control | Kind | What it does |
|---|---|---|
| ENG | button | secondary engine page |
| STAT | button | status page |
| ELEC | button | electrical synoptic |
| HYD | button | hydraulic synoptic |
| FUEL | button | fuel synoptic |
| AIR | button | air synoptic |
| DOOR | button | door synoptic |
| GEAR | button | gear synoptic |
| FCTL | button | flight control synoptic |
| CAM | button | cameras |
| CHKL | button | electronic checklist |
| COMM | button | datalink messages |
| NAV | button | navigation page |
| CANC | button | cancels the cautions on EICAS |
| RCL | button | recalls the cautions |

## GLARESHIELD L

| Control | Kind | What it does |
|---|---|---|
| MASTER WARNING | button | lit red for a warning; push to silence and reset |
| MASTER CAUTION | button | lit amber for a caution; push to silence and reset |

## GLARESHIELD R

| Control | Kind | What it does |
|---|---|---|
| MASTER WARNING | button | lit red for a warning; push to silence and reset |
| MASTER CAUTION | button | lit amber for a caution; push to silence and reset |

## LANDING LIGHTS   WIPER

| Control | Kind | What it does |
|---|---|---|
| LANDING L (**working**) | toggle | left landing light |
| LANDING N (**working**) | toggle | nose landing light |
| LANDING R (**working**) | toggle | right landing light |
| TURNOFF L (**working**) | toggle | left runway turnoff light |
| TURNOFF R (**working**) | toggle | right runway turnoff light |
| WIPER L | knob | captain's windshield wiper, OFF, INT, LOW or HIGH |

## PASS SIGNS   FLIGHT DECK LIGHTS

| Control | Kind | What it does |
|---|---|---|
| NO SMOKING | knob | no smoking signs, OFF, AUTO or ON |
| SEATBELTS | knob | seatbelt signs, OFF, AUTO or ON |
| DOME (**working**) | knob | dome light, OFF to BRIGHT |
| MASTER BRIGHT (**working**) | knob | backlighting of every panel |
| GLARESHIELD FLOOD (**working**) | knob | floods the main instrument panel |
| STORM (**working**) | toggle | all flight deck lights full bright |

## EXTERIOR LIGHTS   WIPER

| Control | Kind | What it does |
|---|---|---|
| BEACON (**working**) | toggle | red anti-collision beacons |
| NAV (**working**) | toggle | navigation lights |
| LOGO (**working**) | toggle | tail logo lights |
| WING (**working**) | toggle | wing inspection lights |
| STROBE (**working**) | toggle | white strobes |
| TAXI (**working**) | toggle | nose gear taxi light |
| WIPER R | knob | first officer's windshield wiper, OFF, INT, LOW or HIGH |

## EMERGENCY LIGHTS   PASS OXYGEN   EVAC

| Control | Kind | What it does |
|---|---|---|
| EMER LIGHTS | guarded | emergency lights, OFF, ARMED or ON |
| PASS OXYGEN | guarded | drops the cabin oxygen masks |
| EVAC COMMAND | button | sounds the evacuation alarm in the cabin |
| EVAC HORN | button | silences the evacuation horn |

## ENGINE START

| Control | Kind | What it does |
|---|---|---|
| START L (**working**) | knob | left engine start selector, START or NORM |
| START R (**working**) | knob | right engine start selector, START or NORM |
| AUTOSTART (**working**) | button | automatic start sequence on or off |
| IGNITION (**working**) | knob | igniters 1, 2 or BOTH |
| EEC MODE L | button | left engine control, NORM or ALTN |
| EEC MODE R | button | right engine control, NORM or ALTN |

## BLEED AIR   ANTI-ICE   WINDOW HEAT

| Control | Kind | What it does |
|---|---|---|
| ENG BLEED L (**working**) | button | left engine bleed valve |
| ISLN L | button | left isolation valve |
| APU BLEED (**working**) | button | APU bleed valve |
| ISLN R | button | right isolation valve |
| ENG BLEED R (**working**) | button | right engine bleed valve |
| ENG ANTI-ICE L | knob | left engine anti-ice, OFF, AUTO or ON |
| WING ANTI-ICE | knob | wing anti-ice, OFF, AUTO or ON |
| ENG ANTI-ICE R | knob | right engine anti-ice, OFF, AUTO or ON |
| WDO HEAT L SIDE | button | heats the captain's side window |
| WDO HEAT L FWD | button | heats the captain's windshield |
| WDO HEAT R FWD | button | heats the first officer's windshield |
| WDO HEAT R SIDE | button | heats the first officer's side window |

## HYDRAULIC

| Control | Kind | What it does |
|---|---|---|
| ENG PUMP L (**working**) | button | left engine-driven pump |
| ENG PUMP R (**working**) | button | right engine-driven pump |
| ELEC PUMP C1 (**working**) | button | centre system electric pump 1 |
| ELEC PUMP C2 (**working**) | button | centre system electric pump 2 |
| DEMAND L | knob | left demand pump, OFF, AUTO or ON |
| AIR DEMAND C1 | knob | centre air demand pump 1, OFF, AUTO or ON |
| AIR DEMAND C2 | knob | centre air demand pump 2, OFF, AUTO or ON |
| DEMAND R | knob | right demand pump, OFF, AUTO or ON |
| RAM AIR TURBINE | guarded | deploys the ram air turbine |

## FUEL

| Control | Kind | What it does |
|---|---|---|
| JETTISON ARM | guarded | arms fuel jettison |
| NOZZLE L | knob | opens the left jettison nozzle |
| NOZZLE R | knob | opens the right jettison nozzle |
| FUEL TO REMAIN | knob | sets the fuel left after jettison |
| FWD PUMP L (**working**) | button | left forward boost pump |
| AFT PUMP L (**working**) | button | left aft boost pump |
| FWD PUMP R (**working**) | button | right forward boost pump |
| AFT PUMP R (**working**) | button | right aft boost pump |
| CTR PUMP L (**working**) | button | centre tank left pump |
| XFEED FWD (**working**) | button | forward crossfeed valve |
| XFEED AFT (**working**) | button | aft crossfeed valve |
| CTR PUMP R (**working**) | button | centre tank right pump |

## AIR CONDITIONING   CARGO FIRE

| Control | Kind | What it does |
|---|---|---|
| TEMP FLT DECK | knob | flight deck temperature |
| TEMP CABIN | knob | cabin temperature |
| TEMP CARGO | knob | aft cargo temperature |
| PACK L (**working**) | button | left air conditioning pack |
| TRIM AIR L | button | left trim air |
| TRIM AIR R | button | right trim air |
| PACK R (**working**) | button | right air conditioning pack |
| RECIRC UPPER | button | upper recirculation fans |
| RECIRC LOWER | button | lower recirculation fans |
| CARGO FIRE FWD | guarded | arms the forward cargo fire bottles |
| CARGO DISCH | button | discharges the armed cargo fire bottles |
| CARGO FIRE AFT | guarded | arms the aft cargo fire bottles |

## ADIRU   FLIGHT CONTROLS

| Control | Kind | What it does |
|---|---|---|
| ADIRU (**working**) | button | powers the air data inertial reference unit |
| PRIMARY FLT COMPUTERS | guarded | disconnects the flight computers for direct mode |
| THRUST ASYM COMP | button | thrust asymmetry compensation, on or off |

## ELECTRICAL   APU

| Control | Kind | What it does |
|---|---|---|
| BATTERY (**working**) | button | connects the main battery |
| APU (**working**) | knob | APU selector, OFF, ON or START |
| EXT PWR PRI (**working**) | button | connects primary ground power |
| IFE PASS SEATS | button | power to the cabin entertainment |
| CABIN UTILITY | button | power to galleys and cabin |
| BUS TIE L (**working**) | button | left bus tie breaker |
| BUS TIE R (**working**) | button | right bus tie breaker |
| APU GEN (**working**) | button | APU generator |
| GEN CTRL L (**working**) | button | left engine generator |
| GEN CTRL R (**working**) | button | right engine generator |
| EXT PWR SEC (**working**) | button | connects secondary ground power |
| BACKUP GEN L | button | left backup generator |
| DRIVE DISC L | guarded | disconnects the left generator drive |
| DRIVE DISC R | guarded | disconnects the right generator drive |
| BACKUP GEN R | button | right backup generator |

## PRESSURIZATION

| Control | Kind | What it does |
|---|---|---|
| OUTFLOW FWD | button | forward outflow valve, AUTO or MAN |
| OUTFLOW AFT | button | aft outflow valve, AUTO or MAN |
| OUTFLOW MAN | knob | drives the outflow valves open or closed in manual |
| LANDING ALT | knob | sets the landing altitude by hand, push for AUTO |

## FORWARD AISLE STAND

| Control | Kind | What it does |
|---|---|---|
| CDU L | keyboard | captain's control display unit, the FMC keyboard for the route, performance and radios |
| CDU R | keyboard | first officer's control display unit, the FMC keyboard |

## RADIO TUNING L

| Control | Kind | What it does |
|---|---|---|
| VHF L | button | tunes the left VHF |
| VHF C | button | tunes the centre VHF |
| VHF R | button | tunes the right VHF |
| HF | button | tunes the HF radio |
| TUNE | knob | sets the standby frequency |
| TRANSFER | button | swaps active and standby |

## ENGINE   APU FIRE

| Control | Kind | What it does |
|---|---|---|
| FIRE L | fire handle | left engine fire switch, pull to shut off, turn to discharge a bottle |
| FIRE APU | fire handle | APU fire switch, pull to shut off, turn to discharge |
| FIRE R | fire handle | right engine fire switch, pull to shut off, turn to discharge a bottle |
| FIRE TEST | button | tests the fire and overheat warnings |

## RADIO TUNING R

| Control | Kind | What it does |
|---|---|---|
| VHF L | button | tunes the left VHF |
| VHF C | button | tunes the centre VHF |
| VHF R | button | tunes the right VHF |
| HF | button | tunes the HF radio |
| TUNE | knob | sets the standby frequency |
| TRANSFER | button | swaps active and standby |

## AUDIO CONTROL L

| Control | Kind | What it does |
|---|---|---|
| MIC VHF L | button | transmits on the left VHF |
| MIC VHF C | button | transmits on the centre VHF |
| MIC VHF R | button | transmits on the right VHF |
| MIC INT | button | transmits on the interphone |
| VOL VHF L | knob | receive volume, left VHF |
| VOL VHF C | knob | receive volume, centre VHF |
| VOL VHF R | knob | receive volume, right VHF |
| VOL INT | knob | interphone volume |
| PA | button | cabin address |
| CAB | button | calls the cabin crew |

## AFT AISLE STAND

| Control | Kind | What it does |
|---|---|---|
| CDU C | keyboard | centre control display unit, the backup FMC keyboard and datalink |

## AUDIO CONTROL R

| Control | Kind | What it does |
|---|---|---|
| MIC VHF L | button | transmits on the left VHF |
| MIC VHF C | button | transmits on the centre VHF |
| MIC VHF R | button | transmits on the right VHF |
| MIC INT | button | transmits on the interphone |
| VOL VHF L | knob | receive volume, left VHF |
| VOL VHF C | knob | receive volume, centre VHF |
| VOL VHF R | knob | receive volume, right VHF |
| VOL INT | knob | interphone volume |
| PA | button | cabin address |
| CAB | button | calls the cabin crew |

## WEATHER RADAR

| Control | Kind | What it does |
|---|---|---|
| WXR TILT | knob | radar antenna tilt |
| WXR GAIN | knob | radar gain |
| WXR MODE | knob | WX, WX+T or MAP |
| WXR TEST | button | tests the radar |
| WXR SYS | button | picks the left or right radar |

## TRANSPONDER   TRIM

| Control | Kind | What it does |
|---|---|---|
| XPDR CODE | knob | sets the squawk code |
| XPDR MODE | knob | STBY, ALT OFF, XPDR, TA ONLY or TA/RA |
| AILERON TRIM | toggle | aileron trim, both switches together |
| RUDDER TRIM | knob | rudder trim, turn left or right, centre button cancels |

## FLIGHT DECK LIGHTS   PRINTER

| Control | Kind | What it does |
|---|---|---|
| AISLE FLOOD (**working**) | knob | floods the aisle stand |
| MAP (**working**) | knob | the pilots' map lights |
| CHART (**working**) | knob | the chart lights by the side windows |
| PRINTER | button | prints datalink messages |

## CONTROL STAND

| Control | Kind | What it does |
|---|---|---|
| THRUST LEVER L | lever | sets the engine's thrust, idle to full |
| REVERSE LEVER L | lever | lifted at idle on the ground to deploy the thrust reverser |
| STAB CUTOUT L | guarded | cuts the hydraulic power to the stabilizer trim, NORM or CUTOUT |
| FUEL CONTROL L (**working**) | toggle | RUN opens the engine's fuel valve and starts it, CUTOFF shuts it down |
| THRUST LEVER R | lever | sets the engine's thrust, idle to full |
| REVERSE LEVER R | lever | lifted at idle on the ground to deploy the thrust reverser |
| STAB CUTOUT R | guarded | cuts the hydraulic power to the stabilizer trim, NORM or CUTOUT |
| FUEL CONTROL R (**working**) | toggle | RUN opens the engine's fuel valve and starts it, CUTOFF shuts it down |
| SPEED BRAKE | lever | raises the spoilers in flight; ARMED deploys them on touchdown |
| ALTN PITCH TRIM | lever | both levers together trim the stabilizer when the normal trim fails |
| FLAP LEVER | lever | flap and slat setting, UP, 1, 5, 15, 20, 25 or 30 |
| PARKING BRAKE | lever | pull with the brake pedals pressed to set the parking brake |

## AFT AISLE STAND

| Control | Kind | What it does |
|---|---|---|
| CURSOR CONTROL L | button | touch pad and select buttons that move a cursor on the displays |
| CURSOR CONTROL R | button | touch pad and select buttons that move a cursor on the displays |

## CAPTAIN

| Control | Kind | What it does |
|---|---|---|
| OXYGEN MASK | button | squeeze the red levers to pull out the quick-donning mask; TEST/RESET checks the flow |
| TILLER | knob | steers the nose wheel on the ground, up to 70 degrees |
| A/P DISCONNECT | button | button on the yoke's outer horn, disconnects the autopilot |
| STAB TRIM | toggle | pair of switches on the yoke, trims the nose up or down |
| MIC | toggle | push to talk on the selected radio |

## FIRST OFFICER

| Control | Kind | What it does |
|---|---|---|
| OXYGEN MASK | button | squeeze the red levers to pull out the quick-donning mask; TEST/RESET checks the flow |
| TILLER | knob | steers the nose wheel on the ground, up to 70 degrees |
| A/P DISCONNECT | button | button on the yoke's outer horn, disconnects the autopilot |
| STAB TRIM | toggle | pair of switches on the yoke, trims the nose up or down |
| MIC | toggle | push to talk on the selected radio |
