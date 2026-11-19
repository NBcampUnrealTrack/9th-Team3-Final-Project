using UnrealBuildTool;

/**
 * 개발 전용 도구 모음: 몬스터 치트와 테스트 도우미.
 * DeveloperTool 모듈이라 Shipping 빌드에는 포함되지 않으므로, 게임 코드가 이 모듈에 의존하면 안 된다.
 */
public class knightDev : ModuleRules
{
	public knightDev(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine"
		});

		PrivateDependencyModuleNames.AddRange(new string[] {
			"AIModule",
			"AssetRegistry",
			"CommonUI",
			"CommonLoadingScreen",
			"GameplayAbilities",
			"GameplayTags",
			"GameplayTasks",
			"InputCore",
			"knight",
			"knightUI",
			"knightInventory",
			"knightPerfTracker",
			"UMG",
			"Slate",
			"SlateCore",
			// 모션 전시 맵 설명판: 입력 태그 → 지금 할당된 키
			"EnhancedInput"
		});

		// 모션 전시 맵 감독의 에디터 미리보기 버튼(시뮬레이트 시작, 카메라 옮기기)
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[] {
				"UnrealEd",
				"CinematicCamera",
				"Niagara",
				"RHI",
				"RenderCore",
				"LevelEditor"
			});
		}
	}
}
