#include "TowerBuild.h"

using namespace FlightMesh;

namespace
{
	// M_Building's patterns, picked by the vertex alpha: panels in metres, and glass in panes. The glass
	// glows at night if its green is over 0.05, so the cab is given less and stays dark, as they are.
	constexpr float Cladding = 0.38f, Pane = 0.46f, Plain = 1.0f;
	constexpr int32 Sides = 12;

	FVector2D Spoke(int32 K)
	{
		const double A = (K + 0.5) * UE_DOUBLE_TWO_PI / Sides;
		return FVector2D(FMath::Cos(A), FMath::Sin(A));
	}

	/** A twelve-sided band about C, from radius R0 at Z0 to R1 at Z1, seen from outside. */
	void Band(FPavedBuilder& B, const FVector2D& C, double R0, double Z0, double R1, double Z1, const FLinearColor& Col, double Us = 1.0, double V0 = 0.0, double V1 = 1.0)
	{
		for (int32 K = 0; K < Sides; ++K)
		{
			const FVector2D S0 = Spoke(K), S1 = Spoke(K + 1), Out = (S0 + S1).GetSafeNormal();
			const FVector Flat = (B.World(C + Out, Z0) - B.World(C, Z0)).GetSafeNormal();
			const FVector Normal = (Flat * (Z1 - Z0) - B.Up * (R1 - R0)).GetSafeNormal();
			B.Out.QuadUV(B.World(C + S0 * R0, Z0), B.World(C + S1 * R0, Z0), B.World(C + S1 * R1, Z1), B.World(C + S0 * R1, Z1), Normal, Col, 0.0, Us, V0, V1);
		}
	}

	/** A flat twelve-sided disc, facing up or down. */
	void Disc(FPavedBuilder& B, const FVector2D& C, double R, double Z, bool bUp, const FLinearColor& Col)
	{
		for (int32 K = 0; K < Sides; ++K)
		{
			const FVector P0 = B.World(C + Spoke(K) * R, Z), P1 = B.World(C + Spoke(K + 1) * R, Z), M = B.World(C, Z);
			if (bUp)
			{
				B.Out.Quad(M, P0, P1, M, B.Up, Col);
			}
			else
			{
				B.Out.Quad(M, P1, P0, M, -B.Up, Col);
			}
		}
	}
}

int32 AddControlTower(FPavedBuilder& B, const TArray<FVector2D>& Outline, const FPavement& Building)
{
	TArray<FVector2D> P = Outline;
	if (P.Num() > 1 && P[0].Equals(P.Last(), 0.01))
	{
		P.Pop();
	}
	double Area = 0;
	FVector2D Mid = FVector2D::ZeroVector;
	for (int32 K = 0; K < P.Num(); ++K)
	{
		Area += FVector2D::CrossProduct(P[K], P[(K + 1) % P.Num()]) / 2;
		Mid += P[K] / P.Num();
	}
	Area = FMath::Abs(Area);
	if (P.Num() < 3 || Area < 15.0)
	{
		return 0;
	}
	const uint32 Hash = GetTypeHash(Building.OsmId) * 2654435761u;
	auto Made = [](FLinearColor C, float Pattern) { C.A = Pattern; return C; };
	static const FLinearColor Shafts[] = { FLinearColor(0.44f, 0.43f, 0.40f), FLinearColor(0.50f, 0.50f, 0.49f), FLinearColor(0.34f, 0.32f, 0.28f), FLinearColor(0.38f, 0.40f, 0.42f) };
	static const FLinearColor Accents[] = { FLinearColor(0.12f, 0.13f, 0.14f), FLinearColor(0.04f, 0.10f, 0.20f), FLinearColor(0.50f, 0.50f, 0.49f), FLinearColor(0.22f, 0.07f, 0.04f) };
	const FLinearColor Wall = Shafts[(Hash >> 7) % 4], Accent = Accents[(Hash >> 13) % 4], White(0.54f, 0.54f, 0.53f), Glass(0.02f, 0.032f, 0.042f);
	const double H = Building.HeightM;
	// The shaft is as thick as the outline if that is slim enough, else it rises from the building below.
	const double Shaft = FMath::Clamp(FMath::Sqrt(Area / UE_DOUBLE_PI), 2.6, FMath::Clamp(H * 0.11, 3.0, 6.0));
	if (Area > 2.2 * UE_DOUBLE_PI * Shaft * Shaft)
	{
		FPavement Foot = Building;
		Foot.Use = FPavement::EUse::Other;
		Foot.HeightM = FMath::Clamp(H * 0.25, 4.5, 11.0);
		Foot.MinHeightM = 0.0;
		AddBuilding(B, P, Foot);
	}
	const double Cab = FMath::Clamp(Shaft * 1.55, 4.6, 9.0), Lower = Cab * 0.94;
	const double Neck = H - 4.2;   // where the flare meets the equipment floor

	Band(B, Mid, Shaft, -3.0, Shaft, 0.0, Made(Wall * 0.5f, Plain));
	// The shaft in lifts of 4 m, with a dark joint between them and an accent band near the top.
	const double FlareZ = Neck - (Lower - Shaft) * 1.5, Lift = FMath::Max(FlareZ, 2.0);
	Band(B, Mid, Shaft, 0.0, Shaft, Lift, Made(Wall, Cladding), FMath::RoundToDouble(Shaft * 0.52 / 1.2) + 1.0, 0.0, Lift);
	Band(B, Mid, Shaft + 0.12, Lift - 1.4, Shaft + 0.12, Lift - 0.2, Made(Accent, Plain));
	Disc(B, Mid, Shaft + 0.12, Lift - 0.2, true, Made(Accent, Plain));
	// Stair windows, one a storey, on two opposite sides.
	for (const int32 K : { int32(Hash >> 3) % Sides, int32(Hash >> 3) % Sides + Sides / 2 })
	{
		const FVector2D Out = (Spoke(K) + Spoke(K + 1)).GetSafeNormal(), Along(-Out.Y, Out.X);
		const FVector2D Face = Mid + Out * (Shaft * FMath::Cos(UE_DOUBLE_PI / Sides) + 0.04);
		const FVector Normal = (B.World(Mid + Out, 0.0) - B.World(Mid, 0.0)).GetSafeNormal();
		for (double Z = 5.0; Z + 2.2 < Lift - 1.6; Z += 3.6)
		{
			B.Out.QuadUV(B.World(Face - Along * 0.45, Z), B.World(Face + Along * 0.45, Z), B.World(Face + Along * 0.45, Z + 2.0), B.World(Face - Along * 0.45, Z + 2.0), Normal,
				Made(FLinearColor(0.07f, 0.09f, 0.10f), Pane), 0.0, 1.0, 0.0, 1.0);
		}
	}
	// The flare, and the equipment floor with a strip of windows.
	Band(B, Mid, Shaft, Lift, Lower, Neck, Made(Wall * 0.92f, Plain));
	Band(B, Mid, Lower, Neck, Lower, Neck + 1.3, Made(Wall, Cladding), 2.0, 0.0, 1.3);
	Band(B, Mid, Lower - 0.1, Neck + 1.3, Lower - 0.1, Neck + 2.5, Made(FLinearColor(0.06f, 0.08f, 0.09f), Pane), 2.0);
	Band(B, Mid, Lower, Neck + 2.5, Lower, H - 0.35, Made(Wall, Cladding), 2.0, 2.5, H - 0.35 - Neck);
	// The walkway round the cab, its rail and posts.
	const double Walk = Cab + 1.3;
	Disc(B, Mid, Walk, H - 0.35, false, Made(White * 0.6f, Plain));
	Band(B, Mid, Walk, H - 0.35, Walk, H, Made(White, Plain));
	Disc(B, Mid, Walk, H, true, Made(White * 0.55f, Plain));
	for (int32 K = 0; K < Sides; ++K)
	{
		const FVector2D S0 = Mid + Spoke(K) * (Walk - 0.1), S1 = Mid + Spoke(K + 1) * (Walk - 0.1), Dir = (S1 - S0).GetSafeNormal();
		AddBox(B, S0, Dir, 0.07, 0.07, H, H + 1.1, Made(White * 0.5f, Plain));
		for (const double Z : { 0.55, 1.05 })
		{
			AddBox(B, (S0 + S1) / 2, Dir, FVector2D::Distance(S0, S1), 0.05, H + Z, H + Z + 0.05, Made(White * 0.5f, Plain));
		}
	}
	// The cab: a solid sill, glass leaning out 15 degrees, a post at each corner, and the roof.
	const double Sill = H + 0.9, Head = H + 4.3, Lean = 0.9;
	Band(B, Mid, Cab, H, Cab, Sill, Made(Wall, Plain));
	Band(B, Mid, Cab, Sill, Cab + Lean, Head, Made(Glass, Pane), 2.0);
	for (int32 K = 0; K < Sides; ++K)
	{
		const FVector2D S = Spoke(K), Along(-S.Y, S.X);
		const FVector2D A0 = Mid + S * (Cab + 0.05) - Along * 0.07, A1 = Mid + S * (Cab + 0.05) + Along * 0.07, Up = S * Lean;
		const FVector Normal = (B.World(Mid + S, 0.0) - B.World(Mid, 0.0)).GetSafeNormal();
		B.Out.Quad(B.World(A0, Sill), B.World(A1, Sill), B.World(A1 + Up, Head), B.World(A0 + Up, Head), Normal, Made(Accent, Plain));
	}
	const double Roof = Cab + Lean + 0.9;
	Disc(B, Mid, Roof, Head, false, Made(White * 0.5f, Plain));
	Band(B, Mid, Roof, Head, Roof, Head + 0.55, Made(White, Plain));
	Band(B, Mid, Roof, Head + 0.55, Roof * 0.55, Head + 1.1, Made(White * 0.8f, Plain));
	Disc(B, Mid, Roof * 0.55, Head + 1.1, true, Made(White * 0.8f, Plain));
	// Aerials round the roof's edge, low enough for the tower view to see over, and the mast.
	for (int32 K = 0; K < Sides; K += 3)
	{
		AddBox(B, Mid + Spoke(K) * (Roof - 0.5), FVector2D(1, 0), 0.06, 0.06, Head + 0.55, Head + 2.0, Made(White * 0.4f, Plain));
	}
	AddBox(B, Mid, FVector2D(1, 0), 0.25, 0.25, Head + 1.1, H + 13.0, Made(White * 0.6f, Plain));
	return 1;
}
