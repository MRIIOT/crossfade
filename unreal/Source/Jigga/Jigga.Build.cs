using UnrealBuildTool;

public class Jigga : ModuleRules
{
	public Jigga(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// The Core files keep private helpers with the same names.
		bUseUnity = false;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput" });
		PrivateDependencyModuleNames.AddRange(new string[] {
			"Slate", "SlateCore", "UMG", "HeadMountedDisplay", "XRBase", "OpenXRHMD", "ProceduralMeshComponent", "HTTP", "Json" });
		AddEngineThirdPartyPrivateStaticDependencies(Target, "OpenXR");
		if (Target.Platform == UnrealTargetPlatform.Android)
		{
			AdditionalPropertiesForReceipt.Add("AndroidPlugin", System.IO.Path.Combine(ModuleDirectory, "JiggaPreview_UPL.xml"));
			PublicSystemLibraries.AddRange(new string[] { "aaudio", "mediandk" });
		}
	}
}
