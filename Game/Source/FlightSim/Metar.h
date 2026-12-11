#pragma once

#include "CoreMinimal.h"

/** One cloud layer from a METAR: FEW, SCT, BKN or OVC (VV becomes OVC) and its base in feet. */
struct FMetarLayer
{
	FString Cover;
	int32 BaseFt = 0;
};

/** The parts of a METAR the sim uses. Wind is from degrees true, as METARs report it. */
struct FMetar
{
	FString Raw;
	FString Station;
	bool bValid = false;
	double WindFrom = 0, WindKt = 0, GustKt = 0;   // GustKt is the gust speed, not the extra
	bool bVariable = false;
	double VisibilityM = 16093;                      // 10 statute miles when the report has none
	TArray<FMetarLayer> Layers;
	TArray<FString> Weather;                         // present weather groups such as -RA, TSRA, BR
	TOptional<double> TempC, DewC, AltimeterInHg;

	/** Reads a raw METAR line. Groups it doesn't know are skipped. */
	static FMetar Parse(const FString& Line);

	/** The -Clouds= value: the ceiling (the lowest BKN or OVC), else the lowest layer, else empty. */
	FString CloudsFlag() const;
	/** True when the report has rain, drizzle, snow or a thunderstorm. */
	bool HasPrecipitation() const;
};

namespace LiveWeather
{
	/**
	 * Fetches the station's latest METAR from aviationweather.gov, blocking for at most a few
	 * seconds. Reports are cached in Saved/MetarCache for 30 minutes, and a stale one up to six hours
	 * old is used when the fetch fails. Returns an invalid FMetar if there is nothing at all.
	 */
	FMetar Fetch(const FString& Icao);

	/**
	 * With -LiveWeather on the command line, fetches the airport's METAR and appends -Wind=, -Gust=,
	 * -Clouds=, -Visibility=, -Altimeter= and -Temperature= for each of them not already given.
	 */
	void ApplyToCommandLine(const FString& Icao);

	/** The command line as it was before ApplyToCommandLine added to it, for the start menu. */
	FString UserCommandLine();

	/** Logs the parse of a set of sample reports, for -MetarTest. */
	void SelfTest();
}
