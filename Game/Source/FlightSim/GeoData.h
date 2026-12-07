#pragma once

#include "CoreMinimal.h"

/** EGM96 geoid heights from Game/Data/egm96_30min.bin (see tools/make_geoid.py). */
struct FLIGHTSIM_API FGeoid
{
	/** Metres from the WGS84 ellipsoid up to mean sea level; 0 if the table is missing. */
	static double Height(double LatDeg, double LonDeg);
};

/** One end of a runway. Elevations are metres above the ellipsoid once resolved. */
struct FRunwayEnd
{
	FString Ident;
	double Lat = 0, Lon = 0;
	double ElevationFt = 0;   // published; 0 when OurAirports has none
	double DisplacedM = 0;
};

struct FRunway
{
	FRunwayEnd Ends[2];
	double LengthM = 0, WidthM = 0;
	/** Ellipsoid heights of the two ends, valid once bResolved. */
	double HeightM[2] = { 0, 0 };
	bool bResolved = false;

	bool NeedsTerrainElevation() const { return Ends[0].ElevationFt == 0 || Ends[1].ElevationFt == 0; }
	/** True heading from end 0 to end 1. */
	double HeadingDeg() const;
};

struct FAirport
{
	FString Icao, Name, City;
	double Lat = 0, Lon = 0;  // mean of the runway ends
	TArray<FRunway> Runways;
};

/**
 * The airports in Game/Data/runways.json: every open runway of 3,000 ft or more in OurAirports
 * (public domain), built by tools/make_runways.py.
 */
class FLIGHTSIM_API FAirportDatabase
{
public:
	static FAirportDatabase& Get();

	const FAirport* Find(const FString& Icao) const;
	FAirport* Find(const FString& Icao);
	/** Airports whose reference point lies within RadiusM of the point. */
	TArray<FAirport*> Near(double Lat, double Lon, double RadiusM);
	/** Runways that overlap a lat/lon box (with the box grown by MarginM). */
	TArray<FRunway*> RunwaysIn(double South, double West, double North, double East, double MarginM);

	/**
	 * Fills in HeightM from the published elevations plus the geoid. Ends without one take
	 * TerrainHeightMsl(lat, lon), which must return metres above sea level.
	 */
	static void Resolve(FRunway& Rwy, TFunctionRef<double(double, double)> TerrainHeightMsl);

	int32 Num() const { return Airports.Num(); }

private:
	FAirportDatabase();
	TArray<FAirport> Airports;
	TMap<FString, int32> ByIcao;
	TMultiMap<int32, int32> ByCell;   // 1 degree cells -> airport index
	static int32 Cell(int32 LatI, int32 LonI) { return (LatI + 90) * 360 + ((LonI + 540) % 360); }
};

namespace Geo
{
	constexpr double EarthRadiusM = 6371008.8;
	double DistanceM(double Lat0, double Lon0, double Lat1, double Lon1);
	double BearingDeg(double Lat0, double Lon0, double Lat1, double Lon1);
	/** The point DistM along a true heading, on a sphere (good to centimetres over a few km). */
	void Offset(double Lat, double Lon, double HeadingDeg, double DistM, double& OutLat, double& OutLon);
}
