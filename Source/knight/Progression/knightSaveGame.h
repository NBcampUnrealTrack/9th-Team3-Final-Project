#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "GameplayTagContainer.h"
#include "Progression/KnightTutorialProgress.h"
#include "Quest/KnightQuestTypes.h"
#include "UObject/PrimaryAssetId.h"
#include "knightSaveGame.generated.h"

/** Per-stage record. */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightStageRecord
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Progression")
	int32 ClearCount = 0;

	/** Legacy fastest clear across both difficulties. Kept because old saves cannot attribute it to a difficulty. */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Progression")
	float BestClearTime = 0.f;

	UPROPERTY(SaveGame)
	TMap<EKnightQuestDifficulty, float> BestClearTimes;

	void RecordClearTime(EKnightQuestDifficulty Difficulty, float Seconds)
	{
		if (!FMath::IsFinite(Seconds) || Seconds <= 0.f) return;
		float& Best = BestClearTimes.FindOrAdd(Difficulty);
		if (Best <= 0.f || Seconds < Best) Best = Seconds;
	}
};

/**
 * Game progress (one slot). Personal settings are not here: they live in UknightSharedSettings, and
 * hardware settings in UknightGameUserSettings.
 *
 * Items are stored by FPrimaryAssetId ("Item:AssetName") so saves survive asset moves and class changes.
 */
UCLASS()
class KNIGHT_API UknightSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	/**
	 * Bump when the layout changes, and handle the old version in UknightSaveSubsystem::MigrateSave.
	 * 1: items keyed by FName. 2: primary asset IDs and equipment. 3: explicit unlocks and applied run IDs.
	 * 5: confirmed quest IDs (older saves default to an empty set).
	 * 6: money and first-boss shared socket awards (older saves default to zero/empty).
	 * 7: per-weapon current-step failure counts (older saves default to zero).
	 * 8: shared socket loadout (older saves default to empty slots).
	 * 9: accumulated random weapon upgrade bonus in percentage points (older saves default to zero).
	 * 10: per-slot tutorial outcome and an unresolved legacy-data marker. No access policy migration.
	 * 11: per-slot bCheatsUsed flag separating cheat-touched saves from achievement eligibility (older saves default to false).
	 * 12: best raid times by difficulty. Preserve legacy mixed times without assigning them to either difficulty.
	 * 13: per-slot first-launch menu guide flag (older saves default to false).
	 */
	static constexpr int32 CurrentVersion = 13;

	UPROPERTY(SaveGame)
	int32 SaveVersion = CurrentVersion;

	/** Only future explicit tutorial completion/skip transactions may change this outcome. */
	UPROPERTY(SaveGame)
	EKnightTutorialProgress TutorialProgress = EKnightTutorialProgress::Incomplete;

	/** Default MUST stay false: old tagged saves can omit even SaveVersion when it equals the CDO.
	 * Set true only when creating a new slot (or a future explicit tutorial outcome transaction).
	 * False preserves missing tutorial history across resaves without deciding access or completion. */
	UPROPERTY(SaveGame)
	bool bHasTutorialProgressData = false;

	UPROPERTY(SaveGame)
	TMap<FName, FknightStageRecord> StageRecords;

	/** Explicit unlocks; stages without prerequisites are available by default. */
	UPROPERTY(SaveGame)
	TSet<FName> UnlockedStages;

	/** Written together with rewards, so a repeated result cannot pay twice after loading. */
	UPROPERTY(SaveGame)
	TSet<FGuid> AppliedRaidRuns;

	/** Confirmed quest completions for this save slot. Independent of stage clears and raid results. */
	UPROPERTY(SaveGame)
	TSet<FName> CompletedQuestIds;

	/** Slot currency for quest rewards, later sales and upgrades. */
	UPROPERTY(SaveGame)
	int64 Money = 0;

	/** One first-clear award per BossId across all difficulties. */
	UPROPERTY(SaveGame)
	TSet<FName> FirstDefeatedBossIds;

	UPROPERTY(SaveGame)
	int32 UnlockedSharedSocketSlots = 0;

	/** Index is the shared socket slot; an invalid ID means empty. Never changes ItemCounts. */
	UPROPERTY(SaveGame)
	TArray<FPrimaryAssetId> EquippedSocketItems;

	/** The item box: owned count per item. */
	UPROPERTY(SaveGame)
	TMap<FPrimaryAssetId, int32> ItemCounts;

	/** Upgrade level per part or weapon. */
	UPROPERTY(SaveGame)
	TMap<FPrimaryAssetId, int32> ItemUpgradeLevels;

	/** Failures against the next weapon level only; cleared after success. */
	UPROPERTY(SaveGame)
	TMap<FPrimaryAssetId, int32> WeaponUpgradeFailures;

	/** Current-step bonus, in whole percentage points. Equipment is unique by item ID in this inventory. */
	UPROPERTY(SaveGame)
	TMap<FPrimaryAssetId, int32> WeaponUpgradeBonusPoints;

	/** Equipped part per Equipment.Slot tag. */
	UPROPERTY(SaveGame)
	TMap<FGameplayTag, FPrimaryAssetId> EquippedItems;

	/** Explicitly unequipped slots must not fall back to the character's starter loadout. */
	UPROPERTY(SaveGame)
	TSet<FGameplayTag> ExplicitlyEmptySlots;

	/** The first-launch sortie guide (home → operation map → tutorial launch) was followed to the end or skipped. Once per slot. */
	UPROPERTY(SaveGame)
	bool bOperationMapGuideShown = false;

	/** True if a development cheat (resource grant or invulnerability) has been used on this save slot. */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Progression")
	bool bCheatsUsed = false;

	UPROPERTY(SaveGame)
	float TotalPlayTime = 0.f;

	/** Version 1 data, read only for migration. Names and types must not change. */
	UPROPERTY(SaveGame)
	TMap<FName, int32> Materials;

	/** Version 1 data, read only for migration. Names and types must not change. */
	UPROPERTY(SaveGame)
	TMap<FName, int32> UpgradeLevels;
};
