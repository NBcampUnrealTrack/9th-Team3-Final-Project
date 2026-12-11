#include "Misc/AutomationTest.h"
#include "Kismet/GameplayStatics.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

// #1206 first-launch sortie guide: the per-slot "shown" flag survives a save round trip and starts false on older saves.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKnightOperationMapGuideSaveTest, "Knight.Menu.OperationMapGuide.SaveFlag",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKnightOperationMapGuideSaveTest::RunTest(const FString& Parameters)
{
	const UknightSaveSubsystem* const Saves = GetDefault<UknightSaveSubsystem>();

	UknightSaveGame* const Fresh = NewObject<UknightSaveGame>();
	TestFalse(TEXT("새 세이브는 안내를 보지 않은 상태"), Fresh->bOperationMapGuideShown);
	TestEqual(TEXT("현재 세이브 버전 13"), UknightSaveGame::CurrentVersion, 13);

	// v12 slot (written before the flag existed): migration leaves it unseen and lifts the version.
	UknightSaveGame* const Old = NewObject<UknightSaveGame>();
	Old->SaveVersion = 12;
	Old->bHasTutorialProgressData = true;
	Old->bOperationMapGuideShown = true;
	TestTrue(TEXT("v12 세이브 마이그레이션 성공"), Saves->MigrateSave(*Old));
	TestFalse(TEXT("v12 세이브는 플래그 false"), Old->bOperationMapGuideShown);
	TestEqual(TEXT("v12 → 13"), Old->SaveVersion, UknightSaveGame::CurrentVersion);

	// A marked v13 slot keeps the flag through write and read.
	UknightSaveGame* const Marked = NewObject<UknightSaveGame>();
	Marked->bHasTutorialProgressData = true;
	Marked->bOperationMapGuideShown = true;
	TArray<uint8> Bytes;
	TestTrue(TEXT("메모리에 저장"), UGameplayStatics::SaveGameToMemory(Marked, Bytes));
	UknightSaveGame* const Loaded = Cast<UknightSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
	TestNotNull(TEXT("다시 읽기"), Loaded);
	if (Loaded)
	{
		TestTrue(TEXT("읽은 세이브 마이그레이션 성공"), Saves->MigrateSave(*Loaded));
		TestTrue(TEXT("표시한 플래그가 유지됨"), Loaded->bOperationMapGuideShown);
	}
	return true;
}

#endif
