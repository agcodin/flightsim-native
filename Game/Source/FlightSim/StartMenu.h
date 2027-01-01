#pragma once

#include "CoreMinimal.h"
#include "GeoData.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Input/SComboBox.h"

/** The settings the start menu edits; each becomes one or more command-line flags. */
struct FFlightSetup
{
	FString Aircraft = TEXT("777");
	FString Airport = TEXT("KSFO");
	int32 Start = 0;   // 0 runway, 1 gate, 2 on final
	FString Runway = TEXT("AUTO"), Gate = TEXT("B12"), FinalNm = TEXT("5");
	FString Time = TEXT("13"), Wind, Gust, Clouds, Visibility, Route, Cruise;
	bool bTraffic = true, bParked = true;
	/** From a gate, with every switch off, on ground power (the 777). */
	bool bColdDark = false;
	/** What fills the weather the fields leave empty: RANDOM, LIVE (the airport's latest METAR), CLEAR or one of FlightWeather::Kinds. */
	FString Weather = TEXT("RANDOM");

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
	/** A labelled dropdown over Items, showing Show(item) and setting Value when one is picked. */
	TSharedRef<SWidget> Dropdown(const FText& Label, TArray<TSharedPtr<FString>>& Items, FString& Value, TFunction<FString(const FString&)> Show,
		float Width, TSharedPtr<SComboBox<TSharedPtr<FString>>>* Out = nullptr, TFunction<void()> OnPicked = nullptr);
	/** Refills the runway and gate lists for Setup.Airport, keeping the picks where they still exist. */
	void LoadAirport();
	/** A gate's ref with its size: L for wide bodies (777), S for narrow bodies (737, A320). */
	FString GateLabel(const FString& Ref) const;
	/** The chosen aircraft has its systems modelled, so it can start cold and dark (the 777). */
	bool HasSystems() const;

	TArray<TSharedPtr<FString>> WeatherItems;
	TArray<TSharedPtr<FString>> AirportItems, RunwayItems, GateItems;
	TMap<FString, TCHAR> GateCodes;
	TArray<FStand> Stands;   // of the airport StandsFor
	FString StandsFor;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> RunwayCombo, GateCombo;
	FReply Fly();
};
