using UnrealBuildTool;

public class KnightCombatHapticsRuntime : ModuleRules
{
	public KnightCombatHapticsRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
	}
}
