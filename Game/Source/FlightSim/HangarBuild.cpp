#include "HangarBuild.h"

using namespace FlightMesh;

namespace
{
	// M_Building's patterns for hangars, picked by the vertex alpha. All read the texture coordinates.
	constexpr float Skylight = 0.46f, MetalWall = 0.73f, DoorLeaf = 0.74f, InsideHall = 0.747f;
}

int32 AddHangar(FPavedBuilder& B, TArray<FVector2D> P, const FPavement& Building, TFunctionRef<bool(const FVector2D&)> Paved)
{
	// Points closer than half a metre only make slivers.
	for (int32 K = P.Num() - 1; K >= 0 && P.Num() > 3; --K)
	{
		if (FVector2D::Distance(P[K], P[(K + 1) % P.Num()]) < 0.5)
		{
			P.RemoveAt(K);
		}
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
		Algo::Reverse(P);
		Area = -Area;
	}
	const int32 N = P.Num();
	const uint32 Hash = GetTypeHash(Building.OsmId) * 2654435761u;
	auto Made = [](FLinearColor C, float Pattern) { C.A = Pattern; return C; };
	// Linear colours. White, cream, pale grey, pale blue or sage walls, each with a darker trim.
	static const FLinearColor Walls[] = { FLinearColor(0.50f, 0.50f, 0.48f), FLinearColor(0.44f, 0.40f, 0.31f), FLinearColor(0.34f, 0.35f, 0.35f), FLinearColor(0.30f, 0.37f, 0.43f), FLinearColor(0.33f, 0.37f, 0.30f) };
	static const FLinearColor Trims[] = { FLinearColor(0.03f, 0.08f, 0.22f), FLinearColor(0.16f, 0.16f, 0.16f), FLinearColor(0.02f, 0.11f, 0.07f), FLinearColor(0.24f, 0.03f, 0.03f), FLinearColor(0.45f, 0.45f, 0.44f) };
	const FLinearColor Wall = Walls[(Hash >> 5) % UE_ARRAY_COUNT(Walls)], Trim = Trims[(Hash >> 11) % UE_ARRAY_COUNT(Trims)];
	const FLinearColor Leaf = (Hash >> 17) % 3 ? Wall * 0.88f : FLinearColor(0.42f, 0.43f, 0.43f);
	const double H = Building.HeightM, DoorH = FMath::Clamp(H * 0.8, FMath::Min(3.0, H - 0.5), H - 0.7);
	FMeshBuilder& Out = B.Out;

	for (int32 K = 0; K < N; ++K)
	{
		const FVector2D A = P[K], C = P[(K + 1) % N], Dir = (C - A).GetSafeNormal(), Outward(Dir.Y, -Dir.X);
		const double Len = FVector2D::Distance(A, C);
		const FVector Normal = (B.World(A + Outward, 0.0) - B.World(A, 0.0)).GetSafeNormal();
		// A face from S0 to S1 along the wall, Proud metres in front of it.
		auto Face = [&](double S0, double S1, double Z0, double Z1, double Proud, const FLinearColor& Col, double U0, double U1)
		{
			const FVector2D W0 = A + Dir * S0 + Outward * Proud, W1 = A + Dir * S1 + Outward * Proud;
			Out.QuadUV(B.World(W0, Z0), B.World(W1, Z0), B.World(W1, Z1), B.World(W0, Z1), Normal, Col, U0, U1, Z0, Z1);
		};
		Face(0, Len, -3.0, 0.0, 0.0, Made(Wall * 0.4f, 1.0f), 0, 0);
		bool bDoors = false;
		for (double D = 5.0; Len > 9.0 && D < 42.0 && !bDoors; D += 4.0)
		{
			bDoors = Paved((A + C) / 2 + Outward * D);
		}
		if (!bDoors)
		{
			Face(0, Len, 0.0, H, 0.0, Made(Wall, MetalWall), 0, Len);
			if (Len > 10.0)
			{
				// A door for people, under a small canopy.
				const FVector2D At = A + Dir * (Len * (0.2 + 0.6 * ((Hash >> (K % 16)) % 64) / 64.0));
				AddBox(B, At + Outward * 0.04, Dir, 1.3, 0.1, 0.0, 2.25, Made(Trim, 1.0f));
				AddBox(B, At + Outward * 0.5, Dir, 1.9, 1.0, 2.5, 2.6, Made(Trim * 0.8f, 1.0f));
			}
			continue;
		}
		// One doorway for a hangar, several along a very long one, and one per aircraft along a shallow row.
		const double Deep = Area / Len;
		const int32 Bays = Deep < 22.0 && Len > 28.0 ? FMath::RoundToInt32(Len / 14.0) : FMath::CeilToInt32(Len / 85.0);
		const double Bay = Len / Bays, DoorW = Bay - FMath::Clamp(Bay * 0.12, 1.2, 8.0);
		for (int32 Q = 0; Q < Bays; ++Q)
		{
			const double S0 = Q * Bay, S1 = S0 + Bay, D0 = S0 + (Bay - DoorW) / 2, D1 = D0 + DoorW;
			Face(S0, D0, 0.0, H, 0.0, Made(Wall, MetalWall), S0, D0);
			Face(D1, S1, 0.0, H, 0.0, Made(Wall, MetalWall), D1, S1);
			Face(D0, D1, DoorH, H, 0.0, Made(Wall, MetalWall), D0, D1);
			// The rail the leaves hang from, and posts either side.
			AddBox(B, A + Dir * ((D0 + D1) / 2) + Outward * 0.4, Dir, DoorW + 0.8, 0.8, DoorH, DoorH + 0.45, Made(Trim, 1.0f));
			for (const double S : { D0 - 0.2, D1 + 0.2 })
			{
				AddBox(B, A + Dir * S + Outward * 0.3, Dir, 0.4, 0.6, -0.3, DoorH, Made(Trim, 1.0f));
			}
			const uint32 Pick = HashCombine(Hash, Q * 977u + K * 131u) * 2654435761u;
			const int32 Leaves = FMath::Max(2, 2 * FMath::RoundToInt32(DoorW / 14.0));
			const double LeafW = DoorW / Leaves;
			// A third of the doorways stand open in the middle, their leaves slid behind the outer ones.
			const int32 OpenLeaves = Leaves >= 4 && (Pick >> 8) % 3 == 0 ? FMath::Max(2, Leaves / 2 - (Leaves / 2) % 2) : 0;
			const int32 FirstOpen = (Leaves - OpenLeaves) / 2;
			if (OpenLeaves > 0)
			{
				if (FParse::Param(FCommandLine::Get(), TEXT("LogSigns")))
				{
					const FVector2D At = A + Dir * ((D0 + D1) / 2);
					UE_LOG(LogTemp, Log, TEXT("HANGAR open at %.0f east, %.0f north, facing %.0f, door %.0f m wide, %.0f m high"), At.X, At.Y, FMath::RadiansToDegrees(FMath::Atan2(Outward.X, Outward.Y)), DoorW, DoorH);
				}
				// The material draws the inside in perspective; the colour tells it how high and deep it is.
				Face(D0 + FirstOpen * LeafW, D0 + (FirstOpen + OpenLeaves) * LeafW, 0.0, DoorH, 0.02,
					FLinearColor(float(FMath::Min(H / 40.0, 1.0)), float(FMath::Clamp(Deep / 100.0, 0.12, 1.0)), 0.3f, InsideHall), 0.0, OpenLeaves * LeafW);
			}
			const double Kind = 16.0 * ((Hash >> 20) % 3);   // plain leaves, a row of windows, or pale panels at the top
			for (int32 L = 0; L < Leaves; ++L)
			{
				if (OpenLeaves > 0 && L >= FirstOpen && L < FirstOpen + OpenLeaves)
				{
					continue;
				}
				const double L0 = D0 + L * LeafW, L1 = L0 + LeafW, Proud = L % 2 ? 0.30 : 0.62;
				AddBox(B, A + Dir * ((L0 + L1) / 2) + Outward * (Proud - 0.09), Dir, LeafW + 0.12, 0.16, 0.06, DoorH, Made(Leaf * 0.5f, 1.0f));
				const FVector2D W0 = A + Dir * (L0 - 0.06) + Outward * Proud, W1 = A + Dir * (L1 + 0.06) + Outward * Proud;
				Out.QuadUV(B.World(W0, 0.06), B.World(W1, 0.06), B.World(W1, DoorH), B.World(W0, DoorH), Normal, Made(Leaf, DoorLeaf),
					Kind, Kind + FMath::Clamp(FMath::RoundToDouble(LeafW / 1.6), 2.0, 12.0), 0.0, 1.0);
			}
		}
	}

	// The smallest rectangle round the outline, its long side along U.
	FVector2D Mid, U(1, 0);
	double L = 0, W = 0, Best = TNumericLimits<double>::Max();
	for (int32 K = 0; K < N; ++K)
	{
		const FVector2D X = (P[(K + 1) % N] - P[K]).GetSafeNormal(), Y(-X.Y, X.X);
		FVector2D Lo(1e9, 1e9), Hi(-1e9, -1e9);
		for (const FVector2D& Pt : P)
		{
			const FVector2D Q(FVector2D::DotProduct(Pt, X), FVector2D::DotProduct(Pt, Y));
			Lo = FVector2D::Min(Lo, Q);
			Hi = FVector2D::Max(Hi, Q);
		}
		const FVector2D Size = Hi - Lo;
		if (Size.X * Size.Y < Best)
		{
			Best = Size.X * Size.Y;
			Mid = X * (Lo.X + Hi.X) / 2 + Y * (Lo.Y + Hi.Y) / 2;
			U = Size.X >= Size.Y ? X : Y;
			L = FMath::Max(Size.X, Size.Y) / 2;
			W = FMath::Min(Size.X, Size.Y) / 2;
		}
	}
	const FLinearColor Metal = FLinearColor(0.40f, 0.41f, 0.41f) * (0.75f + 0.35f * ((Hash >> 23) % 64) / 64.0f);
	if (Area / Best < 0.93)
	{
		// An odd shape: a flat roof inside a low parapet in the trim's colour.
		for (int32 K = 0; K < N; ++K)
		{
			const FVector2D A = P[K], C = P[(K + 1) % N], Dir = (C - A).GetSafeNormal(), Outward(Dir.Y, -Dir.X);
			AddBox(B, (A + C) / 2, Dir, FVector2D::Distance(A, C) + 0.3, 0.3, H - 0.3, H + 0.6, Made(Trim, 1.0f));
		}
		B.Polygon(MoveTemp(P), H, Made(Metal, 1.0f));
		return 1;
	}
	const FVector2D V(-U.Y, U.X);
	const bool bArch = (Hash >> 15) % 3 == 0;
	const double Rise = bArch ? FMath::Clamp(W * 0.28, 1.0, 9.0) : FMath::Clamp(W * 0.14, 0.6, 5.0);
	const int32 Strips = bArch ? 10 : 2;
	const double Wo = W + 0.5, Lo = L + 0.5;
	auto Height = [&](double T) { return H + Rise * (bArch ? 1.0 - T * T : 1.0 - FMath::Abs(T)); };
	auto Along = [&](double X, double T) { return Mid + U * X + V * (Wo * T); };
	const FVector East = (B.World(Mid + V, 0.0) - B.World(Mid, 0.0)).GetSafeNormal();
	for (int32 S = 0; S < Strips; ++S)
	{
		const double T0 = -1.0 + 2.0 * S / Strips, T1 = -1.0 + 2.0 * (S + 1) / Strips, Z0 = Height(T0), Z1 = Height(T1);
		const FVector Nm = (B.Up * (Wo * (T1 - T0)) - East * (Z1 - Z0)).GetSafeNormal();
		Out.QuadUV(B.World(Along(-Lo, T0), Z0), B.World(Along(Lo, T0), Z0), B.World(Along(Lo, T1), Z1), B.World(Along(-Lo, T1), Z1), Nm, Made(Metal, MetalWall), 0.0, 2 * Lo, 0.0, 1.0);
		for (const double End : { -1.0, 1.0 })
		{
			// The gable over the end wall, and the trim along the roof's edge.
			const FVector Face = (B.World(Mid + U * End, 0.0) - B.World(Mid, 0.0)).GetSafeNormal();
			const FVector2D G0 = Along(L * End, T0 * End), G1 = Along(L * End, T1 * End), E0 = Along(Lo * End, T0 * End), E1 = Along(Lo * End, T1 * End);
			const double Zg0 = Height(T0), Zg1 = Height(T1);
			Out.QuadUV(B.World(G0, H), B.World(G1, H), B.World(G1, Zg1), B.World(G0, Zg0), Face, Made(Wall, MetalWall), T0 * W + W, T1 * W + W, 4.0, 4.0);
			Out.Quad(B.World(E0, Zg0 - 0.5), B.World(E1, Zg1 - 0.5), B.World(E1, Zg1 + 0.04), B.World(E0, Zg0 + 0.04), Face, Made(Trim, 1.0f));
			Out.Quad(B.World(G0, Zg0 - 0.02), B.World(G1, Zg1 - 0.02), B.World(E1, Zg1 - 0.02), B.World(E0, Zg0 - 0.02), -B.Up, Made(Metal * 0.5f, 1.0f));
		}
		// Skylights: strips of pale sheet up the slope, every 12 m or so.
		const int32 Lights = FMath::FloorToInt32((2 * L - 6.0) / 12.0);
		if ((Hash >> 27) % 4 != 0 && W > 7.0 && T0 > -0.95 - (bArch ? 0.0 : 1.0) && T1 < 0.95 + (bArch ? 0.0 : 1.0))
		{
			for (int32 I = 0; I < Lights; ++I)
			{
				const double X = (I - (Lights - 1) / 2.0) * 12.0, A0 = bArch ? T0 : FMath::Lerp(T0, T1, 0.18), A1 = bArch ? T1 : FMath::Lerp(T0, T1, 0.82);
				Out.QuadUV(B.World(Along(X - 0.7, A0), Height(A0) + 0.07), B.World(Along(X + 0.7, A0), Height(A0) + 0.07), B.World(Along(X + 0.7, A1), Height(A1) + 0.07), B.World(Along(X - 0.7, A1), Height(A1) + 0.07),
					Nm, Made(FLinearColor(0.20f, 0.23f, 0.24f), Skylight), 0.0, 1.0, 0.0, 1.0);
			}
		}
	}
	for (const double Side : { -1.0, 1.0 })
	{
		// The eaves' gutters, and the soffit behind them.
		AddBox(B, Mid + V * (Wo * Side), U, 2 * Lo, 0.25, H - 0.45, H + 0.04, Made(Trim, 1.0f));
		const FVector2D S0 = Mid - U * Lo + V * (W * Side), S1 = Mid + U * Lo + V * (W * Side), S2 = Mid + U * Lo + V * (Wo * Side), S3 = Mid - U * Lo + V * (Wo * Side);
		Out.Quad(B.World(S0, H - 0.02), B.World(S1, H - 0.02), B.World(S2, H - 0.02), B.World(S3, H - 0.02), -B.Up, Made(Metal * 0.5f, 1.0f));
	}
	// Vents along the ridge.
	for (double X = -L + 8.0; X < L - 7.0 && W > 7.0; X += 18.0)
	{
		AddPrism(B, Mid + U * (X + 3.0), U, 0.55, 8, H + Rise - 0.3, H + Rise + 0.9, Made(Metal * 0.9f, 1.0f));
	}
	return 1;
}
