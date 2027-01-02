#include "FlightSimGameMode.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Engine/StaticMeshActor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Metar.h"

#include "AircraftPawn.h"
#include "AircraftTypes.h"
#include "AirportActor.h"
#include "Traffic.h"
#include "Obstacles.h"
#include "Landmarks.h"
#include "CruiseTraffic.h"
#include "StartMenu.h"
#include "Engine/Engine.h"
#include "Widgets/SWindow.h"
#include "Widgets/SViewport.h"
#include "Framework/Application/SlateApplication.h"
#include "FlightPanels.h"
#include "Engine/GameViewportClient.h"
#include "Kismet/GameplayStatics.h"
#include "Containers/Ticker.h"
#include "UnrealClient.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Cesium3DTileset.h"
#include "CesiumGeoreference.h"
#include "CesiumIonServer.h"
#include "CesiumSunSky.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Components/VolumetricCloudComponent.h"
#include "DynamicRHI.h"
#include "FlightWeather.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "CesiumUrlTemplateRasterOverlay.h"
#include "EngineUtils.h"
#include "FlightSimHUD.h"
#include "GeoData.h"
#include "GeoReferencingSystem.h"
#include "JSBSimMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "OpenImageryServer.h"
#include "OpenTerrainServer.h"
#include "CityScenery.h"
#include "NightLights.h"
#include "WorldMap.h"
#include "Widgets/Layout/SBox.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogFlightSimWorld, Log, All);

namespace
{
	constexpr double AirportRadiusM = 40000;   // build runways this close
	constexpr double DropRadiusM = 60000;      // and remove them past this
}

AFlightSimGameMode::AFlightSimGameMode()
{
	DefaultPawnClass = nullptr;
	HUDClass = AFlightSimHUD::StaticClass();
}

/** -OpenImagery: ground pictures from FOpenImageryServer, free of licence limits but softer than Esri's. */
static bool UseOpenImagery()
{
	static const bool bOpen = FParse::Param(FCommandLine::Get(), TEXT("OpenImagery"));
	return bOpen;
}

FString AFlightSimGameMode::Attribution() const
{
	const TCHAR* Pictures = UseOpenImagery() ? FOpenImageryServer::Attribution() : TEXT("Imagery: Esri, Maxar, Earthstar Geographics");
	return bOpenWorld ? FString(Pictures) + TEXT(" | Terrain: AWS Terrain Tiles (Mapzen) | Airports: OurAirports, \u00A9 OpenStreetMap contributors") : FString();
}

void AFlightSimGameMode::HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer)
{
	for (TActorIterator<AAircraftPawn> It(GetWorld()); It; ++It)
	{
		if (!Cast<APlayerController>(It->GetController()))
		{
			NewPlayer->Possess(*It);
			break;
		}
	}
	if (!NewPlayer->GetPawn())
	{
		Super::HandleStartingNewPlayer_Implementation(NewPlayer);
	}
	if (Menu.IsValid())
	{
		NewPlayer->SetShowMouseCursor(true);
		NewPlayer->SetInputMode(FInputModeUIOnly().SetWidgetToFocus(Menu));
	}
}

namespace
{
	/** The command line the game started with, less every flag the menu sets. */
	FString BaseCommandLine;
	TOptional<FFlightSetup> LastSetup;
	/** The flags that say how a flight starts: the menu's, a training scenario's, a replay's or a resumed flight's. */
	bool IsSetupFlag(const FString& P, bool bWithSession)
	{
		static const TCHAR* Flags[] = { TEXT("-Aircraft="), TEXT("-Airport="), TEXT("-Runway="), TEXT("-Gate="), TEXT("-Approach="), TEXT("-Time="), TEXT("-Wind="),
			TEXT("-Gust="), TEXT("-Clouds="), TEXT("-Visibility="), TEXT("-Weather="), TEXT("-Route="), TEXT("-Cruise="), TEXT("-NoTraffic"), TEXT("-NoParked"), TEXT("-ColdDark"),
			TEXT("-LiveWeather"), TEXT("-Altimeter="), TEXT("-Temperature="), TEXT("-Precip="), TEXT("-Fail="), TEXT("-FailAfter="), TEXT("-Windshear"),
			TEXT("-TcasTest"), TEXT("-RandomFailures="), TEXT("-RunwayCondition="), TEXT("-GroundFog="), TEXT("-ApproachOffset="), TEXT("-Turbulence=") };
		static const TCHAR* Session[] = { TEXT("-MenuDone"), TEXT("-ShowMenu"), TEXT("-MenuAutoFly"), TEXT("-MenuTest="), TEXT("-FlightReplay="), TEXT("-Resume="), TEXT("-Scenario=") };
		for (const TCHAR* F : Flags)
		{
			if (P.StartsWith(F, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		for (const TCHAR* F : Session)
		{
			if (bWithSession && P.StartsWith(F, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		return false;
	}
	FString WithoutSetupFlags(const FString& Cmd)
	{
		TArray<FString> Parts;
		Cmd.ParseIntoArray(Parts, TEXT(" "));
		FString Out;
		for (const FString& P : Parts)
		{
			if (!IsSetupFlag(P, true))
			{
				Out += (Out.IsEmpty() ? TEXT("") : TEXT(" ")) + P;
			}
		}
		return Out;
	}
}

FString AFlightSimGameMode::SetupFlagsOf(const FString& Cmd)
{
	TArray<FString> Parts;
	Cmd.ParseIntoArray(Parts, TEXT(" "));
	FString Out;
	for (const FString& P : Parts)
	{
		if (IsSetupFlag(P, false))
		{
			Out += TEXT(" ") + P;
		}
	}
	return Out;
}

void AFlightSimGameMode::FlyWith(const FString& SetupArgs)
{
	if (BaseCommandLine.IsEmpty())
	{
		BaseCommandLine = WithoutSetupFlags(FCommandLine::Get());
	}
	const FString Cmd = BaseCommandLine + TEXT(" ") + SetupArgs.TrimStartAndEnd() + TEXT(" -MenuDone");
	FCommandLine::Set(*Cmd);
	UE_LOG(LogFlightSimWorld, Log, TEXT("Flying: %s"), *SetupArgs);
	UGameplayStatics::SetGamePaused(this, false);
	UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this, true)));
}

bool AFlightSimGameMode::ResumeSavedFlight(const FString& Path)
{
	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *Path))
	{
		return false;
	}
	for (const FString& L : Lines)
	{
		if (L.StartsWith(TEXT("args=")))
		{
			FlyWith(L.Mid(5) + FString::Printf(TEXT(" -Resume=\"%s\""), *FPaths::ConvertRelativePathToFull(Path)));
			return true;
		}
	}
	return false;
}

bool AFlightSimGameMode::ReplayRecording(const FString& Path)
{
	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *Path) || Lines.IsEmpty() || !Lines[0].StartsWith(TEXT("#")))
	{
		return false;
	}
	FlyWith(Lines[0].Mid(1) + FString::Printf(TEXT(" -NoTraffic -NoCruiseTraffic -FlightReplay=\"%s\""), *FPaths::ConvertRelativePathToFull(Path)));
	return true;
}

void AFlightSimGameMode::ShowMenu()
{
	UGameViewportClient* Viewport = GetWorld()->GetGameViewport();
	if (!Viewport)
	{
		return;
	}
	const FFlightSetup Setup = LastSetup.IsSet() ? LastSetup.GetValue() : FFlightSetup::FromCommandLine(*LiveWeather::UserCommandLine());
	const TSharedRef<SFlightStartMenu> Widget = SNew(SFlightStartMenu)
		.Setup(Setup)
		.OnFly(TDelegate<void(const FFlightSetup&)>::CreateUObject(this, &AFlightSimGameMode::Fly));
	Menu = Widget;
	Viewport->AddViewportWidgetContent(Menu.ToSharedRef(), 100);
	// The player has usually logged in before StartPlay shows the menu, so the cursor and the
	// focus are handed over here as well as in HandleStartingNewPlayer.
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		PC->SetShowMouseCursor(true);
		PC->SetInputMode(FInputModeUIOnly().SetWidgetToFocus(Menu).SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock));
	}
	UGameplayStatics::SetGamePaused(this, true);
	UE_LOG(LogFlightSimWorld, Log, TEXT("Start menu shown"));
	// -MenuTest="click 0.3,0.2|type KORD|key Enter|wheel 0.8,0.8,3|shot name" works the menu through Slate's
	// own input, a step every 0.6 s, as the mouse and keyboard would. Places are fractions of the window.
	FString Steps;
	if (FParse::Value(FCommandLine::Get(), TEXT("MenuTest="), Steps, false))
	{
		TArray<FString> List;
		Steps.ParseIntoArray(List, TEXT("|"));
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([List, At = 0, Next = FPlatformTime::Seconds() + 2.0](float) mutable
		{
			if (FPlatformTime::Seconds() < Next)
			{
				return true;
			}
			Next = FPlatformTime::Seconds() + 0.6;
			if (!List.IsValidIndex(At) || !GEngine || !GEngine->GameViewport)
			{
				FPlatformMisc::RequestExit(false, TEXT("MenuTest"));
				return false;
			}
			FString Verb, Rest;
			if (!List[At++].TrimStartAndEnd().Split(TEXT(" "), &Verb, &Rest))
			{
				return true;
			}
			FSlateApplication& Slate = FSlateApplication::Get();
			TArray<FString> Num;
			Rest.ParseIntoArray(Num, TEXT(","));
			const TSharedPtr<SWindow> Window = GEngine->GameViewport->GetWindow();
			const FGeometry View = GEngine->GameViewport->GetGameViewportWidget()->GetTickSpaceGeometry();
			const FVector2D Pos = Num.Num() >= 2 ? FVector2D(View.LocalToAbsolute(FVector2D(View.GetLocalSize()) * FVector2D(FCString::Atod(*Num[0]), FCString::Atod(*Num[1])))) : FVector2D::ZeroVector;
			const TSet<FKey> Down{ EKeys::LeftMouseButton };
			if (Verb == TEXT("click") || Verb == TEXT("move"))
			{
				FPointerEvent Move(0, Pos, Pos, TSet<FKey>(), EKeys::Invalid, 0, FModifierKeysState());
				Slate.ProcessMouseMoveEvent(Move, true);
				if (Verb == TEXT("click"))
				{
					FPointerEvent Press(0, Pos, Pos, Down, EKeys::LeftMouseButton, 0, FModifierKeysState());
					Slate.ProcessMouseButtonDownEvent(Window->GetNativeWindow(), Press);
					FPointerEvent Release(0, Pos, Pos, TSet<FKey>(), EKeys::LeftMouseButton, 0, FModifierKeysState());
					Slate.ProcessMouseButtonUpEvent(Release);
				}
			}
			else if (Verb == TEXT("wheel"))
			{
				FPointerEvent Wheel(0, Pos, Pos, TSet<FKey>(), EKeys::Invalid, Num.Num() > 2 ? FCString::Atof(*Num[2]) : 1.0f, FModifierKeysState());
				Slate.ProcessMouseWheelOrGestureEvent(Wheel, nullptr);
			}
			else if (Verb == TEXT("type"))
			{
				for (const TCHAR C : Rest)
				{
					FCharacterEvent Typed(C, FModifierKeysState(), 0, false);
					Slate.ProcessKeyCharEvent(Typed);
				}
			}
			else if (Verb == TEXT("key"))
			{
				FKeyEvent Key(FKey(*Rest), FModifierKeysState(), 0, false, 0, 0);
				Slate.ProcessKeyDownEvent(Key);
				Slate.ProcessKeyUpEvent(Key);
			}
			else if (Verb == TEXT("shot"))
			{
				FScreenshotRequest::RequestScreenshot(Rest + TEXT(".png"), true, false);
			}
			UE_LOG(LogFlightSimWorld, Log, TEXT("MenuTest: %s %s"), *Verb, *Rest);
			return true;
		}));
	}
	// -MenuAutoFly presses Fly after 3 s, and the menu is captured to Menu.png first, for testing.
	if (FParse::Param(FCommandLine::Get(), TEXT("MenuAutoFly")))
	{
		const double Start = FPlatformTime::Seconds();
		TWeakObjectPtr<AFlightSimGameMode> Self(this);
		bool bShot = false;
		MenuTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Self, Start, Widget, bShot, bPressed = false](float) mutable
		{
			if (!Self.IsValid())
			{
				return false;
			}
			if (!bShot && FPlatformTime::Seconds() - Start > 1.5)
			{
				bShot = true;
				FScreenshotRequest::RequestScreenshot(TEXT("Menu.png"), true, false);
			}
			if (!bPressed && FPlatformTime::Seconds() - Start > 3.0)
			{
				// Through the button, so the menu's own checks run. A refused setup stays on the menu,
				// which is captured to MenuError.png before the test quits, since the paused world
				// would never end the flight test.
				bPressed = true;
				Widget->PressFly();
				if (Widget->GetError().IsEmpty())
				{
					return false;
				}
				UE_LOG(LogFlightSimWorld, Log, TEXT("Start menu refused: %s"), *Widget->GetError().ToString());
				FScreenshotRequest::RequestScreenshot(TEXT("MenuError.png"), true, false);
			}
			if (bPressed && FPlatformTime::Seconds() - Start > 4.5)
			{
				FPlatformMisc::RequestExit(false, TEXT("MenuAutoFly"));
				return false;
			}
			return true;
		}));
	}
}

void AFlightSimGameMode::Fly(const FFlightSetup& Setup)
{
	if (BaseCommandLine.IsEmpty())
	{
		BaseCommandLine = WithoutSetupFlags(FCommandLine::Get());
	}
	LastSetup = Setup;
	const FString Cmd = BaseCommandLine + Setup.ToArgs() + TEXT(" -MenuDone");
	FCommandLine::Set(*Cmd);
	UE_LOG(LogFlightSimWorld, Log, TEXT("Flying:%s"), *Setup.ToArgs());
	if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport(); Viewport && Menu.IsValid())
	{
		Viewport->RemoveViewportWidgetContent(Menu.ToSharedRef());
	}
	Menu.Reset();
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		PC->SetShowMouseCursor(false);
		PC->SetInputMode(FInputModeGameOnly());
	}
	UGameplayStatics::SetGamePaused(this, false);
	UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this, true)));
}

void AFlightSimGameMode::ReturnToMenu()
{
	if (BaseCommandLine.IsEmpty())
	{
		BaseCommandLine = WithoutSetupFlags(FCommandLine::Get());
	}
	if (!LastSetup.IsSet())
	{
		LastSetup = FFlightSetup::FromCommandLine(*LiveWeather::UserCommandLine());
	}
	FCommandLine::Set(*(BaseCommandLine + TEXT(" -ShowMenu")));
	UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this, true)));
}

void AFlightSimGameMode::StartPlay()
{
	// Everything here must be in place before actors begin play: JSBSim reads its start position
	// and finds the runway with its first ground trace.
	SetUpWorld();
	if (!FParse::Param(FCommandLine::Get(), TEXT("NoTraffic")))
	{
		// It waits for the departure airport's OpenStreetMap data before the first aircraft appears.
		GetWorld()->SpawnActor<ATrafficActor>();
	}
	// The cruise traffic is cheap and only appears above 10,000 ft (or with -TcasTest).
	GetWorld()->SpawnActor<ACruiseTrafficActor>();
	Super::StartPlay();
	// The menu comes up when nothing on the command line says how to start.
	const TCHAR* Cmd = FCommandLine::Get();
	const bool bSetUp = FParse::Param(Cmd, TEXT("MenuDone")) || FParse::Param(Cmd, TEXT("FlightTest")) || FParse::Param(Cmd, TEXT("NoMenu"))
		|| FCString::Stristr(Cmd, TEXT("-Airport=")) || FCString::Stristr(Cmd, TEXT("-Aircraft=")) || FCString::Stristr(Cmd, TEXT("-Gate=")) || FCString::Stristr(Cmd, TEXT("-Approach="))
		|| FCString::Stristr(Cmd, TEXT("-Route=")) || FCString::Stristr(Cmd, TEXT("-Runway="));
	if (FParse::Param(Cmd, TEXT("ShowMenu")) || (!bSetUp && !FApp::IsUnattended()))
	{
		ShowMenu();
	}
	else if (!FParse::Param(Cmd, TEXT("NoPanels")))
	{
		ShowPanels();
	}
}

void AFlightSimGameMode::ShowPanels()
{
	UGameViewportClient* Viewport = GetWorld()->GetGameViewport();
	if (!Viewport)
	{
		return;
	}
	Panels = SNew(SFlightPanels)
		.World(GetWorld())
		.OnRestart(TDelegate<void(const FFlightSetup&)>::CreateUObject(this, &AFlightSimGameMode::Fly))
		.OnMenu(FSimpleDelegate::CreateUObject(this, &AFlightSimGameMode::ReturnToMenu));
	Viewport->AddViewportWidgetContent(Panels.ToSharedRef(), 50);
	// The world map: above the panels but clear of their button column, hidden until opened.
	WorldMapHolder = SNew(SBox)
		.Padding(FMargin(120, 56, 16, 16))
		.Visibility_Lambda([this] { return bWorldMapOpen ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
		[
			SAssignNew(WorldMap, SWorldMap)
			.World(GetWorld())
			.OnClose(FSimpleDelegate::CreateUObject(this, &AFlightSimGameMode::ToggleWorldMap))
		];
	Viewport->AddViewportWidgetContent(WorldMapHolder.ToSharedRef(), 55);
	if (FParse::Param(FCommandLine::Get(), TEXT("WorldMap")))
	{
		ToggleWorldMap();
	}
	// The cursor stays on screen for the panels; the mouse only steers the camera while the right
	// button is held, and the keyboard goes to the aircraft.
	Viewport->SetMouseCaptureMode(EMouseCaptureMode::CaptureDuringRightMouseDown);
	Viewport->SetHideCursorDuringCapture(true);
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		PC->SetShowMouseCursor(true);
		PC->SetInputMode(FInputModeGameAndUI().SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock).SetHideCursorDuringCapture(true));
	}
	// -Panel=Nav (ATC, Flight, Nav, Autopilot, Aircraft, Location, Map, Controls, Options) opens one, for screenshots.
	FString Open;
	if (FParse::Value(FCommandLine::Get(), TEXT("Panel="), Open))
	{
		static const TCHAR* Names[] = { TEXT("ATC"), TEXT("Flight"), TEXT("Nav"), TEXT("Autopilot"), TEXT("Aircraft"), TEXT("Location"), TEXT("Map"), TEXT("Controls"), TEXT("Options") };
		for (int32 K = 0; K < UE_ARRAY_COUNT(Names); ++K)
		{
			if (Open.Equals(Names[K], ESearchCase::IgnoreCase))
			{
				Panels->Toggle(SFlightPanels::EPanel(K));
			}
		}
	}
}

void AFlightSimGameMode::ToggleWorldMap()
{
	if (!WorldMap.IsValid())
	{
		return;
	}
	bWorldMapOpen = !bWorldMapOpen;
	if (bWorldMapOpen)
	{
		WorldMap->Recentre();
	}
}

void AFlightSimGameMode::EndPlay(const EEndPlayReason::Type Reason)
{
	if (MenuTicker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(MenuTicker);
	}
	if (Menu.IsValid())
	{
		if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport())
		{
			Viewport->RemoveViewportWidgetContent(Menu.ToSharedRef());
		}
		Menu.Reset();
	}
	if (Panels.IsValid())
	{
		if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport())
		{
			Viewport->RemoveViewportWidgetContent(Panels.ToSharedRef());
			if (WorldMapHolder.IsValid())
			{
				Viewport->RemoveViewportWidgetContent(WorldMapHolder.ToSharedRef());
			}
		}
		Panels.Reset();
		WorldMap.Reset();
		WorldMapHolder.Reset();
	}
	GetWorldTimerManager().ClearTimer(AirportTimer);
	GetWorldTimerManager().ClearTimer(AirportBuildTimer);
	GetWorldTimerManager().ClearTimer(DayTimer);
	if (Terrain)
	{
		Terrain->Stop();
		Terrain.Reset();
	}
	Super::EndPlay(Reason);
}

void AFlightSimGameMode::SetUpWorld()
{
	UWorld* World = GetWorld();
	{
		const double Start = FPlatformTime::Seconds();
		for (const FAircraftType& T : FAircraftType::All())
		{
			AircraftAssets.Add(LoadObject<UObject>(nullptr, *T.Mesh));
			if (!T.bPiston)
			{
				AircraftAssets.Add(LoadObject<UObject>(nullptr, *(FPaths::GetPath(T.Mesh) + TEXT("/AS_Gear.AS_Gear")), nullptr, LOAD_NoWarn));
			}
		}
		UE_LOG(LogFlightSimWorld, Log, TEXT("Aircraft models loaded in %.0f ms"), (FPlatformTime::Seconds() - Start) * 1000.0);
	}
	ACesiumGeoreference* Geo = ACesiumGeoreference::GetDefaultGeoreference(World);
	FAirportDatabase& Db = FAirportDatabase::Get();

	FString Icao = TEXT("KSFO"), Ident = TEXT("28L");
	FParse::Value(FCommandLine::Get(), TEXT("Airport="), Icao);
	FParse::Value(FCommandLine::Get(), TEXT("Runway="), Ident);
	FAirport* Airport = Db.Find(Icao);
	if (!Airport)
	{
		UE_LOG(LogFlightSimWorld, Error, TEXT("Airport %s is not in Data/runways.json; using KSFO"), *Icao);
		Airport = Db.Find(TEXT("KSFO"));
	}
	if (!Airport || !Geo)
	{
		UE_LOG(LogFlightSimWorld, Error, TEXT("No airport data or no georeference; leaving the level as it is"));
		return;
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("StandReport")))
	{
		FAirport::ReportStands();
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("MetarTest")))
	{
		LiveWeather::SelfTest();
	}
	// -LiveWeather adds the airport's METAR as -Wind=, -Clouds= and so on, before anything reads them.
	LiveWeather::ApplyToCommandLine(Airport->Icao);
	// -Weather= does the same with weather made up for the place and the season.
	FlightWeather::ApplyToCommandLine(Airport->Lat);
	TaxiSeed = 0;
	ArrivalIcao.Reset();
	ArrivalGate.Reset();
	if (!FParse::Value(FCommandLine::Get(), TEXT("VaryTaxi="), TaxiSeed) && !FParse::Param(FCommandLine::Get(), TEXT("FlightTest")))
	{
		TaxiSeed = (FPlatformTime::Cycles() | 1u);
	}
	if (Ident.Equals(TEXT("AUTO"), ESearchCase::IgnoreCase))
	{
		Ident = PickRunway(*Airport);
		// Everything after this, and a saved flight or a replay, sees the runway itself.
		FCommandLine::Set(*FString(FCommandLine::Get()).Replace(TEXT("-Runway=AUTO"), *(TEXT("-Runway=") + Ident)));
	}
	FRunway* Rwy = nullptr;
	int32 End = 0;
	for (FRunway& R : Airport->Runways)
	{
		for (int32 E = 0; E < 2; ++E)
		{
			if (R.Ends[E].Ident.Equals(Ident, ESearchCase::IgnoreCase))
			{
				Rwy = &R;
				End = E;
			}
		}
	}
	if (!Rwy)
	{
		Rwy = &Airport->Runways[0];
		for (FRunway& R : Airport->Runways)
		{
			Rwy = R.LengthM > Rwy->LengthM ? &R : Rwy;
		}
		UE_LOG(LogFlightSimWorld, Warning, TEXT("%s has no runway %s; using %s"), *Airport->Icao, *Ident, *Rwy->Ends[0].Ident);
	}

	Terrain = MakeShared<FOpenTerrainServer>();
	const bool bServing = Terrain->Start();
	const UCesiumIonServer* Ion = UCesiumIonServer::GetDefaultServer();
	bOpenWorld = bServing && (FParse::Param(FCommandLine::Get(), TEXT("OpenWorld")) || !Ion || Ion->DefaultIonAccessToken.IsEmpty());

	// Both georeferences go to the threshold, so the aircraft starts near Unreal's origin.
	// A gate start needs the stands from OpenStreetMap, so it waits for them (up to 100 s). A
	// runway start only needs the runways; its taxiways arrive later and the airport is rebuilt.
	const bool bNeedsStands = FCString::Stristr(FCommandLine::Get(), TEXT("-Gate=")) != nullptr;
	Terrain->PrepareBlocking(*Airport, bNeedsStands ? 100.0 : 20.0);
	const FRunwayEnd& Start = Rwy->Ends[End];
	DepartureIcao = Airport->Icao;
	DepartureIdent = Start.Ident;
	DepartureLat = Start.Lat;
	DepartureLon = Start.Lon;
	const double StartH = Rwy->HeightM[End];
	Geo->SetOriginLongitudeLatitudeHeight(FVector(Start.Lon, Start.Lat, StartH));
	if (AGeoReferencingSystem* Epic = AGeoReferencingSystem::GetGeoReferencingSystem(World))
	{
		Epic->OriginLatitude = Start.Lat;
		Epic->OriginLongitude = Start.Lon;
		Epic->OriginAltitude = StartH;
		Epic->ApplySettings();
	}

	if (bOpenWorld)
	{
		for (TActorIterator<ACesium3DTileset> It(World); It; ++It)
		{
			if (It->GetTilesetSource() == ETilesetSource::FromCesiumIon)
			{
				It->Destroy();
			}
		}
		ACesium3DTileset* Globe = World->SpawnActor<ACesium3DTileset>();
		Globe->SetTilesetSource(ETilesetSource::FromUrl);
		Globe->SetUrl(Terrain->LayerUrl());
		// Never draw a hole where a tile is still loading: the parent stays until its children are
		// in. Holes left the edge skirts of the loaded tiles standing as walls, as along the coast.
		// A finer terrain error (12 instead of Cesium's 16) and imagery picked at 1.25 pixels
		// instead of 2 sharpen the ground, with a 1 GB tile cache so it isn't reloaded at once.
		Globe->ForbidHoles = true;
		Globe->SetEnableWaterMask(!FParse::Param(FCommandLine::Get(), TEXT("NoWaterMask")));   // the server's tiles carry one; see BuildTile
		// Cesium's water layer, with its wave parameters scaled (-WaterParam=Name:factor,... to try
		// others). Cesium copies a dynamic instance's values onto each tile's own material.
		if (UMaterialInterface* WaterBase = LoadObject<UMaterialInterface>(nullptr, TEXT("/CesiumForUnreal/Materials/Instances/MI_CesiumThreeOverlaysAndClippingAndWater.MI_CesiumThreeOverlaysAndClippingAndWater")))
		{
			UMaterialInstanceDynamic* Water = UMaterialInstanceDynamic::Create(WaterBase, Globe);
			// Cesium's waves repeat every 120 m, which showed in rows from approach heights, and its
			// near-mirror surface made those rows glitter: tiles 1.7 times larger, softer normals and a
			// little roughness.
			TMap<FString, double> Factor = { { TEXT("Default Distant Water Scale"), 1.7 }, { TEXT("Default Distant Normal Strength"), 0.45 },
				{ TEXT("Default Distant Normal StrengthB"), 0.45 }, { TEXT("WaterRoughness"), 25.0 } };
			FString Spec;
			FParse::Value(FCommandLine::Get(), TEXT("WaterParam="), Spec);
			TArray<FString> Items;
			Spec.ParseIntoArray(Items, TEXT(","));
			for (const FString& It : Items)
			{
				FString N, V;
				if (It.Split(TEXT(":"), &N, &V))
				{
					Factor.Add(N.Replace(TEXT("_"), TEXT(" ")), FCString::Atod(*V));
				}
			}
			TArray<FMaterialParameterInfo> Infos;
			TArray<FGuid> Ids;
			Water->GetAllScalarParameterInfo(Infos, Ids);
			for (const FMaterialParameterInfo& Info : Infos)
			{
				float Default = 0;
				Water->GetScalarParameterDefaultValue(Info, Default);
				if (const double* F = Factor.Find(Info.Name.ToString()))
				{
					Water->SetScalarParameterValueByInfo(Info, float(Default * *F));
					UE_LOG(LogFlightSimWorld, Log, TEXT("Water: %s %.4g x %.3g"), *Info.Name.ToString(), Default, *F);
				}
			}
			Globe->SetWaterMaterial(Water);
		}
		// Kept small because graphics memory was seen to grow in 537 MB steps, and one that lands in flight
		// stops the picture for over 100 ms on a Mac short of memory (docs/MANUAL.md, Performance).
		Globe->MaximumCachedBytes = 512ll * 1024 * 1024;
		Globe->SetMaximumScreenSpaceError(12.0);
		const bool bOpenPictures = UseOpenImagery();
		UCesiumUrlTemplateRasterOverlay* Imagery = NewObject<UCesiumUrlTemplateRasterOverlay>(Globe, bOpenPictures ? TEXT("OpenImagery") : TEXT("EsriWorldImagery"));
		// blankTile=false: where there is no photo this close, Esri says so, and Cesium stretches the next
		// one up. Without it a white tile reading "Map data not yet available" comes, and covered Sept-Iles.
		Imagery->TemplateUrl = bOpenPictures ? Terrain->ImageryUrl() : FString(TEXT("https://services.arcgisonline.com/ArcGIS/rest/services/World_Imagery/MapServer/tile/{z}/{reverseY}/{x}?blankTile=false"));
		Imagery->MaximumLevel = bOpenPictures ? FOpenImageryServer::MaxLevel : 19;
		Imagery->SetMaximumScreenSpaceError(1.25);
		if (bOpenPictures)
		{
			// Cesium's 20 at a time is meant for a server far away. Nearly all of these wait on this one's cache.
			Imagery->SetMaximumSimultaneousTileLoads(48);
		}
		Globe->AddInstanceComponent(Imagery);
		Imagery->RegisterComponent();
		UE_LOG(LogFlightSimWorld, Log, TEXT("Open world: terrain %s with %s"), *Terrain->LayerUrl(), bOpenPictures ? TEXT("open imagery") : TEXT("Esri World Imagery"));
	}
	else
	{
		UE_LOG(LogFlightSimWorld, Log, TEXT("Cesium ion world"));
	}

	SetUpTimeOfDay(Start.Lon);
	SetUpWeather(StartH);
	FitStartGate(*Airport);
	SpawnAirport(*Airport);
	// The city around the airports (-NoCity leaves it out). Cesium ion's terrain isn't the one its
	// heights come from, so only in the open world.
	if (bOpenWorld && !FParse::Param(FCommandLine::Get(), TEXT("NoCity")))
	{
		ACityScenery* City = World->SpawnActor<ACityScenery>();
		City->Init(Terrain);
		City->SetLightBrightness(LightBrightness);
	}
	// Masts, towers, chimneys and wind turbines round the departure airport (-NoObstacles leaves them out).
	if (bServing && !FParse::Param(FCommandLine::Get(), TEXT("NoObstacles")))
	{
		AObstacleActor* Obs = World->SpawnActor<AObstacleActor>();
		Obs->Init(Terrain, *Airport);
		Obs->SetLightBrightness(LightBrightness);
	}
	// Landmarks near the start (-NoLandmarks leaves them out).
	if (!FParse::Param(FCommandLine::Get(), TEXT("NoLandmarks")))
	{
		ALandmarkActor* Marks = World->SpawnActor<ALandmarkActor>();
		Marks->Init(Start.Lat, Start.Lon);
		Marks->SetLightBrightness(LightBrightness);
	}
	// Street lights and the far lights of towns at night (-NoNightLights leaves them out).
	if (bServing && !FParse::Param(FCommandLine::Get(), TEXT("NoNightLights")))
	{
		ANightLights* Lights = World->SpawnActor<ANightLights>();
		Lights->Init(Terrain);
		Lights->SetLightBrightness(LightBrightness);
	}

	// Line the aircraft's nose up its length plus 15 m in from the runway end, so all of it is on the pavement, or with
	// -Approach=N on a 3 degree glide path N nautical miles out, its main gear (37 m behind the
	// nose) aimed at the point 305 m past the threshold.
	if (TActorIterator<AAircraftPawn> It(World); It)
	{
		AAircraftPawn* Pawn = *It;
		const FApproachRunway Runway = MakeApproach(*Airport, *Rwy, End, Geo);
		const double HeadingDeg = Runway.HeadingDeg;
		const double Thr = Start.DisplacedM;
		const FRotator Facing(0, FMath::RadiansToDegrees(FMath::Atan2(Runway.Along.Y, Runway.Along.X)), 0);
		Pawn->SetApproachRunway(Runway);
		Pawn->SetExposureRange(ExposureMin, ExposureMax, DeckExposureMin);
		Pawn->SetLightBrightness(LightBrightness);
		// The georeference keeps JSBSim's ground trace and the terrain server agreeing when the
		// trace finds nothing yet (over water, or before tiles stream in).
		TWeakPtr<FOpenTerrainServer> WeakTerrain = Terrain;
		Pawn->FDM->FallbackGroundHeight = [WeakTerrain](double Lat, double Lon)
		{
			const TSharedPtr<FOpenTerrainServer> T = WeakTerrain.Pin();
			return T ? T->GroundHeightNow(Lat, Lon) : FGeoid::Height(Lat, Lon);
		};

		// -Wind=270/15 (from degrees true / knots at 10 m), -Gust=10 (knots more at most) and
		// -Turbulence=light, moderate or severe.
		FString Wind, Turb;
		double Gust = 0;
		FParse::Value(FCommandLine::Get(), TEXT("Gust="), Gust);
		FParse::Value(FCommandLine::Get(), TEXT("Turbulence="), Turb);
		const int32 Severity = Turb == TEXT("light") ? 3 : Turb == TEXT("moderate") ? 4 : Turb == TEXT("severe") ? 6 : 0;
		FString From, Speed;
		if (FParse::Value(FCommandLine::Get(), TEXT("Wind="), Wind) && Wind.Split(TEXT("/"), &From, &Speed))
		{
			Pawn->SetWeather(FCString::Atod(*From), FCString::Atod(*Speed), Gust, Severity);
			UE_LOG(LogFlightSimWorld, Log, TEXT("Wind %s, gusts %.0f kt, turbulence %s"), *Wind, Gust, Turb.IsEmpty() ? TEXT("none") : *Turb);
		}
		else if (Severity > 0 || Gust > 0)
		{
			Pawn->SetWeather(0, 0, Gust, Severity);
		}

		double ApproachNm = 0, ApproachKts = Pawn->GetType().ApproachKts;
		FParse::Value(FCommandLine::Get(), TEXT("Approach="), ApproachNm);
		FParse::Value(FCommandLine::Get(), TEXT("ApproachSpeed="), ApproachKts);
		if (ApproachNm > 0)
		{
			const double D = ApproachNm * 1852.0;
			const double GearAlong = Thr + 305.0 - D;
			// -ApproachOffset=M starts M metres right of the centreline (negative: left), 300 m below
			// the glide path and turned 30 degrees towards it, to test the intercept and capture.
			double Offset = 0;
			FParse::Value(FCommandLine::Get(), TEXT("ApproachOffset="), Offset);
			const double Below = Offset != 0 ? 300.0 : 0.0;
			const FVector Nose = AAirportActor::RunwayPoint(*Rwy, End, GearAlong + Pawn->GetType().MainGearX, Offset, D * FMath::Tan(FMath::DegreesToRadians(3.0)) - Below, Geo);
			Pawn->SetActorLocationAndRotation(Nose, Facing + FRotator(0, Offset > 0 ? -30.0 : Offset < 0 ? 30.0 : 0.0, 0));
			Pawn->SetApproachStart(ApproachKts);
			UE_LOG(LogFlightSimWorld, Log, TEXT("Aircraft on a %.1f nm final to %s runway %s at %.0f kt, heading %.1f"),
				ApproachNm, *Airport->Icao, *Start.Ident, ApproachKts, HeadingDeg);
		}
		else if (FString GateRef; FParse::Value(FCommandLine::Get(), TEXT("Gate="), GateRef))
		{
			// -Gate=B12: the nose on the stand's stop mark, facing in, engines idling and the
			// parking brake set. U calls the pushback tug.
			if (const FStand* Stand = Airport->FindStand(GateRef))
			{
				// -GateBack=M starts M metres short of the stop mark, to test the docking board.
				double Back = 0, StartLat = Stand->Lat, StartLon = Stand->Lon, AheadLat, AheadLon;
				if (FParse::Value(FCommandLine::Get(), TEXT("GateBack="), Back) && Back > 0)
				{
					Geo::Offset(Stand->Lat, Stand->Lon, Stand->HeadingDeg + 180.0, Back, StartLat, StartLon);
				}
				Geo::Offset(StartLat, StartLon, Stand->HeadingDeg, 20.0, AheadLat, AheadLon);
				const FVector Nose = Geo->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(StartLon, StartLat, Airport->SurfaceHeight(StartLat, StartLon)));
				const FVector Ahead = Geo->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(AheadLon, AheadLat, Airport->SurfaceHeight(AheadLat, AheadLon)));
				Pawn->SetActorLocationAndRotation(Nose, FRotator(0, (Ahead - Nose).Rotation().Yaw, 0));
				Pawn->SetParkedAtGate();
				TArray<FVector2D> TaxiPath;
				FString TaxiText;
				if (PlanTaxi(Stand->Lat, Stand->Lon, TaxiPath, TaxiText))
				{
					Pawn->SetTaxiRoute(TaxiPath, TaxiText);
				}
				UE_LOG(LogFlightSimWorld, Log, TEXT("Aircraft at %s stand %s (%.6f, %.6f), heading %.1f%s"), *Airport->Icao, *Stand->Ref,
					Stand->Lat, Stand->Lon, Stand->HeadingDeg, Stand->bHasGate ? TEXT(", beside its gate") : TEXT(""));
			}
			else
			{
				TArray<FString> Refs;
				for (const FStand& St : Airport->Stands)
				{
					Refs.Add(St.Ref);
				}
				Refs.Sort();
				UE_LOG(LogFlightSimWorld, Warning, TEXT("%s has no stand %s in OpenStreetMap; it has %s. Starting on the runway."), *Airport->Icao, *GateRef,
					Refs.IsEmpty() ? TEXT("none") : *FString::Join(Refs, TEXT(" ")));
				Pawn->SetActorLocationAndRotation(AAirportActor::RunwayPoint(*Rwy, End, Pawn->GetType().LengthM() + 15.0, 0, 0, Geo), Facing);
			}
		}
		else
		{
			Pawn->SetActorLocationAndRotation(AAirportActor::RunwayPoint(*Rwy, End, Pawn->GetType().LengthM() + 15.0, 0, 0, Geo), Facing);
			UE_LOG(LogFlightSimWorld, Log, TEXT("Aircraft on %s runway %s (%.6f, %.6f, %.1f m), heading %.1f"), *Airport->Icao,
				*Start.Ident, Start.Lat, Start.Lon, StartH, HeadingDeg);
		}
		// -Resume=file: a flight saved from the Session panel carries on where it was, at its
		// speed, with its flaps, gear, fuel and autopilot. The route and weather come back through
		// the saved setup flags.
		if (FString ResumePath; FParse::Value(FCommandLine::Get(), TEXT("Resume="), ResumePath))
		{
			TArray<FString> Lines;
			TMap<FString, FString> Saved;
			FFileHelper::LoadFileToStringArray(Lines, *ResumePath);
			for (const FString& L : Lines)
			{
				FString K, V;
				if (L.Split(TEXT("="), &K, &V))
				{
					Saved.Add(K, V);
				}
			}
			if (Saved.Contains(TEXT("lat")) && Saved.Contains(TEXT("lon")) && Saved.Contains(TEXT("height")))
			{
				const double Lat = FCString::Atod(*Saved[TEXT("lat")]), Lon = FCString::Atod(*Saved[TEXT("lon")]), H = FCString::Atod(*Saved[TEXT("height")]);
				const double Hdg = Saved.Contains(TEXT("heading")) ? FCString::Atod(*Saved[TEXT("heading")]) : 0.0;
				double AheadLat, AheadLon;
				Geo::Offset(Lat, Lon, Hdg, 100.0, AheadLat, AheadLon);
				const FVector At = Geo->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(Lon, Lat, H));
				const FVector Ahead = Geo->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(AheadLon, AheadLat, H));
				FRotator Rot = (Ahead - At).Rotation();
				Rot.Pitch = 0;
				Pawn->SetActorLocationAndRotation(At, Rot);
				Pawn->SetResumeStart(Saved);
				UE_LOG(LogFlightSimWorld, Log, TEXT("Resumed the flight saved %s at %.5f, %.5f, %.0f m, heading %.0f"),
					Saved.Contains(TEXT("saved")) ? *Saved[TEXT("saved")] : TEXT("?"), Lat, Lon, H, Hdg);
			}
			else
			{
				UE_LOG(LogFlightSimWorld, Warning, TEXT("Resume: could not read %s"), *ResumePath);
			}
		}
	}

	GetWorldTimerManager().SetTimer(AirportTimer, this, &AFlightSimGameMode::UpdateAirports, 2.0f, true, 1.0f);
	GetWorldTimerManager().SetTimer(AirportBuildTimer, this, &AFlightSimGameMode::BuildNextAirport, 0.3f, true, 1.1f);

	// -RunwayShot: watch from a still camera 60 m (or -RunwayShotHeight=) above the runway, behind the threshold markings,
	// so the flight test's screenshots show the paint (from the aircraft's camera, blur hides it).
	// -ShotCamera=lat,lon,height,lat,lon instead puts it anywhere: height metres above the start
	// threshold, looking at the second point at the threshold's height.
	FString ShotCamera;
	TArray<FString> Shot;
	if (FParse::Value(FCommandLine::Get(), TEXT("ShotCamera="), ShotCamera, /*bShouldStopOnSeparator=*/false))
	{
		ShotCamera.ParseIntoArray(Shot, TEXT(","));
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("RunwayShot")) || Shot.Num() == 5)
	{
		double ShotHeight = 60;
		FParse::Value(FCommandLine::Get(), TEXT("RunwayShotHeight="), ShotHeight);
		FVector Eye = AAirportActor::RunwayPoint(*Rwy, End, -40, 0, ShotHeight, Geo);
		FVector Look = AAirportActor::RunwayPoint(*Rwy, End, 160, 0, 0, Geo);
		if (Shot.Num() == 5)
		{
			auto At = [&](int32 I, double H)
			{
				return Geo->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(FCString::Atod(*Shot[I + 1]), FCString::Atod(*Shot[I]), StartH + H));
			};
			Eye = At(0, FCString::Atod(*Shot[2]));
			Look = At(3, 0);
		}
		ACameraActor* Cam = World->SpawnActor<ACameraActor>(Eye, (Look - Eye).Rotation());
		FPostProcessSettings& PP = Cam->GetCameraComponent()->PostProcessSettings;
		PP.bOverride_MotionBlurAmount = PP.bOverride_AutoExposureMinBrightness = PP.bOverride_AutoExposureMaxBrightness = true;
		PP.MotionBlurAmount = 0;
		PP.AutoExposureMinBrightness = float(ExposureMin);
		PP.AutoExposureMaxBrightness = float(ExposureMax);
		FTimerHandle Once;
		GetWorldTimerManager().SetTimer(Once, FTimerDelegate::CreateWeakLambda(this, [this, Cam]
		{
			if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
			{
				PC->SetViewTarget(Cam);
			}
		}), 0.5f, false);
	}
}

bool AFlightSimGameMode::IsRnavOnly(const FAirport& Airport, const FRunway& Rwy)
{
	return !(Airport.FrequencyMhz(TEXT("TOWER")) > 0 && Rwy.LengthM >= 1800.0 && Rwy.Surface == FRunway::ESurface::Paved);
}

FApproachRunway AFlightSimGameMode::MakeApproach(const FAirport& Airport, const FRunway& Rwy, int32 End, const ACesiumGeoreference* Geo)
{
	FApproachRunway R;
	const double Thr = Rwy.Ends[End].DisplacedM;
	R.Threshold = AAirportActor::RunwayPoint(Rwy, End, Thr, 0, 0, Geo);
	R.Along = (AAirportActor::RunwayPoint(Rwy, End, Thr + 100, 0, 0, Geo) - R.Threshold).GetSafeNormal();
	R.Up = (AAirportActor::RunwayPoint(Rwy, End, Thr, 0, 100, Geo) - R.Threshold).GetSafeNormal();
	R.HeadingDeg = FMath::Fmod(Rwy.HeadingDeg() + (End ? 180.0 : 0.0) + 360.0, 360.0);
	R.LengthM = Rwy.LengthM - Thr;
	R.WidthM = Rwy.WidthM;
	R.Name = Airport.Icao + TEXT(" ") + Rwy.Ends[End].Ident;
	// The game has no approach procedure data. A towered airport's long paved runways are taken
	// to have an ILS, and the rest an RNAV (GPS) approach flown to LNAV/VNAV minimums, whose
	// guidance (a 3 degree path from the threshold) the autopilot follows the same way.
	R.bRnav = IsRnavOnly(Airport, Rwy);
	R.bValid = true;
	return R;
}

bool AFlightSimGameMode::ApproachFor(const FString& Icao, int32 Runway, int32 End, FApproachRunway& Out) const
{
	const FAirport* A = FAirportDatabase::Get().Find(Icao);
	const ACesiumGeoreference* Geo = ACesiumGeoreference::GetDefaultGeoreference(GetWorld());
	if (!A || !Geo || !A->Runways.IsValidIndex(Runway) || !A->Runways[Runway].bResolved)
	{
		return false;
	}
	Out = MakeApproach(*A, A->Runways[Runway], End, Geo);
	return true;
}

bool AFlightSimGameMode::FindApproachRunway(const FVector& Location, double HeadingDeg, FApproachRunway& Out) const
{
	const ACesiumGeoreference* Geo = ACesiumGeoreference::GetDefaultGeoreference(GetWorld());
	double Best = TNumericLimits<double>::Max();
	for (const auto& Pair : Airports)
	{
		const FAirport* A = FAirportDatabase::Get().Find(Pair.Key);
		for (int32 Ri = 0; A && Ri < A->Runways.Num(); ++Ri)
		{
			for (int32 E = 0; E < 2 && A->Runways[Ri].bResolved; ++E)
			{
				const FApproachRunway R = MakeApproach(*A, A->Runways[Ri], E, Geo);
				const FVector To = R.Threshold - Location;
				const double Ahead = FVector::DotProduct(To, R.Along) / 100.0;   // metres before the threshold
				const double Off = FMath::Abs(FVector::DotProduct(To, FVector::CrossProduct(R.Up, R.Along))) / 100.0;
				if (FMath::Abs(FMath::FindDeltaAngleDegrees(HeadingDeg, R.HeadingDeg)) > 60.0 || Ahead < 500.0 || Ahead > 40000.0 || Off > 0.5 * Ahead + 1000.0)
				{
					continue;
				}
				// Prefer the runway most nearly straight ahead, then the nearer one.
				const double Score = Off + 0.1 * Ahead;
				if (Score < Best)
				{
					Best = Score;
					Out = R;
				}
			}
		}
	}
	return Best < TNumericLimits<double>::Max();
}

bool AFlightSimGameMode::PlanTaxi(double Lat, double Lon, TArray<FVector2D>& LonLatPath, FString& Text) const
{
	const FAirport* A = FAirportDatabase::Get().Find(DepartureIcao);
	TArray<FString> Via;
	if (!A || !A->FindTaxiRoute(Lat, Lon, DepartureLat, DepartureLon, LonLatPath, Via, TaxiSeed))
	{
		UE_LOG(LogFlightSimWorld, Log, TEXT("No taxi route to %s %s"), *DepartureIcao, *DepartureIdent);
		return false;
	}
	double Metres = 0;
	for (int32 K = 1; K < LonLatPath.Num(); ++K)
	{
		double Brg;
		Metres += AAircraftPawn::GreatCircle(LonLatPath[K - 1].Y, LonLatPath[K - 1].X, LonLatPath[K].Y, LonLatPath[K].X, Brg);
	}
	Text = DepartureIdent + (Via.IsEmpty() ? FString() : TEXT(" VIA ") + FString::Join(Via, TEXT(" ")));
	UE_LOG(LogFlightSimWorld, Log, TEXT("Taxi route to %s %s: %s, %.0f m"), *DepartureIcao, *DepartureIdent, *Text, Metres);
	return true;
}

void AFlightSimGameMode::FitStartGate(const FAirport& Airport)
{
	FString Ref, Id;
	FParse::Value(FCommandLine::Get(), TEXT("Gate="), Ref);
	FParse::Value(FCommandLine::Get(), TEXT("Aircraft="), Id);
	const FAircraftType& Type = FAircraftType::Find(Id);
	const FStand* Stand = Ref.IsEmpty() ? nullptr : Airport.FindStand(Ref);
	if (!Stand || Airport.StandTakes(*Stand, Type))
	{
		return;
	}
	// The flag is rewritten, as the parked aircraft, the AI traffic and the radio calls read it too.
	const FStand* Other = Airport.NearestStandFor(Type, Stand->Lat, Stand->Lon);
	FCommandLine::Set(*FString(FCommandLine::Get()).Replace(*(TEXT("-Gate=") + Ref), Other ? *(TEXT("-Gate=") + Other->Ref) : TEXT("")));
	UE_LOG(LogFlightSimWorld, Log, TEXT("%s stand %s is not built for the %s; %s"), *Airport.Icao, *Ref, *Type.Id,
		Other ? *FString::Printf(TEXT("using %s, %.0f m away"), *Other->Ref, Geo::DistanceM(Stand->Lat, Stand->Lon, Other->Lat, Other->Lon)) : TEXT("no stand here is, so starting on the runway"));
}

bool AFlightSimGameMode::PlanTaxiToGate(double Lat, double Lon, TArray<FVector2D>& LonLatPath, FString& Text) const
{
	double Brg;
	const FAirport* A = nullptr;
	double Best = 1e30;
	for (const FAirport* Near : FAirportDatabase::Get().Near(Lat, Lon, 6000.0))
	{
		const double D = AAircraftPawn::GreatCircle(Lat, Lon, Near->Lat, Near->Lon, Brg);
		if (!Near->Stands.IsEmpty() && D < Best)
		{
			Best = D;
			A = Near;
		}
	}
	if (!A)
	{
		UE_LOG(LogFlightSimWorld, Log, TEXT("No airport with stands near %.4f %.4f"), Lat, Lon);
		return false;
	}
	FString GateRef;
	FParse::Value(FCommandLine::Get(), TEXT("Gate="), GateRef);
	FString PlayerId;
	FParse::Value(FCommandLine::Get(), TEXT("Aircraft="), PlayerId);
	const FAircraftType& Type = FAircraftType::Find(PlayerId);
	const FStand* Stand = nullptr;
	if (TaxiSeed == 0)
	{
		Stand = GateRef.IsEmpty() ? nullptr : A->FindStand(GateRef);
	}
	else if (ArrivalIcao == A->Icao && !ArrivalGate.IsEmpty())
	{
		Stand = A->FindStand(ArrivalGate);   // asked again: the gate given before
	}
	else
	{
		// Any free gate built for the aircraft's size, other than the one it left.
		TArray<const FStand*> Free;
		for (const FStand& St : A->Stands)
		{
			if (St.bHasGate && A->StandTakes(St, Type) && !(A->Icao == DepartureIcao && St.Ref.Equals(GateRef, ESearchCase::IgnoreCase)) && !St.Ref.IsEmpty()
				&& AAirportActor::FitsAmongParked(*A, St, Type) && !AAirportActor::IsStandTaken(*A, St))
			{
				Free.Add(&St);
			}
		}
		// One whose bridge reaches the door, if there is any.
		if (Free.ContainsByPredicate([&](const FStand* St) { return FAirport::BridgeReaches(*St, Type); }))
		{
			Free.RemoveAll([&](const FStand* St) { return !FAirport::BridgeReaches(*St, Type); });
		}
		FRandomStream Pick(int32(TaxiSeed ^ GetTypeHash(A->Icao)));
		for (int32 Try = 0; Try < 8 && Free.Num() && !Stand; ++Try)
		{
			const FStand* St = Free[Pick.RandRange(0, Free.Num() - 1)];
			TArray<FVector2D> Path;
			TArray<FString> Ways;
			Stand = A->FindTaxiRoute(Lat, Lon, St->Lat, St->Lon, Path, Ways) ? St : nullptr;
		}
	}
	// Else the nearest, and a remote stand of the right size where no gate is free.
	for (int32 Pass = 0; Pass < 2 && !Stand; ++Pass)
	{
		Best = 1e30;
		for (const FStand& St : A->Stands)
		{
			if ((Pass == 0 && !St.bHasGate) || !A->StandTakes(St, Type) || !AAirportActor::FitsAmongParked(*A, St, Type) || AAirportActor::IsStandTaken(*A, St))
			{
				continue;
			}
			const double D = AAircraftPawn::GreatCircle(Lat, Lon, St.Lat, St.Lon, Brg);
			if (D < Best)
			{
				Best = D;
				Stand = &St;
			}
		}
	}
	if (Stand && TaxiSeed != 0)
	{
		ArrivalIcao = A->Icao;
		ArrivalGate = Stand->Ref;
	}
	TArray<FString> Via;
	if (!Stand || !A->FindTaxiRoute(Lat, Lon, Stand->Lat, Stand->Lon, LonLatPath, Via, TaxiSeed))
	{
		UE_LOG(LogFlightSimWorld, Log, TEXT("No taxi route to a gate at %s%s"), *A->Icao, Stand ? TEXT("") : *FString::Printf(TEXT(", none free is built for the %s"), *Type.Id));
		return false;
	}
	Text = TEXT("GATE ") + Stand->Name() + (Via.IsEmpty() ? FString() : TEXT(" VIA ") + FString::Join(Via, TEXT(" ")));
	UE_LOG(LogFlightSimWorld, Log, TEXT("Taxi route to %s gate %s: %s"), *A->Icao, *Stand->Ref, *Text);
	return true;
}

void AFlightSimGameMode::SetUpTimeOfDay(double Lon)
{
	// -Time=H is local solar time in hours; -Time=now is the real time at the airport today.
	double Hour = -1;
	FString TimeText;
	FDateTime Today;
	bool bNow = false;
	if (FParse::Value(FCommandLine::Get(), TEXT("Time="), TimeText))
	{
		bNow = TimeText.Equals(TEXT("now"), ESearchCase::IgnoreCase);
		if (bNow)
		{
			Today = FDateTime::UtcNow() + FTimespan::FromHours(Lon / 15.0);
			Hour = Today.GetHour() + Today.GetMinute() / 60.0;
		}
		else if (TimeText.IsNumeric())
		{
			Hour = FCString::Atod(*TimeText);
		}
	}
	for (TActorIterator<ACesiumSunSky> It(GetWorld()); It; ++It)
	{
		if (bNow)
		{
			It->Day = Today.GetDay();
			It->Month = Today.GetMonth();
			It->Year = Today.GetYear();
		}
		// Local solar time: a time zone of one hour per 15 degrees and no daylight saving. The sun is
		// worked out for the georeference origin (the start), and since the sun is the same direction
		// in the world from anywhere, that clock stays right as the aircraft flies away from it.
		It->TimeZone = FMath::RoundToDouble(Lon / 15.0);
		It->UseDaylightSavingTime = false;
		if (Hour >= 0)
		{
			It->SolarTime = FMath::Fmod(Hour, 24.0);
		}
		ClockTimeZone = It->TimeZone;
		if (It->DirectionalLight && SunDayIntensity < 0)
		{
			SunDayIntensity = It->DirectionalLight->Intensity;
		}
	}
	bDayCycle = !FParse::Param(FCommandLine::Get(), TEXT("FreezeTime"));
	ApplySun(false);
	if (bNow)
	{
		UE_LOG(LogFlightSimWorld, Log, TEXT("Real time at the airport: %s, %.2f h local solar time"), *Today.ToString(TEXT("%Y-%m-%d")), Hour);
	}
	UE_LOG(LogFlightSimWorld, Log, TEXT("Lights at %.0f, exposure EV %.1f to %.1f, day-night cycle %s"), LightBrightness, ExposureMin, ExposureMax, bDayCycle ? TEXT("on") : TEXT("frozen"));
	GetWorldTimerManager().SetTimer(DayTimer, this, &AFlightSimGameMode::UpdateDayCycle, 1.0f, true, 1.0f);
	GetWorldTimerManager().SetTimer(ResolutionTimer, this, &AFlightSimGameMode::HoldFrameRate, 0.1f, true);
}

// fs.Hide City 1 hides every actor whose class name contains City, and fs.Hide City 0 shows them again, to
// see what each part of the scene costs a frame. With a component's name after it, only those components.
static FAutoConsoleCommandWithWorldAndArgs HideCommand(TEXT("fs.Hide"), TEXT("fs.Hide ActorClass 0|1 [ComponentName]: hide part of the scene to measure it"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() < 2 || !World)
		{
			return;
		}
		int32 Actors = 0;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->GetClass()->GetName().Contains(Args[0]))
			{
				It->ForEachComponent<UPrimitiveComponent>(false, [&](UPrimitiveComponent* C)
				{
					if (Args.Num() < 3 || C->GetName().Contains(Args[2]))
					{
						C->SetHiddenInGame(Args[1] == TEXT("1"));
						++Actors;
					}
				});
			}
		}
		UE_LOG(LogFlightSimWorld, Log, TEXT("fs.Hide %s: %d components"), *FString::Join(Args, TEXT(" ")), Actors);
	}));

double AFlightSimGameMode::LocalSolarHours(double Lon) const
{
	TActorIterator<ACesiumSunSky> It(GetWorld());
	return It ? FMath::Fmod(It->SolarTime - ClockTimeZone + Lon / 15.0 + 48.0, 24.0) : -1.0;
}

void AFlightSimGameMode::UpdateDayCycle()
{
	const double Now = GetWorld()->GetRealTimeSeconds();
	const double RealDt = DayLastReal < 0 ? 0.0 : Now - DayLastReal;
	DayLastReal = Now;
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!bDayCycle || !Pawn || RealDt <= 0)
	{
		return;
	}
	// The aircraft's time dilation is the sim rate (0 while paused).
	const double GameDt = RealDt * Pawn->CustomTimeDilation;
	for (TActorIterator<ACesiumSunSky> It(GetWorld()); It; ++It)
	{
		double T = It->SolarTime + GameDt / 3600.0;
		if (T >= 24.0)
		{
			const FDateTime Next = FDateTime(It->Year, It->Month, It->Day) + FTimespan::FromDays(1.0);
			It->Year = Next.GetYear();
			It->Month = Next.GetMonth();
			It->Day = Next.GetDay();
			T -= 24.0;
		}
		It->SolarTime = T;
	}
	ApplySun(true);
	// A line every half hour of game time, so a long flight's day and night show in the log.
	DayLogClock += GameDt;
	if (DayLogClock >= 1800.0)
	{
		DayLogClock = 0;
		const double Lon = ACesiumGeoreference::GetDefaultGeoreference(GetWorld())->TransformUnrealPositionToLongitudeLatitudeHeight(Pawn->GetActorLocation()).X;
		UE_LOG(LogFlightSimWorld, Log, TEXT("Day: %.2f h local solar time at the aircraft, lights at %.0f, exposure EV %.1f to %.1f"), LocalSolarHours(Lon), LightBrightness, ExposureMin, ExposureMax);
	}
}

void AFlightSimGameMode::UpdateNightSky(const FVector& Up, double Night)
{
	UWorld* World = GetWorld();
	if (!NightSky)
	{
		UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_NightSky.M_NightSky"));
		if (!Sphere || !M)
		{
			return;
		}
		NightSky = World->SpawnActor<AStaticMeshActor>();
		NightSky->SetMobility(EComponentMobility::Movable);
		UStaticMeshComponent* C = NightSky->GetStaticMeshComponent();
		C->SetStaticMesh(Sphere);
		NightSkyMaterial = UMaterialInstanceDynamic::Create(M, this);
		C->SetMaterial(0, NightSkyMaterial);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetTranslucentSortPriority(-1000);   // behind every other see-through thing
		C->bNeverDistanceCull = true;
		NightSky->SetActorScale3D(FVector(2.0e6));   // the engine sphere is 1 m across: 1,000 km of radius
	}
	// Only once the dusk sky has faded enough for it to show; the stars come out last.
	const bool bShow = Night > 0.3;
	NightSky->SetActorHiddenInGame(!bShow);
	if (NightGlow)
	{
		NightGlow->GetLightComponent()->SetVisibility(bShow);
	}
	if (!bShow)
	{
		return;
	}
	const APlayerController* PC = World->GetFirstPlayerController();
	if (PC && PC->PlayerCameraManager)
	{
		NightSky->SetActorLocation(PC->PlayerCameraManager->GetCameraLocation());
	}
	const double Dark = FMath::SmoothStep(0.3, 1.0, Night);
	NightSkyMaterial->SetVectorParameterValue(TEXT("Up"), FLinearColor(Up));
	// The sky sphere is only drawn, and lights nothing, which left grass and fields pure black where
	// the glow of towns and stars leaves a real one just visible. So a faint light with no shadow
	// shines straight down.
	if (!NightGlow)
	{
		NightGlow = World->SpawnActor<ADirectionalLight>();
		NightGlow->SetMobility(EComponentMobility::Movable);
		UDirectionalLightComponent* L = Cast<UDirectionalLightComponent>(NightGlow->GetLightComponent());
		L->SetCastShadows(false);
		L->SetAtmosphereSunLight(false);
		L->SetSpecularScale(0.0f);
		L->SetLightColor(FLinearColor(0.80f, 0.86f, 1.0f));
		FParse::Value(FCommandLine::Get(), TEXT("-NightGlow="), NightGlowLux);
	}
	NightGlow->SetActorRotation((-Up).Rotation());
	NightGlow->GetLightComponent()->SetIntensity(float(NightGlowLux * Dark));
	NightSkyMaterial->SetVectorParameterValue(TEXT("Zenith"), FLinearColor(0.0011f, 0.0021f, 0.0058f) * float(Dark));
	NightSkyMaterial->SetVectorParameterValue(TEXT("Glow"), FLinearColor(0.018f, 0.011f, 0.006f) * float(Dark));
	NightSkyMaterial->SetScalarParameterValue(TEXT("Stars"), float(FMath::Pow(Dark, 3.0) * SkyClear));
}

void AFlightSimGameMode::HoldFrameRate()
{
	// 60 fps leaves the GPU 16.7 ms a frame. When it needs more, the world is drawn at fewer pixels and
	// scaled up, one step at a time, and goes back once there is room. Test runs keep the full picture
	// unless -AutoRes is given, so their pictures and timings compare.
	static const bool bOn = FParse::Param(FCommandLine::Get(), TEXT("AutoRes")) || !(FApp::IsUnattended() || FParse::Param(FCommandLine::Get(), TEXT("NoAutoRes")));
	static const float Steps[] = { 1.0f, 0.75f, 0.55f };   // of the pixels the engine would draw for this window
	IConsoleVariable* Screen = bOn ? IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage.Auto.PixelCountMultiplier")) : nullptr;
	if (!Screen)
	{
		return;
	}
	const double Now = FPlatformTime::Seconds(), Ms = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
	// A frame spent loading says nothing of the next ones.
	GpuMs += (FMath::Min(Ms, 25.0) - GpuMs) * 0.1;
	const int32 Step = GpuMs > 16.0 ? FMath::Min(ResolutionStep + 1, int32(UE_ARRAY_COUNT(Steps)) - 1) : GpuMs < 12.0 ? FMath::Max(ResolutionStep - 1, 0) : ResolutionStep;
	// Quick to help, slow to go back, so it doesn't hunt between two steps.
	if (Step == ResolutionStep || Now - ResolutionSince < (Step > ResolutionStep ? 3.0 : 10.0) || GetWorld()->GetTimeSeconds() < 8.0)
	{
		return;
	}
	UE_LOG(LogFlightSimWorld, Log, TEXT("The GPU takes %.1f ms a frame, so the world is drawn at %.0f%% of its usual pixels"), GpuMs, Steps[Step] * 100.0f);
	ResolutionStep = Step;
	ResolutionSince = Now;
	Screen->Set(Steps[Step], ECVF_SetByCode);
}

void AFlightSimGameMode::ApplySun(bool bPush)
{
	UWorld* World = GetWorld();
	ACesiumGeoreference* Geo = ACesiumGeoreference::GetDefaultGeoreference(World);
	// The sun's height is measured from the local up where the aircraft is (or the start before
	// there is one), since a long flight takes it far from the georeference origin.
	FVector Up = FVector::UpVector;
	const APlayerController* PC = World->GetFirstPlayerController();
	if (const APawn* Pawn = PC ? PC->GetPawn() : nullptr; Pawn && Geo)
	{
		const FVector Llh = Geo->TransformUnrealPositionToLongitudeLatitudeHeight(Pawn->GetActorLocation());
		Up = (Geo->TransformLongitudeLatitudeHeightPositionToUnreal(Llh + FVector(0, 0, 1000.0)) - Pawn->GetActorLocation()).GetSafeNormal();
	}
	double SunElevation = 45;
	for (TActorIterator<ACesiumSunSky> It(World); It; ++It)
	{
		It->UpdateSun();
		if (It->DirectionalLight)
		{
			// The light shines along its forward vector.
			SunElevation = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(-FVector::DotProduct(It->DirectionalLight->GetForwardVector(), Up), -1.0, 1.0)));
			// The sun lights the sky as well as the ground, so after it sets the light stays on (fading
			// out by 4 degrees below) to keep the dusk sky. But it still lights every face turned
			// towards it (buildings, jet bridges, the aircraft), and as the exposure opens up for dusk
			// that turns into a white glare. So its light on surfaces dims with the exposure (each EV
			// the exposure drops halves it, as the low sun's long path through the air would) and is
			// gone 1 degree below the horizon.
			const double SkyUp = FMath::SmoothStep(-4.0, 0.0, SunElevation);
			const double DuskNight = 1.0 - FMath::SmoothStep(-6.0, 4.0, SunElevation);
			const float OnSurfaces = float(FMath::Pow(2.0, -13.0 * DuskNight) * FMath::SmoothStep(-1.0, 0.5, SunElevation));
			It->DirectionalLight->SetIntensity(float(FMath::Max(SunDayIntensity, 0.0) * CloudSunFactor * SkyUp));
			It->DirectionalLight->SetForwardShadingPriority(1);   // over the night's faint light, or the engine prints a warning at dusk
			It->DirectionalLight->SetLightingChannels(true, true, false);   // the flight deck is on channel 1
			// Under a solid deck what little sun comes through is spread out, with no glint and no shadows.
			// Their maps cost 3 ms a frame all the same, so none is drawn.
			const bool bHidden = CloudSunFactor < 0.2;
			It->DirectionalLight->SetCastShadows(!bHidden);
			It->DirectionalLight->SetDiffuseScale(bHidden ? 0.3f * OnSurfaces : OnSurfaces);
			It->DirectionalLight->SetSpecularScale(bHidden ? 0.0f : OnSurfaces);
			It->DirectionalLight->SetVisibility(SkyUp > 0.0);
			// The captured sky has no ground in it, only near darkness, so white bellies and engines
			// mirrored black. Below the horizon it shows sunlit ground instead (a fifth of the light
			// falling on it, the sky adding a tenth to the sun's). The colour fills the half below
			// the world's own horizon, so it fades out where a long flight has tilted the real one.
			if (It->SkyLight)
			{
				const double Lit = FMath::Max(SunDayIntensity, 0.0) * CloudSunFactor * SkyUp * OnSurfaces * (FMath::Max(FMath::Sin(FMath::DegreesToRadians(SunElevation)), 0.0) + 0.1);
				FLinearColor Ground = FLinearColor(0.21f, 0.20f, 0.18f) * float(Lit / UE_DOUBLE_PI);
				Ground.A = float(FMath::SmoothStep(0.90, 0.98, Up.Z));
				const FLinearColor Was = It->SkyLight->LowerHemisphereColor;
				if (!It->SkyLight->bLowerHemisphereIsBlack || FMath::Abs(Ground.G - Was.G) > 0.03f * FMath::Max(Was.G, 1.0f) || FMath::Abs(Ground.A - Was.A) > 0.02f)
				{
					It->SkyLight->bLowerHemisphereIsBlack = true;   // the engine's name for "use the colour below"
					It->SkyLight->LowerHemisphereColor = Ground;
					It->SkyLight->MarkRenderStateDirty();
				}
			}
		}
	}
	// From day to night as the sun goes from 4 degrees above the horizon to 6 below (civil dusk):
	// the lights dim from a glow that shows in daylight to one that suits the dark, and the
	// cameras may expose for darkness instead of being held to daylight. Under cloud the day is
	// a few stops darker.
	const double Night = 1.0 - FMath::SmoothStep(-6.0, 4.0, SunElevation);
	LightBrightness = FMath::Lerp(400.0, 2.5, Night);
	ExposureMin = FMath::Lerp(12.0, -1.0, Night) - CloudEv * (1.0 - Night);
	// The most the cameras may close down falls later, from sunset. Falling with the rest, it was
	// ahead of the sky, which washed out for a few minutes.
	ExposureMax = FMath::Lerp(1.0, 15.0, FMath::SmoothStep(-6.0, 0.0, SunElevation));
	// By day the flight deck fills most of the view and is far darker than outside, so the exposure
	// opened up for it and the world through the windscreen burned out. Its floor goes 0.8 EV up in
	// daylight (none at night, when the displays need every bit).
	DeckExposureMin = ExposureMin + 0.8 * FMath::Clamp(ExposureMin / 12.0, 0.0, 1.0);
	// At dusk the floor fell well ahead of the sky, which turned white. It stays within 3 EV of the
	// limit above, as by day, or 3.7 EV on the flight deck, where the screens have to stay readable.
	// Not under an overcast (2 EV), which has no bright sky to hold it for.
	const double DuskFloor = ExposureMax - CloudEv * (1.0 - Night), ClearSky = FMath::Clamp(1.0 - CloudEv / 2.0, 0.0, 1.0);
	ExposureMin = FMath::Lerp(ExposureMin, FMath::Max(ExposureMin, DuskFloor - 3.0), ClearSky);
	DeckExposureMin = FMath::Lerp(DeckExposureMin, FMath::Max(DeckExposureMin, DuskFloor - 3.7), ClearSky);
	// A low sun stretches the aircraft's shadow until the shadow map's pixels show as saw teeth, so
	// the map gets the engine's own sharpness then (DefaultEngine.ini has the cheaper one for the day).
	const float ShadowBias = float(FMath::Lerp(-1.5, -0.5, FMath::SmoothStep(8.0, 20.0, SunElevation)));
	for (const TCHAR* Name : { TEXT("r.Shadow.Virtual.ResolutionLodBiasDirectional"), TEXT("r.Shadow.Virtual.ResolutionLodBiasDirectionalMoving") })
	{
		IConsoleVariable* Bias = IConsoleManager::Get().FindConsoleVariable(Name);
		if (Bias && FMath::Abs(Bias->GetFloat() - ShadowBias) > 0.02f)
		{
			Bias->Set(ShadowBias, ECVF_SetByCode);
		}
	}
	if (CloudLayer && CloudLayer->bUsePerSampleAtmosphericLightTransmittance != (SunElevation < 15.0))
	{
		CloudLayer->SetbUsePerSampleAtmosphericLightTransmittance(SunElevation < 15.0);
	}
	UpdateNightSky(Up, Night);
	if (!bPush || (FMath::Abs(LightBrightness - PushedBrightness) < 0.01 * FMath::Max(PushedBrightness, 1.0) && FMath::Abs(ExposureMin - PushedExposure) < 0.05))
	{
		if (!bPush)
		{
			PushedBrightness = LightBrightness;
			PushedExposure = ExposureMin;
		}
		return;
	}
	PushedBrightness = LightBrightness;
	PushedExposure = ExposureMin;
	for (TActorIterator<AAircraftPawn> It(World); It; ++It)
	{
		It->SetExposureRange(ExposureMin, ExposureMax, DeckExposureMin);
		It->SetLightBrightness(LightBrightness);
	}
	for (const TPair<FString, TObjectPtr<AAirportActor>>& A : Airports)
	{
		if (A.Value)
		{
			A.Value->SetLightBrightness(LightBrightness);
		}
	}
	for (TActorIterator<ACityScenery> It(World); It; ++It)
	{
		It->SetLightBrightness(LightBrightness);
	}
	for (TActorIterator<ANightLights> It(World); It; ++It)
	{
		It->SetLightBrightness(LightBrightness);
	}
	for (TActorIterator<ATrafficActor> It(World); It; ++It)
	{
		It->SetLightBrightness(LightBrightness);
	}
	for (TActorIterator<AObstacleActor> It(World); It; ++It)
	{
		It->SetLightBrightness(LightBrightness);
	}
	for (TActorIterator<ALandmarkActor> It(World); It; ++It)
	{
		It->SetLightBrightness(LightBrightness);
	}
}

FString AFlightSimGameMode::PickRunway(const FAirport& Airport)
{
	FString Wind, From, Kts, Id;
	FParse::Value(FCommandLine::Get(), TEXT("Wind="), Wind);
	FParse::Value(FCommandLine::Get(), TEXT("Aircraft="), Id);
	const bool bWind = Wind.Split(TEXT("/"), &From, &Kts) && FCString::Atod(*Kts) >= 4.0;
	const FAircraftType& Type = FAircraftType::Find(Id);
	const double NeedM = Type.bPiston ? 600.0 : Type.SpanM() > 50.0 ? 2500.0 : 1900.0;
	double Longest = 0;
	for (const FRunway& R : Airport.Runways)
	{
		Longest = FMath::Max(Longest, R.LengthM);
	}
	// Any end long enough that faces within 60 degrees of the wind. With none so well placed, the one that
	// faces it best.
	TArray<FString> InUse;
	FString Best;
	double BestOff = 1e9;
	for (const FRunway& R : Airport.Runways)
	{
		if (R.LengthM < FMath::Min(NeedM, Longest))
		{
			continue;
		}
		for (int32 E = 0; E < 2; ++E)
		{
			double Heading;
			AAircraftPawn::GreatCircle(R.Ends[E].Lat, R.Ends[E].Lon, R.Ends[1 - E].Lat, R.Ends[1 - E].Lon, Heading);
			const double Off = bWind ? FMath::Abs(FMath::FindDeltaAngleDegrees(Heading, FCString::Atod(*From))) : 0.0;
			if (Off <= 60.0)
			{
				InUse.Add(R.Ends[E].Ident);
			}
			if (Off < BestOff)
			{
				BestOff = Off;
				Best = R.Ends[E].Ident;
			}
		}
	}
	FRandomStream Pick{ static_cast<int32>(FPlatformTime::Cycles()) };
	const FString Out = InUse.Num() ? InUse[Pick.RandRange(0, InUse.Num() - 1)] : Best;
	UE_LOG(LogFlightSimWorld, Log, TEXT("Runway in use at %s: %s, of %s (wind %s)"), *Airport.Icao, *Out, *FString::Join(InUse, TEXT(" ")), Wind.IsEmpty() ? TEXT("calm") : *Wind);
	return Out;
}

void AFlightSimGameMode::SetUpWeather(double RunwayHeightM)
{
	UWorld* World = GetWorld();
	FString Clouds;
	FParse::Value(FCommandLine::Get(), TEXT("Clouds="), Clouds);
	Clouds = Clouds.ToUpper();
	double Visibility = 0;
	FParse::Value(FCommandLine::Get(), TEXT("Visibility="), Visibility);

	// One cloud layer, METAR style: FEW, SCT, BKN or OVC and the base in hundreds of feet above
	// the runway. Cumulus-like layers are 1,500 m deep, an overcast 600 m. Unreal's simple volumetric
	// cloud material makes the shapes; its coverage goes from clear at -0.3 to solid at +0.3, and
	// each cover also sets how much direct sun gets through.
	struct FCover { double Coverage, Sun; };
	static const TMap<FString, FCover> Covers = {
		{ TEXT("FEW"), { -0.18, 1.0 } }, { TEXT("SCT"), { -0.07, 0.9 } }, { TEXT("BKN"), { 0.12, 0.55 } }, { TEXT("OVC"), { 1.0, 0.03 } } };
	const FCover* Cover = Clouds.Len() >= 6 ? Covers.Find(Clouds.Left(3)) : nullptr;
	AFlightWeatherActor* Wx = World->SpawnActor<AFlightWeatherActor>();
	const bool bStorm = FlightWeather::Precip().Contains(TEXT("TS"));
	// A storm's clouds are darker and much deeper.
	static const FCover StormCover = { 0.4, 0.12 };
	if (Cover && bStorm)
	{
		Cover = &StormCover;
	}
	if (Cover)
	{
		const double BaseM = FCString::Atod(*Clouds.Mid(3)) * 100.0 * 0.3048;
		const bool bOvercast = Clouds.StartsWith(TEXT("OVC"));
		AVolumetricCloud* Cloud = World->SpawnActor<AVolumetricCloud>();
		UVolumetricCloudComponent* C = Cloud->GetComponentByClass<UVolumetricCloudComponent>();
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst.m_SimpleVolumetricCloud_Inst"));
		if (C && Base)
		{
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, Cloud);
			M->SetScalarParameterValue(TEXT("Cloud_GlobalCoverage"), float(Cover->Coverage));
			M->SetScalarParameterValue(TEXT("Cloud_GlobalDensity"), 0.02f);
			C->SetMaterial(M);
			// Altitudes are in km above the sky atmosphere's ground, the WGS84 ellipsoid here.
			C->SetLayerBottomAltitude(float((RunwayHeightM + BaseM) / 1000.0));
			C->SetLayerHeight(bStorm ? 3.5f : bOvercast ? 0.6f : 1.5f);
			Wx->SetCloud(M, Cover->Coverage, BaseM);
			C->SetTracingMaxDistance(80.0f);
			// The sun's light is followed through the air to each part of the cloud, so it reddens as
			// the sun sinks and goes out once the ground is in the way. Without this the clouds kept
			// full daylight after sunset and turned solid white as the exposure opened up.
			// ApplySun turns that off while the sun is high, when the air changes little between samples.
			CloudLayer = C;
			C->SetbUsePerSampleAtmosphericLightTransmittance(true);
		}
		for (TActorIterator<ACesiumSunSky> It(World); It; ++It)
		{
			if (It->DirectionalLight)
			{
				It->DirectionalLight->bCastCloudShadows = Cover->Sun >= 0.2;
				It->DirectionalLight->CloudShadowStrength = 1.0f;
				// The engine's 512 pixels over 150 km each way took 5 ms a frame. A quarter of the pixels
				// over 50 km are still finer on the ground (390 m), and half the samples look the same.
				It->DirectionalLight->CloudShadowExtent = 50.0f;
				It->DirectionalLight->CloudShadowMapResolutionScale = 0.5f;
				It->DirectionalLight->CloudShadowRaySampleCountScale = 0.5f;
				It->DirectionalLight->MarkRenderStateDirty();
			}
			if (It->SkyLight)
			{
				// Capturing the sky as it is rendered lets the clouds darken the ambient light too. The engine's
				// cloud occlusion map would darken it again patch by patch, which cost 1 ms and hardly showed.
				It->SkyLight->SetRealTimeCapture(true);
				It->SkyLight->MarkRenderStateDirty();
			}
		}
		// Under a thick deck the day is a few stops darker, so let the cameras expose for it.
		CloudSunFactor = Cover->Sun;
		SkyClear = FMath::Clamp(0.5 - Cover->Coverage / 0.6, 0.0, 1.0);
		CloudEv = FMath::Log2(1.0 / FMath::Max(Cover->Sun, 0.1));
		ApplySun(false);
		UE_LOG(LogFlightSimWorld, Log, TEXT("Clouds %s: base %.0f m above the runway, coverage %.2f, sun %.0f%%"), *Clouds, BaseM, Cover->Coverage, Cover->Sun * 100.0);
	}
	else if (!Clouds.IsEmpty())
	{
		UE_LOG(LogFlightSimWorld, Warning, TEXT("-Clouds=%s not understood; use FEW, SCT, BKN or OVC and three digits, as in BKN015"), *Clouds);
	}

	// Fog thick enough that a dark object fades to 2% contrast at the visibility (extinction
	// 3.912 / visibility). Unreal's fog density is per km in cm units, so 39.12 / metres. It
	// thins with height, to a third by about 300 m above the runway.
	if (Visibility > 0)
	{
		AExponentialHeightFog* Fog = World->SpawnActor<AExponentialHeightFog>();
		UExponentialHeightFogComponent* F = Fog->GetComponent();
		F->SetFogDensity(float(39.12 / Visibility));
		F->SetFogHeightFalloff(0.035f);
		// Lit by the sky's ambient light, which follows the time of day, tinted from the
		// atmosphere's blue towards the grey of real fog.
		F->SetFogInscatteringColor(FLinearColor::Black);
		F->SetSkyAtmosphereAmbientContributionColorScale(FLinearColor(1.4f, 1.0f, 0.65f));
		F->SetFogMaxOpacity(1.0f);
		F->SetStartDistance(0.0f);
		UE_LOG(LogFlightSimWorld, Log, TEXT("Fog: visibility %.0f m"), Visibility);
	}
	// Low fog in the valleys and over the water: -GroundFog=D (metres deep; the live METAR's
	// shallow fog or mist sets it), or on its own on some calm, clear early mornings (between 4
	// and 9 local, under 6 kt, no cloud below 5,000 ft; about one morning in three, the same for
	// a given airport and day). It is a second fog layer at the runway's height that thickens
	// below it, so the bay and low valleys fill first, and it thins to a twentieth D metres up.
	{
		double Depth = 0;
		FParse::Value(FCommandLine::Get(), TEXT("GroundFog="), Depth);
		FString WindFlag, CloudFlag, Precip;
		FParse::Value(FCommandLine::Get(), TEXT("Wind="), WindFlag);
		FParse::Value(FCommandLine::Get(), TEXT("Clouds="), CloudFlag);
		FParse::Value(FCommandLine::Get(), TEXT("Precip="), Precip, false);
		FString From, Kts;
		const double WindKts = WindFlag.Split(TEXT("/"), &From, &Kts) ? FCString::Atod(*Kts) : 0.0;
		const int32 BaseFt = CloudFlag.Len() > 3 ? FCString::Atoi(*CloudFlag.Mid(3)) * 100 : 99999;
		const double Local = LocalSolarHours(DepartureLon);
		const uint32 Roll = FCrc::StrCrc32(*(DepartureIcao + FDateTime::UtcNow().ToString(TEXT("%Y%m%d")))) % 100;
		if (Depth <= 0 && !FParse::Param(FCommandLine::Get(), TEXT("NoGroundFog")) && Local >= 4.0 && Local <= 9.0 && WindKts < 6.0
			&& BaseFt >= 5000 && Precip.IsEmpty() && Visibility <= 0 && Roll < 33)
		{
			Depth = 50.0;
		}
		if (Depth > 0)
		{
			AExponentialHeightFog* Fog = nullptr;
			for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
			{
				Fog = *It;
			}
			if (!Fog)
			{
				Fog = World->SpawnActor<AExponentialHeightFog>();
				UExponentialHeightFogComponent* F0 = Fog->GetComponent();
				F0->SetFogDensity(0.0005f);
				F0->SetFogHeightFalloff(0.2f);
				F0->SetFogInscatteringColor(FLinearColor::Black);
				F0->SetSkyAtmosphereAmbientContributionColorScale(FLinearColor(1.4f, 1.0f, 0.65f));
				F0->SetFogMaxOpacity(1.0f);
				F0->SetStartDistance(0.0f);
			}
			// About 400 m visibility in it at the runway's height, thinning to a twentieth D metres up.
			FExponentialHeightFogData Layer;
			Layer.FogDensity = float(39.12 / 400.0);
			Layer.FogHeightFalloff = float(30.0 / FMath::Max(10.0, Depth));
			Layer.FogHeightOffset = 0.0f;
			Fog->GetComponent()->SetSecondFogData(Layer);
			GroundFogDepthM = Depth;
			UE_LOG(LogFlightSimWorld, Log, TEXT("Fog: ground fog %.0f m deep over the low ground and water (local %.1f h, wind %.0f kt)"), Depth, Local, WindKts);
		}
	}

	// A light grade over everything. Cesium's photo terrain already has the sun's light in it and
	// is lit again here, so it comes out pale and flat, the bay a milky turquoise: a little more
	// contrast, a little less saturation and two thirds of a stop under the engine's default exposure bring it
	// nearer what the eye sees from a flight deck. -Grade=contrast,saturation,exposure (EV, added to the engine's +1) to try others.
	{
		double Contrast = 1.1, Saturation = 0.95, Bias = -0.7;
		FString Grade;
		if (FParse::Value(FCommandLine::Get(), TEXT("Grade="), Grade, false))
		{
			TArray<FString> V;
			Grade.ParseIntoArray(V, TEXT(","));
			if (V.Num() == 3)
			{
				Contrast = FCString::Atod(*V[0]);
				Saturation = FCString::Atod(*V[1]);
				Bias = FCString::Atod(*V[2]);
			}
		}
		APostProcessVolume* Pp = World->SpawnActor<APostProcessVolume>();
		Pp->bUnbound = true;
		Pp->Priority = -1.0f;
		FPostProcessSettings& S = Pp->Settings;
		S.bOverride_ColorContrast = S.bOverride_ColorSaturation = S.bOverride_AutoExposureBias = true;
		S.ColorContrast = FVector4(1.0, 1.0, 1.0, Contrast);
		S.ColorSaturation = FVector4(1.0, 1.0, 1.0, Saturation);
		S.AutoExposureBias = FPostProcessSettings().AutoExposureBias + float(Bias);   // on top of the engine's own compensation (+1 EV)
		UE_LOG(LogFlightSimWorld, Log, TEXT("Grade: contrast %.2f, saturation %.2f, exposure %+.2f EV"), Contrast, Saturation, Bias);
	}
}

AAirportActor* AFlightSimGameMode::SpawnAirport(const FAirport& Airport)
{
	ACesiumGeoreference* Geo = ACesiumGeoreference::GetDefaultGeoreference(GetWorld());
	AAirportActor* A = GetWorld()->SpawnActor<AAirportActor>();
	A->Build(Airport, Geo);
	A->SetLightBrightness(LightBrightness);
	// Cesium ion's terrain isn't flattened under our runways, so there they only give collision.
	A->SetActorHiddenInGame(!bOpenWorld);
	Airports.Add(Airport.Icao, A);
	UE_LOG(LogFlightSimWorld, Log, TEXT("Built %s (%s), %d runways"), *Airport.Icao, *Airport.Name, Airport.Runways.Num());
	return A;
}

AAirportActor* AFlightSimGameMode::StandUnder(const FVector& Nose, const FVector& Forward, int32& Stand) const
{
	for (const auto& Pair : Airports)
	{
		if (Pair.Value && FVector::DistSquared(Pair.Value->GetActorLocation(), Nose) < FMath::Square(1500000.0))
		{
			Stand = Pair.Value->StandAt(Nose, Forward);
			if (Stand >= 0)
			{
				return Pair.Value;
			}
		}
	}
	Stand = -1;
	return nullptr;
}

void AFlightSimGameMode::CheckRecentre()
{
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const AAircraftPawn* Pawn = PC ? Cast<AAircraftPawn>(PC->GetPawn()) : nullptr;
	ACesiumGeoreference* Geo = ACesiumGeoreference::GetDefaultGeoreference(GetWorld());
	if (Pawn && Geo)
	{
		// The two georeferences must agree: Cesium places the scenery, Unreal's own places JSBSim's aircraft.
		const FVector Llh = Geo->TransformUnrealPositionToLongitudeLatitudeHeight(Pawn->GetActorLocation());
		const FAircraftState& St = Pawn->FDM->AircraftState;
		const double Off = Geo::DistanceM(Llh.Y, Llh.X, St.Latitude, St.Longitude);
		if (Off > 200.0)
		{
			UE_LOG(LogFlightSimWorld, Warning, TEXT("Georeferences disagree by %.0f m (Cesium %.5f, %.5f; JSBSim %.5f, %.5f)"), Off, Llh.Y, Llh.X, St.Latitude, St.Longitude);
		}
	}
	if (!Pawn || !Geo || Pawn->IsOnGroundForHud())
	{
		return;
	}
	// 150 km: there the axes lean 1.3 degrees, too little to see. -RecentreKm= for tests.
	static const double LimitCm = [] { double Km = 150.0; FParse::Value(FCommandLine::Get(), TEXT("RecentreKm="), Km); return Km * 100000.0; }();
	const FVector At = Pawn->GetActorLocation();
	if (FVector2D(At.X, At.Y).Size() > LimitCm)
	{
		const FVector Llh = Geo->TransformUnrealPositionToLongitudeLatitudeHeight(At);
		RecentreWorld(Llh.Y, Llh.X);
	}
}

void AFlightSimGameMode::RecentreWorld(double Lat, double Lon)
{
	UWorld* World = GetWorld();
	ACesiumGeoreference* Geo = ACesiumGeoreference::GetDefaultGeoreference(World);
	if (!Geo)
	{
		return;
	}
	const FMatrix OldToEcef = Geo->ComputeUnrealToEarthCenteredEarthFixedTransformation();
	const double Height = 0.0;
	Geo->SetOriginLongitudeLatitudeHeight(FVector(Lon, Lat, Height));
	if (AGeoReferencingSystem* Epic = AGeoReferencingSystem::GetGeoReferencingSystem(World))
	{
		Epic->OriginLatitude = Lat;
		Epic->OriginLongitude = Lon;
		Epic->OriginAltitude = Height;
		Epic->ApplySettings();
	}
	// FMatrix takes row vectors: old Unreal to ECEF, then ECEF to the new Unreal frame.
	const FTransform Move(OldToEcef * Geo->ComputeEarthCenteredEarthFixedToUnrealTransformation());
	auto Carry = [&Move](AActor* A)
	{
		// Every top-level component, so ones a scenery actor keeps unattached move too.
		TInlineComponentArray<USceneComponent*> Parts(A);
		for (USceneComponent* C : Parts)
		{
			if (!C->GetAttachParent())
			{
				C->SetWorldTransform(C->GetComponentTransform() * Move, false, nullptr, ETeleportType::TeleportPhysics);
			}
		}
	};
	for (const auto& Pair : Airports)
	{
		if (Pair.Value)
		{
			Carry(Pair.Value);
		}
	}
	for (TActorIterator<ACityScenery> It(World); It; ++It)
	{
		Carry(*It);
	}
	for (TActorIterator<ANightLights> It(World); It; ++It)
	{
		Carry(*It);
	}
	const APlayerController* PC = World->GetFirstPlayerController();
	if (AAircraftPawn* Pawn = PC ? Cast<AAircraftPawn>(PC->GetPawn()) : nullptr)
	{
		Pawn->OnWorldRecentred(Move);
	}
	UE_LOG(LogFlightSimWorld, Log, TEXT("World re-centred on %.4f, %.4f (moved %.0f km)"), Lat, Lon, Move.GetTranslation().Size() / 100000.0);
}

void AFlightSimGameMode::BuildNextAirport()
{
	ACesiumGeoreference* Geo = ACesiumGeoreference::GetDefaultGeoreference(GetWorld());
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Geo || !Pawn)
	{
		return;
	}
	// Airports built before OpenStreetMap answered get their taxiways first, the nearest one first.
	AAirportActor* Stale = nullptr;
	const FAirport* StaleData = nullptr;
	double Nearest = TNumericLimits<double>::Max();
	for (const auto& Pair : Airports)
	{
		const FAirport* A = FAirportDatabase::Get().Find(Pair.Key);
		if (Pair.Value && A && ((!Pair.Value->bBuiltWithOsm && A->Osm == FAirport::EOsm::Loaded) || Pair.Value->BuiltPavementsVersion != A->PavementsVersion))
		{
			const double D = FVector::DistSquared(Pair.Value->GetActorLocation(), Pawn->GetActorLocation());
			if (D < Nearest)
			{
				Nearest = D;
				Stale = Pair.Value;
				StaleData = A;
			}
		}
	}
	if (Stale)
	{
		Stale->Build(*StaleData, Geo);
		return;
	}
	if (!ReadyAirports.IsEmpty())
	{
		const FString Next = ReadyAirports[0];
		ReadyAirports.RemoveAt(0);
		Resolving.Remove(Next);
		if (const FAirport* Found = FAirportDatabase::Get().Find(Next))
		{
			SpawnAirport(*Found);
		}
	}
}

void AFlightSimGameMode::UpdateAirports()
{
	CheckRecentre();
	ACesiumGeoreference* Geo = ACesiumGeoreference::GetDefaultGeoreference(GetWorld());
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Geo || !Pawn || !Terrain)
	{
		return;
	}
	const FVector Llh = Geo->TransformUnrealPositionToLongitudeLatitudeHeight(Pawn->GetActorLocation());
	for (auto It = Airports.CreateIterator(); It; ++It)
	{
		const FAirport* A = FAirportDatabase::Get().Find(It.Key());
		if (!It.Value() || !A || Geo::DistanceM(Llh.Y, Llh.X, A->Lat, A->Lon) > DropRadiusM)
		{
			if (It.Value())
			{
				It.Value()->Destroy();
			}
			It.RemoveCurrent();
		}
	}
	// Airports whose map data failed to load are asked for again once their retry time comes.
	for (const auto& Pair : Airports)
	{
		FAirport* A = FAirportDatabase::Get().Find(Pair.Key);
		if (A && A->bOsmFailed && A->Osm == FAirport::EOsm::NotLoaded && FPlatformTime::Seconds() >= A->OsmRetryAt)
		{
			Terrain->RequestOsm(*A, [] {});
		}
	}
	for (FAirport* A : FAirportDatabase::Get().Near(Llh.Y, Llh.X, AirportRadiusM))
	{
		if (Airports.Contains(A->Icao) || Resolving.Contains(A->Icao))
		{
			continue;
		}
		Resolving.Add(A->Icao);
		TWeakObjectPtr<AFlightSimGameMode> Weak(this);
		const FString Icao = A->Icao;
		Terrain->PrepareAsync(*A, [Weak, Icao]
		{
			if (AFlightSimGameMode* Self = Weak.Get())
			{
				Self->ReadyAirports.Add(Icao);
			}
		});
	}
}
