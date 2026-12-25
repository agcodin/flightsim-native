#include "OpenImageryServer.h"

#include "Async/Async.h"
#include "HAL/FileManager.h"
#include "HttpModule.h"
#include "HttpServerRequest.h"
#include "HttpServerResponse.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogOpenImagery, Log, All);

namespace
{
	constexpr int32 N = 256;            // pixels along a tile
	constexpr int32 UsgsMin = 9;        // below this the service shows a different, darker picture
	constexpr int32 SentinelMax = 14;
	constexpr int32 MaxActive[] = { 24, 16 };
	constexpr int32 MaxAttempts = 2;

	/** Boxes that hold the states and territories the USGS has pictures of: west, south, east, north. */
	constexpr double UsBoxes[][4] = {
		{ -125, 24.3, -66.8, 49.5 }, { -180, 51, -129.9, 71.6 }, { 172, 51, 180, 53.2 }, { -160.6, 18.8, -154.7, 22.4 },
		{ -67.4, 17.6, -64.5, 18.6 }, { 144.5, 13.1, 146.2, 20.6 }, { -171.2, -14.6, -169.3, -14 },
	};

	double LatAt(int32 Z, double Row)
	{
		return FMath::RadiansToDegrees(FMath::Atan(FMath::Sinh(UE_DOUBLE_PI * (1.0 - 2.0 * Row / double(1 << Z)))));
	}

	bool InUs(int32 Z, int32 X, int32 Y)
	{
		const double Width = 360.0 / double(1 << Z), West = X * Width - 180.0;
		const double North = LatAt(Z, Y), South = LatAt(Z, Y + 1);
		for (const auto& B : UsBoxes)
		{
			if (West + Width > B[0] && West < B[2] && North > B[1] && South < B[3])
			{
				return true;
			}
		}
		return false;
	}

	/** The USGS paints where it has no photo pure white. Clears such 16 x 16 squares. */
	void ClearBlanks(TArrayView64<FColor> P)
	{
		constexpr int32 B = 16;
		for (int32 By = 0; By < N; By += B)
		{
			for (int32 Bx = 0; Bx < N; Bx += B)
			{
				bool bBlank = true;
				for (int32 I = 0; I < B * B && bBlank; ++I)
				{
					const FColor C = P[(By + I / B) * N + Bx + I % B];
					bBlank = C.R >= 253 && C.G >= 253 && C.B >= 253;
				}
				for (int32 I = 0; I < B * B && bBlank; ++I)
				{
					P[(By + I / B) * N + Bx + I % B] = FColor(0, 0, 0, 0);
				}
			}
		}
	}

	/** The mosaic is darker and stronger in colour than the aerial photos, and its open sea is nearly black. */
	FLinearColor MatchPhotos(FLinearColor C)
	{
		const float Grey = 0.299f * C.R + 0.587f * C.G + 0.114f * C.B;
		auto Channel = [Grey](float V, float Floor) { return FMath::Clamp((Grey + (V - Grey) * 0.85f) * 1.18f, Floor, 1.0f); };
		return FLinearColor(Channel(C.R, 0.11f), Channel(C.G, 0.2f), Channel(C.B, 0.24f), C.A);
	}
}

struct FOpenImageryServer::FTile
{
	int32 Z = 0, X = 0, Y = 0;
	int32 Next = 0;                   // the source to try next
	TArray64<FColor> Pixels;          // filled from the front source to the back; alpha 0 where still empty
	bool bAny = false, bFull = false;
	TArray<uint8> AsSent;             // the source's own JPEG, when one covers the tile by itself
	FHttpResultCallback Done;

	/** Puts the part of a source's picture that covers this tile under what is there already. Off the game thread. */
	void Add(ESource Source, const TArray<uint8>& Bytes, int32 SourceZ)
	{
		FImage Image;
		if (!FImageUtils::DecompressImage(Bytes.GetData(), Bytes.Num(), Image))
		{
			return;
		}
		Image.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		TArrayView64<FColor> From = Image.AsBGRA8();
		if (Source == ESource::Usgs && Image.SizeX == N && Image.SizeY == N)
		{
			ClearBlanks(From);
			bool bWhole = !bAny;
			for (int64 I = 0; I < From.Num() && bWhole; ++I)
			{
				bWhole = From[I].A == 255;
			}
			if (bWhole && Z == SourceZ && Bytes.Num() > 2 && Bytes[0] == 0xFF && Bytes[1] == 0xD8)
			{
				AsSent = Bytes;
				bAny = bFull = true;
				return;
			}
		}
		// This tile's corner and size in the picture, in pixels.
		const int32 Up = Z - SourceZ;
		const double Size = double(Image.SizeX) / double(1 << Up);
		const double X0 = (X & ((1 << Up) - 1)) * Size, Y0 = (Y & ((1 << Up) - 1)) * Size;
		const double Step = Size / N;
		if (Pixels.IsEmpty())
		{
			Pixels.Init(FColor(0, 0, 0, 0), N * N);
		}
		bFull = true;
		for (int32 Py = 0; Py < N; ++Py)
		{
			for (int32 Px = 0; Px < N; ++Px)
			{
				FColor& To = Pixels[Py * N + Px];
				if (To.A == 255)
				{
					continue;
				}
				// Bilinear, for tiles past the source's own detail. At the same scale it reads the pixel itself.
				const double Sx = FMath::Clamp(X0 + (Px + 0.5) * Step - 0.5, 0.0, Image.SizeX - 1.0);
				const double Sy = FMath::Clamp(Y0 + (Py + 0.5) * Step - 0.5, 0.0, Image.SizeY - 1.0);
				const int32 Ix = int32(Sx), Iy = int32(Sy);
				const int32 Jx = FMath::Min(Ix + 1, Image.SizeX - 1), Jy = FMath::Min(Iy + 1, Image.SizeY - 1);
				auto At = [&From, &Image](int32 U, int32 V) { return From[int64(V) * Image.SizeX + U].ReinterpretAsLinear(); };
				if (At(Ix, Iy).A < 1 || At(Jx, Iy).A < 1 || At(Ix, Jy).A < 1 || At(Jx, Jy).A < 1)
				{
					bFull = false;
					continue;
				}
				FLinearColor C = FMath::BiLerp(At(Ix, Iy), At(Jx, Iy), At(Ix, Jy), At(Jx, Jy), float(Sx - Ix), float(Sy - Iy));
				if (Source == ESource::Sentinel)
				{
					C = MatchPhotos(C);
				}
				To = C.ToFColor(/*bSRGB=*/false);
				To.A = 255;
				bAny = true;
			}
		}
	}

	TArray<uint8> Encode()
	{
		if (!AsSent.IsEmpty())
		{
			return MoveTemp(AsSent);
		}
		for (FColor& C : Pixels)
		{
			C = C.A == 255 ? C : FColor(28, 50, 62);
		}
		TArray64<uint8> Out;
		FImageUtils::CompressImage(Out, TEXT("jpg"), FImageView(Pixels.GetData(), N, N, EGammaSpace::sRGB), 92);
		return TArray<uint8>(Out.GetData(), int32(Out.Num()));
	}
};

const TCHAR* FOpenImageryServer::Attribution()
{
	return TEXT("Imagery: USGS The National Map; EOxCloudless https://cloudless.eox.at by EOX IT Services GmbH (contains modified Copernicus Sentinel data 2016), CC BY 4.0");
}

bool FOpenImageryServer::Handle(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
{
	TArray<FString> Parts;
	Request.RelativePath.GetPath().ParseIntoArray(Parts, TEXT("/"));
	TSharedRef<FTile> Tile = MakeShared<FTile>();
	Tile->Z = Parts.Num() == 3 ? FCString::Atoi(*Parts[0]) : -1;
	Tile->X = Parts.Num() == 3 ? FCString::Atoi(*Parts[1]) : -1;
	Tile->Y = Parts.Num() == 3 ? FCString::Atoi(*Parts[2]) : -1;
	const int32 Across = Tile->Z >= 0 && Tile->Z <= MaxLevel ? 1 << Tile->Z : 0;
	// Past the detail there is, Cesium enlarges the tile above by itself.
	if (Tile->X < 0 || Tile->Y < 0 || Tile->X >= Across || Tile->Y >= Across
		|| (Tile->Z > SentinelMax && !InUs(Tile->Z, Tile->X, Tile->Y)))
	{
		OnComplete(FHttpServerResponse::Error(EHttpServerResponseCodes::NotFound));
		return true;
	}
	Tile->Done = OnComplete;
	Continue(Tile);
	return true;
}

void FOpenImageryServer::Continue(TSharedRef<FTile> Tile)
{
	const int32 Z = Tile->Z;
	if (Tile->Next == int32(ESource::Usgs) && (Z < UsgsMin || !InUs(Z, Tile->X, Tile->Y)))
	{
		++Tile->Next;
	}
	TWeakPtr<FOpenImageryServer> Weak = AsShared();
	if (Tile->Next == int32(ESource::Count))
	{
		if (!Tile->bAny)
		{
			Tile->Done(FHttpServerResponse::Error(EHttpServerResponseCodes::NotFound));
			return;
		}
		Async(EAsyncExecution::ThreadPool, [Tile]
		{
			TArray<uint8> Jpeg = Tile->Encode();
			AsyncTask(ENamedThreads::GameThread, [Tile, Jpeg = MoveTemp(Jpeg)]() mutable
			{
				Tile->Done(FHttpServerResponse::Create(MoveTemp(Jpeg), TEXT("image/jpeg")));
			});
		});
		return;
	}
	const ESource Source = ESource(Tile->Next++);
	const int32 SourceZ = FMath::Min(Z, Source == ESource::Usgs ? MaxLevel : SentinelMax);
	const int32 Up = Z - SourceZ;
	Get(Source, SourceZ, Tile->X >> Up, Tile->Y >> Up, [Weak, Tile, Source, SourceZ](FBytes Bytes)
	{
		if (!Bytes)
		{
			if (const TSharedPtr<FOpenImageryServer> Self = Weak.Pin())
			{
				Self->Continue(Tile);
			}
			return;
		}
		Async(EAsyncExecution::ThreadPool, [Weak, Tile, Source, SourceZ, Bytes]
		{
			Tile->Add(Source, *Bytes, SourceZ);
			TArray<uint8> Jpeg = Tile->bFull ? Tile->Encode() : TArray<uint8>();
			AsyncTask(ENamedThreads::GameThread, [Weak, Tile, Jpeg = MoveTemp(Jpeg)]() mutable
			{
				if (!Jpeg.IsEmpty())
				{
					Tile->Done(FHttpServerResponse::Create(MoveTemp(Jpeg), TEXT("image/jpeg")));
					return;
				}
				if (const TSharedPtr<FOpenImageryServer> Self = Weak.Pin())
				{
					Self->Continue(Tile);
				}
			});
		});
	});
}

void FOpenImageryServer::Get(ESource Source, int32 Z, int32 X, int32 Y, TFunction<void(FBytes)> Done)
{
	static const TCHAR* Names[] = { TEXT("usgs"), TEXT("s2_2016") };
	const FString File = FPaths::ProjectSavedDir() / FString::Printf(TEXT("ImageryCache/%s/%d/%d/%d.img"), Names[int32(Source)], Z, X, Y);
	if (TArray<TFunction<void(FBytes)>>* W = Waiting.Find(File))
	{
		W->Add(MoveTemp(Done));
		return;
	}
	Waiting.Add(File).Add(MoveTemp(Done));
	TWeakPtr<FOpenImageryServer> Weak = AsShared();
	if (IFileManager::Get().FileExists(*File))
	{
		Async(EAsyncExecution::ThreadPool, [Weak, Source, File]
		{
			TSharedRef<TArray<uint8>> Bytes = MakeShared<TArray<uint8>>();
			FFileHelper::LoadFileToArray(*Bytes, *File);
			AsyncTask(ENamedThreads::GameThread, [Weak, Source, File, Bytes]
			{
				if (const TSharedPtr<FOpenImageryServer> Self = Weak.Pin())
				{
					Self->Finish(Source, File, Bytes->IsEmpty() ? FBytes() : FBytes(Bytes));   // an empty file means the server has nothing there
				}
			});
		});
		return;
	}
	FString Url;
	if (Source == ESource::Usgs)
	{
		Url = FString::Printf(TEXT("https://basemap.nationalmap.gov/arcgis/rest/services/USGSImageryOnly/MapServer/tile/%d/%d/%d"), Z, Y, X);
	}
	else
	{
		Url = FString::Printf(TEXT("https://tiles.maps.eox.at/wmts/1.0.0/s2cloudless_3857/default/g/%d/%d/%d.jpg"), Z, Y, X);
	}
	Queue[int32(Source)].Add({ MoveTemp(Url), File });
	StartJobs(Source);
}

void FOpenImageryServer::StartJobs(ESource Source)
{
	const int32 S = int32(Source);
	while (Active[S] < MaxActive[S] && !Queue[S].IsEmpty())
	{
		FJob Job = Queue[S].Pop();   // the newest is likeliest to be where the camera is now
		++Active[S];
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Http = FHttpModule::Get().CreateRequest();
		Http->SetURL(Job.Url);
		Http->SetVerb(TEXT("GET"));
		Http->SetHeader(TEXT("User-Agent"), TEXT("FlightSim/0.1 (desktop flight simulator)"));
		Http->SetTimeout(30);
		TWeakPtr<FOpenImageryServer> Weak = AsShared();
		Http->OnProcessRequestComplete().BindLambda([Weak, Source, S, Job](FHttpRequestPtr, FHttpResponsePtr Resp, bool bOk) mutable
		{
			const TSharedPtr<FOpenImageryServer> Self = Weak.Pin();
			if (!Self)
			{
				return;
			}
			--Self->Active[S];
			const int32 Code = bOk && Resp ? Resp->GetResponseCode() : 0;
			const bool bPicture = Code == 200 && Resp->GetContentType().StartsWith(TEXT("image/"));
			if (bPicture || Code == 404)
			{
				TSharedRef<TArray<uint8>> Bytes = MakeShared<TArray<uint8>>();
				if (bPicture)
				{
					*Bytes = Resp->GetContent();
				}
				Async(EAsyncExecution::ThreadPool, [Bytes, File = Job.File] { FFileHelper::SaveArrayToFile(*Bytes, *File); });
				Self->Finish(Source, Job.File, bPicture ? FBytes(Bytes) : FBytes());
			}
			else if (++Job.Attempt < MaxAttempts)
			{
				Self->Queue[S].Insert(MoveTemp(Job), 0);
			}
			else
			{
				UE_LOG(LogOpenImagery, Warning, TEXT("No picture (%d) from %s; a coarser one stands in"), Code, *Job.Url);
				Self->Finish(Source, Job.File, FBytes());
			}
			Self->StartJobs(Source);
		});
		Http->ProcessRequest();
	}
}

void FOpenImageryServer::Finish(ESource Source, const FString& File, FBytes Bytes)
{
	TArray<TFunction<void(FBytes)>> Callers;
	Waiting.RemoveAndCopyValue(File, Callers);
	for (TFunction<void(FBytes)>& Done : Callers)
	{
		Done(Bytes);
	}
}
