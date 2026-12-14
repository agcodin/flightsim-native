#include "VectorTiles.h"
#include "Async/Async.h"
#include "HAL/FileManager.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Dom/JsonObject.h"
#include "Misc/Compression.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	constexpr int32 Zoom = 14;
	const TCHAR* const TileIndexUrl = TEXT("https://tiles.openfreemap.org/planet");
	const TCHAR* const UserAgent = TEXT("FlightSim/0.1 (desktop flight simulator)");

	/** The tile URL template from the index (its path names the current build of the planet). */
	FString Template;
	bool bIndexAsked = false;
	TArray<TFunction<void()>> WaitingForIndex;

	/** A protobuf reader for the few wire types a vector tile uses. */
	struct FReader
	{
		const uint8* P;
		const uint8* End;
		bool More() const { return P < End; }
		uint64 Varint()
		{
			uint64 R = 0;
			for (int32 Shift = 0; P < End && Shift < 64; Shift += 7)
			{
				const uint8 C = *P++;
				R |= uint64(C & 0x7f) << Shift;
				if (C < 0x80)
				{
					break;
				}
			}
			return R;
		}
		/** Next field's number and wire type; false at the end. */
		bool Next(uint32& Field, uint32& Type)
		{
			if (!More())
			{
				return false;
			}
			const uint64 Key = Varint();
			Field = uint32(Key >> 3);
			Type = uint32(Key & 7);
			return true;
		}
		FReader Bytes()
		{
			const uint64 N = Varint();
			const uint8* S = P;
			P = FMath::Min(P + N, End);
			return { S, P };
		}
		void Skip(uint32 Type)
		{
			if (Type == 0) { Varint(); }
			else if (Type == 1) { P = FMath::Min(P + 8, End); }
			else if (Type == 2) { Bytes(); }
			else if (Type == 5) { P = FMath::Min(P + 4, End); }
			else { P = End; }
		}
	};

	struct FValue
	{
		FString Str;
		double Num = 0;
		bool bNum = false;
	};

	FValue ReadValue(FReader R)
	{
		FValue V;
		uint32 F, T;
		while (R.Next(F, T))
		{
			if (F == 1 && T == 2)
			{
				const FReader S = R.Bytes();
				const FUTF8ToTCHAR Conv(reinterpret_cast<const ANSICHAR*>(S.P), int32(S.End - S.P));
				V.Str = FString(Conv.Length(), Conv.Get());
			}
			else if (F == 2 && T == 5) { float X; FMemory::Memcpy(&X, R.P, 4); R.P += 4; V.Num = X; V.bNum = true; }
			else if (F == 3 && T == 1) { double X; FMemory::Memcpy(&X, R.P, 8); R.P += 8; V.Num = X; V.bNum = true; }
			else if ((F == 4 || F == 5) && T == 0) { V.Num = double(R.Varint()); V.bNum = true; }
			else if (F == 6 && T == 0) { const uint64 Z = R.Varint(); V.Num = double(int64(Z >> 1) ^ -int64(Z & 1)); V.bNum = true; }
			else { R.Skip(T); }
		}
		return V;
	}

	FString CachePath(int32 Z, int32 X, int32 Y)
	{
		return FPaths::ProjectSavedDir() / TEXT("VectorCache") / FString::Printf(TEXT("%d_%d_%d.pbf"), Z, X, Y);
	}

	void WithIndex(TFunction<void()> Then)
	{
		if (!Template.IsEmpty())
		{
			Then();
			return;
		}
		WaitingForIndex.Add(MoveTemp(Then));
		if (bIndexAsked)
		{
			return;
		}
		bIndexAsked = true;
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Http = FHttpModule::Get().CreateRequest();
		Http->SetURL(TileIndexUrl);
		Http->SetHeader(TEXT("User-Agent"), UserAgent);
		Http->SetTimeout(20);
		Http->OnProcessRequestComplete().BindLambda([](FHttpRequestPtr, FHttpResponsePtr Resp, bool bOk)
		{
			TSharedPtr<FJsonObject> Root;
			const TArray<TSharedPtr<FJsonValue>>* Tiles;
			if (bOk && Resp && Resp->GetResponseCode() == 200
				&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Resp->GetContentAsString()), Root) && Root
				&& Root->TryGetArrayField(TEXT("tiles"), Tiles) && !Tiles->IsEmpty())
			{
				Template = (*Tiles)[0]->AsString();
				UE_LOG(LogTemp, Log, TEXT("CITY vector tiles from %s"), *Template);
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("CITY no vector tile index from OpenFreeMap (%d)"), Resp ? Resp->GetResponseCode() : 0);
				bIndexAsked = false;   // ask again next time
			}
			TArray<TFunction<void()>> Calls = MoveTemp(WaitingForIndex);
			for (TFunction<void()>& C : Calls)
			{
				C();
			}
		});
		Http->ProcessRequest();
	}

	/** One tile's bytes, from the cache or the CDN; empty on failure. Done on the game thread. */
	void GetTile(int32 Z, int32 X, int32 Y, TFunction<void(TArray<uint8>&&)> Done)
	{
		const FString File = CachePath(Z, X, Y);
		if (IFileManager::Get().FileExists(*File))
		{
			Async(EAsyncExecution::ThreadPool, [File, Done = MoveTemp(Done)]() mutable
			{
				TArray<uint8> Bytes;
				FFileHelper::LoadFileToArray(Bytes, *File);
				AsyncTask(ENamedThreads::GameThread, [Bytes = MoveTemp(Bytes), Done = MoveTemp(Done)]() mutable { Done(MoveTemp(Bytes)); });
			});
			return;
		}
		WithIndex([Z, X, Y, File, Done = MoveTemp(Done)]() mutable
		{
			if (Template.IsEmpty())
			{
				Done(TArray<uint8>());
				return;
			}
			const FString Url = Template.Replace(TEXT("{z}"), *FString::FromInt(Z)).Replace(TEXT("{x}"), *FString::FromInt(X)).Replace(TEXT("{y}"), *FString::FromInt(Y));
			TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Http = FHttpModule::Get().CreateRequest();
			Http->SetURL(Url);
			Http->SetHeader(TEXT("User-Agent"), UserAgent);
			Http->SetTimeout(30);
			Http->OnProcessRequestComplete().BindLambda([File, Done = MoveTemp(Done)](FHttpRequestPtr, FHttpResponsePtr Resp, bool bOk) mutable
			{
				TArray<uint8> Bytes;
				if (bOk && Resp && Resp->GetResponseCode() == 200)
				{
					Bytes = Resp->GetContent();
					// A tile with no data at all (open sea) is an empty 200; keep that too.
					FFileHelper::SaveArrayToFile(Bytes, *File);
					if (Bytes.IsEmpty())
					{
						Bytes.Add(0);   // marks success with nothing in it
					}
				}
				Done(MoveTemp(Bytes));
			});
			Http->ProcessRequest();
		});
	}
}

void VectorTiles::Decode(const TArray<uint8>& Raw, int32 Z, int32 X, int32 Y, FVectorCity& Out)
{
	TArray<uint8> Plain;
	const TArray<uint8>* Data = &Raw;
	if (Raw.Num() > 2 && Raw[0] == 0x1f && Raw[1] == 0x8b)
	{
		// Gzip: the uncompressed size is in the last four bytes.
		const uint32 Size = uint32(Raw[Raw.Num() - 4]) | uint32(Raw[Raw.Num() - 3]) << 8 | uint32(Raw[Raw.Num() - 2]) << 16 | uint32(Raw[Raw.Num() - 1]) << 24;
		Plain.SetNumUninitialized(int32(FMath::Min<uint32>(Size, 64u << 20)));
		if (!FCompression::UncompressMemory(NAME_Gzip, Plain.GetData(), Plain.Num(), Raw.GetData(), Raw.Num()))
		{
			return;
		}
		Data = &Plain;
	}
	const double N = double(1 << Z);
	FReader Tile{ Data->GetData(), Data->GetData() + Data->Num() };
	uint32 F, T;
	while (Tile.Next(F, T))
	{
		if (F != 3 || T != 2)
		{
			Tile.Skip(T);
			continue;
		}
		// A layer: its name, features, keys, values and extent.
		FReader Layer = Tile.Bytes();
		FString Name;
		TArray<FString> Keys;
		TArray<FValue> Values;
		TArray<FReader> Features;
		double Extent = 4096;
		uint32 LF, LT;
		while (Layer.Next(LF, LT))
		{
			if (LF == 1 && LT == 2) { const FReader S = Layer.Bytes(); Name = FString(int32(S.End - S.P), reinterpret_cast<const ANSICHAR*>(S.P)); }
			else if (LF == 2 && LT == 2) { Features.Add(Layer.Bytes()); }
			else if (LF == 3 && LT == 2) { const FReader S = Layer.Bytes(); Keys.Add(FString(int32(S.End - S.P), reinterpret_cast<const ANSICHAR*>(S.P))); }
			else if (LF == 4 && LT == 2) { Values.Add(ReadValue(Layer.Bytes())); }
			else if (LF == 5 && LT == 0) { Extent = double(Layer.Varint()); }
			else { Layer.Skip(LT); }
		}
		// Woods and city parks both come from landcover (wood, and grass of subclass park or garden).
		// The park layer is left alone: it holds nature reserves, protected areas and marine parks,
		// which cover salt ponds, marsh and sea that should carry no trees.
		const bool bBuilding = Name == TEXT("building"), bLandcover = Name == TEXT("landcover");
		if (!bBuilding && !bLandcover)
		{
			continue;
		}
		for (FReader Feat : Features)
		{
			TArray<uint32> Tags, Geometry;
			uint32 GeomType = 0;
			uint32 FF, FT;
			while (Feat.Next(FF, FT))
			{
				if ((FF == 2 || FF == 4) && FT == 2)
				{
					FReader Packed = Feat.Bytes();
					while (Packed.More())
					{
						(FF == 2 ? Tags : Geometry).Add(uint32(Packed.Varint()));
					}
				}
				else if (FF == 3 && FT == 0) { GeomType = uint32(Feat.Varint()); }
				else { Feat.Skip(FT); }
			}
			if (GeomType != 3)   // polygons only
			{
				continue;
			}
			double Height = 0, MinHeight = 0;
			FString Class, Subclass;
			bool bHide = false;
			for (int32 K = 0; K + 1 < Tags.Num(); K += 2)
			{
				if (!Keys.IsValidIndex(Tags[K]) || !Values.IsValidIndex(Tags[K + 1]))
				{
					continue;
				}
				const FString& Key = Keys[Tags[K]];
				const FValue& V = Values[Tags[K + 1]];
				if (Key == TEXT("render_height")) { Height = V.Num; }
				else if (Key == TEXT("render_min_height")) { MinHeight = V.Num; }
				else if (Key == TEXT("class")) { Class = V.Str; }
				else if (Key == TEXT("subclass")) { Subclass = V.Str; }
				else if (Key == TEXT("hide_3d")) { bHide = V.Num != 0 || V.Str == TEXT("true"); }
			}
			const bool bPark = bLandcover && (Subclass == TEXT("park") || Subclass == TEXT("garden"));
			if (bLandcover && !bPark && Class != TEXT("wood") && Class != TEXT("forest"))
			{
				continue;
			}
			if (bBuilding && bHide)
			{
				continue;   // a building part drawn by another feature (OpenMapTiles' 3D parts)
			}
			// Rings from the command stream: MoveTo, LineTo, ClosePath with zigzag deltas.
			TArray<TArray<FVector2D>> Rings;
			TArray<double> Areas;
			int64 Cx = 0, Cy = 0;
			TArray<FVector2D> Ring;
			for (int32 I = 0; I < Geometry.Num();)
			{
				const uint32 Cmd = Geometry[I] & 7, Count = Geometry[I] >> 3;
				++I;
				if (Cmd == 7)
				{
					if (Ring.Num() >= 3)
					{
						double A = 0;
						for (int32 K = 0; K < Ring.Num(); ++K)
						{
							const FVector2D& P0 = Ring[K];
							const FVector2D& P1 = Ring[(K + 1) % Ring.Num()];
							A += P0.X * P1.Y - P1.X * P0.Y;
						}
						Rings.Add(Ring);
						Areas.Add(A);
					}
					Ring.Reset();
					continue;
				}
				for (uint32 C = 0; C < Count && I + 1 < Geometry.Num(); ++C)
				{
					const uint32 Dx = Geometry[I], Dy = Geometry[I + 1];
					I += 2;
					Cx += int64(Dx >> 1) ^ -int64(Dx & 1);
					Cy += int64(Dy >> 1) ^ -int64(Dy & 1);
					if (Cmd == 1)
					{
						Ring.Reset();
					}
					Ring.Add(FVector2D(double(Cx), double(Cy)));
				}
			}
			for (int32 R = 0; R < Rings.Num(); ++R)
			{
				// Outer rings have a positive area in tile coordinates (y down); holes negative.
				if (Areas[R] <= 0)
				{
					continue;
				}
				TArray<FVector2D> LonLat;
				LonLat.Reserve(Rings[R].Num() + 1);
				for (const FVector2D& P : Rings[R])
				{
					const double Px = (X + P.X / Extent) / N, Py = (Y + P.Y / Extent) / N;
					const double Lon = Px * 360.0 - 180.0;
					const double Lat = FMath::RadiansToDegrees(FMath::Atan(FMath::Sinh(UE_DOUBLE_PI * (1.0 - 2.0 * Py))));
					LonLat.Add(FVector2D(Lon, Lat));
				}
				const FVector2D First = LonLat[0];
				LonLat.Add(First);
				if (bBuilding)
				{
					FPavement B;
					B.Kind = FPavement::EKind::Building;
					// OpenMapTiles fills in 5 m where OpenStreetMap gives no height; 0 lets the city
					// scenery pick its own spread of heights for those instead.
					B.HeightM = Height > 5.01 ? Height : 0.0;
					B.MinHeightM = MinHeight;
					B.LonLat = MoveTemp(LonLat);
					Out.Buildings.Add(MoveTemp(B));
				}
				else
				{
					(bPark ? Out.Parks : Out.Woods).Add(MoveTemp(LonLat));
				}
			}
		}
	}
}

void VectorTiles::Request(double South, double West, double North, double East, TFunction<void(TSharedRef<FVectorCity>)> Done)
{
	const double N = double(1 << Zoom);
	auto TileX = [&](double Lon) { return FMath::Clamp(int32(FMath::FloorToDouble((Lon + 180.0) / 360.0 * N)), 0, int32(N) - 1); };
	auto TileY = [&](double Lat)
	{
		const double R = FMath::DegreesToRadians(Lat);
		return FMath::Clamp(int32(FMath::FloorToDouble((1.0 - FMath::Loge(FMath::Tan(R) + 1.0 / FMath::Cos(R)) / UE_DOUBLE_PI) / 2.0 * N)), 0, int32(N) - 1);
	};
	const int32 X0 = TileX(West), X1 = TileX(East), Y0 = TileY(North), Y1 = TileY(South);
	TSharedRef<FVectorCity> Result = MakeShared<FVectorCity>();
	Result->bOk = true;
	TSharedRef<int32> Left = MakeShared<int32>((X1 - X0 + 1) * (Y1 - Y0 + 1));
	TSharedRef<TFunction<void(TSharedRef<FVectorCity>)>> Finish = MakeShared<TFunction<void(TSharedRef<FVectorCity>)>>(MoveTemp(Done));
	for (int32 X = X0; X <= X1; ++X)
	{
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			GetTile(Zoom, X, Y, [X, Y, Result, Left, Finish](TArray<uint8>&& Bytes)
			{
				if (Bytes.IsEmpty())
				{
					Result->bOk = false;
				}
				// Decode off the game thread; the last tile in hands the lot back.
				Async(EAsyncExecution::ThreadPool, [X, Y, Result, Left, Finish, Bytes = MoveTemp(Bytes)]
				{
					FVectorCity Part;
					if (Bytes.Num() > 1)
					{
						Decode(Bytes, Zoom, X, Y, Part);
					}
					AsyncTask(ENamedThreads::GameThread, [Result, Left, Finish, Part = MoveTemp(Part)]() mutable
					{
						Result->Buildings.Append(MoveTemp(Part.Buildings));
						Result->Woods.Append(MoveTemp(Part.Woods));
						Result->Parks.Append(MoveTemp(Part.Parks));
						if (--*Left == 0)
						{
							(*Finish)(Result);
						}
					});
				});
			});
		}
	}
}
