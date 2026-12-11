#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

/** The settings the start menu edits; each becomes one or more command-line flags. */
struct FFlightSetup
{
	FString Aircraft = TEXT("777");
	FString Airport = TEXT("KSFO");
	int32 Start = 0;   // 0 runway, 1 gate, 2 on final
	FString Runway = TEXT("28L"), Gate = TEXT("B12"), FinalNm = TEXT("5");
	FString Time = TEXT("13"), Wind, Gust, Clouds, Visibility, Route, Cruise;
	bool bTraffic = true, bParked = true;
	/** Fill the weather the fields leave empty from the airport's latest METAR. */
	bool bLiveWeather = false;

	/** Reads the flags already on the command line, so the menu shows what the last flight used. */
	static FFlightSetup FromCommandLine(const TCHAR* CommandLine);
	/** The flags for this setup, each starting with a space. */
	FString ToArgs() const;
	/** Empty if the setup can fly, else what is wrong. */
	FString Problem() const;
};

/**
 * The start menu: airport, where to start (a runway, a gate or 1 to 20 nm out on final), the time,
 * the weather, a route and the AI traffic. Fly calls OnFly with the setup.
 */
class SFlightStartMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SFlightStartMenu) {}
		SLATE_ARGUMENT(FFlightSetup, Setup)
		SLATE_EVENT(TDelegate<void(const FFlightSetup&)>, OnFly)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	/** Presses Fly, as a click would, for -MenuAutoFly. */
	void PressFly() { Fly(); }
	FText GetError() const { return Error; }

private:
	FFlightSetup Setup;
	TDelegate<void(const FFlightSetup&)> OnFly;
	FText Error;
	TSharedRef<SWidget> Field(const FText& Label, FString& Value, const FText& Hint, float Width = 140.0f);
	TSharedRef<SWidget> AircraftChoices();
	TSharedRef<SWidget> StartChoice(int32 Which, const FText& Label, FString& Value, const FText& Hint);
	FReply Fly();
};
