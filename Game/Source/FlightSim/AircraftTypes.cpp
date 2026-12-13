#include "AircraftTypes.h"

namespace
{
TArray<FAircraftType> MakeTypes()
{
	TArray<FAircraftType> Out;
	{
		// From Aircraft/B777_300ER/build.py. JSBSim's main gear contact (x 275.6 in, z -226 in)
		// sits under the model's main gear axles, 37.11 m aft of the nose.
		FAircraftType T;
		T.Id = TEXT("777");
		T.Name = TEXT("Boeing 777-300ER");
		T.Engines = TEXT("GE90-115B");
		T.Mesh = TEXT("/Game/Aircraft/B777_300ER/B777_300ER.B777_300ER");
		T.Model = TEXT("777-300ER");
		T.CruiseMach = 0.84;
		// A two-class 396 seat cabin (8 first, 42 business, 346 economy); Boeing's limits for the -300ER.
		T.Seats = 396;
		T.MaxCargoKg = 30000;
		T.MtowKg = 351535;
		T.MzfwKg = 237680;
		T.MlwKg = 251290;
		T.CruiseBurnKgH = 7500;
		T.CruiseTasKts = 490;
		T.DefaultPax = 320;
		T.DefaultCargoKg = 9000;
		T.PaxStations = { { 1, 8.0 / 396 }, { 2, 42.0 / 396 }, { 3, 173.0 / 396 }, { 4, 173.0 / 396 } };
		T.CargoStations = { { 5, 0.55 }, { 6, 0.45 } };
		T.StructuralFrameOrigin = FVector(-3011.0, 0.0, 574.0);
		T.MainGearX = 37.11;
		T.Wheelbase = 31.2;
		T.FlapDetentsDeg = { 0, 1, 5, 15, 20, 25, 30 };
		T.FlapLimitsKts = { 330, 255, 235, 215, 195, 180, 170 };
		T.ClipFlapDeg = 30;
		T.FanRpmAtFull = 2355;
		T.TailStrikeDeg = 8.5;
		T.RotateKts = 155;
		T.ApproachKts = 160;
		T.ChaseArmCm = 9000;
		T.Lights = { { 48.6, -32.5, 7.78 }, { 48.6, 32.5, 7.78 }, { 73.2, 0, 7.0 }, { 49.0, -32.45, 7.75 }, { 49.0, 32.45, 7.75 },
			{ 73.25, 0, 7.25 }, { 30.0, 0, 8.95 }, { 22.0, 0, 2.55 } };
		T.LandingLight = FVector(25.5, 4.2, 3.6);
		T.WindowX0 = 10.2;
		T.WindowX1 = 55.0;
		T.WindowPitch = 0.56;
		T.WindowY = 3.085;
		T.WindowZ = 6.15;
		T.WindowW = 0.25;
		T.WindowH = 0.38;
		T.WindowGaps = { 17.07, 32.92, 46.46 };
		T.BridgeDoorsX = { 8.6, 17.07 };
		T.Cockpit = FCockpitSpec::B777();
		Out.Add(T);
	}
	{
		// From Aircraft/B737_800/build.py (docs/737-800-geometry.md). JSBSim's 737 main gear contact
		// (x 648 in, z -84 in) sits under the model's main axles, 19.69 m aft of the nose; its nose
		// gear was moved to the model's 15.6 m wheelbase.
		FAircraftType T;
		T.Id = TEXT("737");
		T.Name = TEXT("Boeing 737-800");
		T.Engines = TEXT("CFM56-7B");
		T.Mesh = TEXT("/Game/Aircraft/B737_800/B737_800.B737_800");
		T.Model = TEXT("737");
		T.CruiseMach = 0.785;
		T.Seats = 162;
		T.MaxCargoKg = 5000;
		T.MtowKg = 79016;
		T.MzfwKg = 62732;
		T.MlwKg = 66361;
		T.CruiseBurnKgH = 2500;
		T.CruiseTasKts = 450;
		T.DefaultPax = 130;
		T.DefaultCargoKg = 1500;
		T.PaxStations = { { 0, 1.0 } };
		T.CargoStations = { { 1, 1.0 } };
		T.StructuralFrameOrigin = FVector(-1969.0 + 648.0 * 2.54, 0.0, 84.0 * 2.54);
		T.MainGearX = 19.69;
		T.Wheelbase = 15.6;
		T.FlapDetentsDeg = { 0, 1, 2, 5, 10, 15, 25, 30, 40 };
		T.FlapLimitsKts = { 340, 250, 250, 250, 210, 200, 190, 175, 162 };
		T.ClipFlapDeg = 40;
		T.FanRpmAtFull = 5380;   // CFM56-7B, 24 fan blades
		T.FanBlades = 24;
		T.TailStrikeDeg = 11.0;
		T.RotateKts = 145;
		T.ApproachKts = 145;
		T.ChaseArmCm = 5200;
		T.Lights = { { 23.358, -16.502, 3.533 }, { 23.358, 16.502, 3.533 }, { 38.04, 0, 4.459 }, { 24.555, -16.502, 3.533 }, { 24.555, 16.502, 3.533 },
			{ 37.97, 0, 4.529 }, { 14.8, 0, 5.27 }, { 12.6, 0, 1.03 } };
		T.LandingLight = FVector(15.308, 2.45, 2.241);
		T.WindowX0 = 6.54;
		T.WindowX1 = 30.43;
		T.WindowPitch = 0.508;
		T.WindowY = 1.854;
		T.WindowZ = 3.59;
		T.WindowW = 0.254;
		T.WindowH = 0.356;
		T.WindowGaps = { 16.7, 17.78 };
		T.BridgeDoorsX = { 4.95 };
		T.WindowGapHalf = 0.455;
		const double Deck[][4] = { { 0.0, 2.608, 2.608, 0.0 }, { 0.5, 3.197, 2.019, 0.45 }, { 1.0, 3.476, 1.74, 0.64 }, { 1.5, 3.858, 1.543, 0.82 },
			{ 2.0, 4.179, 1.368, 0.99 }, { 2.5, 4.447, 1.233, 1.14 }, { 3.0, 4.613, 1.151, 1.28 }, { 3.5, 4.737, 1.13, 1.4 }, { 4.0, 4.809, 1.13, 1.5 },
			{ 4.5, 4.881, 1.13, 1.59 }, { 5.0, 4.923, 1.13, 1.67 }, { 5.5, 4.98, 1.13, 1.728 } };
		T.Cockpit = FCockpitSpec::FromTable(FVector(2.49, -0.51, 3.74), 2.61, 1.74, 0.8, 4.1, Deck, UE_ARRAY_COUNT(Deck));
		T.Cockpit.Layout = ECockpitLayout::B737;
		Out.Add(T);
	}
	{
		// From Aircraft/A320_200/build.py (docs/A320-200-geometry.md). JSBSim's A320 main gear
		// contact (x 688.7 in, z -142 in) sits under the model's main axles, 17.71 m aft of the nose.
		FAircraftType T;
		T.Id = TEXT("A320");
		T.Name = TEXT("Airbus A320-200");
		T.Engines = TEXT("CFM56-5B");
		T.Mesh = TEXT("/Game/Aircraft/A320_200/A320_200.A320_200");
		T.Model = TEXT("A320");
		T.CruiseMach = 0.78;
		T.Seats = 150;
		T.MaxCargoKg = 4000;
		T.MtowKg = 78000;
		T.MzfwKg = 62500;
		T.MlwKg = 66000;
		T.CruiseBurnKgH = 2500;
		T.CruiseTasKts = 450;
		T.DefaultPax = 120;
		T.DefaultCargoKg = 1000;
		T.PaxStations = { { 0, 1.0 } };
		T.CargoStations = { { 1, 1.0 } };
		T.StructuralFrameOrigin = FVector(-1771.0 + 688.7 * 2.54, 0.0, 142.0 * 2.54);
		T.MainGearX = 17.71;
		T.Wheelbase = 12.64;
		T.FlapDetentsDeg = { 0, 10, 15, 20, 40 };   // CONF 0, 1+F, 2, 3 and FULL
		T.FlapLimitsKts = { 350, 230, 200, 185, 177 };
		T.bAutoTrim = true;
		T.ClipFlapDeg = 40;
		T.FanRpmAtFull = 5000;   // CFM56-5B, 36 fan blades
		T.FanBlades = 36;
		T.TailStrikeDeg = 11.5;
		T.RotateKts = 145;
		T.ApproachKts = 140;
		T.ChaseArmCm = 5000;
		T.Lights = { { 20.63, -17.06, 4.33 }, { 20.63, 17.06, 4.33 }, { 37.59, 0, 5.03 }, { 22.38, -17.06, 4.31 }, { 22.38, 17.06, 4.31 },
			{ 37.59, 0, 5.13 }, { 14.6, 0, 6.02 }, { 17.0, 0, 1.58 } };
		T.LandingLight = FVector(14.71, 2.75, 2.71);
		T.WindowX0 = 6.17;
		T.WindowX1 = 27.72;
		T.WindowPitch = 0.535;
		T.WindowY = 1.872;
		T.WindowZ = 4.55;
		T.WindowW = 0.22;
		T.WindowH = 0.32;
		T.WindowGaps = { 14.8 };
		T.BridgeDoorsX = { 4.6 };
		T.WindowGapHalf = 1.0;
		const double Deck[][4] = { { 0.0, 3.14, 3.14, 0.0 }, { 0.5, 3.82, 2.46, 0.64 }, { 1.0, 4.1, 2.25, 0.97 }, { 1.5, 4.41, 2.1, 1.19 },
			{ 2.0, 4.9, 1.98, 1.38 }, { 2.5, 5.21, 1.9, 1.54 }, { 3.0, 5.42, 1.85, 1.67 }, { 3.5, 5.58, 1.82, 1.78 }, { 4.0, 5.71, 1.8, 1.87 },
			{ 4.5, 5.8, 1.8, 1.93 }, { 5.0, 5.87, 1.8, 1.96 }, { 5.5, 5.92, 1.8, 1.97 } };
		T.Cockpit = FCockpitSpec::FromTable(FVector(2.41, -0.53, 4.56), 3.36, 1.63, 0.95, 4.2, Deck, UE_ARRAY_COUNT(Deck));
		T.Cockpit.Layout = ECockpitLayout::A320;
		T.Cockpit.bSidesticks = true;
		Out.Add(T);
	}
	{
		// From Aircraft/C172S/build.py (docs/C172S-geometry.md). JSBSim's c172p main gear contact
		// (x 58.2 in, z -15.5 in) sits under the model's main wheels, 2.863 m aft of the spinner.
		FAircraftType T;
		T.Id = TEXT("C172");
		T.Name = TEXT("Cessna 172S Skyhawk");
		T.Engines = TEXT("Lycoming IO-360");
		T.Mesh = TEXT("/Game/Aircraft/C172S/C172S.C172S");
		T.Model = TEXT("c172p");
		// Three passengers besides the pilot (the right front seat and the two rear ones), at a
		// standard 77 kg, and 54 kg in the baggage area.
		T.Seats = 3;
		T.PaxKg = 77;
		T.MaxCargoKg = 54;
		T.MtowKg = 1157;
		T.MzfwKg = 1157;
		T.MlwKg = 1157;
		T.CruiseBurnKgH = 25;
		T.CruiseTasKts = 120;
		T.PaxStations = { { 1, 1.0 / 3 }, { 2, 1.0 / 3 }, { 3, 1.0 / 3 } };
		T.CargoStations = { { 4, 1.0 } };
		T.StructuralFrameOrigin = FVector(-286.3 + 58.2 * 2.54, 0.0, 15.5 * 2.54);
		T.MainGearX = 2.863;
		T.Wheelbase = 1.651;
		T.FlapDetentsDeg = { 0, 10, 20, 30 };
		T.FlapLimitsKts = { 163, 110, 85, 85 };
		T.ClipFlapDeg = 30;
		T.bPiston = true;
		T.FanRpmAtFull = 2700;
		T.FanBlades = 2;
		T.TailStrikeDeg = 14.0;
		T.RotateKts = 55;
		T.ApproachKts = 65;
		T.ChaseArmCm = 1500;
		T.Lights = { { 2.308, -5.489, 1.957 }, { 2.308, 5.489, 1.957 }, { 7.631, 0, 0.998 }, { 2.506, -5.489, 1.954 }, { 2.506, 5.489, 1.954 },
			{ 7.631, 0, 1.02 }, { 7.656, 0, 2.607 }, { 7.656, 0, 2.62 } };
		T.LandingLight = FVector(1.969, -2.77, 1.893);
		T.bOneLandingLight = true;
		const double Cabin[][4] = { { 1.25, 1.486, 0.502, 0.507 }, { 1.5, 1.507, 0.487, 0.521 }, { 1.75, 1.733, 0.485, 0.537 }, { 2.0, 1.822, 0.479, 0.555 },
			{ 2.25, 1.761, 0.483, 0.567 }, { 2.5, 1.747, 0.492, 0.569 }, { 2.75, 1.74, 0.506, 0.567 }, { 3.0, 1.738, 0.52, 0.56 }, { 3.25, 1.738, 0.537, 0.549 },
			{ 3.5, 1.739, 0.56, 0.524 }, { 3.75, 1.669, 0.581, 0.491 } };
		T.Cockpit = FCockpitSpec::FromTable(FVector(2.327, -0.26, 1.652), 0.58, 1.832, 0.5, 3.6, Cabin, UE_ARRAY_COUNT(Cabin));
		T.Cockpit.ShellX0 = 1.45;
		T.Cockpit.bLight = true;
		T.Cockpit.Layout = ECockpitLayout::C172G1000;
		T.Cockpit.bCentrePost = false;
		// One-piece windshield, the door windows and the rear side windows, seen from the left seat.
		T.Cockpit.Windows = { FVector4(-180, 32, -12, 45), FVector4(38, 148, -40, 14), FVector4(154, 176, -25, 10) };
		Out.Add(T);
	}
	return Out;
}
}

const TArray<FAircraftType>& FAircraftType::All()
{
	static const TArray<FAircraftType> Types = MakeTypes();
	return Types;
}

const FAircraftType& FAircraftType::Find(const FString& Id)
{
	for (const FAircraftType& T : All())
	{
		if (T.Id.Equals(Id, ESearchCase::IgnoreCase))
		{
			return T;
		}
	}
	return All()[0];
}

TCHAR FAircraftType::CodeLetter() const
{
	const double Span = SpanM();
	return Span < 15.0 ? 'A' : Span < 24.0 ? 'B' : Span < 36.0 ? 'C' : Span < 52.0 ? 'D' : Span < 65.5 ? 'E' : 'F';
}

const FAircraftType& FAircraftType::ForStand(TCHAR StandCode, uint32 Seed)
{
	if (StandCode == 'A' || StandCode == 'B')
	{
		return Find(TEXT("C172"));
	}
	const bool bNarrow = StandCode < 'E' || Seed % 100 < 25;
	return bNarrow ? Find((Seed / 100) % 2 ? TEXT("737") : TEXT("A320")) : Find(TEXT("777"));
}
