using UnrealBuildTool;

public class JiggaSpeed : ModuleRules
{
	public JiggaSpeed(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "HeadMountedDisplay", "XRBase", "OpenXRHMD" });
		AddEngineThirdPartyPrivateStaticDependencies(Target, "OpenXR");
	}
}
