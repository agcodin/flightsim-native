# FlightSim Native

![A 777 crossing the shoreline on short final to San Francisco's runway 28L](docs/screens/hero_final_28L.jpg)

A desktop flight simulator for macOS, written in C++ on Unreal Engine 5.8. JSBSim flies the aircraft
and Cesium for Unreal streams the globe. You can fly a Boeing 777-300ER, a Boeing 737-800, an Airbus
A320-200 or a Cessna 172S from airports around the world.

It is about 36,000 lines of C++ for the game and 6,000 lines of Python that build the aircraft in
Blender. JSBSim, Cesium and Unreal are other people's work and are credited below.

| | |
| --- | --- |
| ![The 777 over San Francisco Bay](docs/screens/b777_front.jpg) | ![The A320 over San Francisco Bay](docs/screens/a320_final.jpg) |
| ![Runway 28L at night from the 777's flight deck](docs/screens/deck_777_night.jpg) | ![The 777 crossing the approach lights of runway 28L at night](docs/screens/final_28L_night.jpg) |
| ![A 777 at San Francisco's gate B11, built for large aircraft](docs/screens/gate_b11.jpg) | ![The same gate at night](docs/screens/gate_b11_night.jpg) |
| ![Lightning beyond the terminal in a thunderstorm](docs/screens/gate_b11_storm.jpg) | ![The start menu](docs/screens/start_menu.png) |
| ![The 777 flight deck on final](docs/screens/deck_777_final.jpg) | ![The Cessna 172 over the bay with SFO ahead](docs/screens/c172_bay.jpg) |

## What is in it

- **Aircraft built from published dimensions.** Python scripts generate each model in Blender, with a
  bone for every flap, slat, spoiler, door and wheel. The game moves those bones from the flight
  model's state each frame.
- **Working flight decks.** The 777 has modelled electrical, hydraulic, fuel, air and APU systems, so
  a cold and dark start follows the real order. Fires, engine failures, decompression and leaks can be
  switched on by hand or left to chance.
- **An autopilot that lands.** It flies LNAV and VNAV routes, holds, ILS approaches and autolands on
  the airliners, with TCAS and terrain warnings running alongside.
- **Air traffic control.** Ground, tower and approach talk to you and to the AI traffic. Taxi
  clearances follow OpenStreetMap's taxiways.
- **Airports from open data.** Runways, markings, lights, signs, stands and jet bridges are generated
  from OurAirports and OpenStreetMap when you arrive.
- **Weather.** Pick rain, snow, fog or a thunderstorm, load the airport's latest report, or let the sim
  choose. The runway in use, the taxi route and the arrival gate also change from flight to flight.
- **A globe with no account needed.** A small server inside the game turns open elevation data into
  Cesium terrain tiles, so the world loads without an access token.

## How it is tested

`tools/suite.py` flies 23 scripted cases without a window and reads the results from the log. They
cover take-offs, rejected take-offs, autolands, pushback, taxi, a cold start, TCAS and windshear. All
23 passed on 1 January 2027. In that run the 777 touched down 389 m past the threshold, 0.5 m off
the centreline and at 304 feet per minute.

The [performance notes](docs/MANUAL.md#performance) go through how the stutters were found and fixed.
In the last pass, cheaper shadows took the median frame on a San Francisco take-off from 14.6 ms to
12.6 ms at 1080p on an Apple M5 Pro.

## Try it

There is no packaged download yet, so you build it with Unreal Engine 5.8 on an Apple silicon Mac.
The steps are in the [manual](docs/MANUAL.md), and [Getting started](docs/GETTING_STARTED.md) walks
through a first flight. If you only want a look, the older
[browser version](https://github.com/agcodin/flightsim) needs no engine.

- [Manual](docs/MANUAL.md) covers every feature, control and command line flag.
- [777 geometry](docs/777-300ER-geometry.md) lists the dimensions and their sources.
- [Research notes](docs/research/README.md) cover airports, ground operations and cockpits.

## Licences and credits

The flight models are treated as GPL-2.0-or-later, and [FDM/README.md](FDM/README.md) says where each
came from. JSBSim is LGPL-2.1, its Unreal plugin is MIT and Cesium for Unreal is Apache-2.0. Unreal
Engine is under Epic's EULA. The [full list](docs/MANUAL.md#licences) covers the data as well.

The sim's ground pictures are Esri World Imagery (Esri, Maxar, Earthstar Geographics), under Esri's terms
of use. The screenshots above were taken with the `-OpenImagery` option, which is softer up close. It uses
the USGS National Map (public domain) in the US and, elsewhere,
[EOxCloudless](https://cloudless.eox.at) by EOX IT Services GmbH (contains modified Copernicus Sentinel
data 2016), under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Terrain is from AWS Terrain
Tiles (Mapzen), airports from OurAirports, and map data © OpenStreetMap contributors.
