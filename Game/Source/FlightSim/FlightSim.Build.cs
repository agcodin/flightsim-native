using UnrealBuildTool;

public class FlightSim : ModuleRules
{
	public FlightSim(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] {
			"Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "JSBSimFlightDynamicsModel",
			"HTTP", "HTTPServer", "ImageWrapper", "Json", "CesiumRuntime", "GeoReferencing", "ProceduralMeshComponent", "Sockets", "AudioMixer", "Slate", "SlateCore"
		});
		if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			PublicFrameworks.Add("IOKit");   // FFlightJoystick reads HID joysticks
		}
	}
}
