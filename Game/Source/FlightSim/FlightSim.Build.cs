using UnrealBuildTool;

public class FlightSim : ModuleRules
{
	public FlightSim(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// Files keep private helpers with common names (Panel, Green, M) in anonymous namespaces,
		// which clash when unity builds glue them together.
		bUseUnity = false;
		PublicDependencyModuleNames.AddRange(new[] {
			"Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "JSBSimFlightDynamicsModel",
			"HTTP", "HTTPServer", "ImageCore", "ImageWrapper", "Json", "CesiumRuntime", "GeoReferencing", "ProceduralMeshComponent", "Sockets", "AudioMixer", "Slate", "SlateCore", "RenderCore", "RHI"
		});
		if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			PublicFrameworks.Add("IOKit");   // FFlightJoystick reads HID joysticks
		}
	}
}
