#include "Metar.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HttpManager.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogMetar, Log, All);

namespace
{
	bool AllDigits(const FString& S, int32 From, int32 Count)
	{
		if (S.Len() < From + Count)
		{
			return false;
		}
		for (int32 I = From; I < From + Count; ++I)
		{
			if (!FChar::IsDigit(S[I]))
			{
				return false;
			}
		}
		return true;
	}

	/** A temperature group's half: "12" or "M03". */
	double Temp(const FString& S)
	{
		return S.StartsWith(TEXT("M")) ? -FCString::Atod(*S.Mid(1)) : FCString::Atod(*S);
	}

	/** "1/2" or "3" as a number of miles; -1 if it isn't one. */
	double Miles(const FString& S)
	{
		FString A, B;
		if (S.Split(TEXT("/"), &A, &B))
		{
			const double D = FCString::Atod(*B);
			return D > 0 && A.IsNumeric() && B.IsNumeric() ? FCString::Atod(*A) / D : -1;
		}
		return S.IsNumeric() ? FCString::Atod(*S) : -1;
	}

	const TCHAR* WeatherCodes[] = { TEXT("DZ"), TEXT("RA"), TEXT("SN"), TEXT("SG"), TEXT("PL"), TEXT("GR"), TEXT("GS"), TEXT("UP"), TEXT("TS"),
		TEXT("BR"), TEXT("FG"), TEXT("FU"), TEXT("HZ"), TEXT("SH"), TEXT("FZ"), TEXT("VA"), TEXT("DU"), TEXT("SA"), TEXT("SQ"), TEXT("FC") };

	bool IsWeather(FString G)
	{
		if (G.StartsWith(TEXT("+")) || G.StartsWith(TEXT("-")))
		{
			G = G.Mid(1);
		}
		if (G.StartsWith(TEXT("VC")))
		{
			G = G.Mid(2);
		}
		if (G.IsEmpty() || G.Len() % 2)
		{
			return false;
		}
		for (int32 I = 0; I < G.Len(); I += 2)
		{
			bool bKnown = false;
			for (const TCHAR* C : WeatherCodes)
			{
				bKnown |= G.Mid(I, 2) == C;
			}
			if (!bKnown)
			{
				return false;
			}
		}
		return true;
	}

	/** Set the first time weather is added, so later flights still see what the player typed. */
	FString OriginalCommandLine;

	FString CachePath(const FString& Icao)
	{
		return FPaths::ProjectSavedDir() / TEXT("MetarCache") / (Icao + TEXT(".txt"));
	}
}

FMetar FMetar::Parse(const FString& Line)
{
	FMetar M;
	M.Raw = Line.TrimStartAndEnd();
	TArray<FString> G;
	M.Raw.ParseIntoArrayWS(G);
	int32 I = 0;
	if (I < G.Num() && (G[I] == TEXT("METAR") || G[I] == TEXT("SPECI")))
	{
		++I;
	}
	if (I < G.Num() && G[I].Len() == 4)
	{
		M.Station = G[I++];
	}
	double PendingMiles = -1;   // the whole part of "1 1/2SM"
	for (; I < G.Num(); ++I)
	{
		const FString& S = G[I];
		if (S == TEXT("RMK"))
		{
			break;   // remarks hold nothing the sim uses, and their numbers look like other groups
		}
		if (S.EndsWith(TEXT("Z")) && S.Len() == 7 && AllDigits(S, 0, 6))
		{
			continue;   // the time
		}
		// Wind: dddff(Gff)KT, VRBffKT, or 00000KT; MPS is converted.
		if ((S.EndsWith(TEXT("KT")) || S.EndsWith(TEXT("MPS"))) && S.Len() >= 7)
		{
			const double Unit = S.EndsWith(TEXT("MPS")) ? 1.94384 : 1.0;
			const FString Body = S.LeftChop(S.EndsWith(TEXT("MPS")) ? 3 : 2);
			FString Main = Body, Gust;
			Body.Split(TEXT("G"), &Main, &Gust);
			if (Main.Len() >= 5 && (Main.StartsWith(TEXT("VRB")) || AllDigits(Main, 0, 3)) && AllDigits(Main, 3, Main.Len() - 3))
			{
				M.bVariable = Main.StartsWith(TEXT("VRB"));
				M.WindFrom = M.bVariable ? 0 : FCString::Atod(*Main.Left(3));
				M.WindKt = FCString::Atod(*Main.Mid(3)) * Unit;
				M.GustKt = Gust.IsNumeric() ? FCString::Atod(*Gust) * Unit : 0;
				M.bValid = true;
			}
			continue;
		}
		if (S.Len() == 7 && S[3] == 'V' && AllDigits(S, 0, 3) && AllDigits(S, 4, 3))
		{
			continue;   // variable direction range
		}
		if (S == TEXT("CAVOK"))
		{
			M.VisibilityM = 10000;
			continue;
		}
		// Visibility in statute miles: 10SM, 1/2SM, M1/4SM, or "1 1/2SM" over two groups.
		if (S.EndsWith(TEXT("SM")))
		{
			FString V = S.LeftChop(2);
			V.RemoveFromStart(TEXT("M"));
			V.RemoveFromStart(TEXT("P"));
			const double Mi = Miles(V);
			if (Mi >= 0)
			{
				M.VisibilityM = (Mi + FMath::Max(PendingMiles, 0.0)) * 1609.34;
			}
			PendingMiles = -1;
			continue;
		}
		if (S.Len() == 1 && FChar::IsDigit(S[0]) && I + 1 < G.Num() && G[I + 1].EndsWith(TEXT("SM")) && G[I + 1].Contains(TEXT("/")))
		{
			PendingMiles = FCString::Atod(*S);
			continue;
		}
		// Visibility in metres: four digits, 9999 meaning 10 km or more, maybe with a direction (4000NE).
		if (S.Len() >= 4 && AllDigits(S, 0, 4) && (S.Len() == 4 || S.Len() <= 6) && !S.Contains(TEXT("/")))
		{
			if (S.Len() == 4 || !FChar::IsDigit(S[4]))
			{
				const double V = FCString::Atod(*S.Left(4));
				M.VisibilityM = V >= 9999 ? 10000 : V;
				continue;
			}
		}
		// Clouds: FEW, SCT, BKN, OVC with three digits of hundreds of feet; VV for an obscured sky.
		if (S.Len() >= 6 && AllDigits(S, 3, 3) && (S.StartsWith(TEXT("FEW")) || S.StartsWith(TEXT("SCT")) || S.StartsWith(TEXT("BKN")) || S.StartsWith(TEXT("OVC"))))
		{
			M.Layers.Add({ S.Left(3), FCString::Atoi(*S.Mid(3, 3)) * 100 });
			continue;
		}
		if (S.Len() >= 5 && S.StartsWith(TEXT("VV")) && AllDigits(S, 2, 3))
		{
			M.Layers.Add({ TEXT("OVC"), FCString::Atoi(*S.Mid(2, 3)) * 100 });
			continue;
		}
		// Temperature and dew point: 12/08, M02/M05, 15/ (no dew point).
		if (S.Contains(TEXT("/")) && !S.StartsWith(TEXT("R")))
		{
			FString A, B;
			S.Split(TEXT("/"), &A, &B);
			const FString An = A.Replace(TEXT("M"), TEXT("")), Bn = B.Replace(TEXT("M"), TEXT(""));
			if (An.Len() == 2 && An.IsNumeric() && (Bn.IsEmpty() || (Bn.Len() == 2 && Bn.IsNumeric())))
			{
				M.TempC = Temp(A);
				if (!Bn.IsEmpty())
				{
					M.DewC = Temp(B);
				}
				continue;
			}
		}
		// Altimeter: A2992 (inches) or Q1013 (hectopascals).
		if (S.Len() == 5 && S[0] == 'A' && AllDigits(S, 1, 4))
		{
			M.AltimeterInHg = FCString::Atod(*S.Mid(1)) / 100.0;
			continue;
		}
		if (S.Len() == 5 && S[0] == 'Q' && AllDigits(S, 1, 4))
		{
			M.AltimeterInHg = FCString::Atod(*S.Mid(1)) / 33.8639;
			continue;
		}
		if (IsWeather(S))
		{
			M.Weather.Add(S);
		}
	}
	M.bValid &= !M.Station.IsEmpty();
	return M;
}

FString FMetar::CloudsFlag() const
{
	const FMetarLayer* Pick = nullptr;
	for (const FMetarLayer& L : Layers)
	{
		if ((L.Cover == TEXT("BKN") || L.Cover == TEXT("OVC")) && (!Pick || L.BaseFt < Pick->BaseFt))
		{
			Pick = &L;
		}
	}
	if (!Pick && Layers.Num())
	{
		Pick = &Layers[0];
	}
	return Pick ? FString::Printf(TEXT("%s%03d"), *Pick->Cover, FMath::Clamp(Pick->BaseFt / 100, 1, 999)) : FString();
}

bool FMetar::HasPrecipitation() const
{
	for (const FString& W : Weather)
	{
		if (W.Contains(TEXT("RA")) || W.Contains(TEXT("DZ")) || W.Contains(TEXT("SN")) || W.Contains(TEXT("TS")) || W.Contains(TEXT("PL")) || W.Contains(TEXT("GR")))
		{
			return true;
		}
	}
	return false;
}

FMetar LiveWeather::Fetch(const FString& Icao)
{
	const FString Path = CachePath(Icao);
	FString Cached;
	const FDateTime Stamp = IFileManager::Get().GetTimeStamp(*Path);
	const double AgeMin = Stamp == FDateTime::MinValue() ? 1e9 : (FDateTime::UtcNow() - Stamp).GetTotalMinutes();
	if (AgeMin < 30 && FFileHelper::LoadFileToString(Cached, *Path))
	{
		UE_LOG(LogMetar, Log, TEXT("METAR for %s from the cache (%.0f min old)"), *Icao, AgeMin);
		return FMetar::Parse(Cached);
	}

	// The ADDS data API: plain text, newest report first, no key needed.
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Req = FHttpModule::Get().CreateRequest();
	Req->SetURL(FString::Printf(TEXT("https://aviationweather.gov/api/data/metar?ids=%s&format=raw&hours=3"), *Icao));
	Req->SetVerb(TEXT("GET"));
	Req->SetHeader(TEXT("User-Agent"), TEXT("FlightSim/0.1 (desktop flight simulator)"));
	Req->SetTimeout(6.0f);
	Req->ProcessRequest();
	// The world can't be built until the weather is known, so wait here, ticking the HTTP manager
	// ourselves since the engine loop isn't running it while we block.
	const double Start = FPlatformTime::Seconds();
	while (!EHttpRequestStatus::IsFinished(Req->GetStatus()) && FPlatformTime::Seconds() - Start < 7.0)
	{
		FHttpModule::Get().GetHttpManager().Tick(0.02f);
		FPlatformProcess::Sleep(0.02f);
	}
	const FHttpResponsePtr Resp = Req->GetResponse();
	FString Line;
	if (Req->GetStatus() == EHttpRequestStatus::Succeeded && Resp && Resp->GetResponseCode() == 200)
	{
		TArray<FString> Lines;
		Resp->GetContentAsString().ParseIntoArrayLines(Lines);
		Line = Lines.Num() ? Lines[0] : FString();
	}
	else
	{
		Req->CancelRequest();
	}
	FMetar M = FMetar::Parse(Line);
	if (M.bValid)
	{
		FFileHelper::SaveStringToFile(M.Raw, *Path);
		UE_LOG(LogMetar, Log, TEXT("METAR for %s: %s"), *Icao, *M.Raw);
		return M;
	}
	if (AgeMin < 6 * 60 && FFileHelper::LoadFileToString(Cached, *Path))
	{
		UE_LOG(LogMetar, Warning, TEXT("No METAR for %s just now; using the one from %.0f min ago"), *Icao, AgeMin);
		return FMetar::Parse(Cached);
	}
	UE_LOG(LogMetar, Warning, TEXT("No METAR for %s (%s); flying in the default weather"), *Icao,
		Resp ? *FString::Printf(TEXT("HTTP %d"), Resp->GetResponseCode()) : TEXT("no answer"));
	return FMetar();
}

void LiveWeather::ApplyToCommandLine(const FString& Icao)
{
	if (!FParse::Param(FCommandLine::Get(), TEXT("LiveWeather")))
	{
		return;
	}
	const FMetar M = Fetch(Icao);
	if (!M.bValid)
	{
		return;
	}
	FString Added;
	auto Add = [&](const TCHAR* Flag, const FString& Value)
	{
		if (!Value.IsEmpty() && !FCString::Stristr(FCommandLine::Get(), *FString::Printf(TEXT("-%s="), Flag)))
		{
			Added += FString::Printf(TEXT(" -%s=%s"), Flag, *Value);
		}
	};
	if (M.WindKt >= 1)
	{
		// A variable wind has no direction; 0 lets the sim treat it as coming from the north, which
		// a few knots barely notice.
		Add(TEXT("Wind"), FString::Printf(TEXT("%03.0f/%.0f"), M.WindFrom, M.WindKt));
	}
	if (M.GustKt > M.WindKt)
	{
		Add(TEXT("Gust"), FString::Printf(TEXT("%.0f"), M.GustKt - M.WindKt));
	}
	Add(TEXT("Clouds"), M.CloudsFlag());
	// Anything under 10 statute miles, except 9999 and CAVOK (stored as 10 km), which mean 10 km or more.
	if (M.VisibilityM < 16000 && M.VisibilityM != 10000)
	{
		Add(TEXT("Visibility"), FString::Printf(TEXT("%.0f"), FMath::Max(M.VisibilityM, 50.0)));
	}
	if (M.AltimeterInHg.IsSet())
	{
		Add(TEXT("Altimeter"), FString::Printf(TEXT("%.2f"), M.AltimeterInHg.GetValue()));
	}
	if (M.TempC.IsSet())
	{
		Add(TEXT("Temperature"), FString::Printf(TEXT("%.0f"), M.TempC.GetValue()));
	}
	if (M.HasPrecipitation())
	{
		Add(TEXT("Precip"), FString::Join(M.Weather, TEXT(",")));
	}
	// Shallow, patchy or partial fog, or mist, lies low over the ground and water: a layer about
	// 30 m deep for MIFG, BCFG and PRFG and 80 m of thinner mist for BR.
	const FString Wx = FString::Join(M.Weather, TEXT(","));
	if (Wx.Contains(TEXT("MIFG")) || Wx.Contains(TEXT("BCFG")) || Wx.Contains(TEXT("PRFG")))
	{
		Add(TEXT("GroundFog"), TEXT("30"));
	}
	else if (Wx.Contains(TEXT("BR")))
	{
		Add(TEXT("GroundFog"), TEXT("80"));
	}
	if (OriginalCommandLine.IsEmpty())
	{
		OriginalCommandLine = FCommandLine::Get();
	}
	FCommandLine::Append(*Added);
	UE_LOG(LogMetar, Log, TEXT("Live weather for %s:%s"), *Icao, Added.IsEmpty() ? TEXT(" nothing to add") : *Added);
}

FString LiveWeather::UserCommandLine()
{
	return OriginalCommandLine.IsEmpty() ? FString(FCommandLine::Get()) : OriginalCommandLine;
}

void LiveWeather::SelfTest()
{
	const TCHAR* Samples[] = {
		TEXT("KSFO 102356Z 29012G22KT 10SM FEW008 SCT200 14/09 A3012 RMK AO2 SLP199 T01390089"),
		TEXT("METAR KJFK 110051Z VRB03KT 1 1/2SM -RA BR BKN004 OVC010 08/07 A2987 RMK AO2"),
		TEXT("EGLL 110050Z AUTO 24008KT 9999 NCD 09/06 Q1021"),
		TEXT("LFPG 110030Z 18005MPS 0800 R27L/1000U FG VV002 03/03 Q1008 NOSIG"),
		TEXT("KDEN 110053Z 00000KT M1/4SM +SN FZFG VV001 M08/M09 A3001"),
		TEXT("LSZH 110050Z VRB02KT CAVOK M01/M04 Q1030 NOSIG"),
		TEXT("KORD 110051Z 21015G28KT 3SM TSRA BKN025CB OVC060 22/19 A2968"),
	};
	for (const TCHAR* S : Samples)
	{
		const FMetar M = FMetar::Parse(S);
		UE_LOG(LogMetar, Display, TEXT("METARTEST %s valid=%d wind %03.0f/%.0f g%.0f vrb=%d vis %.0f m clouds %s (%d layers) wx %s precip=%d temp %s alt %s"),
			*M.Station, M.bValid, M.WindFrom, M.WindKt, M.GustKt, M.bVariable, M.VisibilityM, *M.CloudsFlag(), M.Layers.Num(),
			*FString::Join(M.Weather, TEXT(",")), M.HasPrecipitation(),
			M.TempC.IsSet() ? *FString::Printf(TEXT("%.0f"), M.TempC.GetValue()) : TEXT("-"),
			M.AltimeterInHg.IsSet() ? *FString::Printf(TEXT("%.2f"), M.AltimeterInHg.GetValue()) : TEXT("-"));
	}
}
