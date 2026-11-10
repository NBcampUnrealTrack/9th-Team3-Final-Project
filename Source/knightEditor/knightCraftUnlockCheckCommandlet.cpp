#include "knightCraftUnlockCheckCommandlet.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Item/knightEquipmentData.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "Quest/KnightQuestData.h"
#include "Raid/knightRaidSubsystem.h"
#include "UObject/SavePackage.h"
#include "WidgetBlueprint.h"

int32 UknightCraftUnlockCheckCommandlet::Main(const FString& Params)
{
	int32 Errors = 0, Assertions = 0;
	auto Check = [&](bool Pass, const FString& What)
	{
		++Assertions; if (!Pass) ++Errors;
		UE_LOG(LogTemp, Display, TEXT("CraftUnlock %s %s"), Pass ? TEXT("PASS") : TEXT("FAIL"), *What);
	};
	const TCHAR* Families[] = { TEXT("Janyeol"), TEXT("Janhyang"), TEXT("Heukgwan") };
	const FName QuestIds[] = { TEXT("Quest_0001"), TEXT("Quest_0002"), TEXT("Quest_0003") };
	const auto* Catalog = UKnightQuestSettings::LoadCatalog();
	const auto* Maintenance = UknightEquipmentSettings::LoadCatalog();
	if (!Catalog || !Maintenance) return 1;
	TArray<UknightCraftRecipeDefinition*> Recipes[3];
	TArray<FAssetData> Assets;
	auto& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.ScanPathsSynchronous({TEXT("/Game/Knight/Data/Equipment")});
	Registry.GetAssetsByPath(TEXT("/Game/Knight/Data/Equipment"), Assets, true);
	for (int32 I = 0; I < 3; ++I)
	{
		const auto* Quest = Catalog->FindQuest(QuestIds[I]); FText Reason;
		Check(Quest && Quest->BossId == Families[I] && Quest->Difficulty == EKnightQuestDifficulty::Normal
			&& Quest->bContentEnabled && !Quest->bMapExplorationOnly && Quest->HasValidConfiguration(Reason),
			FString::Printf(TEXT("actual enabled normal quest %s boss=%s %s"), *QuestIds[I].ToString(), Families[I], *Reason.ToString()));
		const FString Folder = FString(TEXT("/Game/Knight/Data/Equipment/")) + Families[I] + TEXT("/");
		for (const FAssetData& Asset : Assets)
			if (Asset.AssetClassPath == UknightCraftRecipeDefinition::StaticClass()->GetClassPathName()
				&& Asset.PackageName.ToString().StartsWith(Folder))
			{
				auto* Recipe = Cast<UknightCraftRecipeDefinition>(Asset.GetAsset());
				if (!Recipe) { Check(false, Asset.GetSoftObjectPath().ToString()); continue; }
				Check(Recipe->Result && Recipe->Result->GetPathName().StartsWith(Folder), TEXT("recipe result belongs to authored family: ") + Recipe->GetName());
				Recipes[I].Add(Recipe);
			}
		Check(Recipes[I].Num() == (I == 2 ? 4 : 9), FString::Printf(TEXT("all authored %s recipes including A/B: %d"), Families[I], Recipes[I].Num()));
	}
	if (Errors) return 1;
	if (FParse::Param(*Params, TEXT("PatchAssets")))
	{
		for (int32 I = 0; I < 3; ++I) for (auto* Recipe : Recipes[I])
		{
			Recipe->RequiredCompletedQuestId = QuestIds[I];
			Recipe->MarkPackageDirty();
			FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone; Args.SaveFlags = SAVE_NoError;
			Check(UPackage::SavePackage(Recipe->GetOutermost(), Recipe,
				*FPackageName::LongPackageNameToFilename(Recipe->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension()), Args),
				FString::Printf(TEXT("saved %s item=%s quest=%s set=%s"), *Recipe->GetPathName(), *Recipe->Result->GetPrimaryAssetId().ToString(),
					*QuestIds[I].ToString(), *Recipe->Result->SetTag.ToString()));
		}
		for (const TCHAR* Path : { TEXT("/Game/Knight/UI/Menu/Maintenance/WBP_KnightMaintenance"), TEXT("/Game/Knight/UI/Menu/Maintenance/WBP_KnightMaintenanceEntry") })
		{
			auto* BP = LoadObject<UWidgetBlueprint>(nullptr, Path); FCompilerResultsLog Log;
			if (BP) FKismetEditorUtilities::CompileBlueprint(BP, EBlueprintCompileOptions::None, &Log);
			Check(BP && Log.NumErrors == 0, FString(TEXT("widget compiles: ")) + Path);
		}
		return Errors ? 1 : 0;
	}
	for (int32 I = 0; I < 3; ++I) for (const auto* Recipe : Recipes[I])
		Check(Recipe->RequiredCompletedQuestId == QuestIds[I], TEXT("persisted recipe gate: ") + Recipe->GetName());
	for (const UknightCraftRecipeDefinition* Recipe : Maintenance->Recipes)
		if (Recipe && Recipe->GetPathName().StartsWith(TEXT("/Game/Knight/Dev/")))
			Check(Recipe->RequiredCompletedQuestId.IsNone(), TEXT("developer recipe unchanged: ") + Recipe->GetName());
	FString Namespace, UserDir;
	if (!FParse::Value(FCommandLine::Get(), TEXT("KnightSaveTestNamespace="), Namespace) || Namespace.IsEmpty()
		|| !FParse::Value(FCommandLine::Get(), TEXT("UserDir="), UserDir) || !UserDir.Contains(TEXT("CraftUnlockTest"))
		|| !FPaths::ProjectSavedDir().Contains(TEXT("CraftUnlockTest"))) return 1;
	UGameInstance* GI = NewObject<UGameInstance>(GEngine); GI->AddToRoot(); GI->InitializeStandalone();
	auto* Saves = GI->GetSubsystem<UknightSaveSubsystem>();
	auto* Progress = GI->GetSubsystem<UknightProgressionSubsystem>();
	auto* Raid = GI->GetSubsystem<UknightRaidSubsystem>();
	auto Drain = [&]()
	{
		const double Limit = FPlatformTime::Seconds() + 15;
		while (!Saves->CanStartAtomicTransaction() && FPlatformTime::Seconds() < Limit)
		{
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			FTSTicker::GetCoreTicker().Tick(.01f); FPlatformProcess::Sleep(.01f);
		}
		Check(Saves->CanStartAtomicTransaction(), TEXT("normal async save finishes"));
	};
	auto VerifyGates = [&](int32 Cleared)
	{
		for (int32 I = 0; I < 3; ++I) for (const auto* Recipe : Recipes[I])
			Check(Progress->IsCraftRecipeUnlocked(Recipe) == (I < Cleared),
				FString::Printf(TEXT("clears=%d %s unlocked=%d"), Cleared, *Recipe->GetName(), I < Cleared));
	};
	if (FParse::Param(*Params, TEXT("Read")))
	{
		for (int32 I = 0; I <= 3; ++I)
		{
			const FString Slot = FString::Printf(TEXT("After%d"), I);
			Check(Saves->DoesSlotExist(Slot) && Saves->SelectSlot(Slot), TEXT("separate-process restore ") + Slot);
			VerifyGates(I);
		}
	}
	else
	{
		if (Saves->DoesSlotExist(TEXT("Gate"))) { Check(false, TEXT("requires fresh isolated namespace")); }
		else
		{
			Saves->SelectSlot(TEXT("Gate")); auto* Data = Saves->GetSaveGame(); Data->Money = 987654;
			for (const auto& Family : Recipes) for (const auto* Recipe : Family)
				for (const auto& Cost : Recipe->Costs) Data->ItemCounts.FindOrAdd(Cost.Item->GetPrimaryAssetId()) = 999;
			// Hard completion alone must not satisfy the normal quest condition.
			for (const TCHAR* Family : Families) Data->CompletedQuestIds.Add(*FString::Printf(TEXT("Quest_%s_Hard"), Family));
			VerifyGates(0);
			auto Snapshot = [&](int32 Count)
			{
				Saves->RequestSave(); Drain();
				Check(UGameplayStatics::SaveGameToSlot(Data, TEXT("KnightProgress_Test_") + Namespace + FString::Printf(TEXT("_After%d"), Count), 0), TEXT("isolated checkpoint for next-process reload"));
			};
			auto Blocked = [&](int32 FirstLocked)
			{
				const auto Counts = Data->ItemCounts; const int64 Money = Data->Money;
				for (int32 I = FirstLocked; I < 3; ++I) for (const auto* Recipe : Recipes[I])
					Check(!Progress->CanCraftPart(Recipe) && !Progress->CraftPart(Recipe), TEXT("direct craft rejected: ") + Recipe->GetName());
				Check(Counts.OrderIndependentCompareEqual(Data->ItemCounts) && Money == Data->Money, TEXT("blocked crafts consume no resources and create no equipment"));
			};
			Blocked(0); Snapshot(0);
			for (int32 I = 0; I < 3; ++I)
			{
				const auto* Quest = Catalog->FindQuest(QuestIds[I]);
				auto Begin = [&]() { return Raid->BeginRun(Quest->StageId, Quest->QuestId, Quest->BossId, Quest->Difficulty, Saves->GetActiveSlotId()); };
				auto Settle = [&](bool Success, EknightRaidFailReason Reason)
				{
					FknightRaidResult Result; Result.RunId = Begin(); Result.StageId = Quest->StageId;
					Result.bSuccess = Success; Result.FailReason = Reason; Result.ElapsedTime = 60;
					Raid->GetActiveQuestRunContext(Result.QuestContext);
					Check(Raid->RecordResult(Result), TEXT("existing raid result path accepts fixture")); Drain(); Raid->EndRun();
				};
				const FGuid Run = Begin(); Check(!Progress->IsQuestCompleted(Quest->QuestId), TEXT("quest entry is not completion")); Raid->CancelRun(Run);
				Settle(false, EknightRaidFailReason::KnightDestroyed); Settle(false, EknightRaidFailReason::Abandoned);
				VerifyGates(I); Blocked(I);
				Settle(true, EknightRaidFailReason::None); VerifyGates(I + 1); Blocked(I + 1); Snapshot(I + 1);
				for (const auto* Recipe : Recipes[I])
				{
					TMap<FPrimaryAssetId, int32> Expected = Data->ItemCounts;
					for (const auto& Cost : Recipe->Costs) Expected.FindChecked(Cost.Item->GetPrimaryAssetId()) -= Cost.Count;
					++Expected.FindOrAdd(Recipe->Result->GetPrimaryAssetId());
					const int64 Money = Data->Money;
					Check(Progress->CanCraftPart(Recipe) && Progress->CraftPart(Recipe)
						&& Expected.OrderIndependentCompareEqual(Data->ItemCounts) && Money == Data->Money,
						TEXT("unlocked craft consumes exact authored costs once: ") + Recipe->GetName()); Drain();
					Check(!Progress->CraftPart(Recipe) && Expected.OrderIndependentCompareEqual(Data->ItemCounts), TEXT("duplicate craft rejected without spending"));
				}
			}
			Saves->SelectSlot(TEXT("Other")); VerifyGates(0);
			// Existing owned equipment remains usable without a boss clear.
			const auto* Weapon = LoadObject<UknightWeaponItemDefinition>(nullptr, TEXT("/Game/Knight/Data/Equipment/Janyeol/DA_Equipment_Janyeol_Weapon"));
			Data = Saves->GetSaveGame(); Data->ItemCounts.Add(Weapon->GetPrimaryAssetId(), 1); Data->Money = 99999;
			Check(Progress->SetEquippedPart(Weapon), TEXT("owned locked-recipe weapon can equip")); Drain();
			Progress->ClearEquippedSlot(Weapon->SlotTag); Drain();
			FKnightWeaponUpgradeReceipt Receipt;
			Check(Progress->TryUpgradeWeapon(Weapon, Receipt) == EKnightWeaponUpgradeOutcome::Success
				&& Progress->GetItemCount(Weapon) == 1, TEXT("owned locked-recipe weapon can unequip and enhance")); Drain();
			// Existing completion fields (including released aliases) need no new save schema.
			auto* Legacy = NewObject<UknightSaveGame>(); Legacy->CompletedQuestIds.Add(TEXT("Quest_Janyeol_Normal")); Legacy->Money = 123;
			Check(UGameplayStatics::SaveGameToSlot(Legacy, TEXT("KnightProgress_Test_") + Namespace + TEXT("_Legacy"), 0)
				&& Saves->SelectSlot(TEXT("Legacy")), TEXT("existing completion snapshot loads")); VerifyGates(1);
		}
	}
	Drain();
	UWorld* World = GI->GetWorld(); GI->Shutdown(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false); GI->RemoveFromRoot();
	UE_LOG(LogTemp, Display, TEXT("CraftUnlock COMPLETE assertions=%d errors=%d"), Assertions, Errors);
	return Errors ? 1 : 0;
}
