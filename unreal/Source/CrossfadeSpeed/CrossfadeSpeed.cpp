#include "IOpenXRExtensionPlugin.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogCrossfadeSpeed, Log, All);

/**
 * Asks the headset to keep its processors at a steady speed. Left alone, it slows them
 * down to save power whenever a scene fits, and the next busy moment stutters.
 * This is its own module because it has to load before the headset is set up.
 */
class FCrossfadeSpeed : public IModuleInterface, public IOpenXRExtensionPlugin
{
public:
	virtual void StartupModule() override { RegisterOpenXRExtensionModularFeature(); }
	virtual void ShutdownModule() override { UnregisterOpenXRExtensionModularFeature(); }

	virtual FString GetDisplayName() override { return TEXT("CrossfadeSpeed"); }
	virtual bool GetOptionalExtensions(TArray<const ANSICHAR*>& Out) override
	{
		Out.Add(XR_EXT_PERFORMANCE_SETTINGS_EXTENSION_NAME);
		return true;
	}
	virtual void PostCreateInstance(XrInstance Instance) override
	{
		// This finds nothing if the headset doesn't offer it.
		if (XR_FAILED(xrGetInstanceProcAddr(Instance, "xrPerfSettingsSetPerformanceLevelEXT", reinterpret_cast<PFN_xrVoidFunction*>(&SetLevel)))) SetLevel = nullptr;
	}
	virtual void PostCreateSession(XrSession Session) override
	{
		if (!SetLevel) { UE_LOG(LogCrossfadeSpeed, Display, TEXT("This headset picks its own speed")); return; }
		const XrResult Cpu = SetLevel(Session, XR_PERF_SETTINGS_DOMAIN_CPU_EXT, XR_PERF_SETTINGS_LEVEL_SUSTAINED_HIGH_EXT);
		const XrResult Gpu = SetLevel(Session, XR_PERF_SETTINGS_DOMAIN_GPU_EXT, XR_PERF_SETTINGS_LEVEL_SUSTAINED_HIGH_EXT);
		UE_LOG(LogCrossfadeSpeed, Display, TEXT("Asked for steady speed: processor %d, graphics %d"), int32(Cpu), int32(Gpu));
	}

private:
	PFN_xrPerfSettingsSetPerformanceLevelEXT SetLevel = nullptr;
};

IMPLEMENT_MODULE(FCrossfadeSpeed, CrossfadeSpeed);
