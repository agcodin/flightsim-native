#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "StartMenu.h"

class AAircraftPawn;
class AFlightSimHUD;
class SWidgetSwitcher;

/**
 * The in-flight panels: a column of buttons down the left edge, each opening one panel beside it.
 * ATC has the radio log and the next request; Nav the route, LNAV, VNAV and the approach;
 * Autopilot the modes and targets with buttons to change them; Aircraft the gear, flaps,
 * speedbrake, autobrake, brakes, tug and lights; Ground the jet bridge, ground power, fuel truck,
 * baggage, catering and chocks one by one, and Load instantly; Location where the aircraft is and a way to start
 * again somewhere else; Map the moving map's size and range; Controls the joystick, throttle and
 * pedal bindings with their invert, deadzone and curve; Options the volume, simulation rate,
 * pause, the key list and the start menu. Every button does what its key does, so both work.
 */
class SFlightPanels : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SFlightPanels) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
		/** Location's Go: start again with this setup (the level reloads). */
		SLATE_EVENT(TDelegate<void(const FFlightSetup&)>, OnRestart)
		SLATE_EVENT(FSimpleDelegate, OnMenu)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	enum class EPanel : int32 { Atc, Flight, Nav, Autopilot, Aircraft, Ground, Failures, Location, Map, Controls, Options, Session, Count, None = -1 };
	/** Opens a panel, or closes it if it is open (None closes whichever is). */
	void Toggle(EPanel Panel);
	EPanel GetOpen() const { return Open; }

private:
	TWeakObjectPtr<UWorld> World;
	TDelegate<void(const FFlightSetup&)> OnRestart;
	FSimpleDelegate OnMenu;
	EPanel Open = EPanel::None;
	TSharedPtr<SWidgetSwitcher> Switcher;

	AAircraftPawn* Plane() const;
	AFlightSimHUD* Hud() const;

	// Location's fields and the route's, kept between frames.
	FString PaxEdit, CargoEdit, FuelEdit;
	FString GoAirport, GoRunway, GoGate, GoTime, RouteEdit, CruiseEdit, DirectEdit, ArrRunwayEdit, SquawkEdit, AtcRunwayEdit, FlightFrom, FlightTo, FlightCruise, RadioIcao;
	FText FlightError;
	FText GoError;

	TSharedRef<SWidget> MakeAtc();
	TSharedRef<SWidget> MakeFlight();
	TSharedRef<SWidget> MakeNav();
	TSharedRef<SWidget> MakeAutopilot();
	TSharedRef<SWidget> MakeAircraft();
	TSharedRef<SWidget> MakeGround();
	TSharedRef<SWidget> MakeFailures();
	TSharedRef<SWidget> MakeLocation();
	TSharedRef<SWidget> MakeMap();
	TSharedRef<SWidget> MakeControls();
	TSharedRef<SWidget> MakeOptions();
	TSharedRef<SWidget> MakeSession();
	FText SessionNote;
	void Go();
};
