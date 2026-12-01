#include "KnightSDLGamepadDevice.h"

#include "HAL/PlatformProcess.h"
#include "IInputDeviceModule.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogKnightSDLModule, Log, All);

namespace
{
	struct FSDLLibrary
	{
		explicit FSDLLibrary(const FString& Path) : Handle(FPlatformProcess::GetDllHandle(*Path)) {}
		void* Handle;

		~FSDLLibrary()
		{
			if (Handle)
			{
				FPlatformProcess::FreeDllHandle(Handle);
			}
		}
	};
}

class FKnightSDLGamepadModule final : public IInputDeviceModule
{
public:
	virtual void StartupModule() override
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("KnightSDLGamepad"));
		check(Plugin);
		const FString Path = FPaths::ConvertRelativePathToFull(Plugin->GetBaseDir() / TEXT("Binaries/ThirdParty/Win64/SDL3.dll"));
		Library = MakeShared<FSDLLibrary>(Path);
		if (Library->Handle)
		{
			IInputDeviceModule::StartupModule();
			UE_LOG(LogKnightSDLModule, Log, TEXT("Loaded SDL controller input from %s."), *Path);
		}
		else
		{
			UE_LOG(LogKnightSDLModule, Error, TEXT("Could not load %s."), *Path);
		}
	}

	virtual TSharedPtr<IInputDevice> CreateInputDevice(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler) override
	{
		if (!Library || !Library->Handle)
		{
			return nullptr;
		}
		// Windows owns the device and may release it after module shutdown.
		return MakeShareable(new FKnightSDLGamepadDevice(InMessageHandler),
			[KeepLoaded = Library](FKnightSDLGamepadDevice* Device) { delete Device; });
	}

	virtual void ShutdownModule() override
	{
		if (Library && Library->Handle)
		{
			IModularFeatures::Get().UnregisterModularFeature(GetModularFeatureName(), this);
		}
		Library.Reset();
	}
private:
	TSharedPtr<FSDLLibrary> Library;
};

IMPLEMENT_MODULE(FKnightSDLGamepadModule, KnightSDLGamepad)
