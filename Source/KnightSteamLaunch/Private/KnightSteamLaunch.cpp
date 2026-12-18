#include "Modules/ModuleManager.h"
#include "HAL/PlatformMisc.h"
#include "SteamSharedModule.h"

THIRD_PARTY_INCLUDES_START
#include "steam/steam_api.h"
THIRD_PARTY_INCLUDES_END

// The installed engine's precompiled Steam OSS has UE_PROJECT_STEAMSHIPPINGID=0.
// Project PostConfigInit runs before the OnlineSubsystem plugin initializes Steam.
class FKnightSteamLaunchModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		constexpr AppId_t KnightAppId = 5895680;
		if (!FSteamSharedModule::Get().AreSteamDllsLoaded() || SteamAPI_RestartAppIfNecessary(KnightAppId))
		{
			FPlatformMisc::RequestExit(false);
		}
		// OnlineSubsystemSteam owns initialization, Steam callbacks and shutdown.
	}
};

IMPLEMENT_MODULE(FKnightSteamLaunchModule, KnightSteamLaunch)
