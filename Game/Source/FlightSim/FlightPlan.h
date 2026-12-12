#pragma once

#include "CoreMinimal.h"
#include "AircraftPawn.h"

struct FAirport;
struct FRunway;

/**
 * A flight from one airport to another, planned the way a dispatcher and ATC would lay it out
 * with the data the game has (airports and runways from OurAirports, VORs from the navaid list):
 *
 * - Departure: off the runway the aircraft is on (or the longest, turned the way of the first
 *   leg), straight out to a fix 6 NM past the far end, climbing to 4,000 ft above the field.
 * - En route: the VORs nearest the great circle, about one every 100 NM, at the cruise level
 *   (east odd thousands, west even, by the course; FL390 at most).
 * - Arrival: the VOR nearest a point 35 NM short of the destination, crossed at 9,000 ft above the
 *   field (or the cruise level if lower). From there approach control vectors the aircraft to the
 *   ILS of the destination runway (the longest, at the end that needs the least turn), down to
 *   3,000 ft above the field.
 *
 * Real departure and arrival procedures (SIDs and STARs) need procedure data the game doesn't
 * have; these stand in for them.
 */
struct FPlannedFlight
{
	FString From, To, DepIdent, ArrIdent;
	double CruiseFt = 0, FieldFt = 0;
	TArray<FWaypoint> Route;
	/** The arrival fix's index in Route: once LNAV passes it, approach control takes over with vectors. */
	int32 ArrivalFix = -1;
	/** The arrival runway: its threshold and the final approach course (true degrees). */
	double ThrLat = 0, ThrLon = 0, CourseDeg = 0;
	int32 ArrRunway = 0, ArrEnd = 0;   // index into the destination's runways, and which end is landed on
	double DistanceNm = 0;
	/** A line or two for the panel: the route and the runways. */
	FString Summary;
};

namespace FlightPlanner
{
	/**
	 * Plans From to To. DepRunway (an ident such as 28L) is the runway the aircraft is on, or empty
	 * for the planner's choice; CruiseFt 0 picks a level from the distance. False with Error set
	 * when an airport is unknown or has no runways.
	 */
	bool Plan(const FString& From, const FString& To, const FString& DepRunway, double CruiseFt, FPlannedFlight& Out, FString& Error);
}
