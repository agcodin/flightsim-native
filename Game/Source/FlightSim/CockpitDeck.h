#pragma once

// Mesh building for the code-built cockpits (Cockpit.cpp and CockpitLayouts.cpp), in the aircraft
// model's frame: metres, x aft from the nose tip, y right, z up.

#include "CoreMinimal.h"
#include "Cockpit.h"
#include "FlightSimHUD.h"
#include "ProceduralMeshComponent.h"

namespace CockpitDeck
{
/** Model metres (x aft, y right, z up) to the component's centimetres (x forward). */
inline FVector ToUe(const FVector& B) { return FVector(-B.X * 100.0, B.Y * 100.0, B.Z * 100.0); }
inline FVector NormalToUe(const FVector& N) { return FVector(-N.X, N.Y, N.Z).GetSafeNormal(); }

inline const FLinearColor Lining(0.30f, 0.30f, 0.285f), PanelGrey(0.05f, 0.055f, 0.06f), Glare(0.018f, 0.018f, 0.02f),
	FloorCol(0.035f, 0.035f, 0.04f), SeatCol(0.05f, 0.045f, 0.04f), Bezel(0.012f, 0.012f, 0.014f), Knob(0.6f, 0.6f, 0.6f);

/**
 * The surface classes of /Game/Cockpit/M_CockpitPBR, carried in the vertex alpha as Class / 7. Each
 * picks a roughness, metalness and grain from the material's lookup texture
 * (Aircraft/cockpit_textures.py, in the same order).
 */
enum class ECockpitMat : uint8 { Paint, Lining, Foam, Carpet, Leather, Metal, Rubber, Fabric };

/** One mesh section's triangles, built in model metres relative to Origin (a part's pivot). */
struct FDeck
{
	TArray<FVector> V, N;
	TArray<int32> I;
	TArray<FVector2D> UV;
	TArray<FLinearColor> C;
	FVector Origin = FVector::ZeroVector;
	/** The class the next triangles get. */
	ECockpitMat Mat = ECockpitMat::Paint;
	/**
	 * Replace UV0 with a box projection in metres when the section is made, for the structure
	 * material's grain. Off for the screens, whose UV0 maps the picture.
	 */
	bool bBoxUV = false;

	void Tri(const FVector& A, const FVector& B, const FVector& Cc, const FVector& Na, const FVector& Nb, const FVector& Nc,
		const FLinearColor& Col, const FVector2D& Ua = FVector2D::ZeroVector, const FVector2D& Ub = FVector2D::ZeroVector, const FVector2D& Uc = FVector2D::ZeroVector)
	{
		const FVector Pa = ToUe(A - Origin), Pb = ToUe(B - Origin), Pc = ToUe(Cc - Origin);
		const FVector N0 = NormalToUe(Na), N1 = NormalToUe(Nb), N2 = NormalToUe(Nc);
		const int32 Base = V.Num();
		V.Append({ Pa, Pb, Pc });
		N.Append({ N0, N1, N2 });
		FLinearColor Tagged = Col;
		Tagged.A = float(Mat) / 7.f;
		C.Append({ Tagged, Tagged, Tagged });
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
	 * A round tube from A (radius Ra) to B (radius Rb), Sides facets with smooth normals, open at
	 * the ends: for yoke horns, columns and handles, where boxes look blocky.
	 */
	void Tube(const FVector& A, const FVector& B, double Ra, double Rb, const FLinearColor& Col, int32 Sides = 10)
	{
		const FVector Axis = (B - A).GetSafeNormal();
		const FVector Ux = FVector::CrossProduct(Axis, FMath::Abs(Axis.Z) < 0.9 ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
		const FVector Vy = FVector::CrossProduct(Axis, Ux);
		for (int32 K = 0; K < Sides; ++K)
		{
			const double A0 = 2 * PI * K / Sides, A1 = 2 * PI * (K + 1) / Sides;
			const FVector N0 = Ux * FMath::Cos(A0) + Vy * FMath::Sin(A0), N1 = Ux * FMath::Cos(A1) + Vy * FMath::Sin(A1);
			Tri(A + N0 * Ra, B + N0 * Rb, B + N1 * Rb, N0, N0, N1, Col, FVector2D(0, 0), FVector2D(1, 0), FVector2D(1, 1));
			Tri(A + N0 * Ra, B + N1 * Rb, A + N1 * Ra, N0, N1, N1, Col, FVector2D(0, 0), FVector2D(1, 1), FVector2D(0, 1));
		}
	}

	/** A solid rod: a tube from A to B with both ends capped flat, for grips and knobs. */
	void Rod(const FVector& A, const FVector& B, double R, const FLinearColor& Col, int32 Sides = 14)
	{
		Tube(A, B, R, R, Col, Sides);
		const FVector Axis = (B - A).GetSafeNormal();
		const FVector Ux = FVector::CrossProduct(Axis, FMath::Abs(Axis.Z) < 0.9 ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
		const FVector Vy = FVector::CrossProduct(Axis, Ux);
		for (int32 K = 0; K < Sides; ++K)
		{
			const double A0 = 2 * PI * K / Sides, A1 = 2 * PI * (K + 1) / Sides;
			const FVector P0 = (Ux * FMath::Cos(A0) + Vy * FMath::Sin(A0)) * R, P1 = (Ux * FMath::Cos(A1) + Vy * FMath::Sin(A1)) * R;
			Tri(A, A + P0, A + P1, -Axis, -Axis, -Axis, Col * 0.9f);
			Tri(B, B + P0, B + P1, Axis, Axis, Axis, Col * 0.9f);
		}
	}

	/** A flat round disc of radius R at Centre facing Normal, Out off it: a fastener head or a lens. */
	void Disc(const FVector& Centre, const FVector& Normal, double R, const FLinearColor& Col, int32 Sides = 10)
	{
		const FVector Ux = FVector::CrossProduct(Normal, FMath::Abs(Normal.Z) < 0.9 ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
		const FVector Vy = FVector::CrossProduct(Normal, Ux);
		for (int32 K = 0; K < Sides; ++K)
		{
			const double A0 = 2 * PI * K / Sides, A1 = 2 * PI * (K + 1) / Sides;
			Tri(Centre, Centre + (Ux * FMath::Cos(A0) + Vy * FMath::Sin(A0)) * R, Centre + (Ux * FMath::Cos(A1) + Vy * FMath::Sin(A1)) * R, Normal, Normal, Normal, Col);
		}
	}

	/** Tubes of radius R through the points in turn, with a ball-like joint at each bend. */
	void Path(TArrayView<const FVector> Points, double R, const FLinearColor& Col)
	{
		for (int32 J = 0; J + 1 < Points.Num(); ++J)
		{
			// Each run overlaps the next by its radius so the bends close up.
			const FVector Dir = (Points[J + 1] - Points[J]).GetSafeNormal();
			Tube(Points[J] - Dir * (J ? R * 0.6 : 0.0), Points[J + 1] + Dir * (J + 2 < Points.Num() ? R * 0.6 : 0.0), R, R, Col);
		}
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
				const ECockpitMat Was = Mat;
				Mat = ECockpitMat::Rubber;
				Quad(At - Right * H - Up * H, At + Right * H - Up * H, At + Right * H + Up * H, At - Right * H + Up * H, Normal, Bezel);
				Mat = Was;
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
		if (!bBoxUV)
		{
			Mesh->CreateMeshSection_LinearColor(Section, V, I, N, UV, C, {}, false);
			return;
		}
		// Each triangle has its own three vertices, so each can take the projection of the axis its
		// face is most square to, in metres, with the tangent along that projection's U.
		TArray<FVector2D> Box;
		TArray<FProcMeshTangent> Tangents;
		Box.SetNumUninitialized(V.Num());
		Tangents.SetNum(V.Num());
		for (int32 K = 0; K + 2 < V.Num(); K += 3)
		{
			const FVector Face = FVector::CrossProduct(V[K + 1] - V[K], V[K + 2] - V[K]).GetAbs();
			const int32 Axis = Face.X >= Face.Y && Face.X >= Face.Z ? 0 : Face.Y >= Face.Z ? 1 : 2;
			const int32 Ua = Axis == 0 ? 1 : 0, Va = Axis == 2 ? 1 : 2;
			FVector Tan = FVector::ZeroVector;
			Tan[Ua] = 1.0;
			for (int32 J = 0; J < 3; ++J)
			{
				// Part pivots move the origin but not the grain's scale; the offset keeps parts from
				// all starting on the same texel.
				const FVector P = (V[K + J] + ToUe(Origin)) * 0.01;
				Box[K + J] = FVector2D(P[Ua], P[Va]);
				Tangents[K + J] = FProcMeshTangent(Tan, false);
			}
		}
		Mesh->CreateMeshSection_LinearColor(Section, V, I, N, Box, C, Tangents, false);
	}
};

/** Builds with class M on D until the end of the scope. */
struct FMatScope
{
	FDeck& D;
	ECockpitMat Old;
	FMatScope(FDeck& InD, ECockpitMat M) : D(InD), Old(InD.Mat) { D.Mat = M; }
	~FMatScope() { D.Mat = Old; }
};

/**
 * A flat face to lay panel items on: Centre, Right (+y on the face) and Up, with Normal towards the
 * pilots. P(u, v, Out) is the point u right and v up from the centre, Out off the face.
 */
struct FFace
{
	FVector Centre, Right, Up, Normal;
	FVector P(double U, double V, double Out = 0.0) const { return Centre + Right * U + Up * V + Normal * Out; }
	/** A face at Centre facing aft (towards the pilots), its top leaning forward by LeanDeg. */
	static FFace Panel(const FVector& Centre, double LeanDeg)
	{
		const double A = FMath::DegreesToRadians(LeanDeg);
		FFace F;
		F.Centre = Centre;
		F.Right = FVector(0, 1, 0);
		F.Up = FVector(-FMath::Sin(A), 0, FMath::Cos(A));
		F.Normal = FVector(FMath::Cos(A), 0, FMath::Sin(A));
		return F;
	}
	/** A face lying flat (a pedestal or console top), Up pointing forward. */
	static FFace Flat(const FVector& Centre, double TiltDeg = 0.0)
	{
		const double A = FMath::DegreesToRadians(TiltDeg);
		FFace F;
		F.Centre = Centre;
		F.Right = FVector(0, 1, 0);
		F.Up = FVector(-FMath::Cos(A), 0, FMath::Sin(A));
		F.Normal = FVector(FMath::Sin(A), 0, FMath::Cos(A));
		return F;
	}
	/** A face with the given axes, its normal turned towards Towards (the pilots). */
	static FFace Axes(const FVector& Centre, const FVector& Right, const FVector& Up, const FVector& Towards)
	{
		FFace F;
		F.Centre = Centre;
		F.Right = Right.GetSafeNormal();
		F.Up = Up.GetSafeNormal();
		F.Normal = FVector::CrossProduct(F.Right, F.Up).GetSafeNormal();
		if (FVector::DotProduct(F.Normal, Towards - Centre) < 0)
		{
			F.Normal = -F.Normal;
		}
		return F;
	}
	/** A rectangle on the face from (U0, V0) to (U1, V1), Out off it. */
	void Rect(FDeck& D, double U0, double V0, double U1, double V1, double Out, const FLinearColor& Col) const
	{
		D.Quad(P(U0, V1, Out), P(U1, V1, Out), P(U1, V0, Out), P(U0, V0, Out), Normal, Col);
	}
	/** A raised block on the face, Depth deep, its sides included. */
	void Block(FDeck& D, double U0, double V0, double U1, double V1, double Depth, const FLinearColor& Col) const
	{
		Rect(D, U0, V0, U1, V1, Depth, Col);
		D.Quad(P(U0, V0, 0), P(U1, V0, 0), P(U1, V0, Depth), P(U0, V0, Depth), -Up, Col * 0.8f);
		D.Quad(P(U0, V1, 0), P(U1, V1, 0), P(U1, V1, Depth), P(U0, V1, Depth), Up, Col * 1.1f);
		D.Quad(P(U0, V0, 0), P(U0, V1, 0), P(U0, V1, Depth), P(U0, V0, Depth), -Right, Col * 0.9f);
		D.Quad(P(U1, V0, 0), P(U1, V1, 0), P(U1, V1, Depth), P(U1, V0, Depth), Right, Col * 0.9f);
	}
};

/** Panel lettering: white text on a face, Height metres tall, centred on At. */
struct FCockpitLabel
{
	FVector At, Normal, Up;
	FString Text;
	double Height;
	FColor Colour;
};

/** What a layout builds into: the static decks, the screens, and the moving parts by pivot. */
struct FCockpitKit
{
	const FCockpitSpec& Spec;
	FDeck& Body;
	FDeck& Lit;
	TArray<FDeck>& Screens;
	TFunction<FDeck*(int32 Part, const FVector& Pivot)> Pivot;
	/** The fuselage's inside at station X: half width, ceiling and floor of the lining. */
	TFunction<void(double X, double& HalfW, double& Top, double& Bottom)> Section;
	/** The panel lettering, made into text by the cockpit component. */
	TArray<FCockpitLabel>* Labels = nullptr;
	/** The interactive controls, tagged with what each does. */
	TArray<FCockpitControlTag>* Controls = nullptr;
	void Control(const FString& Panel, const FString& Name, ECockpitControl Kind, const FVector& At, double Radius, const FString& Does,
		const FVector& Normal = FVector::ZeroVector, const FVector& Up = FVector::ZeroVector) const
	{
		if (Controls)
		{
			Controls->Add({ Panel, Name, Does, Kind, At, Radius, Normal, Up });
		}
	}
	/** A point given from the captain's eye: x forward, y right, z up, metres. */
	FVector E(double X, double Y, double Z) const { return FVector(Spec.Eye.X - X, Spec.Eye.Y + Y, Spec.Eye.Z + Z); }
	/** A display: its case on Body and its picture on the screen deck for Which. */
	void Display(const FFace& F, double U, double V, double Case, double Picture, ECockpitDisplay Which) const
	{
		const FMatScope M(Body, ECockpitMat::Rubber);
		F.Block(Body, U - Case / 2, V - Case / 2, U + Case / 2, V + Case / 2, 0.012, Bezel);
		const double H = Picture / 2;
		Lip(F, U - H, V - H, U + H, V + H);
		Screens[int32(Which)].Quad(F.P(U - H, V + H, 0.0125), F.P(U + H, V + H, 0.0125), F.P(U + H, V - H, 0.0125), F.P(U - H, V - H, 0.0125), F.Normal, FLinearColor::White);
	}
	/** A raised lip round a display's glass, 4 mm wide and 3 mm proud, so the glass sits recessed in its case. */
	void Lip(const FFace& F, double U0, double V0, double U1, double V1) const
	{
		constexpr double Wd = 0.004, Out = 0.012, Up = 0.003;
		const FLinearColor Col = Bezel * 2.2f;
		F.Block(Body, U0 - Wd, V0 - Wd, U1 + Wd, V0, Out + Up, Col);
		F.Block(Body, U0 - Wd, V1, U1 + Wd, V1 + Wd, Out + Up, Col);
		F.Block(Body, U0 - Wd, V0, U0, V1, Out + Up, Col);
		F.Block(Body, U1, V0, U1 + Wd, V1, Out + Up, Col);
	}
	/** A display whose case is CaseW x CaseH with a PicW x PicH picture, offset PicV up in the case. */
	void Display(const FFace& F, double U, double V, double CaseW, double CaseH, double PicW, double PicH, double PicV, ECockpitDisplay Which) const
	{
		const FMatScope M(Body, ECockpitMat::Rubber);
		F.Block(Body, U - CaseW / 2, V - CaseH / 2, U + CaseW / 2, V + CaseH / 2, 0.012, Bezel);
		const double W = PicW / 2, H = PicH / 2, C = V + PicV;
		Lip(F, U - W, C - H, U + W, C + H);
		Screens[int32(Which)].Quad(F.P(U - W, C + H, 0.0125), F.P(U + W, C + H, 0.0125), F.P(U + W, C - H, 0.0125), F.P(U - W, C - H, 0.0125), F.Normal, FLinearColor::White);
	}
	/** A lit square (an annunciator or a legend) Out off the face. */
	void Light(const FFace& F, double U, double V, double W, double H, double Out, const FLinearColor& Col) const
	{
		F.Rect(Lit, U - W / 2, V - H / 2, U + W / 2, V + H / 2, Out, Col);
	}
	/** Lettering on the face at (U, V), Out off it, Height metres tall. */
	void Label(const FFace& F, double U, double V, const TCHAR* Text, double Height = 0.008, double Out = 0.001, const FColor& Col = FColor(230, 230, 220)) const
	{
		if (Labels)
		{
			Labels->Add({ F.P(U, V, Out), F.Normal, F.Up, Text, Height, Col });
		}
	}
	/**
	 * A round knob Out off the face: a fluted cap of radius R on a wider skirt, with a white
	 * index line on its top unless bIndex is false (for a round instrument case). Twelve sides, so
	 * it reads as round from the seat.
	 */
	void Dial(const FFace& F, double U, double V, double R, const FLinearColor& Col = FLinearColor(0.045f, 0.045f, 0.05f), bool bIndex = true) const
	{
		constexpr int32 Sides = 12;
		const FMatScope Cap(Body, ECockpitMat::Rubber);
		auto Ring = [&](double Radius, double Z0, double Z1, const FLinearColor& C)
		{
			for (int32 K = 0; K < Sides; ++K)
			{
				const double A0 = 2 * PI * K / Sides, A1 = 2 * PI * (K + 1) / Sides, Am = (A0 + A1) / 2;
				const FVector P0 = F.P(U + Radius * FMath::Cos(A0), V + Radius * FMath::Sin(A0)), P1 = F.P(U + Radius * FMath::Cos(A1), V + Radius * FMath::Sin(A1));
				const FVector Side = F.Right * FMath::Cos(Am) + F.Up * FMath::Sin(Am);
				// Every other facet a little darker, for the knurling.
				Body.Quad(P0 + F.Normal * Z0, P1 + F.Normal * Z0, P1 + F.Normal * Z1, P0 + F.Normal * Z1, Side, K % 2 ? C : C * 0.7f);
				Body.Tri(F.P(U, V, Z1), P0 + F.Normal * Z1, P1 + F.Normal * Z1, F.Normal, F.Normal, F.Normal, C * 1.15f);
			}
		};
		Ring(R * 1.25, 0.0, R * 0.3, Col * 0.8f);
		Ring(R, R * 0.3, R * 1.2, Col);
		if (!bIndex)
		{
			return;
		}
		const double W = FMath::Max(R * 0.12, 0.0008);
		F.Rect(Lit, U - W, V + R * 0.25, U + W, V + R * 0.9, R * 1.2 + 0.0005, FLinearColor(0.75f, 0.75f, 0.7f));
	}
};
}
