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
		T.StructuralFrameOrigin = FVector(-3011.0, 0.0, 574.0);
		T.MainGearX = 37.11;
		T.Wheelbase = 31.2;
		T.FlapDetentsDeg = { 0, 1, 5, 15, 20, 25, 30 };
		T.ClipFlapDeg = 30;
		T.FanRpmAtFull = 2355;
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
		T.Cockpit = FCockpitSpec::B777();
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
