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
void BoeingYoke(const FCockpitKit& K, bool bLeft, const FVector& Base, const FVector& Hub, double TopW, double BottomW, double Height)
{
	FDeck* Col = K.Pivot(bLeft ? UCockpitComponent::YokeL : UCockpitComponent::YokeR, Base);
	const FVector Mid = (Base + Hub) / 2;
	Col->Box(FVector(Base.X - 0.04, Base.Y - 0.04, Base.Z), FVector(Mid.X + 0.04, Base.Y + 0.04, Mid.Z), Glare);
	Col->Box(FVector(Mid.X - 0.035, Base.Y - 0.035, Mid.Z), FVector(Hub.X + 0.035, Base.Y + 0.035, Hub.Z - 0.02), Glare);
	Col->Box(FVector(Base.X - 0.09, Base.Y - 0.09, Base.Z), FVector(Base.X + 0.09, Base.Y + 0.09, Base.Z + 0.1), Bezel);
	FDeck* W = K.Pivot(bLeft ? UCockpitComponent::WheelL : UCockpitComponent::WheelR, Hub);
	const double G = 0.017, T = TopW / 2, B = BottomW / 2, H = Height / 2;
	W->Box(Hub + FVector(-0.03, -0.05, -0.04), Hub + FVector(0.02, 0.05, 0.04), Glare);
	W->Box(Hub + FVector(-0.015, -T, H - G), Hub + FVector(0.015, T, H + G), Glare);
	W->Box(Hub + FVector(-0.015, -B, -H - G), Hub + FVector(0.015, B, -H + G), Glare);
	for (const double S : { -1.0, 1.0 })
	{
		// The horns: grips running from the bottom bar's end up to the top bar's.
		W->Box(Hub + FVector(-0.017, S * B - G, -H), Hub + FVector(0.017, S * B + G, 0), Glare * 2.5f);
		W->Box(Hub + FVector(-0.017, S * (B + T) / 2 - G, 0), Hub + FVector(0.017, S * (B + T) / 2 + G, H), Glare * 2.5f);
		W->Box(Hub + FVector(-0.017, S * T - G, H - 0.06), Hub + FVector(0.017, S * T + G, H), Glare * 2.5f);
	}
	W->Box(Hub + FVector(0.0, -0.05, -0.02), Hub + FVector(0.025, 0.05, 0.02), Bezel);   // the checklist clip
}

void Pedals(const FCockpitKit& K, bool bLeft, const FVector& Centre, double Spread, double W, double H)
{
	for (const double S : { -1.0, 1.0 })
	{
		const EPart P = bLeft ? (S < 0 ? UCockpitComponent::PedalLL : UCockpitComponent::PedalLR) : (S < 0 ? UCockpitComponent::PedalRL : UCockpitComponent::PedalRR);
		const FVector At = Centre + FVector(0, S * Spread, 0);
		FDeck* D = K.Pivot(P, At);
		D->Box(At + FVector(-0.015, -W / 2, -H / 2), At + FVector(0.015, W / 2, H / 2), Bezel);
		D->Box(At + FVector(0.015, -0.015, -H / 2), At + FVector(0.12, 0.015, -H / 2 + 0.03), Glare);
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

/** A CDU: the case, its dark screen with a few green and white lines, and the key grid under it. */
void Cdu(const FCockpitKit& K, const FFace& F, double U, double V, double W, double H)
{
	F.Block(K.Body, U - W / 2, V - H / 2, U + W / 2, V + H / 2, 0.01, BoeingGrey * 0.9f);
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
		const FVector2D Edge[] = { { 0.35, 0.17 }, { -0.25, 0.39 }, { -0.65, 0.46 } };
		Overhead(K, E, Edge, 0.425, Grey, 501);
	}
	else
	{
		const FVector2D Edge[] = { { 0.34, 0.155 }, { -0.27, 0.455 }, { -0.62, 0.56 } };
		Overhead(K, E, Edge, 0.335, Grey, 511);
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
	const FVector2D Edge[] = { { 0.40, 0.30 }, { -0.55, 0.62 } };
	Overhead(K, E, Edge, 0.325, Blue, 701);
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
