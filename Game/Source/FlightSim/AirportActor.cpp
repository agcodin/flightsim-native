#include "AirportActor.h"

#include "CesiumGeoreference.h"
#include "GeoData.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

namespace
{
	constexpr double M = 100.0;                // Unreal units per metre
	const FLinearColor Asphalt(0.035f, 0.035f, 0.038f);
	const FLinearColor Paint(0.75f, 0.75f, 0.72f);

	/** A runway's straight frame in world space, bent down to follow the Earth's curve. */
	struct FRunwayFrame
	{
		FVector P0, Along, Right, Up;
		double Length;  // metres between the ends

		FRunwayFrame(const FRunway& R, const ACesiumGeoreference* Geo)
		{
			P0 = Geo->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(R.Ends[0].Lon, R.Ends[0].Lat, R.HeightM[0]));
			const FVector P1 = Geo->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(R.Ends[1].Lon, R.Ends[1].Lat, R.HeightM[1]));
			Length = FVector::Dist(P0, P1) / M;
			Along = (P1 - P0).GetSafeNormal();
			Up = Geo->ComputeEastSouthUpToUnrealTransformation((P0 + P1) / 2).TransformVector(FVector::UpVector).GetSafeNormal();
			Right = FVector::CrossProduct(Up, Along).GetSafeNormal();
		}

		/** T metres from end 0, D to the right (facing end 1), Z above the surface. */
		FVector At(double T, double D, double Z) const
		{
			const double Bulge = T * (Length - T) / (2.0 * Geo::EarthRadiusM);
			return P0 + Along * (T * M) + Right * (D * M) + Up * ((Z + Bulge) * M);
		}
	};

	/** Strokes for runway designators on a 1 wide by 1 tall cell; y runs away from the threshold. */
	const TArray<FVector4>& Glyph(TCHAR C)
	{
		static const TMap<TCHAR, TArray<FVector4>> Font = []
		{
			const FVector4 A(0, 1, 1, 1), B(1, 1, 1, 0.5), Cc(1, 0.5, 1, 0), D(0, 0, 1, 0), E(0, 0.5, 0, 0), F(0, 1, 0, 0.5), G(0, 0.5, 1, 0.5);
			TMap<TCHAR, TArray<FVector4>> T;
			T.Add('0', { A, B, Cc, D, E, F });
			T.Add('1', { FVector4(0.5, 1, 0.5, 0) });
			T.Add('2', { A, B, G, E, D });
			T.Add('3', { A, B, G, Cc, D });
			T.Add('4', { F, G, B, Cc });
			T.Add('5', { A, F, G, Cc, D });
			T.Add('6', { A, F, G, E, D, Cc });
			T.Add('7', { A, B, Cc });
			T.Add('8', { A, B, Cc, D, E, F, G });
			T.Add('9', { A, B, F, G, Cc, D });
			T.Add('L', { F, E, D });
			T.Add('C', { A, F, E, D });
			T.Add('R', { A, F, E, B, G, FVector4(0.45, 0.5, 1, 0) });
			return T;
		}();
		static const TArray<FVector4> None;
		const TArray<FVector4>* G = Font.Find(C);
		return G ? *G : None;
	}

	struct FMeshBuilder
	{
		TArray<FVector> V;
		TArray<int32> I;
		TArray<FVector> N;
		TArray<FLinearColor> C;

		void Quad(const FVector& A, const FVector& B, const FVector& Cc, const FVector& D, const FVector& Up, const FLinearColor& Col)
		{
			const int32 Base = V.Num();
			V.Append({ A, B, Cc, D });
			N.Append({ Up, Up, Up, Up });
			C.Append({ Col, Col, Col, Col });
			// A, B, C, D go round anticlockwise seen from above; Unreal wants clockwise front faces.
			I.Append({ Base, Base + 2, Base + 1, Base, Base + 3, Base + 2 });
		}
	};
}

AAirportActor::AAirportActor()
{
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Runways"));
	RootComponent = Mesh;
	// Its own object channel ("Runway", DefaultEngine.ini), which our patched JSBSim ground trace
	// checks before the Cesium terrain.
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	Mesh->SetCollisionObjectType(ECC_GameTraceChannel1);
	Mesh->bUseAsyncCooking = false;  // collision must exist before the aircraft's first ground trace
	Mesh->SetCastShadow(false);
}

FVector AAirportActor::RunwayPoint(const FRunway& Rwy, int32 End, double Along, double Across, double Up, const ACesiumGeoreference* Geo)
{
	const FRunwayFrame F(Rwy, Geo);
	return End == 0 ? F.At(Along, Across, Up) : F.At(F.Length - Along, -Across, Up);
}

void AAirportActor::Build(const FAirport& Airport, const ACesiumGeoreference* Geo)
{
	Icao = Airport.Icao;
#if WITH_EDITOR
	SetActorLabel(FString::Printf(TEXT("Airport %s"), *Icao));
#endif

	FMeshBuilder Paved, Marks;
	FVector Centre = FVector::ZeroVector;
	for (const FRunway& R : Airport.Runways)
	{
		Centre += FRunwayFrame(R, Geo).At(FRunwayFrame(R, Geo).Length / 2, 0, 0) / Airport.Runways.Num();
	}
	SetActorLocation(Centre);

	for (const FRunway& R : Airport.Runways)
	{
		const FRunwayFrame F(R, Geo);
		const double L = F.Length, HW = R.WidthM / 2;
		auto P = [&](double T, double D, double Z) { return F.At(T, D, Z) - Centre; };

		// Pavement in 100 m strips, 1.5 m wider than the runway each side.
		const int32 Strips = FMath::Max(1, FMath::CeilToInt32(L / 100.0));
		for (int32 S = 0; S < Strips; ++S)
		{
			const double T0 = L * S / Strips, T1 = L * (S + 1) / Strips;
			Paved.Quad(P(T0, -HW - 1.5, 0), P(T0, HW + 1.5, 0), P(T1, HW + 1.5, 0), P(T1, -HW - 1.5, 0), F.Up, Asphalt);
		}

		// Paint, laid out from each end in its own frame: T from that end, D to the right of a pilot landing there.
		for (int32 End = 0; End < 2; ++End)
		{
			auto Rect = [&](double T0, double T1, double D0, double D1)
			{
				auto Q = [&](double T, double D) { return End == 0 ? P(T, D, 0.04) : P(L - T, -D, 0.04); };
				Marks.Quad(Q(T0, D0), Q(T0, D1), Q(T1, D1), Q(T1, D0), F.Up, Paint);
			};
			auto Stroke = [&](double T0, double D0, double T1, double D1, double W)
			{
				// A segment W wide in (T, D), squared off past its ends so strokes join cleanly.
				const FVector2D A(T0, D0), B(T1, D1), Dir = (B - A).GetSafeNormal(), Side(-Dir.Y, Dir.X);
				const FVector2D A2 = A - Dir * W / 2, B2 = B + Dir * W / 2;
				auto Q = [&](const FVector2D& X) { return End == 0 ? P(X.X, X.Y, 0.04) : P(L - X.X, -X.Y, 0.04); };
				Marks.Quad(Q(A2 - Side * W / 2), Q(A2 + Side * W / 2), Q(B2 + Side * W / 2), Q(B2 - Side * W / 2), F.Up, Paint);
			};

			const double Thr = FMath::Clamp(R.Ends[End].DisplacedM, 0.0, L / 3);
			// Threshold keys: 1.75 m stripes either side of a 3.5 m centre gap, 45.7 m long.
			const int32 PerSide = FMath::Max(2, FMath::FloorToInt32(R.WidthM / 0.3048 / 25.0));
			for (int32 K = 0; K < PerSide; ++K)
			{
				const double D0 = 1.75 + K * 3.5;
				if (D0 + 1.75 > HW - 0.5)
				{
					break;
				}
				Rect(Thr + 6, Thr + 51.7, D0, D0 + 1.75);
				Rect(Thr + 6, Thr + 51.7, -D0 - 1.75, -D0);
			}

			// Designator: letter nearest the threshold, number beyond it, 18.3 m tall.
			FString Ident = R.Ends[End].Ident.ToUpper();
			FString Number, Letter;
			for (TCHAR Ch : Ident)
			{
				(FChar::IsDigit(Ch) ? Number : Letter).AppendChar(Ch);
			}
			double T = Thr + 51.7 + 12;
			const double GlyphH = 18.3, GlyphW = FMath::Min(6.1, R.WidthM / 6), Pen = FMath::Min(1.5, GlyphW / 4);
			auto Write = [&](const FString& Text)
			{
				const double Gap = GlyphW * 0.5, Total = Text.Len() * GlyphW + (Text.Len() - 1) * Gap;
				for (int32 Ci = 0; Ci < Text.Len(); ++Ci)
				{
					const double Left = -Total / 2 + Ci * (GlyphW + Gap);
					for (const FVector4& S : Glyph(Text[Ci]))
					{
						Stroke(T + Pen / 2 + S.Y * (GlyphH - Pen), Left + Pen / 2 + S.X * (GlyphW - Pen),
							T + Pen / 2 + S.W * (GlyphH - Pen), Left + Pen / 2 + S.Z * (GlyphW - Pen), Pen);
					}
				}
				T += GlyphH + 6;
			};
			const bool bNumbered = !Number.IsEmpty() && Letter.Len() <= 1;
			if (bNumbered)
			{
				if (Letter.Len() == 1)
				{
					Write(Letter);
				}
				Write(Number);
			}

			// Centreline dashes, 36.6 m on and 24.4 m off, up to the middle (the other end draws the rest).
			for (double C = T + 6; C + 36.6 < L / 2; C += 61.0)
			{
				Rect(C, C + 36.6, -0.45, 0.45);
			}
			if (L / 2 - T > 50)
			{
				// Close the gap at the middle so the two ends' dashes meet.
				const double Last = T + 6 + FMath::FloorToDouble((L / 2 - T - 6) / 61.0) * 61.0;
				if (Last < L / 2)
				{
					Rect(Last, L / 2, -0.45, 0.45);
				}
			}

			// Aiming point blocks and touchdown zone bars on longer runways.
			const double Inner = FMath::Max(3.5, 0.24 * R.WidthM);
			if (L > 1200)
			{
				const double BlockW = FMath::Min(9.1, 0.2 * R.WidthM);
				Rect(Thr + 311, Thr + 357, Inner, Inner + BlockW);
				Rect(Thr + 311, Thr + 357, -Inner - BlockW, -Inner);
			}
			if (L > 1800)
			{
				const TPair<double, int32> Zones[] = { { 152, 3 }, { 457, 2 }, { 610, 2 }, { 762, 1 }, { 914, 1 } };
				for (const auto& Z : Zones)
				{
					if (Thr + Z.Key + 23 > L / 2 - 30)
					{
						break;
					}
					for (int32 B = 0; B < Z.Value; ++B)
					{
						const double D0 = Inner + B * 3.3;
						Rect(Thr + Z.Key, Thr + Z.Key + 22.9, D0, D0 + 1.8);
						Rect(Thr + Z.Key, Thr + Z.Key + 22.9, -D0 - 1.8, -D0);
					}
				}
			}
		}

		// Edge lines along the whole length.
		for (int32 S = 0; S < Strips; ++S)
		{
			const double T0 = L * S / Strips, T1 = L * (S + 1) / Strips;
			for (double Side : { -1.0, 1.0 })
			{
				const double D0 = Side * (HW - 0.2), D1 = Side * (HW - 1.1);
				Marks.Quad(P(T0, FMath::Min(D0, D1), 0.04), P(T0, FMath::Max(D0, D1), 0.04), P(T1, FMath::Max(D0, D1), 0.04), P(T1, FMath::Min(D0, D1), 0.04), F.Up, Paint);
			}
		}
	}

	Mesh->CreateMeshSection_LinearColor(0, Paved.V, Paved.I, Paved.N, {}, Paved.C, {}, /*bCreateCollision=*/true);
	Mesh->CreateMeshSection_LinearColor(1, Marks.V, Marks.I, Marks.N, {}, Marks.C, {}, /*bCreateCollision=*/false);
	if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VertexColor.M_VertexColor")))
	{
		Mesh->SetMaterial(0, Mat);
		Mesh->SetMaterial(1, Mat);
	}
}
