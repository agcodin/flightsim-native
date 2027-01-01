#include "StartMenu.h"
#include "FlightWeather.h"

#include "GeoData.h"
#include "AircraftTypes.h"
#include "Widgets/Input/SButton.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Widgets/Input/SCheckBox.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Algo/Find.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "FlightStartMenu"

namespace
{
	FSlateFontInfo Font(int32 Size, bool bBold = false)
	{
		return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size);
	}
	/** A flat rounded button whose colour comes from ButtonColorAndOpacity: a little brighter on hover, darker pressed. */
	const FButtonStyle& FlatButton()
	{
		static const FButtonStyle Style = []
		{
			FButtonStyle B;
			B.SetNormal(FSlateRoundedBoxBrush(FLinearColor(0.82f, 0.82f, 0.82f), 5.0f));
			B.SetHovered(FSlateRoundedBoxBrush(FLinearColor::White, 5.0f));
			B.SetPressed(FSlateRoundedBoxBrush(FLinearColor(0.65f, 0.65f, 0.65f), 5.0f));
			B.SetDisabled(FSlateRoundedBoxBrush(FLinearColor(0.4f, 0.4f, 0.4f, 0.5f), 5.0f));
			B.SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));
			return B;
		}();
		return Style;
	}
	const FLinearColor Ink(0.88f, 0.93f, 1.0f), Dim(0.55f, 0.63f, 0.72f), Accent(0.3f, 0.82f, 1.0f), CardColor(0.045f, 0.06f, 0.08f, 1.0f),
		SelectedColor(0.02f, 0.22f, 0.55f), IdleColor(0.03f, 0.04f, 0.055f);
}

FFlightSetup FFlightSetup::FromCommandLine(const TCHAR* Cmd)
{
	FFlightSetup S;
	FParse::Value(Cmd, TEXT("Aircraft="), S.Aircraft);
	FParse::Value(Cmd, TEXT("Airport="), S.Airport);
	if (FParse::Value(Cmd, TEXT("Gate="), S.Gate))
	{
		S.Start = 1;
	}
	else if (FParse::Value(Cmd, TEXT("Approach="), S.FinalNm))
	{
		S.Start = 2;
	}
	FParse::Value(Cmd, TEXT("Runway="), S.Runway);
	FParse::Value(Cmd, TEXT("Time="), S.Time);
	FParse::Value(Cmd, TEXT("Wind="), S.Wind);
	FParse::Value(Cmd, TEXT("Gust="), S.Gust);
	FParse::Value(Cmd, TEXT("Clouds="), S.Clouds);
	FParse::Value(Cmd, TEXT("Visibility="), S.Visibility);
	FParse::Value(Cmd, TEXT("Route="), S.Route, /*bShouldStopOnSeparator=*/false);
	FParse::Value(Cmd, TEXT("Cruise="), S.Cruise);
	S.bTraffic = !FParse::Param(Cmd, TEXT("NoTraffic"));
	S.bParked = !FParse::Param(Cmd, TEXT("NoParked"));
	FParse::Value(Cmd, TEXT("Weather="), S.Weather);
	S.Weather = FParse::Param(Cmd, TEXT("LiveWeather")) ? FString(TEXT("LIVE")) : S.Weather.ToUpper();
	S.bColdDark = FParse::Param(Cmd, TEXT("ColdDark"));
	return S;
}

FString FFlightSetup::ToArgs() const
{
	FString A = FString::Printf(TEXT(" -Aircraft=%s -Airport=%s -Runway=%s"), *FAircraftType::Find(Aircraft).Id,
		*Airport.TrimStartAndEnd().ToUpper(), *Runway.TrimStartAndEnd().ToUpper());
	if (Start == 1)
	{
		A += TEXT(" -Gate=") + Gate.TrimStartAndEnd().ToUpper();
	}
	else if (Start == 2)
	{
		A += TEXT(" -Approach=") + FinalNm.TrimStartAndEnd();
	}
	auto Add = [&](const TCHAR* Flag, const FString& V)
	{
		const FString T = V.TrimStartAndEnd().Replace(TEXT(" "), TEXT(""));
		if (!T.IsEmpty())
		{
			A += FString::Printf(TEXT(" -%s=%s"), Flag, *T);
		}
	};
	Add(TEXT("Time"), Time.TrimStartAndEnd().IsEmpty() ? FString(TEXT("now")) : Time);   // blank: the real time there
	Add(TEXT("Wind"), Wind);
	Add(TEXT("Gust"), Gust);
	Add(TEXT("Clouds"), Clouds.ToUpper());
	Add(TEXT("Visibility"), Visibility);
	Add(TEXT("Route"), Route.ToUpper());
	Add(TEXT("Cruise"), Cruise.ToUpper());
	A += bTraffic ? TEXT("") : TEXT(" -NoTraffic");
	A += bParked ? TEXT("") : TEXT(" -NoParked");
	A += Weather == TEXT("LIVE") ? FString(TEXT(" -LiveWeather")) : TEXT(" -Weather=") + Weather;
	A += bColdDark && Start == 1 && FAircraftType::Find(Aircraft).Id == TEXT("777") ? TEXT(" -ColdDark") : TEXT("");
	return A;
}

FString FFlightSetup::Problem() const
{
	const FAirport* A = FAirportDatabase::Get().Find(Airport.TrimStartAndEnd().ToUpper());
	if (!A)
	{
		return FString::Printf(TEXT("There's no airport %s with a runway of 3,000 ft or more."), *Airport.ToUpper());
	}
	bool bRunway = Runway.TrimStartAndEnd().Equals(TEXT("AUTO"), ESearchCase::IgnoreCase);
	for (const FRunway& R : A->Runways)
	{
		bRunway |= R.Ends[0].Ident.Equals(Runway.TrimStartAndEnd(), ESearchCase::IgnoreCase) || R.Ends[1].Ident.Equals(Runway.TrimStartAndEnd(), ESearchCase::IgnoreCase);
	}
	if (!bRunway)
	{
		FString Names;
		for (const FRunway& R : A->Runways)
		{
			Names += (Names.IsEmpty() ? TEXT("") : TEXT(", ")) + R.Ends[0].Ident + TEXT(", ") + R.Ends[1].Ident;
		}
		return FString::Printf(TEXT("%s has no runway %s. It has %s."), *A->Icao, *Runway.ToUpper(), *Names);
	}
	if (Start == 2 && (FCString::Atod(*FinalNm) < 1.0 || FCString::Atod(*FinalNm) > 20.0))
	{
		return TEXT("Start between 1 and 20 nm out on final.");
	}
	const FString TimeText = Time.TrimStartAndEnd();
	const double Hour = FCString::Atod(*TimeText);
	if (!TimeText.IsEmpty() && !TimeText.Equals(TEXT("now"), ESearchCase::IgnoreCase) && (!TimeText.IsNumeric() || Hour < 0.0 || Hour >= 24.0))
	{
		return TEXT("The time is in hours from 0 to 23.9, local solar time, or now.");
	}
	return FString();
}

TSharedRef<SWidget> SFlightStartMenu::Field(const FText& Label, FString& Value, const FText& Hint, float Width)
{
	FString* Target = &Value;
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 2)
		[
			SNew(STextBlock).Text(Label).Font(Font(10)).ColorAndOpacity(Dim)
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox).WidthOverride(Width)
			[
				SNew(SEditableTextBox)
				.Text(FText::FromString(Value))
				.HintText(Hint)
				.Font(Font(12))
				.OnTextChanged_Lambda([Target](const FText& T) { *Target = T.ToString(); })
			]
		];
}

namespace
{
	/** The airports flown so far, with OpenStreetMap gate data cached. */
	const TCHAR* const MenuAirports[] = { TEXT("KSFO"), TEXT("KJFK"), TEXT("KOAK"), TEXT("KSJC") };

	/** Gate refs in reading order: by their letters, then by number, so A2 comes before A10. */
	bool GateBefore(const FString& A, const FString& B)
	{
		auto Split = [](const FString& S, FString& Head, int32& Num, FString& Tail)
		{
			int32 I = 0;
			while (I < S.Len() && !FChar::IsDigit(S[I])) { ++I; }
			int32 J = I;
			while (J < S.Len() && FChar::IsDigit(S[J])) { ++J; }
			Head = S.Left(I);
			Num = J > I ? FCString::Atoi(*S.Mid(I, J - I)) : -1;
			Tail = S.Mid(J);
		};
		FString Ha, Ta, Hb, Tb;
		int32 Na, Nb;
		Split(A, Ha, Na, Ta);
		Split(B, Hb, Nb, Tb);
		return Ha != Hb ? Ha < Hb : Na != Nb ? Na < Nb : Ta < Tb;
	}
}

FString SFlightStartMenu::GateLabel(const FString& Ref) const
{
	const TCHAR* Code = GateCodes.Find(Ref);
	if (!Code)
	{
		return Ref;
	}
	// Code D, E and F stands take wide bodies like the 777; A and C take the 737 and A320.
	return Ref + (*Code >= 'D' ? TEXT("   L") : TEXT("   S"));
}

void SFlightStartMenu::LoadAirport()
{
	const FString Icao = Setup.Airport.TrimStartAndEnd().ToUpper();
	RunwayItems.Reset();
	RunwayItems.Add(MakeShared<FString>(TEXT("AUTO")));
	if (const FAirport* A = FAirportDatabase::Get().Find(Icao))
	{
		for (const FRunway& R : A->Runways)
		{
			RunwayItems.Add(MakeShared<FString>(R.Ends[0].Ident));
			RunwayItems.Add(MakeShared<FString>(R.Ends[1].Ident));
		}
	}
	if (!RunwayItems.ContainsByPredicate([&](const TSharedPtr<FString>& R) { return R->Equals(Setup.Runway, ESearchCase::IgnoreCase); }))
	{
		Setup.Runway = TEXT("AUTO");
	}
	// The gates from the airport's cached OpenStreetMap stands (fetched the first time it is flown).
	GateItems.Reset();
	GateCodes.Reset();
	FString Json;
	if (FFileHelper::LoadFileToString(Json, *(FPaths::ProjectSavedDir() / TEXT("OsmCache") / (Icao + TEXT(".stands.json")))))
	{
		int32 Unfaced = 0;
		TArray<FStand> Stands = FAirport::ParseStands(Json, nullptr, &Unfaced);
		if (FString Ground; Unfaced > 0 && FFileHelper::LoadFileToString(Ground, *(FPaths::ProjectSavedDir() / TEXT("OsmCache") / (Icao + TEXT(".v2.json")))))
		{
			TArray<FPavement> Pavements = FAirport::ParseOverpass(Ground, 15.0);
			Stands = FAirport::ParseStands(Json, &Pavements);
		}
		for (const FStand& S : Stands)
		{
			if (!S.Ref.IsEmpty() && !GateCodes.Contains(S.Ref))
			{
				GateCodes.Add(S.Ref, S.Code);
				GateItems.Add(MakeShared<FString>(S.Ref));
			}
		}
	}
	GateItems.Sort([](const TSharedPtr<FString>& A, const TSharedPtr<FString>& B) { return GateBefore(*A, *B); });
	int32 Large = 0;
	for (const TPair<FString, TCHAR>& G : GateCodes)
	{
		Large += G.Value >= 'D';
	}
	UE_LOG(LogTemp, Log, TEXT("Menu: %s has %d runway ends and %d gates (%d L, %d S), first %s, last %s"), *Icao, RunwayItems.Num(), GateItems.Num(), Large, GateItems.Num() - Large,
		GateItems.Num() ? **GateItems[0] : TEXT("-"), GateItems.Num() ? **GateItems.Last() : TEXT("-"));
	if (!GateCodes.Contains(Setup.Gate) && GateItems.Num())
	{
		// The first gate that fits the aircraft: a big one for the 777, a small one for the rest.
		const bool bWide = FAircraftType::Find(Setup.Aircraft).Id == TEXT("777");
		const TSharedPtr<FString>* Fit = GateItems.FindByPredicate([&](const TSharedPtr<FString>& G) { return (GateCodes[*G] >= 'D') == bWide; });
		Setup.Gate = Fit ? **Fit : *GateItems[0];
	}
	for (const TSharedPtr<SComboBox<TSharedPtr<FString>>>& C : { RunwayCombo, GateCombo })
	{
		if (C)
		{
			C->RefreshOptions();
		}
	}
}

TSharedRef<SWidget> SFlightStartMenu::Dropdown(const FText& Label, TArray<TSharedPtr<FString>>& Items, FString& Value, TFunction<FString(const FString&)> Show,
	float Width, TSharedPtr<SComboBox<TSharedPtr<FString>>>* Out, TFunction<void()> OnPicked)
{
	FString* Target = &Value;
	TSharedRef<SComboBox<TSharedPtr<FString>>> Combo = SNew(SComboBox<TSharedPtr<FString>>)
		.OptionsSource(&Items)
		.MaxListHeight(320.0f)
		.OnGenerateWidget_Lambda([Show](TSharedPtr<FString> It) { return SNew(STextBlock).Text(FText::FromString(Show(*It))).Font(Font(12)); })
		.OnSelectionChanged_Lambda([Target, OnPicked](TSharedPtr<FString> It, ESelectInfo::Type)
		{
			if (It)
			{
				*Target = *It;
				if (OnPicked)
				{
					OnPicked();
				}
			}
		})
		[
			SNew(STextBlock).Text_Lambda([Target, Show] { return FText::FromString(Target->IsEmpty() ? FString(TEXT("(none)")) : Show(*Target)); }).Font(Font(12))
		];
	if (Out)
	{
		*Out = Combo;
	}
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 2)
		[
			SNew(STextBlock).Text(Label).Font(Font(10)).ColorAndOpacity(Dim)
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox).WidthOverride(Width) [ Combo ]
		];
}

void SFlightStartMenu::Construct(const FArguments& InArgs)
{
	Setup = InArgs._Setup;
	OnFly = InArgs._OnFly;
	for (const TCHAR* M : MenuAirports)
	{
		AirportItems.Add(MakeShared<FString>(M));
	}
	for (const TCHAR* K : FlightWeather::Kinds)
	{
		WeatherItems.Add(MakeShared<FString>(K));
	}
	LoadAirport();
	auto Check = [](const FText& Label, bool* Flag)
	{
		return SNew(SCheckBox)
			.IsChecked_Lambda([Flag] { return *Flag ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([Flag](ECheckBoxState S) { *Flag = S == ECheckBoxState::Checked; })
			[
				SNew(STextBlock).Text(Label).Font(Font(12)).ColorAndOpacity(Ink)
			];
	};
	// A section: a heading over its own darker card.
	auto Card = [](const FText& Title, const TSharedRef<SWidget>& Body)
	{
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(2, 0, 0, 6)
			[
				SNew(STextBlock).Text(Title).Font(Font(11, true)).ColorAndOpacity(Accent)
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBorder)
				.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(CardColor)
				.Padding(FMargin(16, 12))
				[ Body ]
			];
	};
	// Where to start, as one row of buttons: the runway, a gate ready to go, a gate cold and dark
	// (the 777 only, the one aircraft whose systems are modelled) or out on final.
	auto Segment = [this](const FText& Label, int32 Start, bool bCold)
	{
		return SNew(SBox).HeightOverride(34.0f)
			[
				SNew(SButton)
				.ButtonStyle(&FlatButton())
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				.ContentPadding(FMargin(14, 0))
				.IsEnabled_Lambda([this, bCold] { return !bCold || HasSystems(); })
				.ButtonColorAndOpacity_Lambda([this, Start, bCold]
				{
					const bool bOn = Setup.Start == Start && (Start != 1 || (Setup.bColdDark && HasSystems()) == bCold);
					return FSlateColor(bOn ? SelectedColor : IdleColor);
				})
				.OnClicked_Lambda([this, Start, bCold] { Setup.Start = Start; Setup.bColdDark = bCold; return FReply::Handled(); })
				[
					SNew(STextBlock).Text(Label).Font(Font(11, true)).ColorAndOpacity(FLinearColor::White)
				]
			];
	};

	TSharedRef<SVerticalBox> Aircraft = SNew(SVerticalBox);
	for (const FAircraftType& T : FAircraftType::All())
	{
		const FString Id = T.Id;
		Aircraft->AddSlot().AutoHeight().Padding(0, 0, 0, 8)
		[
			SNew(SButton)
			.ButtonStyle(&FlatButton())
			.ContentPadding(FMargin(14, 10))
			.ButtonColorAndOpacity_Lambda([this, Id]
			{
				return FSlateColor(FAircraftType::Find(Setup.Aircraft).Id == Id ? SelectedColor : IdleColor);
			})
			.OnClicked_Lambda([this, Id]
			{
				Setup.Aircraft = Id;
				if (!HasSystems())
				{
					Setup.bColdDark = false;
				}
				return FReply::Handled();
			})
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Text(FText::FromString(T.Name)).Font(Font(14, true)).ColorAndOpacity(FLinearColor::White)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0)
				[
					SNew(STextBlock).Text(FText::FromString(T.Engines))
					.Font(Font(10)).ColorAndOpacity(FLinearColor(0.8f, 0.86f, 0.92f))
				]
			]
		];
	}

	const TSharedRef<SWidget> Where = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 14, 0)
			[
				Dropdown(LOCTEXT("Airport", "Airport"), AirportItems, Setup.Airport, [](const FString& S) { return S; }, 120.0f, nullptr, [this] { LoadAirport(); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 14, 0)
			[
				Dropdown(LOCTEXT("RunwayLabel", "Runway"), RunwayItems, Setup.Runway, [](const FString& S) { return S == TEXT("AUTO") ? FString(TEXT("Any")) : S; }, 110.0f, &RunwayCombo)
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				Dropdown(LOCTEXT("GateLabel", "Gate   (L wide body, S narrow body)"), GateItems, Setup.Gate, [this](const FString& S) { return GateLabel(S); }, 250.0f, &GateCombo,
					[this] { Setup.Start = 1; })
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
		[
			SNew(STextBlock).Text(LOCTEXT("StartAt", "Start")).Font(Font(10)).ColorAndOpacity(Dim)
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0) [ Segment(LOCTEXT("OnRunway", "On the runway"), 0, false) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0) [ Segment(LOCTEXT("AtGate", "At the gate"), 1, false) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0) [ Segment(LOCTEXT("ColdDark", "Gate, cold and dark"), 1, true) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0) [ Segment(LOCTEXT("OnFinal", "On final"), 2, false) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(56.0f).Visibility_Lambda([this] { return Setup.Start == 2 ? EVisibility::Visible : EVisibility::Hidden; })
				[
					SNew(SEditableTextBox)
					.Text(FText::FromString(Setup.FinalNm))
					.HintText(LOCTEXT("FinalHint", "5"))
					.Font(Font(12))
					.OnTextChanged_Lambda([this](const FText& T) { Setup.FinalNm = T.ToString(); })
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6, 0, 0, 0)
			[
				SNew(STextBlock).Text(LOCTEXT("Nm", "nm out")).Font(Font(11)).ColorAndOpacity(Dim)
				.Visibility_Lambda([this] { return Setup.Start == 2 ? EVisibility::Visible : EVisibility::Hidden; })
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
		[
			SNew(STextBlock)
			.Text_Lambda([this]
			{
				return Setup.Start == 1 && Setup.bColdDark && HasSystems()
					? LOCTEXT("ColdNote", "Every switch starts off, with ground power plugged in. A checklist on screen walks you through the start.")
					: Setup.Start == 1 ? FText::FromString(TEXT("Engines running at gate ") + GateLabel(Setup.Gate) + TEXT(", ready for pushback."))
					: Setup.Start == 2 ? LOCTEXT("FinalNote", "Configured for landing, on the extended centre line.")
					: LOCTEXT("RunwayNote", "Lined up on the runway, ready for takeoff.");
			})
			.Font(Font(10)).ColorAndOpacity(Dim).AutoWrapText(true)
		];

	const TSharedRef<SWidget> Weather = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 14, 0) [ Field(LOCTEXT("Time", "Local time (hours)"), Setup.Time, LOCTEXT("TimeHint", "now"), 120.0f) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 14, 0) [ Field(LOCTEXT("Wind", "Wind (from/kt)"), Setup.Wind, LOCTEXT("WindHint", "calm"), 110.0f) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 14, 0) [ Field(LOCTEXT("Gust", "Gusts to (kt)"), Setup.Gust, LOCTEXT("GustHint", "none"), 90.0f) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 14, 0) [ Field(LOCTEXT("Clouds", "Clouds"), Setup.Clouds, LOCTEXT("CloudsHint", "BKN015"), 100.0f) ]
			+ SHorizontalBox::Slot().AutoWidth() [ Field(LOCTEXT("Visibility", "Visibility (m)"), Setup.Visibility, LOCTEXT("VisHint", "10 sm"), 100.0f) ]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			Dropdown(LOCTEXT("WeatherKind", "Weather   (fills whatever is left blank above)"), WeatherItems, Setup.Weather, [](const FString& S) { return FlightWeather::Label(S); }, 250.0f)
		];

	const TSharedRef<SWidget> Plan = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 14, 0)
			[
				Field(LOCTEXT("Route", "Route   (N flies it with LNAV, J adds VNAV)"), Setup.Route, LOCTEXT("RouteHint", "SAU@8000+PYE+OAK@4000+KOAK"), 430.0f)
			]
			+ SHorizontalBox::Slot().AutoWidth() [ Field(LOCTEXT("Cruise", "Cruise"), Setup.Cruise, LOCTEXT("CruiseHint", "FL350"), 100.0f) ]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 28, 0) [ Check(LOCTEXT("Traffic", "AI traffic"), &Setup.bTraffic) ]
			+ SHorizontalBox::Slot().AutoWidth() [ Check(LOCTEXT("Parked", "Parked airliners at the gates"), &Setup.bParked) ]
		];

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(FLinearColor(0.008f, 0.012f, 0.02f, 0.82f))
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor(0.025f, 0.035f, 0.05f, 0.98f))
			.Padding(FMargin(32, 26))
			[
				SNew(SVerticalBox)
				// Title bar.
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 20)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)
					[
						SNew(STextBlock).Text(LOCTEXT("Title", "FLIGHTSIM")).Font(Font(28, true)).ColorAndOpacity(FLinearColor::White)
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Bottom).Padding(16, 0, 0, 5)
					[
						SNew(STextBlock).Text(LOCTEXT("Subtitle", "Plan your flight")).Font(Font(13)).ColorAndOpacity(Dim)
					]
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					// The aircraft down the left.
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 24, 0)
					[
						SNew(SBox).WidthOverride(270.0f)
						[
							Card(LOCTEXT("AircraftHeading", "AIRCRAFT"), Aircraft)
						]
					]
					// Everything else on the right.
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SBox).WidthOverride(620.0f)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16) [ Card(LOCTEXT("Where", "DEPARTURE"), Where) ]
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16) [ Card(LOCTEXT("When", "TIME AND WEATHER"), Weather) ]
							+ SVerticalBox::Slot().AutoHeight() [ Card(LOCTEXT("Plan", "FLIGHT PLAN AND TRAFFIC"), Plan) ]
						]
					]
				]
				// The bottom bar: a problem with the setup, the keys, and Fly.
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 22, 0, 0)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(0, 0, 20, 0)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(STextBlock)
							.Text_Lambda([this] { return Error; })
							.Font(Font(12, true))
							.ColorAndOpacity(FLinearColor(1.0f, 0.55f, 0.3f))
							.AutoWrapText(true)
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("Keys", "In flight, H lists the keys, C calls ATC and F10 comes back here."))
							.Font(Font(10))
							.ColorAndOpacity(Dim)
						]
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SBox).WidthOverride(200.0f).HeightOverride(52.0f)
						[
							SNew(SButton)
							.ButtonStyle(&FlatButton())
							.HAlign(HAlign_Center)
							.VAlign(VAlign_Center)
							.ButtonColorAndOpacity(FLinearColor(0.02f, 0.3f, 0.8f))
							.OnClicked(this, &SFlightStartMenu::Fly)
							[
								SNew(STextBlock).Text(LOCTEXT("Fly", "FLY")).Font(Font(18, true)).ColorAndOpacity(FLinearColor::White)
							]
						]
					]
				]
			]
		]
	];
}

bool SFlightStartMenu::HasSystems() const
{
	return FAircraftType::Find(Setup.Aircraft).Id == TEXT("777");
}

FReply SFlightStartMenu::Fly()
{
	const FString Problem = Setup.Problem();
	Error = FText::FromString(Problem);
	if (Problem.IsEmpty())
	{
		OnFly.ExecuteIfBound(Setup);
	}
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
