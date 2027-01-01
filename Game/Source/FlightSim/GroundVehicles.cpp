#include "GroundVehicles.h"

#include "Misc/ScopeExit.h"
#include "AircraftTypes.h"

using namespace FlightMesh;

namespace FlightGse
{
namespace
{
	// Linear colours. GSE is mostly white, yellow or orange with dark running gear.
	const FLinearColor White(0.55f, 0.55f, 0.53f), Yellow(0.62f, 0.42f, 0.02f), Orange(0.75f, 0.18f, 0.01f), Dark(0.025f, 0.025f, 0.028f),
		Glass(0.03f, 0.04f, 0.05f), Grey(0.22f, 0.22f, 0.22f), Blue(0.02f, 0.06f, 0.2f), Steel(0.35f, 0.36f, 0.37f), Red(0.45f, 0.02f, 0.02f);

	/** Four wheels under a body Length long and Width wide. */
	void Wheels(FPavedBuilder& B, const FVector2D& C, const FVector2D& F, double Length, double Width, double Size = 0.9)
	{
		const FVector2D L(-F.Y, F.X);
		for (const double A : { -0.32, 0.32 })
		{
			for (const double S : { -0.5, 0.5 })
			{
				AddBox(B, C + F * (A * Length) + L * (S * (Width - 0.3)), F, Size, 0.4, 0.0, Size, Dark);
			}
		}
	}
}

void AddBeam(FPavedBuilder& B, const FVector2D& A, double ZA, const FVector2D& Bp, double ZB, double Width, double Height, const FLinearColor& Col)
{
	const FVector2D D = (Bp - A).GetSafeNormal();
	if (D.IsNearlyZero())
	{
		return;
	}
	const FVector2D L(-D.Y, D.X);
	// Anticlockwise from above, as AddBox has them, with the bottom height of each corner.
	const FVector2D P[4] = { A - L * Width / 2, Bp - L * Width / 2, Bp + L * Width / 2, A + L * Width / 2 };
	const double Z[4] = { ZA, ZB, ZB, ZA };
	const FVector2D Mid = (A + Bp) / 2;
	const FVector Up = (B.World(Mid, 1.0) - B.World(Mid, 0.0)).GetSafeNormal();
	for (int32 K = 0; K < 4; ++K)
	{
		const int32 N = (K + 1) % 4;
		const FVector2D Out = ((P[K] + P[N]) / 2 - Mid).GetSafeNormal();
		const FVector Normal = (B.World(Mid + Out, 0.0) - B.World(Mid, 0.0)).GetSafeNormal();
		B.Out.Quad(B.World(P[K], Z[K]), B.World(P[N], Z[N]), B.World(P[N], Z[N] + Height), B.World(P[K], Z[K] + Height), Normal, Col);
	}
	B.Out.Quad(B.World(P[0], Z[0] + Height), B.World(P[1], Z[1] + Height), B.World(P[2], Z[2] + Height), B.World(P[3], Z[3] + Height), Up, Col * 1.15f);
	B.Out.Quad(B.World(P[0], Z[0]), B.World(P[3], Z[3]), B.World(P[2], Z[2]), B.World(P[1], Z[1]), -Up, Col * 0.6f);
}

double LengthOf(EKind Kind)
{
	switch (Kind)
	{
	case EKind::Tug: return 6.2;
	case EKind::Gpu: return 3.4;
	case EKind::BeltLoader: return 7.5;
	case EKind::Catering: return 8.5;
	case EKind::Fuel: return 7.0;
	case EKind::ContainerLoader: return 9.0;
	case EKind::CartTrain:
	case EKind::UldTrain: return 15.0;
	case EKind::FireTruck: return 12.0;
	default: return 0.6;
	}
}

void AddVehicle(FPavedBuilder& B, const FSpot& S)
{
	const int32 First = B.Out.C.Num();
	const FVector2D F = S.Fwd.GetSafeNormal(), L(-F.Y, F.X), C = S.At;
	auto Box = [&](double Along, double Across, double Len, double Wid, double Z0, double Z1, const FLinearColor& Col)
	{
		AddBox(B, C + F * Along + L * Across, F, Len, Wid, Z0, Z1, Col);
	};
	// The alpha tells the building material this is a vehicle, which the apron lights from below.
	ON_SCOPE_EXIT
	{
		for (int32 K = First; K < B.Out.C.Num(); ++K)
		{
			B.Out.C[K].A = 0.85f;
		}
	};
	switch (S.Kind)
	{
	case EKind::FireTruck:
	{
		// An airport fire truck (ARFF): a long three-axle body in lime yellow, the cab ahead with its
		// wide windscreen, the roof turret behind the cab and the bumper turret low in front.
		const FLinearColor Lime(0.55f, 0.6f, 0.02f);
		Box(-1.0, 0, 9.6, 2.9, 0.7, 3.0, Lime);
		Box(4.6, 0, 2.4, 3.0, 0.7, 3.4, Lime);
		Box(5.75, 0, 0.12, 2.6, 2.0, 3.1, Glass);
		Box(4.6, 1.52, 1.6, 0.06, 2.1, 3.0, Glass);
		Box(4.6, -1.52, 1.6, 0.06, 2.1, 3.0, Glass);
		Box(-1.0, 0, 9.62, 2.92, 1.5, 1.7, White);
		Box(3.0, 0, 0.5, 0.5, 3.0, 3.5, Steel);
		Box(3.4, 0, 1.4, 0.18, 3.3, 3.45, Steel);
		Box(6.0, 0, 0.5, 0.4, 0.8, 1.1, Steel);
		Box(4.6, 0, 1.6, 2.0, 3.4, 3.55, Red);
		for (const double A : { 4.0, -1.8, -3.8 })
		{
			Wheels(B, C + F * A, F, 0.01, 2.9, 1.4);
		}
		break;
	}
	case EKind::Tug:
		// A low towbarless tug: a long flat body with the driver's cab at the back.
		Box(0.4, 0, 5.0, 2.9, 0.35, 1.25, Yellow);
		Box(-2.3, 0, 1.6, 2.2, 0.35, 1.5, Yellow);
		Box(-2.3, 0, 1.4, 1.9, 1.5, 2.45, Glass);
		Box(-2.3, 0, 1.6, 2.1, 2.45, 2.6, White);
		Wheels(B, C, F, 5.4, 2.9, 1.0);
		break;
	case EKind::Gpu:
		// A towed ground power unit with its drawbar.
		Box(0, 0, 2.6, 1.5, 0.45, 1.75, White);
		Box(0, 0, 2.62, 1.52, 1.4, 1.55, Grey);
		Box(1.8, 0, 1.0, 0.12, 0.45, 0.55, Dark);
		Wheels(B, C, F, 2.6, 1.5, 0.6);
		break;
	case EKind::BeltLoader:
	{
		// A chassis with the driver at the back left and a belt rising to the hold door ahead.
		Box(0, 0, 7.0, 2.1, 0.35, 0.95, White);
		Box(-2.6, 0.55, 1.3, 0.9, 0.95, 2.1, Glass);
		Box(-2.6, 0.55, 1.4, 1.0, 2.1, 2.2, White);
		const double Top = FMath::Max(S.Lift, 1.2);
		AddBeam(B, C - F * 3.2 - L * 0.2, 0.95, C + F * 3.7 - L * 0.2, Top, 0.95, 0.25, Dark);
		AddBeam(B, C - F * 3.2 - L * 0.72, 1.05, C + F * 3.7 - L * 0.72, Top + 0.1, 0.1, 0.35, Yellow);
		AddBeam(B, C - F * 3.2 + L * 0.32, 1.05, C + F * 3.7 + L * 0.32, Top + 0.1, 0.1, 0.35, Yellow);
		Box(1.6, -0.2, 0.25, 0.25, 0.95, 0.95 + (Top - 0.95) * 0.68, Steel);
		Wheels(B, C, F, 6.4, 2.1, 0.75);
		break;
	}
	case EKind::Catering:
	{
		// A high-lift catering truck: the cab ahead, the box on a scissor lift behind it, and a
		// platform reaching forward over the cab to the door.
		const double Floor = FMath::Max(S.Lift, 1.25);
		Box(0, 0, 8.4, 2.4, 0.45, 1.15, Dark);
		Box(3.1, 0, 2.0, 2.45, 1.15, 2.85, White);
		Box(3.95, 0, 0.3, 2.2, 1.6, 2.6, Glass);
		Box(-1.2, 0, 5.8, 2.55, Floor, Floor + 2.5, White);
		Box(-1.2, 0, 5.82, 2.57, Floor + 0.9, Floor + 1.1, Blue);
		Box(2.8, 0, 2.2, 2.0, Floor - 0.12, Floor, Grey);
		if (Floor > 1.6)
		{
			for (const double A : { -2.8, 0.4 })
			{
				AddBeam(B, C + F * A, 1.15, C + F * (A + 2.4), Floor - 0.15, 0.2, 0.18, Steel);
				AddBeam(B, C + F * (A + 2.4), 1.15, C + F * A, Floor - 0.15, 0.2, 0.18, Steel);
			}
		}
		Wheels(B, C, F, 8.0, 2.4, 1.0);
		break;
	}
	case EKind::Fuel:
		// A hydrant dispenser: low, with a platform that lifts to the wing.
		Box(0, 0, 7.0, 2.5, 0.45, 1.35, White);
		Box(2.6, 0, 1.8, 2.4, 1.35, 2.35, White);
		Box(3.45, 0, 0.12, 2.2, 1.6, 2.2, Glass);
		Box(-1.0, 0, 3.4, 2.3, 1.35, 1.9, Red);
		Box(-1.0, 0, 2.6, 1.8, 1.9, FMath::Max(S.Lift, 2.0), Steel);
		Wheels(B, C, F, 6.6, 2.5, 1.0);
		break;
	case EKind::ContainerLoader:
	{
		// A main-deck container loader: a long low frame with a front platform lifted to the
		// hold door and a bridge platform behind it.
		const double Top = FMath::Max(S.Lift, 1.0);
		Box(0, 0, 9.0, 3.5, 0.3, 0.75, Yellow);
		Box(-3.6, -1.6, 1.2, 1.0, 0.75, 2.4, Glass);
		Box(2.4, 0, 3.4, 3.4, Top - 0.25, Top, Dark);
		Box(-1.0, 0, 3.6, 3.4, 0.75 + (Top - 0.75) * 0.4, 1.0 + (Top - 0.75) * 0.4, Dark);
		for (const double S2 : { -1.5, 1.5 })
		{
			Box(2.4, S2, 0.3, 0.3, 0.75, Top - 0.25, Steel);
		}
		Wheels(B, C, F, 8.4, 3.5, 0.6);
		break;
	}
	case EKind::CartTrain:
	case EKind::UldTrain:
	{
		// A tractor with three carts behind it: covered baggage carts, or open dollies with containers.
		Box(5.9, 0, 2.6, 1.5, 0.35, 1.25, Orange);
		Box(5.5, 0, 1.0, 1.3, 1.25, 1.9, Glass);
		Box(5.5, 0, 1.2, 1.5, 1.9, 2.0, Orange);
		for (int32 K = 0; K < 3; ++K)
		{
			const double A = 2.6 - K * 3.9;
			Box(A, 0, 3.2, 1.6, 0.35, 0.55, Grey);
			Box(A + 1.85, 0, 0.6, 0.08, 0.4, 0.45, Dark);
			if (S.Kind == EKind::CartTrain)
			{
				Box(A, 0, 3.2, 1.6, 1.75, 1.85, Blue);
				for (const double E : { -1.5, 1.5 })
				{
					for (const double W : { -0.75, 0.75 })
					{
						Box(A + E, W, 0.08, 0.08, 0.55, 1.75, Steel);
					}
				}
				Box(A, 0, 2.6, 1.3, 0.55, 1.2, FLinearColor(0.12f, 0.09f, 0.05f));
			}
			else
			{
				Box(A, 0, 3.0, 1.5, 0.55, 2.15, Steel);
			}
			Wheels(B, C + F * A, F, 3.0, 1.6, 0.4);
		}
		break;
	}
	case EKind::Cone:
		Box(0, 0, 0.45, 0.45, 0.0, 0.06, Dark);
		Box(0, 0, 0.32, 0.32, 0.06, 0.45, Orange);
		Box(0, 0, 0.22, 0.22, 0.45, 0.55, White);
		Box(0, 0, 0.16, 0.16, 0.55, 0.75, Orange);
		break;
	case EKind::Chocks:
		Box(0, 0, 0.35, 0.5, 0.0, 0.25, Yellow);
		break;
	}
}

TArray<FSpot> ServiceSpots(const FAircraftType& T, const FVector2D& Nose, const FVector2D& Fwd, bool bFull)
{
	TArray<FSpot> Out;
	const FVector2D F = Fwd.GetSafeNormal(), R(F.Y, -F.X);
	// X metres aft of the nose, Y to the right.
	auto At = [&](double X, double Y) { return Nose - F * X + R * Y; };
	const double L = T.LengthM(), S = T.SpanM(), Hw = T.HalfWidth(), NoseGear = T.NoseGearX(), MainGear = T.MainGearX;
	for (const double Y : { -0.55, 0.55 })
	{
		Out.Add({ EKind::Chocks, At(NoseGear - 0.7, Y), R });
	}
	if (T.CodeLetter() == 'A')
	{
		for (const double Y : { -1.3, 1.3 })
		{
			Out.Add({ EKind::Chocks, At(MainGear - 0.5, Y), R });
		}
		return Out;
	}
	const bool bWide = T.CodeLetter() >= 'D';
	// Cones at the wingtips, in front of the engines and behind the tail.
	for (const double Side : { -1.0, 1.0 })
	{
		Out.Add({ EKind::Cone, At(0.6 * L, Side * (S / 2 - 0.3)), F });
		if (!bFull)
		{
			// In front of the engines; a full turnaround has the forward loader there instead.
			Out.Add({ EKind::Cone, At(0.23 * L, Side * 0.15 * S), F });
		}
	}
	Out.Add({ EKind::Cone, At(L + 1.5, 0), F });
	Out.Add({ EKind::Gpu, At(-2.5, 3.5), F });
	if (!bFull)
	{
		return Out;
	}
	// Holds: loaders square to the fuselage, their front at the hold door, carts beside them.
	const double HoldSill = FMath::Max(1.1, T.SillZ() * 0.55);
	const EKind Loader = bWide ? EKind::ContainerLoader : EKind::BeltLoader;
	const double LoaderLen = LengthOf(Loader);
	for (const double X : { 0.2 * L, 0.66 * L })
	{
		Out.Add({ Loader, At(X, Hw + 0.3 + LoaderLen / 2), -R, HoldSill });
		Out.Add({ bWide ? EKind::UldTrain : EKind::CartTrain, At(X + 6.5, Hw + LoaderLen + 2.5), F });
	}
	if (bWide)
	{
		Out.Add({ EKind::BeltLoader, At(0.77 * L, Hw + 0.3 + 3.75), -R, HoldSill * 0.85 });
	}
	// Catering at the first and the aft right doors, box lifted to the sill.
	const double FirstDoor = T.BridgeDoorsX.IsEmpty() ? 0.12 * L : T.BridgeDoorsX[0];
	for (const double X : { FirstDoor, 0.84 * L })
	{
		Out.Add({ EKind::Catering, At(X, Hw + 0.3 + 4.2), -R, T.SillZ() });
	}
	// Fuel ahead of the right wing, facing forward so it can drive straight off.
	Out.Add({ EKind::Fuel, At(0.43 * L, 0.29 * S), F, 2.0 });
	return Out;
}
}
