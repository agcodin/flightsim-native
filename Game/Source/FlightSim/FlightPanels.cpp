#include "FlightPanels.h"
#include "FlightPlan.h"

#include "AircraftPawn.h"
#include "AircraftTypes.h"
#include "AirportActor.h"
#include "FlightSimHUD.h"
#include "FlightSimGameMode.h"
#include "GeoData.h"
#include "FlightJoystick.h"
#include "JSBSimMovementComponent.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "FlightPanels"

namespace
{
	FSlateFontInfo Font(int32 Size, bool bBold = false)
	{
		return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size);
	}
	const FLinearColor Ink(0.85f, 0.92f, 1.0f), Dim(0.55f, 0.65f, 0.75f), Accent(0.35f, 0.9f, 1.0f), On(0.4f, 1.0f, 0.5f);
	const FLinearColor Back(0.03f, 0.05f, 0.08f, 0.88f);

	FText Txt(const FString& S) { return FText::FromString(S); }

	/** A button that never takes the keyboard, so the flying keys keep working after a click. */
	TSharedRef<SWidget> Btn(TAttribute<FText> Label, TFunction<void()> Do, float Width = 0.0f)
	{
		TSharedRef<SButton> B = SNew(SButton)
			.IsFocusable(false)
			.HAlign(HAlign_Center)
			.OnClicked_Lambda([Do] { Do(); return FReply::Handled(); })
			[
				SNew(STextBlock).Text(Label).Font(Font(11, true))
			];
		if (Width <= 0.0f)
		{
			return B;
		}
		return SNew(SBox).WidthOverride(Width)[B];
	}

	TSharedRef<SWidget> Label(TAttribute<FText> T, int32 Size = 11, FLinearColor Color = Ink)
	{
		return SNew(STextBlock).Text(T).Font(Font(Size)).ColorAndOpacity(Color).AutoWrapText(true);
	}

	/** A text field that writes into Value and gives the keyboard back to the game when done. */
	TSharedRef<SWidget> Field(const FText& Name, FString& Value, const FText& Hint, float Width)
	{
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[ Label(Name, 10, Dim) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0)
			[
				SNew(SBox).WidthOverride(Width)
				[
					SNew(SEditableTextBox)
					.Text(Txt(Value))
					.HintText(Hint)
					.Font(Font(11))
					.OnTextChanged_Lambda([&Value](const FText& T) { Value = T.ToString(); })
					.OnTextCommitted_Lambda([](const FText&, ETextCommit::Type) { FSlateApplication::Get().SetAllUserFocusToGameViewport(); })
				]
			];
	}

	/** A row of widgets with a little space between them. */
	TSharedRef<SHorizontalBox> Row(std::initializer_list<TSharedRef<SWidget>> Items)
	{
		TSharedRef<SHorizontalBox> R = SNew(SHorizontalBox);
		for (const TSharedRef<SWidget>& W : Items)
		{
			R->AddSlot().AutoWidth().Padding(0, 0, 6, 0).VAlign(VAlign_Center)[W];
		}
		return R;
	}

	TSharedRef<SWidget> Panel(const FText& Title, TSharedRef<SVerticalBox> Body, float Width = 390.0f)
	{
		return SNew(SBox).WidthOverride(Width)
			[
				SNew(SBorder)
				.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(Back)
				.Padding(14)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
					[
						SNew(STextBlock).Text(Title).Font(Font(14, true)).ColorAndOpacity(Accent)
					]
					+ SVerticalBox::Slot().AutoHeight()[Body]
				]
			];
	}

	void Add(TSharedRef<SVerticalBox> Box, TSharedRef<SWidget> W, float Gap = 6.0f)
	{
		Box->AddSlot().AutoHeight().Padding(0, 0, 0, Gap)[W];
	}

	double AltitudeFt(const FAircraftState& S)
	{
		return S.AltitudeASLFt - FGeoid::Height(S.Latitude, S.Longitude) * 3.28084;
	}
}

AAircraftPawn* SFlightPanels::Plane() const
{
	const APlayerController* PC = World.IsValid() ? World->GetFirstPlayerController() : nullptr;
	return PC ? Cast<AAircraftPawn>(PC->GetPawn()) : nullptr;
}

AFlightSimHUD* SFlightPanels::Hud() const
{
	const APlayerController* PC = World.IsValid() ? World->GetFirstPlayerController() : nullptr;
	return PC ? Cast<AFlightSimHUD>(PC->GetHUD()) : nullptr;
}

void SFlightPanels::Construct(const FArguments& InArgs)
{
	World = InArgs._World;
	OnRestart = InArgs._OnRestart;
	OnMenu = InArgs._OnMenu;
	const FFlightSetup Now = FFlightSetup::FromCommandLine(FCommandLine::Get());
	GoAirport = Now.Airport;
	GoRunway = Now.Runway;
	GoGate = Now.Start == 1 ? Now.Gate : FString();
	GoTime = Now.Time;
	RouteEdit = Now.Route;
	FlightFrom = Now.Airport;
	CruiseEdit = Now.Cruise;

	static const TCHAR* Names[] = { TEXT("ATC"), TEXT("Flight"), TEXT("Nav"), TEXT("Autopilot"), TEXT("Aircraft"), TEXT("Ground"), TEXT("Failures"), TEXT("Location"), TEXT("Map"), TEXT("Controls"), TEXT("Options"), TEXT("Session") };
	TSharedRef<SVerticalBox> Bar = SNew(SVerticalBox);
	for (int32 K = 0; K < int32(EPanel::Count); ++K)
	{
		const EPanel P = EPanel(K);
		Bar->AddSlot().AutoHeight().Padding(0, 0, 0, 4)
		[
			SNew(SBox).WidthOverride(100.0f).HeightOverride(34.0f)
			[
				SNew(SButton)
				.IsFocusable(false)
				.HAlign(HAlign_Center).VAlign(VAlign_Center)
				.ButtonColorAndOpacity_Lambda([this, P] { return Open == P ? FLinearColor(0.2f, 0.55f, 0.75f) : FLinearColor(0.12f, 0.15f, 0.2f, 0.9f); })
				.OnClicked_Lambda([this, P] { Toggle(P); return FReply::Handled(); })
				[
					SNew(STextBlock).Text(Txt(Names[K])).Font(Font(10, true)).ColorAndOpacity(Ink)
				]
			]
		];
	}

	ChildSlot
	.HAlign(HAlign_Left)
	.VAlign(VAlign_Top)
	.Padding(10, 60, 0, 0)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()[Bar]
		+ SHorizontalBox::Slot().AutoWidth().Padding(8, 0, 0, 0)
		[
			SAssignNew(Switcher, SWidgetSwitcher)
			.Visibility_Lambda([this] { return Open == EPanel::None ? EVisibility::Collapsed : EVisibility::Visible; })
			+ SWidgetSwitcher::Slot()[MakeAtc()]
			+ SWidgetSwitcher::Slot()[MakeFlight()]
			+ SWidgetSwitcher::Slot()[MakeNav()]
			+ SWidgetSwitcher::Slot()[MakeAutopilot()]
			+ SWidgetSwitcher::Slot()[MakeAircraft()]
			+ SWidgetSwitcher::Slot()[MakeGround()]
			+ SWidgetSwitcher::Slot()[MakeFailures()]
			+ SWidgetSwitcher::Slot()[MakeLocation()]
			+ SWidgetSwitcher::Slot()[MakeMap()]
			+ SWidgetSwitcher::Slot()[MakeControls()]
			+ SWidgetSwitcher::Slot()[MakeOptions()]
			+ SWidgetSwitcher::Slot()[MakeSession()]
		]
	];
}

void SFlightPanels::Toggle(EPanel P)
{
	Open = (P == Open || P == EPanel::None) ? EPanel::None : P;
	if (Open != EPanel::None)
	{
		Switcher->SetActiveWidgetIndex(int32(Open));
	}
}

TSharedRef<SWidget> SFlightPanels::MakeAtc()
{
	TSharedRef<SVerticalBox> B = SNew(SVerticalBox);
	Add(B, Label(TAttribute<FText>::CreateLambda([this]
	{
		const AFlightSimHUD* H = Hud();
		const TArray<FString> Log = H ? H->GetRadioLog(10) : TArray<FString>();
		return Txt(Log.IsEmpty() ? TEXT("Nothing heard yet.") : FString::Join(Log, TEXT("\n\n")));
	}), 10, FLinearColor(0.55f, 0.95f, 1.0f)), 10);
	Add(B, Btn(TAttribute<FText>::CreateLambda([this]
	{
		const AFlightSimHUD* H = Hud();
		return Txt(H && !H->GetNextRequest().IsEmpty() ? TEXT("Call: ") + H->GetNextRequest() : TEXT("Call ATC (C)"));
	}), [this] { if (AAircraftPawn* P = Plane()) { P->CallRadio(); } }));
	Add(B, Btn(LOCTEXT("Atis", "Play the ATIS (I)"), [this] { if (AAircraftPawn* P = Plane()) { P->RequestAtis(); } }), 4);
	Add(B, Btn(TAttribute<FText>::CreateLambda([this]
	{
		const AFlightSimHUD* H = Hud();
		return Txt(H && H->IsAtcMuted() ? TEXT("ATC muted (text only): unmute") : TEXT("Mute ATC"));
	}), [this] { if (AFlightSimHUD* H = Hud()) { H->SetAtcMuted(!H->IsAtcMuted()); } }), 12);
	// The frequency: other aircraft are heard only on the tuned airport and facility.
	Add(B, Label(TAttribute<FText>::CreateLambda([this]
	{
		const AFlightSimHUD* H = Hud();
		return Txt(H ? FString::Printf(TEXT("Tuned to %s%s"), *H->GetTunedStation(), H->IsAutoTune() ? TEXT(" (auto, follows your hand-offs)") : TEXT("")) : FString());
	}), 10), 4);
	Add(B, Row({ Field(LOCTEXT("RadioAirport", "Airport"), RadioIcao, LOCTEXT("RadioAirportHint", "KBOS"), 80.0f),
		Btn(LOCTEXT("RadioAuto", "Auto"), [this] { if (AFlightSimHUD* H = Hud()) { H->SetAutoTune(true); } }) }), 4);
	auto Tune = [this](const TCHAR* Name) { return Btn(FText::FromString(Name), [this, Name] { if (AFlightSimHUD* H = Hud()) { H->TuneRadio(RadioIcao, Name); } }); };
	Add(B, Row({ Tune(TEXT("Ground")), Tune(TEXT("Tower")), Tune(TEXT("Departure")), Tune(TEXT("Approach")) }), 12);
	// The transponder code (the 777 also has the knobs), and requests for a runway or a visual.
	Add(B, Row({ Field(LOCTEXT("Squawk", "Squawk"), SquawkEdit, LOCTEXT("SquawkHint", "4521"), 70.0f),
		Btn(TAttribute<FText>::CreateLambda([this]
		{
			const AAircraftPawn* P = Plane();
			return Txt(FString::Printf(TEXT("Set (now %04d)"), P ? P->GetSquawk() : 0));
		}), [this]
		{
			// Four octal digits.
			const FString C = SquawkEdit.TrimStartAndEnd();
			bool bOk = C.Len() == 4;
			for (const TCHAR Ch : C)
			{
				bOk &= Ch >= '0' && Ch <= '7';
			}
			if (AAircraftPawn* P = Plane(); P && bOk)
			{
				P->SetSquawk(FCString::Atoi(*C));
			}
		}) }), 4);
	Add(B, Row({ Field(LOCTEXT("AtcRunway", "Runway"), AtcRunwayEdit, LOCTEXT("AtcRunwayHint", "28R"), 70.0f),
		Btn(LOCTEXT("AtcRunwayGo", "Request runway"), [this] { if (AAircraftPawn* P = Plane()) { P->RequestRunway(AtcRunwayEdit); } }),
		Btn(LOCTEXT("AtcVisual", "Request visual"), [this] { if (AAircraftPawn* P = Plane()) { P->RequestVisual(); } }) }));
	return Panel(LOCTEXT("AtcTitle", "Radio"), B);
}

TSharedRef<SWidget> SFlightPanels::MakeFlight()
{
	TSharedRef<SVerticalBox> B = SNew(SVerticalBox);
	Add(B, Row({ Field(LOCTEXT("FlightFrom", "From"), FlightFrom, LOCTEXT("FromHint", "KSFO"), 90.0f),
		Field(LOCTEXT("FlightTo", "To"), FlightTo, LOCTEXT("ToHint", "KLAX"), 90.0f),
		Field(LOCTEXT("FlightCruise", "Cruise (blank picks one)"), FlightCruise, LOCTEXT("FlightCruiseHint", "FL350"), 120.0f) }), 10);
	Add(B, Row({ Btn(LOCTEXT("FlyIt", "Plan and fly"), [this]
		{
			AAircraftPawn* P = Plane();
			if (!P)
			{
				return;
			}
			FString C = FlightCruise.TrimStartAndEnd().ToUpper();
			const bool bFl = C.RemoveFromStart(TEXT("FL"));
			const double Ft = FCString::Atod(*C) * (bFl ? 100.0 : 1.0);
			FPlannedFlight Plan;
			FString Error;
			if (FlightPlanner::Plan(FlightFrom, FlightTo, FString(), Ft, Plan, Error))
			{
				FlightError = FText::GetEmpty();
				P->StartFlight(Plan);
			}
			else
			{
				FlightError = FText::FromString(Error);
			}
		}),
		Btn(LOCTEXT("FlightMap", "World map"), [this] { if (UWorld* W = World.Get()) { if (AFlightSimGameMode* M = W->GetAuthGameMode<AFlightSimGameMode>()) { M->ToggleWorldMap(); } } }),
		Btn(LOCTEXT("FlightStop", "Hand back"), [this] { if (AAircraftPawn* P = Plane()) { P->StopFlight(); } }) }), 10);
	Add(B, Label(TAttribute<FText>::CreateLambda([this] { return FlightError; }), 10, FLinearColor(1.0f, 0.5f, 0.4f)), 4);
	Add(B, Label(TAttribute<FText>::CreateLambda([this]
	{
		const AAircraftPawn* P = Plane();
		const FPlannedFlight* F = P ? P->GetPlannedFlight() : nullptr;
		if (!F)
		{
			return LOCTEXT("NoFlight", "Enter two airports. The route runs out over VORs, with a straight-out departure and approach control's vectors to the ILS at the other end. Lined up on a runway, the take-off starts by itself, and the autoland lands it.");
		}
		return Txt(F->Summary + TEXT("\n\n") + P->GetFlightStatus());
	}), 11), 10);
	return Panel(LOCTEXT("FlightTitle", "Flight"), B);
}

TSharedRef<SWidget> SFlightPanels::MakeNav()
{
	TSharedRef<SVerticalBox> B = SNew(SVerticalBox);
	Add(B, Field(LOCTEXT("Route", "Route (airports, navaids, lat,lon; @6000, @6000A or B, /250, /H)"), RouteEdit, LOCTEXT("RouteHint", "SAU@8000+PYE/H+OAK@4000B/210+KOAK"), 330.0f));
	Add(B, Row({ Field(LOCTEXT("Cruise", "Cruise"), CruiseEdit, LOCTEXT("CruiseHint", "FL350"), 90.0f),
		Btn(LOCTEXT("Load", "Load route"), [this]
		{
			if (AAircraftPawn* P = Plane())
			{
				P->SetRouteText(RouteEdit);
				FString C = CruiseEdit.TrimStartAndEnd().ToUpper();
				const bool bFl = C.RemoveFromStart(TEXT("FL"));
				const double Ft = FCString::Atod(*C) * (bFl ? 100.0 : 1.0);
				if (Ft > 0)
				{
					P->SetCruiseFt(Ft);
				}
			}
		}) }), 10);
	Add(B, Label(TAttribute<FText>::CreateLambda([this]
	{
		const AAircraftPawn* P = Plane();
		if (!P || P->GetRoute().IsEmpty())
		{
			return LOCTEXT("NoRoute", "No route loaded.");
		}
		const FAircraftState& S = P->FDM->AircraftState;
		FString Out;
		double Lat = S.Latitude, Lon = S.Longitude, Total = 0;
		for (int32 K = 0; K < P->GetRoute().Num(); ++K)
		{
			const FWaypoint& W = P->GetRoute()[K];
			if (K < P->GetActiveWaypoint())
			{
				Out += FString::Printf(TEXT("      %s\n"), *W.Name);
				continue;
			}
			double Brg;
			Total += AAircraftPawn::GreatCircle(Lat, Lon, W.Lat, W.Lon, Brg) / 1852.0;
			Lat = W.Lat;
			Lon = W.Lon;
			const FString Con = AAircraftPawn::ConstraintText(W);
			Out += FString::Printf(TEXT("%s %s   %.1f NM%s\n"), K == P->GetActiveWaypoint() ? TEXT(">") : TEXT("  "), *W.Name, Total,
				Con.IsEmpty() ? TEXT("") : *(TEXT("   ") + Con));
		}
		if (P->GetAutopilot().bVnav && P->GetTopOfDescentM() > 0)
		{
			Out += FString::Printf(TEXT("\nTop of descent in %.0f NM"), P->GetTopOfDescentM() / 1852.0);
		}
		if (P->GetVnavSpeedLimitKts() > 0)
		{
			Out += FString::Printf(TEXT("\nSpeed limit %.0f kt"), P->GetVnavSpeedLimitKts());
		}
		if (P->IsHolding())
		{
			Out += TEXT("\nHolding");
		}
		return Txt(Out);
	}), 11), 10);
	auto Mode = [this](bool (*Get)(const FAutopilot&), const TCHAR* Name)
	{
		return TAttribute<FText>::CreateLambda([this, Get, Name]
		{
			const AAircraftPawn* P = Plane();
			return Txt(FString::Printf(TEXT("%s %s"), Name, P && Get(P->GetAutopilot()) ? TEXT("ON") : TEXT("off")));
		});
	};
	Add(B, Row({
		Btn(Mode([](const FAutopilot& A) { return A.bLnav; }, TEXT("LNAV")), [this] { if (AAircraftPawn* P = Plane()) { P->ToggleLnav(); } }, 100.0f),
		Btn(Mode([](const FAutopilot& A) { return A.bVnav; }, TEXT("VNAV")), [this] { if (AAircraftPawn* P = Plane()) { P->ToggleVnav(); } }, 100.0f),
		Btn(Mode([](const FAutopilot& A) { return A.bApproach; }, TEXT("APP")), [this] { if (AAircraftPawn* P = Plane()) { P->ToggleApproach(); } }, 100.0f) }));
	Add(B, Row({ Field(LOCTEXT("DirectTo", "Direct to"), DirectEdit, LOCTEXT("DirectHint", "PYE"), 90.0f),
		Btn(LOCTEXT("DirectGo", "Direct"), [this] { if (AAircraftPawn* P = Plane()) { P->DirectTo(DirectEdit); } }),
		Btn(TAttribute<FText>::CreateLambda([this]
		{
			const AAircraftPawn* P = Plane();
			const bool bHold = P && P->GetRoute().IsValidIndex(P->GetActiveWaypoint()) && P->GetRoute()[P->GetActiveWaypoint()].bHold;
			return bHold ? LOCTEXT("ExitHold", "Exit hold") : LOCTEXT("HoldHere", "Hold at next");
		}), [this]
		{
			if (AAircraftPawn* P = Plane())
			{
				const bool bHold = P->GetRoute().IsValidIndex(P->GetActiveWaypoint()) && P->GetRoute()[P->GetActiveWaypoint()].bHold;
				P->SetHoldAtActive(!bHold);
			}
		}) }), 10);
	Add(B, Row({ Field(LOCTEXT("ArrRunway", "Arrival runway"), ArrRunwayEdit, LOCTEXT("ArrRunwayHint", "28R"), 90.0f),
		Btn(LOCTEXT("ArrRunwayGo", "Change"), [this] { if (AAircraftPawn* P = Plane()) { P->ChangeArrivalRunway(ArrRunwayEdit); } }) }), 10);
	Add(B, Label(TAttribute<FText>::CreateLambda([this]
	{
		const AAircraftPawn* P = Plane();
		if (!P || !P->GetApproachRunway().bValid)
		{
			return FText::GetEmpty();
		}
		const FApproachRunway& R = P->GetApproachRunway();
		return Txt(R.bRnav ? TEXT("RNAV (GPS) ") + R.Name + TEXT(", LNAV/VNAV minimums") : TEXT("ILS: ") + R.Name);
	}), 10, Dim));
	return Panel(LOCTEXT("NavTitle", "Navigation"), B);
}

TSharedRef<SWidget> SFlightPanels::MakeAutopilot()
{
	TSharedRef<SVerticalBox> B = SNew(SVerticalBox);
	Add(B, Row({
		Btn(TAttribute<FText>::CreateLambda([this] { const AAircraftPawn* P = Plane(); return Txt(P && P->GetAutopilot().bOn ? TEXT("Autopilot ON") : TEXT("Autopilot off")); }),
			[this] { if (AAircraftPawn* P = Plane()) { P->ToggleAutopilot(); } }, 150.0f),
		SNew(SBox).WidthOverride(120.0f)[Label(TAttribute<FText>::CreateLambda([this] { const AAircraftPawn* P = Plane(); return Txt(P && P->GetAutopilot().bAutoThrottle ? TEXT("Autothrottle on") : TEXT("Autothrottle off")); }), 11, Dim)] }), 12);
	struct FTarget { const TCHAR* Name; double Small, Big; int32 Which; };
	for (const FTarget T : { FTarget{ TEXT("HDG"), 1, 10, 0 }, FTarget{ TEXT("ALT"), 100, 1000, 1 }, FTarget{ TEXT("SPD"), 1, 10, 2 } })
	{
		auto Nudge = [this, T](double By)
		{
			return [this, T, By]
			{
				if (AAircraftPawn* P = Plane())
				{
					P->NudgeAutopilot(T.Which == 0 ? By : 0, T.Which == 1 ? By : 0, T.Which == 2 ? By : 0);
				}
			};
		};
		Add(B, Row({
			SNew(SBox).WidthOverride(110.0f)[Label(TAttribute<FText>::CreateLambda([this, T]
			{
				const AAircraftPawn* P = Plane();
				if (!P)
				{
					return FText::GetEmpty();
				}
				const FAutopilot& A = P->GetAutopilot();
				return Txt(T.Which == 0 ? FString::Printf(TEXT("HDG %03.0f"), P->ToMag(A.HeadingDeg)) : T.Which == 1 ? FString::Printf(TEXT("ALT %.0f"), A.AltitudeFt)
					: FString::Printf(TEXT("SPD %.0f"), A.SpeedKts));
			}), 13, FLinearColor(1.0f, 0.4f, 1.0f))],
			Btn(Txt(FString::Printf(TEXT("-%g"), T.Big)), Nudge(-T.Big), 62.0f),
			Btn(Txt(FString::Printf(TEXT("-%g"), T.Small)), Nudge(-T.Small), 44.0f),
			Btn(Txt(FString::Printf(TEXT("+%g"), T.Small)), Nudge(T.Small), 44.0f),
			Btn(Txt(FString::Printf(TEXT("+%g"), T.Big)), Nudge(T.Big), 62.0f) }));
	}
	// The altimeter setting: the airport's QNH below the transition altitude, STD above it.
	Add(B, Row({
		Btn(TAttribute<FText>::CreateLambda([this]
		{
			const AAircraftPawn* P = Plane();
			if (!P)
			{
				return Txt(TEXT("Baro"));
			}
			return Txt(FString::Printf(TEXT("Baro %s%s"), P->IsBaroStd() ? TEXT("STD") : *FString::Printf(TEXT("%.2f"), P->GetBaroInHg()), P->IsBaroWrong() ? TEXT(" (change it)") : TEXT("")));
		}), [this] { if (AAircraftPawn* P = Plane()) { P->SetBaroStd(!P->IsBaroStd()); } }, 170.0f),
		Btn(TAttribute<FText>::CreateLambda([] { return Txt(FString::Printf(TEXT("Set QNH %.2f"), AAircraftPawn::GetQnhInHg())); }),
			[this] { if (AAircraftPawn* P = Plane()) { P->SetBaroInHg(AAircraftPawn::GetQnhInHg()); } }, 140.0f) }), 8);
	Add(B, Label(LOCTEXT("ApHelp", "Z turns it on holding the present heading, altitude and speed. Moving the stick or the thrust levers takes over."), 10, Dim));
	return Panel(LOCTEXT("ApTitle", "Autopilot"), B);
}

TSharedRef<SWidget> SFlightPanels::MakeAircraft()
{
	TSharedRef<SVerticalBox> B = SNew(SVerticalBox);
	auto Do = [this](void (AAircraftPawn::*Fn)())
	{
		return [this, Fn] { if (AAircraftPawn* P = Plane()) { (P->*Fn)(); } };
	};
	auto State = [this](TFunction<FString(const AAircraftPawn&)> Get)
	{
		return TAttribute<FText>::CreateLambda([this, Get] { const AAircraftPawn* P = Plane(); return P ? Txt(Get(*P)) : FText::GetEmpty(); });
	};
	Add(B, Row({
		Btn(State([](const AAircraftPawn& P) { return FString::Printf(TEXT("Gear %s"), P.FDM->Commands.GearDown > 0.5 ? TEXT("DOWN") : TEXT("UP")); }), Do(&AAircraftPawn::ToggleGear), 110.0f),
		Btn(LOCTEXT("FlapsUp", "Flaps up"), Do(&AAircraftPawn::FlapsUp), 105.0f),
		Btn(LOCTEXT("FlapsDn", "Flaps down"), Do(&AAircraftPawn::FlapsDown), 120.0f) }));
	Add(B, Label(State([](const AAircraftPawn& P) { return FString::Printf(TEXT("Flaps %.0f"), P.GetFlapLeverDeg()); }), 11, Dim));
	Add(B, Row({
		Btn(State([](const AAircraftPawn& P) { return FString::Printf(TEXT("Speedbrake %s"), P.FDM->Commands.SpeedBrake > 0.5 ? TEXT("UP") : TEXT("down")); }), Do(&AAircraftPawn::ToggleSpeedbrake), 150.0f),
		Btn(State([](const AAircraftPawn& P) { return FString::Printf(TEXT("Spoilers %s"), P.IsSpeedbrakeArmed() ? TEXT("ARMED") : TEXT("off")); }), Do(&AAircraftPawn::ToggleSpeedbrakeArm), 150.0f) }));
	Add(B, Row({
		Btn(State([](const AAircraftPawn& P) { return FString::Printf(TEXT("Autobrake %s"), AAircraftPawn::AutobrakeName(P.GetAutobrake())); }), Do(&AAircraftPawn::CycleAutobrake), 150.0f),
		Btn(State([](const AAircraftPawn& P) { return FString::Printf(TEXT("Parking brake %s"), P.FDM->Commands.ParkingBrake > 0.5 ? TEXT("SET") : TEXT("off")); }), Do(&AAircraftPawn::ToggleParkingBrake), 150.0f) }));
	Add(B, Row({
		Btn(State([](const AAircraftPawn& P) { return FString::Printf(TEXT("Tug %s"), P.IsPushingBack() ? TEXT("PUSHING") : TEXT("off")); }), Do(&AAircraftPawn::TogglePushback), 110.0f),
		Btn(State([](const AAircraftPawn& P) { return FString::Printf(TEXT("Landing lights %s"), P.AreLandingLightsOn() ? TEXT("ON") : TEXT("off")); }), Do(&AAircraftPawn::ToggleLandingLights), 190.0f) }));
	Add(B, Row({
		Btn(LOCTEXT("Centre", "Centre the controls (5)"), Do(&AAircraftPawn::CentreControls), 190.0f),
		Btn(LOCTEXT("Camera", "Camera (V)"), Do(&AAircraftPawn::ToggleCamera), 110.0f) }));
	// The load sheet: passengers, cargo and fuel. Load asks for it, and on the ground with the
	// aircraft stopped the passengers board and the fuel truck pumps until it is aboard.
	Add(B, Label(LOCTEXT("LoadTitle", "LOAD"), 10, Accent), 2.0f);
	Add(B, Label(State([](const AAircraftPawn& P)
	{
		const FAircraftType& T = P.GetType();
		const bool bT = T.MtowKg > 5000;
		auto W = [bT](double Kg) { return bT ? FString::Printf(TEXT("%.1f t"), Kg / 1000.0) : FString::Printf(TEXT("%.0f kg"), Kg); };
		return FString::Printf(TEXT("Aboard %.0f of %d passengers, %s cargo, %s fuel (of %s). Gross %s, max takeoff %s."),
			P.GetAboardPax(), T.Seats, *W(P.GetAboardCargoKg()), *W(P.GetFuelKg()), *W(P.GetFuelCapacityKg()), *W(P.GetGrossWeightKg()), *W(T.MtowKg));
	}), 10, Dim));
	Add(B, Row({
		Field(LOCTEXT("PaxF", "Passengers"), PaxEdit, LOCTEXT("PaxH", "e.g. 300"), 85.0f),
		Field(LOCTEXT("CargoF", "Cargo kg"), CargoEdit, LOCTEXT("CargoH", "e.g. 9000"), 85.0f),
		Field(LOCTEXT("FuelF", "Fuel kg"), FuelEdit, LOCTEXT("FuelH", "e.g. 60000"), 85.0f) }));
	Add(B, Row({
		Btn(LOCTEXT("LoadGo", "Load"), [this]
		{
			if (AAircraftPawn* P = Plane())
			{
				auto Num = [](const FString& V) { return V.TrimStartAndEnd().IsEmpty() ? -1.0 : FCString::Atod(*V); };
				P->SetLoadPlan(int32(Num(PaxEdit)), Num(CargoEdit), Num(FuelEdit));
			}
		}, 70.0f),
		Btn(LOCTEXT("FuelRoute", "Fuel for the route"), [this]
		{
			if (AAircraftPawn* P = Plane())
			{
				const double Nm = P->RouteRemainingNm();
				const double Kg = P->PlanTripFuelKg(Nm > 1 ? Nm : 500.0);
				FuelEdit = FString::Printf(TEXT("%.0f"), Kg);
				P->SetLoadPlan(-1, -1, Kg);
			}
		}, 150.0f),
		Btn(LOCTEXT("Full", "Full cabin"), [this] { if (AAircraftPawn* P = Plane()) { P->SetLoadPlan(P->GetType().Seats, P->GetType().MaxCargoKg, -1); } }, 100.0f) }));
	Add(B, Label(State([](const AAircraftPawn& P)
	{
		if (P.IsLoading())
		{
			return FString::Printf(TEXT("Loading toward %d passengers, %.0f kg cargo, %.0f kg fuel."), P.GetPlanPax(), P.GetPlanCargoKg(), P.GetPlanFuelKg());
		}
		const double Nm = P.RouteRemainingNm();
		return Nm > 1 ? FString::Printf(TEXT("The route is %.0f nm, and the fuel for it with reserves is %.0f kg."), Nm, P.PlanTripFuelKg(Nm))
			: FString(TEXT("Without a route, Fuel for the route plans 500 nm. Loading happens on the ground while stopped."));
	}), 10, Dim));
	Add(B, Label(LOCTEXT("ControlsHelp", "The controls stay where the keys leave them, like a yoke you let go of. The magenta dot over the N1 gauges shows where they are."), 10, Dim));
	return Panel(LOCTEXT("AircraftTitle", "Aircraft"), B);
}

TSharedRef<SWidget> SFlightPanels::MakeGround()
{
	TSharedRef<SVerticalBox> B = SNew(SVerticalBox);
	Add(B, Label(TAttribute<FText>::CreateLambda([this]
	{
		const AAircraftPawn* P = Plane();
		if (!P)
		{
			return FText::GetEmpty();
		}
		if (!P->CanCallGroundServices())
		{
			return Txt(TEXT("The services come once the aircraft is stopped on the ground. Moving off a stand sends them all away."));
		}
		const FString Stand = P->GetServiceStandName();
		if (Stand.IsEmpty())
		{
			return Txt(TEXT("Not on a stand: park at a gate (the docking board shows the way in) for the vehicles. Ground power and loading still work here."));
		}
		return Txt(FString::Printf(TEXT("Parked on %s%s."), *Stand, P->ServiceStandHasBridges() ? TEXT(", with a jet bridge") : TEXT(", stairs only")));
	}), 10, Dim));
	struct FItem { uint32 Bit; const TCHAR* Name; };
	static const FItem Items[] = {
		{ AAirportActor::SvcBridge, TEXT("Jet bridge / stairs") }, { AAirportActor::SvcPower, TEXT("Ground power") },
		{ AAirportActor::SvcFuel, TEXT("Fuel truck") }, { AAirportActor::SvcBaggage, TEXT("Baggage loaders") },
		{ AAirportActor::SvcCatering, TEXT("Catering") }, { AAirportActor::SvcChocks, TEXT("Chocks and cones") } };
	for (int32 K = 0; K < UE_ARRAY_COUNT(Items); K += 2)
	{
		TSharedRef<SHorizontalBox> R = SNew(SHorizontalBox);
		for (int32 J = K; J < K + 2; ++J)
		{
			const FItem It = Items[J];
			R->AddSlot().AutoWidth().Padding(0, 0, 6, 0)
			[
				SNew(SBox).WidthOverride(178.0f)
				[
					SNew(SButton)
					.IsFocusable(false)
					.HAlign(HAlign_Center)
					.ButtonColorAndOpacity_Lambda([this, It]
					{
						const AAircraftPawn* P = Plane();
						return P && (P->GetGroundServices() & It.Bit) ? FLinearColor(0.2f, 0.6f, 0.3f) : FLinearColor(0.15f, 0.18f, 0.24f);
					})
					.OnClicked_Lambda([this, It]
					{
						if (AAircraftPawn* P = Plane())
						{
							P->SetGroundService(It.Bit, !(P->GetGroundServices() & It.Bit));
						}
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Font(Font(10, true)).ColorAndOpacity(Ink).Text_Lambda([this, It]
						{
							const AAircraftPawn* P = Plane();
							const bool bOn = P && (P->GetGroundServices() & It.Bit);
							return Txt(FString::Printf(TEXT("%s: %s"), It.Name, bOn ? TEXT("ON") : TEXT("off")));
						})
					]
				]
			];
		}
		Add(B, R);
	}
	Add(B, Row({
		Btn(LOCTEXT("SvcAll", "Call everything"), [this] { if (AAircraftPawn* P = Plane()) { P->SetGroundService(AAirportActor::SvcAll, true); } }, 178.0f),
		Btn(LOCTEXT("SvcNone", "Send everything away"), [this] { if (AAircraftPawn* P = Plane()) { P->SetGroundService(AAirportActor::SvcAll, false); } }, 178.0f) }));
	Add(B, Label(LOCTEXT("SvcHelp", "At a stand, boarding waits for the jet bridge or stairs, the holds for the baggage loaders and the tanks for the fuel truck. Set the load on the Aircraft panel."), 10, Dim));
	Add(B, Label(LOCTEXT("LoadTitle2", "LOAD"), 10, Accent), 2.0f);
	Add(B, Label(TAttribute<FText>::CreateLambda([this]
	{
		const AAircraftPawn* P = Plane();
		if (!P)
		{
			return FText::GetEmpty();
		}
		return Txt(FString::Printf(TEXT("Aboard %.0f of %d passengers, %.0f of %.0f kg cargo, %.0f of %.0f kg fuel%s."),
			P->GetAboardPax(), P->GetPlanPax(), P->GetAboardCargoKg(), P->GetPlanCargoKg(), P->GetFuelKg(), P->GetPlanFuelKg(), P->IsLoading() ? TEXT(", loading") : TEXT("")));
	}), 10, Dim));
	Add(B, Btn(LOCTEXT("LoadNow", "Load instantly"), [this] { if (AAircraftPawn* P = Plane()) { P->LoadInstantly(); } }, 178.0f));
	return Panel(LOCTEXT("GroundTitle", "Ground services"), B);
}

TSharedRef<SWidget> SFlightPanels::MakeLocation()
{
	TSharedRef<SVerticalBox> B = SNew(SVerticalBox);
	Add(B, Label(TAttribute<FText>::CreateLambda([this]
	{
		const AAircraftPawn* P = Plane();
		if (!P)
		{
			return FText::GetEmpty();
		}
		const FAircraftState& S = P->FDM->AircraftState;
		FString Near = TEXT("none within 50 km");
		double Best = 1e12;
		for (const FAirport* A : FAirportDatabase::Get().Near(S.Latitude, S.Longitude, 50000.0))
		{
			double Brg;
			const double D = AAircraftPawn::GreatCircle(S.Latitude, S.Longitude, A->Lat, A->Lon, Brg);
			if (D < Best)
			{
				Best = D;
				Near = FString::Printf(TEXT("%s %s, %.1f NM bearing %03.0f"), *A->Icao, *A->Name, D / 1852.0, Plane() ? Plane()->ToMag(Brg) : FMath::Fmod(Brg + 360.0, 360.0));
			}
		}
		return Txt(FString::Printf(TEXT("%.5f, %.5f\nAltitude %.0f ft, %.0f ft above the ground\nHeading %03.0f, ground speed %.0f kt\nNearest airport: %s"),
			S.Latitude, S.Longitude, AltitudeFt(S), S.AltitudeAGLFt, Plane() ? Plane()->ToMag(S.LocalEulerAngles.Yaw) : S.LocalEulerAngles.Yaw, S.GroundSpeedKts, *Near));
	}), 11), 12);
	Add(B, Label(LOCTEXT("GoTitle", "Start again somewhere else"), 12, Accent));
	Add(B, Row({ Field(LOCTEXT("Airport", "Airport"), GoAirport, LOCTEXT("AirportHint", "KSFO"), 80.0f),
		Field(LOCTEXT("Runway", "Runway"), GoRunway, LOCTEXT("RunwayHint", "28L"), 60.0f),
		Field(LOCTEXT("Gate", "Gate (optional)"), GoGate, LOCTEXT("GateHint", "B12"), 80.0f),
		Field(LOCTEXT("Time", "Time (h)"), GoTime, LOCTEXT("TimeHint", "13"), 56.0f) }));
	Add(B, Label(TAttribute<FText>::CreateLambda([this] { return GoError; }), 10, FLinearColor(1.0f, 0.6f, 0.4f)));
	Add(B, Row({ Btn(LOCTEXT("Go", "Go"), [this] { Go(); }, 90.0f) }));
	return Panel(LOCTEXT("LocationTitle", "Location"), B);
}

void SFlightPanels::Go()
{
	FFlightSetup Setup = FFlightSetup::FromCommandLine(FCommandLine::Get());
	Setup.Airport = GoAirport;
	Setup.Runway = GoRunway;
	Setup.Time = GoTime;
	Setup.Start = GoGate.TrimStartAndEnd().IsEmpty() ? 0 : 1;
	Setup.Gate = GoGate;
	const FString Problem = Setup.Problem();
	GoError = Txt(Problem);
	if (Problem.IsEmpty())
	{
		OnRestart.ExecuteIfBound(Setup);
	}
}

TSharedRef<SWidget> SFlightPanels::MakeMap()
{
	TSharedRef<SVerticalBox> B = SNew(SVerticalBox);
	static const TCHAR* Ranges[] = { TEXT("auto"), TEXT("1 km"), TEXT("3 km"), TEXT("15 NM"), TEXT("40 NM") };
	Add(B, Row({
		Btn(TAttribute<FText>::CreateLambda([this] { const AAircraftPawn* P = Plane(); return Txt(P && P->IsMapShown() ? TEXT("Map ON") : TEXT("Map off")); }),
			[this] { if (AAircraftPawn* P = Plane()) { P->ToggleMap(); } }, 100.0f),
		Btn(TAttribute<FText>::CreateLambda([this] { const AAircraftPawn* P = Plane(); return Txt(P && P->IsBigMap() ? TEXT("Small map") : TEXT("Big map")); }),
			[this] { if (AAircraftPawn* P = Plane()) { P->ToggleBigMap(); } }, 100.0f),
		Btn(TAttribute<FText>::CreateLambda([this] { const AAircraftPawn* P = Plane(); return Txt(FString(TEXT("Range ")) + Ranges[P ? P->GetMapRange() : 0]); }),
			[this] { if (AAircraftPawn* P = Plane()) { P->CycleMapRange(); } }, 110.0f) }));
	Add(B, Btn(LOCTEXT("WorldMap", "World map (F9)"), [this] { if (UWorld* W = World.Get()) { if (AFlightSimGameMode* M = W->GetAuthGameMode<AFlightSimGameMode>()) { M->ToggleWorldMap(); } } }), 6);
	Add(B, Row({ Btn(LOCTEXT("Taxi", "Taxi route (K)"), [this] { if (AAircraftPawn* P = Plane()) { P->PlanTaxiRoute(); } }, 150.0f),
		Btn(TAttribute<FText>::CreateLambda([this] { const AAircraftPawn* P = Plane(); return Txt(P && !P->ShowsMapTaxiways() ? TEXT("Taxiways hidden") : TEXT("Taxiways shown")); }),
			[this] { if (AAircraftPawn* P = Plane()) { P->ToggleMapTaxiways(); } }, 140.0f) }));
	Add(B, Label(TAttribute<FText>::CreateLambda([this] { const AAircraftPawn* P = Plane(); return P ? Txt(P->GetTaxiText()) : FText::GetEmpty(); }), 11, FLinearColor(0.4f, 1.0f, 0.5f)));
	Add(B, Label(LOCTEXT("MapHelp", "The map turns with the aircraft. Runways are white, taxiways yellow with their names, the route magenta, navaids blue and other aircraft cyan."), 10, Dim));
	return Panel(LOCTEXT("MapTitle", "Map"), B);
}

TSharedRef<SWidget> SFlightPanels::MakeControls()
{
	TSharedRef<SVerticalBox> B = SNew(SVerticalBox);
	Add(B, Label(TAttribute<FText>::CreateLambda([]
	{
		const TArray<FJoyDevice> Devices = FFlightJoystick::Get().Devices();
		if (Devices.IsEmpty())
		{
			return Txt(TEXT("No joystick, throttle or pedals connected. Plug one in and it is bound the usual way, or bind each control below."));
		}
		TArray<FString> Names;
		for (const FJoyDevice& D : Devices)
		{
			Names.Add(D.Name);
		}
		return Txt(TEXT("Connected: ") + FString::Join(Names, TEXT(", ")));
	}), 10, Dim), 8);
	for (int32 K = 0; K < int32(EJoyFn::Count); ++K)
	{
		const EJoyFn Fn = EJoyFn(K);
		auto Binding = [Fn]() -> FJoyAxisBinding& { return FFlightJoystick::Get().Axis(Fn); };
		Add(B, Row({
			SNew(SBox).WidthOverride(82.0f)[ Label(Txt(FFlightJoystick::FnName(Fn)), 11, Ink) ],
			SNew(SBox).WidthOverride(380.0f)[ Label(TAttribute<FText>::CreateLambda([Fn, Binding]
			{
				FFlightJoystick& J = FFlightJoystick::Get();
				if (J.IsLearning(Fn))
				{
					return Txt(TEXT("Move it all the way..."));
				}
				const FJoyAxisBinding& Bd = Binding();
				float V = 0;
				return !Bd.IsBound() ? Txt(TEXT("not bound"))
					: J.Value(Fn, V) ? Txt(FString::Printf(TEXT("%s %s   %+.2f"), *Bd.Device, FFlightJoystick::AxisName(Bd.Axis), V))
					: Txt(FString::Printf(TEXT("%s %s (not connected)"), *Bd.Device, FFlightJoystick::AxisName(Bd.Axis)));
			}), 10, Accent) ] }), 1);
		Add(B, Row({
			Btn(LOCTEXT("Bind", "Bind"), [Fn] { FFlightJoystick::Get().Learn(Fn); }, 64.0f),
			Btn(TAttribute<FText>::CreateLambda([Binding] { return Txt(Binding().bInvert ? TEXT("Inverted") : TEXT("Normal")); }),
				[Binding] { Binding().bInvert = !Binding().bInvert; FFlightJoystick::Get().Save(); }, 96.0f),
			Btn(TAttribute<FText>::CreateLambda([Binding] { return Txt(FString::Printf(TEXT("Dead %d%%"), FMath::RoundToInt32(Binding().Deadzone * 100.0f))); }),
				[Binding] { FJoyAxisBinding& Bd = Binding(); Bd.Deadzone = Bd.Deadzone >= 0.195f ? 0.0f : Bd.Deadzone + 0.05f; FFlightJoystick::Get().Save(); }, 96.0f),
			Btn(TAttribute<FText>::CreateLambda([Binding] { return Txt(FString::Printf(TEXT("Curve %.1f"), Binding().Curve)); }),
				[Binding] { FJoyAxisBinding& Bd = Binding(); Bd.Curve = Bd.Curve >= 2.95f ? 1.0f : Bd.Curve + 0.5f; FFlightJoystick::Get().Save(); }, 100.0f),
			Btn(LOCTEXT("Clear", "Clear"), [Binding] { Binding() = FJoyAxisBinding(); FFlightJoystick::Get().Save(); }, 70.0f) }), 8);
	}
	for (int32 K = 0; K < int32(EJoyButtonFn::Count); ++K)
	{
		const EJoyButtonFn Fn = EJoyButtonFn(K);
		Add(B, Row({
			SNew(SBox).WidthOverride(100.0f)[ Label(Txt(FFlightJoystick::ButtonFnName(Fn)), 11, Ink) ],
			SNew(SBox).WidthOverride(240.0f)[ Label(TAttribute<FText>::CreateLambda([Fn]
			{
				FFlightJoystick& J = FFlightJoystick::Get();
				const FJoyButtonBinding& Bd = J.Button(Fn);
				return J.IsLearning(Fn) ? Txt(TEXT("Press it...")) : Bd.IsBound() ? Txt(FString::Printf(TEXT("%s button %d"), *Bd.Device, Bd.Button + 1)) : Txt(TEXT("not bound"));
			}), 10, Accent) ],
			Btn(LOCTEXT("BindB", "Bind"), [Fn] { FFlightJoystick::Get().LearnButton(Fn); }, 64.0f),
			Btn(LOCTEXT("ClearB", "Clear"), [Fn] { FFlightJoystick::Get().Button(Fn) = FJoyButtonBinding(); FFlightJoystick::Get().Save(); }, 70.0f) }), 3);
	}
	Add(B, Label(LOCTEXT("ControlsHelp", "Curve above 1 makes the middle of the travel softer for fine corrections. The gamepad's sticks use the pitch, roll and rudder deadzone and curve too. Saved in Saved/Controls.json."), 10, Dim));
	return Panel(LOCTEXT("ControlsTitle", "Controls"), B, 520.0f);
}

TSharedRef<SWidget> SFlightPanels::MakeFailures()
{
	TSharedRef<SVerticalBox> B = SNew(SVerticalBox);
	Add(B, Label(LOCTEXT("FailHelp", "Click a failure to start it, and again to clear it. Fires go out with the fire handle pulled and turned (on the overhead's aft panel)."), 10, Dim), 8);
	auto Toggle = [this](int32 F)
	{
		return Btn(TAttribute<FText>::CreateLambda([this, F]
		{
			const AAircraftPawn* P = Plane();
			const FString Name = FAircraftSystems::FailureName(F);
			if (!P || !P->CanFail(F))
			{
				return Txt(Name + TEXT(" (n/a)"));
			}
			return Txt(P->IsFailed(F) ? Name + TEXT(": FAILED") : Name);
		}), [this, F] { if (AAircraftPawn* P = Plane()) { P->SetFailure(F, !P->IsFailed(F)); } }, 180.0f);
	};
	for (int32 F = 0; F < FAircraftSystems::FailCount; F += 2)
	{
		if (F + 1 < FAircraftSystems::FailCount)
		{
			Add(B, Row({ Toggle(F), Toggle(F + 1) }), 4);
		}
		else
		{
			Add(B, Row({ Toggle(F) }), 4);
		}
	}
	Add(B, Btn(LOCTEXT("AltnGear", "Lower the gear by gravity (ALTN GEAR)"), [this] { if (AAircraftPawn* P = Plane()) { P->AltnGearDown(); } }), 10);
	Add(B, Btn(TAttribute<FText>::CreateLambda([this]
	{
		const AAircraftPawn* P = Plane();
		const double M = P ? P->RandomFailureMinutes : 0;
		return Txt(M > 0 ? FString::Printf(TEXT("Random failures: about one every %.0f minutes"), M) : FString(TEXT("Random failures: off")));
	}), [this]
	{
		// Off, every hour, every 30 minutes, every 10 minutes, then off again.
		if (AAircraftPawn* P = Plane())
		{
			P->RandomFailureMinutes = P->RandomFailureMinutes <= 0 ? 60.0 : P->RandomFailureMinutes > 30 ? 30.0 : P->RandomFailureMinutes > 10 ? 10.0 : 0.0;
		}
	}), 4);
	Add(B, Label(TAttribute<FText>::CreateLambda([this]
	{
		const AAircraftPawn* P = Plane();
		return Txt(P ? FString::Printf(TEXT("Brakes %.0f C left, %.0f C right%s"), P->GetBrakeC(0), P->GetBrakeC(1),
			P->IsFusePlugMelted(0) || P->IsFusePlugMelted(1) ? TEXT(", fuse plugs melted") : TEXT("")) : FString());
	}), 10, Dim), 4);
	return Panel(LOCTEXT("FailuresTitle", "Failures"), B);
}

TSharedRef<SWidget> SFlightPanels::MakeOptions()
{
	TSharedRef<SVerticalBox> B = SNew(SVerticalBox);
	Add(B, Label(LOCTEXT("Volume", "Volume"), 10, Dim), 2);
	Add(B, SNew(SBox).WidthOverride(300.0f)
		[
			SNew(SSlider)
			.IsFocusable(false)
			.MinValue(0.0f).MaxValue(2.0f)
			.Value_Lambda([this] { const AAircraftPawn* P = Plane(); return P ? P->GetVolume() : 1.0f; })
			.OnValueChanged_Lambda([this](float V) { if (AAircraftPawn* P = Plane()) { P->SetVolume(V); } })
		], 10);
	// The flight deck screens' brightness, the same setting as the 777's DISPLAY BRIGHT knob.
	Add(B, Label(TAttribute<FText>::CreateLambda([this]
	{
		const AAircraftPawn* P = Plane();
		return Txt(FString::Printf(TEXT("Display brightness %d of 5 (3 is normal)"), P ? FMath::RoundToInt(P->GetDisplayBrightness() * 5.f) : 3));
	}), 10, Dim), 2);
	Add(B, SNew(SBox).WidthOverride(300.0f)
		[
			SNew(SSlider)
			.IsFocusable(false)
			.MinValue(0.0f).MaxValue(1.0f).StepSize(0.2f)
			.Value_Lambda([this] { const AAircraftPawn* P = Plane(); return P ? P->GetDisplayBrightness() : 0.6f; })
			.OnValueChanged_Lambda([this](float V) { if (AAircraftPawn* P = Plane()) { P->SetDisplayBrightness(V); } })
		], 10);
	Add(B, Btn(TAttribute<FText>::CreateLambda([this]
	{
		const AAircraftPawn* P = Plane();
		return P && P->IsVsdShown() ? LOCTEXT("VsdOn", "Vertical situation display: on") : LOCTEXT("VsdOff", "Vertical situation display: off");
	}), [this] { if (AAircraftPawn* P = Plane()) { P->ToggleVsd(); } }), 10);
	// The day-night cycle: the clock runs with the sim rate unless frozen.
	auto Mode = [this]() { return World.IsValid() ? World->GetAuthGameMode<AFlightSimGameMode>() : nullptr; };
	Add(B, Row({
		Btn(TAttribute<FText>::CreateLambda([this, Mode]
		{
			const AFlightSimGameMode* M = Mode();
			const AAircraftPawn* P = Plane();
			const double H = M && P ? M->LocalSolarHours(P->FDM->AircraftState.Longitude) : -1.0;
			const FString Clock = H >= 0 ? FString::Printf(TEXT("%02d:%02d"), int32(H), int32(FMath::Fmod(H, 1.0) * 60.0)) : FString(TEXT("--:--"));
			return Txt(FString::Printf(TEXT("Time %s %s"), *Clock, M && M->IsTimeFrozen() ? TEXT("(frozen)") : TEXT("(running)")));
		}), [Mode] { if (AFlightSimGameMode* M = Mode()) { M->SetTimeFrozen(!M->IsTimeFrozen()); } }, 200.0f) }));
	Add(B, Row({
		Btn(TAttribute<FText>::CreateLambda([this] { const AAircraftPawn* P = Plane(); return Txt(P && P->IsPaused() ? TEXT("Resume") : TEXT("Pause")); }),
			[this] { if (AAircraftPawn* P = Plane()) { P->TogglePause(); } }, 90.0f),
		Btn(TAttribute<FText>::CreateLambda([this] { const AAircraftPawn* P = Plane(); return Txt(FString::Printf(TEXT("Sim rate %gx"), P ? P->GetSimRate() : 1.0)); }),
			[this] { if (AAircraftPawn* P = Plane()) { P->CycleSimRate(); } }, 120.0f) }));
	Add(B, Row({
		Btn(LOCTEXT("Keys", "Key list (H)"), [this] { if (AAircraftPawn* P = Plane()) { P->ToggleHelp(); } }, 120.0f),
		Btn(LOCTEXT("Menu", "Start menu (F10)"), [this] { OnMenu.ExecuteIfBound(); }, 150.0f) }));
	Add(B, Label(LOCTEXT("OptionsHelp", "Hold the right mouse button to look around, and use the wheel to zoom."), 10, Dim));
	return Panel(LOCTEXT("OptionsTitle", "Options"), B);
}


namespace
{
	/** The training scenarios: a setup and a failure or weather to practise against. */
	struct FScenario { const TCHAR* Name; const TCHAR* Brief; const TCHAR* Args; };
	const FScenario Scenarios[] = {
		{ TEXT("Engine failure after V1"), TEXT("737 from KSFO 28L. The left engine fails near V1; keep straight with rudder, climb at V2 and come back."),
			TEXT("-Aircraft=737 -Airport=KSFO -Runway=28L -Time=14 -Fail=ENG_FAIL_L -FailAfter=38") },
		{ TEXT("Rejected take-off"), TEXT("777 from KSFO 28L. An engine fire warning on the roll at about 100 kt; stop on the runway and pull the handle."),
			TEXT("-Aircraft=777 -Airport=KSFO -Runway=28L -Time=11 -Fail=FIRE_ENG_L -FailAfter=28") },
		{ TEXT("Gusty crosswind"), TEXT("737 on a 6 nm final to KSFO 28L with the wind 190 at 22 gusting 32. Crab, then kick it straight."),
			TEXT("-Aircraft=737 -Airport=KSFO -Runway=28L -Approach=6 -Wind=190/22 -Gust=32 -Turbulence=light") },
		{ TEXT("Low-visibility autoland"), TEXT("777 on a 10 nm final to KSFO 28L, 300 m visibility under an overcast at 200 ft. Arm APP and let it land."),
			TEXT("-Aircraft=777 -Airport=KSFO -Runway=28L -Approach=10 -Visibility=300 -Clouds=OVC002 -Time=6") },
		{ TEXT("Windshear on final"), TEXT("737 on an 8 nm final in gusty weather. A microburst at 1,000 ft; on WINDSHEAR go to full thrust and pitch up."),
			TEXT("-Aircraft=737 -Airport=KSFO -Runway=28L -Approach=8 -Wind=280/15 -Gust=25 -Windshear") },
		{ TEXT("TCAS resolution advisory"), TEXT("777 from KSFO 28L. Traffic comes head on in the climb; follow the RA and return to your clearance."),
			TEXT("-Aircraft=777 -Airport=KSFO -Runway=28L -Time=15 -TcasTest") },
		{ TEXT("Night visual in the C172"), TEXT("C172 on a 3 nm final to KSFO 28L at night with a gusty wind and light turbulence."),
			TEXT("-Aircraft=C172 -Airport=KSFO -Runway=28L -Approach=3 -Time=22 -Wind=250/12 -Gust=20 -Turbulence=light") },
	};
}

TSharedRef<SWidget> SFlightPanels::MakeSession()
{
	TSharedRef<SVerticalBox> B = SNew(SVerticalBox);
	auto Mode = [this]() { return World.IsValid() ? World->GetAuthGameMode<AFlightSimGameMode>() : nullptr; };
	const FString Saved = FPaths::ProjectSavedDir() / TEXT("Flights/Saved.flight");
	const FString Last = FPaths::ProjectSavedDir() / TEXT("Flights/Last.fsrec");
	// Save and carry on later.
	Add(B, Row({ Btn(LOCTEXT("SaveFlight", "Save flight"), [this]
		{
			FString Path;
			const AAircraftPawn* P = Plane();
			SessionNote = Txt(P && P->SaveFlight(Path) ? TEXT("Saved. Resume puts the aircraft back here.") : TEXT("Couldn't save the flight."));
		}),
		Btn(LOCTEXT("ResumeFlight", "Resume saved"), [this, Mode, Saved]
		{
			if (AFlightSimGameMode* M = Mode(); !M || !M->ResumeSavedFlight(Saved))
			{
				SessionNote = Txt(TEXT("No saved flight yet."));
			}
		}) }), 4);
	// The recorder and replay.
	Add(B, Row({ Btn(LOCTEXT("ReplayLast", "Replay last flight"), [this, Mode, Last]
		{
			FString Path;
			if (const AAircraftPawn* P = Plane())
			{
				P->WriteRecording(Path);
			}
			if (AFlightSimGameMode* M = Mode(); !M || !M->ReplayRecording(Last))
			{
				SessionNote = Txt(TEXT("Nothing recorded yet."));
			}
		}),
		Btn(LOCTEXT("ReplayBack", "-30 s"), [this] { if (AAircraftPawn* P = Plane()) { P->ReplaySeek(-30.0); } }, 60.0f),
		Btn(LOCTEXT("ReplayFwd", "+30 s"), [this] { if (AAircraftPawn* P = Plane()) { P->ReplaySeek(30.0); } }, 60.0f) }), 4);
	Add(B, Label(TAttribute<FText>::CreateLambda([this]
	{
		const AAircraftPawn* P = Plane();
		if (P && P->IsReplaying())
		{
			const int32 T = FMath::RoundToInt(P->GetReplayTime()), L = FMath::RoundToInt(P->GetReplayLength());
			return Txt(FString::Printf(TEXT("Replaying %d:%02d of %d:%02d. The sim rate keys speed it up; pause holds it."), T / 60, T % 60, L / 60, L % 60));
		}
		return SessionNote.IsEmpty() ? Txt(TEXT("The flight is recorded every half second and kept in Saved/Flights.")) : SessionNote;
	}), 10, Dim), 12);
	// The debrief, once landed and slowed down.
	Add(B, Label(LOCTEXT("DebriefHead", "Debrief"), 10, Dim), 2);
	Add(B, Label(TAttribute<FText>::CreateLambda([this]
	{
		const AAircraftPawn* P = Plane();
		if (!P || !P->IsDebriefReady())
		{
			return Txt(TEXT("After the landing, once below 30 kt."));
		}
		return Txt(FString::Join(P->GetDebrief(), TEXT("\n")));
	}), 10), 12);
	// The logbook.
	Add(B, Label(TAttribute<FText>::CreateLambda([]
	{
		double Hours = 0;
		const TArray<FString> Rows = AAircraftPawn::ReadLogbook(6, Hours);
		return Txt(FString::Printf(TEXT("Logbook, %.1f hours in all\n"), Hours) + (Rows.IsEmpty() ? FString(TEXT("No flights logged yet.")) : FString::Join(Rows, TEXT("\n"))));
	}), 9), 12);
	// Training scenarios.
	Add(B, Label(LOCTEXT("TrainingHead", "Training"), 10, Dim), 2);
	for (const FScenario& Sc : Scenarios)
	{
		Add(B, SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				Btn(Txt(Sc.Name), [Mode, Sc] { if (AFlightSimGameMode* M = Mode()) { M->FlyWith(FString(Sc.Args) + TEXT(" -Scenario=") + FString(Sc.Name).Replace(TEXT(" "), TEXT("_"))); } }, 170.0f)
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(6, 0, 0, 0).VAlign(VAlign_Center)
			[
				SNew(STextBlock).Text(Txt(Sc.Brief)).Font(Font(8)).ColorAndOpacity(Dim).AutoWrapText(true)
			], 3);
	}
	return Panel(LOCTEXT("SessionTitle", "Session"), B, 470.0f);
}

#undef LOCTEXT_NAMESPACE
