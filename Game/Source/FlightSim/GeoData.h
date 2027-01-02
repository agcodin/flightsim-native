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
	/** Grass and gravel strips are drawn without paint or lights. */
	enum class ESurface : uint8 { Paved, Grass, Gravel };
	ESurface Surface = ESurface::Paved;
	/** Ellipsoid heights of the two ends, valid once bResolved. */
	double HeightM[2] = { 0, 0 };
	bool bResolved = false;

	bool NeedsTerrainElevation() const { return Ends[0].ElevationFt == 0 || Ends[1].ElevationFt == 0; }
	/** True heading from end 0 to end 1. */
	double HeadingDeg() const;
};

/**
 * A taxiway centreline, or the outline of an apron, a taxiway mapped as an area or a building, from
 * OpenStreetMap. The terrain is flattened under all of them.
 */
struct FPavement
{
	enum class EKind : uint8 { Taxiway, TaxiwayArea, Apron, Building };
	enum class EUse : uint8 { Other, Terminal, Hangar, Tower, Parking, FireStation };
	EKind Kind = EKind::Taxiway;
	double WidthM = 0;               // taxiways only
	double HeightM = 0, MinHeightM = 0;  // buildings only: roof and underside above the ground
	EUse Use = EUse::Other;          // buildings only
	bool bHouse = false;             // buildings only: a house or other small home (building=house, detached, ...)
	int64 OsmId = 0;                 // the way's id, or minus the relation's
	FString Ref;                     // taxiways only: the name painted on its signs, e.g. "A" or "K1"
	TArray<FVector2D> LonLat;        // X longitude, Y latitude; areas are closed (last point = first)
	bool IsArea() const { return Kind != EKind::Taxiway; }
};

/**
 * A stand from OpenStreetMap (aeroway=parking_position): where the nose stops and the heading it
 * faces there, from the end of the lead-in line nearer the terminal, and the gate (aeroway=gate)
 * on the terminal beside it, if one is mapped.
 */
struct FAircraftType;

struct FStand
{
	/** The stand's number on the map. Airports reuse them between terminals, so LayOutStands makes the repeats "3#2", "3#3". */
	FString Ref;
	/** The number as painted and spoken, without that "#2". */
	FString Name() const { return Shown(Ref); }
	static FString Shown(const FString& Ref) { int32 At; return Ref.FindChar(TEXT('#'), At) ? Ref.Left(At) : Ref; }
	double Lat = 0, Lon = 0, HeadingDeg = 0;
	bool bHasGate = false;
	double GateLat = 0, GateLon = 0;
	/**
	 * The ICAO code letter the stand is built for: 'A' light aircraft, 'C' small airliners (737 and
	 * A320), 'E' large ones (777). Before LayOutStands it is a first guess from the spacing, 'A' to 'F'.
	 */
	TCHAR Code = 'C';
	/** Centre to centre distance to the stand beside it, metres (0 if it has none). */
	double PitchM = 0;
	/**
	 * Stands drawn over this one (indices into the airport's Stands): big airports paint one wide
	 * stand over two narrow ones and use one layout at a time, so only one of them can be taken.
	 */
	TArray<int32> Overlaps;

	/** Wingspan and length of the biggest aircraft a stand of this code letter is laid out for. */
	static double CodeSpanM(TCHAR Code);
	static double CodeLengthM(TCHAR Code);
};

struct FAirport
{
	FString Icao, Name, City;
	double Lat = 0, Lon = 0;  // mean of the runway ends
	/** Radio frequencies in MHz by station (TOWER, GROUND, APPROACH, DEPARTURE, CLEARANCE, ATIS, CTAF, UNICOM), from OurAirports. */
	TMap<FString, double> Frequencies;
	/** The frequency of one of its stations, or 0 when OurAirports lists none. */
	double FrequencyMhz(const FString& Station) const { const double* F = Frequencies.Find(Station.ToUpper()); return F ? *F : 0.0; }
	TArray<FRunway> Runways;
	FBox2D Bounds = FBox2D(ForceInit);  // runway ends, X longitude, Y latitude

	enum class EOsm : uint8 { NotLoaded, Loading, Loaded };
	EOsm Osm = EOsm::NotLoaded;
	/** The last OpenStreetMap request found no server; it is tried again at OsmRetryAt (FPlatformTime seconds). */
	bool bOsmFailed = false;
	int32 OsmFailures = 0;
	double OsmRetryAt = 0;
	TArray<FPavement> Pavements;
	/** Counts changes to Pavements made outside a full OpenStreetMap load (the vector tile stand-in), so the game mode rebuilds. */
	int32 PavementsVersion = 0;
	/** Pavements holds the vector tiles' taxiways and aprons while Overpass is unreachable. */
	bool bVectorPavements = false;
	TArray<FStand> Stands;
	/** The aerodrome's mapped outline, as lon/lat rings, for the perimeter fence. */
	TArray<TArray<FVector2D>> Boundary;
	/** Helipad centres, longitude and latitude. */
	TArray<FVector2D> Helipads;
	/** The stand with this ref (case ignored), or null. */
	const FStand* FindStand(const FString& Ref) const;
	/** Whether the stand's jet bridge can reach the type's first door. True for types that don't use one. */
	static bool BridgeReaches(const FStand& Stand, const FAircraftType& Type);
	/**
	 * The shortest path along OpenStreetMap's taxiway centrelines (ways that share a node join
	 * there) from the node nearest one point to the node nearest another. Via names the taxiways
	 * in order, with unnamed ones left out. False without taxiway data or if the two aren't joined.
	 */
	/** The shortest way along the taxiways. Any other Vary than 0 favours some taxiways over others, so
	 *  the way differs from flight to flight, but never by more than a third of the shortest. */
	bool FindTaxiRoute(double FromLat, double FromLon, double ToLat, double ToLon, TArray<FVector2D>& LonLatPath, TArray<FString>& Via, uint32 Vary = 0) const;
	/** The length of a path of (lon, lat) points at this airport, in metres. */
	double PathMetres(const TArray<FVector2D>& LonLatPath) const;

	/**
	 * Ellipsoid height of the airport's paved surface at a point: each runway's own profile on and
	 * near it, blended between runways by inverse fourth power of distance. Runways must be resolved.
	 */
	double SurfaceHeight(double Lat, double Lon) const;
	/** Taxiway width for ways OpenStreetMap gives none for, from the longest runway. */
	double DefaultTaxiwayWidthM() const;
	/**
	 * Some control towers are mapped as a plain building (JFK's and LaGuardia's). With no tower mapped,
	 * an airport's one slender building over 45 m that stands well above all the rest is taken for it.
	 */
	static void FindUnmarkedTower(TArray<FPavement>& Pavements);
	/** Pavements and buildings from an Overpass JSON answer. Any thread; touches nothing else. */
	static TArray<FPavement> ParseOverpass(const FString& Json, double DefaultWidthM);
	/**
	 * Woods and parks (closed outlines, X longitude, Y latitude) and single mapped trees from an
	 * Overpass answer. Any thread.
	 */
	/** What LayOutStands did, for its report. */
	struct FStandLayout { int32 Mapped = 0, Large = 0, Small = 0, Light = 0, Moved = 0, Dropped = 0, AtWall = 0; };
	/**
	 * Settles the stands once they are parsed and clear of buildings. Each is built for large airliners
	 * (code 'E', the 777) or small ones (code 'C', the 737 and A320) with full wingtip clearance to every
	 * neighbour. Stands a little too close are moved apart, and of stands drawn over each other some go.
	 */
	static void LayOutStands(TArray<FStand>& Stands, const TArray<FPavement>& Pavements, FStandLayout* Report = nullptr);
	/** True if the stand is built for this aircraft's size. */
	static bool StandTakes(const TArray<FStand>& Stands, const FStand& Stand, const FAircraftType& Type);
	bool StandTakes(const FStand& Stand, const FAircraftType& Type) const;
	/** The nearest stand built for this aircraft, a gate if there is one, or null. */
	const FStand* NearestStandFor(const FAircraftType& Type, double FromLat, double FromLon) const;
	/** The stands the game would build from the cached map data, or none if it has not been there. */
	static TArray<FStand> LoadCachedStands(const FString& Icao, FStandLayout* Report = nullptr, TArray<FPavement>* OutPavements = nullptr);
	/** -StandReport: lays out every cached airport's stands and logs what came of it. */
	static void ReportStands();
	/** Each stand's code letter and pitch from its neighbours' spacing (see ParseStands). */
	static void AssignStandCodes(TArray<FStand>& Stands);
	/** Moves stands for wide bodies up to 8 m sideways, and the taxilane to them, away from a building closer than 7.5 m to the wingtip. */
	static void ClearStandsOfBuildings(TArray<FStand>& Stands, TArray<FPavement>& Pavements);
	static void ParseGreenery(const FString& Json, TArray<TArray<FVector2D>>& Woods, TArray<TArray<FVector2D>>& Parks, TArray<FVector2D>& Trees);
	/**
	 * Stands and their gates from the same answer. Any thread. Many airports have their stands mapped
	 * but no gates to face. With the pavements such a stand faces the nearest wall, or away from the
	 * taxiway, and a building three of them nose up to is made a terminal, with a gate for each.
	 * Without them those stands are left out, and Unfaced says how many.
	 */
	static TArray<FStand> ParseStands(const FString& Json, TArray<FPavement>* Pavements = nullptr, int32* Unfaced = nullptr);
	/** The aerodrome outlines (aeroway=aerodrome ways and the outer ways of relations) as lon/lat rings. Any thread. */
	static TArray<TArray<FVector2D>> ParseBoundary(const FString& Json);
	/** The helipads in the same answer: nodes, or the middle of a mapped outline. */
	static TArray<FVector2D> ParseHelipads(const FString& Json);
};

/**
 * The airports in Game/Data/runways.json: every open runway in OurAirports (public domain) of
 * 3,000 ft or more, or 1,500 ft or more and paved, with each airport's radio frequencies; built by
 * tools/make_runways.py.
 */
class FLIGHTSIM_API FAirportDatabase
{
public:
	static FAirportDatabase& Get();

	const FAirport* Find(const FString& Icao) const;
	FAirport* Find(const FString& Icao);
	/** Airports whose reference point lies within RadiusM of the point. */
	TArray<FAirport*> Near(double Lat, double Lon, double RadiusM);
	/** Airports whose runways come within MarginM of a lat/lon box. */
	TArray<FAirport*> AirportsIn(double South, double West, double North, double East, double MarginM);
	/** Runways that overlap a lat/lon box (with the box grown by MarginM). */
	TArray<FRunway*> RunwaysIn(double South, double West, double North, double East, double MarginM);

	/**
	 * Fills in HeightM from the published elevations plus the geoid. Ends without one take
	 * TerrainHeightMsl(lat, lon), which must return metres above sea level.
	 */
	static void Resolve(FRunway& Rwy, TFunctionRef<double(double, double)> TerrainHeightMsl);

	int32 Num() const { return Airports.Num(); }
	const TArray<FAirport>& All() const { return Airports; }

private:
	FAirportDatabase();
	TArray<FAirport> Airports;
	TMap<FString, int32> ByIcao;
	TMultiMap<int32, int32> ByCell;   // 1 degree cells -> airport index
	static int32 Cell(int32 LatI, int32 LonI) { return (LatI + 90) * 360 + ((LonI + 540) % 360); }
};

/** A radio navaid from Game/Data/navaids.tsv (OurAirports, public domain; see Game/Scripts/make_navaids.py). */
struct FNavaid
{
	FString Ident, Type, Name;
	double Lat = 0, Lon = 0, FreqKhz = 0;
	bool IsVor() const { return Type.Contains(TEXT("VOR")) || Type == TEXT("TACAN"); }
};

class FLIGHTSIM_API FNavaidDatabase
{
public:
	static FNavaidDatabase& Get();
	/** The navaid with this ident nearest the point (idents repeat around the world), or null. */
	const FNavaid* FindNearest(const FString& Ident, double Lat, double Lon) const;
	/** Navaids within RadiusM of the point. */
	TArray<const FNavaid*> Near(double Lat, double Lon, double RadiusM) const;
	int32 Num() const { return Navaids.Num(); }

private:
	FNavaidDatabase();
	TArray<FNavaid> Navaids;
	TMultiMap<FString, int32> ByIdent;
	TMultiMap<int32, int32> ByCell;
	static int32 Cell(int32 LatI, int32 LonI) { return (LatI + 90) * 360 + ((LonI + 540) % 360); }
};

namespace Geo
{
	constexpr double EarthRadiusM = 6371008.8;
	double DistanceM(double Lat0, double Lon0, double Lat1, double Lon1);
	double BearingDeg(double Lat0, double Lon0, double Lat1, double Lon1);
	/** Metres east and north of an origin on a local flat projection, and back. */
	FVector2D ToLocal(double Lat0, double Lon0, double Lat, double Lon);
	FVector2D FromLocal(double Lat0, double Lon0, const FVector2D& Metres);  // returns (lon, lat)
	/** The point DistM along a true heading, on a sphere (good to centimetres over a few km). */
	void Offset(double Lat, double Lon, double HeadingDeg, double DistM, double& OutLat, double& OutLon);
	/**
	 * Magnetic variation (declination) in degrees, east positive, from NOAA's World Magnetic Model
	 * 2025 (Game/Data/WMM2025.COF, public domain) for today's date: magnetic = true - variation.
	 */
	double MagneticVariationDeg(double Lat, double Lon, double AltM = 0.0);
	/** A true heading as a magnetic one, 0 to 360. */
	inline double ToMagnetic(double TrueDeg, double VariationDeg) { return FMath::Fmod(TrueDeg - VariationDeg + 720.0, 360.0); }
}
