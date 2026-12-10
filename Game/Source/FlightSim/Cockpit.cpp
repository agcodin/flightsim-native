#include "Cockpit.h"

#include "AircraftPawn.h"
#include "FlightSimHUD.h"
#include "JSBSimMovementComponent.h"
#include "Engine/Canvas.h"
#include "Engine/TextureRenderTarget2D.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

FCockpitSpec FCockpitSpec::B777()
{
	FCockpitSpec S;
	// From the exterior model's fuselage table (Aircraft/B777_300ER/build.py): x, crown, keel, half width.
	const double Table[][4] = { { 0.0, 5.21, 5.21, 0.0 }, { 0.2, 5.74, 4.71, 0.47 }, { 0.5, 5.97, 4.45, 0.70 }, { 1.0, 6.23, 4.15, 0.96 }, { 1.5, 6.74, 3.95, 1.22 }, { 2.0, 7.03, 3.76, 1.45 }, { 2.5, 7.32, 3.63, 1.61 }, { 3.0, 7.55, 3.49, 1.82 }, { 3.5, 7.74, 3.34, 1.99 }, { 4.0, 7.90, 3.21, 2.15 }, { 5.0, 8.18, 3.01, 2.42 }, { 6.0, 8.40, 2.82, 2.66 }, { 7.0, 8.54, 2.73, 2.84 } };
	for (const auto& R : Table)
	{
		S.Sections.Add(FVector4(R[0], R[1], R[2], R[3]));
	}
	return S;
}

namespace
{
/** Model metres (x aft, y right, z up) to the component's centimetres (x forward). */
FVector ToUe(const FVector& B) { return FVector(-B.X * 100.0, B.Y * 100.0, B.Z * 100.0); }
FVector NormalToUe(const FVector& N) { return FVector(-N.X, N.Y, N.Z).GetSafeNormal(); }

const FLinearColor Lining(0.30f, 0.30f, 0.285f), PanelGrey(0.05f, 0.055f, 0.06f), Glare(0.018f, 0.018f, 0.02f),
	FloorCol(0.035f, 0.035f, 0.04f), SeatCol(0.05f, 0.045f, 0.04f), Bezel(0.012f, 0.012f, 0.014f), Knob(0.6f, 0.6f, 0.6f);

/** One mesh section's triangles, built in model metres relative to Origin (a part's pivot). */
struct FDeck
{
	TArray<FVector> V, N;
	TArray<int32> I;
	TArray<FVector2D> UV;
	TArray<FLinearColor> C;
	FVector Origin = FVector::ZeroVector;

	void Tri(const FVector& A, const FVector& B, const FVector& Cc, const FVector& Na, const FVector& Nb, const FVector& Nc,
		const FLinearColor& Col, const FVector2D& Ua = FVector2D::ZeroVector, const FVector2D& Ub = FVector2D::ZeroVector, const FVector2D& Uc = FVector2D::ZeroVector)
	{
		const FVector Pa = ToUe(A - Origin), Pb = ToUe(B - Origin), Pc = ToUe(Cc - Origin);
		const FVector N0 = NormalToUe(Na), N1 = NormalToUe(Nb), N2 = NormalToUe(Nc);
		const int32 Base = V.Num();
		V.Append({ Pa, Pb, Pc });
		N.Append({ N0, N1, N2 });
		C.Append({ Col, Col, Col });
		UV.Append({ Ua, Ub, Uc });
		// In Unreal's left-handed frame a triangle faces the side its (B-A)x(C-A) points away from.
		if (FVector::DotProduct(FVector::CrossProduct(Pb - Pa, Pc - Pa), N0 + N1 + N2) > 0)
		{
			I.Append({ Base, Base + 2, Base + 1 });
		}
		else
		{
			I.Append({ Base, Base + 1, Base + 2 });
		}
	}

	/** A, B, C, D round a quad facing Normal; with UVs (0,0), (1,0), (1,1), (0,1) at A, B, C, D. */
	void Quad(const FVector& A, const FVector& B, const FVector& Cc, const FVector& D, const FVector& Normal, const FLinearColor& Col)
	{
		Tri(A, B, Cc, Normal, Normal, Normal, Col, FVector2D(0, 0), FVector2D(1, 0), FVector2D(1, 1));
		Tri(A, Cc, D, Normal, Normal, Normal, Col, FVector2D(0, 0), FVector2D(1, 1), FVector2D(0, 1));
	}

	void Box(const FVector& P, const FVector& Q, const FLinearColor& Col)
	{
		const FVector Lo(FMath::Min(P.X, Q.X), FMath::Min(P.Y, Q.Y), FMath::Min(P.Z, Q.Z));
		const FVector Hi(FMath::Max(P.X, Q.X), FMath::Max(P.Y, Q.Y), FMath::Max(P.Z, Q.Z));
		auto Pt = [&](int32 X, int32 Y, int32 Z) { return FVector(X ? Hi.X : Lo.X, Y ? Hi.Y : Lo.Y, Z ? Hi.Z : Lo.Z); };
		Quad(Pt(0, 0, 0), Pt(0, 1, 0), Pt(0, 1, 1), Pt(0, 0, 1), FVector(-1, 0, 0), Col);
		Quad(Pt(1, 0, 0), Pt(1, 1, 0), Pt(1, 1, 1), Pt(1, 0, 1), FVector(1, 0, 0), Col);
		Quad(Pt(0, 0, 0), Pt(1, 0, 0), Pt(1, 0, 1), Pt(0, 0, 1), FVector(0, -1, 0), Col);
		Quad(Pt(0, 1, 0), Pt(1, 1, 0), Pt(1, 1, 1), Pt(0, 1, 1), FVector(0, 1, 0), Col);
		Quad(Pt(0, 0, 0), Pt(1, 0, 0), Pt(1, 1, 0), Pt(0, 1, 0), FVector(0, 0, -1), Col);
		Quad(Pt(0, 0, 1), Pt(1, 0, 1), Pt(1, 1, 1), Pt(0, 1, 1), FVector(0, 0, 1), Col);
	}

	/**
	 * A grid of push buttons on a face (Corner, then Cols along Right and Rows along Up, Pitch metres
	 * apart): dark caps on Body and a lit legend bar on each in Lit, white, amber or green.
	 */
	void Buttons(FDeck& Lit, const FVector& Corner, const FVector& Right, const FVector& Up, const FVector& Normal, int32 Cols, int32 Rows, double Pitch, int32 Seed)
	{
		FRandomStream Rand(Seed);
		for (int32 R = 0; R < Rows; ++R)
		{
			for (int32 K = 0; K < Cols; ++K)
			{
				if (Rand.FRand() < 0.18f)
				{
					continue;
				}
				const FVector At = Corner + Right * (K + 0.5) * Pitch + Up * (R + 0.5) * Pitch + Normal * 0.004;
				const double H = Pitch * 0.34;
				Quad(At - Right * H - Up * H, At + Right * H - Up * H, At + Right * H + Up * H, At - Right * H + Up * H, Normal, Bezel);
				const float Pick = Rand.FRand();
				const FLinearColor Legend = Pick < 0.7f ? FLinearColor(0.8f, 0.8f, 0.75f) : Pick < 0.85f ? FLinearColor(0.9f, 0.55f, 0.1f) : FLinearColor(0.2f, 0.8f, 0.4f);
				const FVector L = At + Normal * 0.002;
				const double Lw = H * 0.7, Lh = H * 0.18;
				Lit.Quad(L - Right * Lw - Up * Lh, L + Right * Lw - Up * Lh, L + Right * Lw + Up * Lh, L - Right * Lw + Up * Lh, Normal, Legend);
			}
		}
	}

	void To(UProceduralMeshComponent* Mesh, int32 Section) const
	{
		Mesh->CreateMeshSection_LinearColor(Section, V, I, N, UV, C, {}, false);
	}
};
}

UCockpitComponent::UCockpitComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UCockpitComponent::Build(const FCockpitSpec& Spec)
{
	if (Shell)
	{
		return;
	}
	// The fuselage's inner surface: 8 cm in from the skin, read from the spec's table.
	auto Section = [&](double X, double& HalfW, double& Top, double& Bottom)
	{
		const TArray<FVector4>& T = Spec.Sections;
		int32 K = 0;
		while (K + 2 < T.Num() && T[K + 1].X < X)
		{
			++K;
		}
		const double F = FMath::Clamp((X - T[K].X) / FMath::Max(T[K + 1].X - T[K].X, 1e-6), 0.0, 1.0);
		HalfW = FMath::Max(FMath::Lerp(T[K].W, T[K + 1].W, F) - 0.08, 0.05);
		Top = FMath::Lerp(T[K].Y, T[K + 1].Y, F) - 0.10;
		Bottom = FMath::Lerp(T[K].Z, T[K + 1].Z, F) + 0.10;
	};
	auto Surface = [&](double X, double Th, FVector& Normal)
	{
		double W, Top, Bottom;
		Section(X, W, Top, Bottom);
		const double Mid = (Top + Bottom) / 2, H = (Top - Bottom) / 2;
		const double S = FMath::Sin(Th), C = FMath::Cos(Th);
		Normal = FVector(0, -S / W, -C / H).GetSafeNormal();   // inward
		return FVector(X, S * W, Mid + H * C);
	};
	// The windows, as directions from the pilot on that side: the windshield, then the two side
	// windows, with a post between each and one on the centreline.
	auto InWindow = [&](const FVector& P)
	{
		if (FMath::Abs(P.Y) < 0.05)
		{
			return false;
		}
		const double Side = P.Y < 0 ? -1.0 : 1.0;
		const FVector D = P - FVector(Spec.Eye.X, Side * FMath::Abs(Spec.Eye.Y), Spec.Eye.Z);
		const double Ahead = -D.X, Out = Side * D.Y;
		const double Az = FMath::RadiansToDegrees(FMath::Atan2(Out, Ahead));
		const double El = FMath::RadiansToDegrees(FMath::Atan2(D.Z, FMath::Sqrt(Ahead * Ahead + Out * Out)));
		return (Az < 27 && El > -25 && El < 18) || (Az > 33 && Az < 67 && El > -25 && El < 15) || (Az > 75 && Az < 108 && El > -20 && El < 10);
	};

	FDeck Body, Lit;
	TArray<FDeck> ScreenDecks;
	ScreenDecks.SetNum(int32(ECockpitDisplay::Count));

	// Shell, skipping everything under the floor. Each piece a window's edge crosses is clipped
	// along the edge (found by bisection), so the windows come out with clean sides.
	auto Solid = [&](double X, double T) { FVector Unused; return !InWindow(Surface(X, T, Unused)); };
	const int32 Na = 96;
	const double Dx = 0.05;
	for (double X = Spec.ShellX0; X < Spec.ShellX1 - 1e-6; X += Dx)
	{
		const double X2 = FMath::Min(X + Dx, Spec.ShellX1);
		for (int32 K = 0; K < Na; ++K)
		{
			const double T0 = 2 * PI * K / Na, T1 = 2 * PI * (K + 1) / Na;
			FVector Unused;
			if (Surface((X + X2) / 2, (T0 + T1) / 2, Unused).Z < Spec.Floor - 0.05)
			{
				continue;
			}
			const FVector2D Corner[4] = { { X, T0 }, { X2, T0 }, { X2, T1 }, { X, T1 } };
			bool bSolid[4];
			for (int32 Q = 0; Q < 4; ++Q)
			{
				bSolid[Q] = Solid(Corner[Q].X, Corner[Q].Y);
			}
			TArray<FVector2D, TInlineAllocator<8>> Poly;
			for (int32 Q = 0; Q < 4; ++Q)
			{
				const FVector2D A = Corner[Q], B = Corner[(Q + 1) % 4];
				if (bSolid[Q])
				{
					Poly.Add(A);
				}
				if (bSolid[Q] != bSolid[(Q + 1) % 4])
				{
					// Bisect for the edge of the window between A and B.
					double Lo = 0, Hi = 1;
					for (int32 It = 0; It < 12; ++It)
					{
						const double M = (Lo + Hi) / 2;
						const FVector2D P = FMath::Lerp(A, B, M);
						(Solid(P.X, P.Y) == bSolid[Q] ? Lo : Hi) = M;
					}
					Poly.Add(FMath::Lerp(A, B, (Lo + Hi) / 2));
				}
			}
			for (int32 Q = 1; Q + 1 < Poly.Num(); ++Q)
			{
				FVector Na0, Na1, Na2;
				const FVector P0 = Surface(Poly[0].X, Poly[0].Y, Na0), P1 = Surface(Poly[Q].X, Poly[Q].Y, Na1), P2 = Surface(Poly[Q + 1].X, Poly[Q + 1].Y, Na2);
				Body.Tri(P0, P1, P2, Na0, Na1, Na2, Lining);
			}
		}
	}
	// The nose end and the aft bulkhead, each closing its end of the shell.
	for (const bool bAft : { false, true })
	{
		const double X = bAft ? Spec.ShellX1 : Spec.ShellX0;
		const FVector Facing(bAft ? -1 : 1, 0, 0);
		double W, Top, Bottom;
		Section(X, W, Top, Bottom);
		const FVector Centre(X, 0, (Top + Bottom) / 2);
		for (int32 K = 0; K < Na; ++K)
		{
			FVector Unused;
			const FVector A = Surface(X, 2 * PI * K / Na, Unused), B = Surface(X, 2 * PI * (K + 1) / Na, Unused);
			Body.Tri(Centre, A, B, Facing, Facing, Facing, bAft ? Lining * 0.8f : Glare);
		}
	}
	// The flight deck door in the bulkhead.
	Body.Quad(FVector(Spec.ShellX1 - 0.01, -0.42, Spec.Floor), FVector(Spec.ShellX1 - 0.01, 0.42, Spec.Floor),
		FVector(Spec.ShellX1 - 0.01, 0.42, Spec.Floor + 1.95), FVector(Spec.ShellX1 - 0.01, -0.42, Spec.Floor + 1.95), FVector(-1, 0, 0), Lining * 0.55f);
	// Floor.
	Body.Quad(FVector(2.9, -2.4, Spec.Floor), FVector(Spec.ShellX1, -2.4, Spec.Floor), FVector(Spec.ShellX1, 2.4, Spec.Floor), FVector(2.9, 2.4, Spec.Floor),
		FVector(0, 0, 1), FloorCol);

	// Main panel, leaning back: its face runs from the bottom (near the floor) to the top under the
	// glareshield.
	const double PanelTopZ = Spec.Eye.Z - 0.28, PanelBottomZ = Spec.Floor + 0.07;
	const double PanelTopX = Spec.PanelX, PanelBottomX = Spec.PanelX + 0.08;
	const FVector PanelUp = FVector(PanelTopX - PanelBottomX, 0, PanelTopZ - PanelBottomZ).GetSafeNormal();
	const FVector PanelNormal = FVector(PanelUp.Z, 0, -PanelUp.X).GetSafeNormal();
	auto OnPanel = [&](double Y, double Z, double Out)
	{
		const double F = (Z - PanelBottomZ) / (PanelTopZ - PanelBottomZ);
		return FVector(FMath::Lerp(PanelBottomX, PanelTopX, F), Y, Z) + PanelNormal * Out;
	};
	Body.Quad(OnPanel(-1.25, PanelBottomZ, 0), OnPanel(1.25, PanelBottomZ, 0), OnPanel(1.25, PanelTopZ, 0), OnPanel(-1.25, PanelTopZ, 0), PanelNormal, PanelGrey);
	// The screens: primary flight and navigation displays for each pilot either side of the engine
	// display, and the lower display under it.
	struct FScreen { double Y, Z; ECockpitDisplay Which; };
	const double RowZ = PanelTopZ - 0.14;
	const FScreen Layout[] = { { -0.53, RowZ, ECockpitDisplay::Pfd }, { -0.265, RowZ, ECockpitDisplay::Nd }, { 0.0, RowZ, ECockpitDisplay::Eicas },
		{ 0.265, RowZ, ECockpitDisplay::Nd }, { 0.53, RowZ, ECockpitDisplay::Pfd }, { 0.0, RowZ - 0.27, ECockpitDisplay::Lower } };
	const FVector Right(0, 1, 0);
	for (const FScreen& S : Layout)
	{
		const FVector Bz = OnPanel(S.Y, S.Z, 0.003);
		const double Hb = 0.125, Hs = 0.113;
		Body.Quad(Bz - Right * Hb + PanelUp * Hb, Bz + Right * Hb + PanelUp * Hb, Bz + Right * Hb - PanelUp * Hb, Bz - Right * Hb - PanelUp * Hb, PanelNormal, Bezel);
		const FVector C = OnPanel(S.Y, S.Z, 0.006);
		ScreenDecks[int32(S.Which)].Quad(C - Right * Hs + PanelUp * Hs, C + Right * Hs + PanelUp * Hs, C + Right * Hs - PanelUp * Hs, C - Right * Hs - PanelUp * Hs,
			PanelNormal, FLinearColor::White);
	}
	// Standby instruments and switch rows round the lower display and along the panel's outer ends.
	for (const double Side : { -1.0, 1.0 })
	{
		Body.Buttons(Lit, OnPanel(Side < 0 ? -1.2 : 0.68, PanelTopZ - 0.25, 0.003), Right, PanelUp, PanelNormal, 9, 4, 0.055, Side < 0 ? 11 : 12);
		Body.Buttons(Lit, OnPanel(Side < 0 ? -0.62 : 0.14, RowZ - 0.4, 0.003), Right, PanelUp, PanelNormal, 7, 2, 0.068, Side < 0 ? 13 : 14);
	}
	// Gear lever slot, right of the lower display.
	const FVector GearAt = OnPanel(0.2, RowZ - 0.25, 0.0);
	Body.Quad(GearAt - Right * 0.02 - PanelUp * 0.08 + PanelNormal * 0.002, GearAt + Right * 0.02 - PanelUp * 0.08 + PanelNormal * 0.002,
		GearAt + Right * 0.02 + PanelUp * 0.08 + PanelNormal * 0.002, GearAt - Right * 0.02 + PanelUp * 0.08 + PanelNormal * 0.002, PanelNormal, Bezel);

	// Glareshield over the panel, with the mode control panel in the middle and the EFIS panels
	// either side.
	const double GlareZ = PanelTopZ + 0.08, LipX = PanelTopX + 0.02;
	Body.Quad(FVector(2.6, -1.6, GlareZ), FVector(LipX, -1.6, GlareZ), FVector(LipX, 1.6, GlareZ), FVector(2.6, 1.6, GlareZ), FVector(0, 0, 1), Glare);
	Body.Quad(FVector(LipX, -1.6, PanelTopZ), FVector(LipX, 1.6, PanelTopZ), FVector(LipX, 1.6, GlareZ), FVector(LipX, -1.6, GlareZ), FVector(1, 0, 0), Glare);
	Body.Quad(FVector(PanelTopX, -1.6, PanelTopZ), FVector(LipX, -1.6, PanelTopZ), FVector(LipX, 1.6, PanelTopZ), FVector(PanelTopX, 1.6, PanelTopZ), FVector(0, 0, -1), Glare);
	const double McpX = LipX + 0.05;
	Body.Box(FVector(LipX, -0.42, PanelTopZ + 0.005), FVector(McpX, 0.42, GlareZ + 0.015), PanelGrey);
	ScreenDecks[int32(ECockpitDisplay::Mcp)].Quad(FVector(McpX + 0.002, -0.40, GlareZ - 0.005), FVector(McpX + 0.002, 0.40, GlareZ - 0.005),
		FVector(McpX + 0.002, 0.40, GlareZ - 0.075), FVector(McpX + 0.002, -0.40, GlareZ - 0.075), FVector(1, 0, 0), FLinearColor::White);
	for (const double Side : { -1.0, 1.0 })
	{
		Body.Box(FVector(LipX, Side * 0.48, PanelTopZ + 0.005), FVector(McpX - 0.01, Side * 0.86, GlareZ + 0.015), PanelGrey);
		Body.Buttons(Lit, FVector(McpX - 0.01, Side < 0 ? -0.86 : 0.48, PanelTopZ + 0.01), Right, FVector(0, 0, 1), FVector(1, 0, 0), 12, 2, 0.032, Side < 0 ? 21 : 22);
	}

	// Overhead panel, sloping up towards the back.
	{
		const FVector F0(Spec.PanelX + 0.15, -0.55, Spec.Eye.Z + 0.98), F1(Spec.PanelX + 1.35, -0.55, Spec.Eye.Z + 1.28);
		const FVector Along = (F1 - F0).GetSafeNormal();
		const FVector Down = FVector::CrossProduct(Along, FVector(0, 1, 0)).GetSafeNormal() * -1.0;
		const FVector Face = Down.Z < 0 ? Down : -Down;
		Body.Quad(F0, F1, F1 + FVector(0, 1.1, 0), F0 + FVector(0, 1.1, 0), Face, PanelGrey);
		for (const double Side : { -1.0, 1.0 })
		{
			const double Y = Side * 0.55;
			Body.Quad(FVector(F0.X, Y, F0.Z), FVector(F1.X, Y, F1.Z), FVector(F1.X, Y, F1.Z + 0.6), FVector(F0.X, Y, F0.Z + 0.6), FVector(0, Side, 0), PanelGrey);
		}
		Body.Buttons(Lit, F0 + FVector(0, 0.03, 0), FVector(0, 1, 0), Along, Face, 14, 16, 0.075, 31);
	}

	// Pedestal between the seats, with the radio and switch panels on its aft part.
	const double PedTop = Spec.Floor + 0.37;
	Body.Box(FVector(Spec.PanelX + 0.1, -0.25, Spec.Floor), FVector(Spec.PanelX + 1.3, 0.25, PedTop), PanelGrey);
	Body.Buttons(Lit, FVector(Spec.PanelX + 0.85, -0.24, PedTop), FVector(0, 1, 0), FVector(1, 0, 0), FVector(0, 0, 1), 8, 6, 0.06, 41);
	for (const double Y : { -0.06, 0.06, -0.2, 0.2 })
	{
		Body.Quad(FVector(Spec.PanelX + 0.38, Y - 0.008, PedTop + 0.002), FVector(Spec.PanelX + 0.68, Y - 0.008, PedTop + 0.002),
			FVector(Spec.PanelX + 0.68, Y + 0.008, PedTop + 0.002), FVector(Spec.PanelX + 0.38, Y + 0.008, PedTop + 0.002), FVector(0, 0, 1), Bezel);
	}

	// Seats and side consoles.
	for (const double Side : { -1.0, 1.0 })
	{
		const double Y = Side * FMath::Abs(Spec.Eye.Y), Sx = Spec.Eye.X;
		Body.Box(FVector(Sx + 0.05, Y - 0.12, Spec.Floor), FVector(Sx + 0.35, Y + 0.12, Spec.Floor + 0.35), Bezel);
		Body.Box(FVector(Sx - 0.05, Y - 0.25, Spec.Floor + 0.35), FVector(Sx + 0.45, Y + 0.25, Spec.Floor + 0.46), SeatCol);
		Body.Box(FVector(Sx + 0.45, Y - 0.25, Spec.Floor + 0.46), FVector(Sx + 0.58, Y + 0.25, Spec.Floor + 1.25), SeatCol);
		for (const double Arm : { -0.28, 0.28 })
		{
			Body.Box(FVector(Sx + 0.1, Y + Arm - 0.03, Spec.Floor + 0.58), FVector(Sx + 0.45, Y + Arm + 0.03, Spec.Floor + 0.64), SeatCol);
		}
		Body.Box(FVector(Spec.PanelX + 0.15, Side * 1.0, Spec.Floor), FVector(Sx + 0.8, Side * 1.6, Spec.Floor + 0.42), PanelGrey);
		Body.Buttons(Lit, FVector(Spec.PanelX + 0.25, Side < 0 ? -1.45 : 1.02, Spec.Floor + 0.42), FVector(0, 1, 0), FVector(1, 0, 0), FVector(0, 0, 1), 6, 8, 0.07, Side < 0 ? 51 : 52);
	}

	Shell = NewObject<UProceduralMeshComponent>(this, TEXT("CockpitShell"));
	Shell->SetupAttachment(this);
	Shell->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Shell->bCastShadowAsTwoSided = true;
	Shell->RegisterComponent();
	Body.To(Shell, 0);
	Lit.To(Shell, 1);
	UMaterialInterface* SignLit = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_SignLit.M_SignLit"));
	UMaterialInterface* Display = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Display.M_Display"));
	if (SignLit)
	{
		Structure = UMaterialInstanceDynamic::Create(SignLit, this);
		Legends = UMaterialInstanceDynamic::Create(SignLit, this);
		Shell->SetMaterial(0, Structure);
		Shell->SetMaterial(1, Legends);
	}
	// A render target per kind of screen (both pilots' PFDs show the same one, as do the NDs).
	for (int32 K = 0; K < int32(ECockpitDisplay::Count); ++K)
	{
		const bool bMcp = ECockpitDisplay(K) == ECockpitDisplay::Mcp;
		UTextureRenderTarget2D* Rt = UKismetRenderingLibrary::CreateRenderTarget2D(this, bMcp ? 1280 : 1024, bMcp ? 128 : 1024, RTF_RGBA8_SRGB, FLinearColor::Black);
		Screens.Add(Rt);
		ScreenDecks[K].To(Shell, 2 + K);
		if (Display)
		{
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Display, this);
			M->SetTextureParameterValue(TEXT("Screen"), Rt);
			Shell->SetMaterial(2 + K, M);
			ScreenMaterials.Add(M);
		}
	}

	// The moving parts, each built round its pivot.
	PartPivot.SetNum(NumParts);
	Parts.SetNum(NumParts);
	TArray<FDeck> PartDecks;
	PartDecks.SetNum(NumParts);
	auto Pivot = [&](EPart P, const FVector& At) { PartPivot[P] = At; PartDecks[P].Origin = At; return &PartDecks[P]; };
	for (const double Side : { -1.0, 1.0 })
	{
		const double Y = Side * FMath::Abs(Spec.Eye.Y);
		const double ColX = Spec.PanelX + 0.3, WheelZ = Spec.Floor + 0.68;
		FDeck* Col = Pivot(Side < 0 ? YokeL : YokeR, FVector(ColX, Y, Spec.Floor));
		Col->Box(FVector(ColX - 0.035, Y - 0.035, Spec.Floor), FVector(ColX + 0.035, Y + 0.035, WheelZ), Glare);
		Col->Box(FVector(ColX - 0.07, Y - 0.07, Spec.Floor), FVector(ColX + 0.07, Y + 0.07, Spec.Floor + 0.12), Bezel);
		FDeck* Wheel = Pivot(Side < 0 ? WheelL : WheelR, FVector(ColX, Y, WheelZ));
		Wheel->Box(FVector(ColX - 0.01, Y - 0.05, WheelZ - 0.04), FVector(ColX + 0.05, Y + 0.05, WheelZ + 0.05), Glare);
		Wheel->Box(FVector(ColX + 0.01, Y - 0.17, WheelZ - 0.015), FVector(ColX + 0.04, Y + 0.17, WheelZ + 0.015), Glare);
		for (const double Horn : { -0.17, 0.17 })
		{
			Wheel->Box(FVector(ColX + 0.01, Y + Horn - 0.022, WheelZ - 0.015), FVector(ColX + 0.045, Y + Horn + 0.022, WheelZ + 0.14), SeatCol);
		}
		for (const double Foot : { -0.13, 0.13 })
		{
			const EPart P = Side < 0 ? (Foot < 0 ? PedalLL : PedalLR) : (Foot < 0 ? PedalRL : PedalRR);
			const FVector At(Spec.PanelX + 0.12, Y + Foot, Spec.Floor + 0.05);
			FDeck* Pedal = Pivot(P, At);
			Pedal->Box(At + FVector(-0.02, -0.05, 0), At + FVector(0.02, 0.05, 0.26), Bezel);
		}
	}
	const double LeverX = Spec.PanelX + 0.53;
	for (const double Y : { -0.06, 0.06 })
	{
		FDeck* L = Pivot(Y < 0 ? Throttle1 : Throttle2, FVector(LeverX, Y, PedTop));
		L->Box(FVector(LeverX - 0.01, Y - 0.012, PedTop), FVector(LeverX + 0.01, Y + 0.012, PedTop + 0.2), Knob * 0.4f);
		L->Box(FVector(LeverX - 0.02, Y - 0.045, PedTop + 0.18), FVector(LeverX + 0.02, Y + 0.045, PedTop + 0.22), Glare);
	}
	for (const double Y : { -0.2, 0.2 })
	{
		FDeck* L = Pivot(Y < 0 ? Speedbrake : Flaps, FVector(LeverX + 0.05, Y, PedTop));
		L->Box(FVector(LeverX + 0.045, Y - 0.008, PedTop), FVector(LeverX + 0.055, Y + 0.008, PedTop + 0.16), Knob * 0.4f);
		L->Box(FVector(LeverX + 0.03, Y - 0.035, PedTop + 0.15), FVector(LeverX + 0.07, Y + 0.035, PedTop + 0.19), Y < 0 ? Knob * 0.15f : Knob);
	}
	{
		FDeck* G = Pivot(Gear, GearAt);
		G->Box(GearAt + FVector(0, -0.01, -0.01), GearAt + FVector(0.1, 0.01, 0.01), Knob * 0.5f);
		G->Box(GearAt + FVector(0.08, -0.035, -0.03), GearAt + FVector(0.12, 0.035, 0.03), Knob);
	}
	for (int32 K = 0; K < NumParts; ++K)
	{
		if (PartDecks[K].V.IsEmpty())
		{
			continue;
		}
		UProceduralMeshComponent* M = NewObject<UProceduralMeshComponent>(this, *FString::Printf(TEXT("CockpitPart%d"), K));
		const bool bWheel = K == WheelL || K == WheelR;
		USceneComponent* Parent = bWheel ? static_cast<USceneComponent*>(Parts[K == WheelL ? YokeL : YokeR].Get()) : static_cast<USceneComponent*>(this);
		M->SetupAttachment(Parent);
		M->SetRelativeLocation(ToUe(PartPivot[K]) - (bWheel ? ToUe(PartPivot[K == WheelL ? YokeL : YokeR]) : FVector::ZeroVector));
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->RegisterComponent();
		PartDecks[K].To(M, 0);
		if (Structure)
		{
			M->SetMaterial(0, Structure);
		}
		Parts[K] = M;
	}
}

void UCockpitComponent::Update(const AAircraftPawn* Plane, double Night)
{
	if (!Shell || !Plane || !Plane->FDM)
	{
		return;
	}
	// Controls: yokes pitch forward and turn with the elevator and ailerons, pedals slide with the
	// rudder, levers swing on the pedestal.
	const double Elev = Plane->GetElevatorCmd(), Ail = Plane->GetAileronCmd(), Rud = Plane->GetRudderCmd();
	for (const EPart P : { YokeL, YokeR })
	{
		Parts[P]->SetRelativeRotation(FRotator(-Elev * 10.0, 0, 0));
	}
	for (const EPart P : { WheelL, WheelR })
	{
		Parts[P]->SetRelativeRotation(FRotator(0, 0, Ail * 70.0));
	}
	for (const EPart P : { PedalLL, PedalLR, PedalRL, PedalRR })
	{
		const bool bLeftFoot = P == PedalLL || P == PedalRL;
		Parts[P]->SetRelativeLocation(ToUe(PartPivot[P] + FVector((bLeftFoot ? 1 : -1) * Rud * 0.06, 0, 0)));
	}
	// Lever angles in degrees forward of upright.
	const double Thrust = Plane->AreReversersDeployed() ? -28.0 : FMath::Lerp(-25.0, 30.0, Plane->GetThrottle());
	Parts[Throttle1]->SetRelativeRotation(FRotator(-Thrust, 0, 0));
	Parts[Throttle2]->SetRelativeRotation(FRotator(-Thrust, 0, 0));
	const double Sb = Plane->FDM->Commands.SpeedBrake > 0.5 ? -30.0 : Plane->IsSpeedbrakeArmed() ? 10.0 : 20.0;
	Parts[Speedbrake]->SetRelativeRotation(FRotator(-Sb, 0, 0));
	Parts[Flaps]->SetRelativeRotation(FRotator(-FMath::Lerp(25.0, -30.0, Plane->GetFlapLeverFraction()), 0, 0));
	Parts[Gear]->SetRelativeRotation(FRotator(Plane->FDM->Commands.GearDown > 0.5 ? 25.0 : -25.0, 0, 0));

	if (Legends)
	{
		Legends->SetScalarParameterValue(TEXT("Glow"), float(0.1 + 1.2 * Night));
	}
	if (Structure)
	{
		Structure->SetScalarParameterValue(TEXT("Glow"), float(0.12 * Night));   // the dim flood lights
	}
	for (UMaterialInstanceDynamic* M : ScreenMaterials)
	{
		static double Day = [] { double B = 250.0; FParse::Value(FCommandLine::Get(), TEXT("ScreenBrightness="), B); return B; }();
		M->SetScalarParameterValue(TEXT("Brightness"), float(FMath::Lerp(Day, 0.35, FMath::Pow(Night, 0.25))));
	}
	// The screens: the PFD every frame, the others in turn.
	const APlayerController* Pc = Cast<APlayerController>(Plane->GetController());
	AFlightSimHUD* Hud = Pc ? Cast<AFlightSimHUD>(Pc->GetHUD()) : nullptr;
	if (!Hud)
	{
		return;
	}
	NextScreen = NextScreen % (int32(ECockpitDisplay::Count) - 1) + 1;
	for (const int32 K : { int32(ECockpitDisplay::Pfd), NextScreen })
	{
		UCanvas* Canvas = nullptr;
		FVector2D Size;
		FDrawToRenderTargetContext Context;
		UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(this, Screens[K], Canvas, Size, Context);
		Hud->DrawDisplay(ECockpitDisplay(K), Canvas, Size);
		UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(this, Context);
	}
}
