#include "Cockpit.h"
#include "Components/LightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/TextRenderComponent.h"

#include "AircraftPawn.h"
#include "FlightSimHUD.h"
#include "JSBSimMovementComponent.h"
#include "Engine/Canvas.h"
#include "Engine/TextureRenderTarget2D.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "CockpitLayouts.h"
#include "AircraftSystems.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"

namespace
{
	/** The systems switch a control works, by its name, or -1. NAV is also a display select key; only the exterior lights panel's is the light switch. */
	int32 SwitchOf(const FCockpitControlTag& T)
	{
		if (T.Name == TEXT("NAV") && !T.Panel.Contains(TEXT("EXTERIOR")))
		{
			return -1;
		}
		return FAircraftSystems::Find(T.Name);
	}

	/** A systems knob's pointer angle (degrees, anticlockwise from twelve o'clock) at a position. */
	double KnobDeg(int32 Switch, int32 Pos)
	{
		if (Switch == FAircraftSystems::StartL || Switch == FAircraftSystems::StartR)
		{
			return Pos ? -50.0 : 0.0;   // NORM up, START a turn to the right
		}
		const int32 N = FAircraftSystems::Positions(Switch).Num();
		return 45.0 * ((N - 1) / 2.0 - Pos);
	}
}

FCockpitSpec FCockpitSpec::B777()
{
	// From the exterior model's fuselage table (Aircraft/B777_300ER/build.py): x, crown, keel, half width.
	// That table matches the side view in Boeing's airport planning manual (D6-58329-2 Rev G, 2.3.2)
	// to about 0.1 m.
	const double Table[][4] = { { 0.0, 5.21, 5.21, 0.0 }, { 0.2, 5.74, 4.71, 0.47 }, { 0.5, 5.97, 4.45, 0.70 }, { 1.0, 6.23, 4.15, 0.96 }, { 1.5, 6.74, 3.95, 1.22 }, { 2.0, 7.03, 3.76, 1.45 }, { 2.5, 7.32, 3.63, 1.61 }, { 3.0, 7.55, 3.49, 1.82 }, { 3.5, 7.74, 3.34, 1.99 }, { 4.0, 7.90, 3.21, 2.15 }, { 5.0, 8.18, 3.01, 2.42 }, { 6.0, 8.40, 2.82, 2.66 }, { 7.0, 8.54, 2.73, 2.84 } };
	// The same manual (4.4) puts the pilot's eye 3.63 m ahead of the nose gear (5.91 m aft of the tip
	// here) and 0.53 m off the centreline. Its eye height of 5.5 m would sit 0.6 m under the flight
	// deck windows of its own side view, so the height stays where those windows work.
	// The eye stands where the exterior model's flight deck windows (Aircraft/B777_300ER/skin.py)
	// give the manual's vision: 6.45 m puts the windshield's foot about 15 degrees under the eye and
	// its top 20 above, and the side window's sill 28 down at the side, against the manual's 21, 20
	// and 27. At 6.2 m the same glass ran from 4 degrees down to 35 up, which is why the windows
	// used to be drawn here as their own directions from the eye instead of the real panes.
	FCockpitSpec S = FromTable(FVector(2.28, -0.53, 6.45), 5.32, 1.53, 1.05, 4.4, Table, UE_ARRAY_COUNT(Table));
	S.Layout = ECockpitLayout::B777;
	// Its vision angles: 21 degrees down through the windscreen, and the side windows out to 125
	// degrees from straight ahead, 27 down at the side. The windscreen's outer corner and the first
	// side window stop 8 and 10 degrees down, where the glareshield and the panel's side meet them.
	// The windscreen's top sits 20 degrees up and its outer edge leans in 11 degrees towards the top,
	// as on the exterior model, whose panes are 0.62 m tall about a metre ahead of the eye. It used to
	// open 32 degrees up as a plain rectangle, half as tall again as the panes seen from outside.
	// The No. 2 (sliding) window's top falls a little aft; the No. 3 window is smaller and tapers, its
	// top falling and its sill rising towards the aft post, as in photos from the seat.
	S.Windows = { FVector4(-180, 20, -21, 20), FVector4(20, 29, -8, 20), FVector4(32, 67, -11, 20), FVector4(75, 118, -15, 14) };
	S.WindowSlope = { FVector2D(0, 0), FVector2D(0, 0), FVector2D(-0.14, 0.03), FVector2D(-0.2, 0.16) };
	S.WindshieldLean = 11.0;
	// The panes, from where the exterior paints them (skin.py, "Flight deck windows"): the front
	// panes laid out as seen from ahead (|y|, z), a 14 cm centre post, the foot at 6.12 m, the top
	// falling 3 cm per metre outboard and the outer edge leaning in from 0.98 to 0.68 m; the No. 2
	// side window behind a 10 cm post and the smaller No. 3 window laid out in side view (x, z).
	// Each pane's corners are found on the skin, and the pane is the flat glass through them, as on
	// the aircraft: its outline carried in along the glass's normal is the opening, so every edge is
	// a straight line from any seat. Taken as drawn on the curved skin, the edges bowed.
	struct FPane { FVector O = FVector::ZeroVector, U, V, N; TArray<FVector2D> Poly; };
	auto Skin = [&](double X, double& W, double& Zt, double& Zm)
	{
		int32 K = 0;
		const int32 Rows = UE_ARRAY_COUNT(Table);
		while (K + 2 < Rows && Table[K + 1][0] < X)
		{
			++K;
		}
		const double F = FMath::Clamp((X - Table[K][0]) / (Table[K + 1][0] - Table[K][0]), 0.0, 1.0);
		Zt = FMath::Lerp(Table[K][1], Table[K + 1][1], F);
		const double Zb = FMath::Lerp(Table[K][2], Table[K + 1][2], F);
		W = FMath::Lerp(Table[K][3], Table[K + 1][3], F);
		Zm = (Zt + Zb) / 2;
	};
	// The skin's point at |y| and height z on the nose's upper surface (its x found by bisection),
	// and its point at station x and height z on the side.
	auto AtYZ = [&](double Y, double Z)
	{
		double Lo = 0.05, Hi = 4.0;
		for (int32 It = 0; It < 40; ++It)
		{
			const double M = (Lo + Hi) / 2;
			double W, Zt, Zm;
			Skin(M, W, Zt, Zm);
			const double T = FMath::Min(Y / FMath::Max(W, 1e-3), 1.0);
			(Zm + (Zt - Zm) * FMath::Sqrt(1 - T * T) < Z ? Lo : Hi) = M;
		}
		return FVector((Lo + Hi) / 2, -Y, Z);
	};
	auto AtXZ = [&](double X, double Z)
	{
		double W, Zt, Zm;
		Skin(X, W, Zt, Zm);
		const double T = FMath::Clamp((Z - Zm) / (Zt - Zm), -1.0, 1.0);
		return FVector(X, -W * FMath::Sqrt(1 - T * T), Z);
	};
	// The side window's forward edge, the post's aft side: where |y| is the windshield's edge plus
	// the post at that height, along the skin at that height.
	auto PostAft = [&](double Z)
	{
		const double Y = 0.98 - 0.30 * FMath::Clamp((Z - 6.12) / 0.62, 0.0, 1.0) + 0.10;
		return AtYZ(Y, Z);
	};
	auto MakePane = [](TArrayView<const FVector> C)
	{
		FPane P;
		for (const FVector& Q : C)
		{
			P.O += Q / C.Num();
		}
		// The glass's normal from its diagonals, turned outward (away from the centreline and up).
		P.N = FVector::CrossProduct(C[2] - C[0], C[3] - C[1]).GetSafeNormal();
		if (FVector::DotProduct(P.N, FVector(0, P.O.Y, P.O.Z - 5.2)) < 0)
		{
			P.N = -P.N;
		}
		P.U = (C[1] - C[0] - P.N * FVector::DotProduct(C[1] - C[0], P.N)).GetSafeNormal();
		P.V = FVector::CrossProduct(P.N, P.U);
		for (const FVector& Q : C)
		{
			P.Poly.Add(FVector2D(FVector::DotProduct(Q - P.O, P.U), FVector::DotProduct(Q - P.O, P.V)));
		}
		return P;
	};
	TArray<FPane> Panes;
	{
		const FVector Front[] = { AtYZ(0.07, 6.12), AtYZ(0.98, 6.12), AtYZ(0.68, 6.74 - 0.03 * 0.68), AtYZ(0.07, 6.74 - 0.03 * 0.07) };
		const FVector No2[] = { PostAft(6.13), AtXZ(2.46, 6.15), AtXZ(2.46, 6.76), PostAft(6.80) };
		const FVector No3[] = { AtXZ(2.55, 6.15), AtXZ(3.05, 6.17), AtXZ(2.98, 6.66), AtXZ(2.55, 6.75) };
		Panes = { MakePane(Front), MakePane(No2), MakePane(No3) };
		// The wiper: pivoted outside the glass near the pane's lower outboard corner, parked along
		// its foot pointing inboard, and long enough to reach most of the way across.
		const FPane& F = Panes[0];
		const FVector Foot = (Front[0] - Front[1]).GetSafeNormal();
		S.WiperPark = (Foot - F.N * FVector::DotProduct(Foot, F.N)).GetSafeNormal();
		S.WiperAxis = F.N;
		S.WiperPivot = Front[1] + S.WiperPark * 0.06 + F.V * 0.035 + F.N * 0.03;
		S.WiperLength = 0.78;
	}
	S.WindowSdf = [Panes](const FVector& At)
	{
		auto Poly = [](const FVector2D& Q, TArrayView<const FVector2D> Pts)
		{
			// Signed distance to a simple polygon, as livery.polygon.
			double D = TNumericLimits<double>::Max(), Sgn = 1.0;
			for (int32 I = 0; I < Pts.Num(); ++I)
			{
				const FVector2D A = Pts[I], B = Pts[(I + 1) % Pts.Num()], E = B - A, Wv = Q - A;
				const double T = FMath::Clamp(FVector2D::DotProduct(Wv, E) / E.SizeSquared(), 0.0, 1.0);
				D = FMath::Min(D, (Wv - E * T).Size());
				const bool C1 = Q.Y >= A.Y, C2 = Q.Y < B.Y, C3 = E.X * Wv.Y > E.Y * Wv.X;
				if ((C1 && C2 && C3) || (!C1 && !C2 && !C3))
				{
					Sgn = -Sgn;
				}
			}
			return Sgn * D;
		};
		// Both sides from the captain's panes.
		const FVector P(At.X, -FMath::Abs(At.Y), At.Z);
		double Best = TNumericLimits<double>::Max();
		for (const FPane& Pn : Panes)
		{
			const FVector D = P - Pn.O;
			// Only the lining and skin near the glass, not the far side of the deck.
			if (FMath::Abs(FVector::DotProduct(D, Pn.N)) > 0.3)
			{
				continue;
			}
			Best = FMath::Min(Best, Poly(FVector2D(FVector::DotProduct(D, Pn.U), FVector::DotProduct(D, Pn.V)), Pn.Poly));
		}
		// The centre post keeps its 11 cm on the lining from foot to top. The panes lean outward, so
		// their inner edges carried in along the glass's normal would meet in a point at the foot.
		return FMath::Max(Best, 0.055 - FMath::Abs(At.Y));
	};
	return S;
}

FCockpitSpec FCockpitSpec::FromTable(const FVector& Eye, double Floor, double PanelX, double PanelHalfW, double ShellX1, const double (*Table)[4], int32 Rows)
{
	FCockpitSpec S;
	S.Eye = Eye;
	S.Floor = Floor;
	S.PanelX = PanelX;
	S.PanelHalfW = PanelHalfW;
	S.ShellX1 = ShellX1;
	for (int32 R = 0; R < Rows; ++R)
	{
		S.Sections.Add(FVector4(Table[R][0], Table[R][1], Table[R][2], Table[R][3]));
	}
	return S;
}

using namespace CockpitDeck;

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
	bSidesticks = Spec.bSidesticks;
	bLight = Spec.bLight;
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
	// Grow (degrees) widens every window, for the dark frame round each pane.
	auto InWindow = [&](const FVector& P, double Grow = 0.0)
	{
		// The centre post narrows smoothly as the window grows, so the frame round it has a
		// continuous edge for its reveal to follow.
		if (Spec.bCentrePost && FMath::Abs(P.Y) < 0.05 - 0.025 * FMath::Clamp(Grow / 2.6, 0.0, 1.0))
		{
			return false;
		}
		const double Side = P.Y < 0 ? -1.0 : 1.0;
		const FVector D = P - FVector(Spec.Eye.X, Side * FMath::Abs(Spec.Eye.Y), Spec.Eye.Z);
		const double Ahead = -D.X, Out = Side * D.Y;
		const double Az = FMath::RadiansToDegrees(FMath::Atan2(Out, Ahead));
		const double El = FMath::RadiansToDegrees(FMath::Atan2(D.Z, FMath::Sqrt(Ahead * Ahead + Out * Out)));
		for (int32 Wi = 0; Wi < Spec.Windows.Num(); ++Wi)
		{
			const FVector4& W = Spec.Windows[Wi];
			// The windshield's outer edge is the second window's, leaning in above its foot.
			double Outer = W.Y;
			if (Wi < 2 && Spec.Windows.Num() > 1 && Spec.WindshieldLean > 0.0)
			{
				const FVector4& W1 = Spec.Windows[1];
				Outer = FMath::Min(W.Y, W1.Y - Spec.WindshieldLean * FMath::Clamp((El - W1.Z) / FMath::Max(W1.W - W1.Z, 1.0), 0.0, 1.0));
			}
			const FVector2D Slope = Spec.WindowSlope.IsValidIndex(Wi) ? Spec.WindowSlope[Wi] : FVector2D::ZeroVector;
			const double Into = FMath::Max(Az - W.X, 0.0);
			if (Az > W.X - Grow && Az < Outer + Grow && El > W.Z + Slope.Y * Into - Grow && El < W.W + Slope.X * Into + Grow)
			{
				return true;
			}
		}
		return false;
	};

	// With the exterior's outlines (the 777) a window is the flat pane's outline carried in to the
	// lining along the glass's normal, so the openings match the glass seen from outside and keep
	// its straight edges from any seat; Grow and the frame's width are then metres in the glass's
	// plane. The others keep their windows as
	// directions from the eye, in degrees.
	const bool bOutlines = bool(Spec.WindowSdf);
	auto InWin = [&](double X, double T, double Grow)
	{
		FVector Unused;
		if (bOutlines)
		{
			return Spec.WindowSdf(Surface(X, T, Unused)) < Grow;
		}
		return InWindow(Surface(X, T, Unused), Grow);
	};

	// The 777's lining is the warm beige of its panels' surroundings; the others keep a light grey.
	const FLinearColor Wall = Spec.Layout == ECockpitLayout::B777 ? FLinearColor(0.33f, 0.24f, 0.15f) : Lining;
	FDeck Body, Lit;
	Body.bBoxUV = true;
	TArray<FDeck> ScreenDecks;
	ScreenDecks.SetNum(int32(ECockpitDisplay::Count));

	// Shell, skipping everything under the floor. Each piece a window's edge crosses is clipped
	// along the edge (found by bisection), so the windows come out with clean sides.
	// The frame is the band between each window and the same window grown by FrameW. It is
	// recessed: its surface sinks outward towards the skin as it nears the pane, Reveal deep at the
	// glass, with the lining rolling over its outer edge, so each window sits in a deep frame as on
	// the real deck instead of a flat dark band painted on the lining.
	const double FrameW = bOutlines ? 0.055 : 2.6;
	// -CockpitReveal=M sets the frames' depth, for tuning.
	static const double Reveal = [] { double V = 0.065; FParse::Value(FCommandLine::Get(), TEXT("CockpitReveal="), V); return V; }();
	// The lining rolls over the frame's outer part into the reveal; the rest is the dark frame.
	// On the 777 the beige lining runs almost to the glass, with only a dark rubber seal round each
	// pane, as photos of its deck show. Each part is clipped along its own edge so the line between
	// them is clean.
	const double SealW = FrameW * (bOutlines ? 0.2 : 0.8);
	auto Wallish = [&](double X, double T) { return !InWin(X, T, FrameW); };
	auto Lipish = [&](double X, double T) { return InWin(X, T, FrameW) && !InWin(X, T, SealW); };
	auto Frameish = [&](double X, double T) { return InWin(X, T, SealW) && !InWin(X, T, 0.0); };
	// How far across the frame a point is: 0 at its outer edge, 1 at the glass.
	auto FrameFrac = [&](double X, double T)
	{
		if (bOutlines)
		{
			FVector Unused;
			return 1.0 - FMath::Clamp(Spec.WindowSdf(Surface(X, T, Unused)) / FrameW, 0.0, 1.0);
		}
		FVector Unused;
		const FVector P = Surface(X, T, Unused);
		double Lo = 0, Hi = FrameW;
		for (int32 It = 0; It < 10; ++It)
		{
			const double M = (Lo + Hi) / 2;
			(InWindow(P, M) ? Hi : Lo) = M;
		}
		return 1.0 - (Lo + Hi) / 2 / FrameW;
	};
	auto RevealDepth = [&](double F) { return Reveal * FMath::SmoothStep(0.12, 0.7, F); };
	// A point of the recessed frame, from the lining's (X, angle), and its normal into the cabin
	// from the recessed surface's own slope, so the reveal shades smoothly round its curve.
	auto Recessed = [&](double X, double T)
	{
		FVector Nq;
		const FVector P = Surface(X, T, Nq);
		return P - Nq * RevealDepth(FrameFrac(X, T));
	};
	auto RecessedNormal = [&](double X, double T, const FVector& Inward)
	{
		// The facing comes from the lining's own (X, angle) orientation, which the recessed surface
		// keeps. Turning each normal towards the lining's inward normal instead flipped the steep
		// reveal walls, nearly edge-on to it, at random, and every other triangle was culled.
		const double Hx = 0.002, Ht = 2 * PI / 288 / 10;
		FVector Unused;
		// The steps are millimetres, so each is made unit length before the cross product: theirs
		// is far below GetSafeNormal's tolerance otherwise, which returned zero normals.
		auto Cross = [](const FVector& A, const FVector& B) { return FVector::CrossProduct(A.GetSafeNormal(), B.GetSafeNormal()); };
		const FVector Ns = Cross(Surface(X + Hx, T, Unused) - Surface(X - Hx, T, Unused), Surface(X, T + Ht, Unused) - Surface(X, T - Ht, Unused));
		const double Sign = FVector::DotProduct(Ns, Inward) < 0 ? -1.0 : 1.0;
		return (Cross(Recessed(X + Hx, T) - Recessed(X - Hx, T), Recessed(X, T + Ht) - Recessed(X, T - Ht)) * Sign).GetSafeNormal();
	};
	const FLinearColor FrameCol = Spec.Layout == ECockpitLayout::B777 ? FLinearColor(0.035f, 0.03f, 0.027f) : Lining * 0.35f;
	const int32 Na = 288;     // about 4 cm round and 2.5 cm along
	const double Dx = 0.025;
	auto Clip = [&](const FVector2D (&Corner)[4], const TFunctionRef<bool(double, double)> Keep, const FLinearColor& Col, bool bReveal, ECockpitMat Class = ECockpitMat::Lining)
	{
		bool bIn[4];
		for (int32 Q = 0; Q < 4; ++Q)
		{
			bIn[Q] = Keep(Corner[Q].X, Corner[Q].Y);
		}
		TArray<FVector2D, TInlineAllocator<8>> Poly;
		for (int32 Q = 0; Q < 4; ++Q)
		{
			const FVector2D A = Corner[Q], B = Corner[(Q + 1) % 4];
			if (bIn[Q])
			{
				Poly.Add(A);
			}
			if (bIn[Q] != bIn[(Q + 1) % 4])
			{
				// Bisect for the edge between A and B.
				double Lo = 0, Hi = 1;
				for (int32 It = 0; It < 12; ++It)
				{
					const double M = (Lo + Hi) / 2;
					const FVector2D P = FMath::Lerp(A, B, M);
					(Keep(P.X, P.Y) == bIn[Q] ? Lo : Hi) = M;
				}
				Poly.Add(FMath::Lerp(A, B, (Lo + Hi) / 2));
			}
		}
		if (Poly.Num() < 3)
		{
			return;
		}
		TArray<FVector, TInlineAllocator<8>> Pts, Nrm;
		for (const FVector2D& Q : Poly)
		{
			FVector Nq;
			FVector P = Surface(Q.X, Q.Y, Nq);
			if (bReveal)
			{
				P = Recessed(Q.X, Q.Y);
				Nq = RecessedNormal(Q.X, Q.Y, Nq);
			}
			Pts.Add(P);
			Nrm.Add(Nq);
		}
		const FMatScope M(Body, Class);
		for (int32 Q = 1; Q + 1 < Pts.Num(); ++Q)
		{
			Body.Tri(Pts[0], Pts[Q], Pts[Q + 1], Nrm[0], Nrm[Q], Nrm[Q + 1], Col);
		}
	};
	{
		const FMatScope M(Body, ECockpitMat::Lining);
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
				const bool bAllWall = Wallish(X, T0) && Wallish(X2, T0) && Wallish(X2, T1) && Wallish(X, T1)
					&& Wallish((X + X2) / 2, (T0 + T1) / 2);
				if (bAllWall)
				{
					const FVector2D Corner[4] = { { X, T0 }, { X2, T0 }, { X2, T1 }, { X, T1 } };
					Clip(Corner, Wallish, Wall, false);
					continue;
				}
				// Near a window: in finer pieces (6 mm by 4 mm), so the reveal's curve is smooth.
				static const int32 Sub = [] { int32 V = 14; FParse::Value(FCommandLine::Get(), TEXT("CockpitRevealSub="), V); return FMath::Clamp(V, 1, 16); }();
				for (int32 Si = 0; Si < Sub; ++Si)
				{
					for (int32 Sj = 0; Sj < Sub; ++Sj)
					{
						const double Xa = FMath::Lerp(X, X2, double(Si) / Sub), Xb = FMath::Lerp(X, X2, double(Si + 1) / Sub);
						const double Ta = FMath::Lerp(T0, T1, double(Sj) / Sub), Tb = FMath::Lerp(T0, T1, double(Sj + 1) / Sub);
						const FVector2D Corner[4] = { { Xa, Ta }, { Xb, Ta }, { Xb, Tb }, { Xa, Tb } };
						Clip(Corner, Wallish, Wall, false);
						Clip(Corner, Lipish, Wall, true);
						Clip(Corner, Frameish, FrameCol, true, ECockpitMat::Paint);
					}
				}
			}
		}
	}
	// The aft bulkhead. The nose end stays open: from the seat it shows through the windshield, where
	// the pilot should see the ground over the nose instead.
	{
		const FMatScope M(Body, ECockpitMat::Lining);
		const double X = Spec.ShellX1;
		const FVector Facing(-1, 0, 0);
		double W, Top, Bottom;
		Section(X, W, Top, Bottom);
		const FVector Centre(X, 0, (Top + Bottom) / 2);
		for (int32 K = 0; K < Na; ++K)
		{
			FVector Unused;
			const FVector A = Surface(X, 2 * PI * K / Na, Unused), B = Surface(X, 2 * PI * (K + 1) / Na, Unused);
			Body.Tri(Centre, A, B, Facing, Facing, Facing, Wall * 0.8f);
		}
	}
	// Floor.
	{
		const FMatScope M(Body, ECockpitMat::Carpet);
		Body.Quad(FVector(Spec.PanelX - 0.6, -2.4, Spec.Floor), FVector(Spec.ShellX1, -2.4, Spec.Floor), FVector(Spec.ShellX1, 2.4, Spec.Floor), FVector(Spec.PanelX - 0.6, 2.4, Spec.Floor),
			FVector(0, 0, 1), FloorCol);
	}
	// The moving parts, each built round its pivot.
	PartPivot.SetNum(NumParts);
	Parts.SetNum(NumParts);
	TArray<FDeck> PartDecks;
	PartDecks.SetNum(NumParts);
	auto Pivot = [&](EPart P, const FVector& At) { PartPivot[P] = At; PartDecks[P].Origin = At; PartDecks[P].bBoxUV = true; return &PartDecks[P]; };
	TArray<FCockpitLabel> LabelList;
	FCockpitKit Kit { Spec, Body, Lit, ScreenDecks, [&](int32 P, const FVector& At) { return Pivot(EPart(P), At); }, Section, &LabelList };
	Kit.Controls = &Controls;
	// The windshield wipers, on the decks whose spec places them: a hub, the arm and the blade a
	// little further out from the glass, built parked.
	if (Spec.WiperLength > 0)
	{
		for (int32 W = 0; W < 2; ++W)
		{
			const FVector Mirror(1, W == 0 ? 1 : -1, 1);
			const FVector Pv = Spec.WiperPivot * Mirror, Pk = Spec.WiperPark * Mirror, Ax = Spec.WiperAxis * Mirror;
			FDeck* D = Pivot(W == 0 ? WiperL : WiperR, Pv);
			const FLinearColor Arm(0.03f, 0.03f, 0.032f), Rubber(0.012f, 0.012f, 0.012f);
			D->Rod(Pv - Ax * 0.01, Pv + Ax * 0.02, 0.018, Arm);
			D->Rod(Pv + Ax * 0.012, Pv + Pk * Spec.WiperLength * 0.92 + Ax * 0.012, 0.0065, Arm);
			D->Rod(Pv + Pk * Spec.WiperLength * 0.12 + Ax * 0.004, Pv + Pk * Spec.WiperLength + Ax * 0.004, 0.0045, Rubber);
			// Which way about the normal turns the parked arm up the glass, in Unreal's frame.
			WiperAxisUe[W] = NormalToUe(Ax);
			const FVector Up = NormalToUe(FVector(0, 0, 1)), Park = NormalToUe(Pk);
			WiperSign[W] = FVector::DotProduct(FQuat(WiperAxisUe[W], 0.3).RotateVector(Park), Up) > FVector::DotProduct(Park, Up) ? 1.0 : -1.0;
			// The rain drops sit on the glass under the blade, flattened discs a few millimetres across.
			WiperParkUe[W] = Park;
			WiperLengthM = Spec.WiperLength;
			UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
			UMaterialInterface* Water = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_RainDrop.M_RainDrop"));
			if (Sphere && Water)
			{
				UInstancedStaticMeshComponent* Ism = NewObject<UInstancedStaticMeshComponent>(this, *FString::Printf(TEXT("RainDrops%d"), W));
				Ism->SetupAttachment(this);
				Ism->SetRelativeLocation(ToUe(Pv - Ax * 0.026));
				Ism->SetStaticMesh(Sphere);
				Ism->SetMaterial(0, Water);
				Ism->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Ism->SetCastShadow(false);
				Ism->RegisterComponent();
				RainDrops[W] = Ism;
			}
		}
	}
	switch (Spec.Layout)
	{
	case ECockpitLayout::B777: BuildB777Deck(Kit); break;
	case ECockpitLayout::B737: BuildBoeingDeck(Kit, false); break;
	case ECockpitLayout::A320: BuildAirbusDeck(Kit); break;
	case ECockpitLayout::C172G1000: BuildG1000Deck(Kit); break;
	}

	// -DumpCockpitControls writes the tagged controls to Saved/CockpitControls.csv.
	if (FParse::Param(FCommandLine::Get(), TEXT("DumpCockpitControls")))
	{
		const TCHAR* Kinds[] = { TEXT("button"), TEXT("knob"), TEXT("toggle"), TEXT("guarded"), TEXT("lever"), TEXT("fire handle"), TEXT("keyboard") };
		FString Csv = TEXT("panel,name,kind,x,y,z,does\n");
		for (const FCockpitControlTag& T : Controls)
		{
			Csv += FString::Printf(TEXT("\"%s\",\"%s\",%s,%.3f,%.3f,%.3f,\"%s\"\n"), *T.Panel, *T.Name, Kinds[int32(T.Kind)], T.At.X, T.At.Y, T.At.Z, *T.Does);
		}
		FFileHelper::SaveStringToFile(Csv, *(FPaths::ProjectSavedDir() / TEXT("CockpitControls.csv")));
	}
	UE_LOG(LogTemp, Log, TEXT("Cockpit: %d interactive controls tagged"), Controls.Num());

	Shell = NewObject<UProceduralMeshComponent>(this, TEXT("CockpitShell"));
	Shell->SetupAttachment(this);
	Shell->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Shell->bCastShadowAsTwoSided = true;
	Shell->RegisterComponent();
	Fill = NewObject<UPointLightComponent>(this, TEXT("CockpitFill"));
	Fill->SetupAttachment(this);
	Fill->SetRelativeLocation(ToUe(FVector(Spec.Eye.X + 0.35, 0, Spec.Eye.Z - 0.35)));
	Fill->SetIntensityUnits(ELightUnits::Candelas);
	Fill->SetAttenuationRadius(250.f);
	Fill->SetSourceRadius(40.f);
	Fill->SetCastShadows(false);
	Fill->SetLightColor(FLinearColor(1.0f, 0.9f, 0.78f));
	Fill->RegisterComponent();
	Body.To(Shell, 0);
	Lit.To(Shell, 1);
	UMaterialInterface* SignLit = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_SignLit.M_SignLit"));
	UMaterialInterface* Display = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Display.M_Display"));
	// The structure's grained surfaces (Game/Scripts/make_cockpit_material.py), or the plain
	// vertex colour if that material is missing.
	UMaterialInterface* Pbr = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Cockpit/M_CockpitPBR.M_CockpitPBR"));
	if (SignLit)
	{
		Structure = UMaterialInstanceDynamic::Create(Pbr ? Pbr : SignLit, this);
		Legends = UMaterialInstanceDynamic::Create(SignLit, this);
		Shell->SetMaterial(0, Structure);
		Shell->SetMaterial(1, Legends);
	}
	// The panel lettering, lit from inside at night like the legends.
	UMaterialInterface* TextMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_SignText.M_SignText"));
	if (TextMat && !LabelList.IsEmpty())
	{
		LabelMaterial = UMaterialInstanceDynamic::Create(TextMat, this);
	}
	for (const FCockpitLabel& L : LabelList)
	{
		UTextRenderComponent* T = NewObject<UTextRenderComponent>(this);
		T->SetupAttachment(Shell);
		T->SetRelativeLocationAndRotation(ToUe(L.At), FRotationMatrix::MakeFromXZ(NormalToUe(L.Normal), NormalToUe(L.Up)).Rotator());
		T->SetHorizontalAlignment(EHTA_Center);
		T->SetVerticalAlignment(EVRTA_TextCenter);
		T->SetWorldSize(float(L.Height * 100.0));
		T->SetTextRenderColor(L.Colour);
		if (LabelMaterial)
		{
			T->SetTextMaterial(LabelMaterial);
		}
		T->SetText(FText::FromString(L.Text));
		T->SetCastShadow(false);
		T->RegisterComponent();
	}

	BuildGeneric();
	BuildLights(Spec);
	BuildSwitchParts();

	// A render target per kind of screen (both pilots' PFDs show the same one, as do the NDs).
	for (int32 K = 0; K < int32(ECockpitDisplay::Count); ++K)
	{
		const bool bMcp = ECockpitDisplay(K) == ECockpitDisplay::Mcp;
		// The G1000's screens are 4:3.
		const bool bG1000 = Spec.bLight && (ECockpitDisplay(K) == ECockpitDisplay::Pfd || ECockpitDisplay(K) == ECockpitDisplay::Nd);
		const bool bStandby = ECockpitDisplay(K) == ECockpitDisplay::Standby;
		UTextureRenderTarget2D* Rt = UKismetRenderingLibrary::CreateRenderTarget2D(this, bMcp ? 1280 : bStandby ? 512 : 1024, bMcp ? 128 : bStandby ? 512 : bG1000 ? 768 : 1024, RTF_RGBA8_SRGB, FLinearColor::Black);
		Screens.Add(Rt);
		ScreenUsed.Add(!ScreenDecks[K].V.IsEmpty());
		ScreenDecks[K].To(Shell, 2 + K);
		if (Display)
		{
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Display, this);
			M->SetTextureParameterValue(TEXT("Screen"), Rt);
			Shell->SetMaterial(2 + K, M);
			ScreenMaterials.Add(M);
		}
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
	// The flight deck takes light on channel 1 only: the sun (on channels 0 and 1) and its own lamps
	// reach it, but the aircraft's landing, taxi and turnoff lights and the airport's don't shine
	// through the panels from outside.
	TArray<USceneComponent*> All;
	GetChildrenComponents(true, All);
	for (USceneComponent* C : All)
	{
		if (UPrimitiveComponent* P = Cast<UPrimitiveComponent>(C))
		{
			P->SetLightingChannels(false, true, false);
		}
		else if (ULightComponent* L = Cast<ULightComponent>(C))
		{
			L->SetLightingChannels(false, true, false);
		}
	}
}

// -CockpitLamps=N scales the flight deck lights, for tuning.
static const double LampScale = [] { double V = 0.4; FParse::Value(FCommandLine::Get(), TEXT("CockpitLamps="), V); return V; }();
// -CockpitFill=N sets the daylight fill in candelas, for tuning.
static const double FillCandela = [] { double V = 20000.0; FParse::Value(FCommandLine::Get(), TEXT("CockpitFill="), V); return V; }();

void UCockpitComponent::Update(const AAircraftPawn* Plane, double Night)
{
	if (!Shell || !Plane || !Plane->FDM)
	{
		return;
	}
	// Controls: yokes pitch forward and turn with the elevator and ailerons, pedals slide with the
	// rudder, levers swing on the pedestal.
	const double Elev = Plane->GetElevatorCmd(), Ail = Plane->GetAileronCmd(), Rud = Plane->GetRudderCmd();
	auto Turn = [&](EPart P, const FRotator& R) { if (Parts[P]) { Parts[P]->SetRelativeRotation(R); } };
	auto Move = [&](EPart P, const FVector& By) { if (Parts[P]) { Parts[P]->SetRelativeLocation(ToUe(PartPivot[P] + By)); } };
	for (const EPart P : { YokeL, YokeR })
	{
		if (bLight)
		{
			Move(P, FVector(Elev * 0.07, 0, 0));   // pull back to raise the nose
		}
		else
		{
			Turn(P, FRotator(-Elev * (bSidesticks ? 16.0 : 10.0), 0, 0));
		}
	}
	for (const EPart P : { WheelL, WheelR })
	{
		Turn(P, FRotator(0, 0, Ail * (bSidesticks ? 18.0 : 70.0)));
	}
	for (const EPart P : { PedalLL, PedalLR, PedalRL, PedalRR })
	{
		const bool bLeftFoot = P == PedalLL || P == PedalRL;
		Move(P, FVector((bLeftFoot ? 1 : -1) * Rud * 0.06, 0, 0));
	}
	if (bLight)
	{
		Move(Throttle1, FVector(-0.07 * Plane->GetThrottle(), 0, 0));
		Turn(Flaps, FRotator(-FMath::Lerp(0.0, 35.0, Plane->GetFlapLeverFraction()), 0, 0));
	}
	else
	{
		// Lever angles in degrees forward of upright.
		const double Thrust = Plane->AreReversersDeployed() ? -28.0 : FMath::Lerp(-25.0, 30.0, Plane->GetThrottle());
		Turn(Throttle1, FRotator(-Thrust, 0, 0));
		Turn(Throttle2, FRotator(-Thrust, 0, 0));
		const double Sb = Plane->FDM->Commands.SpeedBrake > 0.5 ? -30.0 : Plane->IsSpeedbrakeArmed() ? 10.0 : 20.0;
		Turn(Speedbrake, FRotator(-Sb, 0, 0));
		Turn(Flaps, FRotator(-FMath::Lerp(25.0, -30.0, Plane->GetFlapLeverFraction()), 0, 0));
		Turn(Gear, FRotator(Plane->FDM->Commands.GearDown > 0.5 ? 25.0 : -25.0, 0, 0));
	}

	// The wipers: LOW about 50 sweeps a minute, HIGH 70, INT one every 7 s. Turned OFF, a wiper
	// finishes its sweep and parks.
	double BladeDeg[2] = { -100.0, -100.0 };
	if (Parts[WiperL] && Systems)
	{
		const double Dt = FMath::Min(double(Plane->GetWorld()->GetDeltaSeconds()), 0.1);
		for (int32 W = 0; W < 2; ++W)
		{
			const FString Speed = GetPositionName(W == 0 ? TEXT("WIPER L") : TEXT("WIPER R"));
			const double Hz = Speed == TEXT("HIGH") ? 70.0 / 60.0 : Speed == TEXT("LOW") || Speed == TEXT("INT") ? 50.0 / 60.0 : 0.0;
			double& Ph = WiperPhase[W];
			if (Ph > 0 || (Hz > 0 && (WiperWait[W] -= Dt) <= 0 && Systems->bAc))
			{
				Ph += Dt * (Hz > 0 ? Hz : 50.0 / 60.0);
				if (Ph >= 1.0)
				{
					Ph = 0;
					WiperWait[W] = Speed == TEXT("INT") ? 7.0 : 0.0;
				}
			}
			const double Deg = 82.0 * (0.5 - 0.5 * FMath::Cos(UE_TWO_PI * Ph));
			Parts[W == 0 ? WiperL : WiperR]->SetRelativeRotation(FQuat(WiperAxisUe[W], WiperSign[W] * FMath::DegreesToRadians(Deg)));
			BladeDeg[W] = Ph > 0 ? Deg : -100.0;
		}
		UpdateRain(Plane, Dt, BladeDeg);
	}
	if (Fill)
	{
		// Daylight's stand-in on the flight deck, so it fades as the daylight does: the exposure
		// floor opens 13 EV from day to night, so the fill halves with each of those (fading in a
		// straight line instead, it was still half on at dusk while the exposure had opened some
		// 6 EV, and the whole deck burned out white).
		Fill->SetIntensity(float(FillCandela * FMath::Pow(2.0, -13.0 * Night) * (1.0 - Night)));
	}
	// The light knobs start where a crew would leave them: off by day, the backlighting and a
	// little flood at night. From then on only the knobs change them.
	if (!bLightsSet)
	{
		bLightsSet = true;
		const bool bDark = Night > 0.3;
		LightLevel[int32(ECockpitLight::MasterBright)] = bDark ? 0.8f : 0.0f;
		LightLevel[int32(ECockpitLight::GlareFlood)] = bDark ? 0.4f : 0.0f;
		LightLevel[int32(ECockpitLight::AisleFlood)] = bDark ? 0.4f : 0.0f;
		LightLevel[int32(ECockpitLight::Displays)] = 0.6f;
		// -CockpitLightsAll=N (0 to 5) sets every light knob, for screenshots.
		int32 All = -1;
		if (FParse::Value(FCommandLine::Get(), TEXT("CockpitLightsAll="), All))
		{
			for (int32 K = 0; K < int32(ECockpitLight::Storm); ++K)
			{
				LightLevel[K] = FMath::Clamp(All, 0, 5) / 5.f;
			}
		}
	}
	const bool bStorm = LightLevel[int32(ECockpitLight::Storm)] > 0.5f;
	// The flight deck lights run off the battery bus, the panel backlighting and screens off AC.
	const double Dc = !Systems || Systems->bDc ? 1.0 : 0.0, Ac = !Systems || Systems->bAc ? 1.0 : 0.0;
	auto Level = [&](ECockpitLight L) { return Dc * (bStorm ? 1.0 : double(LightLevel[int32(L)])); };
	for (int32 K = 0; K < Lamps.Num(); ++K)
	{
		// A dimmer's curve: each click is a bigger step in light, so the low settings stay dim even
		// after the eye (the night exposure) adjusts.
		Lamps[K]->SetIntensity(float(LampCandela[K] * LampScale * FMath::Pow(Level(ECockpitLight(LampLight[K])), 2.5)));
	}
	for (int32 K = 0; K < Levers.Num(); ++K)
	{
		// Up (towards the face's top) when on, down when off, 25 degrees each way.
		const FCockpitControlTag& T = Controls[LeverControl[K]];
		const FVector Right = FVector::CrossProduct(T.Up, T.Normal);
		const bool bOn = LeverOn(T, LeverControl[K]);
		Levers[K]->SetRelativeRotation(FQuat(NormalToUe(Right), FMath::DegreesToRadians(bOn ? 25.0 : -25.0)));
	}
	for (int32 K = 0; K < Pointers.Num(); ++K)
	{
		// OFF at seven o'clock, turning clockwise to BRIGHT at five o'clock.
		const FCockpitControlTag& T = Controls[PointerControl[K]];
		const double Deg = PointerDeg(T, PointerControl[K]);
		Pointers[K]->SetRelativeRotation(FQuat(NormalToUe(T.Normal), FMath::DegreesToRadians(Deg)));
	}
	if (Legends)
	{
		// The backlighting glows with MASTER BRIGHT, but by day sunlight drowns most of it.
		const double Back = Ac * Level(ECockpitLight::MasterBright) * FMath::Lerp(0.3, 1.0, Night);
		Legends->SetScalarParameterValue(TEXT("Glow"), float(0.1 * (1.0 - Night) + 0.01 + 1.2 * Back));
		if (LabelMaterial)
		{
			LabelMaterial->SetScalarParameterValue(TEXT("Glow"), float(0.15 * (1.0 - Night) + 0.02 + 0.8 * Back));
		}
	}
	if (Structure)
	{
		Structure->SetScalarParameterValue(TEXT("Glow"), float(0.04 * Night * Level(ECockpitLight::GlareFlood)));   // the flood's spill
	}
	for (int32 K = 0; K < ScreenMaterials.Num(); ++K)
	{
		// By day: the cockpit's exposure floor sits high in sunlight, so the screens need this much to
		// read as lit LCDs rather than dim glass.
		static double Day = [] { double B = 600.0; FParse::Value(FCommandLine::Get(), TEXT("ScreenBrightness="), B); return B; }();
		// The standby display runs off the battery, the rest off AC.
		const double Power = K == int32(ECockpitDisplay::Standby) ? Dc : Ac;
		// The DISPLAY BRIGHT knob: its middle step (3 of 5) is the screens' usual brightness, and each
		// step doubles or halves it, from an eighth at OFF to four times at full.
		const double DisplayKnob = FMath::Pow(2.0, (LightLevel[int32(ECockpitLight::Displays)] - 0.6) * 5.0);
		// Day to night in steps of exposure (a log scale), as the camera's exposure moves: a straight
		// blend left them some 20 times too bright at dusk, burning out white. The power holds them
		// up while sunset still lights the flight deck.
		const double Usual = FMath::Exp(FMath::Lerp(FMath::Loge(Day), FMath::Loge(0.35), FMath::Pow(Night, 1.5)));
		ScreenMaterials[K]->SetScalarParameterValue(TEXT("Brightness"), float(Power * DisplayKnob * Usual));
	}
	UpdateSwitchParts(Dc);
	if (Dc == 0.0)
	{
		return;   // dark screens: nothing to draw
	}
	// The screens: the PFD every frame, the others in turn.
	static const bool bNoScreens = FParse::Param(FCommandLine::Get(), TEXT("CockpitNoScreens"));   // for profiling
	if (bNoScreens)
	{
		return;
	}
	const APlayerController* Pc = Cast<APlayerController>(Plane->GetController());
	AFlightSimHUD* Hud = Pc ? Cast<AFlightSimHUD>(Pc->GetHUD()) : nullptr;
	if (!Hud)
	{
		return;
	}
	// Each redraw of a screen costs several milliseconds of render time whatever is on it, so they
	// go at a display's own rate rather than the frame rate: the PFD at 30 Hz and the others in
	// turn, 25 a second between them (5 Hz each on the 777). At 100 fps that was 200 redraws a
	// second and halved the frame rate on the flight deck.
	const double Now = FPlatformTime::Seconds();
	const bool bPfdDue = Now - LastPfdDraw >= 1.0 / 30.0;
	const bool bOtherDue = Now - LastOtherDraw >= 1.0 / 25.0;
	TArray<int32, TInlineAllocator<2>> Draw;
	// On the battery alone only the standby display has power.
	if (Ac == 0.0)
	{
		if (bOtherDue)
		{
			Draw.Add(int32(ECockpitDisplay::Standby));
			LastOtherDraw = Now;
		}
	}
	else if (bLight)
	{
		// The G1000's two screens together, at the PFD's rate.
		if (bPfdDue)
		{
			Draw = { int32(ECockpitDisplay::Pfd), int32(ECockpitDisplay::Nd) };
			LastPfdDraw = Now;
		}
	}
	else
	{
		if (bPfdDue)
		{
			Draw.Add(int32(ECockpitDisplay::Pfd));
			LastPfdDraw = Now;
		}
		if (bOtherDue)
		{
			// Round the other screens, past any this deck doesn't have (only the 777 has NdR).
			for (int32 Tries = 0; Tries < int32(ECockpitDisplay::Count); ++Tries)
			{
				NextScreen = NextScreen % (int32(ECockpitDisplay::Count) - 1) + 1;
				if (ShowsScreen(NextScreen))
				{
					break;
				}
			}
			Draw.Add(NextScreen);
			LastOtherDraw = Now;
		}
	}
	for (const int32 K : Draw)
	{
		static const int32 Skip = [] { int32 V = -1; FParse::Value(FCommandLine::Get(), TEXT("CockpitSkipScreen="), V); return V; }();   // for profiling
		if (K == Skip || Skip == 99)   // 99 skips every screen
		{
			continue;
		}
		UCanvas* Canvas = nullptr;
		FVector2D Size;
		FDrawToRenderTargetContext Context;
		const double T0 = FPlatformTime::Seconds();
		UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(this, Screens[K], Canvas, Size, Context);
		Hud->DrawDisplay(ECockpitDisplay(K), Canvas, Size);
		UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(this, Context);
		// -CockpitScreenTimes logs each screen's slowest draw every few seconds, for profiling.
		static const bool bTimes = FParse::Param(FCommandLine::Get(), TEXT("CockpitScreenTimes"));
		if (bTimes)
		{
			static double Worst[int32(ECockpitDisplay::Count)] = {}, LastLog = 0;
			Worst[K] = FMath::Max(Worst[K], FPlatformTime::Seconds() - T0);
			if (FPlatformTime::Seconds() - LastLog > 5.0)
			{
				LastLog = FPlatformTime::Seconds();
				FString Line;
				for (int32 D = 0; D < int32(ECockpitDisplay::Count); ++D)
				{
					Line += FString::Printf(TEXT(" %d:%.1fms"), D, Worst[D] * 1000.0);
					Worst[D] = 0;
				}
				UE_LOG(LogTemp, Log, TEXT("Screen times:%s"), *Line);
			}
		}
	}
}

void UCockpitComponent::BuildLights(const FCockpitSpec& Spec)
{
	// The light controls, found by name among the tagged controls.
	struct FName2 { const TCHAR* Name; ECockpitLight Light; };
	const FName2 Names[] = { { TEXT("DOME"), ECockpitLight::Dome }, { TEXT("MASTER BRIGHT"), ECockpitLight::MasterBright },
		{ TEXT("GLARESHIELD FLOOD"), ECockpitLight::GlareFlood }, { TEXT("AISLE FLOOD"), ECockpitLight::AisleFlood },
		{ TEXT("MAP"), ECockpitLight::Map }, { TEXT("CHART"), ECockpitLight::Chart }, { TEXT("STORM"), ECockpitLight::Storm },
		{ TEXT("DISPLAY BRIGHT"), ECockpitLight::Displays } };
	bool bAny = false;
	for (FCockpitControlTag& T : Controls)
	{
		for (const FName2& N : Names)
		{
			if (T.Name == N.Name && T.Panel.Contains(TEXT("LIGHTS")))
			{
				T.Light = int32(N.Light);
				bAny = true;
			}
		}
	}
	// A lever for each light switch: a bar standing off the face, its own mesh pivoting at the face
	// so it can flip up (on) and down (off).
	for (int32 K = 0; K < Controls.Num(); ++K)
	{
		const FCockpitControlTag& T = Controls[K];
		if ((T.Light < 0 && SwitchOf(T) < 0 && GenericOf[K] < 0) || T.Kind != ECockpitControl::Toggle || T.Normal.IsZero())
		{
			continue;
		}
		const FVector Right = FVector::CrossProduct(T.Up, T.Normal), Base = T.At - T.Normal * 0.01 + T.Normal * 0.003;
		const double H = 0.017, W = 0.0016;
		FDeck D;
		D.Origin = Base;
		D.Mat = ECockpitMat::Metal;
		const FLinearColor Col = Knob * 0.7f;
		const FVector C0 = Base, C1 = Base + T.Normal * H;
		for (int32 Side = 0; Side < 4; ++Side)
		{
			const FVector A = Side % 2 ? Right : T.Up, Sgn = A * (Side < 2 ? W : -W), Other = (Side % 2 ? T.Up : Right) * W;
			D.Quad(C0 + Sgn - Other, C0 + Sgn + Other, C1 + Sgn + Other, C1 + Sgn - Other, Sgn.GetSafeNormal(), Col);
		}
		D.Quad(C1 - Right * W - T.Up * W, C1 + Right * W - T.Up * W, C1 + Right * W + T.Up * W, C1 - Right * W + T.Up * W, T.Normal, Col * 1.3f);
		UProceduralMeshComponent* M = NewObject<UProceduralMeshComponent>(this);
		M->SetupAttachment(this);
		M->SetRelativeLocation(ToUe(Base));
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->SetCastShadow(false);
		M->RegisterComponent();
		D.To(M, 0);
		if (Structure)
		{
			M->SetMaterial(0, Structure);
		}
		Levers.Add(M);
		LeverControl.Add(K);
	}
	// A pointer for each light knob: a white bar on the cap, its own mesh so it can turn.
	for (int32 K = 0; K < Controls.Num(); ++K)
	{
		const FCockpitControlTag& T = Controls[K];
		if ((T.Light < 0 && SwitchOf(T) < 0 && GenericOf[K] < 0) || T.Kind != ECockpitControl::Knob || T.Normal.IsZero())
		{
			continue;
		}
		const double R = T.Radius / 1.5;   // the cap's radius (tags are 1.5 caps wide)
		const FVector Right = FVector::CrossProduct(T.Up, T.Normal);
		const FVector Base = T.At - T.Normal * 0.01;   // the face, under the tag's point
		const double Z0 = R * 1.2 + 0.0004, W = R * 0.14;
		FDeck D;
		D.Origin = T.At;
		const FVector P0 = Base + T.Normal * Z0 + T.Up * R * 0.1, P1 = Base + T.Normal * Z0 + T.Up * R * 0.95;
		D.Quad(P0 - Right * W, P0 + Right * W, P1 + Right * W, P1 - Right * W, T.Normal, FLinearColor(0.85f, 0.85f, 0.8f));
		UProceduralMeshComponent* M = NewObject<UProceduralMeshComponent>(this);
		M->SetupAttachment(this);
		M->SetRelativeLocation(ToUe(T.At));
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->SetCastShadow(false);
		M->RegisterComponent();
		D.To(M, 0);
		if (Legends)
		{
			M->SetMaterial(0, Legends);
		}
		Pointers.Add(M);
		PointerControl.Add(K);
	}
	if (!bAny)
	{
		return;
	}
	// The lamps, in model metres from the captain's eye: the dome in the ceiling, the floods under
	// the glareshield's lip and over the aisle stand, a map light over each pilot's lap and a chart
	// light by each side window.
	const FVector Eye = Spec.Eye;
	const double C = FMath::Abs(Eye.Y);
	auto Add = [&](ULocalLightComponent* L, ECockpitLight Which, const FVector& At, double Candela, double RadiusM, const FLinearColor& Col)
	{
		L->SetupAttachment(this);
		L->SetRelativeLocation(ToUe(Eye + At));
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetIntensity(0.f);
		L->SetAttenuationRadius(float(RadiusM * 100.0));
		L->SetLightColor(Col);
		L->SetCastShadows(false);
		L->RegisterComponent();
		Lamps.Add(L);
		LampLight.Add(uint8(Which));
		LampCandela.Add(Candela);
	};
	auto Spot = [&](ECockpitLight Which, const FVector& At, const FVector& Aim, double Cone, double Candela, double RadiusM)
	{
		USpotLightComponent* L = NewObject<USpotLightComponent>(this);
		L->SetRelativeRotation(FRotationMatrix::MakeFromX(NormalToUe(Aim)).Rotator());
		L->SetOuterConeAngle(float(Cone));
		L->SetInnerConeAngle(float(Cone * 0.6));
		Add(L, Which, At, Candela, RadiusM, FLinearColor(1.0f, 0.88f, 0.7f));
	};
	UPointLightComponent* Dome = NewObject<UPointLightComponent>(this);
	Dome->SetSourceRadius(15.f);
	Add(Dome, ECockpitLight::Dome, FVector(-0.35, C, 0.5), 25.0, 3.0, FLinearColor(1.0f, 0.95f, 0.85f));
	for (const double S : { -1.0, 1.0 })
	{
		// Under the glareshield, shining down on the main panel. On the 777 the hood's underside runs
		// from 0.60 to 0.87 m ahead at 0.28 m down, and the mode control panel stands on its lip, so
		// the lamps go 1.5 cm under it and 6 cm in (where they were, inside the panel, its face burned
		// out white at night).
		const FVector FloodAt = Spec.Layout == ECockpitLayout::B777 ? FVector(0.66, C + S * 0.35, -0.295) : FVector(0.58, C + S * 0.35, -0.27);
		Spot(ECockpitLight::GlareFlood, FloodAt, FVector(0.35, 0, -1), 55.0, 6.0, 1.0);
		Spot(ECockpitLight::Map, FVector(-0.05, C + S * C, 0.4), FVector(0.45, 0, -1), 22.0, 12.0, 1.6);
		UPointLightComponent* Chart = NewObject<UPointLightComponent>(this);
		Add(Chart, ECockpitLight::Chart, FVector(0.1, C + S * (C + 0.62), 0.05), 3.0, 0.8, FLinearColor(1.0f, 0.9f, 0.75f));
	}
	Spot(ECockpitLight::AisleFlood, FVector(0.15, C, 0.42), FVector(0.25, 0, -1), 40.0, 10.0, 1.8);
}

void UCockpitComponent::BuildSwitchParts()
{
	UMaterialInterface* SignLit = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_SignLit.M_SignLit"));
	if (SignLit)
	{
		AnnunMaterial = UMaterialInstanceDynamic::Create(SignLit, this);
		AnnunMaterial->SetScalarParameterValue(TEXT("Glow"), 2.0f);
	}
	auto NewMesh = [&](const FDeck& D, const FVector& At, UMaterialInterface* Mat)
	{
		UProceduralMeshComponent* M = NewObject<UProceduralMeshComponent>(this);
		M->SetupAttachment(this);
		M->SetRelativeLocation(ToUe(At));
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->SetCastShadow(false);
		M->RegisterComponent();
		D.To(M, 0);
		if (Mat)
		{
			M->SetMaterial(0, Mat);
		}
		return M;
	};
	const FLinearColor White(0.95f, 0.95f, 0.9f), Amber(1.0f, 0.6f, 0.1f);
	for (int32 K = 0; K < Controls.Num(); ++K)
	{
		const FCockpitControlTag& T = Controls[K];
		const int32 Sw = SwitchOf(T);
		if (Sw < 0)
		{
			continue;
		}
		// The fuel control switches: a handle that sits up at RUN and down at CUTOFF.
		if (T.Name.StartsWith(TEXT("FUEL CONTROL")))
		{
			FDeck D;
			D.Origin = T.At;
			D.Box(T.At + FVector(-0.012, -0.008, -0.007), T.At + FVector(0.012, 0.008, 0.007), FLinearColor(0.06f, 0.06f, 0.065f));
			D.Box(T.At + FVector(-0.0125, -0.0085, 0.001), T.At + FVector(0.0125, 0.0085, 0.003), FLinearColor(0.5f, 0.5f, 0.48f));   // a pale band to see it by
			Handles.Add(NewMesh(D, T.At, Structure));
			HandleControl.Add(K);
			continue;
		}
		// A circuit breaker: the cap and, behind it, the white collar that a pulled one shows.
		if (T.Name.StartsWith(TEXT("CB ")))
		{
			const FVector N = T.Normal, U = T.Up, R = FVector::CrossProduct(U, N);
			FDeck D;
			D.Origin = T.At;
			auto Prism = [&](double H, double Out0, double Out1, const FLinearColor& Col)
			{
				const FVector C0 = T.At + N * Out0, C1 = T.At + N * Out1;
				const FVector Cr[4] = { -R * H - U * H, R * H - U * H, R * H + U * H, -R * H + U * H };
				for (int32 Q = 0; Q < 4; ++Q)
				{
					const FVector& A = Cr[Q];
					const FVector& B = Cr[(Q + 1) % 4];
					D.Quad(C0 + A, C0 + B, C1 + B, C1 + A, ((A + B) / 2).GetSafeNormal(), Col);
				}
				D.Quad(C1 + Cr[0], C1 + Cr[1], C1 + Cr[2], C1 + Cr[3], N, Col);
			};
			Prism(0.0042, -0.009, 0.0005, FLinearColor(0.9f, 0.9f, 0.86f));   // the collar, inside the panel while the breaker is in
			Prism(0.0036, 0.0005, 0.011, FLinearColor(0.02f, 0.02f, 0.022f));
			Breakers.Add(NewMesh(D, T.At, Structure));
			BreakerControl.Add(K);
			continue;
		}
		// A push button's legend: the lower bar of its cap, lit with a word when the switch needs
		// noticing (OFF, fuel pump PRESS, bus tie ISLN), and ground power's AVAIL above its ON.
		if (T.Kind != ECockpitControl::Button || T.Normal.IsZero() || Sw == FAircraftSystems::XfeedFwd || Sw == FAircraftSystems::XfeedAft)
		{
			continue;
		}
		const bool bPump = Sw >= FAircraftSystems::FwdPumpL && Sw <= FAircraftSystems::CtrPumpR;
		const bool bTie = Sw == FAircraftSystems::BusTieL || Sw == FAircraftSystems::BusTieR;
		const bool bExt = Sw == FAircraftSystems::ExtPwrPri || Sw == FAircraftSystems::ExtPwrSec;
		const bool bFaults = (Sw >= FAircraftSystems::EngPumpL && Sw <= FAircraftSystems::ElecPumpC2) || Sw == FAircraftSystems::PackL || Sw == FAircraftSystems::PackR;
		const double S = T.Radius / 0.3;   // the panel cell's size (see SubPanel)
		const FVector Right = FVector::CrossProduct(T.Up, T.Normal);
		auto Legend = [&](double V, const TCHAR* Word, const FLinearColor& Col, uint8 Mode)
		{
			const FVector C = T.At - T.Normal * 0.0023 + T.Up * V * S;
			const double W = S * 0.19, H = S * 0.05;
			FDeck D;
			D.Origin = C;
			D.Quad(C - Right * W - T.Up * H, C + Right * W - T.Up * H, C + Right * W + T.Up * H, C - Right * W + T.Up * H, T.Normal, Col);
			UProceduralMeshComponent* M = NewMesh(D, C, AnnunMaterial);
			UTextRenderComponent* Text = NewObject<UTextRenderComponent>(this);
			Text->SetupAttachment(M);
			Text->SetRelativeLocationAndRotation(ToUe(T.Normal * 0.0003), FRotationMatrix::MakeFromXZ(NormalToUe(T.Normal), NormalToUe(T.Up)).Rotator());
			Text->SetHorizontalAlignment(EHTA_Center);
			Text->SetVerticalAlignment(EVRTA_TextCenter);
			Text->SetWorldSize(float(H * 1.5 * 100.0));
			Text->SetTextRenderColor(FColor(20, 18, 15));
			Text->SetText(FText::FromString(Word));
			Text->SetCastShadow(false);
			Text->RegisterComponent();
			M->SetVisibility(false, true);
			Annuns.Add(M);
			AnnunControl.Add(K);
			AnnunMode.Add(Mode);
		};
		if (bExt)
		{
			Legend(0.1, TEXT("AVAIL"), White, 3);
			Legend(-0.12, TEXT("ON"), White, 2);
		}
		else
		{
			Legend(-0.12, bPump ? TEXT("PRESS") : bTie ? TEXT("ISLN") : TEXT("OFF"), bPump || bTie ? Amber : White, 1);
			if (bFaults)
			{
				Legend(0.1, TEXT("FAULT"), Amber, 4);   // on, but the pump or pack isn't delivering
			}
		}
	}
}

void UCockpitComponent::UpdateSwitchParts(double Dc)
{
	for (int32 K = 0; K < Handles.Num(); ++K)
	{
		const int32 Sw = SwitchOf(Controls[HandleControl[K]]);
		const bool bRun = !Systems || Systems->On(Sw);
		Handles[K]->SetRelativeLocation(ToUe(Controls[HandleControl[K]].At + FVector(0, 0, bRun ? -0.004 : -0.024)));
	}
	for (int32 K = 0; K < Breakers.Num(); ++K)
	{
		const FCockpitControlTag& T = Controls[BreakerControl[K]];
		const bool bIn = !Systems || Systems->On(SwitchOf(T));
		Breakers[K]->SetRelativeLocation(ToUe(T.At + T.Normal * (bIn ? 0.0 : 0.0085)));
	}
	for (int32 K = 0; K < Annuns.Num(); ++K)
	{
		const int32 Sw = SwitchOf(Controls[AnnunControl[K]]);
		bool bLit = false;
		if (Systems && Dc > 0.0)
		{
			switch (AnnunMode[K])
			{
			case 1: bLit = !Systems->On(Sw); break;                               // OFF, PRESS or ISLN
			case 2: bLit = Systems->On(Sw) && Systems->bExtAvailable; break;     // ground power ON
			case 3: bLit = !Systems->On(Sw) && Systems->bExtAvailable; break;    // ground power AVAIL
			case 4: bLit = Systems->Fault(Sw); break;                            // pump or pack FAULT
			default: break;
			}
		}
		if (Annuns[K]->IsVisible() != bLit)
		{
			Annuns[K]->SetVisibility(bLit, true);
		}
	}
}

int32 UCockpitComponent::ControlAt(const FVector& Origin, const FVector& Dir) const
{
	// Into this component's space (UE centimetres), where the tags sit at ToUe of their model metres.
	const FTransform& Xf = GetComponentTransform();
	const FVector O = Xf.InverseTransformPosition(Origin), D = Xf.InverseTransformVectorNoScale(Dir).GetSafeNormal();
	int32 Best = INDEX_NONE;
	double BestT = 1e9, BestMiss = 1e9;
	for (int32 K = 0; K < Controls.Num(); ++K)
	{
		const FVector P = ToUe(Controls[K].At);
		const double T = FVector::DotProduct(P - O, D);
		// Ignore controls behind the eye and anything farther than an arm's reach and a half.
		if (T < 5.0 || T > 250.0)
		{
			continue;
		}
		const double Miss = FVector::Dist(O + D * T, P), R = FMath::Max(Controls[K].Radius * 100.0, 2.5);   // at least a fingertip, so small knobs are easy to hit
		// The nearest along the ray wins, unless two are about as far (packed breakers, a row of
		// buttons): then the one the ray passes closest to its middle.
		if (Miss < R && (T < BestT - 3.0 || (T < BestT + 3.0 && Miss / R < BestMiss)))
		{
			Best = K;
			BestT = T;
			BestMiss = Miss / R;
		}
	}
	return Best;
}

int32 UCockpitComponent::SystemSwitch(int32 Index) const
{
	if (!Systems || !Controls.IsValidIndex(Index))
	{
		return -1;
	}
	return SwitchOf(Controls[Index]);
}

bool UCockpitComponent::WorkControl(int32 Index, int32 Steps)
{
	if (const int32 Sw = SystemSwitch(Index); Sw >= 0 && Steps != 0)
	{
		Systems->Step(Sw, Steps);
		return true;
	}
	if (!Controls.IsValidIndex(Index) || Steps == 0)
	{
		return false;
	}
	if (OnWork && OnWork(Controls[Index], Steps))
	{
		return true;
	}
	if (Controls[Index].Light < 0)
	{
		const int32 G = GenericOf.IsValidIndex(Index) ? GenericOf[Index] : -1;
		if (G < 0)
		{
			return false;
		}
		const int32 N = GenericNames[G].Num();
		// Two positions flip whichever way it is clicked; more step along and stop at the ends.
		GenericPos[G] = N == 2 ? 1 - GenericPos[G] : FMath::Clamp(GenericPos[G] + Steps, 0, N - 1);
		return true;
	}
	float& L = LightLevel[Controls[Index].Light];
	if (Controls[Index].Light == int32(ECockpitLight::Storm))
	{
		L = L > 0.5f ? 0.f : 1.f;   // a switch: every click flips it
	}
	else
	{
		L = FMath::Clamp(FMath::RoundToFloat(L * 5.f + Steps) / 5.f, 0.f, 1.f);
	}
	return true;
}

FString UCockpitComponent::DescribeControl(int32 Index) const
{
	if (!Controls.IsValidIndex(Index))
	{
		return FString();
	}
	const FCockpitControlTag& T = Controls[Index];
	FString Head = T.Name;
	const FString Own = OnDescribe ? OnDescribe(T) : FString();
	if (!Own.IsEmpty())
	{
		Head += TEXT("  ") + Own;
	}
	else if (const int32 Sw = SystemSwitch(Index); Sw >= 0)
	{
		Head += FString(TEXT("  ")) + FAircraftSystems::Positions(Sw)[Systems->Get(Sw)];
	}
	else if (T.Light == int32(ECockpitLight::Storm))
	{
		Head += LightLevel[T.Light] > 0.5f ? TEXT("  ON") : TEXT("  OFF");
	}
	else if (T.Light >= 0)
	{
		const int32 Step = FMath::RoundToInt(LightLevel[T.Light] * 5.f);
		Head += Step == 0 ? FString(TEXT("  OFF")) : Step == 5 ? FString(TEXT("  BRIGHT")) : FString::Printf(TEXT("  %d/5"), Step);
	}
	else if (GenericOf.IsValidIndex(Index) && GenericOf[Index] >= 0)
	{
		Head += TEXT("  ") + GenericNames[GenericOf[Index]][GenericPos[GenericOf[Index]]];
	}
	else
	{
		Head += TEXT("  (not wired yet)");
	}
	return Head + TEXT("\n") + T.Does;
}

void UCockpitComponent::BuildGeneric()
{
	GenericOf.Init(-1, Controls.Num());
	// Switches a crew leaves on (or the list's other end) rather than at the first position.
	static const TCHAR* const LeftOn[] = { TEXT("WDO HEAT"), TEXT("RECIRC"), TEXT("TRIM AIR"), TEXT("BACKUP GEN"), TEXT("CABIN UTILITY"), TEXT("IFE PASS SEATS"),
		TEXT("THRUST ASYM COMP"), TEXT("P6 BREAKERS"), TEXT("ISLN"), TEXT("F/D"), TEXT("HEADSET JACKS") };
	for (int32 K = 0; K < Controls.Num(); ++K)
	{
		const FCockpitControlTag& T = Controls[K];
		if (T.Light >= 0 || SwitchOf(T) >= 0 || T.Kind == ECockpitControl::Keyboard)
		{
			continue;
		}
		TArray<FString> Names;
		if (T.Kind == ECockpitControl::FireHandle)
		{
			Names = { TEXT("IN"), TEXT("PULLED"), TEXT("DISCH") };
		}
		else
		{
			// "what it does, A, B or C": the positions, when every one is a short capital word.
			FString Head, List;
			if (T.Does.Split(TEXT(", "), &Head, &List))
			{
				List.ReplaceInline(TEXT(" or "), TEXT(", "));
				TArray<FString> Words;
				List.ParseIntoArray(Words, TEXT(","));
				bool bAll = Words.Num() >= 2;
				for (FString& P : Words)
				{
					P.TrimStartAndEndInline();
					bAll &= !P.IsEmpty() && P.Len() <= 10 && P.Equals(P.ToUpper(), ESearchCase::CaseSensitive) && !P.Contains(TEXT(";"));
				}
				if (bAll)
				{
					Names = Words;
				}
			}
			if (Names.IsEmpty())
			{
				Names = { TEXT("OFF"), TEXT("ON") };
			}
		}
		int32 Start = 0;
		for (const TCHAR* Pref : { TEXT("AUTO"), TEXT("NORM"), TEXT("ARMED") })
		{
			Start = Names.IndexOfByKey(FString(Pref)) >= 0 ? Names.IndexOfByKey(FString(Pref)) : Start;
		}
		if (Start == 0 && Names.Num() == 2 && Names[1] == TEXT("ON"))
		{
			for (const TCHAR* On : LeftOn)
			{
				Start = T.Name.StartsWith(On) ? 1 : Start;
			}
		}
		if (T.Name == TEXT("F/D"))
		{
			Start = 0;   // its list is ON or OFF
		}
		// Knobs that rest in the middle of their range, and the EFIS and audio panels as a crew sets them.
		static const TPair<const TCHAR*, const TCHAR*> Rest[] = {
			{ TEXT("MODE"), TEXT("MAP") }, { TEXT("VOR/ADF L"), TEXT("OFF") }, { TEXT("VOR/ADF R"), TEXT("OFF") }, { TEXT("STA"), TEXT("ON") }, { TEXT("ARPT"), TEXT("ON") },
			{ TEXT("WXR TILT"), TEXT("0") }, { TEXT("WXR GAIN"), TEXT("CAL") }, { TEXT("XPDR MODE"), TEXT("TA/RA") }, { TEXT("OUTFLOW MAN"), TEXT("HOLD") },
			{ TEXT("VOL VHF L"), TEXT("MED") }, { TEXT("VOL VHF C"), TEXT("LOW") }, { TEXT("VOL VHF R"), TEXT("LOW") }, { TEXT("VOL INT"), TEXT("MED") },
			{ TEXT("MIC VHF L"), TEXT("ON") } };
		for (const TPair<const TCHAR*, const TCHAR*>& R : Rest)
		{
			if (T.Name == R.Key && Names.IndexOfByKey(FString(R.Value)) >= 0)
			{
				Start = Names.IndexOfByKey(FString(R.Value));
			}
		}
		GenericOf[K] = GenericNames.Add(Names);
		GenericPos.Add(Start);
	}
}

int32 UCockpitComponent::GetPosition(const FString& Name) const
{
	const int32 K = Controls.IndexOfByPredicate([&](const FCockpitControlTag& T) { return T.Name == Name; });
	return GenericOf.IsValidIndex(K) && GenericOf[K] >= 0 ? GenericPos[GenericOf[K]] : -1;
}

FString UCockpitComponent::GetPositionName(const FString& Name) const
{
	const int32 K = Controls.IndexOfByPredicate([&](const FCockpitControlTag& T) { return T.Name == Name; });
	return GenericOf.IsValidIndex(K) && GenericOf[K] >= 0 ? GenericNames[GenericOf[K]][GenericPos[GenericOf[K]]] : FString();
}

void UCockpitComponent::SetPosition(const FString& Name, int32 Pos)
{
	for (int32 K = 0; K < Controls.Num(); ++K)
	{
		if (Controls[K].Name == Name && GenericOf.IsValidIndex(K) && GenericOf[K] >= 0)
		{
			GenericPos[GenericOf[K]] = FMath::Clamp(Pos, 0, GenericNames[GenericOf[K]].Num() - 1);
		}
	}
}

int32 UCockpitComponent::GetPositionOn(const FString& Panel, const FString& Name) const
{
	const int32 K = Controls.IndexOfByPredicate([&](const FCockpitControlTag& T) { return T.Name == Name && T.Panel.Contains(Panel); });
	return GenericOf.IsValidIndex(K) && GenericOf[K] >= 0 ? GenericPos[GenericOf[K]] : -1;
}

FString UCockpitComponent::GetPositionNameOn(const FString& Panel, const FString& Name) const
{
	const int32 K = Controls.IndexOfByPredicate([&](const FCockpitControlTag& T) { return T.Name == Name && T.Panel.Contains(Panel); });
	return GenericOf.IsValidIndex(K) && GenericOf[K] >= 0 ? GenericNames[GenericOf[K]][GenericPos[GenericOf[K]]] : FString();
}

void UCockpitComponent::SetPositionOn(const FString& Panel, const FString& Name, int32 Pos)
{
	for (int32 K = 0; K < Controls.Num(); ++K)
	{
		if (Controls[K].Name == Name && Controls[K].Panel.Contains(Panel) && GenericOf.IsValidIndex(K) && GenericOf[K] >= 0)
		{
			GenericPos[GenericOf[K]] = FMath::Clamp(Pos, 0, GenericNames[GenericOf[K]].Num() - 1);
		}
	}
}

bool UCockpitComponent::SetPositionNamedOn(const FString& Panel, const FString& Name, const FString& PosName)
{
	bool bSet = false;
	for (int32 K = 0; K < Controls.Num(); ++K)
	{
		if (Controls[K].Name == Name && Controls[K].Panel.Contains(Panel) && GenericOf.IsValidIndex(K) && GenericOf[K] >= 0)
		{
			const int32 P = GenericNames[GenericOf[K]].IndexOfByKey(PosName);
			if (P >= 0)
			{
				GenericPos[GenericOf[K]] = P;
				bSet = true;
			}
		}
	}
	return bSet;
}

bool UCockpitComponent::LeverOn(const FCockpitControlTag& T, int32 K) const
{
	if (T.Light >= 0)
	{
		return LightLevel[T.Light] > 0.5f;
	}
	if (const int32 Sw = SwitchOf(T); Sw >= 0)
	{
		return !Systems || Systems->On(Sw);
	}
	return GenericOf.IsValidIndex(K) && GenericOf[K] >= 0 && GenericPos[GenericOf[K]] > 0;
}

double UCockpitComponent::PointerDeg(const FCockpitControlTag& T, int32 K) const
{
	if (T.Light >= 0)
	{
		return 140.0 - 280.0 * LightLevel[T.Light];
	}
	if (const int32 Sw = SwitchOf(T); Sw >= 0)
	{
		return KnobDeg(Sw, Systems ? Systems->Get(Sw) : 0);
	}
	if (GenericOf.IsValidIndex(K) && GenericOf[K] >= 0)
	{
		const int32 N = GenericNames[GenericOf[K]].Num();
		return 45.0 * ((N - 1) / 2.0 - GenericPos[GenericOf[K]]);
	}
	return 0.0;
}

void UCockpitComponent::UpdateRain(const AAircraftPawn* Plane, double Dt, const double BladeDeg[2])
{
	if (!RainDrops[0] || !RainDrops[1])
	{
		return;
	}
	// How hard it rains from the weather group: + heavy, - light, drizzle lighter still. It falls
	// below the clouds only, taken as the lowest 12,000 ft.
	static const double Intensity = []
	{
		FString P;
		FParse::Value(FCommandLine::Get(), TEXT("Precip="), P, false);
		P = P.ToUpper();
		const bool bWet = P.Contains(TEXT("RA")) || P.Contains(TEXT("DZ")) || P.Contains(TEXT("SH")) || P.Contains(TEXT("TS")) || P.Contains(TEXT("SN")) || P.Contains(TEXT("PL"));
		if (!bWet)
		{
			return 0.0;
		}
		return (P.StartsWith(TEXT("+")) ? 1.0 : P.StartsWith(TEXT("-")) ? 0.35 : 0.65) * (P.Contains(TEXT("DZ")) && !P.Contains(TEXT("RA")) ? 0.5 : 1.0);
	}();
	const FAircraftState& St = Plane->FDM->AircraftState;
	const double Kt = FMath::Max(0.0, St.CalibratedAirSpeedKts);
	const double Rate = St.AltitudeAGLFt < 12000.0 ? Intensity * (6.0 + 0.35 * Kt) : 0.0;   // drops a second on each side
	const int32 Most = 240;
	for (int32 W = 0; W < 2; ++W)
	{
		TArray<FDrop>& D = Drops[W];
		// The blade clears what it passes over, a few degrees either side of it.
		if (BladeDeg[W] > -50.0)
		{
			D.RemoveAll([&](const FDrop& Q) { return FMath::Abs(Q.Angle - BladeDeg[W]) < 4.0; });
		}
		// In flight the airflow drives them across the glass, faster the faster it goes; they run
		// off past the far side of the sweep.
		const double Drift = Kt > 40.0 ? (Kt - 40.0) * 0.12 : 0.0;   // degrees a second
		for (FDrop& Q : D)
		{
			Q.Angle += Drift * Dt * (0.6 + 0.4 * Q.Size / 0.01);
		}
		D.RemoveAll([](const FDrop& Q) { return Q.Angle > 86.0; });
		RainDue[W] += Rate * Dt;
		while (RainDue[W] >= 1.0)
		{
			RainDue[W] -= 1.0;
			auto Next = [this] { RainRandom = FMath::Frac(RainRandom * 997.0f + 0.1234f); return double(RainRandom); };
			const FDrop Q { WiperLengthM * (0.15 + 0.85 * FMath::Sqrt(Next())), 84.0 * Next(), 0.006 + 0.008 * Next() };   // drawn a little larger than real drops (2-7 mm) so they read on screen
			if (D.Num() >= Most)
			{
				D.RemoveAt(0, EAllowShrinking::No);
			}
			D.Add(Q);
		}
	}
	if (Intensity > 0 && (RainLog -= Dt) <= 0)
	{
		RainLog = 10.0;
		UE_LOG(LogTemp, Log, TEXT("RAIN: %d drops on the windshield at %.0f kt, wipers %s"), GetRainDropCount(), Kt, *GetPositionName(TEXT("WIPER L")));
	}
	// The instances, redrawn 20 times a second.
	RainRedraw -= Dt;
	if (RainRedraw > 0)
	{
		return;
	}
	RainRedraw = 0.05;
	for (int32 W = 0; W < 2; ++W)
	{
		TArray<FTransform> At;
		At.Reserve(Drops[W].Num());
		const FQuat Flat = FRotationMatrix::MakeFromZ(WiperAxisUe[W]).ToQuat();
		for (const FDrop& Q : Drops[W])
		{
			const FVector P = FQuat(WiperAxisUe[W], WiperSign[W] * FMath::DegreesToRadians(Q.Angle)).RotateVector(WiperParkUe[W]) * Q.R * 100.0;
			// The engine sphere is 1 m across: scaled to the drop's size, and a third as deep.
			At.Add(FTransform(Flat, P, FVector(Q.Size, Q.Size, Q.Size * 0.35)));
		}
		RainDrops[W]->ClearInstances();
		RainDrops[W]->AddInstances(At, false);
	}
}
