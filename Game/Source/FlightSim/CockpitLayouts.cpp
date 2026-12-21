// The four flight decks, laid out from docs/research/cockpit-boeing.md and cockpit-a320-c172.md.
// Every position is given as in those notes: from the captain's (or pilot's) eye, x forward,
// y right, z up, in metres. C is the aircraft centreline in that frame.

#include "CockpitLayouts.h"

using namespace CockpitDeck;

namespace
{
using EPart = UCockpitComponent::EPart;

// Boeing grey (RAL 7011) and Airbus blue-grey, as linear colours.
const FLinearColor BoeingGrey(0.06f, 0.07f, 0.077f), AirbusBlue(0.045f, 0.06f, 0.08f), Foam(0.012f, 0.012f, 0.013f),
	Red(0.9f, 0.08f, 0.05f), Amber(0.95f, 0.55f, 0.08f), Green(0.15f, 0.85f, 0.3f), Cyan(0.3f, 0.75f, 0.95f), White(0.85f, 0.85f, 0.8f),
	Tan(0.16f, 0.13f, 0.1f), CessnaGrey(0.04f, 0.042f, 0.045f);

// The 777's warm tan panels, its darker MCP housing and its dark brown glareshield hood, matched by
// eye to photos of 777-200LR and -300ER flight decks on Wikimedia Commons, as linear colours.
const FLinearColor Tan777(0.115f, 0.085f, 0.055f),   // the grey-brown of the photos (was a lighter, redder tan)
	 Mcp777(0.11f, 0.075f, 0.045f), Hood777(0.035f, 0.026f, 0.02f),
	Cream(0.55f, 0.52f, 0.44f), Unlit(0.09f, 0.09f, 0.085f), Steel777(0.22f, 0.22f, 0.23f);

/** A point in the eye frame (x forward, y right, z up from the captain's eye). */
struct FEye
{
	const FCockpitKit& K;
	double C;   // the centreline's y
	FVector operator()(double X, double Y, double Z) const { return K.E(X, Y, Z); }
};

/** A sub-panel grid: blocks with a gap between them, each with a few rows of buttons and a knob or two. */
void PanelGrid(const FCockpitKit& K, const FFace& F, double U0, double V0, double U1, double V1, int32 Cols, int32 Rows, const FLinearColor& Col, int32 Seed)
{
	const double Gap = 0.006, W = (U1 - U0) / Cols, H = (V1 - V0) / Rows;
	FRandomStream Rand(Seed);
	for (int32 R = 0; R < Rows; ++R)
	{
		for (int32 Q = 0; Q < Cols; ++Q)
		{
			const double A = U0 + Q * W + Gap / 2, B = A + W - Gap, Lo = V0 + R * H + Gap / 2, Hi = Lo + H - Gap;
			F.Block(K.Body, A, Lo, B, Hi, 0.008, Col);
			const double Pitch = FMath::Clamp(FMath::Min(B - A, Hi - Lo) / 3.0, 0.032, 0.05);
			const int32 Nc = FMath::Max(1, int32((B - A) / Pitch) - 1), Nr = FMath::Max(1, int32((Hi - Lo) / Pitch) - 1);
			const FFace Sub = FFace { F.P(0, 0, 0.008), F.Right, F.Up, F.Normal };
			K.Body.Buttons(K.Lit, Sub.P(A + Pitch * 0.5, Lo + Pitch * 0.4), F.Right, F.Up, F.Normal, Nc, Nr, Pitch, Rand.RandHelper(1 << 20));
			if (Rand.FRand() < 0.5f)
			{
				K.Dial(Sub, B - Pitch * 0.5, Hi - Pitch * 0.5, 0.011, Bezel);
			}
		}
	}
}

/** The overhead panel from a chain of (x, z) edge points running aft, HalfW either side of C. */
void Overhead(const FCockpitKit& K, const FEye& E, TArrayView<const FVector2D> Edge, double HalfW, const FLinearColor& Col, int32 Seed)
{
	const FVector Eye = E(0, 0, 0);
	for (int32 S = 0; S + 1 < Edge.Num(); ++S)
	{
		const FVector A = E(Edge[S].X, E.C, Edge[S].Y), B = E(Edge[S + 1].X, E.C, Edge[S + 1].Y);
		const FFace F = FFace::Axes((A + B) / 2, FVector(0, 1, 0), A - B, Eye);
		const double L = (A - B).Size() / 2;
		F.Rect(K.Body, -HalfW - 0.02, -L, HalfW + 0.02, L, -0.002, Col * 0.7f);
		// Three columns, the middle one widest, each split into sub-panels.
		const double Side = HalfW * 0.62;
		PanelGrid(K, F, -HalfW, -L, -Side, L, 1, FMath::Max(1, int32(L * 2 / 0.16)), Col, Seed + S * 10);
		PanelGrid(K, F, -Side, -L, Side, L, 2, FMath::Max(1, int32(L * 2 / 0.14)), Col, Seed + S * 10 + 1);
		PanelGrid(K, F, Side, -L, HalfW, L, 1, FMath::Max(1, int32(L * 2 / 0.16)), Col, Seed + S * 10 + 2);
	}
}

void SubPanel(const FCockpitKit& K, const FFace& F, double U0, double V0, double U1, double V1, const TCHAR* Name, const TCHAR* Rows, const FLinearColor& Col);
/** A system panel on an overhead: which segment of the edge chain, where along it (V, as a fraction from its forward end) and across (U), its title and its controls. */
struct FOverheadPanel { int32 Seg; double V0, V1, U0, U1; const TCHAR* Name; const TCHAR* Rows; };

/** An overhead of working system panels along a chain of (x, z) edge points running aft, HalfW either side of the centre. */
void SystemOverhead(const FCockpitKit& K, const FEye& E, TArrayView<const FVector2D> InEdge, double HalfW, const FLinearColor& Col, TArrayView<const FOverheadPanel> Panels)
{
	const FVector Eye = E(0, 0, 0);
	// Each edge point kept 6 cm under the ceiling at its full width, so no part of a panel ends up
	// above the headliner where it can't be seen (the A320's front row did).
	TArray<FVector2D> Edge(InEdge.GetData(), InEdge.Num());
	for (FVector2D& P : Edge)
	{
		double W, Top, Bottom;
		K.Section(K.Spec.Eye.X - P.X, W, Top, Bottom);
		const double Mid = (Top + Bottom) / 2, H = (Top - Bottom) / 2;
		// Height of the shell at the panel's outer edge, from the section's ellipse.
		const double Side = FMath::Clamp(HalfW / FMath::Max(W, 0.1), 0.0, 0.99);   // the panel is centred on the centreline
		const double Roof = Mid + H * FMath::Sqrt(1.0 - Side * Side) - K.Spec.Eye.Z - 0.06;
		P.Y = FMath::Min(P.Y, Roof);
	}
	for (int32 S = 0; S + 1 < Edge.Num(); ++S)
	{
		const FVector A = E(Edge[S].X, E.C, Edge[S].Y), B = E(Edge[S + 1].X, E.C, Edge[S + 1].Y);
		// Up runs aft, so the lettering reads the right way up to a pilot looking up at it.
		const FFace F = FFace::Axes((A + B) / 2, FVector(0, 1, 0), B - A, Eye);
		const double L = (A - B).Size() / 2;
		F.Rect(K.Body, -HalfW - 0.02, -L, HalfW + 0.02, L, -0.002, Col * 0.7f);
		for (const FOverheadPanel& P : Panels)
		{
			if (P.Seg == S)
			{
				SubPanel(K, F, P.U0 + 0.004, -L + 2 * L * P.V0 + 0.004, P.U1 - 0.004, -L + 2 * L * P.V1 - 0.004, P.Name, P.Rows, Col);
			}
		}
	}
}

/** A glareshield hood: the face towards the pilots at AftX from Z0 up to Z1, the top running forward to FwdX, clipped to the fuselage. */
FFace Glareshield(const FCockpitKit& K, const FEye& E, double AftX, double FwdX, double Z0, double Z1, double HalfW, double PanelX, double& OutHalfW)
{
	auto Inside = [&](double X, double Z)
	{
		double W, Top, Bottom;
		K.Section(K.Spec.Eye.X - X, W, Top, Bottom);
		const double Mid = (Top + Bottom) / 2, H = (Top - Bottom) / 2, Zm = K.Spec.Eye.Z + Z;
		return W * FMath::Sqrt(FMath::Max(0.0, 1.0 - FMath::Square((Zm - Mid) / H))) - 0.02;
	};
	const double Wa = FMath::Min(HalfW, Inside(AftX, Z1)), Wf = FMath::Min(HalfW, Inside(FwdX, Z1 - 0.03));
	const double Ya = E.C, Fw = Wf;
	OutHalfW = Wa;
	// Top, black foam, dropping 3 cm forward.
	K.Body.Quad(E(AftX, Ya - Wa, Z1), E(FwdX, Ya - Fw, Z1 - 0.03), E(FwdX, Ya + Fw, Z1 - 0.03), E(AftX, Ya + Wa, Z1), FVector(0, 0, 1), Foam);
	// The face, and the underside back to the panel.
	K.Body.Quad(E(AftX, Ya - Wa, Z0), E(AftX, Ya + Wa, Z0), E(AftX, Ya + Wa, Z1), E(AftX, Ya - Wa, Z1), FVector(1, 0, 0), Foam);
	K.Body.Quad(E(AftX, Ya - Wa, Z0), E(PanelX, Ya - Wa, Z0), E(PanelX, Ya + Wa, Z0), E(AftX, Ya + Wa, Z0), FVector(0, 0, -1), Foam);
	return FFace { E(AftX - 0.001, Ya, (Z0 + Z1) / 2), FVector(0, 1, 0), FVector(0, 0, 1), FVector(1, 0, 0) };
}

/** The mode control panel (or FCU) on the glareshield face: its housing, the window strip and the knobs under it. */
void Mcp(const FCockpitKit& K, const FFace& G, double Width, double Height, TArrayView<const double> KnobsU)
{
	G.Block(K.Body, -Width / 2, -Height / 2, Width / 2, Height / 2, 0.04, K.Spec.Layout == ECockpitLayout::A320 ? AirbusBlue : BoeingGrey);
	const double W = Width / 2 - 0.01, Top = Height / 2 - 0.006;
	K.Screens[int32(ECockpitDisplay::Mcp)].Quad(G.P(-W, Top, 0.041), G.P(W, Top, 0.041), G.P(W, Top - W / 5.0, 0.041), G.P(-W, Top - W / 5.0, 0.041), G.Normal, FLinearColor::White);
	for (const double U : KnobsU)
	{
		const FFace Front { G.P(0, 0, 0.04), G.Right, G.Up, G.Normal };
		K.Dial(Front, U, -Height / 2 + 0.022, 0.011, Bezel);
	}
	K.Body.Buttons(K.Lit, G.P(-W, -Height / 2 + 0.004, 0.04), G.Right, G.Up, G.Normal, int32(Width / 0.03), 1, 0.03, 71);
}

/** An EFIS control panel: a block with two knobs and a row of buttons. */
void Efis(const FCockpitKit& K, const FFace& G, double U, double W, double H, const FLinearColor& Col)
{
	G.Block(K.Body, U - W / 2, -H / 2, U + W / 2, H / 2, 0.03, Col);
	const FFace Front { G.P(0, 0, 0.03), G.Right, G.Up, G.Normal };
	K.Dial(Front, U - W / 4, 0.008, 0.012, Bezel);
	K.Dial(Front, U + W / 4, 0.008, 0.012, Bezel);
	const bool bAirbus = K.Spec.Layout == ECockpitLayout::A320;
	K.Label(Front, U - W / 4, 0.008 + 0.019, bAirbus ? TEXT("BARO") : TEXT("MINS"), 0.0045);
	K.Label(Front, U + W / 4, 0.008 + 0.019, bAirbus ? TEXT("ND MODE") : TEXT("BARO"), 0.0045);
	K.Body.Buttons(K.Lit, Front.P(U - W / 2 + 0.005, -H / 2 + 0.002), G.Right, G.Up, G.Normal, int32(W / 0.022), 1, 0.022, int32(U * 100) + 80);
}

/** Master warning and caution lights, one above the other. */
void Warnings(const FCockpitKit& K, const FFace& G, double U, double S)
{
	// Unlit lenses: they only light up for a real warning, which the HUD shows for now.
	K.Light(G, U, S * 0.6, S, S * 0.9, 0.004, Red * 0.05f);
	K.Light(G, U, -S * 0.6, S, S * 0.9, 0.004, Amber * 0.05f);
	K.Label(G, U, S * 0.6, TEXT("WARN"), S * 0.22, 0.0045, FColor(150, 40, 30));
	K.Label(G, U, -S * 0.6, TEXT("CAUT"), S * 0.22, 0.0045, FColor(160, 110, 30));
}

/** A lever on the pedestal: a stem from Pivot up Height with a knob, as part P. */
void Lever(const FCockpitKit& K, EPart P, const FVector& Pivot, double Height, const FVector& KnobSize, const FLinearColor& KnobCol)
{
	FDeck* D = K.Pivot(P, Pivot);
	D->Box(Pivot + FVector(-0.006, -0.006, 0), Pivot + FVector(0.006, 0.006, Height), Knob * 0.35f);
	D->Box(Pivot + FVector(-KnobSize.X / 2, -KnobSize.Y / 2, Height - KnobSize.Z / 2), Pivot + FVector(KnobSize.X / 2, KnobSize.Y / 2, Height + KnobSize.Z / 2), KnobCol);
}

/** A trim wheel standing on its edge, its axle along y. */
void TrimWheel(const FCockpitKit& K, const FVector& Centre, double Dia, double Width)
{
	const double R = Dia / 2;
	K.Body.Box(Centre + FVector(-R * 0.7, -Width / 2, -R), Centre + FVector(R * 0.7, Width / 2, R), Glare);
	K.Body.Box(Centre + FVector(-R, -Width / 2, -R * 0.7), Centre + FVector(R, Width / 2, R * 0.7), Glare);
	K.Body.Box(Centre + FVector(-0.01, -Width / 2 - 0.002, R * 0.5), Centre + FVector(0.01, Width / 2 + 0.002, R), White);
}

/** Boeing's control column and ram's-horn yoke: the column pitches about Base, the yoke turns about Hub. */
void BoeingYoke(const FCockpitKit& K, bool bLeft, const FVector& Base, const FVector& Hub, double TopW, double BottomW, double Height,
	const FLinearColor& Paint = Glare * 1.8f, const FLinearColor& Grip = Glare * 2.8f)
{
	// The column: a rubber boot at the floor, then a round post tapering up to the hub, capped by
	// the flat-faced housing that carries the checklist clip.
	FDeck* Col = K.Pivot(bLeft ? UCockpitComponent::YokeL : UCockpitComponent::YokeR, Base);
	Col->Mat = ECockpitMat::Rubber;
	Col->Tube(Base, Base + FVector(0, 0, 0.12), 0.085, 0.05, Grip * 0.5f, 20);
	Col->Mat = ECockpitMat::Paint;
	Col->Tube(Base + FVector(0, 0, 0.1), Hub - FVector(0, 0, 0.05), 0.045, 0.034, Paint, 20);
	// The column's head, a rounded housing, with the logo plate on its face.
	Col->Rod(Hub + FVector(-0.022, 0, -0.07), Hub + FVector(-0.022, 0, 0.07), 0.034, Paint * 0.9f, 16);
	Col->Tube(Hub + FVector(-0.022, 0, 0.07), Hub + FVector(-0.022, 0, 0.088), 0.034, 0.02, Paint * 0.9f, 16);
	Col->Disc(Hub + FVector(-0.022, 0, 0.088), FVector(0, 0, 1), 0.02, Paint * 0.9f, 16);
	Col->Box(Hub + FVector(-0.058, -0.022, 0.04), Hub + FVector(-0.054, 0.022, 0.068), Paint * 1.4f);   // the logo plate
	// The wheel: a straight bar under the hub turning up at each end into a grip, the ram's horn
	// shape of the 777 and 737 yokes. Its own pivot so it turns with the ailerons.
	FDeck* W = K.Pivot(bLeft ? UCockpitComponent::WheelL : UCockpitComponent::WheelR, Hub);
	const double Wd = TopW / 2, B = BottomW / 2, H = Height * 0.75, R = 0.016;
	// The wheel's hub, a rounded boss facing the pilot.
	W->Rod(Hub + FVector(-0.06, 0, -0.012), Hub + FVector(0.01, 0, -0.012), 0.05, Paint * 0.9f, 20);
	W->Disc(Hub + FVector(-0.061, 0, -0.012), FVector(-1, 0, 0), 0.036, Grip * 0.85f, 20);
	for (const double S : { -1.0, 1.0 })
	{
		const FVector Pts[] = {
			Hub + FVector(-0.01, S * 0.04, -0.04),
			Hub + FVector(-0.012, S * B, -0.05),
			Hub + FVector(-0.015, S * (Wd - 0.015), -0.025),
			Hub + FVector(-0.018, S * Wd, H * 0.45),
			Hub + FVector(-0.02, S * (Wd - 0.01), H) };
		W->Mat = ECockpitMat::Paint;
		W->Path(Pts, R, Paint * 1.1f);
		// The grip's thicker leather sleeve, a rounded cap with the trim switches and disconnect
		// button on the outer horn.
		W->Mat = ECockpitMat::Leather;
		W->Tube(Pts[2] + FVector(0, S * 0.006, 0.01), Pts[4], R * 1.35, R * 1.25, Grip, 14);
		W->Mat = ECockpitMat::Rubber;
		W->Rod(Pts[4] - FVector(0, 0, 0.004), Pts[4] + FVector(-0.002, 0, 0.012), R * 1.3, Grip * 0.85f);
		W->Disc(Pts[4] + FVector(-0.002 - R * 1.1, -S * 0.004, 0.004), FVector(-1, 0, 0), 0.0045, FLinearColor(0.35f, 0.03f, 0.02f), 8);   // A/P disconnect
	}
	W->Box(Hub + FVector(-0.03, -0.055, 0.0), Hub + FVector(-0.02, 0.055, 0.045), Bezel);   // the checklist clip
}

/**
 * A cushion or rounded case: a superellipsoid (a box with rounded edges, Round 0 square to 1 an
 * ellipsoid) centred at Ctr with half sizes Half along the axes Ax, Ay and Az (model frame, unit,
 * at right angles), smooth-shaded from its own analytic normals, into deck D.
 */
void RoundedBox(FDeck& D, const FVector& Ctr, const FVector& Ax, const FVector& Ay, const FVector& Az, const FVector& Half, double Round, const FLinearColor& Col)
{
	auto Sp = [](double V, double P) { return FMath::Sign(V) * FMath::Pow(FMath::Abs(V), P); };
	constexpr int32 Nu = 28, Nv = 14;
	auto At = [&](int32 Iu, int32 Iv, FVector& Nrm)
	{
		const double U = 2 * PI * Iu / Nu, V = -PI / 2 + PI * Iv / Nv;
		const double Cu = FMath::Cos(U), Su = FMath::Sin(U), Cv = FMath::Cos(V), Sv = FMath::Sin(V);
		const FVector L(Half.X * Sp(Cv, Round) * Sp(Cu, Round), Half.Y * Sp(Cv, Round) * Sp(Su, Round), Half.Z * Sp(Sv, Round));
		const FVector Nl(Sp(Cv, 2 - Round) * Sp(Cu, 2 - Round) / Half.X, Sp(Cv, 2 - Round) * Sp(Su, 2 - Round) / Half.Y, Sp(Sv, 2 - Round) / Half.Z);
		Nrm = (Ax * Nl.X + Ay * Nl.Y + Az * Nl.Z).GetSafeNormal();
		if (Nrm.IsNearlyZero())
		{
			Nrm = Az * FMath::Sign(Sv);
		}
		return Ctr + Ax * L.X + Ay * L.Y + Az * L.Z;
	};
	for (int32 Iv = 0; Iv < Nv; ++Iv)
	{
		for (int32 Iu = 0; Iu < Nu; ++Iu)
		{
			FVector N0, N1, N2, N3;
			const FVector P0 = At(Iu, Iv, N0), P1 = At(Iu + 1, Iv, N1), P2 = At(Iu + 1, Iv + 1, N2), P3 = At(Iu, Iv + 1, N3);
			D.Tri(P0, P1, P2, N0, N1, N2, Col);
			D.Tri(P0, P2, P3, N0, N2, N3, Col);
		}
	}
}

/** RoundedBox in the eye frame: centred at C, half sizes along x, y and z, x and z tilted aft by RakeDeg about y. */
void Pillow(const FCockpitKit& K, const FEye& E, const FVector& C, const FVector& Half, double RakeDeg, double Round, const FLinearColor& Col)
{
	const double Rk = FMath::DegreesToRadians(RakeDeg);
	const FVector O = E(0, 0, 0);
	RoundedBox(K.Body, E(C.X, C.Y, C.Z), (E(FMath::Cos(Rk), 0, FMath::Sin(Rk)) - O).GetSafeNormal(), (E(0, 1, 0) - O).GetSafeNormal(),
		(E(-FMath::Sin(Rk), 0, FMath::Cos(Rk)) - O).GetSafeNormal(), Half, Round, Col);
}

void Pedals(const FCockpitKit& K, bool bLeft, const FVector& Centre, double Spread, double W, double H)
{
	// Each pedal: a rounded plate leaning forward at the top with raised rubber treads across its
	// face, hung from the rudder linkage under the panel on a curved steel arm.
	const double Lean = FMath::DegreesToRadians(18.0);
	const FVector Ax(FMath::Cos(Lean), 0, FMath::Sin(Lean)), Ay(0, 1, 0), Az(-FMath::Sin(Lean), 0, FMath::Cos(Lean));   // aft, right, up the face
	for (const double S : { -1.0, 1.0 })
	{
		const EPart P = bLeft ? (S < 0 ? UCockpitComponent::PedalLL : UCockpitComponent::PedalLR) : (S < 0 ? UCockpitComponent::PedalRL : UCockpitComponent::PedalRR);
		const FVector At = Centre + FVector(0, S * Spread, 0);
		FDeck* D = K.Pivot(P, At);
		D->Mat = ECockpitMat::Rubber;
		RoundedBox(*D, At, Ax, Ay, Az, FVector(0.014, W / 2, H / 2), 0.3, Bezel * 1.4f);
		for (int32 T = 0; T < 6; ++T)
		{
			const double Z = -H / 2 + H * (T + 1) / 7.0;
			RoundedBox(*D, At + Az * Z + Ax * 0.013, Ax, Ay, Az, FVector(0.004, W / 2 - 0.015, 0.006), 0.5, Bezel * 2.2f);
		}
		D->Mat = ECockpitMat::Metal;
		const FVector Arm[] = { At + Az * (H * 0.3) + Ax * 0.016, At + Az * (H * 0.55) + Ax * 0.04, At + FVector(-0.06, 0, H * 0.75 + 0.06), At + FVector(-0.16, 0, H * 0.7 + 0.12) };
		D->Path(Arm, 0.011, Steel777 * 0.5f);
	}
}

/** A pilot seat: pan, back leaning aft and headrest, with armrests. */
void Seat(const FCockpitKit& K, const FEye& E, double Y, double PanX, double PanZ, double Width, double TopZ, const FLinearColor& Col)
{
	K.Body.Box(E(PanX + 0.25, Y - Width / 2, PanZ - 0.1), E(PanX - 0.25, Y + Width / 2, PanZ), Col);
	K.Body.Box(E(PanX + 0.15, Y - 0.12, PanZ - 0.45), E(PanX - 0.15, Y + 0.12, PanZ - 0.1), Bezel);
	// The back, in three steps leaning aft.
	for (int32 S = 0; S < 3; ++S)
	{
		const double Z0 = PanZ + (TopZ - PanZ) * S / 3.0, Z1 = PanZ + (TopZ - PanZ) * (S + 1) / 3.0, Xb = PanX - 0.26 - 0.04 * S;
		K.Body.Box(E(Xb + 0.04, Y - Width / 2 + 0.02 * S, Z0), E(Xb - 0.08, Y + Width / 2 - 0.02 * S, Z1), Col);
	}
	for (const double S : { -1.0, 1.0 })
	{
		K.Body.Box(E(PanX + 0.15, Y + S * (Width / 2 + 0.01) - 0.03, PanZ + 0.18), E(PanX - 0.25, Y + S * (Width / 2 + 0.01) + 0.03, PanZ + 0.23), Col * 0.8f);
	}
}

/**
 * A 777 pilot seat: the base on its floor tracks, a cushioned pan with a front bolster, a back
 * raked aft with side bolsters and a sheepskin centre, a separate headrest and padded armrests on
 * tubes. Y is the seat's centre line; PanX and PanZ the pan's centre and top from the eye.
 */
void Seat777(const FCockpitKit& K, const FEye& E, double Y, double PanX, double PanZ, double Floor)
{
	// As in photos of the 777's deck: a beige moulded shell round the back and base, grey wool
	// covers on the cushions, a dark grey headrest and beige armrests.
	const FLinearColor Shell = Tan777 * 1.45f, Wool(0.062f, 0.058f, 0.054f), Head(0.03f, 0.03f, 0.034f), Metal(0.08f, 0.08f, 0.085f);
	const double W = 0.25;
	FDeck& B = K.Body;
	const FMatScope Restore(B, ECockpitMat::Metal);   // the tracks and post first
	for (const double S : { -1.0, 1.0 })
	{
		B.Box(E(PanX + 0.35, Y + S * 0.16 - 0.015, Floor), E(PanX - 0.35, Y + S * 0.16 + 0.015, Floor + 0.03), Metal);   // tracks
		B.Rod(E(PanX + 0.3, Y + S * 0.16, Floor + 0.04), E(PanX - 0.3, Y + S * 0.16, Floor + 0.04), 0.012, Metal, 10);
	}
	B.Rod(E(PanX, Y, Floor + 0.05), E(PanX, Y, PanZ - 0.12), 0.055, Metal, 16);
	// The base's shroud, and the pan's frame under the cushion.
	B.Mat = ECockpitMat::Paint;
	const double BaseTop = PanZ - 0.13;
	Pillow(K, E, FVector(PanX, Y, (Floor + 0.03 + BaseTop) / 2), FVector(0.2, 0.17, (BaseTop - Floor - 0.03) / 2), 0, 0.25, Shell * 0.8f);
	Pillow(K, E, FVector(PanX - 0.02, Y, PanZ - 0.1), FVector(0.25, W + 0.01, 0.04), 0, 0.3, Shell);
	// The seat cushion with its wool cover, fuller at the front under the knees.
	B.Mat = ECockpitMat::Fabric;
	Pillow(K, E, FVector(PanX - 0.02, Y, PanZ - 0.04), FVector(0.23, W - 0.02, 0.05), -4, 0.35, Wool);
	// The back: a beige shell raked aft with wings round the sides, the wool-covered cushion in it.
	const double Rake = 14.0, Rt = FMath::Tan(FMath::DegreesToRadians(Rake));
	const double Bz0 = PanZ, Bz1 = PanZ + 0.66, Bzm = (Bz0 + Bz1) / 2, Bx = PanX - 0.27;
	B.Mat = ECockpitMat::Paint;
	Pillow(K, E, FVector(Bx - 0.03 - (Bzm - Bz0) * Rt, Y, Bzm), FVector(0.06, W + 0.015, (Bz1 - Bz0) / 2 + 0.02), Rake, 0.3, Shell);
	for (const double S : { -1.0, 1.0 })
	{
		Pillow(K, E, FVector(Bx + 0.02 - (Bzm - 0.05 - Bz0) * Rt, Y + S * (W - 0.01), Bzm - 0.05), FVector(0.05, 0.03, (Bz1 - Bz0) / 2 - 0.06), Rake, 0.4, Shell * 1.05f);
	}
	B.Mat = ECockpitMat::Fabric;
	Pillow(K, E, FVector(Bx + 0.03 - (Bzm - Bz0) * Rt, Y, Bzm - 0.01), FVector(0.045, W - 0.05, (Bz1 - Bz0) / 2 - 0.04), Rake, 0.4, Wool);
	// The headrest above the shell, on two posts.
	const double Hz = Bz1 + 0.12, Hx = Bx - (Hz - Bz0) * Rt;
	B.Mat = ECockpitMat::Metal;
	for (const double S : { -0.08, 0.08 })
	{
		B.Rod(E(Hx - 0.04 + 0.1 * Rt, Y + S, Hz - 0.12), E(Hx - 0.04, Y + S, Hz), 0.007, Metal, 8);
	}
	B.Mat = ECockpitMat::Leather;
	Pillow(K, E, FVector(Hx - 0.01, Y, Hz), FVector(0.06, 0.16, 0.085), Rake, 0.4, Head);
	// The armrests: beige pads hinged on the shell's sides. The seats sit hard against the aisle
	// stand, so the inboard one is drawn stowed, folded up along the back, as it mostly is in photos;
	// lowered it lay over the stand's radio panels.
	for (const double S : { -1.0, 1.0 })
	{
		const double Ya = Y + S * (W + 0.05), Az = PanZ + 0.2;
		B.Mat = ECockpitMat::Paint;
		if (S * (E.C - Y) > 0)
		{
			const double Sz = Az + 0.16, Sx = Bx - (Sz - Bz0) * Rt + 0.02;
			Pillow(K, E, FVector(Sx, Ya, Sz), FVector(0.035, 0.035, 0.19), Rake, 0.4, Shell * 1.1f);
			B.Mat = ECockpitMat::Metal;
			B.Rod(E(Sx - 0.02, Ya, Az - 0.03), E(Sx - 0.05, Ya - S * 0.03, Az - 0.05), 0.012, Metal, 8);
			continue;
		}
		Pillow(K, E, FVector(PanX - 0.08, Ya, Az), FVector(0.19, 0.035, 0.028), 0, 0.4, Shell * 1.1f);
		B.Mat = ECockpitMat::Metal;
		B.Rod(E(PanX - 0.25, Ya, Az), E(PanX - 0.3, Ya - S * 0.03, Az - 0.02), 0.012, Metal, 8);
	}
}

/** A CDU: the case, its dark screen with a few green and white lines, and the key grid under it. */
void Cdu(const FCockpitKit& K, const FFace& F, double U, double V, double W, double H, const FLinearColor& Col = BoeingGrey * 0.9f)
{
	F.Block(K.Body, U - W / 2, V - H / 2, U + W / 2, V + H / 2, 0.01, Col);
	const FFace Top { F.P(0, 0, 0.01), F.Right, F.Up, F.Normal };
	Top.Rect(K.Body, U - W * 0.38, V + H * 0.08, U + W * 0.38, V + H * 0.45, 0.001, Bezel);
	for (int32 L = 0; L < 6; ++L)
	{
		K.Light(Top, U - W * 0.1, V + H * (0.4 - 0.055 * L), W * (0.3 + 0.08 * (L % 3)), 0.004, 0.002, L % 2 ? Green : White);
	}
	K.Body.Buttons(K.Lit, Top.P(U - W * 0.45, V - H * 0.48), F.Right, F.Up, F.Normal, 6, 6, W * 0.9 / 6, int32(U * 1000) + 300);
}

/** A stand from the floor up, front at X0 and back at X1, Width wide, its top running from TopZ0 at the front to TopZ1 at the back. */
void Stand(const FCockpitKit& K, const FEye& E, double X0, double X1, double Width, double TopZ0, double TopZ1, double FloorZ, const FLinearColor& Col)
{
	const double L = E.C - Width / 2, R = E.C + Width / 2;
	const FVector Up = FVector::CrossProduct(E(X1, R, TopZ1) - E(X0, R, TopZ0), FVector(0, -1, 0)).GetSafeNormal();
	K.Body.Quad(E(X0, L, TopZ0), E(X0, R, TopZ0), E(X1, R, TopZ1), E(X1, L, TopZ1), Up.Z < 0 ? -Up : Up, Col);
	K.Body.Quad(E(X1, L, FloorZ), E(X1, R, FloorZ), E(X1, R, TopZ1), E(X1, L, TopZ1), FVector(1, 0, 0), Col * 0.8f);
	K.Body.Quad(E(X0, L, FloorZ), E(X0, R, FloorZ), E(X0, R, TopZ0), E(X0, L, TopZ0), FVector(-1, 0, 0), Col * 0.8f);
	for (const double Y : { L, R })
	{
		K.Body.Quad(E(X0, Y, FloorZ), E(X1, Y, FloorZ), E(X1, Y, TopZ1), E(X0, Y, TopZ0), FVector(0, Y < E.C ? -1 : 1, 0), Col * 0.9f);
	}
}

/** A flat top face on a stand, for laying out panels on it (Up runs forward). */
FFace StandTop(const FEye& E, double X0, double X1, double TopZ0, double TopZ1)
{
	const FVector Front = E(X0, E.C, TopZ0 + 0.001), Back = E(X1, E.C, TopZ1 + 0.001);
	return FFace::Axes((Front + Back) / 2, FVector(0, 1, 0), Front - Back, E(0, 0, 0.5));
}

/** The aft wall and its door. */
void AftWall(const FCockpitKit& K, const FEye& E, double X, double FloorZ)
{
	K.Body.Quad(E(X, E.C - 0.28, FloorZ), E(X, E.C + 0.28, FloorZ), E(X, E.C + 0.28, FloorZ + 1.89), E(X, E.C - 0.28, FloorZ + 1.89), FVector(-1, 0, 0), Lining * 0.55f);
}
}

void BuildBoeingDeck(const FCockpitKit& K, bool b777)
{
	const double C = FMath::Abs(K.Spec.Eye.Y);
	const FEye E { K, C };
	const double Floor = -1.13;
	const FLinearColor Grey = BoeingGrey;

	// Main instrument panel, its top leaning forward (10 degrees on the 737, 19 on the 777).
	const double DuZ = b777 ? -0.35 : -0.395, Lean = b777 ? 19.0 : 10.0, FaceX = b777 ? 0.80 : 0.75 - 0.176 * (DuZ + 0.40);
	const FFace Mip = FFace::Panel(E(FaceX, C, DuZ), Lean);
	const double Half = b777 ? 0.90 : 0.745, TopV = b777 ? 0.16 : 0.255, BottomV = b777 ? -0.33 : -0.155;
	Mip.Rect(K.Body, -Half, BottomV, Half, TopV, 0.0, Grey);
	if (!b777)
	{
		Mip.Rect(K.Body, -0.2, -0.235, 0.2, BottomV, 0.0, Grey);   // the centre part reaching down to the CDUs
	}
	// The displays: 8 inch units with a 0.17 m picture. The 777's lower display is on the aisle stand.
	const double Case = 0.203, Pic = 0.17;
	struct FDu { double U, V; ECockpitDisplay Which; };
	TArray<FDu> Dus;
	if (b777)
	{
		Dus = { { -0.60, 0, ECockpitDisplay::Pfd }, { -0.37, 0, ECockpitDisplay::Nd }, { 0, 0, ECockpitDisplay::Eicas }, { 0.37, 0, ECockpitDisplay::Nd }, { 0.60, 0, ECockpitDisplay::Pfd } };
	}
	else
	{
		Dus = { { -0.555, 0, ECockpitDisplay::Pfd }, { -0.33, 0, ECockpitDisplay::Nd }, { 0, 0.085, ECockpitDisplay::Eicas }, { 0, -0.13, ECockpitDisplay::Lower },
			{ 0.33, 0, ECockpitDisplay::Nd }, { 0.555, 0, ECockpitDisplay::Pfd } };
	}
	for (const FDu& D : Dus)
	{
		K.Display(Mip, D.U, D.V, Case, Pic, D.Which);
	}
	const FFace Face { Mip.P(0, 0, 0.004), Mip.Right, Mip.Up, Mip.Normal };
	// Annunciator strips above each pilot's pair, clocks outboard, and the centre column's items.
	for (const double S : { -1.0, 1.0 })
	{
		const double Pair = S * (b777 ? 0.485 : 0.4425);
		K.Body.Buttons(K.Lit, Face.P(Pair - 0.2, 0.12), Mip.Right, Mip.Up, Mip.Normal, 10, 1, 0.04, S < 0 ? 401 : 402);
		K.Dial(Face, S * (b777 ? 0.77 : 0.71), 0.1, 0.03, Bezel);
		K.Light(Face, S * (b777 ? 0.77 : 0.71), 0.1, 0.03, 0.03, 0.037, Bezel * 4.0f);
	}
	auto Isfd = [&](double U, double V)
	{
		Face.Block(K.Body, U - 0.045, V - 0.045, U + 0.045, V + 0.045, 0.01, Bezel);
		K.Light(Face, U, V + 0.015, 0.06, 0.03, 0.011, Cyan * 0.6f);
		K.Light(Face, U, V - 0.015, 0.06, 0.03, 0.011, Tan * 3.0f);
	};
	double GearU, GearV;
	if (b777)
	{
		Isfd(-0.185, 0.02);
		K.Dial(Face, -0.185, -0.13, 0.02);   // autobrake
		K.Label(Face, -0.185, -0.162, TEXT("AUTOBRAKE"), 0.007);
		GearU = 0.185;
		GearV = -0.06;
	}
	else
	{
		Isfd(-0.20, -0.105);
		GearU = 0.17;
		GearV = -0.135;
		for (int32 L = 0; L < 3; ++L)
		{
			K.Light(Face, GearU - 0.025 + 0.025 * L, -0.02, 0.018, 0.014, 0.002, Green);
		}
		K.Dial(Face, 0.31, -0.06, 0.03, Bezel);   // flap position
		K.Dial(Face, 0.31, -0.16, 0.02);          // autobrake
		K.Dial(Face, 0.41, -0.06, 0.025, Bezel);  // brake pressure
		K.Label(Face, 0.31, -0.102, TEXT("FLAPS"), 0.007);
		K.Label(Face, 0.31, -0.192, TEXT("AUTO BRAKE"), 0.007);
		K.Label(Face, 0.41, -0.098, TEXT("BRAKE PRESS"), 0.006);
	}
	Face.Rect(K.Body, GearU - 0.015, GearV - 0.08, GearU + 0.015, GearV + 0.08, 0.001, Bezel);
	K.Label(Face, GearU, GearV + 0.092, TEXT("LANDING GEAR"), 0.007);
	K.Label(Face, GearU + 0.03, GearV + 0.065, TEXT("UP"), 0.007);
	K.Label(Face, GearU + 0.03, GearV - 0.065, TEXT("DN"), 0.007);
	{
		const FVector At = Face.P(GearU, GearV, 0.0);
		FDeck* G = K.Pivot(UCockpitComponent::Gear, At);
		G->Box(At + FVector(0, -0.008, -0.008), At + FVector(0.1, 0.008, 0.008), Knob * 0.5f);
		G->Box(At + FVector(0.08, -0.03, -0.03), At + FVector(0.11, 0.03, 0.03), Knob);
	}

	// Glareshield: the mode control panel in the middle, the EFIS panels either side and the
	// master warning and caution lights outboard of them.
	const double GlareZ0 = b777 ? -0.13 : -0.15, GlareZ1 = b777 ? -0.05 : -0.055;
	const double PanelTopX = FaceX - FMath::Tan(FMath::DegreesToRadians(Lean)) * (GlareZ0 - DuZ);
	double Gw;
	const FFace Gc = Glareshield(K, E, b777 ? 0.46 : 0.44, b777 ? 0.95 : 0.92, GlareZ0, GlareZ1, b777 ? 0.88 : 0.74, PanelTopX, Gw);
	const double McpW = b777 ? 0.40 : 0.47;
	const double KnobsU[] = { -0.17, -0.09, 0.0, 0.09, 0.17 };
	Mcp(K, Gc, McpW, 0.085, KnobsU);
	for (const double S : { -1.0, 1.0 })
	{
		// Kept inside the hood where the nose narrows faster than the real one.
		const double WarnU = FMath::Min(b777 ? 0.52 : 0.46, Gw - 0.05);
		Efis(K, Gc, S * FMath::Min(b777 ? 0.36 : 0.30, WarnU - 0.11), b777 ? 0.15 : 0.115, b777 ? 0.085 : 0.062, Grey);
		// Fire warning and master caution side by side, the six-pack annunciator under them on the 737.
		K.Light(Gc, S * WarnU - 0.022, 0.018, 0.035, 0.03, 0.004, Red * 0.05f);   // unlit lenses
		K.Light(Gc, S * WarnU + 0.022, 0.018, 0.035, 0.03, 0.004, Amber * 0.05f);
		K.Label(Gc, S * WarnU - 0.022, 0.018, TEXT("FIRE"), 0.007, 0.0045, FColor(150, 40, 30));
		K.Label(Gc, S * WarnU + 0.022, 0.018, TEXT("CAUTION"), 0.0045, 0.0045, FColor(160, 110, 30));
		if (!b777)
		{
			K.Light(Gc, S * WarnU, -0.02, 0.08, 0.03, 0.004, Amber * 0.03f);
		}
	}

	// Overhead: two flat panels on the 737, a longer curve on the 777.
	if (b777)
	{
		// From photos of the real deck: the panel's forward edge meets the top of the windshield and
		// the system panels sit above and just ahead of the pilots' heads, ending a little behind
		// them (it used to run 0.65 m back, where the electrical panel was hard to see or read).
		const FVector2D Edge[] = { { 0.40, 0.25 }, { 0.0, 0.385 }, { -0.30, 0.43 } };
		Overhead(K, E, Edge, 0.425, Grey, 501);
	}
	else
	{
		// The 737's forward overhead, from the windshield back: the exterior lights along the front
		// edge, then electrical, fuel and the signs, then hydraulics, air conditioning and anti-ice,
		// and on the aft overhead the IRS, the engine controls and the emergency lights. The
		// switches work the same systems as the 777's, under the 737's labels.
		const FVector2D Edge[] = { { 0.34, 0.155 }, { -0.27, 0.455 }, { -0.62, 0.56 } };
		const double Cl = -0.335, C0 = -0.115, C1 = 0.115, Cr = 0.335;
		const FOverheadPanel Panels[] = {
			{ 0, 0.0, 0.2, Cl, C0, TEXT("LANDING   RUNWAY TURNOFF   TAXI"),
				TEXT("Y LANDING L: left landing lights;Y LANDING R: right landing lights|Y TURNOFF L: left runway turnoff light;Y TURNOFF R: right runway turnoff light;Y TAXI: nose gear taxi light") },
			{ 0, 0.0, 0.2, C0, C1, TEXT("APU   ENGINE START"),
				TEXT("L APU: APU switch, OFF, ON or START|L ENG START 1: left engine start switch, NORM or START;L IGNITION: igniters 1, 2 or BOTH;L ENG START 2: right engine start switch, NORM or START") },
			{ 0, 0.0, 0.2, C1, Cr, TEXT("LOGO   POSITION   ANTI COLLISION   WING"),
				TEXT("Y LOGO: tail logo lights;Y POSITION: navigation lights;Y STROBE: white strobes|Y ANTI COLLISION: red anti-collision beacons;Y WING: wing illumination lights") },
			{ 0, 0.2, 0.55, Cl, C0, TEXT("ELECTRICAL"),
				TEXT("P BAT: connects the battery;P GRD PWR: connects ground power|P GEN 1: left engine generator;P APU GEN: APU generator;P GEN 2: right engine generator") },
			{ 0, 0.2, 0.55, C0, C1, TEXT("FUEL"),
				TEXT("P L FWD: left forward fuel pump;P L AFT: left aft fuel pump;P CTR L: centre tank left pump;P CTR R: centre tank right pump;P R FWD: right forward fuel pump;P R AFT: right aft fuel pump|P CROSSFEED: crossfeed valve") },
			{ 0, 0.2, 0.55, C1, Cr, TEXT("WIPERS   PASS SIGNS   WINDOW HEAT"),
				TEXT("K WIPER L: captain's windshield wiper, OFF, INT, LOW or HIGH;K WIPER R: first officer's windshield wiper, OFF, INT, LOW or HIGH|"
					 "K NO SMOKING: no smoking signs, OFF, AUTO or ON;K SEATBELTS: seatbelt signs, OFF, AUTO or ON|P WDO HEAT L FWD: heats the captain's windshield;P WDO HEAT R FWD: heats the first officer's windshield") },
			{ 0, 0.55, 1.0, Cl, C0, TEXT("HYDRAULICS"),
				TEXT("P ENG 1 HYD: system A engine-driven pump;P ELEC 2 HYD: system A electric pump|P ELEC 1 HYD: system B electric pump;P ENG 2 HYD: system B engine-driven pump") },
			{ 0, 0.55, 1.0, C0, C1, TEXT("AIR CONDITIONING   BLEED"),
				TEXT("P PACK L: left air conditioning pack;P PACK R: right air conditioning pack|P BLEED 1: engine 1 bleed valve;P APU BLEED: APU bleed valve;P BLEED 2: engine 2 bleed valve") },
			{ 0, 0.55, 1.0, C1, Cr, TEXT("ANTI-ICE   PRESSURIZATION"),
				TEXT("K ENG ANTI-ICE L: engine 1 anti-ice, OFF, AUTO or ON;K WING ANTI-ICE: wing anti-ice, OFF, AUTO or ON;K ENG ANTI-ICE R: engine 2 anti-ice, OFF, AUTO or ON|"
					 "K LANDING ALT: the landing altitude the cabin is brought down to, AUTO, 0, 1000, 2000, 3000, 4000, 5000, 6000 or 8000") },
			{ 1, 0.0, 1.0, Cl, C0, TEXT("IRS"), TEXT("P IRS: powers the inertial reference system") },
			{ 1, 0.0, 1.0, C0, C1, TEXT("EEC"), TEXT("P EEC MODE L: left engine control, NORM or ALTN;P EEC MODE R: right engine control, NORM or ALTN") },
			{ 1, 0.0, 1.0, C1, Cr, TEXT("EMER EXIT LIGHTS   PASS OXYGEN"), TEXT("G EMER LIGHTS: emergency lights, OFF, ARMED or ON|G PASS OXYGEN: drops the cabin oxygen masks") },
		};
		SystemOverhead(K, E, Edge, 0.335, Grey, Panels);
	}

	// Pedestal, front to back.
	const double CduW = 0.146, CduH = 0.20;
	if (b777)
	{
		// Forward aisle stand with the two CDUs and the lower display between them.
		Stand(K, E, 0.78, 0.56, 0.62, -0.66, -0.79, Floor, Grey * 0.8f);
		const FFace Fwd = StandTop(E, 0.78, 0.56, -0.66, -0.79);
		Fwd.Rect(K.Body, -0.31, -0.13, 0.31, 0.13, 0.001, Grey);
		K.Display(Fwd, 0, 0, Case, Pic, ECockpitDisplay::Lower);
		Cdu(K, Fwd, -0.2, 0, CduW, CduH);
		Cdu(K, Fwd, 0.2, 0, CduW, CduH);
		Stand(K, E, 0.56, 0.20, 0.50, -0.70, -0.70, Floor, Grey * 0.8f);
		Stand(K, E, 0.20, -0.40, 0.50, -0.70, -0.70, Floor, Grey * 0.8f);
		const FFace Aft = StandTop(E, 0.20, -0.40, -0.70, -0.70);
		PanelGrid(K, Aft, -0.24, -0.29, 0.24, 0.29, 3, 3, Grey, 601);
		for (const double S : { -1.0, 1.0 })
		{
			// The cursor control devices with their palm rests.
			K.Body.Box(E(0.28, C + S * 0.24 - 0.05, -0.70), E(0.16, C + S * 0.24 + 0.05, -0.65), Grey * 0.6f);
			K.Light(StandTop(E, 0.28, 0.16, -0.65, -0.65), S * 0.24, 0.02, 0.06, 0.05, 0.001, Bezel * 2.0f);
			// Alternate pitch trim levers.
			K.Body.Box(E(0.42, C + S * 0.22 - 0.008, -0.70), E(0.40, C + S * 0.22 + 0.008, -0.64), Knob * 0.4f);
		}
	}
	else
	{
		Stand(K, E, 0.745, 0.55, 0.515, -0.63, -0.74, Floor, Grey * 0.8f);
		const FFace Fwd = StandTop(E, 0.745, 0.55, -0.63, -0.74);
		Cdu(K, Fwd, -0.13, 0, CduW, CduH);
		Cdu(K, Fwd, 0.13, 0, CduW, CduH);
		Stand(K, E, 0.55, 0.235, 0.40, -0.70, -0.70, Floor, Grey * 0.8f);
		for (const double S : { -1.0, 1.0 })
		{
			TrimWheel(K, E(0.40, C + S * 0.215, -0.69), 0.228, 0.03);
			K.Body.Box(E(0.29, C + S * 0.04 - 0.006, -0.70), E(0.25, C + S * 0.04 + 0.006, -0.64), Knob * 0.3f);   // start levers
		}
		K.Body.Box(E(0.31, C - 0.15 - 0.02, -0.70), E(0.29, C - 0.15 + 0.02, -0.66), Red * 0.4f);            // parking brake
		K.Label(FFace::Flat(E(0.27, C - 0.15, -0.699)), 0, 0, TEXT("PARK BRAKE"), 0.008);
		K.Label(FFace::Flat(E(0.27, C, -0.699)), 0, 0, TEXT("START"), 0.008);
		Stand(K, E, 0.235, 0.157, 0.265, -0.73, -0.73, Floor, Grey * 0.8f);
		PanelGrid(K, StandTop(E, 0.235, 0.157, -0.73, -0.73), -0.13, -0.037, 0.13, 0.037, 3, 1, Grey, 611);
		Stand(K, E, 0.157, -0.333, 0.455, -0.73, -0.695, Floor, Grey * 0.8f);
		PanelGrid(K, StandTop(E, 0.157, -0.333, -0.73, -0.695), -0.225, -0.24, 0.225, 0.24, 3, 3, Grey, 621);
	}
	// Thrust levers (with the reverse levers on their fronts), speedbrake on the left, flaps on the right.
	const double LeverX = b777 ? 0.42 : 0.40, StandZ = -0.70;
	for (const double S : { -1.0, 1.0 })
	{
		const EPart P = S < 0 ? UCockpitComponent::Throttle1 : UCockpitComponent::Throttle2;
		const FVector At = E(LeverX, C + S * (b777 ? 0.05 : 0.04), StandZ);
		Lever(K, P, At, b777 ? 0.20 : 0.185, FVector(0.03, 0.05, 0.03), Knob * 0.9f);
		K.Body.Box(At + FVector(-0.06, -0.003, 0), At + FVector(-0.05, 0.003, 0.11), Knob * 0.3f);   // reverse lever
		K.Body.Quad(E(LeverX + 0.1, C + S * 0.04 - 0.004, StandZ + 0.001), E(LeverX - 0.1, C + S * 0.04 - 0.004, StandZ + 0.001),
			E(LeverX - 0.1, C + S * 0.04 + 0.004, StandZ + 0.001), E(LeverX + 0.1, C + S * 0.04 + 0.004, StandZ + 0.001), FVector(0, 0, 1), Bezel);
		if (b777)
		{
			// Fuel control switches behind the thrust levers.
			K.Body.Box(E(0.26, C + S * 0.05 - 0.008, StandZ), E(0.24, C + S * 0.05 + 0.008, StandZ + 0.05), Red * 0.5f);
		}
		K.Label(FFace::Flat(E(LeverX - 0.11, C + S * (b777 ? 0.05 : 0.04), StandZ + 0.002)), 0, 0, S < 0 ? TEXT("1") : TEXT("2"), 0.012);
	}
	const double SideU = b777 ? 0.20 : 0.15;
	Lever(K, UCockpitComponent::Speedbrake, E(b777 ? 0.45 : 0.45, C - SideU, StandZ), 0.15, FVector(0.015, 0.025, 0.02), Knob * 0.3f);
	Lever(K, UCockpitComponent::Flaps, E(LeverX, C + SideU, StandZ), 0.11, FVector(0.03, 0.04, 0.025), Knob);
	K.Label(FFace::Flat(E(LeverX - 0.08, C + SideU, StandZ + 0.002)), 0, 0, TEXT("FLAPS"), 0.01);
	K.Label(FFace::Flat(E(0.37, C - SideU, StandZ + 0.002)), 0, 0, TEXT("SPEED BRAKE"), 0.008);
	if (b777)
	{
		K.Label(FFace::Flat(E(0.22, C, StandZ + 0.002)), 0, 0, TEXT("FUEL CONTROL"), 0.008);
	}

	// Columns, yokes, pedals, tillers and seats for both pilots.
	for (const double S : { 0.0, 1.0 })
	{
		const double Y = S * 2 * C;
		// The hub sits low enough that the yoke's top bar hides only the bottom of the PFD and ND,
		// as it does from the seat.
		BoeingYoke(K, S == 0, E(b777 ? 0.52 : 0.49, Y, Floor), E(b777 ? 0.55 : 0.53, Y, -0.48), b777 ? 0.38 : 0.345, b777 ? 0.29 : 0.26, 0.195);
		Pedals(K, S == 0, E(b777 ? 0.90 : 0.85, Y, -0.94), 0.16, 0.15, 0.23);
		Seat(K, E, Y, -0.10, -0.70, 0.5, 0.10, Tan * 0.6f);
		if (b777 || S == 0)
		{
			const double Out = (S == 0 ? -1.0 : 1.0) * (b777 ? 0.45 : 0.42);
			K.Body.Box(E(0.46, Y + Out - 0.06, -0.39), E(0.34, Y + Out + 0.06, -0.37), Glare);   // tiller
		}
		if (b777)
		{
			// Side consoles under the side windows.
			const double Out = (S == 0 ? -1.0 : 1.0);
			K.Body.Box(E(0.55, Y + Out * 0.42, Floor), E(-0.45, Y + Out * 0.72, -0.50), Grey * 0.8f);
		}
	}
	AftWall(K, E, b777 ? -1.4 : -0.575, Floor);
}

namespace
{

/** One control in a panel's spec: its kind letter, its name and what it does. */
struct FItem
{
	TCHAR Kind = TEXT('.');
	FString Name, Does;
};

/**
 * Parses a panel's spec: rows split by '|', controls by ';', each a kind letter, the name, a colon and
 * what it does, as in "L APU: APU selector, OFF, ON or START". A lone '.' is a gap.
 */
TArray<TArray<FItem>> ParseRows(const TCHAR* Rows)
{
	TArray<TArray<FItem>> Out;
	TArray<FString> Lines;
	FString(Rows).ParseIntoArray(Lines, TEXT("|"));
	for (const FString& Line : Lines)
	{
		TArray<FString> Parts;
		Line.ParseIntoArray(Parts, TEXT(";"));
		TArray<FItem>& Row = Out.AddDefaulted_GetRef();
		for (FString Part : Parts)
		{
			Part.TrimStartAndEndInline();
			FItem I;
			if (!Part.IsEmpty())
			{
				I.Kind = Part[0];
				const FString Rest = Part.Mid(1).TrimStart();
				if (!Rest.Split(TEXT(":"), &I.Name, &I.Does))
				{
					I.Name = Rest;
				}
				I.Name.TrimStartAndEndInline();
				I.Does.TrimStartAndEndInline();
			}
			Row.Add(I);
		}
	}
	return Out;
}

ECockpitControl KindOf(TCHAR K)
{
	switch (K)
	{
	case 'K':
	case 'L': return ECockpitControl::Knob;
	case 'T': return ECockpitControl::Toggle;
	case 'G': return ECockpitControl::Guarded;
	case 'H': return ECockpitControl::FireHandle;
	case 'Y': return ECockpitControl::Toggle;
	default: return ECockpitControl::Button;
	}
}

/**
 * A sub-panel: a raised block titled Name, filled row by row from its spec (see ParseRows). P is a
 * square push button with its legend, K a rotary knob, L a light knob (whose pointer turns), Y a light switch (whose lever flips), T a toggle switch, G a guarded switch under a
 * red cover, H a fire handle and D a small readout window. Each control's name is printed under it,
 * and every control but a readout is tagged as interactive with what it does.
 */
void SubPanel(const FCockpitKit& K, const FFace& F, double U0, double V0, double U1, double V1, const TCHAR* Name, const TCHAR* Rows, const FLinearColor& Col = Tan777)
{
	F.Block(K.Body, U0, V0, U1, V1, 0.006, Col);
	const FFace Top { F.P(0, 0, 0.006), F.Right, F.Up, F.Normal };
	{
		// A quarter-turn fastener in each corner, a slotted steel head as on every real panel.
		const FMatScope M(K.Body, ECockpitMat::Metal);
		const double In = 0.0065;
		for (const FVector2D& C : { FVector2D(U0 + In, V0 + In), FVector2D(U1 - In, V0 + In), FVector2D(U0 + In, V1 - In), FVector2D(U1 - In, V1 - In) })
		{
			K.Body.Disc(Top.P(C.X, C.Y, 0.0006), Top.Normal, 0.0032, FLinearColor(0.12f, 0.115f, 0.11f), 10);
			Top.Rect(K.Body, C.X - 0.0026, C.Y - 0.0004, C.X + 0.0026, C.Y + 0.0004, 0.0008, FLinearColor(0.01f, 0.01f, 0.01f));
		}
	}
	const double TitleH = FMath::Clamp((V1 - V0) * 0.1, 0.005, 0.009);
	K.Label(Top, (U0 + U1) / 2, V1 - TitleH, Name, TitleH * 0.85, 0.0005);
	const TArray<TArray<FItem>> Lines = ParseRows(Rows);
	const double TopV = V1 - TitleH * 2.0, H = (TopV - V0) / FMath::Max(1, Lines.Num());
	for (int32 R = 0; R < Lines.Num(); ++R)
	{
		const double W = (U1 - U0) / FMath::Max(1, Lines[R].Num());
		for (int32 Q = 0; Q < Lines[R].Num(); ++Q)
		{
			const FItem& I = Lines[R][Q];
			if (I.Kind == '.')
			{
				continue;
			}
			// The control a little above the middle of its cell, its name under it.
			const double U = U0 + (Q + 0.5) * W, S = FMath::Min(FMath::Min(W, H), 0.045), V = TopV - (R + 0.5) * H + S * 0.12;
			const double LabelH = FMath::Min(0.0042, W * 1.7 / FMath::Max(6, I.Name.Len()));
			K.Label(Top, U, V - S * 0.45, *I.Name, LabelH, 0.0005);
			switch (I.Kind)
			{
			case 'P':
			{
				// A switch-light: a low dark bezel on the panel, the square cap standing a few
				// millimetres proud of it with its two legend windows inset in a dark glass face.
				const FMatScope M(K.Body, ECockpitMat::Rubber);
				Top.Block(K.Body, U - S * 0.3, V - S * 0.3, U + S * 0.3, V + S * 0.3, 0.0015, Bezel * 2.0f);
				Top.Block(K.Body, U - S * 0.25, V - S * 0.25, U + S * 0.25, V + S * 0.25, 0.0055, Bezel);
				K.Light(Top, U, V - S * 0.1, S * 0.36, S * 0.13, 0.0057, Unlit);
				K.Light(Top, U, V + S * 0.1, S * 0.36, S * 0.13, 0.0057, Unlit);
				break;
			}
			case 'K':
				K.Dial(Top, U, V, S * 0.2, Cream);
				break;
			case 'L':
				// A light knob: no printed index, its pointer is a part that turns with the setting.
				K.Dial(Top, U, V, S * 0.2, Cream, false);
				break;
			case 'T':
			{
				// A toggle: a round nut on the panel and a tapered steel bat leaning up from it.
				const FMatScope M(K.Body, ECockpitMat::Metal);
				K.Body.Rod(Top.P(U, V, 0.0), Top.P(U, V, 0.003), S * 0.1, Steel777 * 0.7f, 12);
				K.Body.Tube(Top.P(U, V, 0.003), Top.P(U, V + S * 0.12, 0.017), 0.0022, 0.0016, Steel777, 8);
				break;
			}
			case 'Y':
				// A light switch: only its base here, its lever is a part that flips with the switch.
				Top.Block(K.Body, U - S * 0.11, V - S * 0.11, U + S * 0.11, V + S * 0.11, 0.003, Bezel);
				break;
			case 'G':
			{
				// A guarded switch-light: the dark cap under a red hinged guard open at the bottom.
				const FMatScope M(K.Body, ECockpitMat::Rubber);
				Top.Block(K.Body, U - S * 0.28, V - S * 0.3, U + S * 0.28, V + S * 0.3, 0.0015, Bezel * 2.0f);
				Top.Block(K.Body, U - S * 0.2, V - S * 0.22, U + S * 0.2, V + S * 0.22, 0.005, Bezel);
				K.Light(Top, U, V, S * 0.3, S * 0.14, 0.0052, Unlit);
				K.Body.Mat = ECockpitMat::Paint;
				const FLinearColor Gd(0.085f, 0.008f, 0.006f);   // a deep red, darker than the lit warning red
				Top.Block(K.Body, U - S * 0.28, V - S * 0.3, U - S * 0.24, V + S * 0.3, 0.012, Gd);
				Top.Block(K.Body, U + S * 0.24, V - S * 0.3, U + S * 0.28, V + S * 0.3, 0.012, Gd);
				Top.Block(K.Body, U - S * 0.28, V + S * 0.26, U + S * 0.28, V + S * 0.3, 0.012, Gd);
				const FFace Lid { Top.P(0, 0, 0.012), Top.Right, Top.Up, Top.Normal };
				Lid.Rect(K.Body, U - S * 0.28, V - S * 0.1, U + S * 0.28, V + S * 0.3, 0.002, Gd);
				break;
			}
			case 'H':
			{
				// A fire handle: a T grip on a short stem out of its slot, the warning light in the grip.
				const FMatScope M(K.Body, ECockpitMat::Rubber);
				Top.Block(K.Body, U - S * 0.36, V - S * 0.08, U + S * 0.36, V + S * 0.08, 0.002, Bezel);
				K.Body.Mat = ECockpitMat::Metal;
				K.Body.Rod(Top.P(U, V, 0.0), Top.P(U, V, 0.02), S * 0.06, Steel777 * 0.6f, 10);
				K.Body.Mat = ECockpitMat::Paint;
				Top.Block(K.Body, U - S * 0.36, V - S * 0.13, U + S * 0.36, V + S * 0.13, 0.032, Cream * 0.8f);
				K.Light(Top, U, V, S * 0.32, S * 0.13, 0.0322, Red * 0.08f);
				break;
			}
			case 'D':
				Top.Block(K.Body, U - S * 0.45, V - S * 0.2, U + S * 0.45, V + S * 0.2, 0.002, Bezel);
				K.Light(Top, U, V, S * 0.7, S * 0.12, 0.0025, Amber * 0.08f);
				break;
			default:
				break;
			}
			if (I.Kind != 'D')
			{
				K.Control(Name, I.Name, KindOf(I.Kind), Top.P(U, V, 0.01), S * 0.3, I.Does, Top.Normal, Top.Up);
			}
		}
	}
}


/**
 * Push buttons with their legends on the caps, Cols to a row on face F from the top-left corner
 * (U0, V1), from a one-row spec (see ParseRows), each tagged as a control of Panel.
 */
void ButtonGrid(const FCockpitKit& K, const FFace& F, const TCHAR* Panel, double U0, double V1, int32 Cols, double Pitch, const TCHAR* Items)
{
	const TArray<TArray<FItem>> Rows = ParseRows(Items);
	if (Rows.IsEmpty())
	{
		return;
	}
	for (int32 I = 0; I < Rows[0].Num(); ++I)
	{
		const FItem& It = Rows[0][I];
		if (It.Kind == '.')
		{
			continue;
		}
		const double U = U0 + (I % Cols + 0.5) * Pitch, V = V1 - (I / Cols + 0.5) * Pitch * 0.8;
		F.Block(K.Body, U - Pitch * 0.4, V - Pitch * 0.3, U + Pitch * 0.4, V + Pitch * 0.3, 0.006, Bezel);
		K.Label(F, U, V, *It.Name, FMath::Min(Pitch * 0.16, Pitch * 1.3 / FMath::Max(5, It.Name.Len())), 0.0065);
		K.Control(Panel, It.Name, ECockpitControl::Button, F.P(U, V, 0.006), Pitch * 0.4, It.Does);
	}
}

/** The 777's EFIS control panel: minimums and barometric knobs, the ND mode and range knobs, VOR/ADF switches and the map buttons. */
void Efis777(const FCockpitKit& K, const FFace& G, double U, double W, double H, const TCHAR* Panel)
{
	G.Block(K.Body, U - W / 2, -H / 2, U + W / 2, H / 2, 0.03, Mcp777);
	const FFace Front { G.P(0, 0, 0.03), G.Right, G.Up, G.Normal };
	struct FKnob { const TCHAR* Name; const TCHAR* Does; };
	const FKnob Knobs[] = {
		{ TEXT("MINS"), TEXT("sets the decision height or altitude; outer ring picks RADIO or BARO, push resets") },
		{ TEXT("BARO"), TEXT("sets the altimeter setting; outer ring picks IN or HPA, push selects STD") },
		{ TEXT("MODE"), TEXT("navigation display mode, APP, VOR, MAP, PLN, APP CTR, VOR CTR or MAP CTR") },
		{ TEXT("RANGE"), TEXT("navigation display range, 10 to 640 nm; push for TFC") } };
	for (int32 I = 0; I < 4; ++I)
	{
		const double Ku = U + (I % 2 ? 0.03 : -0.03), Kv = I < 2 ? 0.016 : -0.012;
		K.Dial(Front, Ku, Kv, 0.0095, Bezel);
		K.Label(Front, Ku, Kv + 0.015, Knobs[I].Name, 0.004);
		K.Control(Panel, Knobs[I].Name, ECockpitControl::Knob, Front.P(Ku, Kv, 0.01), 0.012, Knobs[I].Does);
	}
	for (const double S : { -1.0, 1.0 })
	{
		const double Su = U + S * 0.051;
		Front.Block(K.Body, Su - 0.002, 0.0, Su + 0.002, 0.008, 0.012, Knob * 0.6f);
		K.Label(Front, Su, -0.006, S < 0 ? TEXT("VOR L") : TEXT("VOR R"), 0.0028);
		K.Control(Panel, S < 0 ? TEXT("VOR/ADF L") : TEXT("VOR/ADF R"), ECockpitControl::Toggle, Front.P(Su, 0.004, 0.01), 0.008,
			TEXT("bearing pointer on the navigation display, VOR, OFF or ADF"));
	}
	ButtonGrid(K, Front, Panel, U - W / 2 + 0.006, -H / 2 + 0.017, 7, (W - 0.012) / 7,
		TEXT("P WXR: weather radar on the ND;P STA: VORs and NDBs;P WPT: waypoints off the route;P ARPT: airports;P DATA: the route's altitudes and times;P POS: radials from the nearest VORs;P TERR: terrain on the ND"));
}

/** A clock: a flat round case with a dark dial and white hour marks. */
void Clock(const FCockpitKit& K, const FFace& F, double U, double V, double R)
{
	constexpr int32 Sides = 24;
	for (int32 I = 0; I < Sides; ++I)
	{
		const double A0 = 2 * PI * I / Sides, A1 = 2 * PI * (I + 1) / Sides;
		auto P = [&](double Rr, double A, double Out) { return F.P(U + Rr * FMath::Cos(A), V + Rr * FMath::Sin(A), Out); };
		K.Body.Quad(P(R, A0, 0.012), P(R, A1, 0.012), P(R * 0.86, A1, 0.012), P(R * 0.86, A0, 0.012), F.Normal, Bezel * 3.0f);
		K.Body.Tri(F.P(U, V, 0.01), P(R * 0.86, A0, 0.01), P(R * 0.86, A1, 0.01), F.Normal, F.Normal, F.Normal, Bezel);
		K.Body.Quad(P(R, A0, 0), P(R, A1, 0), P(R, A1, 0.012), P(R, A0, 0.012), F.Right * FMath::Cos(A0) + F.Up * FMath::Sin(A0), Bezel * 2.0f);
		if (I % 2 == 0)
		{
			K.Light(F, U + R * 0.75 * FMath::Cos(A0), V + R * 0.75 * FMath::Sin(A0), 0.003, 0.003, 0.0105, White * 0.5f);
		}
	}
}

/** A thrust or flap lever standing on the control stand, its grip KnobSize, as part P. */
void Lever777(const FCockpitKit& K, EPart P, const FVector& Pivot, double Height, const FVector& KnobSize, const FLinearColor& KnobCol)
{
	// A satin metal arm rising from the slot and curving back towards the pilots at the top, as
	// the real levers do, with a round grip across it (KnobSize: depth, width, height).
	FDeck* D = K.Pivot(P, Pivot);
	D->Mat = ECockpitMat::Metal;
	const FVector Top = Pivot + FVector(0.03, 0, Height);
	const FVector Arm[] = { Pivot, Pivot + FVector(0.0, 0, Height * 0.45), Pivot + FVector(0.012, 0, Height * 0.8), Top };
	D->Path(Arm, 0.0065, FLinearColor(0.16f, 0.16f, 0.17f));
	D->Mat = ECockpitMat::Rubber;
	const double R = FMath::Min(KnobSize.X, KnobSize.Z) / 2;
	D->Rod(Top + FVector(0, -KnobSize.Y / 2, 0), Top + FVector(0, KnobSize.Y / 2, 0), R, KnobCol, 16);
	// A collar where the arm meets the grip.
	D->Rod(Top - FVector(0, 0, R * 1.6), Top - FVector(0, 0, R * 0.5), 0.0095, FLinearColor(0.1f, 0.1f, 0.11f), 12);
}
}

/**
 * The 777's aft flight deck, from photos of 777-200LR and -300ER decks: a full bulkhead across the
 * fuselage at X with the flight deck door on the centreline, the first observer's seat folded against
 * the wall right of it, a coat closet left of it with the crash axe, a flashlight and the halon
 * extinguisher, and the P6 circuit breaker panel on the right sidewall behind the first officer.
 */
static void AftWall777(const FCockpitKit& K, const FEye& E, double X, double Floor)
{
	const double C = E.C;
	const FVector Fwd(-1, 0, 0), Up(0, 0, 1), Right(0, 1, 0);
	const FLinearColor Wall = Tan777 * 0.9f, Frame = Hood777 * 1.6f, Seam(0.02f, 0.017f, 0.014f), AxeRed(0.45f, 0.03f, 0.02f), Steel(0.25f, 0.25f, 0.26f);
	double HalfW, Top, Bottom;
	K.Section(K.Spec.Eye.X - X, HalfW, Top, Bottom);
	const double Ceil = Top - K.Spec.Eye.Z, Low = Bottom - K.Spec.Eye.Z;
	// The bulkhead, filling the fuselage's section (a superellipse a little inside the shell) so the
	// shell's dark end no longer shows round a narrow door.
	{
		const double Mid = (Ceil + Low) / 2, H = (Ceil - Low) / 2 * 0.995, W = HalfW * 0.995;
		const int32 N = 64;
		const FVector Centre = E(X, C, Mid);
		for (int32 I = 0; I < N; ++I)
		{
			auto Pt = [&](int32 J)
			{
				const double A = 2 * PI * J / N, Sa = FMath::Sin(A), Ca = FMath::Cos(A);
				const double Y = W * FMath::Sign(Sa) * FMath::Pow(FMath::Abs(Sa), 2.0 / 3.0), Z = H * FMath::Sign(Ca) * FMath::Pow(FMath::Abs(Ca), 2.0 / 3.0);
				return E(X, C + Y, FMath::Max(Mid + Z, Floor));
			};
			K.Body.Tri(Centre, Pt(I), Pt(I + 1), Fwd, Fwd, Fwd, Wall);
		}
	}
	const double Xf = X + 0.004;   // just forward of the bulkhead
	auto Panel = [&](double Y0, double Y1, double Z0, double Z1, double Out, const FLinearColor& Col)
	{
		K.Body.Box(E(Xf + Out, C + Y0, Z0), E(Xf, C + Y1, Z1), Col);
	};
	// The door: 0.66 m by 1.86 m in a frame, two raised panels, the handle, the viewer, its lock light
	// and placard.
	const double Dw = 0.33, Dh = Floor + 1.86;
	Panel(-Dw - 0.05, -Dw, Floor, Dh + 0.05, 0.035, Frame);
	Panel(Dw, Dw + 0.05, Floor, Dh + 0.05, 0.035, Frame);
	Panel(-Dw - 0.05, Dw + 0.05, Dh, Dh + 0.05, 0.035, Frame);
	Panel(-Dw, Dw, Floor, Dh, 0.008, Tan777 * 0.7f);
	Panel(-Dw + 0.06, Dw - 0.06, Floor + 0.98, Dh - 0.07, 0.016, Tan777 * 0.78f);
	Panel(-Dw + 0.06, Dw - 0.06, Floor + 0.1, Floor + 0.88, 0.016, Tan777 * 0.78f);
	Panel(Dw - 0.1, Dw - 0.04, Floor + 0.95, Floor + 0.99, 0.06, Steel);   // the lever handle
	Panel(Dw - 0.065, Dw - 0.045, Floor + 0.9, Floor + 1.0, 0.04, Steel);
	Panel(-0.012, 0.012, Floor + 1.56, Floor + 1.584, 0.022, Bezel);       // viewer
	K.Light(FFace::Axes(E(Xf + 0.036, C, Floor + 1.75), Right, Up, E(0, C, 0)), Dw - 0.08, 0, 0.022, 0.012, 0.001, FLinearColor(0.1f, 0.6f, 0.15f));
	const FFace DoorFace = FFace::Axes(E(Xf + 0.017, C, Floor + 1.3), Right, Up, E(0, C, 0));
	K.Label(DoorFace, 0, 0.34, TEXT("FLIGHT DECK DOOR"), 0.014);
	K.Control(TEXT("AFT BULKHEAD"), TEXT("FLIGHT DECK DOOR"), ECockpitControl::Button, E(Xf + 0.03, C, Floor + 1.2), 0.12,
		TEXT("the reinforced door (the green light shows it locked and the panel on the aisle stand lets the crew in), LOCKED, AUTO or UNLOCKED"));
	// The first observer's seat, folded up against the wall right of the door: back cushion,
	// headrest, the folded pan and the shoulder harness.
	const double Os = 0.72;
	Panel(Os - 0.22, Os + 0.22, Floor + 0.55, Floor + 1.15, 0.07, SeatCol);
	Panel(Os - 0.13, Os + 0.13, Floor + 1.2, Floor + 1.42, 0.08, SeatCol);
	Panel(Os - 0.21, Os + 0.21, Floor + 0.12, Floor + 0.55, 0.12, SeatCol * 1.3f);
	for (const double S : { -1.0, 1.0 })
	{
		Panel(Os + S * 0.1 - 0.02, Os + S * 0.1 + 0.02, Floor + 0.6, Floor + 1.18, 0.075, Hood777 * 0.8f);
	}
	K.Body.Box(E(Xf + 0.15, C + Os - 0.25, Floor), E(Xf, C + Os + 0.25, Floor + 0.12), Steel * 0.5f);   // the seat's base
	K.Label(FFace::Axes(E(Xf + 0.125, C + Os, Floor + 0.33), Right, Up, E(0, C, 0)), 0, 0, TEXT("OBSERVER"), 0.01);
	// The coat closet left of the door, its door seams and latch, and the emergency kit on its face.
	const double Cy0 = -HalfW * 0.92, Cy1 = -Dw - 0.08, Cd = 0.42, Ct = FMath::Min(Ceil - 0.12, Floor + 1.95);
	K.Body.Box(E(Xf + Cd, C + Cy0, Floor), E(Xf, C + Cy1, Ct), Tan777 * 0.82f);
	const double Fx = Xf + Cd + 0.002;
	const FFace Closet = FFace::Axes(E(Fx, C + (Cy0 + Cy1) / 2, (Floor + Ct) / 2), Right, Up, E(0, C, 0));
	const double Cw = (Cy1 - Cy0) / 2, Chh = (Ct - Floor) / 2;
	Closet.Rect(K.Body, -Cw + 0.02, -Chh + 0.02, Cw - 0.02, -Chh + 0.024, 0, Seam);
	Closet.Rect(K.Body, -Cw + 0.02, Chh - 0.024, Cw - 0.02, Chh - 0.02, 0, Seam);
	Closet.Rect(K.Body, -Cw + 0.02, -Chh + 0.02, -Cw + 0.024, Chh - 0.02, 0, Seam);
	Closet.Rect(K.Body, Cw - 0.024, -Chh + 0.02, Cw - 0.02, Chh - 0.02, 0, Seam);
	Closet.Block(K.Body, Cw - 0.07, 0.0, Cw - 0.05, 0.12, 0.02, Steel);
	// Crash axe: red handle, grey head, in two clips.
	Closet.Block(K.Body, -Cw + 0.08, -0.25, -Cw + 0.11, 0.2, 0.025, AxeRed);
	Closet.Block(K.Body, -Cw + 0.05, 0.2, -Cw + 0.16, 0.26, 0.02, Steel);
	K.Label(Closet, -Cw + 0.1, -0.31, TEXT("CRASH AXE"), 0.009);
	// Flashlight in its holder.
	Closet.Block(K.Body, -0.03, 0.3, 0.03, 0.36, 0.03, Bezel);
	Closet.Block(K.Body, -0.022, 0.14, 0.022, 0.3, 0.045, Steel * 0.6f);
	K.Label(Closet, 0, 0.39, TEXT("FLASHLIGHT"), 0.009);
	// The halon extinguisher in its bracket, low on the closet.
	K.Body.Tube(E(Fx + 0.07, C + (Cy0 + Cy1) / 2, Floor + 0.12), E(Fx + 0.07, C + (Cy0 + Cy1) / 2, Floor + 0.52), 0.055, 0.055, AxeRed, 12);
	K.Body.Tube(E(Fx + 0.07, C + (Cy0 + Cy1) / 2, Floor + 0.52), E(Fx + 0.07, C + (Cy0 + Cy1) / 2, Floor + 0.6), 0.025, 0.02, Bezel, 8);
	Closet.Block(K.Body, -0.08, -Chh + 0.17, 0.08, -Chh + 0.2, 0.02, Steel * 0.5f);
	K.Label(Closet, 0, -Chh + 0.66, TEXT("HALON"), 0.012);
	K.Control(TEXT("AFT BULKHEAD"), TEXT("FIRE EXTINGUISHER"), ECockpitControl::Button, E(Fx + 0.07, C + (Cy0 + Cy1) / 2, Floor + 0.35), 0.08,
		TEXT("halon bottle for a fire on the flight deck"));
	// P6, on the right sidewall behind the first officer: a tall panel of breakers facing inboard.
	{
		const double Py = HalfW * 0.8, Px0 = X + 0.08, Px1 = X + 0.68, Pz0 = Floor + 0.32, Pz1 = Floor + 1.52;
		K.Body.Box(E(Px1, C + Py, Pz0), E(Px0, C + Py + 0.15, Pz1), Tan777 * 0.7f);
		const FFace F = FFace::Axes(E((Px0 + Px1) / 2, C + Py - 0.001, (Pz0 + Pz1) / 2), FVector(1, 0, 0), Up, E(0, C, 0));
		const double Hw = (Px1 - Px0) / 2, Hh = (Pz1 - Pz0) / 2;
		K.Label(F, 0, Hh - 0.03, TEXT("P6  MAIN POWER DISTRIBUTION"), 0.012);
		const TCHAR* Groups[3] = { TEXT("AC BUS L"), TEXT("AC BUS R"), TEXT("DC  STANDBY") };
		const double Pitch = 0.0175;
		for (int32 G = 0; G < 3; ++G)
		{
			const double Vt = Hh - 0.07 - G * (2 * Hh - 0.09) / 3;
			K.Label(F, 0, Vt, Groups[G], 0.009);
			const int32 Cols = 28, Rows = 11;
			const double U0 = -0.5 * (Cols - 1) * Pitch;
			F.Rect(K.Body, U0 - 0.01, Vt - 0.022 - Rows * Pitch, -U0 + 0.01, Vt - 0.014, -0.001, Tan777 * 0.5f);
			for (int32 R = 0; R < Rows; ++R)
			{
				for (int32 Cc = 0; Cc < Cols; ++Cc)
				{
					const double U = U0 + Cc * Pitch, V = Vt - 0.03 - R * Pitch;
					F.Rect(K.Body, U - 0.0055, V - 0.0055, U + 0.0055, V + 0.0055, 0.0005, FLinearColor(0.5f, 0.5f, 0.48f));
					F.Block(K.Body, U - 0.0036, V - 0.0036, U + 0.0036, V + 0.0036, 0.011, FLinearColor(0.02f, 0.02f, 0.022f));
				}
			}
		}
		K.Control(TEXT("P6 CIRCUIT BREAKERS"), TEXT("P6 BREAKERS"), ECockpitControl::Button, E((Px0 + Px1) / 2, C + Py, (Pz0 + Pz1) / 2), 0.25,
			TEXT("the main power distribution panel's breakers: AC buses and DC standby, all in"));
	}
}

void BuildB777Deck(const FCockpitKit& K)
{
	// Laid out from docs/research/cockpit-boeing.md (section 2) and photos of 777-200LR and -300ER
	// flight decks. The heights follow from two facts: the pilot sees about 21 degrees down over the
	// glareshield, and the main panel's bottom is about 0.48 m above the floor.
	const double C = FMath::Abs(K.Spec.Eye.Y);
	const FEye E { K, C };
	const double Floor = -1.13;
	auto Flat = [&](double X, double U, double Z) { return FFace::Flat(E(X, C + U, Z)); };

	// Main panel, leaning back 19 degrees, the five displays in one row at about 30 degrees down.
	const double DuZ = -0.47, Lean = 19.0, FaceX = 0.80;
	const FFace Mip = FFace::Panel(E(FaceX, C, DuZ), Lean);
	Mip.Rect(K.Body, -0.93, -0.19, 0.93, 0.22, 0.0, Tan777);
	Mip.Rect(K.Body, -0.93, -0.19, 0.93, -0.142, 0.001, Tan777 * 0.85f);   // the strip under the displays
	const double Case = 0.203, Pic = 0.17;
	struct FDu { double U; ECockpitDisplay Which; };
	const FDu Dus[] = { { -0.585, ECockpitDisplay::Pfd }, { -0.355, ECockpitDisplay::Nd }, { 0, ECockpitDisplay::Eicas },
		{ 0.355, ECockpitDisplay::NdR }, { 0.585, ECockpitDisplay::Pfd } };
	for (const FDu& D : Dus)
	{
		// Each display sits in a raised tan frame, a little deeper at the bottom.
		Mip.Block(K.Body, D.U - 0.112, -0.125, D.U + 0.112, 0.112, 0.006, Tan777 * 1.1f);
		K.Display(FFace { Mip.P(0, 0, 0.006), Mip.Right, Mip.Up, Mip.Normal }, D.U, 0, Case, Pic, D.Which);
	}
	const FFace Face { Mip.P(0, 0, 0.004), Mip.Right, Mip.Up, Mip.Normal };
	for (const double S : { -1.0, 1.0 })
	{
		// Clock outboard of the PFD, and the inboard display selector under the ND.
		const TCHAR* Side = S < 0 ? TEXT("CAPTAIN PANEL") : TEXT("FIRST OFFICER PANEL");
		Clock(K, Face, S * 0.775, 0.02, 0.04);
		K.Control(Side, TEXT("CLOCK CHR"), ECockpitControl::Button, Face.P(S * 0.775, 0.02, 0.012), 0.04, TEXT("starts, stops and resets the chronograph; ET and date buttons round the dial"));
		K.Dial(Face, S * 0.355, -0.162, 0.012);
		K.Label(Face, S * 0.355 - 0.06, -0.162, TEXT("INBOARD DSPL"), 0.006);
		K.Control(Side, TEXT("INBOARD DSPL"), ECockpitControl::Knob, Face.P(S * 0.355, -0.162, 0.014), 0.014, TEXT("picks what the inboard display shows, ND, NAV, MFD or EICAS"));
		ButtonGrid(K, Face, Side, S * 0.585 - 0.07, -0.153, 4, 0.035,
			TEXT("P AIR DATA ATT: switches to the alternate air data and attitude source;P NAV SOURCE: switches the navigation source;P FMC SEL: picks the left or right FMC;P DSPL CTRL: switches display control to the alternate source"));
	}
	K.Label(Face, 0, -0.165, TEXT("BOEING 777"), 0.014, 0.001, FColor(205, 200, 185));
	// Captain-side centre column: the standby display (ISFD) under a blank cover.
	Face.Block(K.Body, -0.223, 0.05, -0.133, 0.11, 0.008, Tan777 * 1.1f);
	Face.Block(K.Body, -0.226, -0.085, -0.13, 0.035, 0.01, Bezel * 2.0f);
	// Its picture, drawn like the other screens but powered from the battery.
	K.Screens[int32(ECockpitDisplay::Standby)].Quad(Face.P(-0.213, 0.0125, 0.0105), Face.P(-0.143, 0.0125, 0.0105), Face.P(-0.143, -0.0575, 0.0105), Face.P(-0.213, -0.0575, 0.0105),
		Face.Normal, FLinearColor::White);
	K.Dial(Face, -0.215, -0.074, 0.006);
	K.Control(TEXT("STANDBY"), TEXT("ISFD BARO"), ECockpitControl::Knob, Face.P(-0.215, -0.074, 0.01), 0.01, TEXT("sets the standby display's altimeter setting; push for STD"));
	// First-officer-side centre column: ground proximity buttons, the gear lever and the autobrake.
	{
		ButtonGrid(K, Face, TEXT("GND PROX"), 0.123, 0.098, 3, 0.037,
			TEXT("P FLAP OVRD: silences the too low flaps alert;P GEAR OVRD: silences the too low gear alert;P TERR OVRD: turns off the look-ahead terrain alerts;P ALTN GEAR: lowers the gear by the alternate system;P HDG REF: heading reference, NORM or TRUE;P G/S INHB: silences the below glideslope alert"));
	}
	const double GearU = 0.20, GearV = -0.02;
	Face.Rect(K.Body, GearU - 0.012, GearV - 0.06, GearU + 0.012, GearV + 0.06, 0.001, Bezel);
	K.Label(Face, GearU - 0.04, GearV + 0.04, TEXT("UP"), 0.007);
	K.Label(Face, GearU - 0.04, GearV - 0.04, TEXT("DN"), 0.007);
	K.Label(Face, GearU, GearV + 0.072, TEXT("LANDING GEAR"), 0.0055);
	{
		const FVector At = Face.P(GearU, GearV, 0.0);
		FDeck* G = K.Pivot(UCockpitComponent::Gear, At);
		G->Mat = ECockpitMat::Metal;
		G->Rod(At, At + FVector(0.08, 0, 0), 0.0065, Knob * 0.5f, 12);
		G->Mat = ECockpitMat::Rubber;
		G->Rod(At + FVector(0.072, 0, 0), At + FVector(0.1, 0, 0), 0.026, FLinearColor(0.6f, 0.6f, 0.58f), 20);   // the wheel-shaped knob
		G->Rod(At + FVector(0.1, 0, 0), At + FVector(0.103, 0, 0), 0.018, FLinearColor(0.5f, 0.5f, 0.48f), 20);
		K.Control(TEXT("CENTER PANEL"), TEXT("LANDING GEAR"), ECockpitControl::Lever, At + FVector(0.085, 0, 0), 0.04, TEXT("raises or lowers the landing gear, UP or DN"));
	}
	K.Dial(Face, 0.145, -0.1, 0.016);
	K.Label(Face, 0.145, -0.075, TEXT("AUTOBRAKE"), 0.0055);
	K.Control(TEXT("CENTER PANEL"), TEXT("AUTOBRAKE"), ECockpitControl::Knob, Face.P(0.145, -0.1, 0.02), 0.02, TEXT("autobrake setting, RTO, OFF, DISARM, 1, 2, 3, 4 or MAX AUTO"));

	// Glareshield: a dark hood whose top runs down to the windshield at about 21 degrees under the
	// eye, its face carrying the 717 mm strip of EFIS panel, MCP, display select panel and EFIS
	// panel, with the master WARNING and CAUTION lights at the outboard ends.
	const double GX = 0.60, GTop = -0.19, GBot = -0.28, GFwdX = 1.3, GFwdZ = -0.51, PanelTopX = FaceX + 0.22 * FMath::Sin(FMath::DegreesToRadians(Lean));
	auto HoodHalfW = [&](double X, double Z)
	{
		double W, Top, Bottom;
		K.Section(K.Spec.Eye.X - X, W, Top, Bottom);
		const double Mid = (Top + Bottom) / 2, H = (Top - Bottom) / 2, Zm = K.Spec.Eye.Z + Z;
		return FMath::Min(0.95, W * FMath::Sqrt(FMath::Max(0.0, 1.0 - FMath::Square((Zm - Mid) / H))) - 0.03);
	};
	const double Wa = HoodHalfW(GX, GTop), Wf = HoodHalfW(GFwdX, GFwdZ);
	{
		// The hood in profile: the painted face up to a padded nose that rolls over in a quarter
		// round into the anti-glare top, which runs down to the windshield. Extruded across the
		// deck in strips, its width following the fuselage from the face to the windshield.
		// The brow overhangs the face by Brow, as the real hood shades the MCP under its lip: up the
		// face to its top, out along the brow's underside just clear of the MCP, then up its front
		// and rolling over in a quarter round into the anti-glare top, BrowH above the face's top.
		const double Rn = 0.02, Brow = 0.045, BrowH = 0.028;
		const double Bx = GX - Brow, Zu = GTop, Zt = GTop + BrowH;
		TArray<FVector2D> Prof;   // (x forward, z up) from the eye
		TArray<FVector2D> Nrm;    // the profile's outward normal at each point
		Prof.Add({ GX, GBot });
		Nrm.Add({ -1, 0 });
		Prof.Add({ GX, Zu });
		Nrm.Add({ -1, 0 });
		Prof.Add({ GX, Zu });
		Nrm.Add({ 0, -1 });
		Prof.Add({ Bx + 0.006, Zu });
		Nrm.Add({ 0, -1 });
		for (int32 A = 1; A <= 4; ++A)
		{
			const double Th = UE_HALF_PI * A / 4.0;
			Prof.Add({ Bx + 0.006 - 0.006 * FMath::Sin(Th), Zu + 0.006 - 0.006 * FMath::Cos(Th) });
			Nrm.Add({ -FMath::Sin(Th), -FMath::Cos(Th) });
		}
		Prof.Add({ Bx, Zt - Rn });
		Nrm.Add({ -1, 0 });
		const int32 NoseFirst = Prof.Num();
		for (int32 A = 1; A <= 8; ++A)
		{
			const double Th = UE_HALF_PI * A / 8.0;
			Prof.Add({ Bx + Rn - Rn * FMath::Cos(Th), Zt - Rn + Rn * FMath::Sin(Th) });
			Nrm.Add({ -FMath::Cos(Th), FMath::Sin(Th) });
		}
		const FVector2D TopDir = (FVector2D(GFwdX, GFwdZ) - Prof.Last()).GetSafeNormal();
		const FVector2D TopN(-TopDir.Y, TopDir.X);
		Nrm.Last() = TopN;
		for (int32 T = 1; T <= 4; ++T)
		{
			Prof.Add(FMath::Lerp(FVector2D(Bx + Rn, Zt), FVector2D(GFwdX, GFwdZ), T / 4.0));
			Nrm.Add(TopN);
		}
		auto HalfW = [&](double X) { return FMath::Lerp(Wa, Wf, FMath::Clamp((X - Bx) / (GFwdX - Bx), 0.0, 1.0)); };
		for (int32 I = 0; I + 1 < Prof.Num(); ++I)
		{
			const FVector2D P0 = Prof[I], P1 = Prof[I + 1];
			const double W0 = HalfW(P0.X), W1 = HalfW(P1.X);
			// In the eye frame x runs forward, which is the model's -x.
			const FVector N0(-Nrm[I].X, 0, Nrm[I].Y), N1(-Nrm[I + 1].X, 0, Nrm[I + 1].Y);
			// The face and the brow's underside and front are painted, the rest is anti-glare foam.
			const bool bFace = I < NoseFirst - 1;
			if (Prof[I] == Prof[I + 1])
			{
				continue;
			}
			const FMatScope M(K.Body, bFace ? ECockpitMat::Paint : ECockpitMat::Foam);
			const FLinearColor Col = bFace ? Hood777 : Foam;
			const FVector A0 = E(P0.X, C - W0, P0.Y), A1 = E(P0.X, C + W0, P0.Y), B0 = E(P1.X, C - W1, P1.Y), B1 = E(P1.X, C + W1, P1.Y);
			K.Body.Tri(A0, A1, B1, N0, N0, N1, Col);
			K.Body.Tri(A0, B1, B0, N0, N1, N1, Col);
		}
		// A stitched seam along the nose, a hair lighter than the foam.
		const FVector2D Sm = Prof[NoseFirst + 4];
		K.Body.Quad(E(Sm.X - 0.0008, C - Wa, Sm.Y), E(Sm.X - 0.0008, C + Wa, Sm.Y), E(Sm.X - 0.0012, C + Wa, Sm.Y + 0.002), E(Sm.X - 0.0012, C - Wa, Sm.Y + 0.002),
			FVector(1, 0, 1).GetSafeNormal(), Foam * 2.5f);
	}
	K.Body.Quad(E(GX, C - Wa, GBot), E(PanelTopX, C - Wa, GBot), E(PanelTopX, C + Wa, GBot), E(GX, C + Wa, GBot), FVector(0, 0, -1), Tan777 * 0.8f);
	const FFace Gc { E(GX - 0.001, C, (GTop + GBot) / 2), FVector(0, 1, 0), FVector(0, 0, 1), FVector(1, 0, 0) };
	// The flood light along the hood's lower lip, orange at night.
	K.Light(Gc, 0, -(GTop - GBot) / 2 - 0.002, 1.2, 0.004, 0.001, FLinearColor(0.9f, 0.4f, 0.12f) * 0.25f);
	const double McpW = 0.383, McpH = 0.085, McpU = -0.3585 + 0.122 + McpW / 2;
	Gc.Rect(K.Body, -0.3585 - 0.01, -McpH / 2 - 0.006, 0.3585 + 0.01, McpH / 2 + 0.006, 0.0005, Tan777);
	{
		const FFace M { Gc.P(McpU, 0, 0), Gc.Right, Gc.Up, Gc.Normal };
		M.Block(K.Body, -McpW / 2, -McpH / 2, McpW / 2, McpH / 2, 0.035, Mcp777);
		const FFace Front { M.P(0, 0, 0.035), M.Right, M.Up, M.Normal };
		const double Sw = McpW / 2 - 0.004, StripH = Sw / 5.0, Top = McpH / 2 - 0.005;
		K.Screens[int32(ECockpitDisplay::Mcp)].Quad(Front.P(-Sw, Top, 0.0005), Front.P(Sw, Top, 0.0005), Front.P(Sw, Top - StripH, 0.0005), Front.P(-Sw, Top - StripH, 0.0005), Front.Normal, FLinearColor::White);
		// The IAS, heading, vertical speed and altitude knobs under their windows (see the MCP's
		// drawing in FlightSimHUD.cpp: windows centred at 177, 525, 700 and 815 of 1000).
		auto At = [&](double X) { return (X / 1000.0 - 0.5) * 2 * Sw; };
		struct FKnob { double X; const TCHAR* Name; const TCHAR* Does; };
		const FKnob Knobs[] = {
			{ 177, TEXT("IAS/MACH"), TEXT("sets the target speed; push to open the speed window in VNAV") },
			{ 525, TEXT("HDG/TRK"), TEXT("sets the target heading; push for HDG SEL, outer ring is the bank limit") },
			{ 815, TEXT("ALTITUDE"), TEXT("sets the target altitude; push to step VNAV or level off, outer ring picks 100 or 1000 ft") } };
		for (const FKnob& Kn : Knobs)
		{
			K.Dial(Front, At(Kn.X), -McpH / 2 + 0.017, 0.011, Bezel);
			K.Control(TEXT("MCP"), Kn.Name, ECockpitControl::Knob, Front.P(At(Kn.X), -McpH / 2 + 0.017, 0.013), 0.013, Kn.Does);
		}
		K.Control(TEXT("MCP"), TEXT("V/S WHEEL"), ECockpitControl::Knob, Front.P(At(700), -McpH / 2 + 0.018, 0.009), 0.012, TEXT("sets the vertical speed or flight path angle"));
		K.Control(TEXT("MCP"), TEXT("A/P DISENGAGE"), ECockpitControl::Lever, Front.P(At(525), -McpH / 2 + 0.003, 0.005), 0.02, TEXT("bar pulled down to disconnect the autopilot and block its engagement"));
		// The buttons drawn on the MCP's picture, at their places in its 1000 units.
		struct FBtn { double X; const TCHAR* Name; const TCHAR* Does; };
		const FBtn Btns[] = {
			{ 8, TEXT("F/D"), TEXT("flight director switch, ON or OFF") },
			{ 62, TEXT("A/T"), TEXT("engages the autothrottle in the speed mode") },
			{ 240, TEXT("LNAV"), TEXT("arms lateral navigation along the FMC route") },
			{ 295, TEXT("VNAV"), TEXT("arms vertical navigation on the FMC profile") },
			{ 350, TEXT("FLCH"), TEXT("flight level change, climbs or descends at the set speed") },
			{ 410, TEXT("A/P"), TEXT("engages the autopilot") },
			{ 588, TEXT("HOLD"), TEXT("heading or track hold") },
			{ 878, TEXT("LOC"), TEXT("arms the localizer") },
			{ 935, TEXT("APP"), TEXT("arms the localizer and glideslope for an approach") } };
		for (const FBtn& B : Btns)
		{
			K.Control(TEXT("MCP"), B.Name, ECockpitControl::Button, Front.P(At(B.X + 25), Top - StripH * 0.55, 0.001), 0.012, B.Does);
		}
		Front.Block(K.Body, At(700) - 0.006, -McpH / 2 + 0.006, At(700) + 0.006, -McpH / 2 + 0.03, 0.008, Bezel);   // V/S wheel
		// The A/P disengage bar under the heading section.
		Front.Block(K.Body, At(525) - 0.035, -McpH / 2 + 0.001, At(525) + 0.035, -McpH / 2 + 0.005, 0.004, Cream);
	}
	Efis777(K, Gc, -0.3585 + 0.061, 0.122, McpH, TEXT("EFIS CONTROL L"));
	Efis777(K, Gc, 0.3585 - 0.061, 0.122, McpH, TEXT("EFIS CONTROL R"));
	{
		// Display select panel for the lower display's pages.
		const double U0 = McpU + McpW / 2, W = 0.09;
		Gc.Block(K.Body, U0, -McpH / 2, U0 + W, McpH / 2, 0.03, Mcp777);
		const FFace Front { Gc.P(0, 0, 0.03), Gc.Right, Gc.Up, Gc.Normal };
		ButtonGrid(K, Front, TEXT("DISPLAY SELECT"), U0 + 0.003, McpH / 2 - 0.004, 4, 0.021,
			TEXT("P ENG: secondary engine page;P STAT: status page;P ELEC: electrical synoptic;P HYD: hydraulic synoptic;P FUEL: fuel synoptic;P AIR: air synoptic;P DOOR: door synoptic;P GEAR: gear synoptic;"
				"P FCTL: flight control synoptic;P CAM: cameras;P CHKL: electronic checklist;P COMM: datalink messages;P NAV: navigation page;P CANC: cancels the cautions on EICAS;P RCL: recalls the cautions;."));
	}
	for (const double S : { -1.0, 1.0 })
	{
		// Unlit lenses: they light only for a real warning, which the HUD shows for now.
		const double U = S * 0.41;
		// Each pair sits on its own small panel with a fastener in each corner, the lenses on
		// raised push-button caps.
		SubPanel(K, Gc, U - 0.03, -0.038, U + 0.03, 0.04, TEXT(""), TEXT(""));
		{
			const FFace Pn { Gc.P(0, 0, 0.006), Gc.Right, Gc.Up, Gc.Normal };
			const FMatScope M(K.Body, ECockpitMat::Rubber);
			Pn.Block(K.Body, U - 0.019, 0.017 - 0.015, U + 0.019, 0.017 + 0.015, 0.006, Bezel);
			Pn.Block(K.Body, U - 0.019, -0.015 - 0.015, U + 0.019, -0.015 + 0.015, 0.006, Bezel);
		}
		const FFace Caps { Gc.P(0, 0, 0.0125), Gc.Right, Gc.Up, Gc.Normal };
		K.Light(Caps, U, 0.017, 0.032, 0.026, 0.0, Red * 0.05f);
		K.Light(Caps, U, -0.015, 0.032, 0.026, 0.0, Amber * 0.05f);
		K.Label(Caps, U, 0.017, TEXT("WARNING"), 0.0045, 0.0005, FColor(150, 40, 30));
		K.Label(Caps, U, -0.015, TEXT("CAUTION"), 0.0045, 0.0005, FColor(160, 110, 30));
		K.Control(S < 0 ? TEXT("GLARESHIELD L") : TEXT("GLARESHIELD R"), TEXT("MASTER WARNING"), ECockpitControl::Button, Gc.P(U, 0.017, 0.005), 0.018, TEXT("lit red for a warning; push to silence and reset"));
		K.Control(S < 0 ? TEXT("GLARESHIELD L") : TEXT("GLARESHIELD R"), TEXT("MASTER CAUTION"), ECockpitControl::Button, Gc.P(U, -0.015, 0.005), 0.018, TEXT("lit amber for a caution; push to silence and reset"));
	}
	// The standby compass on the windshield's centre post.
	{
		// Its case hangs from the windshield header on a short stalk.
		const FMatScope M(K.Body, ECockpitMat::Rubber);
		K.Body.Box(E(0.76, C - 0.04, 0.2), E(0.7, C + 0.04, 0.27), Hood777 * 1.5f);
		K.Body.Mat = ECockpitMat::Metal;
		K.Body.Rod(E(0.73, C, 0.27), E(0.78, C, 0.36), 0.008, Steel777 * 0.6f, 10);
	}
	K.Light(FFace { E(0.699, C, 0.235), FVector(0, 1, 0), FVector(0, 0, 1), FVector(1, 0, 0) }, 0, 0, 0.05, 0.03, 0.0, Cream * 0.3f);

	// Overhead: one long panel curving up into the ceiling, three columns of system panels. The rows
	// run from the windshield back over the pilots' heads.
	{
		// From photos of the real deck: the panel's forward edge meets the top of the windshield and
		// the system panels sit above and just ahead of the pilots' heads, ending a little behind
		// them (it used to run 0.65 m back, where the electrical panel was hard to see or read).
		const FVector2D Edge[] = { { 0.40, 0.25 }, { 0.0, 0.385 }, { -0.30, 0.43 } };
		const double HalfW = 0.425, Cl = -0.425, C0 = -0.15, C1 = 0.16, Cr = 0.425;
		// Close the overhead in, as on the real deck: a header from its forward edge up to the roof over
		// the windshield, and side fairings from its edges up to the ceiling, so no dark gap shows
		// round it.
		{
			auto Ceiling = [&](double X)
			{
				double W, Top, Bottom;
				K.Section(K.Spec.Eye.X - X, W, Top, Bottom);
				return Top - K.Spec.Eye.Z - 0.04;
			};
			const FLinearColor Fair = Tan777 * 0.85f;
			// The header slopes from the panel's front edge forward to the roof.
			const double Hx = Edge[0].X + 0.14, Hz = FMath::Max(Edge[0].Y + 0.06, Ceiling(Hx));
			const FVector A0 = E(Edge[0].X, C - HalfW, Edge[0].Y), A1 = E(Edge[0].X, C + HalfW, Edge[0].Y);
			const FVector B0 = E(Hx, C - HalfW, Hz), B1 = E(Hx, C + HalfW, Hz);
			K.Body.Quad(A0, A1, B1, B0, FVector::CrossProduct(A1 - A0, B0 - A0).GetSafeNormal() * -1.0, Fair);
			for (int32 Sg = 0; Sg + 1 < UE_ARRAY_COUNT(Edge); ++Sg)
			{
				for (const double Sd : { -1.0, 1.0 })
				{
					const double Y = C + Sd * HalfW;
					const FVector P0 = E(Edge[Sg].X, Y, Edge[Sg].Y), P1 = E(Edge[Sg + 1].X, Y, Edge[Sg + 1].Y);
					const FVector Q0 = E(Edge[Sg].X, Y, Ceiling(Edge[Sg].X) + 0.05), Q1 = E(Edge[Sg + 1].X, Y, Ceiling(Edge[Sg + 1].X) + 0.05);
					K.Body.Quad(P0, P1, Q1, Q0, FVector(0, -Sd, 0), Fair);
				}
			}
			for (const double Sd : { -1.0, 1.0 })
			{
				// The header's ends, down to the panel's front corners.
				const double Y = C + Sd * HalfW;
				K.Body.Quad(E(Edge[0].X, Y, Edge[0].Y), E(Hx, Y, Hz), E(Hx, Y, Ceiling(Hx) + 0.05), E(Edge[0].X, Y, Ceiling(Edge[0].X) + 0.05), FVector(0, -Sd, 0), Fair);
			}
		}
		struct FPanel { int32 Seg; double V0, V1; double U0, U1; const TCHAR* Name; const TCHAR* Rows; };
		// V as a fraction of the segment's length from its forward end.
		// Rows from the windshield back: the lights nearest the windshield (photos show the toggles
		// along the forward edge); then fuel jettison, fuel and anti-ice; then emergency lights and
		// window heat, engine start and bleed air; and over the pilots' heads the left column's ADIRU
		// and flight controls with the electrical panel under them, the hydraulic panel heading the
		// centre column, and air conditioning with pressurization on the right. The columns follow a
		// 777 systems study guide's scan order (navigation and flight controls, electrical, then the
		// second column with the hydraulics); the guide gives no finer placement.
		const FPanel Panels[] = {
			{ 0, 0.0, 0.22, Cl, C0, TEXT("LANDING LIGHTS   WIPER"),
				TEXT("Y LANDING L: left landing light;Y LANDING N: nose landing light;Y LANDING R: right landing light;Y TURNOFF L: left runway turnoff light;Y TURNOFF R: right runway turnoff light|"
					 "K WIPER L: captain's windshield wiper, OFF, INT, LOW or HIGH") },
			{ 0, 0.0, 0.22, C0, C1, TEXT("PASS SIGNS   FLIGHT DECK LIGHTS"),
				TEXT("K NO SMOKING: no smoking signs, OFF, AUTO or ON;K SEATBELTS: seatbelt signs, OFF, AUTO or ON|L DOME: dome light, OFF to BRIGHT;L MASTER BRIGHT: backlighting of every panel;L DISPLAY BRIGHT: brightness of every display, each step doubles it;L GLARESHIELD FLOOD: floods the main instrument panel;Y STORM: all flight deck lights full bright") },
			{ 0, 0.0, 0.22, C1, Cr, TEXT("EXTERIOR LIGHTS   WIPER"),
				TEXT("Y BEACON: red anti-collision beacons;Y NAV: navigation lights;Y LOGO: tail logo lights;Y WING: wing inspection lights;Y STROBE: white strobes;Y TAXI: nose gear taxi light|"
					 "K WIPER R: first officer's windshield wiper, OFF, INT, LOW or HIGH") },
			{ 1, 0.0, 1.0, C0, C1, TEXT("HYDRAULIC"),
				TEXT("P ENG PUMP L: left engine-driven pump;P ENG PUMP R: right engine-driven pump|P ELEC PUMP C1: centre system electric pump 1;P ELEC PUMP C2: centre system electric pump 2|"
					 "K DEMAND L: left demand pump, OFF, AUTO or ON;K AIR DEMAND C1: centre air demand pump 1, OFF, AUTO or ON;K AIR DEMAND C2: centre air demand pump 2, OFF, AUTO or ON;K DEMAND R: right demand pump, OFF, AUTO or ON|"
					 "G RAM AIR TURBINE: deploys the ram air turbine") },
			{ 0, 0.22, 0.6, Cl, C0, TEXT("FUEL JETTISON"),
				TEXT("G JETTISON ARM: arms fuel jettison;K FUEL TO REMAIN: sets the fuel left after jettison|K NOZZLE L: opens the left jettison nozzle;K NOZZLE R: opens the right jettison nozzle") },
			{ 0, 0.22, 0.6, C0, C1, TEXT("FUEL"),
				TEXT("P FWD PUMP L: left forward boost pump;P AFT PUMP L: left aft boost pump;P FWD PUMP R: right forward boost pump;P AFT PUMP R: right aft boost pump|"
					 "P CTR PUMP L: centre tank left pump;P XFEED FWD: forward crossfeed valve;P XFEED AFT: aft crossfeed valve;P CTR PUMP R: centre tank right pump") },
			{ 0, 0.22, 0.6, C1, Cr, TEXT("ANTI-ICE   CARGO FIRE"),
				TEXT("K ENG ANTI-ICE L: left engine anti-ice, OFF, AUTO or ON;K WING ANTI-ICE: wing anti-ice, OFF, AUTO or ON;K ENG ANTI-ICE R: right engine anti-ice, OFF, AUTO or ON|"
					 "G CARGO FIRE FWD: arms the forward cargo fire bottles;P CARGO DISCH: discharges the armed cargo fire bottles;G CARGO FIRE AFT: arms the aft cargo fire bottles") },
			{ 0, 0.6, 1.0, Cl, C0, TEXT("EMER LIGHTS   PASS OXYGEN   WINDOW HEAT"),
				TEXT("G EMER LIGHTS: emergency lights, OFF, ARMED or ON;G PASS OXYGEN: drops the cabin oxygen masks|P EVAC COMMAND: sounds the evacuation alarm in the cabin;P EVAC HORN: silences the evacuation horn|"
					 "P WDO HEAT L SIDE: heats the captain's side window;P WDO HEAT L FWD: heats the captain's windshield;P WDO HEAT R FWD: heats the first officer's windshield;P WDO HEAT R SIDE: heats the first officer's side window") },
			{ 0, 0.6, 1.0, C0, C1, TEXT("EEC MODE   ENGINE START"),
				TEXT("P EEC MODE L: left engine control, NORM or ALTN;P EEC MODE R: right engine control, NORM or ALTN|"
					 "L START L: left engine start selector, START or NORM;L START R: right engine start selector, START or NORM|P AUTOSTART: automatic start sequence on or off;L IGNITION: igniters 1, 2 or BOTH") },
			{ 0, 0.6, 1.0, C1, Cr, TEXT("BLEED AIR"),
				TEXT("P ENG BLEED L: left engine bleed valve;P ISLN L: left isolation valve;P APU BLEED: APU bleed valve;P ISLN R: right isolation valve;P ENG BLEED R: right engine bleed valve") },
			{ 1, 0.64, 1.0, Cl, C0, TEXT("ADIRU   FLIGHT CONTROLS"),
				TEXT("P ADIRU: powers the air data inertial reference unit;G PRIMARY FLT COMPUTERS: disconnects the flight computers for direct mode;P THRUST ASYM COMP: thrust asymmetry compensation, on or off") },
			{ 1, 0.0, 0.64, Cl, C0, TEXT("ELECTRICAL   APU"),
				TEXT("P BATTERY: connects the main battery;L APU: APU selector, OFF, ON or START;P EXT PWR PRI: connects primary ground power|"
					 "P IFE PASS SEATS: power to the cabin entertainment;P CABIN UTILITY: power to galleys and cabin;P BUS TIE L: left bus tie breaker;P BUS TIE R: right bus tie breaker|"
					 "P APU GEN: APU generator;P GEN CTRL L: left engine generator;P GEN CTRL R: right engine generator;P EXT PWR SEC: connects secondary ground power|"
					 "P BACKUP GEN L: left backup generator;G DRIVE DISC L: disconnects the left generator drive;G DRIVE DISC R: disconnects the right generator drive;P BACKUP GEN R: right backup generator") },
			{ 1, 0.0, 1.0, C1, Cr, TEXT("AIR CONDITIONING   PRESSURIZATION"),
				TEXT("K TEMP FLT DECK: flight deck temperature in degrees C, 18, 20, AUTO, 24, 26 or 28;K TEMP CABIN: cabin temperature in degrees C, 18, 20, AUTO, 24, 26 or 28;K TEMP CARGO: aft cargo temperature in degrees C, 7, 12, AUTO, 22 or 27|"
					 "P PACK L: left air conditioning pack;P TRIM AIR L: left trim air;P TRIM AIR R: right trim air;P PACK R: right air conditioning pack|"
					 "P RECIRC UPPER: upper recirculation fans;P RECIRC LOWER: lower recirculation fans;P OUTFLOW FWD: forward outflow valve, AUTO or MAN;P OUTFLOW AFT: aft outflow valve, AUTO or MAN|"
					 "K OUTFLOW MAN: drives the outflow valves while an OUTFLOW switch is at MAN, CLOSE, HOLD or OPEN;K LANDING ALT: the landing altitude the cabin is brought down to, AUTO, 0, 1000, 2000, 3000, 4000, 5000, 6000 or 8000;D LDG ALT: shows the selected landing altitude") },
		};
		const FVector Eye = E(0, 0, 0);
		// P11, the overhead circuit breaker panel, aft of the system panels over the pilots' heads:
		// labelled groups of breakers, each a black cap in a white collar (white shows on a pulled one).
		{
			const FVector A = E(Edge[2].X - 0.02, C, Edge[2].Y + 0.005), B = E(Edge[2].X - 0.66, C, Edge[2].Y + 0.02);
			const FFace F = FFace::Axes((A + B) / 2, FVector(0, 1, 0), B - A, Eye);
			const double L = (A - B).Size() / 2;
			F.Rect(K.Body, -HalfW - 0.03, -L, HalfW + 0.03, L, -0.002, Tan777 * 0.7f);
			K.Label(F, 0, L - 0.018, TEXT("P11  OVERHEAD CIRCUIT BREAKER PANEL"), 0.011, 0.001);
			const TCHAR* Groups[3][3] = {
				{ TEXT("FLIGHT CONTROLS"), TEXT("AUTOFLIGHT"), TEXT("COMMUNICATIONS") },
				{ TEXT("ELECTRICAL"), TEXT("FUEL"), TEXT("HYDRAULIC") },
				{ TEXT("NAVIGATION"), TEXT("AIR CONDITIONING"), TEXT("ANTI-ICE   LIGHTS") } };
			// The breakers that work, by group: each pulls out to show its white collar and cuts what it
			// powers (see FAircraftSystems). They sit along the group's top row and third row, every
			// other place, with their names over them.
			struct FCb { const TCHAR* Name; const TCHAR* Does; };
			const TArray<FCb> Working[3][3] = {
				{ { { TEXT("FLAP CTRL"), TEXT("the flap control unit: pulled, the flaps stay put") }, { TEXT("GEAR CTRL"), TEXT("the gear lever's valve: pulled, the gear can't retract") } },
				  { { TEXT("AFDC L"), TEXT("left autopilot flight director computer") }, { TEXT("AFDC C"), TEXT("centre autopilot flight director computer") }, { TEXT("AFDC R"), TEXT("right autopilot flight director computer; all three pulled, no autopilot") } },
				  {} },
				{ { { TEXT("APU START"), TEXT("APU starter: pulled, the APU won't start") }, { TEXT("GEN CTRL L"), TEXT("left generator control unit") }, { TEXT("GEN CTRL R"), TEXT("right generator control unit") },
				    { TEXT("IGN L"), TEXT("left engine igniters: pulled, it won't light") }, { TEXT("IGN R"), TEXT("right engine igniters: pulled, it won't light") } },
				  { { TEXT("FWD PUMP L"), TEXT("left forward boost pump") }, { TEXT("AFT PUMP L"), TEXT("left aft boost pump") }, { TEXT("FWD PUMP R"), TEXT("right forward boost pump") },
				    { TEXT("AFT PUMP R"), TEXT("right aft boost pump") }, { TEXT("CTR PUMP L"), TEXT("centre tank left pump") }, { TEXT("CTR PUMP R"), TEXT("centre tank right pump") } },
				  { { TEXT("ELEC PUMP C1"), TEXT("centre electric pump 1") }, { TEXT("ELEC PUMP C2"), TEXT("centre electric pump 2") }, { TEXT("DEMAND PUMP L"), TEXT("left demand pump") }, { TEXT("DEMAND PUMP R"), TEXT("right demand pump") } } },
				{ { { TEXT("ADIRU DC"), TEXT("ADIRU battery feed") }, { TEXT("ADIRU AC"), TEXT("ADIRU AC feed; both pulled, the ADIRU goes off") } },
				  { { TEXT("PACK L"), TEXT("left pack controller") }, { TEXT("PACK R"), TEXT("right pack controller") } },
				  { { TEXT("BEACON"), TEXT("beacon lights") }, { TEXT("NAV LTS"), TEXT("navigation lights") }, { TEXT("LOGO LTS"), TEXT("logo lights") }, { TEXT("WING LTS"), TEXT("wing lights") },
				    { TEXT("STROBE LTS"), TEXT("strobe lights") }, { TEXT("LANDING LTS"), TEXT("landing lights") }, { TEXT("TAXI LTS"), TEXT("taxi light") }, { TEXT("TURNOFF LTS"), TEXT("runway turnoff lights") } } } };
			const double Pitch = 0.0165, ColW = 2 * HalfW / 3;
			const int32 Cols = 14, Rows = 5;
			for (int32 Pc = 0; Pc < 3; ++Pc)
			{
				for (int32 Pr = 0; Pr < 3; ++Pr)
				{
					const double U0 = -HalfW + Pc * ColW + 0.5 * (ColW - (Cols - 1) * Pitch);
					const double Vt = -L + 0.03 + (Pr + 1) * (2 * L - 0.07) / 3;   // the group's top (aft) edge
					K.Label(F, -HalfW + (Pc + 0.5) * ColW, Vt - 0.006, Groups[Pc][Pr], 0.0075, 0.001);
					F.Rect(K.Body, U0 - 0.009, Vt - 0.013 - Rows * Pitch, U0 + (Cols - 1) * Pitch + 0.009, Vt - 0.012, -0.001, Tan777 * 0.55f);
					const TArray<FCb>& W = Working[Pc][Pr];
					for (int32 Br = 0; Br < Rows; ++Br)
					{
						for (int32 Bc = 0; Bc < Cols; ++Bc)
						{
							const double U = U0 + Bc * Pitch, V = Vt - 0.02 - Br * Pitch;
							F.Rect(K.Body, U - 0.0055, V - 0.0055, U + 0.0055, V + 0.0055, 0.0005, FLinearColor(0.5f, 0.5f, 0.48f));
							const int32 Wi = Br % 2 == 0 && Bc % 2 == 0 ? (Br / 2) * 7 + Bc / 2 : -1;
							if (W.IsValidIndex(Wi))
							{
								// The cap itself is a moving part (UCockpitComponent::BuildSwitchParts).
								K.Label(F, U, V + 0.0072, W[Wi].Name, 0.0026, 0.001);
								K.Control(TEXT("P11 CIRCUIT BREAKERS"), FString(TEXT("CB ")) + W[Wi].Name, ECockpitControl::Button, F.P(U, V), 0.006,
									FString(TEXT("circuit breaker, ")) + W[Wi].Does, F.Normal, F.Up);
								continue;
							}
							F.Block(K.Body, U - 0.0036, V - 0.0036, U + 0.0036, V + 0.0036, 0.011, FLinearColor(0.02f, 0.02f, 0.022f));
						}
					}
				}
			}
		}
		for (int32 S = 0; S < 2; ++S)
		{
			const FVector A = E(Edge[S].X, C, Edge[S].Y), B = E(Edge[S + 1].X, C, Edge[S + 1].Y);
			// Up runs aft, so the lettering reads the right way up to a pilot looking up at it.
			const FFace F = FFace::Axes((A + B) / 2, FVector(0, 1, 0), B - A, Eye);
			const double L = (A - B).Size() / 2;
			F.Rect(K.Body, -HalfW - 0.03, -L, HalfW + 0.03, L, -0.002, Tan777 * 0.75f);
			for (const FPanel& P : Panels)
			{
				if (P.Seg == S)
				{
					// The forward end is V = -L; each panel's title is at its aft edge.
					SubPanel(K, F, P.U0 + 0.004, -L + 2 * L * P.V0 + 0.004, P.U1 - 0.004, -L + 2 * L * P.V1 - 0.004, P.Name, P.Rows);
				}
			}
		}
	}

	// Pedestal: the forward aisle stand sloping down from the panel with the two CDUs and the lower
	// display, the control stand with the levers, and the aft aisle stand with the radios.
	const double CduW = 0.146, CduH = 0.20;
	const double StandZ = -0.74;
	// The slope runs on 2 cm under the control stand's front so the display and CDUs can sit 4.5 cm
	// aft of its middle: the main panel leans back, so its foot is only 0.74 m ahead of the eye, and
	// with the display centred the panel hid its top third from the seats.
	Stand(K, E, 0.83, 0.60, 0.62, -0.60, -0.82, Floor, Tan777 * 0.8f);
	{
		const FFace Fwd = StandTop(E, 0.83, 0.60, -0.60, -0.82);
		const double Dv = -0.045;
		Fwd.Rect(K.Body, -0.31, -0.155, 0.31, 0.155, 0.001, Tan777);
		Fwd.Block(K.Body, -0.112, Dv - 0.112, 0.112, Dv + 0.112, 0.004, Tan777 * 1.1f);
		K.Display(FFace { Fwd.P(0, 0, 0.004), Fwd.Right, Fwd.Up, Fwd.Normal }, 0, Dv, Case, Pic, ECockpitDisplay::Lower);
		Cdu(K, Fwd, -0.205, Dv, CduW, CduH, Mcp777);
		Cdu(K, Fwd, 0.205, Dv, CduW, CduH, Mcp777);
		K.Control(TEXT("FORWARD AISLE STAND"), TEXT("CDU L"), ECockpitControl::Keyboard, Fwd.P(-0.205, Dv, 0.012), CduW / 2, TEXT("captain's control display unit, the FMC keyboard for the route, performance and radios"));
		K.Control(TEXT("FORWARD AISLE STAND"), TEXT("CDU R"), ECockpitControl::Keyboard, Fwd.P(0.205, Dv, 0.012), CduW / 2, TEXT("first officer's control display unit, the FMC keyboard"));
	}
	Stand(K, E, 0.62, 0.22, 0.52, StandZ, StandZ, Floor, Tan777 * 0.75f);
	Stand(K, E, 0.22, -0.42, 0.52, StandZ - 0.02, StandZ - 0.02, Floor, Tan777 * 0.75f);
	{
		// Rounded nosings along the control and aft stands' top side edges, and the control stand's
		// darker side trim, so the stand reads as a moulding and not a box.
		const FMatScope M(K.Body, ECockpitMat::Lining);
		for (const double S : { -1.0, 1.0 })
		{
			K.Body.Rod(E(0.62, C + S * 0.255, StandZ - 0.012), E(0.22, C + S * 0.255, StandZ - 0.012), 0.013, Tan777 * 0.8f, 14);
			K.Body.Rod(E(0.22, C + S * 0.255, StandZ - 0.032), E(-0.42, C + S * 0.255, StandZ - 0.032), 0.013, Tan777 * 0.8f, 14);
			K.Body.Box(E(0.62, C + S * 0.2615 - 0.0015, Floor + 0.08), E(-0.42, C + S * 0.2615 + 0.0015, StandZ - 0.06), Tan777 * 0.55f);
		}
	}
	{
		const FFace Aft = StandTop(E, 0.22, -0.42, StandZ - 0.02, StandZ - 0.02);
		const double L = 0.32;
		const TCHAR* Rtp = TEXT("D FREQ: active and standby frequencies|P VHF L: tunes the left VHF;P VHF C: tunes the centre VHF;P VHF R: tunes the right VHF;P HF: tunes the HF radio|K TUNE: sets the standby frequency;P TRANSFER: swaps active and standby");
		const TCHAR* Acp = TEXT("P MIC VHF L: transmits on the left VHF;P MIC VHF C: transmits on the centre VHF;P MIC VHF R: transmits on the right VHF;P MIC INT: transmits on the interphone|"
			"K VOL VHF L: left VHF receive volume, OFF, LOW, MED, HIGH or MAX;K VOL VHF C: centre VHF receive volume, OFF, LOW, MED, HIGH or MAX;K VOL VHF R: right VHF receive volume, OFF, LOW, MED, HIGH or MAX;K VOL INT: interphone volume, OFF, LOW, MED, HIGH or MAX|P PA: cabin address;P CAB: calls the cabin crew");
		SubPanel(K, Aft, -0.25, L - 0.15, -0.085, L, TEXT("RADIO TUNING L"), Rtp);
		SubPanel(K, Aft, -0.08, L - 0.15, 0.08, L, TEXT("ENGINE   APU FIRE"),
			TEXT("H FIRE L: left engine fire switch, pull to shut off, turn to discharge a bottle;H FIRE APU: APU fire switch, pull to shut off, turn to discharge;H FIRE R: right engine fire switch, pull to shut off, turn to discharge a bottle|"
				 "P FIRE TEST: tests the fire and overheat warnings"));
		SubPanel(K, Aft, 0.085, L - 0.15, 0.25, L, TEXT("RADIO TUNING R"), Rtp);
		SubPanel(K, Aft, -0.25, L - 0.36, -0.085, L - 0.16, TEXT("AUDIO CONTROL L"), Acp);
		Cdu(K, Aft, 0, L - 0.26, CduW, CduH, Mcp777);
		K.Control(TEXT("AFT AISLE STAND"), TEXT("CDU C"), ECockpitControl::Keyboard, Aft.P(0, L - 0.26, 0.012), CduW / 2, TEXT("centre control display unit, the backup FMC keyboard and datalink"));
		SubPanel(K, Aft, 0.085, L - 0.36, 0.25, L - 0.16, TEXT("AUDIO CONTROL R"), Acp);
		SubPanel(K, Aft, -0.25, -L, -0.085, L - 0.37, TEXT("WEATHER RADAR"),
			TEXT("K WXR TILT: radar antenna tilt in degrees, DN 15, DN 10, DN 5, DN 2, 0, UP 2, UP 5, UP 10 or UP 15;K WXR GAIN: radar gain, MIN, -2, -1, CAL, +1, +2 or MAX;K WXR MODE: radar mode, WX, WX+T or MAP|P WXR TEST: tests the radar;P WXR SYS: picks the left or right radar, L or R"));
		SubPanel(K, Aft, -0.08, -L, 0.08, L - 0.37, TEXT("TRANSPONDER   TRIM"),
			TEXT("D CODE: the squawk code|K XPDR CODE: sets the squawk code;K XPDR MODE: STBY, ALT OFF, XPDR, TA ONLY or TA/RA|T AILERON TRIM: aileron trim, both switches together;K RUDDER TRIM: rudder trim, turn left or right, centre button cancels"));
		SubPanel(K, Aft, 0.085, -L, 0.25, L - 0.37, TEXT("FLIGHT DECK LIGHTS   PRINTER"),
			TEXT("L AISLE FLOOD: floods the aisle stand;L MAP: the pilots' map lights;L CHART: the chart lights by the side windows|P PRINTER: prints datalink messages"));
	}
	// Thrust levers with the reverse levers on their fronts, speedbrake and alternate pitch trim on the
	// left, flap lever on the right; the stabilizer cutout and fuel control switches behind them.
	const double LeverX = 0.47;
	for (const double S : { -1.0, 1.0 })
	{
		const EPart P = S < 0 ? UCockpitComponent::Throttle1 : UCockpitComponent::Throttle2;
		const FVector At = E(LeverX, C + S * 0.042, StandZ);
		Lever777(K, P, At, 0.21, FVector(0.034, 0.075, 0.034), FLinearColor(0.025f, 0.025f, 0.027f));
		{
			// The reverse thrust lever riding on the front of the thrust lever, its own grip on top.
			const FMatScope M(K.Body, ECockpitMat::Metal);
			const FVector Rv[] = { At + FVector(-0.045, 0, 0.0), At + FVector(-0.055, 0, 0.08), At + FVector(-0.045, 0, 0.12) };
			K.Body.Path(Rv, 0.004, FLinearColor(0.16f, 0.16f, 0.17f));
			K.Body.Mat = ECockpitMat::Rubber;
			K.Body.Rod(Rv[2] + FVector(0, -0.018, 0), Rv[2] + FVector(0, 0.018, 0), 0.007, FLinearColor(0.03f, 0.03f, 0.032f), 10);
		}
		K.Body.Quad(E(LeverX + 0.11, C + S * 0.042 - 0.005, StandZ + 0.001), E(LeverX - 0.11, C + S * 0.042 - 0.005, StandZ + 0.001),
			E(LeverX - 0.11, C + S * 0.042 + 0.005, StandZ + 0.001), E(LeverX + 0.11, C + S * 0.042 + 0.005, StandZ + 0.001), FVector(0, 0, 1), Bezel);
		{
			// The slot's brush seals, a dark lip each side.
			const FMatScope M(K.Body, ECockpitMat::Fabric);
			for (const double G : { -1.0, 1.0 })
			{
				K.Body.Rod(E(LeverX + 0.11, C + S * 0.042 + G * 0.006, StandZ + 0.001), E(LeverX - 0.11, C + S * 0.042 + G * 0.006, StandZ + 0.001), 0.0025, Bezel * 1.5f, 8);
			}
		}
		// Stabilizer cutout (red, guarded) on the left, fuel control (RUN / CUTOFF) on the right.
		{
			// The stab cutout switch: a black base and toggle under a hinged red guard, open at the front.
			const double Yc = C - 0.06 + S * 0.018;
			const FMatScope M(K.Body, ECockpitMat::Rubber);
			K.Body.Box(E(0.322, Yc - 0.011, StandZ), E(0.288, Yc + 0.011, StandZ + 0.006), Bezel * 2.0f);
			K.Body.Tube(E(0.305, Yc, StandZ + 0.006), E(0.305, Yc, StandZ + 0.02), 0.0018, 0.0014, Knob * 0.6f, 8);
			K.Body.Mat = ECockpitMat::Paint;
			const FLinearColor Guard(0.085f, 0.008f, 0.006f);
			K.Body.Box(E(0.32, Yc - 0.0105, StandZ + 0.006), E(0.29, Yc - 0.0085, StandZ + 0.028), Guard);
			K.Body.Box(E(0.32, Yc + 0.0085, StandZ + 0.006), E(0.29, Yc + 0.0105, StandZ + 0.028), Guard);
			K.Body.Box(E(0.32, Yc - 0.0105, StandZ + 0.026), E(0.29, Yc + 0.0105, StandZ + 0.03), Guard);
			K.Body.Box(E(0.29, Yc - 0.0105, StandZ + 0.006), E(0.288, Yc + 0.0105, StandZ + 0.03), Guard);
		}
		{
			// The fuel control switch's slot between two steel guard rails (its handle is a moving part).
			const double Yf = C + 0.06 + S * 0.03;
			const FMatScope M(K.Body, ECockpitMat::Rubber);
			K.Body.Box(E(0.325, Yf - 0.009, StandZ), E(0.285, Yf + 0.009, StandZ + 0.004), Bezel * 2.0f);
			K.Body.Mat = ECockpitMat::Metal;
			for (const double G : { -1.0, 1.0 })
			{
				K.Body.Box(E(0.325, Yf + G * 0.0105 - 0.0015, StandZ), E(0.285, Yf + G * 0.0105 + 0.0015, StandZ + 0.03), Steel777 * 0.7f);
			}
		}
		K.Label(Flat(0.27, 0.06 + S * 0.03, StandZ + 0.001), 0, 0, S < 0 ? TEXT("L") : TEXT("R"), 0.008);
		const TCHAR* Side = S < 0 ? TEXT(" L") : TEXT(" R");
		K.Control(TEXT("CONTROL STAND"), FString(TEXT("THRUST LEVER")) + Side, ECockpitControl::Lever, At + FVector(0, 0, 0.21), 0.04, TEXT("sets the engine's thrust, idle to full"));
		K.Control(TEXT("CONTROL STAND"), FString(TEXT("REVERSE LEVER")) + Side, ECockpitControl::Lever, At + FVector(-0.06, 0, 0.1), 0.02, TEXT("lifted at idle on the ground to deploy the thrust reverser"));
		K.Control(TEXT("CONTROL STAND"), FString(TEXT("STAB CUTOUT")) + Side, ECockpitControl::Guarded, E(0.305, C - 0.06 + S * 0.018, StandZ + 0.03), 0.015, TEXT("cuts the hydraulic power to the stabilizer trim, NORM or CUTOUT"));
		K.Control(TEXT("CONTROL STAND"), FString(TEXT("FUEL CONTROL")) + Side, ECockpitControl::Toggle, E(0.305, C + 0.06 + S * 0.03, StandZ + 0.045), 0.015, TEXT("RUN opens the engine's fuel valve and starts it, CUTOFF shuts it down"));
	}
	K.Label(Flat(0.34, 0.06, StandZ + 0.001), 0, 0, TEXT("FUEL CONTROL"), 0.0065);
	K.Label(Flat(0.34, -0.06, StandZ + 0.001), 0, 0, TEXT("STAB"), 0.0065);
	Lever777(K, UCockpitComponent::Speedbrake, E(0.5, C - 0.16, StandZ), 0.15, FVector(0.022, 0.055, 0.022), FLinearColor(0.2f, 0.2f, 0.21f));
	K.Label(Flat(0.41, -0.16, StandZ + 0.001), 0, 0, TEXT("SPEED BRAKE"), 0.007);
	K.Control(TEXT("CONTROL STAND"), TEXT("SPEED BRAKE"), ECockpitControl::Lever, E(0.5, C - 0.16, StandZ + 0.15), 0.03, TEXT("raises the spoilers in flight; ARMED deploys them on touchdown"));
	K.Control(TEXT("CONTROL STAND"), TEXT("ALTN PITCH TRIM"), ECockpitControl::Lever, E(0.52, C - 0.105, StandZ + 0.09), 0.025, TEXT("both levers together trim the stabilizer when the normal trim fails"));
	for (const double S : { -1.0, 1.0 })
	{
		{
			// The alternate pitch trim levers: steel stems with cream paddle tops.
			const double Yt = C - 0.105 + S * 0.012;
			const FMatScope M(K.Body, ECockpitMat::Metal);
			K.Body.Rod(E(0.52, Yt, StandZ), E(0.52, Yt, StandZ + 0.07), 0.003, Steel777 * 0.8f, 8);
			K.Body.Mat = ECockpitMat::Rubber;
			K.Body.Box(E(0.53, Yt - 0.0045, StandZ + 0.065), E(0.51, Yt + 0.0045, StandZ + 0.09), Cream);
		}
	}
	Lever777(K, UCockpitComponent::Flaps, E(LeverX, C + 0.16, StandZ), 0.12, FVector(0.028, 0.05, 0.028), Cream * 0.9f);
	{
		const TCHAR* Detents[] = { TEXT("UP"), TEXT("1"), TEXT("5"), TEXT("15"), TEXT("20"), TEXT("25"), TEXT("30") };
		for (int32 I = 0; I < 7; ++I)
		{
			K.Label(Flat(LeverX + 0.07 - 0.024 * I, 0.215, StandZ + 0.001), 0, 0, Detents[I], 0.008);
		}
		K.Label(Flat(LeverX - 0.12, 0.16, StandZ + 0.001), 0, 0, TEXT("FLAPS"), 0.008);
		K.Control(TEXT("CONTROL STAND"), TEXT("FLAP LEVER"), ECockpitControl::Lever, E(LeverX, C + 0.16, StandZ + 0.12), 0.03, TEXT("flap and slat setting, UP, 1, 5, 15, 20, 25 or 30"));
	}
	// Parking brake handle on the left, behind the speedbrake.
	{
		// A T handle on a short stem out of its slot.
		const FMatScope M(K.Body, ECockpitMat::Metal);
		K.Body.Box(E(0.3, C - 0.2 - 0.006, StandZ), E(0.27, C - 0.2 + 0.006, StandZ + 0.003), Bezel * 2.0f);
		K.Body.Rod(E(0.285, C - 0.2, StandZ), E(0.285, C - 0.2, StandZ + 0.028), 0.004, Steel777 * 0.8f, 8);
		K.Body.Mat = ECockpitMat::Rubber;
		K.Body.Rod(E(0.285, C - 0.222, StandZ + 0.032), E(0.285, C - 0.178, StandZ + 0.032), 0.0065, Cream * 0.8f, 12);
	}
	K.Label(Flat(0.25, -0.2, StandZ + 0.001), 0, 0, TEXT("PARKING BRAKE"), 0.0055);
	K.Control(TEXT("CONTROL STAND"), TEXT("PARKING BRAKE"), ECockpitControl::Lever, E(0.285, C - 0.2, StandZ + 0.035), 0.025, TEXT("pull with the brake pedals pressed to set the parking brake"));
	for (const double S : { -1.0, 1.0 })
	{
		// The cursor control devices with their palm rests, standing out from the aft stand's sides
		// under the pilots' inboard hands, clear of the radio panels on its top.
		{
			// A rounded palm rest rising aft, the dark touch pad at its front and the cursor select
			// buttons along its outboard side.
			const FMatScope M(K.Body, ECockpitMat::Paint);
			Pillow(K, E, FVector(0.14, C + S * 0.3, StandZ - 0.012), FVector(0.065, 0.05, 0.03), 10, 0.3, Hood777 * 2.0f);
			K.Body.Mat = ECockpitMat::Rubber;
			Pillow(K, E, FVector(0.165, C + S * 0.3, StandZ + 0.015), FVector(0.03, 0.032, 0.004), 10, 0.3, Bezel);
			for (const double Bx : { 0.17, 0.13, 0.09 })
			{
				K.Body.Rod(E(Bx, C + S * 0.347, StandZ - 0.005), E(Bx, C + S * 0.352, StandZ - 0.005), 0.007, Bezel * 2.0f, 10);
			}
		}
		K.Control(TEXT("AFT AISLE STAND"), S < 0 ? TEXT("CURSOR CONTROL L") : TEXT("CURSOR CONTROL R"), ECockpitControl::Button, E(0.14, C + S * 0.3, StandZ + 0.02), 0.05,
			TEXT("touch pad and select buttons that move a cursor on the displays"));
	}

	// Columns, yokes, pedals, tillers, seats and side consoles for both pilots.
	for (const double S : { 0.0, 1.0 })
	{
		const double Y = S * 2 * C, Out = S == 0 ? -1.0 : 1.0;
		// The hub sits low enough that the yoke's top bar crosses under the PFD and ND from the seat.
		// The 777's columns are the panels' warm grey-beige, the wheels a lighter grey with dark grips.
		BoeingYoke(K, S == 0, E(0.52, Y, Floor), E(0.55, Y, -0.58), 0.38, 0.29, 0.195, Tan777 * 1.7f, FLinearColor(0.035f, 0.033f, 0.032f));
		Pedals(K, S == 0, E(0.92, Y, -0.96), 0.16, 0.15, 0.23);
		Seat777(K, E, Y, -0.10, -0.70, Floor);
		{
			const FMatScope M(K.Body, ECockpitMat::Lining);
			K.Body.Box(E(0.55, Y + Out * 0.42, Floor), E(-0.45, Y + Out * 0.72, -0.48), Tan777 * 0.75f);
		}
		// On each side console: a padded armrest along its inboard edge, the oxygen mask's
		// stowage box forward and outboard, and a chart holder slot aft.
		{
			const FMatScope M(K.Body, ECockpitMat::Leather);
			Pillow(K, E, FVector(-0.05, Y + Out * 0.48, -0.462), FVector(0.25, 0.05, 0.02), 0, 0.35, Hood777 * 2.5f);
		}
		{
			// The quick-donning mask's box: a rounded case, its white TEST/RESET flap on top and the
			// red squeeze levers of the mask's harness showing at the front.
			const FMatScope M(K.Body, ECockpitMat::Paint);
			Pillow(K, E, FVector(0.47, Y + Out * 0.64, -0.456), FVector(0.06, 0.06, 0.026), 0, 0.3, Hood777 * 3.0f);
			Pillow(K, E, FVector(0.46, Y + Out * 0.64, -0.429), FVector(0.045, 0.05, 0.003), 0, 0.3, Cream * 0.4f);
			K.Body.Mat = ECockpitMat::Rubber;
			for (const double D : { -0.022, 0.022 })
			{
				K.Body.Rod(E(0.535, Y + Out * 0.64 + D, -0.448), E(0.535, Y + Out * 0.64 + D, -0.432), 0.006, Red * 0.35f, 10);
			}
		}
		K.Label(FFace::Flat(E(0.455, Y + Out * 0.64, -0.4255)), 0, 0, TEXT("OXYGEN"), 0.009);
		K.Control(S == 0 ? TEXT("CAPTAIN") : TEXT("FIRST OFFICER"), TEXT("OXYGEN MASK"), ECockpitControl::Button, E(0.47, Y + Out * 0.64, -0.43), 0.05,
			TEXT("the quick-donning mask (squeeze the red levers to pull it out), STOWED, ON or TEST"));
		{
			// The chart holder aft, a rounded bin.
			const FMatScope M(K.Body, ECockpitMat::Paint);
			Pillow(K, E, FVector(-0.25, Y + Out * 0.65, -0.44), FVector(0.15, 0.05, 0.04), 0, 0.3, Hood777 * 2.0f);
		}
		{
			// The tiller: a small wheel on a boss, with a spinner knob on its rim.
			const FMatScope M(K.Body, ECockpitMat::Rubber);
			const FVector Tc = E(0.37, Y + Out * 0.47, -0.465);
			K.Body.Rod(E(0.37, Y + Out * 0.47, -0.482), Tc, 0.03, Hood777 * 2.0f, 16);
			K.Body.Rod(Tc, Tc + FVector(0, 0, 0.012), 0.055, Bezel * 2.0f, 24);
			K.Body.Rod(Tc + FVector(0, 0, 0.012), Tc + FVector(0, 0, 0.016), 0.015, Steel777 * 0.6f, 12);
			const FVector Spin = Tc + (E(0.33, Y + Out * 0.47 + Out * 0.025, 0) - E(0.37, Y + Out * 0.47, 0));
			K.Body.Rod(Spin + FVector(0, 0, 0.012), Spin + FVector(0, 0, 0.04), 0.008, Bezel * 2.5f, 10);
		}
		K.Label(FFace::Flat(E(0.30, Y + Out * 0.47, -0.4795)), 0, 0, TEXT("TILLER"), 0.007);
		const TCHAR* Who = S == 0 ? TEXT("CAPTAIN") : TEXT("FIRST OFFICER");
		K.Control(Who, TEXT("TILLER"), ECockpitControl::Knob, E(0.37, Y + Out * 0.47, -0.455), 0.05, TEXT("steers the nose wheel on the ground, up to 70 degrees"));
		K.Control(Who, TEXT("A/P DISCONNECT"), ECockpitControl::Button, E(0.55, Y + Out * 0.17, -0.49), 0.02, TEXT("button on the yoke's outer horn, disconnects the autopilot"));
		K.Control(Who, TEXT("STAB TRIM"), ECockpitControl::Toggle, E(0.55, Y + Out * 0.17, -0.47), 0.02, TEXT("pair of switches on the yoke, trims the nose up or down"));
		K.Control(Who, TEXT("MIC"), ECockpitControl::Toggle, E(0.55, Y - Out * 0.17, -0.49), 0.02, TEXT("push to talk on the selected radio"));
		// The console's finish: a bevel down its inboard top edge, a darker top plate, the speaker
		// grille on its inboard face, a cup holder aft, the headset jacks and the map light.
		const double Yi = Y + Out * 0.42, Ztop = -0.48;
		K.Body.Quad(E(0.55, Yi + Out * 0.03, Ztop + 0.001), E(-0.45, Yi + Out * 0.03, Ztop + 0.001), E(-0.45, Yi - Out * 0.004, Ztop - 0.035), E(0.55, Yi - Out * 0.004, Ztop - 0.035),
			FVector(0, -Out, 1).GetSafeNormal(), Tan777 * 0.65f);
		K.Body.Box(E(0.53, Y + Out * 0.54, Ztop), E(-0.43, Y + Out * 0.705, Ztop + 0.002), Tan777 * 0.55f);
		{
			// A rounded nosing along the console's inboard top edge, where a hand rests.
			const FMatScope M(K.Body, ECockpitMat::Lining);
			K.Body.Rod(E(0.55, Yi + Out * 0.012, Ztop - 0.012), E(-0.45, Yi + Out * 0.012, Ztop - 0.012), 0.016, Tan777 * 0.7f, 16);
		}
		const FFace Inboard = FFace::Axes(E(-0.12, Yi - Out * 0.0045, -0.7), FVector(Out, 0, 0), FVector(0, 0, 1), E(-0.12, Y, -0.7));
		Inboard.Rect(K.Body, -0.13, -0.06, 0.13, 0.06, 0.0, Bezel);
		for (int32 Sl = 0; Sl < 7; ++Sl)
		{
			Inboard.Rect(K.Body, -0.12, -0.05 + Sl * 0.0165, 0.12, -0.044 + Sl * 0.0165, 0.001, Hood777 * 2.2f);
		}
		K.Label(Inboard, 0, 0.075, TEXT("SPEAKER"), 0.008);
		K.Body.Tube(E(-0.36, Y + Out * 0.47, Ztop - 0.06), E(-0.36, Y + Out * 0.47, Ztop + 0.012), 0.04, 0.04, Hood777 * 2.0f, 12);
		K.Body.Tube(E(-0.36, Y + Out * 0.47, Ztop + 0.0), E(-0.36, Y + Out * 0.47, Ztop + 0.013), 0.032, 0.032, Bezel, 12);
		const FFace Jacks = FFace::Flat(E(-0.25, Y + Out * 0.645, Ztop + 0.003));
		Jacks.Rect(K.Body, -0.045, -0.03, 0.045, 0.03, 0.0, Hood777 * 1.5f);
		for (const double U : { -0.02, 0.02 })
		{
			Jacks.Block(K.Body, U - 0.006, -0.006, U + 0.006, 0.006, 0.003, Steel777);
		}
		K.Label(Jacks, 0, 0.018, TEXT("MIC   PHONE"), 0.006);
		K.Control(Who, TEXT("HEADSET JACKS"), ECockpitControl::Button, E(-0.25, Y + Out * 0.645, Ztop + 0.005), 0.03, TEXT("boom mic and headphone jacks"));
		K.Body.Tube(E(-0.42, Y + Out * 0.69, Ztop), E(-0.38, Y + Out * 0.69, Ztop + 0.16), 0.008, 0.008, Bezel, 8);   // map light stalk
		K.Body.Tube(E(-0.38, Y + Out * 0.69, Ztop + 0.16), E(-0.31, Y + Out * 0.67, Ztop + 0.18), 0.022, 0.018, Bezel, 10);
		K.Control(Who, TEXT("MAP LIGHT"), ECockpitControl::Knob, E(-0.33, Y + Out * 0.675, Ztop + 0.175), 0.03, TEXT("swivelling map light for charts"));
	}
	{
		const FMatScope M(K.Body, ECockpitMat::Lining);
		AftWall777(K, E, -1.4, Floor);
	}
}

void BuildAirbusDeck(const FCockpitKit& K)
{
	const double C = FMath::Abs(K.Spec.Eye.Y);
	const FEye E { K, C };
	const double Floor = -1.20;
	const FLinearColor Blue = AirbusBlue;

	// Main panel: the captain's, centre and first officer's blocks, leaning back 20 degrees.
	const FFace Mip = FFace::Panel(E(0.78, C, -0.42), 20.0);
	Mip.Rect(K.Body, -0.774, -0.275, -0.246, 0.275, 0.0, Blue);
	Mip.Rect(K.Body, -0.2455, -0.375, 0.2455, 0.275, 0.0, Blue);
	Mip.Rect(K.Body, 0.246, -0.275, 0.774, 0.275, 0.0, Blue);
	// Six 7.25 inch displays: PFD and ND for each pilot, the E/WD over the SD in the centre.
	const double Case = 0.184, Pic = 0.159;
	K.Display(Mip, -0.63, 0.09, Case, Pic, ECockpitDisplay::Pfd);
	K.Display(Mip, -0.41, 0.09, Case, Pic, ECockpitDisplay::Nd);
	K.Display(Mip, 0, 0.09, Case, Pic, ECockpitDisplay::Eicas);
	K.Display(Mip, 0, -0.13, Case, Pic, ECockpitDisplay::Lower);
	K.Display(Mip, 0.41, 0.09, Case, Pic, ECockpitDisplay::Nd);
	K.Display(Mip, 0.63, 0.09, Case, Pic, ECockpitDisplay::Pfd);
	const FFace Face { Mip.P(0, 0, 0.004), Mip.Right, Mip.Up, Mip.Normal };
	// The ISIS left of the E/WD, the gear indicator and lever left of the SD, autobrake buttons and
	// the brake triple indicator under them, the clock right of the SD.
	Face.Block(K.Body, -0.24, 0.08, -0.16, 0.16, 0.01, Bezel);
	K.Light(Face, -0.20, 0.135, 0.06, 0.03, 0.011, Cyan * 0.6f);
	K.Light(Face, -0.20, 0.105, 0.06, 0.03, 0.011, Tan * 3.0f);
	for (int32 L = 0; L < 3; ++L)
	{
		K.Light(Face, -0.215 + 0.02 * L, -0.02, 0.015, 0.012, 0.002, Green);
	}
	Face.Rect(K.Body, -0.205, -0.21, -0.175, -0.07, 0.001, Bezel);
	K.Label(Face, -0.19, -0.05, TEXT("L/G"), 0.009);
	K.Label(Face, -0.13, -0.105, TEXT("AUTO/BRK"), 0.007);
	const TCHAR* const Brakes[] = { TEXT("LO"), TEXT("MED"), TEXT("MAX") };
	{
		const FVector At = Face.P(-0.19, -0.13, 0.0);
		FDeck* G = K.Pivot(UCockpitComponent::Gear, At);
		G->Box(At + FVector(0, -0.008, -0.008), At + FVector(0.09, 0.008, 0.008), Knob * 0.5f);
		G->Box(At + FVector(0.07, -0.025, -0.025), At + FVector(0.1, 0.025, 0.025), Knob);   // the wheel-shaped knob
	}
	for (int32 B = 0; B < 3; ++B)
	{
		Face.Block(K.Body, -0.145, -0.215 + 0.035 * B, -0.115, -0.185 + 0.035 * B, 0.012, Bezel);
		K.Light(Face, -0.13, -0.2 + 0.035 * B, 0.022, 0.008, 0.013, Green * 0.6f);
		K.Label(Face, -0.13, -0.207 + 0.035 * B, Brakes[B], 0.0055, 0.0125);
	}
	K.Dial(Face, -0.20, -0.32, 0.03, Bezel);
	K.Dial(Face, 0.19, -0.13, 0.03, Bezel);
	K.Light(Face, 0.19, -0.13, 0.03, 0.012, 0.037, Green * 0.5f);
	// Lighting knobs along the top of each pilot's block.
	for (const double S : { -1.0, 1.0 })
	{
		for (int32 N = 0; N < 4; ++N)
		{
			K.Dial(Face, S * (0.42 + 0.06 * N), 0.24, 0.01, Bezel);
		}
	}

	// Glareshield: warning lights, EFIS panel, FCU, EFIS panel, warning lights.
	const double PanelTopX = 0.78 - FMath::Tan(FMath::DegreesToRadians(20.0)) * (-0.18 + 0.42);
	double Gw;
	const FFace G = Glareshield(K, E, 0.55, 1.04, -0.18, -0.08, 0.81, PanelTopX, Gw);
	const double KnobsU[] = { -0.19, -0.09, 0.0, 0.09, 0.19 };
	Mcp(K, G, 0.48, 0.09, KnobsU);
	for (const double S : { -1.0, 1.0 })
	{
		const double WarnU = FMath::Min(0.71, Gw - 0.05);
		Efis(K, G, S * FMath::Min(0.49, (0.24 + WarnU - 0.05) / 2), FMath::Min(0.28, WarnU - 0.05 - 0.25), 0.09, Blue);
		Warnings(K, G, S * WarnU, 0.04);
	}

	// Overhead: three columns of sub-panels, sloping up aft, then the circuit breakers behind.
	// The A320's overhead from the windshield back: exterior lights, the APU and signs, wipers and
	// anti-ice; the ADIRS, electrics and air conditioning; hydraulics, fuel and the engines; window
	// heat, the evacuation panel and cargo smoke. They work the same systems as the 777's switches.
	const FVector2D Edge[] = { { 0.40, 0.30 }, { -0.55, 0.62 } };
	{
		const double Cl = -0.325, C0 = -0.11, C1 = 0.11, Cr = 0.325;
		const FOverheadPanel Panels[] = {
			{ 0, 0.0, 0.18, Cl, C0, TEXT("EXT LT"),
				TEXT("Y STROBE: white strobes;Y BEACON: red beacons;Y WING: wing lights;Y NAV & LOGO: navigation and logo lights|Y RWY TURN OFF: runway turnoff lights;Y LAND L: left landing light;Y LAND R: right landing light;Y NOSE: nose taxi light") },
			{ 0, 0.0, 0.18, C0, C1, TEXT("APU   SIGNS"),
				TEXT("L APU MASTER SW: APU master switch and start, OFF, ON or START|K SEATBELTS: seatbelt signs, OFF, AUTO or ON;K NO SMOKING: no smoking signs, OFF, AUTO or ON") },
			{ 0, 0.0, 0.18, C1, Cr, TEXT("WIPER   ANTI ICE"),
				TEXT("K WIPER L: captain's windshield wiper, OFF, INT, LOW or HIGH;K WIPER R: first officer's windshield wiper, OFF, INT, LOW or HIGH|"
					 "K ENG ANTI-ICE L: engine 1 anti-ice, OFF, AUTO or ON;K WING ANTI-ICE: wing anti-ice, OFF, AUTO or ON;K ENG ANTI-ICE R: engine 2 anti-ice, OFF, AUTO or ON") },
			{ 0, 0.18, 0.45, Cl, C0, TEXT("ADIRS   EMER EXIT LT   OXYGEN"),
				TEXT("P ADIRS: powers the air data and inertial reference system|G EMER LIGHTS: emergency lights, OFF, ARMED or ON;G PASS OXYGEN: drops the cabin oxygen masks") },
			{ 0, 0.18, 0.45, C0, C1, TEXT("ELEC"),
				TEXT("P BAT 1: connects the batteries;P EXT PWR: connects ground power|P GEN 1: engine 1 generator;P APU GEN: APU generator;P GEN 2: engine 2 generator|P BUS TIE: bus tie contactors, ISLN or AUTO") },
			{ 0, 0.18, 0.45, C1, Cr, TEXT("AIR COND   CABIN PRESSURIZATION"),
				TEXT("P PACK 1: pack 1;P PACK 2: pack 2|P ENG 1 BLEED: engine 1 bleed valve;P APU BLEED: APU bleed valve;P ENG 2 BLEED: engine 2 bleed valve|"
					 "K LANDING ALT: the landing altitude the cabin is brought down to, AUTO, 0, 1000, 2000, 3000, 4000, 5000, 6000 or 8000") },
			{ 0, 0.45, 0.72, Cl, C0, TEXT("HYD"),
				TEXT("P ENG 1 PUMP: green system engine pump;P ENG 2 PUMP: yellow system engine pump|P BLUE ELEC PUMP: blue system electric pump;P YELLOW ELEC PUMP: yellow system electric pump") },
			{ 0, 0.45, 0.72, C0, C1, TEXT("FUEL"),
				TEXT("P L TK PUMP 1: left tank pump 1;P L TK PUMP 2: left tank pump 2;P CTR TK PUMP 1: centre tank pump 1;P CTR TK PUMP 2: centre tank pump 2;P R TK PUMP 1: right tank pump 1;P R TK PUMP 2: right tank pump 2|P X FEED: crossfeed valve") },
			{ 0, 0.45, 0.72, C1, Cr, TEXT("ENG"),
				TEXT("P EEC MODE L: engine 1 FADEC, NORM or ALTN;P EEC MODE R: engine 2 FADEC, NORM or ALTN|L ENG START 1: engine 1 start, NORM or START;L IGNITION: igniters 1, 2 or BOTH;L ENG START 2: engine 2 start, NORM or START") },
			{ 0, 0.72, 1.0, Cl, C0, TEXT("WINDOW HEAT"), TEXT("P WDO HEAT L FWD: heats the captain's windshield;P WDO HEAT R FWD: heats the first officer's windshield") },
			{ 0, 0.72, 1.0, C0, C1, TEXT("EVAC"), TEXT("P EVAC COMMAND: sounds the evacuation alarm in the cabin;P EVAC HORN: silences the evacuation horn") },
			{ 0, 0.72, 1.0, C1, Cr, TEXT("CARGO SMOKE"), TEXT("G CARGO FIRE FWD: arms the forward cargo fire bottle;P CARGO DISCH: discharges the armed cargo fire bottle;G CARGO FIRE AFT: arms the aft cargo fire bottle") },
		};
		SystemOverhead(K, E, Edge, 0.325, Blue, Panels);
	}
	{
		const FFace Cb = FFace::Axes(E(-0.85, C, 0.64), FVector(0, 1, 0), FVector(-1, 0, 0), E(0, 0, 0));
		Cb.Rect(K.Body, -0.325, -0.175, 0.325, 0.175, 0.0, Blue * 0.7f);
		K.Body.Buttons(K.Lit, Cb.P(-0.31, -0.16, 0.002), Cb.Right, Cb.Up, Cb.Normal, 30, 14, 0.021, 702);
	}

	// Pedestal: the forward part sloping up to the panel with the MCDUs, then the thrust levers.
	Stand(K, E, 0.55, 0.05, 0.515, -0.55, -0.60, Floor, Blue * 0.8f);
	const FFace Fwd = StandTop(E, 0.55, 0.05, -0.55, -0.60);
	Fwd.Rect(K.Body, -0.2575, -0.25, 0.2575, 0.25, 0.001, Blue);
	K.Body.Buttons(K.Lit, Fwd.P(-0.2, 0.17, 0.002), Fwd.Right, Fwd.Up, Fwd.Normal, 10, 2, 0.04, 711);   // switching panel and ECP
	Cdu(K, Fwd, -0.16, 0.0, 0.146, 0.23);
	Cdu(K, Fwd, 0.16, 0.0, 0.146, 0.23);
	Stand(K, E, 0.05, -0.37, 0.41, -0.60, -0.60, Floor, Blue * 0.8f);
	const FFace Aft = StandTop(E, 0.05, -0.37, -0.60, -0.60);
	Aft.Rect(K.Body, -0.205, -0.21, 0.205, 0.21, 0.001, Blue);
	PanelGrid(K, Aft, -0.2, -0.2, -0.06, 0.2, 1, 3, Blue, 721);    // RMP, ACP on the left
	PanelGrid(K, Aft, 0.06, -0.2, 0.2, 0.2, 1, 3, Blue, 722);      // and the right
	for (const double S : { -1.0, 1.0 })
	{
		const EPart P = S < 0 ? UCockpitComponent::Throttle1 : UCockpitComponent::Throttle2;
		Lever(K, P, E(0.05, C + S * 0.04, -0.60), 0.17, FVector(0.03, 0.045, 0.035), Knob * 0.9f);
		TrimWheel(K, E(0.05, C + S * 0.27, -0.66), 0.20, 0.03);
		K.Dial(StandTop(E, -0.06, -0.18, -0.60, -0.60), S * 0.06, 0.0, 0.012, Red * 0.4f);   // engine masters
	}
	K.Dial(StandTop(E, -0.06, -0.18, -0.60, -0.60), 0, 0, 0.015, Bezel);                       // engine mode selector
	K.Dial(StandTop(E, -0.24, -0.36, -0.60, -0.60), -0.10, 0, 0.025, Knob * 0.6f);             // parking brake
	{
		const FFace Eng = StandTop(E, -0.06, -0.18, -0.60, -0.60), Park = StandTop(E, -0.24, -0.36, -0.60, -0.60);
		K.Label(Eng, -0.06, 0.03, TEXT("ENG 1"), 0.007, 0.002);
		K.Label(Eng, 0.06, 0.03, TEXT("ENG 2"), 0.007, 0.002);
		K.Label(Eng, 0, -0.03, TEXT("MODE"), 0.006, 0.002);
		K.Label(Park, -0.10, 0.045, TEXT("PARK BRK"), 0.008, 0.002);
		K.Label(FFace::Flat(E(-0.06, C + 0.11, -0.598)), 0, 0, TEXT("FLAPS"), 0.009);
		K.Label(FFace::Flat(E(-0.02, C - 0.11, -0.598)), 0, 0, TEXT("SPEED BRAKE"), 0.007);
	}
	Lever(K, UCockpitComponent::Speedbrake, E(0.05, C - 0.11, -0.60), 0.18, FVector(0.02, 0.03, 0.02), Knob * 0.3f);
	Lever(K, UCockpitComponent::Flaps, E(0.0, C + 0.11, -0.60), 0.15, FVector(0.03, 0.04, 0.025), Knob);

	// Side sticks and tillers on the outboard consoles, pedals and seats.
	for (const double S : { 0.0, 1.0 })
	{
		const double Y = S * 2 * C, Out = S == 0 ? -1.0 : 1.0;
		K.Body.Box(E(0.42, Y + Out * 0.43, Floor), E(-0.12, Y + Out * 0.68, -0.75), Blue * 0.8f);
		const FVector Base = E(0.28, Y + Out * 0.52, -0.75);
		FDeck* Stick = K.Pivot(S == 0 ? UCockpitComponent::YokeL : UCockpitComponent::YokeR, Base);
		Stick->Box(Base + FVector(-0.05, -0.05, -0.005), Base + FVector(0.05, 0.05, 0.02), Bezel);
		FDeck* Grip = K.Pivot(S == 0 ? UCockpitComponent::WheelL : UCockpitComponent::WheelR, Base + FVector(0, 0, 0.02));
		Grip->Box(Base + FVector(-0.012, -0.012, 0.02), Base + FVector(0.012, 0.012, 0.06), Glare);
		Grip->Box(Base + FVector(-0.03, -0.02, 0.06), Base + FVector(0.025, 0.02, 0.15), Glare * 2.0f);
		Grip->Box(Base + FVector(-0.035, -0.012, 0.14), Base + FVector(-0.02, 0.012, 0.155), Red * 0.6f);   // takeover button
		K.Body.Box(E(0.48, Y + Out * 0.61, -0.76), E(0.36, Y + Out * 0.49, -0.74), Glare);                    // tiller
		Pedals(K, S == 0, E(0.95, Y, -1.05), 0.10, 0.08, 0.18);
		Seat(K, E, Y, -0.10, -0.75, 0.5, 0.05, Tan * 0.5f);
	}
	AftWall(K, E, -0.9, Floor);
}

void BuildG1000Deck(const FCockpitKit& K)
{
	const double C = 0.26;   // the cabin centreline, right of the pilot
	const FEye E { K, C };
	const double Floor = -1.07;

	// The panel: 1.03 m wide, flat, leaning back 5 degrees, from 0.60 to 0.13 m below the eye.
	const FFace P = FFace::Panel(E(0.50, C, -0.365), 5.0);
	P.Rect(K.Body, -0.515, -0.235, 0.515, 0.235, 0.0, CessnaGrey);
	const FFace F { P.P(0, 0, 0.003), P.Right, P.Up, P.Normal };
	// PFD in front of the pilot, the audio panel, then the MFD just right of the centreline, each
	// picture filling its 4:3 glass.
	K.Display(F, -0.26, 0.125, 0.300, 0.196, 0.211, 0.158, 0.01, ECockpitDisplay::Pfd);
	K.Display(F, 0.10, 0.125, 0.300, 0.196, 0.211, 0.158, 0.01, ECockpitDisplay::Nd);
	for (const double U : { -0.26, 0.10 })
	{
		const FFace Glass { F.P(0, 0, 0.0125), F.Right, F.Up, F.Normal };
		Glass.Rect(K.Body, U - 0.106, 0.056, U + 0.106, 0.214, -0.0002, Bezel * 0.5f);
		K.Body.Buttons(K.Lit, Glass.P(U - 0.135, 0.035), F.Right, F.Up, F.Normal, 12, 1, 0.0225, int32(U * 100) + 900);   // softkeys
		K.Dial(Glass, U - 0.135, 0.19, 0.01, Bezel * 3.0f);
		K.Dial(Glass, U + 0.135, 0.19, 0.01, Bezel * 3.0f);
		K.Label(Glass, U - 0.135, 0.17, TEXT("NAV"), 0.005);
		K.Label(Glass, U + 0.135, 0.17, TEXT("COM"), 0.005);
	}
	// The MFD's flight plan keys, down its right bezel: direct-to, FPL, CLR and ENT, and the FMS
	// knob under them that moves the cursor down the flight plan page.
	{
		const FFace Glass { F.P(0, 0, 0.0125), F.Right, F.Up, F.Normal };
		const double Ku = 0.10 + 0.135;
		const TCHAR* const Keys[] = { TEXT("D->"), TEXT("FPL"), TEXT("CLR"), TEXT("ENT") };
		const TCHAR* const Does[] = { TEXT("direct-to: fly straight to the waypoint under the flight plan cursor"),
			TEXT("flight plan page on the MFD, or back to the map"), TEXT("clear: back to the map"), TEXT("enter: direct to the waypoint under the cursor") };
		for (int32 I = 0; I < 4; ++I)
		{
			const double V = 0.145 - 0.024 * I;
			Glass.Block(K.Body, Ku - 0.012, V - 0.008, Ku + 0.012, V + 0.008, 0.004, Bezel * 2.0f);
			K.Label(Glass, Ku, V, Keys[I], 0.004);
			K.Control(TEXT("MFD"), Keys[I], ECockpitControl::Button, Glass.P(Ku, V, 0.005), 0.01, Does[I]);
		}
		K.Dial(Glass, Ku, 0.05, 0.011, Bezel * 3.0f);
		K.Label(Glass, Ku, 0.03, TEXT("FMS"), 0.0045);
		K.Control(TEXT("MFD"), TEXT("FMS"), ECockpitControl::Knob, Glass.P(Ku, 0.05, 0.012), 0.012, TEXT("flight management knob: moves the cursor on the flight plan page"));
	}
	F.Block(K.Body, -0.109, 0.027, -0.051, 0.223, 0.012, Bezel);   // GMA 1347 audio panel
	K.Body.Buttons(K.Lit, F.P(-0.105, 0.04, 0.012), F.Right, F.Up, F.Normal, 2, 8, 0.024, 901);
	// The pilot's switches: standby battery, master and avionics rockers, dimmers.
	F.Block(K.Body, -0.495, 0.03, -0.445, 0.07, 0.008, Bezel);
	for (int32 R = 0; R < 2; ++R)
	{
		F.Block(K.Body, -0.495 + 0.026 * R, -0.02, -0.475 + 0.026 * R, 0.02, 0.012, Red * 0.5f);
		F.Block(K.Body, -0.495 + 0.026 * R, -0.07, -0.475 + 0.026 * R, -0.03, 0.012, Bezel * 2.0f);
	}
	for (int32 N = 0; N < 4; ++N)
	{
		K.Dial(F, -0.49 + 0.016 * N, -0.11, 0.006, Bezel);
	}
	K.Label(F, -0.47, 0.08, TEXT("STBY BATT"), 0.006);
	K.Label(F, -0.472, 0.025, TEXT("MASTER"), 0.005);
	K.Label(F, -0.472, -0.025, TEXT("AVIONICS"), 0.0045);
	K.Label(F, -0.466, -0.125, TEXT("DIMMING"), 0.005);
	// The switch row under the PFD.
	for (int32 N = 0; N < 9; ++N)
	{
		F.Block(K.Body, -0.40 + 0.027 * N, -0.025, -0.385 + 0.027 * N, 0.01, 0.01, Bezel * 3.0f);
	}
	// Standby airspeed, attitude and altimeter in a row under the audio panel, the autopilot under them.
	for (int32 N = 0; N < 3; ++N)
	{
		const double U = -0.15 + 0.09 * N;
		K.Dial(F, U, -0.055, 0.04, Bezel, false);
		K.Light(F, U, N == 1 ? -0.0425 : -0.055, 0.05, N == 1 ? 0.025 : 0.05, 0.049, N == 1 ? Cyan * 0.5f : White * 0.2f);
		if (N == 1)
		{
			K.Light(F, U, -0.0675, 0.05, 0.025, 0.049, Tan * 3.0f);
		}
	}
	F.Block(K.Body, -0.14, -0.135, 0.02, -0.095, 0.01, Bezel);
	K.Light(F, -0.08, -0.115, 0.07, 0.015, 0.011, Green * 0.5f);
	// Circuit breakers along the bottom left, the ignition key.
	for (int32 R = 0; R < 2; ++R)
	{
		for (int32 N = 0; N < 18; ++N)
		{
			K.Dial(F, -0.50 + 0.017 * N, -0.185 - 0.04 * R, 0.006, Bezel * 2.0f);
		}
	}
	K.Dial(F, -0.48, -0.15, 0.02, Bezel);
	// ELT and Hobbs meter, cabin heat and air.
	F.Block(K.Body, 0.28, 0.18, 0.32, 0.21, 0.006, Bezel);
	F.Block(K.Body, 0.34, 0.18, 0.38, 0.21, 0.006, Bezel);
	K.Dial(F, 0.26, -0.205, 0.015, Knob * 0.5f);
	K.Dial(F, 0.32, -0.205, 0.015, Knob * 0.5f);
	K.Label(F, 0.26, -0.178, TEXT("CABIN HT"), 0.006);
	K.Label(F, 0.32, -0.178, TEXT("CABIN AIR"), 0.006);
	K.Label(F, -0.09, -0.222, TEXT("THROTTLE"), 0.007);
	K.Label(F, 0.01, -0.222, TEXT("MIXTURE"), 0.007);
	K.Label(F, 0.14, -0.06, TEXT("FLAPS"), 0.008);
	// Throttle (black, slides in with power), mixture (red), flap switch with its scale.
	{
		const FVector At = F.P(-0.09, -0.185, 0.0);
		FDeck* T = K.Pivot(UCockpitComponent::Throttle1, At);
		T->Box(At + FVector(-0.02, -0.006, -0.006), At + FVector(0.1, 0.006, 0.006), Knob * 0.5f);
		T->Box(At + FVector(0.09, -0.02, -0.02), At + FVector(0.12, 0.02, 0.02), Glare);
		const FVector Mx = F.P(0.01, -0.185, 0.0);
		K.Body.Box(Mx + FVector(0, -0.005, -0.005), Mx + FVector(0.09, 0.005, 0.005), Knob * 0.5f);
		K.Body.Box(Mx + FVector(0.08, -0.0175, -0.0175), Mx + FVector(0.11, 0.0175, 0.0175), Red * 0.6f);
	}
	F.Rect(K.Body, 0.125, -0.215, 0.135, -0.075, 0.001, Bezel);
	for (int32 N = 0; N < 4; ++N)
	{
		K.Light(F, 0.115, -0.08 - 0.045 * N, 0.012, 0.003, 0.002, White * 0.5f);
		const TCHAR* const Marks[] = { TEXT("UP"), TEXT("10"), TEXT("20"), TEXT("FULL") };
		K.Label(F, 0.093, -0.08 - 0.045 * N, Marks[N], 0.006);
	}
	{
		const FVector At = F.P(0.14, -0.135, 0.0);
		FDeck* Fl = K.Pivot(UCockpitComponent::Flaps, At);
		Fl->Box(At + FVector(0, -0.006, -0.006), At + FVector(0.05, 0.006, 0.006), Knob * 0.5f);
		Fl->Box(At + FVector(0.04, -0.02, -0.01), At + FVector(0.06, 0.02, 0.01), White);
	}
	// The glareshield over the panel, rising to the windshield's foot, and the compass on top.
	{
		double W, Top, Bottom;
		K.Section(K.Spec.Eye.X - 0.45, W, Top, Bottom);
		const double Hw = FMath::Min(0.53, W);
		K.Body.Quad(E(0.40, C - Hw, -0.12), E(0.60, C - Hw, -0.15), E(0.60, C + Hw, -0.15), E(0.40, C + Hw, -0.12), FVector(0, 0, 1), CessnaGrey * 0.8f);
		K.Body.Quad(E(0.40, C - Hw, -0.14), E(0.40, C + Hw, -0.14), E(0.40, C + Hw, -0.12), E(0.40, C - Hw, -0.12), FVector(1, 0, 0), CessnaGrey * 0.8f);
		K.Body.Quad(E(0.40, C - Hw, -0.14), E(0.50, C - Hw, -0.135), E(0.50, C + Hw, -0.135), E(0.40, C + Hw, -0.14), FVector(0, 0, -1), CessnaGrey * 0.6f);
	}
	K.Body.Box(E(0.485, C - 0.035, 0.07), E(0.415, C + 0.035, 0.13), Bezel);
	// The lower panel back to the firewall, and the pedestal with the trim wheel and fuel selector.
	K.Body.Quad(E(0.50, C - 0.515, -0.60), E(0.98, C - 0.515, Floor), E(0.98, C + 0.515, Floor), E(0.50, C + 0.515, -0.60), FVector(0.6, 0, 0.8), CessnaGrey * 0.7f);
	K.Body.Box(E(0.70, C - 0.105, Floor), E(0.48, C + 0.105, -0.60), CessnaGrey * 0.9f);
	TrimWheel(K, E(0.55, C - 0.12, -0.80), 0.18, 0.025);
	K.Body.Box(E(0.50, C - 0.06, Floor), E(0.40, C + 0.06, Floor + 0.02), Bezel);
	K.Body.Box(E(0.47, C - 0.012, Floor + 0.02), E(0.43, C + 0.012, Floor + 0.06), Red * 0.5f);
	K.Label(FFace::Flat(E(0.49, C, Floor + 0.021)), 0, 0, TEXT("BOTH"), 0.012);
	K.Label(FFace::Flat(E(0.415, C, Floor + 0.021)), 0, 0, TEXT("FUEL"), 0.01);

	// Yokes: a shaft from the panel (sliding in and out) and the ram's-horn wheel on its end.
	for (const double S : { 0.0, 1.0 })
	{
		const double Y = S * 0.52;
		const FVector Exit = E(0.50, Y, -0.38);
		FDeck* Col = K.Pivot(S == 0 ? UCockpitComponent::YokeL : UCockpitComponent::YokeR, Exit);
		Col->Box(E(0.55, Y - 0.0175, -0.3975), E(0.33, Y + 0.0175, -0.3625), Knob * 0.2f);
		const FVector Hub = E(0.32, Y, -0.36);
		FDeck* W = K.Pivot(S == 0 ? UCockpitComponent::WheelL : UCockpitComponent::WheelR, Hub);
		W->Box(Hub + FVector(-0.01, -0.04, -0.035), Hub + FVector(0.03, 0.04, 0.03), Glare);
		W->Box(Hub + FVector(0, -0.165, -0.015), Hub + FVector(0.025, 0.165, 0.012), Glare);
		for (const double H : { -1.0, 1.0 })
		{
			W->Box(Hub + FVector(0, H * 0.165 - 0.018, -0.015), Hub + FVector(0.03, H * 0.165 + 0.018, 0.105), Glare);
		}
		Pedals(K, S == 0, E(0.82, Y, -0.92), 0.11, 0.07, 0.14);
		Seat(K, E, Y, -0.05, -0.67, 0.45, 0.02, Tan * 0.7f);
	}
}
