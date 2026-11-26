using UnrealBuildTool;

public class KnightCombatHapticsEditor : ModuleRules
{
	public KnightCombatHapticsEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new[] {
			"ApplicationCore", "Core", "CoreUObject", "Engine", "InputCore",
			"KnightCombatHapticsRuntime", "Slate", "SlateCore", "ToolMenus", "UnrealEd"
		});
	}
}
