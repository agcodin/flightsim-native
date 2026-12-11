#pragma once

#include "CoreMinimal.h"
#include "MeshBuild.h"

struct FAircraftType;

/**
 * Ground support equipment, built from boxes like the rest of the airport, and where each vehicle
 * stands around a parked aircraft. Positions are metres east and north in whatever frame the
 * builder's World maps from; Fwd is the way the vehicle's front points.
 *
 * Where things go follows docs/research/airports-and-ground-ops.md: passengers board on the left
 * through the jet bridge, so catering, baggage and fuel all work the right side. The GPU stands
 * ahead of the nose on the right, belt loaders (narrowbody) or container loaders (widebody) stand
 * square to the fuselage at the forward and aft holds with their cart trains beside them, catering
 * trucks lift to the first and the aft right doors, the fuel dispenser waits ahead of the right
 * wing's leading edge, and cones mark the wingtips, engines and tail.
 */
namespace FlightGse
{
enum class EKind : uint8 { Tug, Gpu, BeltLoader, Catering, Fuel, ContainerLoader, CartTrain, UldTrain, Cone, Chocks, FireTruck };

struct FSpot
{
	EKind Kind;
	FVector2D At, Fwd;
	double Lift = 0;   // platform, belt top or catering box floor height, metres
};

/**
 * A box whose bottom runs in a straight line from A at height ZA to B at ZB, Width across and
 * Height tall, for sloped things such as a belt or a jet bridge tunnel.
 */
void AddBeam(FlightMesh::FPavedBuilder& B, const FVector2D& A, double ZA, const FVector2D& Bp, double ZB, double Width, double Height, const FLinearColor& Col);

/** One vehicle. Lift is ignored by the kinds that have nothing to raise. */
void AddVehicle(FlightMesh::FPavedBuilder& B, const FSpot& S);

/**
 * The vehicles serving an aircraft whose nose tip is at Nose, facing Fwd. With bFull, the whole
 * turnaround (loaders, carts, catering, fuel); without it, only the GPU, chocks and cones of an
 * aircraft waiting at the gate. Light aircraft get chocks only.
 */
TArray<FSpot> ServiceSpots(const FAircraftType& T, const FVector2D& Nose, const FVector2D& Fwd, bool bFull);

/** The length of a vehicle, nose to tail, so a moving one can be kept clear of others. */
double LengthOf(EKind Kind);
}
