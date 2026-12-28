using UnrealBuildTool;

public class CrossfadeSpeed : ModuleRules
{
	public CrossfadeSpeed(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "HeadMountedDisplay", "XRBase", "OpenXRHMD" });
		AddEngineThirdPartyPrivateStaticDependencies(Target, "OpenXR");
	}
}
