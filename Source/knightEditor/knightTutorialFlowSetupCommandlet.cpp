#include "knightTutorialFlowSetupCommandlet.h"
#include "Tutorial/KnightTutorialGameMode.h"
#include "GameFlow/KnightFlowSettings.h"
#include "GameFlow/KnightStageCatalog.h"
#include "Quest/KnightQuestData.h"
#include "Quest/KnightProgressionIds.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/HUD.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"

int32 UknightTutorialFlowSetupCommandlet::Main(const FString& Params)
{
	int32 Errors = 0;
	auto Check = [&](bool Pass, const FString& Label)
	{
		Errors += !Pass;
		UE_LOG(LogTemp, Display, TEXT("TutorialFlowSetup %s %s"), Pass ? TEXT("PASS") : TEXT("FAIL"), *Label);
	};
	auto* Catalog = const_cast<UKnightQuestCatalog*>(UKnightQuestSettings::LoadCatalog());
	auto* Stages = GetDefault<UKnightFlowSettings>()->StageCatalog.LoadSynchronous();
	auto* Quest = Catalog ? Catalog->FindQuest(KnightProgressionIds::TutorialQuest) : nullptr;
	auto* Stage = Stages ? Stages->Stages.FindByPredicate([](const auto& S) { return S.StageId == KnightProgressionIds::TutorialStage; }) : nullptr;
	auto* Map = LoadObject<UWorld>(nullptr, TEXT("/Game/Knight/Maps/L_Tutorial.L_Tutorial"));
	Check(Quest && Stage && Map && Map->GetWorldSettings(), TEXT("Phase 1 assets load"));
	if (Errors) return 1;
	const TCHAR* BPPath = TEXT("/Game/Knight/Blueprints/BP_GM_Tutorial");
	auto* BP = LoadObject<UBlueprint>(nullptr, TEXT("/Game/Knight/Blueprints/BP_GM_Tutorial.BP_GM_Tutorial"));
	if (FParse::Param(*Params, TEXT("Configure")))
	{
		auto* RaidClass = LoadClass<AGameModeBase>(nullptr, TEXT("/Game/Knight/Blueprints/BP_GM_Raid01.BP_GM_Raid01_C"));
		Check(RaidClass != nullptr, TEXT("existing raid gameplay defaults load"));
		if (Errors) return 1;
		if (!BP)
		{
			BP = FKismetEditorUtilities::CreateBlueprint(AKnightTutorialGameMode::StaticClass(), CreatePackage(BPPath), TEXT("BP_GM_Tutorial"), BPTYPE_Normal,
				UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass(), TEXT("TutorialPhase2"));
			if (BP) FAssetRegistryModule::AssetCreated(BP);
		}
		Check(BP && BP->ParentClass == AKnightTutorialGameMode::StaticClass(), TEXT("dedicated non-raid tutorial GameMode"));
		if (Errors) return 1;
		FKismetEditorUtilities::CompileBlueprint(BP);
		auto* Defaults = Cast<AGameModeBase>(BP->GeneratedClass->GetDefaultObject());
		const auto* Reference = RaidClass->GetDefaultObject<AGameModeBase>();
		// Reuse gameplay pawn/controller/HUD only. Never inherit raid spawn, results, timers or raid GameState.
		Defaults->DefaultPawnClass = Reference->DefaultPawnClass;
		Defaults->PlayerControllerClass = Reference->PlayerControllerClass;
		Defaults->HUDClass = Reference->HUDClass;
		Defaults->PlayerStateClass = Reference->PlayerStateClass;
		FBlueprintEditorUtils::MarkBlueprintAsModified(BP);
		FKismetEditorUtilities::CompileBlueprint(BP);
		Check(BP->Status != BS_Error, TEXT("tutorial Blueprint compiles"));
		Map->GetWorldSettings()->DefaultGameMode = BP->GeneratedClass;
		Quest->bContentEnabled = true;
		Quest->bRepeatable = false;
		Stage->bContentEnabled = true;
		Stage->bShowOnMap = true;
		Stage->RegionName = Quest->DisplayName;
		Stage->GlobeLocation = FVector2D(0,0);
		Stage->GlobeRegionRadius = 14.f;
		if (!Catalog->MapPlacements.ContainsByPredicate([](const auto& P) { return P.QuestId == KnightProgressionIds::TutorialQuest; }))
		{
			auto& Placement = Catalog->MapPlacements.AddDefaulted_GetRef();
			Placement.QuestId = Quest->QuestId;
			Placement.RegionId = Stage->StageId;
			Placement.MarkerOffset = FVector2D(-16,10);
		}
		auto SaveTutorialAsset = [&](UObject* Asset, bool bMap = false)
		{
			Asset->MarkPackageDirty();
			FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone; Args.SaveFlags = SAVE_NoError;
			Check(UPackage::SavePackage(Asset->GetOutermost(), Asset, *FPackageName::LongPackageNameToFilename(Asset->GetOutermost()->GetName(),
				bMap ? FPackageName::GetMapPackageExtension() : FPackageName::GetAssetPackageExtension()), Args), TEXT("saved ") + Asset->GetPathName());
		};
		if (Errors) return 1;
		SaveTutorialAsset(BP); SaveTutorialAsset(Quest); SaveTutorialAsset(Stages); SaveTutorialAsset(Catalog); SaveTutorialAsset(Map, true);
	}
	FText Reason;
	Check(Quest->bContentEnabled && !Quest->bRepeatable && Quest->HasValidConfiguration(Reason), TEXT("enabled single-clear tutorial with gold-only reward configuration"));
	Check(Stage->bContentEnabled && Stage->bShowOnMap && Stage->RaidDefinition.IsNull()
		&& Stage->GameplayMap.ToSoftObjectPath().GetLongPackageName() == KnightProgressionIds::TutorialMap, TEXT("stage points to original tutorial map"));
	Check(BP && Map->GetWorldSettings()->DefaultGameMode == BP->GeneratedClass
		&& BP->GeneratedClass->IsChildOf(AKnightTutorialGameMode::StaticClass()), TEXT("map resolves tutorial GameMode"));
	int32 Placements = 0;
	for (const auto& P : Catalog->MapPlacements) if (P.QuestId == Quest->QuestId) { ++Placements; Check(P.RegionId == Stage->StageId, TEXT("tutorial placement references correct stage")); }
	Check(Placements == 1, TEXT("one tutorial marker"));
	for (TActorIterator<APlayerStart> It(Map); It; ++It) UE_LOG(LogTemp, Display, TEXT("TutorialFlowSetup PlayerStart %s %s"), *It->GetName(), *It->GetActorLocation().ToString());
	if (BP)
	{
		const auto* D = BP->GeneratedClass->GetDefaultObject<AGameModeBase>();
		UE_LOG(LogTemp, Display, TEXT("TutorialFlowSetup pawn=%s controller=%s HUD=%s state=%s"), *GetPathNameSafe(D->DefaultPawnClass.Get()),
			*GetPathNameSafe(D->PlayerControllerClass.Get()), *GetPathNameSafe(D->HUDClass.Get()), *GetPathNameSafe(D->GameStateClass.Get()));
	}
	for (const TCHAR* Id : {TEXT("Quest_0001"), TEXT("Quest_0002"), TEXT("Quest_0003")})
	{
		const auto* Existing = Catalog->FindQuest(Id);
		Check(Existing && Existing->Objective == EKnightQuestObjective::DefeatBoss && Existing->HasValidConfiguration(Reason), FString(TEXT("unchanged boss quest validates ")) + Id);
	}
	return Errors ? 1 : 0;
}
