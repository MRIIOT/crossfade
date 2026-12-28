using UnrealBuildTool;

public class CrossfadeEditorTarget : TargetRules
{
	public CrossfadeEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
		ExtraModuleNames.AddRange(new string[] { "Crossfade", "CrossfadeSpeed" });
	}
}
