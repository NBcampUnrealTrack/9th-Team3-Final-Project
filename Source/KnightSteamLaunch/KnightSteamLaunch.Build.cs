using UnrealBuildTool;

public class KnightSteamLaunch : ModuleRules
{
	public KnightSteamLaunch(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new[] { "Core", "SteamShared" });
		AddEngineThirdPartyPrivateStaticDependencies(Target, "Steamworks");
	}
}
