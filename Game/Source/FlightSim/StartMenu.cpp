#include "StartMenu.h"

#include "GeoData.h"
#include "AircraftTypes.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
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

void SFlightStartMenu::Construct(const FArguments& InArgs)
{
	Setup = InArgs._Setup;
	OnFly = InArgs._OnFly;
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
					Field(LOCTEXT("Airport", "Airport (ICAO)"), Setup.Airport, LOCTEXT("AirportHint", "KSFO"), 110.0f)
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					Field(LOCTEXT("RunwayLabel", "Runway"), Setup.Runway, LOCTEXT("RunwayHint", "28L"), 80.0f)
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
					StartChoice(1, LOCTEXT("AtGate", "At gate"), Setup.Gate, LOCTEXT("GateHint", "B12"))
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
