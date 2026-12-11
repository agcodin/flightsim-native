#include "StartMenu.h"

#include "GeoData.h"
#include "AircraftTypes.h"
#include "Widgets/Input/SButton.h"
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
	const FLinearColor Ink(0.85f, 0.92f, 1.0f), Dim(0.55f, 0.65f, 0.75f), Accent(0.35f, 0.9f, 1.0f);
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
	S.bLiveWeather = FParse::Param(Cmd, TEXT("LiveWeather"));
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
	A += bLiveWeather ? TEXT(" -LiveWeather") : TEXT("");
	A += bColdDark && Start == 1 ? TEXT(" -ColdDark") : TEXT("");
	return A;
}

FString FFlightSetup::Problem() const
{
	const FAirport* A = FAirportDatabase::Get().Find(Airport.TrimStartAndEnd().ToUpper());
	if (!A)
	{
		return FString::Printf(TEXT("There's no airport %s with a runway of 3,000 ft or more."), *Airport.ToUpper());
	}
	bool bRunway = false;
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

TSharedRef<SWidget> SFlightStartMenu::AircraftChoices()
{
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (const FAircraftType& T : FAircraftType::All())
	{
		const FString Id = T.Id;
		Row->AddSlot().AutoWidth().Padding(0, 0, 20, 0)
		[
			SNew(SCheckBox)
			.Style(FCoreStyle::Get(), "RadioButton")
			.IsChecked_Lambda([this, Id] { return FAircraftType::Find(Setup.Aircraft).Id == Id ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this, Id](ECheckBoxState) { Setup.Aircraft = Id; })
			[
				SNew(STextBlock).Text(FText::FromString(Id)).Font(Font(12)).ColorAndOpacity(Ink)
			]
		];
	}
	return Row;
}

TSharedRef<SWidget> SFlightStartMenu::StartChoice(int32 Which, const FText& Label, FString& Value, const FText& Hint)
{
	FString* Target = &Value;
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 6, 0)
		[
			SNew(SCheckBox)
			.Style(FCoreStyle::Get(), "RadioButton")
			.IsChecked_Lambda([this, Which] { return Setup.Start == Which ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this, Which](ECheckBoxState) { Setup.Start = Which; })
			[
				SNew(STextBlock).Text(Label).Font(Font(12)).ColorAndOpacity(Ink)
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(80.0f)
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
	/** The airports flown so far, with OpenStreetMap gate data cached, and each one's usual runway. */
	struct FMenuAirport { const TCHAR* Icao; const TCHAR* Runway; };
	const FMenuAirport MenuAirports[] = { { TEXT("KSFO"), TEXT("28L") }, { TEXT("KJFK"), TEXT("31L") }, { TEXT("KOAK"), TEXT("30") }, { TEXT("KSJC"), TEXT("30L") } };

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
		const FMenuAirport* Known = Algo::FindByPredicate(MenuAirports, [&](const FMenuAirport& M) { return Icao == M.Icao; });
		Setup.Runway = Known ? Known->Runway : RunwayItems.Num() ? *RunwayItems[0] : FString();
	}
	// The gates from the airport's cached OpenStreetMap stands (fetched the first time it is flown).
	GateItems.Reset();
	GateCodes.Reset();
	FString Json;
	if (FFileHelper::LoadFileToString(Json, *(FPaths::ProjectSavedDir() / TEXT("OsmCache") / (Icao + TEXT(".stands.json")))))
	{
		for (const FStand& S : FAirport::ParseStands(Json))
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
	for (const FMenuAirport& M : MenuAirports)
	{
		AirportItems.Add(MakeShared<FString>(M.Icao));
	}
	LoadAirport();
	auto Check = [this](const FText& Label, bool* Flag)
	{
		return SNew(SCheckBox)
			.IsChecked_Lambda([Flag] { return *Flag ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([Flag](ECheckBoxState S) { *Flag = S == ECheckBoxState::Checked; })
			[
				SNew(STextBlock).Text(Label).Font(Font(12)).ColorAndOpacity(Ink)
			];
	};
	auto Heading = [](const FText& T)
	{
		return SNew(STextBlock).Text(T).Font(Font(13, true)).ColorAndOpacity(Accent);
	};

	ChildSlot
	.HAlign(HAlign_Center)
	.VAlign(VAlign_Center)
	[
		SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(FLinearColor(0.02f, 0.03f, 0.05f, 0.92f))
		.Padding(28.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
			[
				SNew(STextBlock).Text(LOCTEXT("Title", "FlightSim")).Font(Font(26, true)).ColorAndOpacity(Ink)
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6) [ Heading(LOCTEXT("AircraftHeading", "Aircraft")) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4) [ AircraftChoices() ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 18)
			[
				SNew(STextBlock).Text_Lambda([this]
				{
					const FAircraftType& T = FAircraftType::Find(Setup.Aircraft);
					return FText::FromString(T.Name + TEXT(", ") + T.Engines);
				}).Font(Font(12)).ColorAndOpacity(Dim)
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6) [ Heading(LOCTEXT("Where", "Where")) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 16, 0)
				[
					Dropdown(LOCTEXT("Airport", "Airport"), AirportItems, Setup.Airport, [](const FString& S) { return S; }, 110.0f, nullptr, [this] { LoadAirport(); })
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 16, 0)
				[
					Dropdown(LOCTEXT("RunwayLabel", "Runway"), RunwayItems, Setup.Runway, [](const FString& S) { return S; }, 90.0f, &RunwayCombo)
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					Dropdown(LOCTEXT("GateLabel", "Gate (L wide body, S narrow body)"), GateItems, Setup.Gate, [this](const FString& S) { return GateLabel(S); }, 230.0f, &GateCombo,
						[this] { Setup.Start = 1; })
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 20, 0)
				[
					SNew(SCheckBox)
					.Style(FCoreStyle::Get(), "RadioButton")
					.IsChecked_Lambda([this] { return Setup.Start == 0 ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
					.OnCheckStateChanged_Lambda([this](ECheckBoxState) { Setup.Start = 0; })
					[
						SNew(STextBlock).Text(LOCTEXT("OnRunway", "On the runway")).Font(Font(12)).ColorAndOpacity(Ink)
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 20, 0)
				[
					SNew(SCheckBox)
					.Style(FCoreStyle::Get(), "RadioButton")
					.IsChecked_Lambda([this] { return Setup.Start == 1 ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
					.OnCheckStateChanged_Lambda([this](ECheckBoxState) { Setup.Start = 1; })
					[
						SNew(STextBlock).Text_Lambda([this] { return FText::FromString(TEXT("At gate ") + GateLabel(Setup.Gate)); }).Font(Font(12)).ColorAndOpacity(Ink)
					]
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					StartChoice(2, LOCTEXT("OnFinal", "On final, nm"), Setup.FinalNm, LOCTEXT("FinalHint", "5"))
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6) [ Heading(LOCTEXT("When", "Time and weather")) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 16, 0)
				[
					Field(LOCTEXT("Time", "Time (hours)"), Setup.Time, LOCTEXT("TimeHint", "now"), 90.0f)
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 16, 0)
				[
					Field(LOCTEXT("Wind", "Wind (from/kt)"), Setup.Wind, LOCTEXT("WindHint", "calm"), 110.0f)
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 16, 0)
				[
					Field(LOCTEXT("Gust", "Gusts to (kt)"), Setup.Gust, LOCTEXT("GustHint", "none"), 90.0f)
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 16, 0)
				[
					Field(LOCTEXT("Clouds", "Clouds"), Setup.Clouds, LOCTEXT("CloudsHint", "BKN015"), 100.0f)
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 16, 0)
				[
					Field(LOCTEXT("Visibility", "Visibility (m)"), Setup.Visibility, LOCTEXT("VisHint", "10 sm"), 100.0f)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(0, 0, 0, 4)
				[
					Check(LOCTEXT("LiveWeather", "Live weather (METAR)"), &Setup.bLiveWeather)
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6) [ Heading(LOCTEXT("Plan", "Flight plan")) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 16, 0)
				[
					Field(LOCTEXT("Route", "Route (N for LNAV, J for VNAV)"), Setup.Route, LOCTEXT("RouteHint", "SAU@8000+PYE+OAK@4000+KOAK"), 380.0f)
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					Field(LOCTEXT("Cruise", "Cruise"), Setup.Cruise, LOCTEXT("CruiseHint", "FL350"), 90.0f)
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 18)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 24, 0) [ Check(LOCTEXT("Traffic", "AI traffic"), &Setup.bTraffic) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 24, 0) [ Check(LOCTEXT("ColdDark", "Cold and dark (777 at a gate)"), &Setup.bColdDark) ]
				+ SHorizontalBox::Slot().AutoWidth() [ Check(LOCTEXT("Parked", "Parked airliners"), &Setup.bParked) ]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
			[
				SNew(STextBlock)
				.Text_Lambda([this] { return Error; })
				.Font(Font(11))
				.ColorAndOpacity(FLinearColor(1.0f, 0.55f, 0.3f))
				.AutoWrapText(true)
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
			[
				SNew(SBox).WidthOverride(160.0f).HeightOverride(40.0f)
				[
					SNew(SButton)
					.HAlign(HAlign_Center)
					.VAlign(VAlign_Center)
					.OnClicked(this, &SFlightStartMenu::Fly)
					[
						SNew(STextBlock).Text(LOCTEXT("Fly", "Fly")).Font(Font(15, true))
					]
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 14, 0, 0)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("Keys", "In flight, H lists the keys and C calls ATC. F10 comes back here."))
				.Font(Font(10))
				.ColorAndOpacity(Dim)
			]
		]
	];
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
