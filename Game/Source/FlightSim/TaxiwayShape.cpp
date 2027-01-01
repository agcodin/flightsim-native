#include "TaxiwayShape.h"

namespace TaxiwayShape
{
namespace
{
	constexpr double CosSharp = 0.6428;   // 50 degrees
	constexpr double CellM = 50.0;

	FIntPoint CellOf(const FVector2D& X)
	{
		return FIntPoint(FMath::FloorToInt32(X.X / CellM), FMath::FloorToInt32(X.Y / CellM));
	}
}

FIntPoint NodeKey(const FVector2D& P)
{
	return FIntPoint(FMath::RoundToInt32(P.X), FMath::RoundToInt32(P.Y));
}

void FNodes::Add(const TArray<FVector2D>& P, double HalfWidth)
{
	for (int32 K = 0; K < P.Num(); ++K)
	{
		TArray<FArm>& Here = Arms.FindOrAdd(NodeKey(P[K]));
		for (const int32 N : { K - 1, K + 1 })
		{
			if (P.IsValidIndex(N) && !P[N].Equals(P[K], 0.05))
			{
				Here.Add({ (P[N] - P[K]).GetSafeNormal(), FVector2D::Distance(P[N], P[K]), HalfWidth, P[K] });
			}
		}
	}
}

const FNodes::FArm* FNodes::Onward(const FVector2D& At, const FVector2D& Dir) const
{
	const FArm* Best = nullptr;
	double BestCos = CosSharp;
	if (const TArray<FArm>* Here = Arms.Find(NodeKey(At)))
	{
		for (const FArm& A : *Here)
		{
			const double Cos = FVector2D::DotProduct(A.Dir, Dir);
			if (Cos > BestCos)
			{
				BestCos = Cos;
				Best = &A;
			}
		}
	}
	return Best;
}

TArray<FVector2D> Smooth(const TArray<FVector2D>& In, const FNodes& Nodes)
{
	TArray<FVector2D> P;
	for (const FVector2D& X : In)
	{
		if (P.IsEmpty() || !P.Last().Equals(X, 0.05))
		{
			P.Add(X);
		}
	}
	const int32 N = P.Num();
	if (N < 2)
	{
		return P;
	}
	// The direction of travel through a point between pieces D0, L0 long, and D1, L1 long. A curve
	// leaves a straight along the straight. Between two pieces of a curve it is the tangent of the
	// circle through the three points.
	auto Tangent = [](const FVector2D& D0, double L0, const FVector2D& D1, double L1)
	{
		if (L0 > 2.5 * L1)
		{
			return D0;
		}
		if (L1 > 2.5 * L0)
		{
			return D1;
		}
		return (D0 * L1 + D1 * L0).GetSafeNormal();
	};
	TArray<FVector2D> In0, Out0;   // the tangent arriving at and leaving each point
	In0.SetNum(N);
	Out0.SetNum(N);
	for (int32 K = 0; K < N; ++K)
	{
		const FVector2D D0 = K > 0 ? (P[K] - P[K - 1]).GetSafeNormal() : FVector2D::ZeroVector;
		const FVector2D D1 = K + 1 < N ? (P[K + 1] - P[K]).GetSafeNormal() : FVector2D::ZeroVector;
		if (K > 0 && K + 1 < N)
		{
			if (FVector2D::DotProduct(D0, D1) < CosSharp)
			{
				In0[K] = D0;
				Out0[K] = D1;
			}
			else
			{
				In0[K] = Out0[K] = Tangent(D0, FVector2D::Distance(P[K], P[K - 1]), D1, FVector2D::Distance(P[K + 1], P[K]));
			}
		}
		else if (K == 0)
		{
			// The taxiway this one runs on from, seen from its far side.
			const FNodes::FArm* Back = Nodes.Onward(P[K], -D1);
			Out0[K] = Back ? Tangent(-Back->Dir, Back->Length, D1, FVector2D::Distance(P[1], P[0])) : D1;
		}
		else
		{
			const FNodes::FArm* On = Nodes.Onward(P[K], D0);
			In0[K] = On ? Tangent(D0, FVector2D::Distance(P[K], P[K - 1]), On->Dir, On->Length) : D0;
		}
	}
	TArray<FVector2D> Out{ P[0] };
	for (int32 K = 0; K + 1 < N; ++K)
	{
		const double Len = FVector2D::Distance(P[K], P[K + 1]);
		const FVector2D D = (P[K + 1] - P[K]) / Len;
		const double Bend = FMath::Max(FMath::Abs(FVector2D::CrossProduct(D, Out0[K])), FMath::Abs(FVector2D::CrossProduct(D, In0[K + 1])));
		if (Bend > 0.01)
		{
			// A cubic along the two tangents. On a long piece they reach no more than 30 m, so a
			// straight only bends near its end.
			const double M = FMath::Min(Len, 30.0);
			const int32 Steps = FMath::Clamp(FMath::CeilToInt32(FMath::Max(Len / 4.0, Bend * 12.0)), 3, 40);
			for (int32 S = 1; S < Steps; ++S)
			{
				const double T = double(S) / Steps, T2 = T * T, T3 = T2 * T;
				Out.Add(P[K] * (2 * T3 - 3 * T2 + 1) + Out0[K] * M * (T3 - 2 * T2 + T) + P[K + 1] * (3 * T2 - 2 * T3) + In0[K + 1] * M * (T3 - T2));
			}
		}
		Out.Add(P[K + 1]);
	}
	return Out;
}

TArray<FVector2D> Resample(const TArray<FVector2D>& P, double StepM)
{
	TArray<FVector2D> Out;
	for (int32 K = 0; K < P.Num(); ++K)
	{
		if (K > 0)
		{
			const int32 Steps = FMath::CeilToInt32(FVector2D::Distance(P[K - 1], P[K]) / StepM);
			for (int32 S = 1; S < Steps; ++S)
			{
				Out.Add(FMath::Lerp(P[K - 1], P[K], double(S) / Steps));
			}
		}
		Out.Add(P[K]);
	}
	return Out;
}

TArray<FVector2D> Offset(const TArray<FVector2D>& P, double Right)
{
	TArray<FVector2D> Out;
	Out.Reserve(P.Num());
	for (int32 K = 0; K < P.Num(); ++K)
	{
		FVector2D D0 = K > 0 ? (P[K] - P[K - 1]).GetSafeNormal() : FVector2D::ZeroVector;
		FVector2D D1 = K + 1 < P.Num() ? (P[K + 1] - P[K]).GetSafeNormal() : FVector2D::ZeroVector;
		if (D0.IsNearlyZero())
		{
			D0 = D1;
		}
		if (D1.IsNearlyZero())
		{
			D1 = D0;
		}
		const FVector2D T = (D0 + D1).GetSafeNormal();
		const double Cos = FMath::Max(FVector2D::DotProduct(T, D0), 0.6);   // at most 1.7 times as far out at a sharp corner
		Out.Add(P[K] + FVector2D(T.Y, -T.X) * (Right / Cos));
	}
	return Out;
}

TArray<FVector2D> Simplify(const TArray<FVector2D>& P, double MaxM)
{
	if (P.Num() < 3)
	{
		return P;
	}
	TArray<FVector2D> Out{ P[0] };
	int32 From = 0;
	for (int32 K = 1; K + 1 < P.Num(); ++K)
	{
		const FVector2D D = P[K + 1] - P[From];
		const double Len = D.Size();
		bool bKeep = Len > MaxM;
		for (int32 J = From + 1; J <= K && !bKeep; ++J)
		{
			bKeep = Len < 0.01 || FMath::Abs(FVector2D::CrossProduct(D / Len, P[J] - P[From])) > 0.01;
		}
		if (bKeep)
		{
			Out.Add(P[K]);
			From = K;
		}
	}
	Out.Add(P.Last());
	return Out;
}

TArray<FVector2D> Part(const TArray<FVector2D>& P, double From, double To)
{
	TArray<FVector2D> Out;
	double S = 0;
	for (int32 K = 0; K + 1 < P.Num(); ++K)
	{
		const double Len = FVector2D::Distance(P[K], P[K + 1]);
		if (Len < 1e-6)
		{
			continue;
		}
		if (S + Len > From && S < To)
		{
			if (Out.IsEmpty())
			{
				Out.Add(FMath::Lerp(P[K], P[K + 1], FMath::Max((From - S) / Len, 0.0)));
			}
			Out.Add(FMath::Lerp(P[K], P[K + 1], FMath::Min((To - S) / Len, 1.0)));
		}
		S += Len;
	}
	return Out;
}

void FBands::Add(const TArray<FVector2D>& P, double HalfWidth, int32 Way)
{
	for (int32 K = 0; K + 1 < P.Num(); ++K)
	{
		const int32 Index = Pieces.Add({ P[K], P[K + 1], HalfWidth, Way });
		const FIntPoint Lo = CellOf(FVector2D::Min(P[K], P[K + 1]) - HalfWidth - 2.0), Hi = CellOf(FVector2D::Max(P[K], P[K + 1]) + HalfWidth + 2.0);
		for (int32 X = Lo.X; X <= Hi.X; ++X)
		{
			for (int32 Y = Lo.Y; Y <= Hi.Y; ++Y)
			{
				Grid.FindOrAdd(FIntPoint(X, Y)).Add(Index);
			}
		}
	}
}

bool FBands::Covers(const FVector2D& X, int32 Way, double Inside, bool bPastEnds) const
{
	const TArray<int32>* Cell = Grid.Find(CellOf(X));
	return Cell && Cell->ContainsByPredicate([&](int32 Index)
	{
		const FPiece& T = Pieces[Index];
		if (T.Way == Way)
		{
			return false;
		}
		// Square to the piece, not past its ends, so an edge line runs right up to where the next
		// taxiway carries on.
		const FVector2D D = T.B - T.A;
		double F = FVector2D::DotProduct(X - T.A, D) / FMath::Max(D.SizeSquared(), 1e-6);
		if (bPastEnds)
		{
			F = FMath::Clamp(F, 0.0, 1.0);
		}
		return F >= 0.0 && F <= 1.0 && FVector2D::Distance(X, T.A + D * F) < T.HalfWidth - Inside;
	});
}

bool FBands::OnCentreline(const FVector2D& X, double Within) const
{
	const TArray<int32>* Cell = Grid.Find(CellOf(X));
	return Cell && Cell->ContainsByPredicate([&](int32 Index)
	{
		const FPiece& T = Pieces[Index];
		return FMath::PointDistToSegment(FVector(X, 0), FVector(T.A, 0), FVector(T.B, 0)) < Within;
	});
}

double FBands::FirstAhead(const FVector2D& X, const FVector2D& Dir, double MaxM, FVector2D& LaneDir) const
{
	double Best = -1.0;
	for (const FPiece& T : Pieces)
	{
		const FVector2D D = T.B - T.A;
		const double Det = FVector2D::CrossProduct(Dir, D);
		if (FMath::Abs(Det) < 1e-6)
		{
			continue;
		}
		const double Ahead = FVector2D::CrossProduct(T.A - X, D) / Det, Along = FVector2D::CrossProduct(T.A - X, Dir) / Det;
		if (Ahead >= 0.0 && Ahead <= MaxM && Along >= 0.0 && Along <= 1.0 && (Best < 0.0 || Ahead < Best))
		{
			Best = Ahead;
			LaneDir = D.GetSafeNormal();
		}
	}
	return Best;
}

void FAreas::Add(TArray<FVector2D> P)
{
	if (P.Num() >= 3)
	{
		FArea A{ MoveTemp(P), FBox2D(ForceInit) };
		for (const FVector2D& X : A.P)
		{
			A.Box += X;
		}
		Areas.Add(MoveTemp(A));
	}
}

bool FAreas::Contains(const FVector2D& X) const
{
	for (const FArea& A : Areas)
	{
		if (!A.Box.IsInside(X))
		{
			continue;
		}
		bool bIn = false;
		for (int32 I = 0, J = A.P.Num() - 1; I < A.P.Num(); J = I++)
		{
			if ((A.P[I].Y > X.Y) != (A.P[J].Y > X.Y) && X.X < (A.P[J].X - A.P[I].X) * (X.Y - A.P[I].Y) / (A.P[J].Y - A.P[I].Y) + A.P[I].X)
			{
				bIn = !bIn;
			}
		}
		if (bIn)
		{
			return true;
		}
	}
	return false;
}
}
