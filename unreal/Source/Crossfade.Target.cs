using UnrealBuildTool;

public class CrossfadeTarget : TargetRules
{
	public CrossfadeTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
		ExtraModuleNames.AddRange(new string[] { "Crossfade", "CrossfadeSpeed" });
	}
}
