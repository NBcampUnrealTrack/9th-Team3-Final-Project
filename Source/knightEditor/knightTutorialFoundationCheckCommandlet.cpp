#include "knightTutorialFoundationCheckCommandlet.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/WorldSettings.h"
#include "GameFlow/KnightFlowSettings.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "GameFlow/KnightStageCatalog.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "Quest/KnightProgressionIds.h"
#include "Quest/KnightQuestData.h"
#include "Raid/knightRaidSubsystem.h"
#include "UObject/SavePackage.h"

int32 UknightTutorialFoundationCheckCommandlet::Main(const FString& Params)
{
	int32 Checks = 0, Errors = 0;
	auto Check = [&](bool bPass, const FString& Label)
	{
		++Checks;
		if (!bPass) ++Errors;
		UE_LOG(LogTemp, Display, TEXT("TutorialFoundation %s %s"), bPass ? TEXT("PASS") : TEXT("FAIL"), *Label);
	};
	const FName QuestId(TEXT("Quest_0004")), StageId(TEXT("Stage_0004"));
	const TCHAR* QuestPath = TEXT("/Game/Knight/Data/Quests/DA_Quest_Tutorial");
	const FSoftObjectPath MapPath(TEXT("/Game/Knight/Maps/L_Tutorial.L_Tutorial"));
	auto* Catalog = const_cast<UKnightQuestCatalog*>(UKnightQuestSettings::LoadCatalog());
	auto* Stages = GetDefault<UKnightFlowSettings>()->StageCatalog.LoadSynchronous();
	Check(Catalog && Stages, TEXT("configured runtime quest/stage catalogs load"));
	if (!Catalog || !Stages) return 1;

	// Include unregistered assets and the legacy stage catalog in the collision audit.
	auto& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.ScanPathsSynchronous({TEXT("/Game/Knight/Data")});
	TArray<FAssetData> Assets;
	Registry.GetAssetsByPath(TEXT("/Game/Knight/Data"), Assets, true);
	for (const FAssetData& Asset : Assets)
	{
		if (Asset.AssetClassPath == UKnightQuestDefinition::StaticClass()->GetClassPathName())
		{
			const auto* Other = Cast<UKnightQuestDefinition>(Asset.GetAsset());
			Check(Other && (KnightProgressionIds::Quest(Other->QuestId) != QuestId
				|| Other->GetOutermost()->GetName() == QuestPath), TEXT("quest ID collision audit: ") + Asset.AssetName.ToString());
		}
		if (Asset.AssetClassPath == UKnightStageCatalog::StaticClass()->GetClassPathName())
		{
			const auto* Other = Cast<UKnightStageCatalog>(Asset.GetAsset());
			Check(Other != nullptr, TEXT("stage catalog loads: ") + Asset.AssetName.ToString());
			if (Other) for (const auto& Stage : Other->Stages)
				Check(KnightProgressionIds::Stage(Stage.StageId) != StageId || (Other == Stages && Stage.GameplayMap.ToSoftObjectPath() == MapPath),
					TEXT("stage ID collision audit: ") + Other->GetPathName() + TEXT(" / ") + Stage.StageId.ToString());
		}
	}
	if (Errors) return 1;
	if (FParse::Param(*Params, TEXT("CreateAssets")))
	{
		// Fail on an existing target instead of overwriting authored work. Run once, then use read-only checks.
		Check(!FPackageName::DoesPackageExist(QuestPath) && !Catalog->FindQuest(QuestId)
			&& !Stages->Stages.ContainsByPredicate([&](const auto& S) { return S.StageId == StageId; }), TEXT("new IDs and destination are unused"));
		Check(FPackageName::DoesPackageExist(MapPath.GetLongPackageName()), TEXT("existing tutorial map is present"));
		if (Errors) return 1;
		auto* Quest = NewObject<UKnightQuestDefinition>(CreatePackage(QuestPath), TEXT("DA_Quest_Tutorial"), RF_Public | RF_Standalone);
		Quest->QuestId = QuestId;
		Quest->StageId = StageId;
		Quest->DisplayName = FText::FromString(TEXT("튜토리얼"));
		Quest->Objective = EKnightQuestObjective::Tutorial;
		Quest->FirstBossSocketSlots = 0;
		Quest->bContentEnabled = false;
		// Replay policy is undecided. The disabled entry cannot be launched regardless of this flag.
		Catalog->Quests.Add(Quest);
		FKnightStageDefinition& Stage = Stages->Stages.AddDefaulted_GetRef();
		Stage.StageId = StageId;
		Stage.DisplayName = Quest->DisplayName;
		Stage.GameplayMap = TSoftObjectPtr<UWorld>(MapPath);
		Stage.bShowOnMap = false;
		Stage.bContentEnabled = false;
		// No RaidDefinition, boss, map placement or rewards are cloned from combat content.
		auto SaveAsset = [&](UObject* Asset)
		{
			Asset->MarkPackageDirty();
			FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone; Args.SaveFlags = SAVE_NoError;
			Check(UPackage::SavePackage(Asset->GetOutermost(), Asset,
				*FPackageName::LongPackageNameToFilename(Asset->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension()), Args),
				TEXT("save data asset: ") + Asset->GetPathName());
		};
		FAssetRegistryModule::AssetCreated(Quest);
		SaveAsset(Quest); SaveAsset(Catalog); SaveAsset(Stages);
		return Errors ? 1 : 0;
	}

	const auto* Quest = Catalog->FindQuest(QuestId);
	FText Reason;
	Check(Quest && Quest->Objective == EKnightQuestObjective::Tutorial && Quest->HasValidConfiguration(Reason), TEXT("tutorial validates with a placed opponent and gold-only reward configuration"));
	Check(Quest && Quest->DisplayName.ToString() == TEXT("튜토리얼") && Quest->StageId == StageId && Quest->bContentEnabled, TEXT("tutorial name, stage and Phase 2 launch configuration"));
	Check(Catalog->MapPlacements.ContainsByPredicate([&](const auto& P) { return P.QuestId == QuestId && P.RegionId == StageId; }), TEXT("Phase 2 tutorial map placement"));
	for (const TCHAR* NormalId : {TEXT("Quest_0001"), TEXT("Quest_0002"), TEXT("Quest_0003")})
	{
		const auto* Normal = Catalog->FindQuest(NormalId);
		Check(Normal && Normal->HasValidConfiguration(Reason) && Normal->Objective == EKnightQuestObjective::DefeatBoss,
			FString(TEXT("existing boss quest remains valid: ")) + NormalId);
	}
	auto* InvalidBoss = NewObject<UKnightQuestDefinition>();
	InvalidBoss->QuestId = TEXT("InvalidBoss"); InvalidBoss->StageId = StageId; InvalidBoss->DisplayName = FText::FromString(TEXT("Invalid"));
	Check(!InvalidBoss->HasValidConfiguration(Reason), TEXT("ordinary boss quest still rejects missing boss/rewards"));
	const auto* Map = LoadObject<UWorld>(nullptr, *MapPath.ToString());
	Check(Map && Map->GetWorldSettings(), TEXT("existing tutorial map package loads without play or resave"));
	if (Map && Map->GetWorldSettings()) UE_LOG(LogTemp, Display, TEXT("TutorialFoundation authored map GameMode=%s"), *GetPathNameSafe(Map->GetWorldSettings()->DefaultGameMode.Get()));
	if (Errors) return 1;

	FString Namespace, UserDir;
	if (!FParse::Value(FCommandLine::Get(), TEXT("KnightSaveTestNamespace="), Namespace) || Namespace != TEXT("TutorialPhase1")
		|| !FParse::Value(FCommandLine::Get(), TEXT("UserDir="), UserDir) || !UserDir.Contains(TEXT("TutorialFoundationTest"))
		|| !FPaths::ProjectSavedDir().Contains(TEXT("TutorialFoundationTest"))) return 1;
	auto* GI = NewObject<UGameInstance>(GEngine); GI->AddToRoot(); GI->InitializeStandalone();
	auto* Saves = GI->GetSubsystem<UknightSaveSubsystem>();
	auto* Progress = GI->GetSubsystem<UknightProgressionSubsystem>();
	auto* Flow = GI->GetSubsystem<UKnightGameFlowSubsystem>();
	auto* Raid = GI->GetSubsystem<UknightRaidSubsystem>();
	auto Shutdown = [&]()
	{
		UWorld* World = GI->GetWorld();
		GI->Shutdown();
		if (World) { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); }
		GI->RemoveFromRoot();
	};
	Check(!Saves->HasSelectedSlot() && !Progress->HasPassedTutorial(), TEXT("no selected slot cannot inherit tutorial progress"));
	FKnightStageDefinition Stage;
	Check(Flow->FindStageDefinition(StageId, Stage) && Stage.GameplayMap.ToSoftObjectPath() == MapPath
		&& Stage.bContentEnabled && Stage.bShowOnMap && Stage.RaidDefinition.IsNull() && !Stage.bAllowMapExploration,
		TEXT("runtime stage resolves enabled tutorial without raid fallback data; visibility is per-profile"));
	TArray<FKnightStageDefinition> Visible;
	Flow->GetStageDefinitions(Visible);
	Check(!Visible.ContainsByPredicate([&](const auto& S) { return S.StageId == StageId; }), TEXT("existing map enumeration omits tutorial"));
	Check(!Flow->CanLaunchStage(StageId, Reason) && !Catalog->CanSelectQuest(QuestId, GI, Reason), TEXT("no active profile cannot launch tutorial"));
	for (int32 I = 1; I <= 3; ++I)
	{
		FKnightStageDefinition Existing;
		Check(Flow->FindStageDefinition(FName(*FString::Printf(TEXT("Stage_%04d"), I)), Existing) && Existing.bContentEnabled
			&& Existing.GameplayMap.ToSoftObjectPath().GetLongPackageName() == FString::Printf(TEXT("/Game/Knight/Maps/L_Raid%02d"), I),
			FString::Printf(TEXT("Raid %02d retains its enabled stage and map"), I));
	}
	auto Drain = [&]()
	{
		const double Limit = FPlatformTime::Seconds() + 20.0;
		while (Saves->IsSaveInFlight() && FPlatformTime::Seconds() < Limit)
		{
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			FTSTicker::GetCoreTicker().Tick(.01f); FPlatformProcess::Sleep(.01f);
		}
		Check(Saves->CanStartAtomicTransaction(), TEXT("existing async save pipeline finishes"));
	};
	const bool bRead = FParse::Param(*Params, TEXT("Read"));
	const EKnightTutorialProgress States[] = { EKnightTutorialProgress::Incomplete, EKnightTutorialProgress::Completed, EKnightTutorialProgress::Skipped };
	for (int32 I = 0; I < 3; ++I)
	{
		Check(Saves->SelectFixedSlot(I + 1), FString::Printf(TEXT("select isolated fixed slot %d"), I + 1));
		auto* Save = Saves->GetSaveGame();
		if (!Save) { Shutdown(); return 1; }
		if (!bRead)
		{
			Check(Progress->GetTutorialProgress() == EKnightTutorialProgress::Incomplete && !Progress->NeedsTutorialProgressMigration(), TEXT("fresh slot starts incomplete with native data"));
			// Test fixture only: production completion and skip commands are deliberately not implemented.
			Save->TutorialProgress = States[I];
			Saves->RequestSave(); Drain();
		}
		Check(Progress->GetTutorialProgress() == States[I] && Progress->HasPassedTutorial() == (I != 0)
			&& !Progress->NeedsTutorialProgressMigration(), FString::Printf(TEXT("per-slot outcome and shared passed query %d"), I + 1));
		TArray<uint8> Before, After;
		UGameplayStatics::SaveGameToMemory(Save, Before);
		Progress->GetTutorialProgress(); Progress->HasPassedTutorial(); Progress->NeedsTutorialProgressMigration();
		UGameplayStatics::SaveGameToMemory(Save, After);
		Check(Before == After && !Saves->IsSaveInFlight(), TEXT("queries do not mutate state or request a save"));
	}
	if (!bRead)
	{
		const auto* PreChange = Cast<UknightSaveGame>(UGameplayStatics::LoadGameFromSlot(TEXT("KnightProgress_Test_TutorialPhase1_LegacyBlank"), 0));
		Check(PreChange && !PreChange->bHasTutorialProgressData, TEXT("genuine old-binary fixture lacks tutorial marker even when SaveVersion was omitted"));
		// Complement the genuine pre-change blank fixture with a populated version-9 migration fixture.
		const FString Name = TEXT("KnightProgress_Test_TutorialPhase1_LegacyHistory");
		Check(!UGameplayStatics::DoesSaveGameExist(Name, 0), TEXT("legacy history test destination is new"));
		if (Errors) { Shutdown(); return 1; }
		auto* Legacy = NewObject<UknightSaveGame>();
		Legacy->SaveVersion = 9;
		Legacy->Money = 12345;
		Legacy->CompletedQuestIds.Add(TEXT("Quest_0001"));
		Legacy->UnlockedSharedSocketSlots = 2;
		Check(UGameplayStatics::SaveGameToSlot(Legacy, Name, 0), TEXT("write isolated populated v9 fixture"));
	}
	for (const TCHAR* LegacySlot : {TEXT("LegacyHistory"), TEXT("LegacyBlank")})
	{
		Check(Saves->DoesSlotExist(LegacySlot) && Saves->SelectSlot(LegacySlot), FString(TEXT("load v9 fixture or its persisted migration: ")) + LegacySlot);
		auto* Save = Saves->GetSaveGame();
		if (!Save) { Shutdown(); return 1; }
		Check(Progress->NeedsTutorialProgressMigration() && !Progress->HasPassedTutorial()
			&& Progress->GetTutorialProgress() == EKnightTutorialProgress::Incomplete && Save->SaveVersion == UknightSaveGame::CurrentVersion
			&& !Save->bCheatsUsed, TEXT("legacy absence retained without marking completed/skipped"));
		const bool bHasHistory = FString(LegacySlot) == TEXT("LegacyHistory");
		Check(Save->Money == (bHasHistory ? 12345 : 0) && Progress->IsQuestCompleted(TEXT("Quest_0001")) == bHasHistory
			&& Save->UnlockedSharedSocketSlots == (bHasHistory ? 2 : 0), TEXT("existing currency, quest and socket history preserved"));
		if (!bRead) { Saves->RequestSave(); Drain(); }
	}
	Check(Saves->SelectFixedSlot(1) && !Progress->HasPassedTutorial() && !Progress->NeedsTutorialProgressMigration(), TEXT("switch back to fresh slot clears legacy/completed/skipped view"));
	Check(!Catalog->CanSelectQuest(TEXT("Quest_0001"), GI, Reason), TEXT("Phase 2 new incomplete slot cannot bypass tutorial"));
	TArray<uint8> Before, After;
	UGameplayStatics::SaveGameToMemory(Saves->GetSaveGame(), Before);
	Check(!Progress->RecordQuestCompleted(QuestId), TEXT("legacy boss completion API cannot complete tutorial"));
	for (bool bSuccess : { false, true })
	{
		FknightRaidResult Result; Result.RunId = Raid->BeginRun(StageId); Result.StageId = StageId; Result.bSuccess = bSuccess;
		Raid->RecordResult(Result); Raid->EndRun();
	}
	UGameplayStatics::SaveGameToMemory(Saves->GetSaveGame(), After);
	Check(Before == After && !Saves->IsSaveInFlight(), TEXT("bossless raid success/failure cannot settle tutorial or alter progress/rewards"));
	Shutdown();
	UE_LOG(LogTemp, Display, TEXT("TutorialFoundation COMPLETE mode=%s assertions=%d failures=%d"), bRead ? TEXT("Read") : TEXT("Seed"), Checks, Errors);
	return Errors ? 1 : 0;
}
