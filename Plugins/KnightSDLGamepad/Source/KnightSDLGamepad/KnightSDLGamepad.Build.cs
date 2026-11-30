using System.IO;
using UnrealBuildTool;

public class KnightSDLGamepad : ModuleRules
{
	public KnightSDLGamepad(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new[] {
			"ApplicationCore", "Core", "CoreUObject", "Engine", "InputCore", "InputDevice", "Projects"
		});

		string thirdPartyDir = Path.Combine(PluginDirectory, "Source", "ThirdParty");
		string sdlDir = Path.Combine(thirdPartyDir, "SDL3");
		PrivateIncludePaths.Add(Path.Combine(sdlDir, "include"));
		PublicAdditionalLibraries.Add(Path.Combine(sdlDir, "Win64", "SDL3.lib"));
		PublicDelayLoadDLLs.Add("SDL3.dll");
		RuntimeDependencies.Add("$(PluginDir)/Binaries/ThirdParty/Win64/SDL3.dll",
			Path.Combine(sdlDir, "Win64", "SDL3.dll"), StagedFileType.NonUFS);
	}
}
