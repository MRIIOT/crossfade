using System.IO;
using UnrealBuildTool;

public class Crossfade : ModuleRules
{
	public Crossfade(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// The Core files keep private helpers with the same names.
		bUseUnity = false;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput" });
		PrivateDependencyModuleNames.AddRange(new string[] {
			"ImageCore", "Slate", "SlateCore", "UMG", "HeadMountedDisplay", "XRBase", "OpenXRHMD", "ProceduralMeshComponent", "HTTP", "Json", "Sockets" });
		RuntimeDependencies.Add("$(ProjectDir)/Art/Crossfade.png", StagedFileType.UFS);
		// The speech and voice models are optional. tools/get-models.ps1 fetches them.
		string Libraries = Path.GetFullPath(Path.Combine(ModuleDirectory, "../../ThirdParty"));
		bool bAndroid = Target.Platform == UnrealTargetPlatform.Android;
		string Whisper = Path.Combine(Libraries, "Whisper", bAndroid ? "Android" : "Win64");
		string[] Parts = bAndroid ? new string[] { "libwhisper.a", "libggml.a", "libggml-cpu.a", "libggml-base.a" }
			: new string[] { "whisper.lib", "ggml.lib", "ggml-cpu.lib", "ggml-base.lib" };
		bool bWhisper = System.Array.TrueForAll(Parts, Part => File.Exists(Path.Combine(Whisper, Part)));
		if (bWhisper)
		{
			PrivateIncludePaths.Add(Path.Combine(Libraries, "Whisper", "include"));
			foreach (string Part in Parts) PublicAdditionalLibraries.Add(Path.Combine(Whisper, Part));
		}
		PrivateDefinitions.Add("CROSSFADE_WHISPER=" + (bWhisper ? 1 : 0));
		bool bSpleeter = File.Exists(Path.Combine(Libraries, "Onnx/arm64-v8a/libonnxruntime.so"));
		if (bSpleeter) PrivateIncludePaths.Add(Path.Combine(Libraries, "Onnx", "include"));
		PrivateDefinitions.Add("CROSSFADE_SPLEETER=" + (bSpleeter ? 1 : 0));

		AddEngineThirdPartyPrivateStaticDependencies(Target, "OpenXR");
		if (Target.Platform == UnrealTargetPlatform.Android)
		{
			AdditionalPropertiesForReceipt.Add("AndroidPlugin", Path.Combine(ModuleDirectory, "CrossfadePreview_UPL.xml"));
			AdditionalPropertiesForReceipt.Add("AndroidPlugin", Path.Combine(ModuleDirectory, "CrossfadeIcon_UPL.xml"));
			AdditionalPropertiesForReceipt.Add("AndroidPlugin", Path.Combine(ModuleDirectory, "CrossfadeDrop_UPL.xml"));
			AdditionalPropertiesForReceipt.Add("AndroidPlugin", Path.Combine(ModuleDirectory, "CrossfadeManifest_UPL.xml"));
			if (bSpleeter) AdditionalPropertiesForReceipt.Add("AndroidPlugin", Path.Combine(ModuleDirectory, "CrossfadeModels_UPL.xml"));
			PublicSystemLibraries.AddRange(new string[] { "aaudio", "mediandk" });
		}
	}
}
