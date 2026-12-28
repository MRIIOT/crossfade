using UnrealBuildTool;

public class JiggaTarget : TargetRules
{
	public JiggaTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
		ExtraModuleNames.AddRange(new string[] { "Jigga", "JiggaSpeed" });
	}
}
