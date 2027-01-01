#include "OpenTerrainServer.h"

#include "GeoData.h"
#include "VectorTiles.h"
#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "HAL/FileManager.h"
#include "OpenImageryServer.h"
#include "HttpManager.h"
#include "HttpModule.h"
#include "HttpPath.h"
#include "HttpServerModule.h"
#include "HttpServerRequest.h"
#include "HttpServerResponse.h"
#include "IHttpRouter.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Interfaces/IHttpResponse.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "SocketSubsystem.h"
#include "Sockets.h"

DEFINE_LOG_CATEGORY_STATIC(LogOpenTerrain, Log, All);

namespace
{
	constexpr int32 MaxLevel = 15;     // deepest terrain level served; Cesium refines past it by upsampling
	constexpr int32 Grid = 65;         // vertices per tile edge
	constexpr int32 CacheTiles = 800;  // decoded terrarium tiles kept in memory (256 KB each)
	constexpr double MaxLat = 85.05112878;
	IImageWrapperModule* ImageWrappers = nullptr;

	int32 TerrariumZoom(int32 Level) { return FMath::Clamp(Level, 0, 15); }

	/** Global terrarium pixel coordinates (pixel centres at .5) of a point at zoom K. */
	FVector2D TerrariumPixel(int32 K, double Lat, double Lon)
	{
		const double N = double(1 << K) * 256.0;
		const double Phi = FMath::DegreesToRadians(FMath::Clamp(Lat, -MaxLat, MaxLat));
		const double X = (Lon + 180.0) / 360.0 * N;
		const double Y = (1.0 - FMath::Loge(FMath::Tan(Phi) + 1.0 / FMath::Cos(Phi)) / PI) / 2.0 * N;
		return FVector2D(X - 0.5, Y - 0.5);
	}

	/** Metres above sea level, bilinear between terrarium pixels; 0 where a tile is missing. */
	double SampleMsl(const FOpenTerrainServer::FTileMap& Tiles, int32 K, double Lat, double Lon)
	{
		const int32 N = (1 << K) * 256;
		const FVector2D P = TerrariumPixel(K, Lat, Lon);
		const int32 X0 = FMath::FloorToInt32(P.X), Y0 = FMath::FloorToInt32(P.Y);
		auto Pixel = [&](int32 X, int32 Y) -> double
		{
			X = ((X % N) + N) % N;
			Y = FMath::Clamp(Y, 0, N - 1);
			const TSharedPtr<const FOpenTerrainServer::FHeights>* T = Tiles.Find(FOpenTerrainServer::Key(K, X / 256, Y / 256));
			return T && T->IsValid() ? (**T)[(Y % 256) * 256 + X % 256] : 0.0;
		};
		const double Fx = P.X - X0, Fy = P.Y - Y0;
		return FMath::Lerp(FMath::Lerp(Pixel(X0, Y0), Pixel(X0 + 1, Y0), Fx), FMath::Lerp(Pixel(X0, Y0 + 1), Pixel(X0 + 1, Y0 + 1), Fx), Fy);
	}

	/** The terrarium tiles needed to sample everywhere in a lat/lon box at zoom K. */
	TArray<uint64> TerrariumKeys(int32 K, double South, double West, double North, double East)
	{
		const int32 NT = 1 << K;
		const FVector2D A = TerrariumPixel(K, North, West), B = TerrariumPixel(K, South, East);
		TArray<uint64> Keys;
		for (int32 Ty = FMath::Clamp(FMath::FloorToInt32((A.Y - 1) / 256), 0, NT - 1); Ty <= FMath::Clamp(FMath::FloorToInt32((B.Y + 2) / 256), 0, NT - 1); ++Ty)
		{
			for (int32 Tx = FMath::FloorToInt32((A.X - 1) / 256); Tx <= FMath::FloorToInt32((B.X + 2) / 256); ++Tx)
			{
				Keys.AddUnique(FOpenTerrainServer::Key(K, ((Tx % NT) + NT) % NT, Ty));
			}
		}
		return Keys;
	}

	FVector Ecef(double Lat, double Lon, double H)
	{
		constexpr double A = 6378137.0, E2 = 6.69437999014e-3;
		const double P = FMath::DegreesToRadians(Lat), L = FMath::DegreesToRadians(Lon);
		const double Nr = A / FMath::Sqrt(1 - E2 * FMath::Square(FMath::Sin(P)));
		return FVector((Nr + H) * FMath::Cos(P) * FMath::Cos(L), (Nr + H) * FMath::Cos(P) * FMath::Sin(L), (Nr * (1 - E2) + H) * FMath::Sin(P));
	}

	/** A runway as the terrain builder sees it: two ends and the surface height along it. */
	struct FFlatRunway
	{
		double Lat0, Lon0, H0, Lat1, Lon1, H1, HalfWidth;
	};

	struct FWriter
	{
		TArray<uint8> Bytes;
		template <typename T> void Put(T V) { Bytes.Append(reinterpret_cast<const uint8*>(&V), sizeof(T)); }
	};

	/** An airport's taxiway or apron in metres around the airport's reference point. */
	struct FFlatShape
	{
		int32 Airport;
		TArray<FVector2D> Pts;
		bool bArea;
		double Reach;   // half width plus the flat margin beside it
		FBox2D Box;     // where it can affect the terrain
	};
	// Aprons are flat further out than taxiways, since the gaps between them are paved too
	// (AAirportActor) and the ground stood through that paving.
	constexpr double PavedMargin = 8.0, ApronMargin = 25.0, PavedBlend = 60.0;

	double SegmentDistance(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D AB = B - A;
		const double T = FMath::Clamp(FVector2D::DotProduct(P - A, AB) / FMath::Max(1e-6, AB.SizeSquared()), 0.0, 1.0);
		return FVector2D::Distance(P, A + AB * T);
	}

	/** How far outside the flattened ground of a shape a point lies (0 inside it). */
	double ShapeDistance(const FFlatShape& S, const FVector2D& P)
	{
		double D = TNumericLimits<double>::Max();
		bool bInside = false;
		for (int32 I = 0; I + 1 < S.Pts.Num(); ++I)
		{
			const FVector2D& A = S.Pts[I];
			const FVector2D& B = S.Pts[I + 1];
			D = FMath::Min(D, SegmentDistance(P, A, B));
			if (S.bArea && ((A.Y > P.Y) != (B.Y > P.Y)) && P.X < A.X + (P.Y - A.Y) * (B.X - A.X) / (B.Y - A.Y))
			{
				bInside = !bInside;
			}
		}
		return bInside ? 0.0 : FMath::Max(0.0, D - S.Reach);
	}

	/**
	 * How far below sea level the ground must lie to count as water. Terrarium carries bathymetry, so
	 * the sea, bays and estuaries are negative, but so is some land: there only deeper water counts
	 * (the North Sea off the Dutch polders, the Caspian below its -28 m shore), and in the inland
	 * basins none does.
	 */
	double WaterDepth(double Lat, double Lon)
	{
		struct FBasin { double S, W, N, E, Depth; };
		static const FBasin Basins[] = {
			{ 50.9, 3.0, 53.7, 7.5, -12.0 },        // the Netherlands, Flanders and East Frisia
			{ 52.2, -0.6, 52.9, 0.6, -12.0 },       // the Fens
			{ 37.8, -121.9, 38.4, -121.3, -12.0 },  // the Sacramento-San Joaquin delta islands
			{ 29.85, -90.35, 30.03, -89.7, -12.0 }, // New Orleans
			{ 36.5, 45.5, 48.5, 55.0, -35.0 },      // the Caspian depression
			{ 29.5, 34.8, 33.0, 36.0, -1e9 },       // the Dead Sea and the Jordan valley
			{ 35.5, -117.6, 37.2, -116.3, -1e9 },   // Death Valley
			{ 32.4, -116.4, 33.8, -115.2, -1e9 },   // the Salton trough
			{ 28.5, 25.5, 30.8, 29.5, -1e9 },       // the Qattara depression
			{ 42.3, 88.5, 43.2, 90.3, -1e9 },       // the Turpan depression
			{ 13.0, 39.8, 15.0, 40.8, -1e9 },       // the Danakil depression
			{ 27.5, 136.5, 29.8, 138.5, -1e9 },     // Lake Eyre
		};
		for (const FBasin& B : Basins)
		{
			if (Lat >= B.S && Lat <= B.N && Lon >= B.W && Lon <= B.E)
			{
				return B.Depth;
			}
		}
		return -0.5;
	}

	/**
	 * Whether the terrarium pixel under a point and its eight neighbours all lie at sea level or
	 * below. Where the topobathymetric data has no soundings it leaves the sea at 0 (off Los Angeles
	 * and in Jamaica Bay from level 12 on), with a band of small values either side of it for a
	 * couple of kilometres off the beach. Outside the places where land lies below the sea, that is
	 * anything up to 40 cm above it (the surf zone and wet sand at most) with no higher pixel round it; inside them only a flat 0 to the
	 * centimetre counts, which no polder is. A missing tile is never sea.
	 */
	bool SeaLevel(const FOpenTerrainServer::FTileMap& Tiles, int32 K, double Lat, double Lon, bool bBasin)
	{
		const float Lo = bBasin ? -0.02f : -1e9f, Hi = bBasin ? 0.02f : 0.4f;
		const int32 N = (1 << K) * 256;
		const FVector2D P = TerrariumPixel(K, Lat, Lon);
		const int32 X0 = FMath::RoundToInt32(P.X), Y0 = FMath::RoundToInt32(P.Y);
		for (int32 J = -1; J <= 1; ++J)
		{
			for (int32 I = -1; I <= 1; ++I)
			{
				const int32 X = (((X0 + I) % N) + N) % N, Y = FMath::Clamp(Y0 + J, 0, N - 1);
				const TSharedPtr<const FOpenTerrainServer::FHeights>* T = Tiles.Find(FOpenTerrainServer::Key(K, X / 256, Y / 256));
				if (!T || !T->IsValid())
				{
					return false;
				}
				const float H = (**T)[(Y % 256) * 256 + X % 256];
				if (H < Lo || H > Hi)
				{
					return false;
				}
			}
		}
		return true;
	}

	/** Cesium's quantized-mesh-1.0 tile with oct-encoded vertex normals. */
	TArray<uint8> BuildTile(int32 Z, int32 X, int32 Y, const FOpenTerrainServer::FTileMap& Tiles, const TArray<FFlatRunway>& Runways, const TArray<FAirport>& Paved, bool bWaterMask)
	{
		const double Size = 180.0 / double(1 << Z);
		const double West = -180.0 + X * Size, South = -90.0 + Y * Size;
		const int32 K = TerrariumZoom(Z);
		const int32 NV = Grid * Grid;

		TArray<double> Height;
		TArray<FVector> Pos;
		Height.SetNumUninitialized(NV);
		Pos.SetNumUninitialized(NV);
		const double Mpd = Geo::EarthRadiusM * PI / 180.0;
		TArray<FFlatShape> Shapes;
		for (int32 Ai = 0; Ai < Paved.Num(); ++Ai)
		{
			const FAirport& A = Paved[Ai];
			for (const FPavement& P : A.Pavements)
			{
				FFlatShape S{ Ai, {}, P.IsArea(), P.Kind == FPavement::EKind::Apron ? ApronMargin : (P.IsArea() ? 0.0 : P.WidthM / 2) + PavedMargin, FBox2D(ForceInit) };
				for (const FVector2D& LL : P.LonLat)
				{
					S.Pts.Add(Geo::ToLocal(A.Lat, A.Lon, LL.Y, LL.X));
					S.Box += S.Pts.Last();
				}
				S.Box = S.Box.ExpandBy(S.Reach + PavedBlend);
				Shapes.Add(MoveTemp(S));
			}
		}
		for (int32 J = 0; J < Grid; ++J)
		{
			for (int32 I = 0; I < Grid; ++I)
			{
				const double Lat = South + Size * J / (Grid - 1), Lon = West + Size * I / (Grid - 1);
				double H = FMath::Max(SampleMsl(Tiles, K, Lat, Lon), 0.0) + FGeoid::Height(Lat, Lon);
				for (const FFlatRunway& R : Runways)
				{
					// Runway-aligned metres: T along from end 0, D across.
					const double CosLat = FMath::Cos(FMath::DegreesToRadians((R.Lat0 + R.Lat1) / 2));
					const FVector2D Axis((R.Lon1 - R.Lon0) * CosLat * Mpd, (R.Lat1 - R.Lat0) * Mpd);
					const double Len = Axis.Size();
					const FVector2D U = Axis / Len, Q((Lon - R.Lon0) * CosLat * Mpd, (Lat - R.Lat0) * Mpd);
					const double T = FVector2D::DotProduct(Q, U), D = FMath::Abs(FVector2D::CrossProduct(U, Q));
					// Flat over the runway strip, blending back to the terrain over 150 m.
					const double Out = FMath::Max3(0.0, -60.0 - T, T - Len - 60.0);
					const double Side = FMath::Max(0.0, D - R.HalfWidth - 30.0);
					const double E = FMath::Sqrt(Out * Out + Side * Side);
					if (E < 150.0)
					{
						const double Target = FMath::Lerp(R.H0, R.H1, FMath::Clamp(T / Len, 0.0, 1.0)) - 0.3;
						H = FMath::Lerp(H, Target, 1.0 - FMath::SmoothStep(0.0, 150.0, E));
					}
				}
				// Taxiways and aprons: flat to 30 cm under the paved surface, blending out over 60 m.
				double Best = 0;
				int32 BestAirport = -1;
				for (const FFlatShape& S : Shapes)
				{
					const FVector2D P = Geo::ToLocal(Paved[S.Airport].Lat, Paved[S.Airport].Lon, Lat, Lon);
					if (S.Box.IsInside(P))
					{
						const double W = 1.0 - FMath::SmoothStep(0.0, PavedBlend, ShapeDistance(S, P));
						if (W > Best)
						{
							Best = W;
							BestAirport = S.Airport;
						}
					}
				}
				if (BestAirport >= 0)
				{
					H = FMath::Lerp(H, Paved[BestAirport].SurfaceHeight(Lat, Lon) - 0.3, Best);
				}
				Height[J * Grid + I] = H;
				Pos[J * Grid + I] = Ecef(Lat, Lon, H);
			}
		}

		double MinH = Height[0], MaxH = Height[0];
		FBox Box(ForceInit);
		for (int32 V = 0; V < NV; ++V)
		{
			MinH = FMath::Min(MinH, Height[V]);
			MaxH = FMath::Max(MaxH, Height[V]);
			Box += Pos[V];
		}
		const FVector Centre = Ecef(South + Size / 2, West + Size / 2, (MinH + MaxH) / 2);
		const FVector SphereCentre = Box.GetCenter();
		double Radius = 0;
		for (const FVector& P : Pos)
		{
			Radius = FMath::Max(Radius, FVector::Dist(P, SphereCentre));
		}

		// Horizon occlusion point in ellipsoid-scaled space (Cesium's EllipsoidalOccluder).
		const FVector Scale(1 / 6378137.0, 1 / 6378137.0, 1 / 6356752.3142451793);
		const FVector Dir = (SphereCentre * Scale).GetSafeNormal();
		double Magnitude = 0;
		for (const FVector& P : Pos)
		{
			const FVector S = P * Scale;
			const double M = FMath::Max(1.0, S.Size());
			const FVector SD = S.GetSafeNormal();
			const double CosA = FVector::DotProduct(SD, Dir), SinA = FVector::CrossProduct(SD, Dir).Size();
			const double CosB = 1 / M, SinB = FMath::Sqrt(M * M - 1) * CosB;
			const double Den = CosA * CosB - SinA * SinB;
			Magnitude = FMath::Max(Magnitude, Den > 1e-9 ? 1 / Den : 1e9);
		}
		const FVector Horizon = Dir * Magnitude;

		// Triangles, counter-clockwise from above, then vertices renumbered in order of first use
		// as high-water-mark encoding needs.
		TArray<int32> Tri;
		Tri.Reserve((Grid - 1) * (Grid - 1) * 6);
		for (int32 J = 0; J < Grid - 1; ++J)
		{
			for (int32 I = 0; I < Grid - 1; ++I)
			{
				const int32 A = J * Grid + I, B = A + 1, C = A + Grid + 1, D = A + Grid;
				Tri.Append({ A, B, C, A, C, D });
			}
		}
		TArray<int32> NewIndex, Order;
		NewIndex.Init(-1, NV);
		for (int32 V : Tri)
		{
			if (NewIndex[V] < 0)
			{
				NewIndex[V] = Order.Add(V);
			}
		}

		FWriter W;
		W.Put(Centre.X); W.Put(Centre.Y); W.Put(Centre.Z);
		W.Put(float(MinH)); W.Put(float(MaxH));
		W.Put(SphereCentre.X); W.Put(SphereCentre.Y); W.Put(SphereCentre.Z); W.Put(Radius);
		W.Put(Horizon.X); W.Put(Horizon.Y); W.Put(Horizon.Z);

		W.Put(uint32(NV));
		auto ZigZag = [](int32 N) { return uint16((N << 1) ^ (N >> 31)); };
		for (int32 Pass = 0; Pass < 3; ++Pass)
		{
			int32 Prev = 0;
			for (int32 V : Order)
			{
				const int32 I = V % Grid, J = V / Grid;
				int32 Q;
				if (Pass == 0) Q = FMath::RoundToInt32(I * 32767.0 / (Grid - 1));
				else if (Pass == 1) Q = FMath::RoundToInt32(J * 32767.0 / (Grid - 1));
				else Q = MaxH > MinH ? FMath::RoundToInt32((Height[V] - MinH) / (MaxH - MinH) * 32767.0) : 0;
				W.Put(ZigZag(Q - Prev));
				Prev = Q;
			}
		}

		W.Put(uint32(Tri.Num() / 3));
		int32 Highest = 0;
		for (int32 V : Tri)
		{
			const int32 N = NewIndex[V];
			W.Put(uint16(Highest - N));
			if (N == Highest)
			{
				++Highest;
			}
		}

		auto Edge = [&](TFunctionRef<int32(int32)> Vertex)
		{
			W.Put(uint32(Grid));
			for (int32 S = 0; S < Grid; ++S)
			{
				W.Put(uint16(NewIndex[Vertex(S)]));
			}
		};
		Edge([](int32 S) { return S * Grid; });                       // west
		Edge([](int32 S) { return S; });                              // south
		Edge([](int32 S) { return S * Grid + Grid - 1; });            // east
		Edge([](int32 S) { return (Grid - 1) * Grid + S; });          // north

		W.Put(uint8(1));
		W.Put(uint32(NV * 2));
		for (int32 V : Order)
		{
			const int32 I = V % Grid, J = V / Grid;
			const FVector E = Pos[J * Grid + FMath::Min(I + 1, Grid - 1)] - Pos[J * Grid + FMath::Max(I - 1, 0)];
			const FVector N = Pos[FMath::Min(J + 1, Grid - 1) * Grid + I] - Pos[FMath::Max(J - 1, 0) * Grid + I];
			FVector Nrm = FVector::CrossProduct(E, N).GetSafeNormal();
			if (Nrm.IsNearlyZero())
			{
				Nrm = Pos[V].GetSafeNormal();
			}
			FVector2D Oct = FVector2D(Nrm.X, Nrm.Y) / (FMath::Abs(Nrm.X) + FMath::Abs(Nrm.Y) + FMath::Abs(Nrm.Z));
			if (Nrm.Z < 0)
			{
				Oct = FVector2D((1 - FMath::Abs(Oct.Y)) * (Oct.X >= 0 ? 1 : -1), (1 - FMath::Abs(Oct.X)) * (Oct.Y >= 0 ? 1 : -1));
			}
			W.Put(uint8(FMath::RoundToInt32((FMath::Clamp(Oct.X, -1.0, 1.0) * 0.5 + 0.5) * 255)));
			W.Put(uint8(FMath::RoundToInt32((FMath::Clamp(Oct.Y, -1.0, 1.0) * 0.5 + 0.5) * 255)));
		}

		// The water mask (extension 2), so Cesium draws the sea, bays and estuaries with its water
		// material. Terrarium carries bathymetry, so water is wherever the raw height is below sea
		// level, or at sea level where there are no soundings (see SeaLevel). Lakes above
		// it stay land; see WaterDepth for land below it. The ground round runways is always land.
		// One byte when the tile is all land or all water, else 256 x 256 from the north-west corner,
		// east then south.
		if (bWaterMask)
		{
			// A 33 x 33 look first: most tiles are plainly land (or open sea) and skip the full pass.
			double Lo = TNumericLimits<double>::Max(), Hi = TNumericLimits<double>::Lowest();
			int32 Flat = 0;
			for (int32 J = 0; J <= 32; ++J)
			{
				for (int32 I = 0; I <= 32; ++I)
				{
					const double La = South + Size * J / 32.0, Ln = West + Size * I / 32.0;
					const double H = SampleMsl(Tiles, K, La, Ln);
					Lo = FMath::Min(Lo, H);
					Hi = FMath::Max(Hi, H);
					const double D = WaterDepth(La, Ln);
					Flat += H <= 0.4 && D > -100.0 && SeaLevel(Tiles, K, La, Ln, D < -1.0);
				}
			}
			// Coarse tiles (below level 10, pixels over 150 m) sample heights that smear the sea over
			// low shores, and Cesium keeps drawing them until the detailed tiles are in. Where land
			// lies below sea level (see WaterDepth) only water 20 m deep counts on them, so a first
			// visit to the polders doesn't flash water over them; elsewhere the shore is above the sea
			// and the smear is a pixel at most, while a stricter rule left the far side of a shallow
			// bay in tile-shaped patches of bare imagery.
			const bool bBasin = WaterDepth(South + Size / 2, West + Size / 2) < -1.0 || WaterDepth(South, West) < -1.0
				|| WaterDepth(South + Size, West + Size) < -1.0 || WaterDepth(South, West + Size) < -1.0 || WaterDepth(South + Size, West) < -1.0;
			const double Coarse = Z < 10 && bBasin ? -20.0 : 0.0;
			TArray<uint8> Mask;
			const double Deepest = FMath::Min(WaterDepth(South, West), FMath::Min(WaterDepth(South + Size, West + Size),
				FMath::Min(WaterDepth(South, West + Size), WaterDepth(South + Size, West))));
			int32 Wet = Lo > FMath::Min(3.0, Coarse) ? 0 : (Hi < FMath::Min(Deepest, Coarse) - 3.0 || Flat == 33 * 33) && Size < 5.0 ? 256 * 256 : -1;
			if (Wet < 0)
			{
				Mask.SetNumUninitialized(256 * 256);
				Wet = 0;
				for (int32 Row = 0; Row < 256; ++Row)
				{
					const double Lat = South + Size * (255.5 - Row) / 256.0;
					for (int32 Col = 0; Col < 256; ++Col)
					{
						const double Lon = West + Size * (Col + 0.5) / 256.0;
						const double H = SampleMsl(Tiles, K, Lat, Lon), Depth = WaterDepth(Lat, Lon);
						const bool bWater = H < FMath::Min(Depth, Coarse) || (H <= 0.4 && Depth > -100.0 && Coarse == 0.0 && SeaLevel(Tiles, K, Lat, Lon, Depth < -1.0));
						Mask[Row * 256 + Col] = bWater ? 255 : 0;
						Wet += bWater;
					}
				}
				if (Wet > 0 && Wet < 256 * 256 && !Runways.IsEmpty())
				{
					for (int32 Row = 0; Row < 256; ++Row)
					{
						const double Lat = South + Size * (255.5 - Row) / 256.0;
						for (int32 Col = 0; Col < 256; ++Col)
						{
							if (Mask[Row * 256 + Col])
							{
								const double Lon = West + Size * (Col + 0.5) / 256.0;
								for (const FFlatRunway& R : Runways)
								{
									// Fill and causeways under a runway can read as sea in coarse bathymetry.
									const double CosLat = FMath::Cos(FMath::DegreesToRadians((R.Lat0 + R.Lat1) / 2));
									const FVector2D Axis((R.Lon1 - R.Lon0) * CosLat * Mpd, (R.Lat1 - R.Lat0) * Mpd);
									const double Len = Axis.Size();
									const FVector2D U = Axis / Len, Q((Lon - R.Lon0) * CosLat * Mpd, (Lat - R.Lat0) * Mpd);
									const double T = FVector2D::DotProduct(Q, U), D = FMath::Abs(FVector2D::CrossProduct(U, Q));
									if (T > -100.0 && T < Len + 100.0 && D < R.HalfWidth + 60.0)
									{
										Mask[Row * 256 + Col] = 0;
										--Wet;
										break;
									}
								}
							}
						}
					}
				}
			}
			W.Put(uint8(2));
			if (Wet <= 0 || Wet == 256 * 256)
			{
				W.Put(uint32(1));
				W.Put(uint8(Wet > 0 ? 255 : 0));
			}
			else
			{
				W.Put(uint32(Mask.Num()));
				W.Bytes.Append(Mask);
			}
		}
		return MoveTemp(W.Bytes);
	}

	FString LayerJson()
	{
		FString Available;
		for (int32 Z = 0; Z <= MaxLevel; ++Z)
		{
			Available += FString::Printf(TEXT("%s[{\"startX\":0,\"startY\":0,\"endX\":%d,\"endY\":%d}]"),
				Z ? TEXT(",") : TEXT(""), (2 << Z) - 1, (1 << Z) - 1);
		}
		return FString::Printf(TEXT("{\"tilejson\":\"2.1.0\",\"name\":\"FlightSim open terrain\",\"version\":\"1.1.0\","
			"\"format\":\"quantized-mesh-1.0\",\"scheme\":\"tms\",\"projection\":\"EPSG:4326\","
			"\"bounds\":[-180,-90,180,90],\"minzoom\":0,\"maxzoom\":%d,\"extensions\":[\"octvertexnormals\",\"watermask\"],"
			"\"tiles\":[\"{z}/{x}/{y}.terrain?v={version}\"],\"available\":[%s]}"), MaxLevel, *Available);
	}
}

bool FOpenTerrainServer::Start()
{
	ImageWrappers = &FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	FHttpServerModule& Http = FHttpServerModule::Get();
	// The listener only binds in StartAllListeners and just logs a failure, so find a free port
	// first. A port the last run closed moments ago can still be taken for a while.
	ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	for (int32 P = 8517; P < 8527 && !Router; ++P)
	{
		FSocket* Probe = Sockets->CreateSocket(NAME_Stream, TEXT("terrain port probe"), FNetworkProtocolTypes::IPv4);
		TSharedRef<FInternetAddr> Addr = Sockets->CreateInternetAddr();
		bool bValid = false;
		Addr->SetIp(TEXT("127.0.0.1"), bValid);
		Addr->SetPort(P);
		const bool bFree = Probe && Probe->Bind(*Addr);
		if (Probe)
		{
			Probe->Close();
			Sockets->DestroySocket(Probe);
		}
		if (bFree)
		{
			Router = Http.GetHttpRouter(P, /*bFailOnBindFailure=*/true);
			Port = P;
		}
	}
	if (!Router)
	{
		UE_LOG(LogOpenTerrain, Error, TEXT("No free port for the terrain server"));
		return false;
	}
	TWeakPtr<FOpenTerrainServer> Weak = AsShared();
	Route = Router->BindRoute(FHttpPath(TEXT("/terrain")), EHttpServerRequestVerbs::VERB_GET,
		FHttpRequestHandler::CreateLambda([Weak](const FHttpServerRequest& Req, const FHttpResultCallback& Done)
		{
			const TSharedPtr<FOpenTerrainServer> Self = Weak.Pin();
			return Self && Self->HandleTerrain(Req, Done);
		}));
	Imagery = MakeShared<FOpenImageryServer>();
	ImageryRoute = Router->BindRoute(FHttpPath(TEXT("/imagery")), EHttpServerRequestVerbs::VERB_GET,
		FHttpRequestHandler::CreateLambda([Weak = TWeakPtr<FOpenImageryServer>(Imagery)](const FHttpServerRequest& Req, const FHttpResultCallback& Done)
		{
			const TSharedPtr<FOpenImageryServer> Self = Weak.Pin();
			return Self && Self->Handle(Req, Done);
		}));
	Http.StartAllListeners();
	UE_LOG(LogOpenTerrain, Log, TEXT("Serving terrain at %s"), *LayerUrl());
	return true;
}

void FOpenTerrainServer::Stop()
{
	if (Router && Route)
	{
		Router->UnbindRoute(Route);
	}
	if (Router && ImageryRoute)
	{
		Router->UnbindRoute(ImageryRoute);
	}
	Route.Reset();
	ImageryRoute.Reset();
	Imagery.Reset();
	if (Router && FHttpServerModule::IsAvailable())
	{
		// Drops the open connections. Cesium waits for its requests when the world ends, and one still
		// waiting for a picture held the exit for the whole 30 s timeout.
		FHttpServerModule::Get().StopAllListeners();
	}
	Router.Reset();
}

bool FOpenTerrainServer::HandleTerrain(const FHttpServerRequest& Req, const FHttpResultCallback& Done)
{
	const FString Path = Req.RelativePath.GetPath();
	if (Path.EndsWith(TEXT("layer.json")))
	{
		Done(FHttpServerResponse::Create(LayerJson(), TEXT("application/json")));
		return true;
	}
	TArray<FString> Parts;
	Path.Replace(TEXT(".terrain"), TEXT("")).ParseIntoArray(Parts, TEXT("/"));
	const int32 Z = Parts.Num() == 3 ? FCString::Atoi(*Parts[0]) : -1;
	const int32 X = Parts.Num() == 3 ? FCString::Atoi(*Parts[1]) : -1;
	const int32 Y = Parts.Num() == 3 ? FCString::Atoi(*Parts[2]) : -1;
	if (Z < 0 || Z > MaxLevel || X < 0 || Y < 0 || X >= (2 << Z) || Y >= (1 << Z))
	{
		Done(FHttpServerResponse::Error(EHttpServerResponseCodes::NotFound));
		return true;
	}

	const double Size = 180.0 / double(1 << Z);
	const double West = -180.0 + X * Size, South = -90.0 + Y * Size;
	TArray<uint64> Keys = TerrariumKeys(TerrariumZoom(Z), South, West, South + Size, West + Size);
	// Runways only change the tiles detailed enough to show them.
	TArray<FRunway*> Runways;
	// Taxiways and aprons only from level 12 (tiles about 5 km across), which Cesium asks for only
	// near the camera, so distant airports don't each cost an OpenStreetMap query.
	TArray<FAirport*> Paved;
	if (Z >= 12)
	{
		Paved = FAirportDatabase::Get().AirportsIn(South, West, South + Size, West + Size, 1700);
		for (const FAirport* A : Paved)
		{
			for (const FRunway& R : A->Runways)
			{
				Runways.AddUnique(const_cast<FRunway*>(&R));
			}
		}
	}
	if (Z >= 9)
	{
		for (FRunway* R : FAirportDatabase::Get().RunwaysIn(South, West, South + Size, West + Size, 400))
		{
			Runways.AddUnique(R);
		}
		for (const FRunway* R : Runways)
		{
			for (const FRunwayEnd& E : R->Ends)
			{
				if (!R->bResolved)
				{
					Keys.Append(TerrariumKeys(12, E.Lat, E.Lon, E.Lat, E.Lon));
				}
			}
		}
	}

	// Fetch everything, then (once every tile is in memory together) build on a worker thread.
	// Cesium gives up on a tile after 30 s and never asks again, leaving a hole in the ground, so a
	// tile waits at most 15 s for OpenStreetMap (Overpass can take minutes when busy) and is then
	// served without the taxiways pressed into it.
	TWeakPtr<FOpenTerrainServer> Weak = AsShared();
	TSharedRef<TFunction<void()>> Attempt = MakeShared<TFunction<void()>>();
	TSharedRef<bool> bServed = MakeShared<bool>(false);
	const double Deadline = FPlatformTime::Seconds() + 15.0;
	// The water mask goes only to a client that asks for it: Cesium for Unreal names the extensions
	// it wants in the query (extensions=octvertexnormals-watermask), Cesium JS in Accept.
	const FString* Ext = Req.QueryParams.Find(TEXT("extensions"));
	bool bWaterMask = Ext && Ext->Contains(TEXT("watermask"));
	for (const TPair<FString, TArray<FString>>& H : Req.Headers)
	{
		if (H.Key.Equals(TEXT("Accept"), ESearchCase::IgnoreCase))
		{
			bWaterMask |= FString::Join(H.Value, TEXT(",")).Contains(TEXT("watermask"));
		}
	}
	*Attempt = [Weak, Keys, Runways, Paved, Z, X, Y, bWaterMask, Done, Attempt, bServed, Deadline]() mutable
	{
		if (*bServed)
		{
			return;
		}
		const TSharedPtr<FOpenTerrainServer> Self = Weak.Pin();
		if (!Self)
		{
			*bServed = true;
			Done(FHttpServerResponse::Error(EHttpServerResponseCodes::ServiceUnavail));
			*Attempt = nullptr;  // breaks the self-reference; nothing in this closure is touched after
			return;
		}
		TArray<uint64> Missing = Keys.FilterByPredicate([&](uint64 K) { return !Self->Tiles.Contains(K); });
		// Airports whose map data failed and wait for a retry are served without it, or this would
		// ask for them again at once, forever.
		const double Now = FPlatformTime::Seconds();
		TArray<FAirport*> NoOsm = Now >= Deadline ? TArray<FAirport*>()
			: Paved.FilterByPredicate([Now](const FAirport* A) { return A->Osm != FAirport::EOsm::Loaded && !(A->bOsmFailed && Now < A->OsmRetryAt); });
		if (!Missing.IsEmpty() || !NoOsm.IsEmpty())
		{
			if (!NoOsm.IsEmpty())
			{
				// Map data is outstanding: try again at the deadline whether or not it comes, even if
				// heights are still loading too (a later attempt asks for those again, which only joins
				// the download already under way).
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Attempt](float) { if (*Attempt) { (*Attempt)(); } return false; }),
					float(FMath::Max(Deadline - Now, 0.1)));
			}
			TSharedRef<int32> Left = MakeShared<int32>(Missing.Num() + NoOsm.Num());
			for (uint64 K : Missing)
			{
				Self->Request(K, [Left, Attempt] { if (--*Left == 0 && *Attempt) (*Attempt)(); });
			}
			for (FAirport* A : NoOsm)
			{
				// The tile may already be served at the deadline, which unbinds Attempt, before this map data comes.
				Self->RequestOsm(*A, [Left, Attempt] { if (--*Left == 0 && *Attempt) (*Attempt)(); });
			}
			return;
		}
		FTileMap Snapshot;
		for (uint64 K : Keys)
		{
			Snapshot.Add(K, Self->Tiles[K]);
		}
		TArray<FFlatRunway> Flat;
		for (FRunway* R : Runways)
		{
			if (!R->bResolved)
			{
				FAirportDatabase::Resolve(*R, [&](double La, double Lo) { return SampleMsl(Snapshot, 12, La, Lo); });
			}
			Flat.Add({ R->Ends[0].Lat, R->Ends[0].Lon, R->HeightM[0], R->Ends[1].Lat, R->Ends[1].Lon, R->HeightM[1], R->WidthM / 2 });
		}
		TArray<FAirport> PavedCopy;
		for (const FAirport* A : Paved)
		{
			if (!A->Pavements.IsEmpty())
			{
				PavedCopy.Add(*A);
			}
		}
		++Self->Served;
		*bServed = true;
		Async(EAsyncExecution::ThreadPool, [Snapshot = MoveTemp(Snapshot), Flat = MoveTemp(Flat), PavedCopy = MoveTemp(PavedCopy), Z, X, Y, bWaterMask, Done]() mutable
		{
			TArray<uint8> Bytes = BuildTile(Z, X, Y, Snapshot, Flat, PavedCopy, bWaterMask);
			AsyncTask(ENamedThreads::GameThread, [Bytes = MoveTemp(Bytes), Done]() mutable
			{
				Done(FHttpServerResponse::Create(MoveTemp(Bytes), TEXT("application/vnd.quantized-mesh")));
			});
		});
		*Attempt = nullptr;  // breaks the self-reference; must stay the last statement
	};
	(*Attempt)();
	return true;
}

FString FOpenTerrainServer::CachePath(uint64 K) const
{
	return FPaths::ProjectSavedDir() / FString::Printf(TEXT("TerrainCache/%d/%d/%d.png"), int32(K >> 48), int32((K >> 24) & 0xFFFFFF), int32(K & 0xFFFFFF));
}

TSharedPtr<const FOpenTerrainServer::FHeights> FOpenTerrainServer::Decode(const TArray<uint8>& Png, uint64 Key)
{
	TSharedPtr<IImageWrapper> Image = ImageWrappers->CreateImageWrapper(EImageFormat::PNG);
	TArray<uint8> Rgba;
	if (!Image || !Image->SetCompressed(Png.GetData(), Png.Num()) || Image->GetWidth() != 256 || Image->GetHeight() != 256
		|| !Image->GetRaw(ERGBFormat::RGBA, 8, Rgba))
	{
		return nullptr;
	}
	TSharedPtr<FHeights> H = MakeShared<FHeights>();
	H->SetNumUninitialized(256 * 256);
	for (int32 P = 0; P < 256 * 256; ++P)
	{
		(*H)[P] = Rgba[P * 4] * 256.0f + Rgba[P * 4 + 1] + Rgba[P * 4 + 2] / 256.0f - 32768.0f;
	}
	const int32 Zoom = int32(Key >> 48), TileY = int32(Key & 0xFFFFFF);
	if (Zoom < 12)
	{
		// The coarse tiles, which the distance is drawn from, hold single readings hundreds of metres
		// too high (a dozen in the pine flats of New Jersey), which stood on the horizon as pyramids.
		// A bump no more than three samples wide on ground that is flat all round it is filled in.
		if (Zoom >= 7)
		{
			TArray<float>& C = *H;
			const TArray<float> Raw = C;
			for (int32 Y = 0; Y < 256; ++Y)
			{
				for (int32 X = 0; X < 256; ++X)
				{
					const float Here = Raw[Y * 256 + X];
					// Nearly everywhere the ground two samples away is enough to rule a spike out.
					if (Here < 50.0f || Here - Raw[Y * 256 + (X >= 2 ? X - 2 : X + 2)] < 45.0f || Here - Raw[Y * 256 + (X < 254 ? X + 2 : X - 2)] < 45.0f)
					{
						continue;
					}
					TArray<float, TInlineAllocator<16>> Ring;
					for (int32 Dy = -2; Dy <= 2; ++Dy)
					{
						for (int32 Dx = -2; Dx <= 2; ++Dx)
						{
							if (FMath::Max(FMath::Abs(Dx), FMath::Abs(Dy)) == 2 && X + Dx >= 0 && X + Dx < 256 && Y + Dy >= 0 && Y + Dy < 256)
							{
								Ring.Add(Raw[(Y + Dy) * 256 + X + Dx]);
							}
						}
					}
					Ring.Sort();
					// A second spike may stand near, so the ring's top two samples don't count.
					const float Low = Ring[0], High = Ring[Ring.Num() - 3];
					if (High - Low < 45.0f && Here - High > 45.0f + (High - Low))
					{
						C[Y * 256 + X] = Ring[Ring.Num() / 2];
					}
				}
			}
		}
		return H;
	}
	// Some coastal tiles (Jamaica Bay, for one) hold blocks of garbage: specks thousands of metres deep
	// beside sea-level water, fringed by smooth false ramps tens of metres high. At 30 m a pixel or
	// finer no real seabed drops 250 m at the shore, so each speck is grown through the ground round
	// it that isn't sea level, out to 60 m, and the whole patch is filled from the ground around it,
	// working inwards from the edge that touches water or low ground.
	TArray<float>& V = *H;
	const double TileLat = FMath::RadiansToDegrees(FMath::Atan(FMath::Sinh(PI - 2.0 * PI * (TileY + 0.5) / double(1 << Zoom))));
	const double PixelM = 156543.03 * FMath::Cos(FMath::DegreesToRadians(TileLat)) / double(1 << Zoom);
	const int32 Cap = FMath::Max(1, int32(60.0 / PixelM));
	TArray<int16> Dist;
	Dist.Init(-1, 256 * 256);
	TArray<int32> Queue;
	for (int32 P = 0; P < 256 * 256; ++P)
	{
		if (V[P] <= -250.0f)
		{
			Dist[P] = 0;
			Queue.Add(P);
		}
	}
	if (Queue.IsEmpty())
	{
		return H;
	}
	auto Neighbours = [](int32 P, auto&& Visit)
	{
		const int32 X = P % 256, Y = P / 256;
		for (int32 J = FMath::Max(Y - 1, 0); J <= FMath::Min(Y + 1, 255); ++J)
		{
			for (int32 I = FMath::Max(X - 1, 0); I <= FMath::Min(X + 1, 255); ++I)
			{
				if (I != X || J != Y)
				{
					Visit(J * 256 + I);
				}
			}
		}
	};
	for (int32 Q = 0; Q < Queue.Num(); ++Q)
	{
		const int32 P = Queue[Q];
		if (Dist[P] < Cap)
		{
			Neighbours(P, [&](int32 N)
			{
				if (Dist[N] < 0 && (V[N] < -2.0f || V[N] > 0.4f))
				{
					Dist[N] = Dist[P] + 1;
					Queue.Add(N);
				}
			});
		}
	}
	// Fill: seed with the patch's pixels that touch sound ground below 20 m, then work inwards, each
	// pixel taking the mean of its sound (or already filled) neighbours.
	TArray<int32> Fill;
	TBitArray<> Queued(false, 256 * 256);
	for (const int32 P : Queue)
	{
		bool bShore = false;
		Neighbours(P, [&](int32 N) { bShore |= Dist[N] < 0 && FMath::Abs(V[N]) < 20.0f; });
		if (bShore)
		{
			Fill.Add(P);
			Queued[P] = true;
		}
	}
	for (int32 F = 0; F < Fill.Num(); ++F)
	{
		const int32 P = Fill[F];
		double Sum = 0;
		int32 Count = 0;
		Neighbours(P, [&](int32 N)
		{
			if (Dist[N] < 0)
			{
				Sum += V[N];
				++Count;
			}
			else if (!Queued[N])
			{
				Fill.Add(N);
				Queued[N] = true;
			}
		});
		if (Count > 0)
		{
			V[P] = float(Sum / Count);
			Dist[P] = -1;   // sound from here on
		}
	}
	return H;
}

void FOpenTerrainServer::Store(uint64 K, TSharedPtr<const FHeights> Heights)
{
	if (!Heights)
	{
		UE_LOG(LogOpenTerrain, Warning, TEXT("Terrain tile %s failed; it will read as sea level"), *CachePath(K));
	}
	if (!Tiles.Contains(K))
	{
		TileOrder.Add(K);
	}
	Tiles.Add(K, Heights);
	while (TileOrder.Num() > CacheTiles)
	{
		Tiles.Remove(TileOrder[0]);
		TileOrder.RemoveAt(0);
	}
	TArray<TFunction<void()>> Callbacks;
	Waiting.RemoveAndCopyValue(K, Callbacks);
	for (TFunction<void()>& F : Callbacks)
	{
		F();
	}
}

void FOpenTerrainServer::Request(uint64 K, TFunction<void()> OnReady)
{
	if (Tiles.Contains(K))
	{
		OnReady();
		return;
	}
	if (TArray<TFunction<void()>>* W = Waiting.Find(K))
	{
		W->Add(MoveTemp(OnReady));
		return;
	}
	Waiting.Add(K).Add(MoveTemp(OnReady));
	TWeakPtr<FOpenTerrainServer> Weak = AsShared();
	const FString File = CachePath(K);
	auto Finish = [Weak, K](TSharedPtr<const FHeights> H)
	{
		AsyncTask(ENamedThreads::GameThread, [Weak, K, H]
		{
			if (const TSharedPtr<FOpenTerrainServer> Self = Weak.Pin())
			{
				Self->Store(K, H);
			}
		});
	};
	if (IFileManager::Get().FileExists(*File))
	{
		Async(EAsyncExecution::ThreadPool, [File, Finish, K]
		{
			TArray<uint8> Png;
			FFileHelper::LoadFileToArray(Png, *File);
			Finish(Decode(Png, K));
		});
		return;
	}
	const FString Url = FString::Printf(TEXT("https://s3.amazonaws.com/elevation-tiles-prod/terrarium/%d/%d/%d.png"),
		int32(K >> 48), int32((K >> 24) & 0xFFFFFF), int32(K & 0xFFFFFF));
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Http = FHttpModule::Get().CreateRequest();
	Http->SetURL(Url);
	Http->SetVerb(TEXT("GET"));
	Http->OnProcessRequestComplete().BindLambda([File, Finish, K](FHttpRequestPtr, FHttpResponsePtr Resp, bool bOk)
	{
		if (!bOk || !Resp || Resp->GetResponseCode() != 200)
		{
			Finish(nullptr);
			return;
		}
		TArray<uint8> Png = Resp->GetContent();
		Async(EAsyncExecution::ThreadPool, [Png = MoveTemp(Png), File, Finish, K]
		{
			TSharedPtr<const FHeights> H = Decode(Png, K);
			if (H)
			{
				FFileHelper::SaveArrayToFile(Png, *File);
			}
			Finish(H);
		});
	});
	Http->ProcessRequest();
}

double FOpenTerrainServer::SampleMslBlocking(double Lat, double Lon, double TimeoutS)
{
	const TArray<uint64> Keys = TerrariumKeys(12, Lat, Lon, Lat, Lon);
	TSharedRef<int32> Left = MakeShared<int32>(Keys.Num());
	for (uint64 K : Keys)
	{
		Request(K, [Left] { --*Left; });
	}
	// Nothing ticks yet at startup, so pump HTTP and the game thread's task queue by hand.
	const double End = FPlatformTime::Seconds() + TimeoutS;
	while (*Left > 0 && FPlatformTime::Seconds() < End)
	{
		FHttpModule::Get().GetHttpManager().Tick(0.01f);
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		FPlatformProcess::Sleep(0.01f);
	}
	if (*Left > 0)
	{
		UE_LOG(LogOpenTerrain, Warning, TEXT("Timed out fetching terrain at %.4f, %.4f"), Lat, Lon);
	}
	return SampleMsl(Tiles, 12, Lat, Lon);
}

void FOpenTerrainServer::ResolveBlocking(FRunway& Rwy)
{
	if (!Rwy.bResolved)
	{
		FAirportDatabase::Resolve(Rwy, [this](double La, double Lo) { return SampleMslBlocking(La, Lo); });
	}
}

void FOpenTerrainServer::ResolveAsync(TArray<FRunway*> Runways, TFunction<void()> Done)
{
	TArray<uint64> Keys;
	for (const FRunway* R : Runways)
	{
		for (const FRunwayEnd& E : R->Ends)
		{
			if (!R->bResolved && E.ElevationFt == 0)
			{
				for (uint64 K : TerrariumKeys(12, E.Lat, E.Lon, E.Lat, E.Lon))
				{
					Keys.AddUnique(K);
				}
			}
		}
	}
	TWeakPtr<FOpenTerrainServer> Weak = AsShared();
	auto Finish = [Weak, Runways, Done]
	{
		const TSharedPtr<FOpenTerrainServer> Self = Weak.Pin();
		if (!Self)
		{
			return;
		}
		for (FRunway* R : Runways)
		{
			if (!R->bResolved)
			{
				FAirportDatabase::Resolve(*R, [&](double La, double Lo) { return SampleMsl(Self->Tiles, 12, La, Lo); });
			}
		}
		Done();
	};
	if (Keys.IsEmpty())
	{
		Finish();
		return;
	}
	TSharedRef<int32> Left = MakeShared<int32>(Keys.Num());
	for (uint64 K : Keys)
	{
		Request(K, [Left, Finish] { if (--*Left == 0) Finish(); });
	}
}

namespace
{
	const TCHAR* const OverpassMirrors[] = {
		TEXT("https://overpass-api.de/api/interpreter"),
		TEXT("https://maps.mail.ru/osm/tools/overpass/api/interpreter"),
		TEXT("https://overpass.kumi.systems/api/interpreter"),
		TEXT("https://overpass.private.coffee/api/interpreter"),
	};
}

FString FOpenTerrainServer::OsmCachePath(const FAirport& A, int32 Part) const
{
	// Part 0, pavements and buildings (v2 added buildings to the query); part 1, stands and gates;
	// part 2, the aerodrome's outline.
	return FPaths::ProjectSavedDir() / TEXT("OsmCache") / (A.Icao + (Part == 0 ? TEXT(".v2.json") : Part == 1 ? TEXT(".stands.json") : TEXT(".boundary2.json")));
}

void FOpenTerrainServer::RequestOsm(FAirport& A, TFunction<void()> OnReady)
{
	if (A.Osm == FAirport::EOsm::Loaded)
	{
		OnReady();
		return;
	}
	// After a failure, callers go ahead without the map data until the retry time comes round.
	if (A.bOsmFailed && A.Osm == FAirport::EOsm::NotLoaded && FPlatformTime::Seconds() < A.OsmRetryAt)
	{
		OnReady();
		return;
	}
	OsmWaiting.FindOrAdd(&A).Add(MoveTemp(OnReady));
	if (A.Osm == FAirport::EOsm::Loading)
	{
		return;
	}
	A.Osm = FAirport::EOsm::Loading;
	TWeakPtr<FOpenTerrainServer> Weak = AsShared();
	FAirport* Ap = &A;
	// The three parts go at once (up to three Overpass queries run together) and the airport is
	// built when the last one is in. One after another, a slow boundary held up the taxiways.
	// A busy Overpass can take minutes to answer or to fail on every mirror: if it hasn't answered
	// in 12 s, inside the 15 s the terrain tiles wait for map data, draw the vector tiles' stand-in
	// meanwhile. The full answer replaces it when it comes.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Weak, Ap](float)
	{
		if (const TSharedPtr<FOpenTerrainServer> Self = Weak.Pin(); Self && Ap->Osm == FAirport::EOsm::Loading)
		{
			Self->ApplyVectorFallback(Ap, [] {});
		}
		return false;
	}), 12.0f);
	struct FParts { FString Json[3]; int32 Left = 3; };
	TSharedRef<FParts> Parts = MakeShared<FParts>();
	for (int32 Part = 0; Part < 3; ++Part)
	{
		GetOsmPart(Ap, Part, [Weak, Ap, Parts, Part](FString&& Json)
		{
			Parts->Json[Part] = MoveTemp(Json);
			if (--Parts->Left > 0 || !Weak.IsValid())
			{
				return;
			}
			const double Width = Ap->DefaultTaxiwayWidthM();
			const bool bFailed = Parts->Json[0].IsEmpty();   // a real answer, even for an empty area, is JSON
			if (bFailed && !Ap->bVectorPavements)
			{
				// No Overpass server answered: draw the vector tiles' stand-in, then carry on as a failure.
				if (const TSharedPtr<FOpenTerrainServer> Self = Weak.Pin())
				{
					Self->ApplyVectorFallback(Ap, [Weak, Ap]
					{
						if (const TSharedPtr<FOpenTerrainServer> Self2 = Weak.Pin())
						{
							Self2->FinishOsm(Ap, {}, {}, true);
						}
					});
				}
				return;
			}
			Async(EAsyncExecution::ThreadPool, [Weak, Ap, Width, bFailed, Parts]
			{
				TArray<FPavement> P = FAirport::ParseOverpass(Parts->Json[0], Width);
				FAirport::FindUnmarkedTower(P);
				TArray<FStand> St = FAirport::ParseStands(Parts->Json[1], &P);
				FAirport::ClearStandsOfBuildings(St, P);
				FAirport::LayOutStands(St, P);
				TArray<TArray<FVector2D>> Bd = FAirport::ParseBoundary(Parts->Json[2]);
				TArray<FVector2D> Heli = FAirport::ParseHelipads(Parts->Json[2]);
				AsyncTask(ENamedThreads::GameThread, [Weak, Ap, bFailed, P = MoveTemp(P), St = MoveTemp(St), Bd = MoveTemp(Bd), Heli = MoveTemp(Heli)]() mutable
				{
					if (const TSharedPtr<FOpenTerrainServer> Self = Weak.Pin())
					{
						Ap->Boundary = MoveTemp(Bd);
						Ap->Helipads = MoveTemp(Heli);
						Self->FinishOsm(Ap, MoveTemp(P), MoveTemp(St), bFailed);
					}
				});
			});
		});
	}
}

void FOpenTerrainServer::GetOsmPart(FAirport* A, int32 Part, TFunction<void(FString&&)> Done)
{
	const double MLat = 1500 / 111000.0;
	const double MLon = 1500 / (111000.0 * FMath::Max(0.05, FMath::Cos(FMath::DegreesToRadians(A->Lat))));
	const FString Box = FString::Printf(TEXT("%.6f,%.6f,%.6f,%.6f"),
		A->Bounds.Min.Y - MLat, A->Bounds.Min.X - MLon, A->Bounds.Max.Y + MLat, A->Bounds.Max.X + MLon);
	// Part 0: pavements in the box, and the buildings inside any aerodrome outline in it.
	// Part 1: stands (points or lead-in lines) and the gates on the terminals.
	// Part 2: the aerodrome outline itself, for the perimeter fence, and the helipads.
	const FString Query = Part == 2
		? FString::Printf(TEXT("[out:json][timeout:60];(way[\"aeroway\"=\"aerodrome\"](%s);relation[\"aeroway\"=\"aerodrome\"](%s);"
			"node[\"aeroway\"=\"helipad\"](%s);way[\"aeroway\"=\"helipad\"](%s););out geom;"), *Box, *Box, *Box, *Box)
		: Part == 0
		// The buildings are looked up in the box as well as inside the outline: the box is indexed
		// and cheap, while the outline alone made big airports like KEWR time out on busy servers.
		? FString::Printf(TEXT("[out:json][timeout:120];"
			"(way[\"aeroway\"~\"^(taxiway|taxilane|apron)$\"](%s);relation[\"aeroway\"=\"apron\"](%s);)->.paved;"
			"(way[\"aeroway\"=\"aerodrome\"](%s);relation[\"aeroway\"=\"aerodrome\"](%s);)->.fields;"
			".fields map_to_area->.inside;"
			"(way[\"building\"](%s)(area.inside);relation[\"building\"][\"type\"=\"multipolygon\"](%s)(area.inside);"
			"way[\"aeroway\"~\"^(terminal|hangar)$\"](%s)(area.inside);)->.built;"
			"(.paved;.built;);out geom;"), *Box, *Box, *Box, *Box, *Box, *Box, *Box)
		: FString::Printf(TEXT("[out:json][timeout:60];"
			"(node[\"aeroway\"~\"^(gate|parking_position)$\"](%s);way[\"aeroway\"=\"parking_position\"](%s););out geom;"), *Box, *Box);
	GetOsm(OsmCachePath(*A, Part), Query, A->Icao + (Part == 0 ? TEXT(" pavements") : Part == 1 ? TEXT(" stands") : TEXT(" boundary")), 0, MoveTemp(Done));
}

// -OverpassOfflineFor=S: act as if no server answers, and nothing is cached, for the first S
// seconds, to test the retry.
static bool OverpassOffline()
{
	static const double Started = FPlatformTime::Seconds();
	double Offline = 0;
	return FParse::Value(FCommandLine::Get(), TEXT("OverpassOfflineFor="), Offline) && FPlatformTime::Seconds() - Started < Offline;
}

void FOpenTerrainServer::GetOsm(const FString& File, const FString& Query, const FString& Label, int32 Priority, TFunction<void(FString&&)> Done)
{
	if (IFileManager::Get().FileExists(*File) && !OverpassOffline())
	{
		Async(EAsyncExecution::ThreadPool, [File, Done = MoveTemp(Done)]() mutable
		{
			FString Json;
			FFileHelper::LoadFileToString(Json, *File);
			AsyncTask(ENamedThreads::GameThread, [Json = MoveTemp(Json), Done = MoveTemp(Done)]() mutable { Done(MoveTemp(Json)); });
		});
		return;
	}
	TWeakPtr<FOpenTerrainServer> Weak = AsShared();
	TFunction<void()> Job = [Weak, File, Query, Label, Done = MoveTemp(Done)]() mutable
	{
		if (const TSharedPtr<FOpenTerrainServer> Self = Weak.Pin())
		{
			Self->FetchOsm(File, Query, Label, 0, 0, MoveTemp(Done));
		}
	};
	// Airports go ahead of the city scenery, which only fills in around them, and buildings ahead of trees.
	int32 At = 0;
	while (At < OsmQueue.Num() && OsmQueue[At].Key <= Priority)
	{
		++At;
	}
	OsmQueue.Insert(TPair<int32, TFunction<void()>>(Priority, MoveTemp(Job)), At);
	NextOsm();
}

void FOpenTerrainServer::NextOsm()
{
	// Overpass allows a client only a couple of queries at once per server, so up to three go at a
	// time, each starting on a different mirror. One at a time, the city tiles waited minutes behind
	// a busy server and places away from the prebuilt NYC, SF and Seattle tiles showed no buildings.
	while (OsmActive < MaxOsmActive && !OsmQueue.IsEmpty())
	{
		++OsmActive;
		++OsmJobs;
		TFunction<void()> Job = MoveTemp(OsmQueue[0].Value);
		OsmQueue.RemoveAt(0);
		Job();
	}
}

int32 FOpenTerrainServer::FirstMirror(const FString& Label) const
{
	// Spread by the query's name, so one query keeps its order through the mirrors on retries.
	return int32(GetTypeHash(Label) % uint32(UE_ARRAY_COUNT(OverpassMirrors)));
}

void FOpenTerrainServer::FetchOsm(const FString& File, const FString& Query, const FString& Label, int32 Mirror, int32 Round, TFunction<void(FString&&)> Done)
{
	// The aerodrome's outline only places the perimeter fence and the helipads, so it gets one pass
	// round the mirrors and no waiting rounds; the next run tries again.
	const int32 Rounds = Label.EndsWith(TEXT(" boundary")) ? 0 : 6;
	if (Mirror >= UE_ARRAY_COUNT(OverpassMirrors) && Round < Rounds)
	{
		// Busy servers answer 502 or 504, or rate-limit, for a minute or more; go round the mirrors
		// again after a longer pause each time (10 s, 20 s, ... about 3.5 minutes in all).
		TWeakPtr<FOpenTerrainServer> Weak = AsShared();
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Weak, File, Query, Label, Round, Done = MoveTemp(Done)](float) mutable
		{
			if (const TSharedPtr<FOpenTerrainServer> Self = Weak.Pin())
			{
				Self->FetchOsm(File, Query, Label, 0, Round + 1, MoveTemp(Done));
			}
			return false;
		}), 10.0f * (Round + 1));
		return;
	}
	if (OverpassOffline())
	{
		Mirror = UE_ARRAY_COUNT(OverpassMirrors);
	}
	if (Mirror >= UE_ARRAY_COUNT(OverpassMirrors))
	{
		UE_LOG(LogOpenTerrain, Warning, TEXT("No Overpass mirror answered for %s"), *Label);
		--OsmActive;
		Done(FString());
		NextOsm();
		return;
	}
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Http = FHttpModule::Get().CreateRequest();
	const int32 Server = (FirstMirror(Label) + Mirror) % UE_ARRAY_COUNT(OverpassMirrors);
	Http->SetURL(FString(OverpassMirrors[Server]) + TEXT("?data=") + FGenericPlatformHttp::UrlEncode(Query));
	Http->SetVerb(TEXT("GET"));
	Http->SetHeader(TEXT("User-Agent"), TEXT("FlightSim/0.1 (desktop flight simulator)"));
	// Busy Overpass servers take 40 s or more for a big airport, past the default 30 s idle limit.
	Http->SetTimeout(150);
	Http->SetActivityTimeout(150);
	TWeakPtr<FOpenTerrainServer> Weak = AsShared();
	Http->OnProcessRequestComplete().BindLambda([Weak, File, Query, Label, Mirror, Round, Done = MoveTemp(Done)](FHttpRequestPtr, FHttpResponsePtr Resp, bool bOk) mutable
	{
		const TSharedPtr<FOpenTerrainServer> Self = Weak.Pin();
		if (!Self)
		{
			return;
		}
		if (!bOk || !Resp || Resp->GetResponseCode() != 200 || !Resp->GetContentAsString().Contains(TEXT("\"elements\"")))
		{
			// A 200 without data is a timeout or memory remark from the server, or a rate-limit page.
			FString Why;
			if (Resp && Resp->GetResponseCode() == 200)
			{
				const FString Body = Resp->GetContentAsString();
				const int32 At = Body.Find(TEXT("\"remark\""));
				Why = At != INDEX_NONE ? Body.Mid(At, 120) : Body.Left(60).Replace(TEXT("\n"), TEXT(" "));
			}
			UE_LOG(LogOpenTerrain, Log, TEXT("Overpass mirror %d failed for %s (%d) %s; trying the next"), Mirror, *Label, Resp ? Resp->GetResponseCode() : 0, *Why);
			Self->FetchOsm(File, Query, Label, Mirror + 1, Round, MoveTemp(Done));
			return;
		}
		FString Json = Resp->GetContentAsString();
		Async(EAsyncExecution::ThreadPool, [File, Json]
		{
			FFileHelper::SaveStringToFile(Json, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		});
		--Self->OsmActive;
		Done(MoveTemp(Json));
		Self->NextOsm();
	});
	Http->ProcessRequest();
}

void FOpenTerrainServer::RequestCityTile(int32 LatI, int32 LonI, bool bGreeneryOnly, TFunction<void(FString&&)> Done)
{
	const double S = LatI / double(CityTilesPerDegree), W = LonI / double(CityTilesPerDegree);
	const double N = S + 1.0 / CityTilesPerDegree, E = W + 1.0 / CityTilesPerDegree;
	const FString Box = FString::Printf(TEXT("%.6f,%.6f,%.6f,%.6f"), S, W, N, E);
	const FString GreenAreas = FString::Printf(TEXT("way[\"natural\"=\"wood\"](%s);way[\"landuse\"=\"forest\"](%s);way[\"leisure\"~\"^(park|garden)$\"](%s);"
		"node[\"natural\"=\"tree\"](%s);"), *Box, *Box, *Box, *Box);
	const FString Built = bGreeneryOnly ? FString()
		: FString::Printf(TEXT("way[\"building\"](%s);relation[\"building\"][\"type\"=\"multipolygon\"](%s);"), *Box, *Box);
	const FString Query = TEXT("[out:json][timeout:120];(") + Built + GreenAreas + TEXT(");out geom qt;");
	const FString File = FPaths::ProjectSavedDir() / TEXT("OsmCache") / TEXT("City")
		/ FString::Printf(TEXT("%s%d_%d.json"), bGreeneryOnly ? TEXT("green_") : TEXT(""), LatI, LonI);
	GetOsm(File, Query, FString::Printf(TEXT("city tile %d,%d"), LatI, LonI), bGreeneryOnly ? 2 : 1, MoveTemp(Done));
}

void FOpenTerrainServer::RequestRoads(int32 LatI, int32 LonI, TFunction<void(FString&&)> Done)
{
	const double S = LatI / double(CityTilesPerDegree), W = LonI / double(CityTilesPerDegree);
	const FString Box = FString::Printf(TEXT("%.6f,%.6f,%.6f,%.6f"), S, W, S + 1.0 / CityTilesPerDegree, W + 1.0 / CityTilesPerDegree);
	const FString Query = FString::Printf(TEXT("[out:json][timeout:90];"
		"way[\"highway\"~\"^(motorway|trunk|primary|secondary|tertiary|residential|unclassified|living_street|motorway_link|trunk_link|primary_link)$\"](%s);"
		"out geom qt;"), *Box);
	const FString File = FPaths::ProjectSavedDir() / TEXT("OsmCache") / TEXT("Roads") / FString::Printf(TEXT("%d_%d.json"), LatI, LonI);
	GetOsm(File, Query, FString::Printf(TEXT("roads %d,%d"), LatI, LonI), 3, MoveTemp(Done));
}

void FOpenTerrainServer::RequestObstacles(const FString& Icao, double Lat, double Lon, double RadiusM, TFunction<void(FString&&)> Done)
{
	const FString Around = FString::Printf(TEXT("around:%.0f,%.6f,%.6f"), RadiusM, Lat, Lon);
	const FString Query = FString::Printf(TEXT("[out:json][timeout:60];("
		"node[\"man_made\"~\"^(mast|tower|chimney)$\"](%s);"
		"way[\"man_made\"~\"^(tower|chimney)$\"](%s);"
		"node[\"power\"=\"generator\"][\"generator:source\"=\"wind\"](%s);"
		");out center tags qt;"), *Around, *Around, *Around);
	const FString File = FPaths::ProjectSavedDir() / TEXT("OsmCache") / TEXT("Obstacles") / (Icao + TEXT(".json"));
	GetOsm(File, Query, TEXT("obstacles ") + Icao, 4, MoveTemp(Done));
}

void FOpenTerrainServer::RequestTerrain(double South, double West, double North, double East, TFunction<void()> Done, int32 Zoom)
{
	const TArray<uint64> Keys = TerrariumKeys(Zoom, South, West, North, East);
	TArray<uint64> Missing;
	for (uint64 K : Keys)
	{
		if (!Tiles.Contains(K))
		{
			Missing.Add(K);
		}
	}
	if (Missing.IsEmpty())
	{
		Done();
		return;
	}
	TSharedRef<int32> Left = MakeShared<int32>(Missing.Num());
	TSharedRef<TFunction<void()>> Finish = MakeShared<TFunction<void()>>(MoveTemp(Done));
	for (uint64 K : Missing)
	{
		Request(K, [Left, Finish] { if (--*Left == 0) (*Finish)(); });
	}
}

void FOpenTerrainServer::ApplyVectorFallback(FAirport* Ap, TFunction<void()> Then)
{
	// OpenFreeMap's vector tiles (a CDN, rarely down) carry the taxiway centrelines, aprons, the
	// aerodrome's outline, its buildings and gates, without widths, building uses or stop lines:
	// drawn while Overpass is unreachable, until a full load replaces them.
	if (Ap->bVectorPavements)
	{
		Then();
		return;
	}
	const double Width = Ap->DefaultTaxiwayWidthM();
	const double MLat = 1500 / 111000.0, MLon = 1500 / (111000.0 * FMath::Max(0.05, FMath::Cos(FMath::DegreesToRadians(Ap->Lat))));
	TWeakPtr<FOpenTerrainServer> Weak = AsShared();
	VectorTiles::Request(Ap->Bounds.Min.Y - MLat, Ap->Bounds.Min.X - MLon, Ap->Bounds.Max.Y + MLat, Ap->Bounds.Max.X + MLon,
		[Weak, Ap, Width, Then = MoveTemp(Then)](TSharedRef<FVectorCity> V)
	{
		const TSharedPtr<FOpenTerrainServer> Self = Weak.Pin();
		if (!Self || Ap->Osm == FAirport::EOsm::Loaded)
		{
			Then();
			return;
		}
		TArray<FPavement> P = MoveTemp(V->Aeroways);
		for (FPavement& T : P)
		{
			T.WidthM = T.IsArea() ? 0.0 : Width;
		}
		// The buildings inside the aerodrome's outline (concourses and terminals, which the
		// city's Overture tiles often lack), or on the aprons where no outline came, once
		// each: an outline crossing a tile edge comes in both tiles.
		auto Inside = [](const TArray<FVector2D>& Poly, const FVector2D& Q)
		{
			bool bIn = false;
			for (int32 I = 0, J = Poly.Num() - 1; I < Poly.Num(); J = I++)
			{
				if ((Poly[I].Y > Q.Y) != (Poly[J].Y > Q.Y) && Q.X < (Poly[J].X - Poly[I].X) * (Q.Y - Poly[I].Y) / (Poly[J].Y - Poly[I].Y) + Poly[I].X)
				{
					bIn = !bIn;
				}
			}
			return bIn;
		};
		const int32 Paved = P.Num();
		TArray<FVector2D> Mids;
		for (FPavement& B : V->Buildings)
		{
			FVector2D Mid(0, 0);
			for (const FVector2D& LL : B.LonLat)
			{
				Mid += LL / B.LonLat.Num();
			}
			bool bOnApron = false;
			for (const TArray<FVector2D>& Field : V->Aerodromes)
			{
				bOnApron |= Inside(Field, Mid);
			}
			for (int32 I = 0; I < Paved && !bOnApron && V->Aerodromes.IsEmpty(); ++I)
			{
				bOnApron = P[I].IsArea() && Inside(P[I].LonLat, Mid);
			}
			if (bOnApron && !Mids.ContainsByPredicate([&](const FVector2D& M) { return M.Equals(Mid, 2e-5); }))
			{
				Mids.Add(Mid);
				if (B.HeightM <= 0)
				{
					// No height in the tiles: a shed about 4 m, a big hall up to 16 m, by its footprint.
					double Area = 0;
					for (int32 K = 0; K + 1 < B.LonLat.Num(); ++K)
					{
						Area += FVector2D::CrossProduct(Geo::ToLocal(Mid.Y, Mid.X, B.LonLat[K].Y, B.LonLat[K].X), Geo::ToLocal(Mid.Y, Mid.X, B.LonLat[K + 1].Y, B.LonLat[K + 1].X)) / 2;
					}
					B.HeightM = FMath::Clamp(3.5 + 0.08 * FMath::Sqrt(FMath::Abs(Area)), 4.0, 16.0);
				}
				P.Add(MoveTemp(B));
			}
		}
		// A stand at each gate on those buildings: the nose 20 m out from the nearest wall,
		// facing it (the tiles carry no stop lines).
		TArray<FStand> St;
		struct FOutline { TArray<FVector2D> Ring; FVector2D Mid; FBox2D Box; };
		TArray<FOutline> Outlines;
		for (int32 I = Paved; I < P.Num(); ++I)
		{
			FOutline O{ {}, FVector2D(0, 0), FBox2D(ForceInit) };
			for (const FVector2D& LL : P[I].LonLat)
			{
				O.Ring.Add(Geo::ToLocal(Ap->Lat, Ap->Lon, LL.Y, LL.X));
				O.Mid += O.Ring.Last() / P[I].LonLat.Num();
				O.Box += O.Ring.Last();
			}
			Outlines.Add(MoveTemp(O));
		}
		for (const FVectorGate& G : V->Gates)
		{
			if (G.Ref.IsEmpty() || St.ContainsByPredicate([&](const FStand& S) { return S.bHasGate && Geo::DistanceM(S.GateLat, S.GateLon, G.LonLat.Y, G.LonLat.X) < 5.0; }))
			{
				continue;
			}
			const FVector2D Gl = Geo::ToLocal(Ap->Lat, Ap->Lon, G.LonLat.Y, G.LonLat.X);
			double BestD = 50.0;
			int32 BestI = -1;
			FVector2D Wall, Away;
			for (int32 I = 0; I < Outlines.Num(); ++I)
			{
				const TArray<FVector2D>& Ring = Outlines[I].Ring;
				if (!Outlines[I].Box.ExpandBy(BestD).IsInside(Gl))
				{
					continue;
				}
				for (int32 K = 0; K + 1 < Ring.Num(); ++K)
				{
					const FVector2D E = Ring[K + 1] - Ring[K];
					const double T = E.SizeSquared() > 0 ? FMath::Clamp(FVector2D::DotProduct(Gl - Ring[K], E) / E.SizeSquared(), 0.0, 1.0) : 0.0;
					const FVector2D F = Ring[K] + E * T;
					const double D = FVector2D::Distance(Gl, F);
					if (D < BestD)
					{
						BestD = D;
						BestI = Paved + I;
						Wall = F;
						// Out of the wall: towards the gate, or away from the building's middle when the gate sits on the wall.
						FVector2D N(-E.Y, E.X);
						N.Normalize();
						const FVector2D Side = D > 1.0 ? Gl - F : F - Outlines[I].Mid;
						Away = FVector2D::DotProduct(N, Side) >= 0 ? N : -N;
					}
				}
			}
			if (BestD >= 50.0)
			{
				continue;
			}
			// Concourse hubs come as overlapping outlines, so the nearest wall can be inside
			// another: step out until the nose stands 20 m clear of every building.
			auto InAnyBuilding = [&](const FVector2D& Q)
			{
				return Outlines.ContainsByPredicate([&](const FOutline& O) { return O.Box.IsInside(Q) && Inside(O.Ring, Q); });
			};
			double Clear = 0;
			while (Clear < 150.0 && InAnyBuilding(Wall + Away * (Clear + 0.5)))
			{
				Clear += 2.0;
			}
			if (Clear >= 150.0)
			{
				continue;
			}
			FStand S;
			S.Ref = G.Ref;
			const double Out = FMath::RadiansToDegrees(FMath::Atan2(Away.X, Away.Y));
			Geo::Offset(G.LonLat.Y, G.LonLat.X, Out, Clear + 20.0 - FVector2D::DotProduct(Gl - Wall, Away), S.Lat, S.Lon);
			S.HeadingDeg = FMath::Fmod(Out + 180.0, 360.0);
			S.bHasGate = true;
			S.GateLat = G.LonLat.Y;
			S.GateLon = G.LonLat.X;
			St.Add(MoveTemp(S));
			P[BestI].Use = FPavement::EUse::Terminal;   // a building with gates on it: glass and steel
		}
		// The uses the tiles don't carry, guessed. Outlines touching a terminal's are part of it
		// (a concourse and its hub come as separate pieces); a big, low hall with no gates on an
		// apron's edge is a hangar.
		TArray<TArray<FVector2D>> Aprons;
		for (int32 I = 0; I < Paved; ++I)
		{
			if (P[I].Kind == FPavement::EKind::Apron)
			{
				TArray<FVector2D>& A = Aprons.AddDefaulted_GetRef();
				for (const FVector2D& LL : P[I].LonLat)
				{
					A.Add(Geo::ToLocal(Ap->Lat, Ap->Lon, LL.Y, LL.X));
				}
			}
		}
		auto EdgeDistance = [](const TArray<FVector2D>& Ring, const FVector2D& Q)
		{
			double Best = 1e9;
			for (int32 K = 0; K + 1 < Ring.Num(); ++K)
			{
				const FVector2D E = Ring[K + 1] - Ring[K];
				const double T = E.SizeSquared() > 0 ? FMath::Clamp(FVector2D::DotProduct(Q - Ring[K], E) / E.SizeSquared(), 0.0, 1.0) : 0.0;
				Best = FMath::Min(Best, FVector2D::Distance(Q, Ring[K] + E * T));
			}
			return Best;
		};
		auto Touch = [&](const FOutline& A, const FOutline& B)
		{
			if (!A.Box.ExpandBy(3.0).Intersect(B.Box))
			{
				return false;
			}
			for (const FVector2D& Q : A.Ring)
			{
				if (Inside(B.Ring, Q) || EdgeDistance(B.Ring, Q) < 3.0)
				{
					return true;
				}
			}
			for (const FVector2D& Q : B.Ring)
			{
				if (Inside(A.Ring, Q))
				{
					return true;
				}
			}
			return false;
		};
		int32 Joined = 0, Hangars = 0;
		for (bool bGrew = true; bGrew;)
		{
			bGrew = false;
			for (int32 I = 0; I < Outlines.Num(); ++I)
			{
				FPavement& B = P[Paved + I];
				if (B.Use != FPavement::EUse::Terminal && Outlines.ContainsByPredicate([&](const FOutline& O)
					{ const int32 J = int32(&O - Outlines.GetData()); return J != I && P[Paved + J].Use == FPavement::EUse::Terminal && Touch(Outlines[I], O); }))
				{
					B.Use = FPavement::EUse::Terminal;
					bGrew = true;
					++Joined;
				}
			}
		}
		for (int32 I = 0; I < Outlines.Num(); ++I)
		{
			FPavement& B = P[Paved + I];
			double Area = 0;
			for (int32 K = 0; K + 1 < Outlines[I].Ring.Num(); ++K)
			{
				Area += FVector2D::CrossProduct(Outlines[I].Ring[K], Outlines[I].Ring[K + 1]) / 2;
			}
			if (B.Use == FPavement::EUse::Other && FMath::Abs(Area) > 1500.0 && B.HeightM <= 25.0
				&& Aprons.ContainsByPredicate([&](const TArray<FVector2D>& A) { return EdgeDistance(A, Outlines[I].Mid) < 25.0 + FMath::Sqrt(FMath::Abs(Area)) / 2; }))
			{
				B.Use = FPavement::EUse::Hangar;
				++Hangars;
			}
		}
		// Unnamed taxiways that run across an apron are taxilanes, narrower than the taxiways.
		for (int32 I = 0; I < Paved; ++I)
		{
			FPavement& T = P[I];
			if (!T.IsArea() && T.Ref.IsEmpty() && T.LonLat.Num() >= 2)
			{
				const FVector2D Mid = Geo::ToLocal(Ap->Lat, Ap->Lon, (T.LonLat[0].Y + T.LonLat.Last().Y) / 2, (T.LonLat[0].X + T.LonLat.Last().X) / 2);
				if (Aprons.ContainsByPredicate([&](const TArray<FVector2D>& A) { return Inside(A, Mid); }))
				{
					T.WidthM = FMath::Max(7.5, 0.65 * Width);
				}
			}
		}
		UE_LOG(LogOpenTerrain, Log, TEXT("%s: %d buildings joined to terminals, %d taken for hangars"), *Ap->Icao, Joined, Hangars);
		FAirport::AssignStandCodes(St);
		FAirport::LayOutStands(St, P);
		if (!P.IsEmpty() && !Ap->bVectorPavements && Ap->Osm != FAirport::EOsm::Loaded)
		{
			Ap->Pavements = MoveTemp(P);
			Ap->Stands = MoveTemp(St);
			Ap->bVectorPavements = true;
			PaveStands(Ap);
			++Ap->PavementsVersion;
			UE_LOG(LogOpenTerrain, Log, TEXT("%s: %d taxiways, aprons and buildings and %d stands from the vector tiles while Overpass is unreachable"), *Ap->Icao, Ap->Pavements.Num(), Ap->Stands.Num());
		}
		Then();
	});
}

void FOpenTerrainServer::PaveStands(FAirport* A)
{
	// OpenStreetMap's aprons often stop short of the terminal, and an aircraft parked off them would
	// stand on raw terrain. So each stand gets a concrete pad from 5 m ahead of the nose, as wide as
	// the aircraft it is for and its clearance, wider or longer only where that reaches more apron, and
	// never past the taxiway behind it. One wholly on a mapped apron with no gap to close gets none. As
	// apron the pad is drawn, collides and flattens the ground. A pad of one size under every stand
	// left saw teeth round small aprons.
	TArray<FPavement> Pads;
	for (const FStand& S : A->Stands)
	{
		auto LonLatAt = [&](double Ahead, double Right)
		{
			double Lat, Lon;
			Geo::Offset(S.Lat, S.Lon, S.HeadingDeg, Ahead, Lat, Lon);
			Geo::Offset(Lat, Lon, S.HeadingDeg + 90.0, Right, Lat, Lon);
			return FVector2D(Lon, Lat);
		};
		auto OnMapped = [&](double Ahead, double Right, bool bTaxiways, bool bAprons)
		{
			const FVector2D X = LonLatAt(Ahead, Right);
			const double PerLon = 111320.0 * FMath::Cos(FMath::DegreesToRadians(S.Lat)), PerLat = 111320.0;
			for (const FPavement& P : A->Pavements)
			{
				if (P.Kind == FPavement::EKind::Building || P.LonLat.Num() < 2)
				{
					continue;
				}
				if (P.IsArea())
				{
					if (!bAprons)
					{
						continue;
					}
					bool bIn = false;
					for (int32 I = 0, J = P.LonLat.Num() - 1; I < P.LonLat.Num(); J = I++)
					{
						const FVector2D& U = P.LonLat[I];
						const FVector2D& V = P.LonLat[J];
						if ((U.Y > X.Y) != (V.Y > X.Y) && X.X < (V.X - U.X) * (X.Y - U.Y) / (V.Y - U.Y) + U.X)
						{
							bIn = !bIn;
						}
					}
					if (bIn)
					{
						return true;
					}
				}
				else if (bTaxiways)
				{
					for (int32 I = 0; I + 1 < P.LonLat.Num(); ++I)
					{
						const FVector2D U((P.LonLat[I].X - X.X) * PerLon, (P.LonLat[I].Y - X.Y) * PerLat), V((P.LonLat[I + 1].X - X.X) * PerLon, (P.LonLat[I + 1].Y - X.Y) * PerLat);
						const double T = FMath::Clamp(FVector2D::DotProduct(-U, V - U) / FMath::Max((V - U).SizeSquared(), 1e-6), 0.0, 1.0);
						if ((U + (V - U) * T).Size() < P.WidthM / 2)
						{
							return true;
						}
					}
				}
			}
			return false;
		};
		auto OnTaxiway = [&](double Ahead) { return OnMapped(Ahead, 0.0, true, false); };
		auto OnApron = [&](double Ahead, double Right) { return OnMapped(Ahead, Right, false, true); };
		const double Half = FMath::Min(FStand::CodeSpanM(S.Code) / 2 + 3.0, 35.0), Length = FMath::Min(FStand::CodeLengthM(S.Code) + 3.0, 80.0);
		bool bMapped = true;
		for (double Ahead = 5.0; Ahead > -Length - 5.0 && bMapped; Ahead -= 10.0)
		{
			bMapped = OnApron(Ahead, -Half) && OnApron(Ahead, 0.0) && OnApron(Ahead, Half);
		}
		// Back to the taxiway behind, if there is one within 115 m. Otherwise over any gap to an apron
		// 85 m back.
		double Back = 20.0;
		while (Back < 115.0 && !OnTaxiway(-Back))
		{
			Back += 2.0;
		}
		if (Back < 115.0)
		{
			Back += 2.0;
		}
		else if (OnApron(-85.0, 0.0))
		{
			Back = 85.0;
		}
		else
		{
			for (Back = Length; Back < 85.0 && !bMapped && !OnApron(-Back, 0.0); Back += 3.0)
			{
			}
		}
		// Out to 35 m on a side where there is apron again, which closes the gaps between stands.
		auto Side = [&](double Sign)
		{
			const int32 Hits = int32(OnApron(-8.0, 35.0 * Sign)) + int32(OnApron(-Back / 2, 35.0 * Sign)) + int32(OnApron(5.0 - Back, 35.0 * Sign));
			return (Hits >= 2 ? 35.0 : Half) * Sign;
		};
		const double Left = Side(-1.0), Right = Side(1.0);
		if (bMapped && Back <= Length + 2.0 && Left > -35.0 && Right < 35.0)
		{
			continue;
		}
		FPavement& Pad = Pads.AddDefaulted_GetRef();
		Pad.Kind = FPavement::EKind::Apron;
		Pad.LonLat = { LonLatAt(5.0, Left), LonLatAt(5.0, Right), LonLatAt(-Back, Right), LonLatAt(-Back, Left), LonLatAt(5.0, Left) };
	}
	UE_LOG(LogOpenTerrain, Log, TEXT("%s: %d of %d stands got a concrete pad"), *A->Icao, Pads.Num(), A->Stands.Num());
	A->Pavements.Append(MoveTemp(Pads));
}

void FOpenTerrainServer::FinishOsm(FAirport* A, TArray<FPavement>&& Pavements, TArray<FStand>&& Stands, bool bFailed)
{
	if (bFailed)
	{
		// No server answered: build without the map data for now (or with the vector tiles' stand-in,
		// if that came) and try again after 1, 2, 4 and then every 10 minutes. The game
		// mode rebuilds the airport when a retry succeeds.
		A->bOsmFailed = true;
		++A->OsmFailures;
		A->OsmRetryAt = FPlatformTime::Seconds() + FMath::Min(60.0 * FMath::Pow(2.0, A->OsmFailures - 1.0), 600.0);
		A->Osm = FAirport::EOsm::NotLoaded;
		UE_LOG(LogOpenTerrain, Warning, TEXT("%s: OpenStreetMap data didn't load (attempt %d); trying again in %.0f s"), *A->Icao, A->OsmFailures, A->OsmRetryAt - FPlatformTime::Seconds());
		TArray<TFunction<void()>> Callers;
		OsmWaiting.RemoveAndCopyValue(A, Callers);
		for (TFunction<void()>& F : Callers)
		{
			F();
		}
		return;
	}
	A->bOsmFailed = false;
	A->OsmFailures = 0;
	A->bVectorPavements = false;
	A->Pavements = MoveTemp(Pavements);
	A->Stands = MoveTemp(Stands);
	PaveStands(A);
	A->Osm = FAirport::EOsm::Loaded;
	int32 Ways = 0, Areas = 0, Buildings = 0;
	for (const FPavement& P : A->Pavements)
	{
		(P.Kind == FPavement::EKind::Building ? Buildings : P.IsArea() ? Areas : Ways)++;
	}
	UE_LOG(LogOpenTerrain, Log, TEXT("%s: %d taxiways, %d aprons, %d buildings and %d stands from OpenStreetMap"), *A->Icao, Ways, Areas, Buildings, A->Stands.Num());
	TArray<TFunction<void()>> Callbacks;
	OsmWaiting.RemoveAndCopyValue(A, Callbacks);
	for (TFunction<void()>& F : Callbacks)
	{
		F();
	}
}

void FOpenTerrainServer::PrepareAsync(FAirport& A, TFunction<void()> Done)
{
	TArray<FRunway*> Runways;
	for (FRunway& R : A.Runways)
	{
		Runways.Add(&R);
	}
	TWeakPtr<FOpenTerrainServer> Weak = AsShared();
	FAirport* Ap = &A;
	// The airport is built as soon as its runways' heights are known; its taxiways, aprons and
	// stands follow when OpenStreetMap answers (the game mode rebuilds it then), so a busy Overpass
	// no longer leaves an empty field for minutes.
	ResolveAsync(Runways, [Weak, Ap, Done = MoveTemp(Done)]() mutable
	{
		if (const TSharedPtr<FOpenTerrainServer> Self = Weak.Pin())
		{
			Self->RequestOsm(*Ap, [] {});
		}
		Done();
	});
}

void FOpenTerrainServer::PrepareBlocking(FAirport& A, double TimeoutS)
{
	for (FRunway& R : A.Runways)
	{
		ResolveBlocking(R);
	}
	TSharedRef<bool> bDone = MakeShared<bool>(false);
	RequestOsm(A, [bDone] { *bDone = true; });
	const double Begin = FPlatformTime::Seconds(), End = Begin + TimeoutS;
	// Once the vector tiles' stand-in has stands (12 s in without an Overpass answer), a gate start
	// waits only 30 s in all for the full data rather than the whole timeout.
	while (!*bDone && FPlatformTime::Seconds() < End && !(A.bVectorPavements && !A.Stands.IsEmpty() && FPlatformTime::Seconds() > Begin + 30.0))
	{
		FHttpModule::Get().GetHttpManager().Tick(0.01f);
		FTSTicker::GetCoreTicker().Tick(0.01f);
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		FPlatformProcess::Sleep(0.01f);
	}
	if (!*bDone)
	{
		if (A.bVectorPavements)
		{
			UE_LOG(LogOpenTerrain, Warning, TEXT("%s: starting on the vector tiles' stand-in; OpenStreetMap's data will replace it when Overpass answers"), *A.Icao);
		}
		else
		{
			UE_LOG(LogOpenTerrain, Warning, TEXT("%s's taxiways are still loading; they will appear on the next pass"), *A.Icao);
		}
	}
}

double FOpenTerrainServer::CoarseHeightNow(double Lat, double Lon)
{
	bool bAll = true;
	for (uint64 K : TerrariumKeys(9, Lat, Lon, Lat, Lon))
	{
		if (!Tiles.Contains(K))
		{
			bAll = false;
			if (!Waiting.Contains(K))
			{
				Request(K, [] {});
			}
		}
	}
	return (bAll ? FMath::Max(SampleMsl(Tiles, 9, Lat, Lon), 0.0) : 0.0) + FGeoid::Height(Lat, Lon);
}

double FOpenTerrainServer::GroundHeightNow(double Lat, double Lon)
{
	bool bAll = true;
	for (uint64 K : TerrariumKeys(12, Lat, Lon, Lat, Lon))
	{
		if (!Tiles.Contains(K))
		{
			bAll = false;
			if (!Waiting.Contains(K))
			{
				Request(K, [] {});
			}
		}
	}
	const double Msl = bAll ? FMath::Max(SampleMsl(Tiles, 12, Lat, Lon), 0.0) : 0.0;
	return Msl + FGeoid::Height(Lat, Lon);
}
