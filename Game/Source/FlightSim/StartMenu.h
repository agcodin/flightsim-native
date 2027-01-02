#pragma once

#include "CoreMinimal.h"
#include "GeoData.h"
#include "Widgets/SCompoundWidget.h"
#include "Engine/Texture2D.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Views/SListView.h"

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
 * The start menu, full screen over a picture of the chosen aircraft. Down the left are the airport,
 * where to start, the time and the weather, with the finer settings folded away under them. On the
 * right are the aircraft to pick from and a map of the airport to click gates and runways on.
 * Fly calls OnFly with the setup.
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
	/** Enter flies; the left and right arrows change the aircraft. */
	virtual FReply OnKeyDown(const FGeometry& Geo, const FKeyEvent& E) override;
	/** Presses Fly, as a click would, for -MenuAutoFly. */
	void PressFly() { Fly(); }
	FText GetError() const { return Error; }

private:
	struct FAirportRow
	{
		FString Icao, Name, City;
		int32 Mapped = 0;   // stands in its saved map, 0 when it has none saved
	};
	using FItem = TSharedPtr<FString>;
	using FRow = TSharedPtr<FAirportRow>;

	FFlightSetup Setup;
	TDelegate<void(const FFlightSetup&)> OnFly;
	FText Error;
	bool bMore = false;

	TSharedRef<SWidget> MakeAirport();
	TSharedRef<SWidget> MakeStart();
	TSharedRef<SWidget> MakeTime();
	TSharedRef<SWidget> MakeWeather();
	TSharedRef<SWidget> MakeMore();
	TSharedRef<SWidget> MakeAircraft();
	TSharedRef<SWidget> Field(const FText& Label, FString& Value, const FText& Hint);
	/** A labelled dropdown over Items, showing Show(item) and setting Value when one is picked. */
	TSharedRef<SWidget> Dropdown(const FText& Label, TArray<FItem>& Items, FString& Value, TFunction<FString(const FString&)> Show, TSharedPtr<SComboBox<FItem>>& Out);
	/** Refills the runway and gate lists and the map for Setup.Airport, keeping the picks where they still exist. */
	void LoadAirport();
	void PickAirport(const FString& Icao);
	void PickAircraft(const FString& Id);
	/** Fills AirportRows with those matching what is typed, the ones with saved gates first. */
	void FindAirports(const FString& Typed);
	/** A gate's number with its size. */
	FString GateLabel(const FString& Ref) const;
	/** The chosen aircraft has its systems modelled, so it can start cold and dark (the 777). */
	bool HasSystems() const;
	/** The hour the slider shows: the typed one, or the real time at the airport. */
	double HourNow() const;
	/** The flight in a line, over the Fly button. */
	FText Summary() const;
	/** The picture of an aircraft from Game/Data/menu, loaded the first time it is needed. */
	const FSlateBrush* Picture(const FString& Id);

	TArray<FRow> AirportRows;
	TArray<FAirportRow> Saved;
	TArray<FItem> RunwayItems, GateItems;
	TMap<FString, TCHAR> GateCodes;
	TArray<FStand> Stands;   // of the airport StandsFor
	FString StandsFor;
	TSharedPtr<SComboBox<FItem>> RunwayCombo, GateCombo;
	TSharedPtr<SListView<FRow>> AirportList;
	TSharedPtr<SComboButton> AirportButton;
	TSharedPtr<class SMenuMap> Map;

	TMap<FString, TSharedPtr<FSlateBrush>> Pictures;
	TArray<TStrongObjectPtr<UTexture2D>> Textures;
	/** The picture fading in over the last one since FadeFrom (FPlatformTime seconds). */
	FString Shown, Before;
	double FadeFrom = 0;
	FReply Fly();
};
