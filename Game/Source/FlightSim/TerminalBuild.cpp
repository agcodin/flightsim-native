#include "TerminalBuild.h"

using namespace FlightMesh;

namespace
{
	// M_Building's patterns that read the texture coordinates, picked by the vertex alpha.
	constexpr float ServiceWall = 0.34f, Cladding = 0.38f, HallGlass = 0.42f, SolarPanel = 0.46f;

	/** The outline moved outward by Out metres; P runs anticlockwise. */
	TArray<FVector2D> Grow(const TArray<FVector2D>& P, double Out)
	{
		TArray<FVector2D> Q;
		const int32 N = P.Num();
		for (int32 K = 0; K < N; ++K)
		{
			const FVector2D D0 = (P[K] - P[(K + N - 1) % N]).GetSafeNormal(), D1 = (P[(K + 1) % N] - P[K]).GetSafeNormal();
			const FVector2D N0(D0.Y, -D0.X), N1(D1.Y, -D1.X), M = (N0 + N1).GetSafeNormal();
			Q.Add(P[K] + M * (Out / FMath::Max(FVector2D::DotProduct(M, N0), 0.5)));
		}
		return Q;
	}

	bool Inside(const TArray<FVector2D>& P, const FVector2D& Q)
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
	}
}

int32 AddTerminal(FPavedBuilder& B, TArray<FVector2D> P, const FPavement& Building)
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
	const uint32 Hash = GetTypeHash(Building.OsmId) * 2654435761u;
	FRandomStream Rng{ int32(Hash) };
	// Linear colours. Each terminal has its own cladding: white, warm grey or blue grey.
	static const FLinearColor Claddings[] = { FLinearColor(0.50f, 0.50f, 0.49f), FLinearColor(0.40f, 0.38f, 0.34f), FLinearColor(0.36f, 0.39f, 0.42f) };
	auto Made = [](FLinearColor C, float Pattern) { C.A = Pattern; return C; };
	const FLinearColor Panel = Claddings[(Hash >> 9) % 3], White(0.56f, 0.56f, 0.55f), Base(0.27f, 0.265f, 0.25f), Alu(0.42f, 0.43f, 0.44f);
	const double H = Building.HeightM, Low = Building.MinHeightM;
	const bool bRaised = Low > 0.5;   // a bridge or an upper floor standing over a road: glass all the way down
	const double Deck = bRaised ? Low : FMath::Min(4.6, H * 0.5), GlassTop = FMath::Max(H - 1.5, Deck + 1.0);
	FMeshBuilder& Out = B.Out;
	const TArray<FVector2D> Ledge = Grow(P, 1.0), Eaves = Grow(P, 2.2);
	const int32 N = P.Num();
	// A horizontal ring between two outlines, seen from above or from below.
	auto Ring = [&](const TArray<FVector2D>& In, const TArray<FVector2D>& Ex, int32 K, double Z, bool bUp, const FLinearColor& Col)
	{
		const int32 J = (K + 1) % N;
		if (bUp)
		{
			Out.Quad(B.World(Ex[K], Z), B.World(Ex[J], Z), B.World(In[J], Z), B.World(In[K], Z), B.Up, Col);
		}
		else
		{
			Out.Quad(B.World(In[K], Z), B.World(In[J], Z), B.World(Ex[J], Z), B.World(Ex[K], Z), -B.Up, Col);
		}
	};
	for (int32 K = 0; K < N; ++K)
	{
		const int32 J = (K + 1) % N;
		const FVector2D A = P[K], C = P[J], Dir = (C - A).GetSafeNormal(), Outward(Dir.Y, -Dir.X);
		const double Len = FVector2D::Distance(A, C);
		const FVector Normal = (B.World(A + Outward, 0.0) - B.World(A, 0.0)).GetSafeNormal();
		auto Wall = [&](const FVector2D& W0, const FVector2D& W1, double Z0, double Z1, const FLinearColor& Col, double U0, double U1, double V0, double V1)
		{
			Out.QuadUV(B.World(W0, Z0), B.World(W1, Z0), B.World(W1, Z1), B.World(W0, Z1), Normal, Col, U0, U1, V0, V1);
		};
		const int32 Bays = FMath::Max(1, FMath::RoundToInt32(Len / 9.0));
		const double Panes = FMath::Max(1.0, FMath::RoundToDouble(Len / Bays / 1.5));
		for (int32 Q = 0; Q < Bays; ++Q)
		{
			const FVector2D W0 = FMath::Lerp(A, C, double(Q) / Bays), W1 = FMath::Lerp(A, C, double(Q + 1) / Bays);
			if (!bRaised)
			{
				// The bay's kind goes in the texture coordinate: blank panels with louvres, a roller
				// door, a door with a window strip, or offices.
				const double Kind = 8.0 * (Len / Bays > 6.0 ? Rng.RandRange(0, 3) : 0);
				Wall(W0, W1, -3.0, 0.0, Made(Base * 0.6f, 1.0f), 0, 0, 0, 0);
				Wall(W0, W1, 0.0, Deck, Made(Base, ServiceWall), Kind, Kind + FMath::Min(Len / Bays / 1.5, 7.5), 0.0, Deck);
			}
			const bool bBlank = Len / Bays > 4.0 && Rng.FRand() < 0.10;
			Wall(W0, W1, Deck, GlassTop, bBlank ? Made(Panel, Cladding) : Made(Panel, HallGlass), 0.0, Panes, 0.0, GlassTop - Deck);
			Wall(W0, W1, GlassTop, H, Made(Panel, Cladding), 0.0, Panes, 0.0, H - GlassTop);
			if (Len > 4.0)
			{
				// A fin up the glass at the bay's edge, and the column it stands on.
				AddBox(B, W0 + Outward * 0.35, Dir, 0.22, 0.70, Deck, H, Made(Alu, 1.0f));
				if (!bRaised)
				{
					AddBox(B, W0 + Outward * 0.2, Dir, 0.60, 0.40, -0.5, Deck, Made(Base * 1.25f, 1.0f));
				}
			}
		}
		auto Edge = [&](const TArray<FVector2D>& Ex, double Z0, double Z1, const FLinearColor& Col)
		{
			Out.Quad(B.World(Ex[K], Z0), B.World(Ex[J], Z0), B.World(Ex[J], Z1), B.World(Ex[K], Z1), Normal, Col);
		};
		// The ledge over the service level, and the eaves.
		Edge(Ledge, Deck - 0.35, Deck + 0.1, Made(White * 0.85f, 1.0f));
		Ring(P, Ledge, K, Deck + 0.1, true, Made(White * 0.8f, 1.0f));
		Ring(P, Ledge, K, Deck - 0.35, false, Made(White * 0.55f, 1.0f));
		Edge(Eaves, H, H + 0.7, Made(White, 1.0f));
		Ring(P, Eaves, K, H, false, Made(White * 0.75f, 1.0f));
	}
	const double Roof = H + 0.7;
	B.Polygon(Eaves, Roof, Made(White * 0.72f, 1.0f));

	// What stands on the roof, in cells 19 by 13 m along the longest wall: blocks of solar panels,
	// skylights, air handlers with a duct, and bare membrane.
	int32 Longest = 0;
	for (int32 K = 1; K < N; ++K)
	{
		if (FVector2D::DistSquared(P[K], P[(K + 1) % N]) > FVector2D::DistSquared(P[Longest], P[(Longest + 1) % N]))
		{
			Longest = K;
		}
	}
	const FVector2D U = (P[(Longest + 1) % N] - P[Longest]).GetSafeNormal(), V(-U.Y, U.X), O = P[Longest];
	double U0 = 0, U1 = 0, V0 = 0, V1 = 0;
	for (const FVector2D& X : P)
	{
		U0 = FMath::Min(U0, FVector2D::DotProduct(X - O, U));
		U1 = FMath::Max(U1, FVector2D::DotProduct(X - O, U));
		V0 = FMath::Min(V0, FVector2D::DotProduct(X - O, V));
		V1 = FMath::Max(V1, FVector2D::DotProduct(X - O, V));
	}
	constexpr double CellU = 19.0, CellV = 13.0;
	const bool bSolar = (Hash >> 14) % 10 < 7;   // most have panels
	for (double Cu = U0 + 3.0 + CellU / 2; Cu < U1 - CellU / 2; Cu += CellU)
	{
		for (double Cv = V0 + 2.5 + CellV / 2; Cv < V1 - CellV / 2; Cv += CellV)
		{
			const FVector2D C = O + U * Cu + V * Cv;
			bool bFits = true;
			for (const double Su : { -0.5, 0.0, 0.5 })
			{
				for (const double Sv : { -0.5, 0.0, 0.5 })
				{
					bFits &= Inside(P, C + U * (Su * CellU) + V * (Sv * CellV));
				}
			}
			const double Pick = Rng.FRand();
			if (!bFits)
			{
				continue;
			}
			if (Pick < (bSolar ? 0.55 : 0.0))
			{
				// Five rows of panels tilted 10 degrees, each with a dark back.
				for (int32 R = 0; R < 5; ++R)
				{
					const double Y = -4.9 + R * 2.25, L = R == 0 || R == 4 ? 6.8 : 8.2;
					const FVector2D F0 = C - U * L + V * Y, F1 = C + U * L + V * Y, B0 = F0 + V * 1.75, B1 = F1 + V * 1.75;
					const FVector Tilt = (B.Up * 0.985 + (B.World(C - V, 0.0) - B.World(C, 0.0)).GetSafeNormal() * 0.17).GetSafeNormal();
					Out.QuadUV(B.World(F0, Roof + 0.25), B.World(F1, Roof + 0.25), B.World(B1, Roof + 0.55), B.World(B0, Roof + 0.55), Tilt, Made(FLinearColor(0.012f, 0.018f, 0.035f), SolarPanel), 0.0, FMath::RoundToDouble(2 * L / 1.05), 0.0, 1.0);
					Out.Quad(B.World(B1, Roof), B.World(B0, Roof), B.World(B0, Roof + 0.55), B.World(B1, Roof + 0.55), (B.World(C + V, 0.0) - B.World(C, 0.0)).GetSafeNormal(), Made(White * 0.25f, 1.0f));
				}
			}
			else if (Pick < (bSolar ? 0.66 : 0.18))
			{
				// A skylight: a glass ridge on a white kerb.
				AddBox(B, C, U, 15.0, 5.0, Roof, Roof + 0.5, Made(White, 1.0f));
				for (const double Side : { -1.0, 1.0 })
				{
					const FVector2D E0 = C - U * (7.2 * -Side) + V * (2.3 * Side), E1 = C + U * (7.2 * -Side) + V * (2.3 * Side);
					const FVector2D R0 = C - U * (7.2 * -Side), R1 = C + U * (7.2 * -Side);
					const FVector Lean = (B.Up * 0.88 + (B.World(C + V * Side, 0.0) - B.World(C, 0.0)).GetSafeNormal() * 0.47).GetSafeNormal();
					Out.QuadUV(B.World(E0, Roof + 0.5), B.World(E1, Roof + 0.5), B.World(R1, Roof + 1.7), B.World(R0, Roof + 1.7), Lean, Made(FLinearColor(0.06f, 0.09f, 0.11f), SolarPanel), 0.0, 9.0, 0.0, 1.0);
				}
				for (const double End : { -1.0, 1.0 })
				{
					AddBox(B, C + U * (7.25 * End), U, 0.12, 3.0, Roof + 0.5, Roof + 1.15, Made(White * 0.8f, 1.0f));
				}
			}
			else if (Pick < (bSolar ? 0.84 : 0.62))
			{
				// Air handlers, and a duct along to them.
				const int32 Units = Rng.RandRange(1, 3);
				for (int32 K = 0; K < Units; ++K)
				{
					const FVector2D At = C + U * (-5.5 + 5.5 * K) + V * Rng.FRandRange(-2.0, 1.0);
					const double L = Rng.FRandRange(2.6, 4.4), W = Rng.FRandRange(2.0, 3.0), Top = Roof + 0.3 + Rng.FRandRange(1.3, 2.4);
					const FLinearColor Grey = Alu * Rng.FRandRange(0.7f, 1.1f);
					AddBox(B, At, U, L, W, Roof + 0.3, Top, Made(Grey, 0.72f));
					AddBox(B, At, U, L * 0.45, W * 0.55, Top, Top + 0.3, Made(Alu * 0.25f, 1.0f));
				}
				AddBox(B, C + V * 3.4, U, 15.0, 0.7, Roof + 0.35, Roof + 0.95, Made(Alu, 1.0f));
			}
		}
	}
	return 1;
}
