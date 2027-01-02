#include "StartMenu.h"

#include "AircraftTypes.h"
#include "Algo/Find.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "FlightWeather.h"
#include "GeoData.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "MenuMap.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Widgets/Colors/SComplexGradient.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBackgroundBlur.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "FlightStartMenu"

namespace
{
	FSlateFontInfo Font(int32 Size, bool bBold = false)
	{
		return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size);
	}
	const FLinearColor Ink(0.90f, 0.94f, 1.0f), Dim(0.47f, 0.55f, 0.65f), Accent(0.04f, 0.33f, 0.95f), Warn(1.0f, 0.45f, 0.18f),
		PanelColor(0.007f, 0.011f, 0.019f, 0.80f), CardColor(0.055f, 0.075f, 0.105f, 0.75f), BoxColor(0.022f, 0.031f, 0.046f, 1.0f), Edge(0.16f, 0.21f, 0.28f, 0.6f);

	/** A flat rounded button whose colour comes from ButtonColorAndOpacity: a little brighter on hover, darker pressed. */
	const FButtonStyle& FlatButton()
	{
		static const FButtonStyle Style = []
		{
			FButtonStyle B;
			B.SetNormal(FSlateRoundedBoxBrush(FLinearColor(0.82f, 0.82f, 0.82f), 7.0f));
			B.SetHovered(FSlateRoundedBoxBrush(FLinearColor(1.25f, 1.25f, 1.25f), 7.0f));
			B.SetPressed(FSlateRoundedBoxBrush(FLinearColor(0.65f, 0.65f, 0.65f), 7.0f));
			B.SetDisabled(FSlateRoundedBoxBrush(FLinearColor(0.5f, 0.5f, 0.5f, 0.35f), 7.0f));
			B.SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));
			return B;
		}();
		return Style;
	}
	const FSlateBrush* Rounded()
	{
		static const FSlateRoundedBoxBrush B(FLinearColor::White, 9.0f);
		return &B;
	}
	const FEditableTextBoxStyle& TextBoxStyle()
	{
		static const FEditableTextBoxStyle Style = []
		{
			FEditableTextBoxStyle T = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
			T.SetBackgroundImageNormal(FSlateRoundedBoxBrush(BoxColor, 6.0f, Edge, 1.0f));
			T.SetBackgroundImageHovered(FSlateRoundedBoxBrush(BoxColor, 6.0f, FLinearColor(0.3f, 0.4f, 0.55f), 1.0f));
			T.SetBackgroundImageFocused(FSlateRoundedBoxBrush(BoxColor, 6.0f, FLinearColor(0.1f, 0.45f, 1.0f), 1.0f));
			T.SetForegroundColor(Ink);
			T.SetFocusedForegroundColor(Ink);
			T.SetPadding(FMargin(10, 7));
			return T;
		}();
		return Style;
	}
	const FComboButtonStyle& ComboStyle()
	{
		static const FComboButtonStyle Style = []
		{
			FComboButtonStyle C = FCoreStyle::Get().GetWidgetStyle<FComboButtonStyle>("ComboButton");
			FButtonStyle B = C.ButtonStyle;
			B.SetNormal(FSlateRoundedBoxBrush(BoxColor, 6.0f, Edge, 1.0f));
			B.SetHovered(FSlateRoundedBoxBrush(FLinearColor(0.035f, 0.05f, 0.075f), 6.0f, FLinearColor(0.3f, 0.4f, 0.55f), 1.0f));
			B.SetPressed(FSlateRoundedBoxBrush(BoxColor, 6.0f, FLinearColor(0.1f, 0.45f, 1.0f), 1.0f));
			B.SetDisabled(FSlateRoundedBoxBrush(FLinearColor(0.02f, 0.03f, 0.04f, 0.4f), 6.0f));
			B.SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));
			C.SetButtonStyle(B);
			C.SetMenuBorderBrush(FSlateRoundedBoxBrush(FLinearColor(0.016f, 0.023f, 0.035f), 8.0f, Edge, 1.0f));
			C.SetMenuBorderPadding(FMargin(6));
			return C;
		}();
		return Style;
	}
	const FComboBoxStyle& DropStyle()
	{
		static const FComboBoxStyle Style = []
		{
			FComboBoxStyle C = FCoreStyle::Get().GetWidgetStyle<FComboBoxStyle>("ComboBox");
			C.SetComboButtonStyle(ComboStyle());
			return C;
		}();
		return Style;
	}
	const FTableRowStyle& RowStyle()
	{
		static const FTableRowStyle Style = []
		{
			FTableRowStyle R = FCoreStyle::Get().GetWidgetStyle<FTableRowStyle>("TableView.Row");
			const FSlateRoundedBoxBrush None(FLinearColor::Transparent, 5.0f), Over(FLinearColor(0.06f, 0.085f, 0.13f), 5.0f), On(Accent, 5.0f);
			R.SetEvenRowBackgroundBrush(None).SetOddRowBackgroundBrush(None).SetEvenRowBackgroundHoveredBrush(Over).SetOddRowBackgroundHoveredBrush(Over);
			R.SetActiveBrush(On).SetActiveHoveredBrush(On).SetInactiveBrush(On).SetInactiveHoveredBrush(On).SetSelectorFocusedBrush(None);
			R.SetTextColor(Ink).SetSelectedTextColor(FLinearColor::White);
			return R;
		}();
		return Style;
	}
	const FTableViewStyle& ListStyle()
	{
		static const FTableViewStyle Style = FTableViewStyle().SetBackgroundBrush(FSlateRoundedBoxBrush(FLinearColor::Transparent, 5.0f));
		return Style;
	}
	const FSliderStyle& TimeSlider()
	{
		static const FSliderStyle Style = []
		{
			FSliderStyle S = FCoreStyle::Get().GetWidgetStyle<FSliderStyle>("Slider");
			const FSlateRoundedBoxBrush Bar(FLinearColor(0.12f, 0.16f, 0.22f), 3.0f), Thumb(FLinearColor::White, 9.0f, FVector2D(18, 18));
			S.SetNormalBarImage(Bar).SetHoveredBarImage(Bar).SetDisabledBarImage(Bar);
			S.SetNormalThumbImage(Thumb).SetHoveredThumbImage(Thumb).SetDisabledThumbImage(Thumb);
			S.SetBarThickness(6.0f);
			return S;
		}();
		return Style;
	}

	TSharedRef<STextBlock> Words(const FText& T, int32 Size, const FLinearColor& Color, bool bBold = false)
	{
		return SNew(STextBlock).Text(T).Font(Font(Size, bBold)).ColorAndOpacity(Color);
	}
	TSharedRef<SWidget> Section(const FText& Title, const TSharedRef<SWidget>& Body)
	{
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(1, 0, 0, 8) [ Words(Title, 12, Dim, true) ]
			+ SVerticalBox::Slot().AutoHeight() [ Body ];
	}
	/** A choice in a row of them, blue when it is the one picked. */
	TSharedRef<SWidget> Choice(const TAttribute<FText>& Label, TFunction<bool()> On, TFunction<void()> Pick, TFunction<bool()> Can = nullptr, float Height = 38.0f)
	{
		return SNew(SBox).HeightOverride(Height)
			[
				SNew(SButton)
				.ButtonStyle(&FlatButton())
				.IsFocusable(false)
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				.ContentPadding(FMargin(4, 0))
				.IsEnabled_Lambda([Can] { return !Can || Can(); })
				.ButtonColorAndOpacity_Lambda([On] { return FSlateColor(On() ? Accent : CardColor); })
				.OnClicked_Lambda([Pick] { Pick(); return FReply::Handled(); })
				[
					SNew(STextBlock).Text(Label).Font(Font(11, true)).ColorAndOpacity_Lambda([On, Can] { return FSlateColor(On() ? FLinearColor::White : !Can || Can() ? Ink : Dim); })
				]
			];
	}
	FString Clock(double Hour)
	{
		const int32 Minutes = FMath::RoundToInt(Hour * 60.0) % 1440;
		return FString::Printf(TEXT("%02d:%02d"), Minutes / 60, Minutes % 60);
	}
	bool IsNow(const FString& Time)
	{
		const FString T = Time.TrimStartAndEnd();
		return T.IsEmpty() || T.Equals(TEXT("now"), ESearchCase::IgnoreCase);
	}
	/** The airport names in the data say "San Francisco International Airport": the last word adds nothing. */
	FString ShortName(const FString& Name)
	{
		FString N = Name;
		N.RemoveFromEnd(TEXT(" Airport"));
		return N;
	}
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


namespace
{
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
	// Another terminal's gate with the same number ("3#2") reads "3 (number 2)".
	int32 At;
	const FString Name = Ref.FindChar(TEXT('#'), At) ? Ref.Left(At) + TEXT(" (number ") + Ref.Mid(At + 1) + TEXT(")") : Ref;
	const TCHAR* Code = GateCodes.Find(Ref);
	if (!Code)
	{
		return Name;
	}
	return Name + (*Code == 'E' ? TEXT("   large") : *Code == 'A' ? TEXT("   light aircraft") : TEXT("   small"));
}

void SFlightStartMenu::LoadAirport()
{
	const FString Icao = Setup.Airport.TrimStartAndEnd().ToUpper();
	const FAirport* Airport = FAirportDatabase::Get().Find(Icao);
	RunwayItems.Reset();
	RunwayItems.Add(MakeShared<FString>(TEXT("AUTO")));
	if (Airport)
	{
		for (const FRunway& R : Airport->Runways)
		{
			RunwayItems.Add(MakeShared<FString>(R.Ends[0].Ident));
			RunwayItems.Add(MakeShared<FString>(R.Ends[1].Ident));
		}
	}
	if (!RunwayItems.ContainsByPredicate([&](const FItem& R) { return R->Equals(Setup.Runway, ESearchCase::IgnoreCase); }))
	{
		Setup.Runway = TEXT("AUTO");
	}
	// The gates from the airport's cached OpenStreetMap stands (fetched the first time it is flown).
	if (StandsFor != Icao)
	{
		StandsFor = Icao;
		TArray<FPavement> Pavements;
		Stands = FAirport::LoadCachedStands(Icao, nullptr, &Pavements);
		if (Map)
		{
			Map->SetAirport(Airport, Pavements);
		}
	}
	// Only those built for the chosen aircraft.
	GateItems.Reset();
	GateCodes.Reset();
	TArray<SMenuMap::FGate> OnMap;
	int32 Mapped = 0;
	const FAircraftType& Type = FAircraftType::Find(Setup.Aircraft);
	for (const FStand& S : Stands)
	{
		Mapped += !S.Ref.IsEmpty();
		if (!S.Ref.IsEmpty() && FAirport::StandTakes(Stands, S, Type) && !GateCodes.Contains(S.Ref))
		{
			GateCodes.Add(S.Ref, S.Code);
			GateItems.Add(MakeShared<FString>(S.Ref));
			if (Airport)
			{
				OnMap.Add({ S.Ref, Geo::ToLocal(Airport->Lat, Airport->Lon, S.Lat, S.Lon) });
			}
		}
	}
	GateItems.Sort([](const FItem& A, const FItem& B) { return GateBefore(*A, *B); });
	UE_LOG(LogTemp, Log, TEXT("Menu: %s has %d runway ends and %d of %d gates for the %s, first %s, last %s"), *Icao, RunwayItems.Num(), GateItems.Num(), Mapped, *Type.Id,
		GateItems.Num() ? **GateItems[0] : TEXT("-"), GateItems.Num() ? **GateItems.Last() : TEXT("-"));
	if (!GateCodes.Contains(Setup.Gate) && Mapped > 0)
	{
		Setup.Gate = GateItems.Num() ? *GateItems[0] : FString();
	}
	if (Map)
	{
		Map->SetGates(MoveTemp(OnMap));
	}
	for (const TSharedPtr<SComboBox<FItem>>& C : { RunwayCombo, GateCombo })
	{
		if (C)
		{
			C->ClearSelection();
			C->RefreshOptions();
		}
	}
}

void SFlightStartMenu::PickAirport(const FString& Icao)
{
	Setup.Airport = Icao;
	Setup.Runway = TEXT("AUTO");
	Error = FText();
	LoadAirport();
	if (GateItems.IsEmpty() && Setup.Start == 1)
	{
		Setup.Start = 0;
	}
}

void SFlightStartMenu::PickAircraft(const FString& Id)
{
	if (Id == Shown)
	{
		return;
	}
	Setup.Aircraft = Id;
	Error = FText();
	Before = Shown;
	Shown = Id;
	FadeFrom = FPlatformTime::Seconds();
	LoadAirport();   // its own size of gates
	if (GateItems.IsEmpty() && Setup.Start == 1)
	{
		Setup.Start = 0;
	}
	if (!HasSystems())
	{
		Setup.bColdDark = false;
	}
}

void SFlightStartMenu::FindAirports(const FString& Typed)
{
	const FString T = Typed.TrimStartAndEnd();
	AirportRows.Reset();
	auto Matches = [&](const FString& Icao, const FString& Name, const FString& City)
	{
		return T.IsEmpty() || Icao.StartsWith(T) || Name.Contains(T) || City.Contains(T);
	};
	for (const FAirportRow& R : Saved)
	{
		if (Matches(R.Icao, R.Name, R.City))
		{
			AirportRows.Add(MakeShared<FAirportRow>(R));
		}
	}
	// Anywhere else once something is typed, the exact code first.
	if (T.Len() >= 2)
	{
		constexpr int32 Most = 60;
		auto Add = [&](const FAirport& A)
		{
			if (!AirportRows.ContainsByPredicate([&](const FRow& R) { return R->Icao == A.Icao; }))
			{
				AirportRows.Add(MakeShared<FAirportRow>(FAirportRow{ A.Icao, ShortName(A.Name), A.City, 0 }));
			}
		};
		if (const FAirport* Exact = FAirportDatabase::Get().Find(T.ToUpper()))
		{
			Add(*Exact);
		}
		for (const FAirport& A : FAirportDatabase::Get().All())
		{
			if (AirportRows.Num() >= Most)
			{
				break;
			}
			if (Matches(A.Icao, A.Name, A.City))
			{
				Add(A);
			}
		}
	}
	if (AirportList)
	{
		AirportList->RequestListRefresh();
		AirportList->ScrollToTop();
	}
}

const FSlateBrush* SFlightStartMenu::Picture(const FString& Id)
{
	if (const TSharedPtr<FSlateBrush>* Found = Pictures.Find(Id))
	{
		return Found->Get();
	}
	TSharedPtr<FSlateBrush> Brush;
	TArray<uint8> File;
	TArray<uint8> Raw;
	const FString Path = FPaths::ProjectDir() / TEXT("Data/menu") / Id + TEXT(".jpg");
	if (FFileHelper::LoadFileToArray(File, *Path, FILEREAD_Silent))
	{
		const TSharedPtr<IImageWrapper> Image = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper")).CreateImageWrapper(EImageFormat::JPEG);
		if (Image && Image->SetCompressed(File.GetData(), File.Num()) && Image->GetRaw(ERGBFormat::BGRA, 8, Raw))
		{
			if (UTexture2D* Texture = UTexture2D::CreateTransient(Image->GetWidth(), Image->GetHeight(), PF_B8G8R8A8, NAME_None, Raw))
			{
				Texture->SRGB = true;
				Texture->UpdateResource();
				Textures.Emplace(Texture);
				Brush = MakeShared<FSlateBrush>();
				Brush->SetResourceObject(Texture);
				Brush->ImageSize = FVector2f(Image->GetWidth(), Image->GetHeight());
			}
		}
	}
	// Without its picture the menu is on a plain dark ground.
	return Pictures.Add(Id, Brush).Get();
}

double SFlightStartMenu::HourNow() const
{
	if (!IsNow(Setup.Time))
	{
		return FMath::Clamp(FCString::Atod(*Setup.Time), 0.0, 23.99);
	}
	const FAirport* A = FAirportDatabase::Get().Find(Setup.Airport.ToUpper());
	const FDateTime T = FDateTime::UtcNow() + FTimespan::FromHours((A ? A->Lon : 0.0) / 15.0);
	return T.GetHour() + T.GetMinute() / 60.0;
}

FText SFlightStartMenu::Summary() const
{
	const FString Runway = Setup.Runway == TEXT("AUTO") ? FString(TEXT("any runway")) : TEXT("runway ") + Setup.Runway;
	FString Where;
	if (Setup.Start == 1)
	{
		Where = FString::Printf(TEXT("gate %s%s, then %s"), *FStand::Shown(Setup.Gate), Setup.bColdDark && HasSystems() ? TEXT(" cold and dark") : TEXT(""), *Runway);
	}
	else
	{
		Where = Setup.Start == 2 ? FString::Printf(TEXT("%s nm out, landing on %s"), *Setup.FinalNm, *Runway) : Runway;
	}
	return FText::FromString(FString::Printf(TEXT("%s, %s, %s"), *Setup.Airport.ToUpper(), *Where, *Clock(HourNow())));
}

TSharedRef<SWidget> SFlightStartMenu::Field(const FText& Label, FString& Value, const FText& Hint)
{
	FString* Target = &Value;
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(1, 0, 0, 4) [ Words(Label, 10, Dim) ]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SEditableTextBox)
			.Style(&TextBoxStyle())
			.Text(FText::FromString(Value))
			.HintText(Hint)
			.Font(Font(12))
			.OnTextChanged_Lambda([Target](const FText& T) { *Target = T.ToString(); })
		];
}

TSharedRef<SWidget> SFlightStartMenu::Dropdown(const FText& Label, TArray<FItem>& Items, FString& Value, TFunction<FString(const FString&)> Show, TSharedPtr<SComboBox<FItem>>& Out)
{
	FString* Target = &Value;
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(1, 0, 0, 4) [ Words(Label, 10, Dim) ]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox).HeightOverride(36.0f)
			[
				SAssignNew(Out, SComboBox<FItem>)
				.ComboBoxStyle(&DropStyle())
				.ItemStyle(&RowStyle())
				.ContentPadding(FMargin(10, 0))
				.OptionsSource(&Items)
				.MaxListHeight(340.0f)
				.OnGenerateWidget_Lambda([Show](FItem It) -> TSharedRef<SWidget> { return SNew(SBox).Padding(FMargin(6, 4)) [ Words(FText::FromString(Show(*It)), 12, Ink) ]; })
				.OnSelectionChanged_Lambda([Target](FItem It, ESelectInfo::Type)
				{
					if (It)
					{
						*Target = *It;
					}
				})
				[
					SNew(STextBlock).Text_Lambda([Target, Show] { return FText::FromString(Target->IsEmpty() ? FString(TEXT("None for this aircraft")) : Show(*Target)); }).Font(Font(12)).ColorAndOpacity(Ink)
				]
			]
		];
}

TSharedRef<SWidget> SFlightStartMenu::MakeAirport()
{
	// Every airport whose gates are saved, by reading which answers hold a stand.
	TArray<FString> Files;
	const FString Folder = FPaths::ProjectSavedDir() / TEXT("OsmCache");
	IFileManager::Get().FindFiles(Files, *(Folder / TEXT("*.stands.json")), true, false);
	Files.Sort();
	for (const FString& F : Files)
	{
		FString Json;
		const FAirport* A = FAirportDatabase::Get().Find(F.LeftChop(12));
		if (!A || IFileManager::Get().FileSize(*(Folder / F)) < 1000 || !FFileHelper::LoadFileToString(Json, *(Folder / F)))
		{
			continue;
		}
		int32 Mapped = 0;
		for (int32 At = 0; (At = Json.Find(TEXT("parking_position"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At)) != INDEX_NONE; ++At)
		{
			++Mapped;
		}
		if (Mapped > 0)
		{
			Saved.Add({ A->Icao, ShortName(A->Name), A->City, Mapped });
		}
	}
	// The big ones first, not the grass strips with three tie-downs.
	Saved.StableSort([](const FAirportRow& A, const FAirportRow& B) { return A.Mapped > B.Mapped; });
	FindAirports(FString());
	TSharedPtr<SEditableTextBox> Search;
	const TSharedRef<SWidget> Content = SNew(SBox).WidthOverride(508.0f).HeightOverride(430.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(2, 2, 2, 8)
			[
				SAssignNew(Search, SEditableTextBox)
				.Style(&TextBoxStyle())
				.Font(Font(13))
				.HintText(LOCTEXT("SearchHint", "Search any airport by code, name or city"))
				.OnTextChanged_Lambda([this](const FText& T) { FindAirports(T.ToString()); })
				.OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type How)
				{
					// Enter takes the first one found.
					if (How == ETextCommit::OnEnter && AirportRows.Num())
					{
						PickAirport(FString(AirportRows[0]->Icao));
						AirportButton->SetIsOpen(false);
					}
				})
			]
			+ SVerticalBox::Slot().FillHeight(1.0f)
			[
				SAssignNew(AirportList, SListView<FRow>)
				.ListViewStyle(&ListStyle())
				.ListItemsSource(&AirportRows)
				.SelectionMode(ESelectionMode::Single)
				.OnGenerateRow_Lambda([](FRow R, const TSharedRef<STableViewBase>& Owner) -> TSharedRef<ITableRow>
				{
					return SNew(STableRow<FRow>, Owner).Style(&RowStyle()).Padding(FMargin(8, 6))
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center) [ SNew(SBox).WidthOverride(74.0f) [ Words(FText::FromString(R->Icao), 13, Ink, true) ] ]
							+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
							[
								SNew(STextBlock).Text(FText::FromString(R->City.IsEmpty() || R->Name.Contains(R->City) ? R->Name : R->Name + TEXT(", ") + R->City)).Font(Font(11)).ColorAndOpacity(Ink).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
							]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10, 0, 2, 0) [ Words(R->Mapped > 0 ? LOCTEXT("HasGates", "gates") : FText(), 10, Dim) ]
						];
				})
				.OnSelectionChanged_Lambda([this](FRow R, ESelectInfo::Type How)
				{
					if (R && How != ESelectInfo::Direct)
					{
						PickAirport(FString(R->Icao));
						AirportButton->SetIsOpen(false);
					}
				})
			]
		];
	const TSharedRef<SWidget> Button = SAssignNew(AirportButton, SComboButton)
		.ComboButtonStyle(&ComboStyle())
		.ContentPadding(FMargin(14, 9))
		.OnComboBoxOpened_Lambda([this, Search]
		{
			Search->SetText(FText());
			FindAirports(FString());
			AirportList->ClearSelection();
		})
		.MenuContent() [ Content ]
		.ButtonContent()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 16, 0)
			[
				SNew(STextBlock).Text_Lambda([this] { return FText::FromString(Setup.Airport.ToUpper()); }).Font(Font(24, true)).ColorAndOpacity(FLinearColor::White)
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Font(Font(12, true)).ColorAndOpacity(Ink).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
					.Text_Lambda([this]
					{
						const FAirport* A = FAirportDatabase::Get().Find(Setup.Airport.ToUpper());
						return FText::FromString(A ? ShortName(A->Name) : FString());
					})
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0)
				[
					SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Dim)
					.Text_Lambda([this]
					{
						const FAirport* A = FAirportDatabase::Get().Find(Setup.Airport.ToUpper());
						return FText::FromString(A ? A->City : FString());
					})
				]
			]
		];
	AirportButton->SetMenuContentWidgetToFocus(Search);
	return Section(LOCTEXT("AirportHeading", "Airport"), SNew(SBox).Padding(FMargin(0, 0, 6, 0)) [ Button ]);
}

TSharedRef<SWidget> SFlightStartMenu::MakeStart()
{
	// Where to start: the runway, a gate ready to go, a gate cold and dark (the 777 only, the one
	// aircraft whose systems are modelled) or out on final.
	auto Start = [this](const FText& Label, int32 Kind, bool bCold)
	{
		return Choice(Label, [this, Kind, bCold] { return Setup.Start == Kind && (Kind != 1 || (Setup.bColdDark && HasSystems()) == bCold); },
			[this, Kind, bCold] { Setup.Start = Kind; Setup.bColdDark = bCold; Error = FText(); },
			[this, Kind, bCold] { return Kind != 1 || (GateItems.Num() > 0 && (!bCold || HasSystems())); });
	};
	const TSharedRef<SWidget> Body = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SUniformGridPanel).SlotPadding(FMargin(0, 0, 6, 0))
			+ SUniformGridPanel::Slot(0, 0) [ Start(LOCTEXT("OnRunway", "Runway"), 0, false) ]
			+ SUniformGridPanel::Slot(1, 0) [ Start(LOCTEXT("AtGate", "Gate"), 1, false) ]
			+ SUniformGridPanel::Slot(2, 0) [ Start(LOCTEXT("ColdDark", "Cold and dark"), 1, true) ]
			+ SUniformGridPanel::Slot(3, 0) [ Start(LOCTEXT("OnFinal", "On final"), 2, false) ]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(1, 8, 0, 10)
		[
			SNew(STextBlock).Font(Font(11)).ColorAndOpacity(Dim)
			.Text_Lambda([this]
			{
				if (Stands.IsEmpty() && Setup.Start == 0)
				{
					return LOCTEXT("NoStands", "No gates saved here. Flying from it once fetches any it has.");
				}
				if (GateItems.IsEmpty() && Setup.Start == 0)
				{
					return LOCTEXT("NoneFit", "This airport has no gate built for this aircraft.");
				}
				return Setup.Start == 0 ? LOCTEXT("RunwaySays", "Lined up on the runway, ready for takeoff.")
					: Setup.Start == 2 ? LOCTEXT("FinalSays", "In the air on the approach, with the gear down.")
					: Setup.bColdDark && HasSystems() ? LOCTEXT("ColdSays", "Parked with everything off. You start the aircraft yourself.")
					: LOCTEXT("GateSays", "Parked at the gate, ready for pushback.");
			})
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 10, 0)
			[
				Dropdown(LOCTEXT("RunwayLabel", "Runway"), RunwayItems, Setup.Runway, [](const FString& S) { return S == TEXT("AUTO") ? FString(TEXT("Any")) : S; }, RunwayCombo)
			]
			+ SHorizontalBox::Slot().FillWidth(1.3f).Padding(0, 0, 6, 0)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SNew(SBox).Visibility_Lambda([this] { return Setup.Start == 1 ? EVisibility::Visible : EVisibility::Hidden; })
					[
						Dropdown(LOCTEXT("GateLabel", "Gate"), GateItems, Setup.Gate, [this](const FString& S) { return GateLabel(S); }, GateCombo)
					]
				]
				+ SOverlay::Slot()
				[
					SNew(SBox).Visibility_Lambda([this] { return Setup.Start == 2 ? EVisibility::Visible : EVisibility::Hidden; })
					[
						Field(LOCTEXT("FinalLabel", "Distance out, 1 to 20 nm"), Setup.FinalNm, LOCTEXT("FinalHint", "5"))
					]
				]
			]
		];
	return Section(LOCTEXT("StartHeading", "Start from"), Body);
}

TSharedRef<SWidget> SFlightStartMenu::MakeTime()
{
	auto Preset = [this](const FText& Label, const TCHAR* Hour)
	{
		const FString H = Hour;
		return Choice(Label, [this, H] { return H == TEXT("now") ? IsNow(Setup.Time) : !IsNow(Setup.Time) && FMath::IsNearlyEqual(FCString::Atod(*Setup.Time), FCString::Atod(*H), 0.01); }, [this, H] { Setup.Time = H; }, nullptr, 34.0f);
	};
	const TSharedRef<SWidget> Body = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
		[
			SNew(SUniformGridPanel).SlotPadding(FMargin(0, 0, 6, 0))
			+ SUniformGridPanel::Slot(0, 0) [ Preset(LOCTEXT("Now", "Now"), TEXT("now")) ]
			+ SUniformGridPanel::Slot(1, 0) [ Preset(LOCTEXT("Sunrise", "Sunrise"), TEXT("6.25")) ]
			+ SUniformGridPanel::Slot(2, 0) [ Preset(LOCTEXT("Midday", "Midday"), TEXT("13")) ]
			+ SUniformGridPanel::Slot(3, 0) [ Preset(LOCTEXT("Sunset", "Sunset"), TEXT("17.5")) ]
			+ SUniformGridPanel::Slot(4, 0) [ Preset(LOCTEXT("Night", "Night"), TEXT("21")) ]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
			[
				SNew(SSlider)
				.Style(&TimeSlider())
				.IsFocusable(false)
				.Value_Lambda([this] { return float(HourNow() / 23.75); })
				.OnValueChanged_Lambda([this](float V) { Setup.Time = FString::SanitizeFloat(FMath::RoundToDouble(V * 95.0) / 4.0, 0); })
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(16, 0, 6, 0)
			[
				SNew(SBox).WidthOverride(58.0f).HAlign(HAlign_Right)
				[
					SNew(STextBlock).Text_Lambda([this] { return FText::FromString(Clock(HourNow())); }).Font(Font(16, true)).ColorAndOpacity(FLinearColor::White)
				]
			]
		];
	return Section(LOCTEXT("TimeHeading", "Time at the airport"), Body);
}

TSharedRef<SWidget> SFlightStartMenu::MakeWeather()
{
	const TSharedRef<SUniformGridPanel> Grid = SNew(SUniformGridPanel).SlotPadding(FMargin(0, 0, 6, 6));
	int32 N = 0;
	for (const TCHAR* K : FlightWeather::Kinds)
	{
		const FString Kind = K;
		const FText Label = Kind == TEXT("LIVE") ? LOCTEXT("LiveShort", "Live") : Kind == TEXT("SCATTERED") ? LOCTEXT("ScatteredShort", "Scattered") : FText::FromString(FlightWeather::Label(Kind));
		Grid->AddSlot(N % 4, N / 4) [ Choice(Label, [this, Kind] { return Setup.Weather == Kind; }, [this, Kind] { Setup.Weather = Kind; }, nullptr, 34.0f) ];
		++N;
	}
	return Section(LOCTEXT("WeatherHeading", "Weather"), Grid);
}

TSharedRef<SWidget> SFlightStartMenu::MakeMore()
{
	auto Check = [](const FText& Label, bool* Flag)
	{
		return SNew(SCheckBox)
			.IsFocusable(false)
			.IsChecked_Lambda([Flag] { return *Flag ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([Flag](ECheckBoxState S) { *Flag = S == ECheckBoxState::Checked; })
			[
				SNew(SBox).Padding(FMargin(6, 0, 0, 0)) [ Words(Label, 12, Ink) ]
			];
	};
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 24, 0) [ Check(LOCTEXT("Traffic", "AI traffic"), &Setup.bTraffic) ]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center) [ Check(LOCTEXT("Parked", "Parked airliners"), &Setup.bParked) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0)
			[
				SNew(SBox).WidthOverride(150.0f)
				[
					Choice(TAttribute<FText>::CreateLambda([this] { return bMore ? LOCTEXT("Less", "Fewer options") : LOCTEXT("More", "More options"); }), [] { return false; }, [this] { bMore = !bMore; }, nullptr, 34.0f)
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 14, 6, 0)
		[
			SNew(SVerticalBox).Visibility_Lambda([this] { return bMore ? EVisibility::Visible : EVisibility::Collapsed; })
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 10, 0) [ Field(LOCTEXT("Wind", "Wind (from/kt)"), Setup.Wind, LOCTEXT("WindHint", "280/12")) ]
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 10, 0) [ Field(LOCTEXT("Gust", "Gusts to (kt)"), Setup.Gust, LOCTEXT("GustHint", "20")) ]
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 10, 0) [ Field(LOCTEXT("Clouds", "Clouds"), Setup.Clouds, LOCTEXT("CloudsHint", "BKN015")) ]
				+ SHorizontalBox::Slot().FillWidth(1.0f) [ Field(LOCTEXT("Visibility", "Visibility (m)"), Setup.Visibility, LOCTEXT("VisHint", "8000")) ]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(3.2f).Padding(0, 0, 10, 0) [ Field(LOCTEXT("Route", "Route (N flies it, J adds the climb and descent)"), Setup.Route, LOCTEXT("RouteHint", "SAU@8000+PYE+OAK@4000+KOAK")) ]
				+ SHorizontalBox::Slot().FillWidth(1.0f) [ Field(LOCTEXT("Cruise", "Cruise"), Setup.Cruise, LOCTEXT("CruiseHint", "FL350")) ]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(1, 8, 0, 0)
			[
				Words(LOCTEXT("Blanks", "The weather you picked fills in whatever you leave blank."), 10, Dim)
			]
		];
}

TSharedRef<SWidget> SFlightStartMenu::MakeAircraft()
{
	const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (const FAircraftType& T : FAircraftType::All())
	{
		const FString Id = T.Id;
		Row->AddSlot().AutoWidth().Padding(0, 0, 8, 0)
		[
			SNew(SBox).WidthOverride(108.0f) [ Choice(FText::FromString(Id), [this, Id] { return Shown == Id; }, [this, Id] { PickAircraft(Id); }, nullptr, 42.0f) ]
		];
	}
	return Row;
}

void SFlightStartMenu::Construct(const FArguments& InArgs)
{
	Setup = InArgs._Setup;
	OnFly = InArgs._OnFly;
	Shown = FAircraftType::Find(Setup.Aircraft).Id;
	SAssignNew(Map, SMenuMap)
		.PickedGate_Lambda([this] { return Setup.Start == 1 ? Setup.Gate : FString(); })
		.PickedRunway_Lambda([this] { return Setup.Runway; })
		.OnGate(TDelegate<void(const FString&)>::CreateLambda([this](const FString& Ref)
		{
			Setup.Gate = Ref;
			Setup.Start = 1;
			Error = FText();
		}))
		.OnRunway(TDelegate<void(const FString&)>::CreateLambda([this](const FString& Ident)
		{
			// A second click on the picked one goes back to any.
			Setup.Runway = Setup.Runway == Ident ? FString(TEXT("AUTO")) : Ident;
		}));
	LoadAirport();

	// The aircraft's picture, filling the screen whatever its shape, with the last one under it while it fades in.
	auto Backdrop = [this](bool bLast)
	{
		return SNew(SScaleBox).Stretch(EStretch::ScaleToFill).Clipping(EWidgetClipping::ClipToBounds)
			[
				SNew(SImage)
				.Image_Lambda([this, bLast] { return Picture(bLast ? Before : Shown); })
				.Visibility_Lambda([this, bLast] { return Picture(bLast ? Before : Shown) ? EVisibility::HitTestInvisible : EVisibility::Hidden; })
				.ColorAndOpacity_Lambda([this, bLast]
				{
					const double T = Before.IsEmpty() || bLast ? 1.0 : FMath::SmoothStep(0.0, 1.0, (FPlatformTime::Seconds() - FadeFrom) / 0.35);
					return FSlateColor(FLinearColor(1, 1, 1, float(T)));
				})
			];
	};

	const TSharedRef<SWidget> Left = SNew(SBackgroundBlur).BlurStrength(14.0f).Padding(0)
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(PanelColor)
			.Padding(FMargin(40, 34, 30, 30))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 24) [ Words(LOCTEXT("Title", "FLIGHTSIM"), 26, FLinearColor::White, true) ]
				+ SVerticalBox::Slot().FillHeight(1.0f)
				[
					SNew(SScrollBox).ScrollBarThickness(FVector2D(5, 5))
					+ SScrollBox::Slot().Padding(0, 0, 4, 32) [ MakeAirport() ]
					+ SScrollBox::Slot().Padding(0, 0, 4, 32) [ MakeStart() ]
					+ SScrollBox::Slot().Padding(0, 0, 4, 32) [ MakeTime() ]
					+ SScrollBox::Slot().Padding(0, 0, 4, 24) [ MakeWeather() ]
					+ SScrollBox::Slot().Padding(0, 0, 4, 8) [ MakeMore() ]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(1, 14, 10, 10)
				[
					SNew(STextBlock)
					.Text_Lambda([this] { return Error.IsEmpty() ? Summary() : Error; })
					.Font(Font(12, true))
					.ColorAndOpacity_Lambda([this] { return FSlateColor(Error.IsEmpty() ? Ink : Warn); })
					.AutoWrapText(true)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 10, 0)
				[
					SNew(SBox).HeightOverride(58.0f)
					[
						SNew(SButton)
						.ButtonStyle(&FlatButton())
						.IsFocusable(false)
						.HAlign(HAlign_Center)
						.VAlign(VAlign_Center)
						.ButtonColorAndOpacity(Accent)
						.OnClicked(this, &SFlightStartMenu::Fly)
						[ Words(LOCTEXT("Fly", "Fly"), 20, FLinearColor::White, true) ]
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(1, 12, 0, 0)
				[
					Words(LOCTEXT("Keys", "Enter flies. In flight, H lists the keys and F10 comes back here."), 10, Dim)
				]
			]
		];

	const TSharedRef<SWidget> About = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(STextBlock).Text_Lambda([this] { return FText::FromString(FAircraftType::Find(Setup.Aircraft).Name); }).Font(Font(34, true)).ColorAndOpacity(FLinearColor::White)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(2, 4, 0, 18)
		[
			SNew(STextBlock).Font(Font(13)).ColorAndOpacity(FLinearColor(0.78f, 0.84f, 0.92f))
			.Text_Lambda([this]
			{
				const FAircraftType& T = FAircraftType::Find(Setup.Aircraft);
				return FText::FromString(FString::Printf(TEXT("%s    %.0f m long    %.0f m span    %d passengers"), *T.Engines, T.LengthM(), T.SpanM(), T.Seats));
			})
		]
		+ SVerticalBox::Slot().AutoHeight() [ MakeAircraft() ]
		+ SVerticalBox::Slot().AutoHeight().Padding(2, 16, 0, 0)
		[
			SNew(STextBlock).AutoWrapText(true).Font(Font(8)).ColorAndOpacity(FLinearColor(0.6f, 0.65f, 0.7f, 0.7f)).Text(LOCTEXT("Credit", "Picture: USGS The National Map, EOxCloudless by EOX IT Services GmbH (modified Copernicus Sentinel data 2016, CC BY 4.0), AWS Terrain Tiles (Mapzen)"))
		];

	const TSharedRef<SWidget> MapCard = SNew(SBackgroundBlur).BlurStrength(10.0f).Padding(0).CornerRadius(FVector4(9, 9, 9, 9))
		[
			SNew(SBorder).BorderImage(Rounded()).BorderBackgroundColor(FLinearColor(0.007f, 0.011f, 0.019f, 0.72f)).Padding(0)
			[
				SNew(SBox).WidthOverride(430.0f).HeightOverride(400.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().FillHeight(1.0f) [ Map.ToSharedRef() ]
					+ SVerticalBox::Slot().AutoHeight().Padding(16, 4, 16, 12)
					[
						Words(LOCTEXT("MapHelp", "Click a gate or a runway number. Scroll to zoom, drag to move."), 10, Dim)
					]
				]
			]
		];

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SImage).Image(FCoreStyle::Get().GetBrush("WhiteBrush")).ColorAndOpacity(FLinearColor(0.008f, 0.012f, 0.02f))
		]
		+ SOverlay::Slot() [ Backdrop(true) ]
		+ SOverlay::Slot() [ Backdrop(false) ]
		// Darker towards the bottom, under the aircraft's name.
		+ SOverlay::Slot().VAlign(VAlign_Bottom)
		[
			SNew(SBox).HeightOverride(520.0f).Visibility(EVisibility::HitTestInvisible)
			[
				SNew(SComplexGradient).Orientation(Orient_Horizontal).GradientColors(TArray<FLinearColor>{ FLinearColor(0, 0, 0, 0), FLinearColor(0.002f, 0.004f, 0.008f, 0.85f) })
			]
		]
		+ SOverlay::Slot()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth() [ SNew(SBox).WidthOverride(600.0f) [ Left ] ]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Bottom).Padding(44, 0, 20, 34) [ About ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(0, 0, 34, 34) [ MapCard ]
		]
	];
}

bool SFlightStartMenu::HasSystems() const
{
	return FAircraftType::Find(Setup.Aircraft).Id == TEXT("777");
}

FReply SFlightStartMenu::OnKeyDown(const FGeometry& Geo, const FKeyEvent& E)
{
	if (E.GetKey() == EKeys::Enter)
	{
		return Fly();
	}
	if (E.GetKey() == EKeys::Left || E.GetKey() == EKeys::Right)
	{
		const TArray<FAircraftType>& All = FAircraftType::All();
		const int32 At = All.IndexOfByPredicate([this](const FAircraftType& T) { return T.Id == Shown; });
		PickAircraft(FString(All[(At + (E.GetKey() == EKeys::Right ? 1 : All.Num() - 1)) % All.Num()].Id));
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

FReply SFlightStartMenu::Fly()
{
	FString Problem = Setup.Problem();
	if (Problem.IsEmpty() && Setup.Start == 1 && Stands.Num() && GateItems.IsEmpty())
	{
		Problem = FString::Printf(TEXT("%s has no gate built for the %s. Start on the runway, or pick another aircraft."), *Setup.Airport.ToUpper(), *FAircraftType::Find(Setup.Aircraft).Name);
	}
	Error = FText::FromString(Problem);
	if (Problem.IsEmpty())
	{
		OnFly.ExecuteIfBound(Setup);
	}
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
