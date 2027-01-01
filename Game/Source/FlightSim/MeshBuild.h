#pragma once

#include "CoreMinimal.h"
#include "GeoData.h"
#include "TaxiwayShape.h"
#include "Algo/Reverse.h"

/**
 * Mesh building shared by the airports and the city scenery: flat shapes, buildings extruded from
 * OpenStreetMap outlines, and boxes. Positions are metres in a local frame (east and north), turned
 * into mesh space by FPavedBuilder::World.
 */
namespace FlightMesh
{
struct FMeshBuilder
{
	TArray<FVector> V;
	TArray<int32> I;
	TArray<FVector> N;
	TArray<FLinearColor> C;
	TArray<FVector2D> UV;   // only as far as the last textured quad; see PadUV

	void Quad(const FVector& A, const FVector& B, const FVector& Cc, const FVector& D, const FVector& Up, const FLinearColor& Col)
	{
		const int32 Base = V.Num();
		V.Append({ A, B, Cc, D });
		N.Append({ Up, Up, Up, Up });
		C.Append({ Col, Col, Col, Col });
		// A, B, C, D go round anticlockwise seen from above (east right, north up), which is the
		// front for these meshes. (Checked by rendering: the other order is culled.)
		I.Append({ Base, Base + 1, Base + 2, Base, Base + 2, Base + 3 });
	}

	/** An upright quad from A to B along the bottom and Cc to D back along the top, U0 to U1 across it and V0 to V1 up it. */
	void QuadUV(const FVector& A, const FVector& B, const FVector& Cc, const FVector& D, const FVector& Up, const FLinearColor& Col, double U0, double U1, double V0, double V1)
	{
		PadUV();
		Quad(A, B, Cc, D, Up, Col);
		UV.Append({ FVector2D(U0, V0), FVector2D(U1, V0), FVector2D(U1, V1), FVector2D(U0, V1) });
	}

	/** Gives every vertex without a texture coordinate a zero one. */
	void PadUV() { UV.SetNumZeroed(V.Num()); }
};

/**
 * Builds flat shapes given in metres east and north of the airport, each vertex lifted onto the
 * airport's surface height plus an offset (negative, so runways stay on top of taxiways and
 * taxiways on top of aprons).
 */
struct FPavedBuilder
{
	FMeshBuilder& Out;
	TFunction<FVector(const FVector2D&, double)> World;
	FVector Up;

	void Tri(FVector2D A, FVector2D B, FVector2D C, double Dz, const FLinearColor& Col)
	{
		if (FVector2D::CrossProduct(B - A, C - A) < 0)
		{
			Swap(B, C);  // anticlockwise from above
		}
		const int32 Base = Out.V.Num();
		Out.V.Append({ World(A, Dz), World(B, Dz), World(C, Dz) });
		Out.N.Append({ Up, Up, Up });
		Out.C.Append({ Col, Col, Col });
		Out.I.Append({ Base, Base + 1, Base + 2 });
	}

	/** Split until no edge is longer than 50 m, so big shapes follow the surface. */
	void TriFine(const FVector2D& A, const FVector2D& B, const FVector2D& C, double Dz, const FLinearColor& Col, int32 Depth = 0)
	{
		const double Longest = FMath::Max3(FVector2D::Distance(A, B), FVector2D::Distance(B, C), FVector2D::Distance(C, A));
		if (Longest <= 50 || Depth >= 6)
		{
			Tri(A, B, C, Dz, Col);
			return;
		}
		const FVector2D AB = (A + B) / 2, BC = (B + C) / 2, CA = (C + A) / 2;
		TriFine(A, AB, CA, Dz, Col, Depth + 1);
		TriFine(AB, B, BC, Dz, Col, Depth + 1);
		TriFine(CA, BC, C, Dz, Col, Depth + 1);
		TriFine(AB, BC, CA, Dz, Col, Depth + 1);
	}

	/** A band HalfWidth either side of A-B, cut into pieces of 40 m at most. */
	void Band(const FVector2D& A, const FVector2D& B, double HalfWidth, double Dz, const FLinearColor& Col)
	{
		const double Len = FVector2D::Distance(A, B);
		if (Len < 0.01)
		{
			return;
		}
		const FVector2D Dir = (B - A) / Len, R(Dir.Y, -Dir.X);
		const int32 Pieces = FMath::Max(1, FMath::CeilToInt32(Len / 40.0));
		for (int32 K = 0; K < Pieces; ++K)
		{
			const FVector2D P0 = A + Dir * (Len * K / Pieces), P1 = A + Dir * (Len * (K + 1) / Pieces);
			Tri(P0 - R * HalfWidth, P0 + R * HalfWidth, P1 + R * HalfWidth, Dz, Col);
			Tri(P0 - R * HalfWidth, P1 + R * HalfWidth, P1 - R * HalfWidth, Dz, Col);
		}
	}

	/** A strip between two lines of matching points, one colour each. */
	void Strip(const TArray<FVector2D>& Left, const TArray<FVector2D>& Right, double Dz, const FLinearColor& ColLeft, const FLinearColor& ColRight)
	{
		const int32 Base = Out.V.Num();
		for (int32 K = 0; K < Left.Num(); ++K)
		{
			Out.V.Append({ World(Left[K], Dz), World(Right[K], Dz) });
			Out.N.Append({ Up, Up });
			Out.C.Append({ ColLeft, ColRight });
		}
		for (int32 K = 0; K + 1 < Left.Num(); ++K)
		{
			const int32 L0 = Base + 2 * K, R0 = L0 + 1, L1 = L0 + 2, R1 = L0 + 3;
			// On the inside of a turn tighter than the strip is wide, a triangle can fold over itself.
			auto Face = [&](int32 A, int32 B, int32 C, const FVector2D& Pa, const FVector2D& Pb, const FVector2D& Pc)
			{
				const bool bFolded = FVector2D::CrossProduct(Pb - Pa, Pc - Pa) < 0;
				Out.I.Append({ A, bFolded ? C : B, bFolded ? B : C });
			};
			Face(L0, R0, R1, Left[K], Right[K], Right[K + 1]);
			Face(L0, R1, L1, Left[K], Right[K + 1], Left[K + 1]);
		}
	}

	/** An unbroken line along P, from Left metres left of it to Right metres right of it, mitred at the bends. */
	void Ribbon(const TArray<FVector2D>& P, double Left, double Right, double Dz, const FLinearColor& Col)
	{
		if (P.Num() >= 2)
		{
			Strip(TaxiwayShape::Offset(P, -Left), TaxiwayShape::Offset(P, Right), Dz, Col, Col);
		}
	}

	void Disc(const FVector2D& C, double Radius, double Dz, const FLinearColor& Col)
	{
		// About one side per metre of radius, so a wide junction fillet isn't a polygon of 15 m facets.
		const int32 Sides = FMath::Clamp(FMath::CeilToInt32(Radius * 1.5), 12, 64);
		for (int32 K = 0; K < Sides; ++K)
		{
			const double A0 = 2 * PI * K / Sides, A1 = 2 * PI * (K + 1) / Sides;
			Tri(C, C + Radius * FVector2D(FMath::Cos(A0), FMath::Sin(A0)), C + Radius * FVector2D(FMath::Cos(A1), FMath::Sin(A1)), Dz, Col);
		}
	}

	/** Ear clipping; holes and self-crossing outlines are not handled. */
	void Polygon(TArray<FVector2D> P, double Dz, const FLinearColor& Col)
	{
		if (P.Num() > 1 && P[0].Equals(P.Last(), 0.01))
		{
			P.Pop();
		}
		double Area = 0;
		for (int32 K = 0; K < P.Num(); ++K)
		{
			Area += FVector2D::CrossProduct(P[K], P[(K + 1) % P.Num()]);
		}
		if (Area < 0)
		{
			Algo::Reverse(P);
		}
		TArray<int32> Idx;
		for (int32 K = 0; K < P.Num(); ++K)
		{
			Idx.Add(K);
		}
		int32 Guard = 0;
		while (Idx.Num() > 3 && Guard++ < P.Num() * P.Num())
		{
			bool bClipped = false;
			for (int32 K = 0; K < Idx.Num() && !bClipped; ++K)
			{
				const FVector2D& A = P[Idx[(K + Idx.Num() - 1) % Idx.Num()]];
				const FVector2D& B = P[Idx[K]];
				const FVector2D& C = P[Idx[(K + 1) % Idx.Num()]];
				if (FVector2D::CrossProduct(B - A, C - B) <= 0)
				{
					continue;  // reflex corner
				}
				bool bEmpty = true;
				for (int32 Q : Idx)
				{
					const FVector2D& X = P[Q];
					if (&X != &A && &X != &B && &X != &C && FVector2D::CrossProduct(B - A, X - A) > 0
						&& FVector2D::CrossProduct(C - B, X - B) > 0 && FVector2D::CrossProduct(A - C, X - C) > 0)
					{
						bEmpty = false;
						break;
					}
				}
				if (bEmpty)
				{
					TriFine(A, B, C, Dz, Col);
					Idx.RemoveAt(K);
					bClipped = true;
				}
			}
			if (!bClipped)
			{
				break;
			}
		}
		if (Idx.Num() == 3)
		{
			TriFine(P[Idx[0]], P[Idx[1]], P[Idx[2]], Dz, Col);
		}
	}
};

/**
 * A box Length long along Dir and Width across, from Z0 to Z1 above the airport surface, in
 * metres east and north of the airport. All six faces, so it can be seen from below.
 */
inline void AddBox(FPavedBuilder& B, const FVector2D& Centre, const FVector2D& Dir, double Length, double Width, double Z0, double Z1, const FLinearColor& Col)
{
	const FVector2D Left(-Dir.Y, Dir.X);
	const FVector2D P[4] = {
		Centre - Dir * Length / 2 - Left * Width / 2, Centre + Dir * Length / 2 - Left * Width / 2,
		Centre + Dir * Length / 2 + Left * Width / 2, Centre - Dir * Length / 2 + Left * Width / 2 };  // anticlockwise from above
	const FVector Up = (B.World(Centre, Z1 + 1.0) - B.World(Centre, Z1)).GetSafeNormal();
	for (int32 K = 0; K < 4; ++K)
	{
		const FVector2D& A = P[K];
		const FVector2D& C = P[(K + 1) % 4];
		const FVector2D Mid = (A + C) / 2, Outward = (Mid - Centre).GetSafeNormal();
		const FVector Normal = (B.World(Mid + Outward, Z0) - B.World(Mid, Z0)).GetSafeNormal();
		B.Out.Quad(B.World(A, Z0), B.World(C, Z0), B.World(C, Z1), B.World(A, Z1), Normal, Col);
	}
	// Lighter on top, darker underneath; the alpha (which picks M_Building's facade) stays as given.
	FLinearColor TopCol = Col * 1.15f, BottomCol = Col * 0.6f;
	TopCol.A = BottomCol.A = Col.A;
	B.Out.Quad(B.World(P[0], Z1), B.World(P[1], Z1), B.World(P[2], Z1), B.World(P[3], Z1), Up, TopCol);
	B.Out.Quad(B.World(P[0], Z0), B.World(P[3], Z0), B.World(P[2], Z0), B.World(P[1], Z0), -Up, BottomCol);
}

/** An upright post or drum with flat sides, the first side facing Dir, from Z0 to Z1 above the airport surface. */
inline void AddPrism(FPavedBuilder& B, const FVector2D& Centre, const FVector2D& Dir, double Radius, int32 Sides, double Z0, double Z1, const FLinearColor& Col)
{
	TArray<FVector2D> P;
	const double First = FMath::Atan2(Dir.Y, Dir.X) - UE_DOUBLE_PI / Sides;
	for (int32 K = 0; K < Sides; ++K)
	{
		const double A = First + K * UE_DOUBLE_TWO_PI / Sides;
		P.Add(Centre + Radius * FVector2D(FMath::Cos(A), FMath::Sin(A)));
	}
	const FVector Up = (B.World(Centre, Z1 + 1.0) - B.World(Centre, Z1)).GetSafeNormal();
	FLinearColor TopCol = Col * 1.1f, BottomCol = Col * 0.6f;
	TopCol.A = BottomCol.A = Col.A;
	for (int32 K = 0; K < Sides; ++K)
	{
		const FVector2D& A = P[K];
		const FVector2D& C = P[(K + 1) % Sides];
		const FVector2D Mid = (A + C) / 2;
		const FVector Normal = (B.World(Mid + (Mid - Centre).GetSafeNormal(), Z0) - B.World(Mid, Z0)).GetSafeNormal();
		B.Out.Quad(B.World(A, Z0), B.World(C, Z0), B.World(C, Z1), B.World(A, Z1), Normal, Col);
		B.Out.Quad(B.World(Centre, Z1), B.World(A, Z1), B.World(C, Z1), B.World(Centre, Z1), Up, TopCol);
		B.Out.Quad(B.World(Centre, Z0), B.World(C, Z0), B.World(A, Z0), B.World(Centre, Z0), -Up, BottomCol);
	}
}

/**
 * Walls and a flat roof for one OpenStreetMap outline, in metres east and north of the airport.
 * The walls go 3 m into the ground so no gap shows where the terrain dips. Returns 0 if the
 * outline is too small or broken to build.
 */
inline int32 AddBuilding(FPavedBuilder& Roofs, TArray<FVector2D> P, const FPavement& B, const FLinearColor* WallColour = nullptr)
{
	if (P.Num() > 1 && P[0].Equals(P.Last(), 0.01))
	{
		P.Pop();
	}
	double Area = 0;
	for (int32 K = 0; K < P.Num(); ++K)
	{
		Area += FVector2D::CrossProduct(P[K], P[(K + 1) % P.Num()]) / 2;
	}
	if (P.Num() < 3 || FMath::Abs(Area) < 15.0)
	{
		return 0;
	}
	if (Area < 0)
	{
		Algo::Reverse(P);  // anticlockwise, so the outside of each edge is on its right
	}
	// Linear colours, so they look about twice as light on screen.
	static const FLinearColor Wall[] = {
		FLinearColor(0.16f, 0.15f, 0.13f),   // other
		FLinearColor(0.10f, 0.13f, 0.17f),   // terminal: glass and steel
		FLinearColor(0.26f, 0.26f, 0.25f),   // hangar
		FLinearColor(0.30f, 0.30f, 0.29f),   // tower
		FLinearColor(0.11f, 0.11f, 0.11f),   // parking
		FLinearColor(0.22f, 0.20f, 0.17f) }; // fire station
	static_assert(UE_ARRAY_COUNT(Wall) == int32(FPavement::EUse::FireStation) + 1, "one wall colour per building use");
	// The walls' alpha picks M_Building's facade and how many windows light at night: 0.5
	// terminals (a curtain wall), 0.6 offices and towers (punched windows), 0.7 car parks (open
	// decks), 0.72 hangars (ribbed cladding).
	static const float Windows[] = { 0.6f, 0.5f, 0.72f, 0.6f, 0.7f, 0.6f };
	FLinearColor Col = WallColour ? *WallColour : Wall[int32(B.Use)];
	FLinearColor RoofCol = WallColour ? FLinearColor(0.2f, 0.2f, 0.2f) * (0.7f + 0.6f * WallColour->G) : Col * 1.3f;
	const uint32 Hash = GetTypeHash(B.OsmId) * 2654435761u;
	if (!WallColour && B.Use == FPavement::EUse::Other)
	{
		// An airport's offices, sheds and cargo buildings: concrete, off-white, buff, blue grey or brick.
		static const FLinearColor Others[] = { FLinearColor(0.27f, 0.265f, 0.25f), FLinearColor(0.42f, 0.42f, 0.40f), FLinearColor(0.31f, 0.27f, 0.21f), FLinearColor(0.22f, 0.25f, 0.28f), FLinearColor(0.20f, 0.11f, 0.08f) };
		Col = Others[(Hash >> 6) % UE_ARRAY_COUNT(Others)];
		RoofCol = FLinearColor(0.33f, 0.33f, 0.32f) * (0.7f + 0.5f * ((Hash >> 12) % 100) / 100.0f);
	}
	// City buildings the size of a house (under 350 m2 and 12 m, standing on the ground) whose
	// outline nearly fills its smallest bounding rectangle get a hipped roof over that rectangle,
	// pitched about 35 degrees with a 35 cm overhang, the walls stopping at the eaves. Their
	// roofs are clay tile, asphalt shingle or slate; the big flat roofs a pale membrane.
	bool bPitched = false;
	FVector2D RoofC, RoofU, RoofV;
	double RoofL = 0, RoofW = 0, RoofH = 0;
	double Top = B.HeightM;
	if (WallColour && FMath::Abs(Area) < 350.0 && B.HeightM <= 12.0 && B.MinHeightM <= 0.5)
	{
		double Best = TNumericLimits<double>::Max();
		for (int32 K = 0; K < P.Num(); ++K)
		{
			const FVector2D U = (P[(K + 1) % P.Num()] - P[K]).GetSafeNormal();
			if (U.IsNearlyZero())
			{
				continue;
			}
			const FVector2D V(-U.Y, U.X);
			double U0 = 1e9, U1 = -1e9, V0 = 1e9, V1 = -1e9;
			for (const FVector2D& X : P)
			{
				U0 = FMath::Min(U0, FVector2D::DotProduct(X, U));
				U1 = FMath::Max(U1, FVector2D::DotProduct(X, U));
				V0 = FMath::Min(V0, FVector2D::DotProduct(X, V));
				V1 = FMath::Max(V1, FVector2D::DotProduct(X, V));
			}
			if ((U1 - U0) * (V1 - V0) < Best)
			{
				Best = (U1 - U0) * (V1 - V0);
				const bool bLongU = U1 - U0 >= V1 - V0;
				RoofC = U * (U0 + U1) / 2 + V * (V0 + V1) / 2;
				RoofU = bLongU ? U : V;
				RoofL = (bLongU ? U1 - U0 : V1 - V0) / 2;
				RoofW = (bLongU ? V1 - V0 : U1 - U0) / 2;
			}
		}
		if (Best > 1.0 && FMath::Abs(Area) / Best > 0.8 && RoofW > 1.5)
		{
			bPitched = true;
			RoofV = FVector2D(-RoofU.Y, RoofU.X);
			RoofH = FMath::Clamp(RoofW * 0.7, 1.2, 3.5);
			Top = FMath::Max(B.HeightM - RoofH, 2.6);
			static const FLinearColor Tiles[] = {
				FLinearColor(0.30f, 0.12f, 0.07f), FLinearColor(0.17f, 0.17f, 0.17f), FLinearColor(0.085f, 0.085f, 0.09f),
				FLinearColor(0.12f, 0.12f, 0.12f), FLinearColor(0.16f, 0.11f, 0.08f), FLinearColor(0.13f, 0.14f, 0.15f),
				FLinearColor(0.20f, 0.17f, 0.13f) };
			RoofCol = Tiles[(Hash >> 4) % UE_ARRAY_COUNT(Tiles)] * (0.85f + 0.3f * ((Hash >> 12) % 100) / 100.0f);
		}
	}
	if (WallColour && !bPitched && FMath::Abs(Area) > 800.0)
	{
		RoofCol = FLinearColor(0.34f, 0.34f, 0.33f) * (0.75f + 0.4f * ((Hash >> 12) % 100) / 100.0f);
	}
	// Flat roofs over 6 m up have a parapet, 0.8 m of wall above the roof all round.
	const double Parapet = !bPitched && B.HeightM > 6.0 && B.MinHeightM <= 0.5 && FMath::Abs(Area) > 60.0 ? 0.8 : 0.0;
	RoofCol.A = 1.0f;  // no windows on the roof
	Col.A = Windows[int32(B.Use)];
	const double Base = B.MinHeightM > 0 ? B.MinHeightM : -3.0;
	FMeshBuilder& Out = Roofs.Out;
	for (int32 K = 0; K < P.Num(); ++K)
	{
		const FVector2D A = P[K], C = P[(K + 1) % P.Num()];
		const FVector2D Dir = (C - A).GetSafeNormal();
		if (Dir.IsNearlyZero())
		{
			continue;
		}
		const FVector2D Outward(Dir.Y, -Dir.X);
		const FVector2D Mid = (A + C) / 2;
		const FVector Normal = (Roofs.World(Mid + Outward, Top) - Roofs.World(Mid, Top)).GetSafeNormal();
		Out.Quad(Roofs.World(A, Base), Roofs.World(C, Base), Roofs.World(C, Top + Parapet), Roofs.World(A, Top + Parapet), Normal, Col);
		if (Parapet > 0.0)
		{
			FLinearColor Inner = Col * 0.8f;
			Inner.A = 1.0f;
			Out.Quad(Roofs.World(C, Top), Roofs.World(A, Top), Roofs.World(A, Top + Parapet), Roofs.World(C, Top + Parapet), -Normal, Inner);
		}
	}
	if (!bPitched)
	{
		// Plant on the bigger flat roofs: air handlers and ducts, a box per 400 m2 up to a dozen,
		// placed at random inside the outline and clear of the edge.
		if (Parapet > 0.0 && FMath::Abs(Area) > 500.0)
		{
			FRandomStream Rng{ int32(Hash) };
			FVector2D Lo(1e9, 1e9), Hi(-1e9, -1e9);
			for (const FVector2D& X : P)
			{
				Lo = FVector2D::Min(Lo, X);
				Hi = FVector2D::Max(Hi, X);
			}
			auto Inside = [&](const FVector2D& Q)
			{
				bool bIn = false;
				for (int32 K = 0, J = P.Num() - 1; K < P.Num(); J = K++)
				{
					if ((P[K].Y > Q.Y) != (P[J].Y > Q.Y) && Q.X < (P[J].X - P[K].X) * (Q.Y - P[K].Y) / (P[J].Y - P[K].Y) + P[K].X)
					{
						bIn = !bIn;
					}
				}
				return bIn;
			};
			const int32 Units = FMath::Min(12, FMath::FloorToInt32(FMath::Abs(Area) / 400.0));
			const FVector2D Dir = (P[1] - P[0]).GetSafeNormal();
			const FLinearColor Plant = FLinearColor(0.26f, 0.27f, 0.27f);
			for (int32 K = 0, Tries = 0; K < Units && Tries < Units * 8; ++Tries)
			{
				const FVector2D Q(Rng.FRandRange(Lo.X, Hi.X), Rng.FRandRange(Lo.Y, Hi.Y));
				const double Len = Rng.FRandRange(2.0, 5.0), Wid = Rng.FRandRange(1.5, 3.0);
				if (!Inside(Q) || !Inside(Q + Dir * Len) || !Inside(Q - Dir * Len) || !Inside(Q + FVector2D(-Dir.Y, Dir.X) * Len) || !Inside(Q - FVector2D(-Dir.Y, Dir.X) * Len))
				{
					continue;
				}
				FLinearColor Shade = Plant * Rng.FRandRange(0.8f, 1.2f);
				Shade.A = 1.0f;   // plain panels, no windows
				AddBox(Roofs, Q, Dir, Len, Wid, Top, Top + Rng.FRandRange(1.2, 2.4), Shade);
				++K;
			}
		}
		Roofs.Polygon(MoveTemp(P), Top, RoofCol);
		return 1;
	}
	// The hipped roof: eaves round the rectangle, a ridge along its long axis (a point for a square).
	const double L = RoofL + 0.35, W = RoofW + 0.35, Ridge = FMath::Max(L - W, 0.0);
	const FVector2D C1 = RoofC - RoofU * L - RoofV * W, C2 = RoofC + RoofU * L - RoofV * W;
	const FVector2D C3 = RoofC + RoofU * L + RoofV * W, C4 = RoofC - RoofU * L + RoofV * W;
	const FVector2D R1 = RoofC - RoofU * Ridge, R2 = RoofC + RoofU * Ridge;
	const double Eave = Top, Peak = Top + RoofH;
	auto Face = [&](const FVector2D& A, double Az, const FVector2D& Bp, double Bz, const FVector2D& Cp, double Cz, const FVector2D& D, double Dz2, float Shade)
	{
		// Outward normal from the face's slope in metres (east, north, up), then into mesh space.
		const FVector Pa(A.X, A.Y, Az), Pb(Bp.X, Bp.Y, Bz), Pc(Cp.X, Cp.Y, Cz);
		const FVector Nm = FVector::CrossProduct(Pb - Pa, Pc - Pa).GetSafeNormal();
		const FVector2D Mid = (A + Bp + Cp) / 3;
		const double MidZ = (Az + Bz + Cz) / 3;
		const FVector Normal = (Roofs.World(Mid + FVector2D(Nm.X, Nm.Y), MidZ + Nm.Z) - Roofs.World(Mid, MidZ)).GetSafeNormal();
		Out.Quad(Roofs.World(A, Az), Roofs.World(Bp, Bz), Roofs.World(Cp, Cz), Roofs.World(D, Dz2), Normal, RoofCol * Shade);
	};
	Face(C1, Eave, C2, Eave, R2, Peak, R1, Peak, 1.0f);
	Face(C3, Eave, C4, Eave, R1, Peak, R2, Peak, 1.0f);
	Face(C2, Eave, C3, Eave, R2, Peak, R2, Peak, 0.95f);
	Face(C4, Eave, C1, Eave, R1, Peak, R1, Peak, 0.95f);
	// The eaves' underside, so the overhang doesn't show the sky through it from below.
	Out.Quad(Roofs.World(C1, Eave), Roofs.World(C4, Eave), Roofs.World(C3, Eave), Roofs.World(C2, Eave), -Roofs.Up, RoofCol * 0.4f);
	return 1;
}

}
