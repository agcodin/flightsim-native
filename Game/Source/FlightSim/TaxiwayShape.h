#pragma once

#include "CoreMinimal.h"

/**
 * Shapes the airports' taxiways from OpenStreetMap's straight-sided centrelines: curves through the
 * mapped points, and lookups for what lies under a point. Everything is metres east and north of
 * the airport.
 */
namespace TaxiwayShape
{
/** The mapped points shared by several taxiways, in metre cells. */
FIntPoint NodeKey(const FVector2D& P);

/** Which way each taxiway leaves each mapped point, so one that runs on from another keeps its line. */
struct FNodes
{
	struct FArm { FVector2D Dir; double Length, HalfWidth; FVector2D At; };
	TMap<FIntPoint, TArray<FArm>> Arms;
	void Add(const TArray<FVector2D>& P, double HalfWidth);
	/** The arm that carries straight on from a taxiway arriving along Dir, if one does within 50 degrees. */
	const FArm* Onward(const FVector2D& At, const FVector2D& Dir) const;
};

/**
 * P as a smooth curve: it still passes through every mapped point, straights stay straight, and a
 * turn starts and ends along the straights beside it. Corners sharper than 50 degrees are kept,
 * as they are two taxiways mapped as one way.
 */
TArray<FVector2D> Smooth(const TArray<FVector2D>& P, const FNodes& Nodes);

/** P with a point at least every StepM metres. */
TArray<FVector2D> Resample(const TArray<FVector2D>& P, double StepM);

/** P moved sideways by Right metres, mitred at the points. */
TArray<FVector2D> Offset(const TArray<FVector2D>& P, double Right);

/** P without the points that lie within 1 cm of the line through their neighbours, at most MaxM apart. */
TArray<FVector2D> Simplify(const TArray<FVector2D>& P, double MaxM = 40.0);

/** The stretch of P from From to To metres along it. */
TArray<FVector2D> Part(const TArray<FVector2D>& P, double From, double To);

/** Taxiway pieces in a 50 m grid, to ask quickly what is under a point. */
struct FBands
{
	struct FPiece { FVector2D A, B; double HalfWidth; int32 Way; };
	TArray<FPiece> Pieces;
	TMap<FIntPoint, TArray<int32>> Grid;
	void Add(const TArray<FVector2D>& P, double HalfWidth, int32 Way);
	/** Whether X is on a taxiway other than Way, at least Inside metres in from its edge. */
	bool Covers(const FVector2D& X, int32 Way, double Inside, bool bPastEnds = false) const;
	/** Whether a centreline passes within Within metres of X. */
	bool OnCentreline(const FVector2D& X, double Within) const;
	/** How far along Dir from X the first centreline crossed is, up to MaxM, and its direction there. Negative if none. */
	double FirstAhead(const FVector2D& X, const FVector2D& Dir, double MaxM, FVector2D& LaneDir) const;
};

/** Outlines with their bounding boxes, to ask quickly whether a point is in any. */
struct FAreas
{
	struct FArea { TArray<FVector2D> P; FBox2D Box; };
	TArray<FArea> Areas;
	void Add(TArray<FVector2D> P);
	bool Contains(const FVector2D& X) const;
};
}
