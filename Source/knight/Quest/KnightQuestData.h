#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/DeveloperSettings.h"
#include "Quest/KnightQuestTypes.h"
#include "Raid/knightRaidDefinition.h"
#include "KnightQuestData.generated.h"

class AknightMonsterCharacterBase;
class UGameInstance;
class UknightMonsterDefinition;
class UKnightCodexData;
class UknightSocketItemDefinition;

UENUM(BlueprintType)
enum class EKnightQuestObjective : uint8
{
	DefeatBoss,
	/** A non-repeatable encounter with its own completion and skip flow. */
	Tutorial
};

UENUM(BlueprintType)
enum class EKnightQuestBreakPart : uint8
{
	Head,
	Tail,
	Other
};

/** Editorial part label plus the existing raid reward row. The tag is filled once that boss has real part tags. */
USTRUCT(BlueprintType)
struct KNIGHT_API FKnightQuestPartBreakReward
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Reward")
	EKnightQuestBreakPart Part = EKnightQuestBreakPart::Head;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Reward")
	FknightRaidReward Reward;
};

/** A map-only region when no existing StageCatalog region represents the quest. This never enables travel. */
USTRUCT(BlueprintType)
struct KNIGHT_API FKnightQuestMapRegion
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Map")
	FName RegionId;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Map")
	FText DisplayName;

	/** Same longitude/latitude coordinates as FKnightStageDefinition::GlobeLocation. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Map")
	FVector2D GlobeLocation = FVector2D::ZeroVector;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Map", meta=(ClampMin=2, ClampMax=45, Units="deg"))
	float GlobeRegionRadius = 14.f;
};

/** Editorial placement only. QuestId, not StageId, identifies each normal/hard marker. */
USTRUCT(BlueprintType)
struct KNIGHT_API FKnightQuestMapPlacement
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Map")
	FName QuestId;

	/** Existing StageCatalog StageId or an AdditionalMapRegions RegionId; does not affect quest travel. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Map")
	FName RegionId;

	/** Longitude/latitude offset from the region centre. Moves with map pan and zoom. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Map")
	FVector2D MarkerOffset = FVector2D::ZeroVector;
};

/** Static quest configuration. Completion, payout and first-boss flags belong to a save slot, not this asset. */
UCLASS(BlueprintType, Const)
class KNIGHT_API UKnightQuestDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	/** 저장·검사 때 빈 참조와 서로 어긋난 값을 알린다 (#766). */
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif

	/** Stable key used by RecordQuestCompleted and prerequisite checks. Do not rename after release. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest")
	FName QuestId;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest")
	FText DisplayName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest", meta=(MultiLine=true))
	FText Description;

	/** FKnightStageDefinition::StageId, never a map path. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest|Target")
	FName StageId;

	/** Same stable key as FKnightCodexBossEntry::BossId. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest|Target")
	FName BossId;

	/** Must match the stage raid definition's TargetMonster before the quest may be selected. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest|Target")
	TObjectPtr<const UknightMonsterDefinition> BossDefinition;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest|Target")
	EKnightQuestDifficulty Difficulty = EKnightQuestDifficulty::Normal;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest|Target")
	EKnightQuestObjective Objective = EKnightQuestObjective::DefeatBoss;

	/** Legacy authoring field. Hard mode uses the same stage boss/class and scales only instance attributes. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest|Target")
	TSoftClassPtr<AknightMonsterCharacterBase> HardBossClass;

	/** Leave empty until the intended quest order is approved. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest|Unlock")
	TArray<FName> PrerequisiteQuestIds;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest|Unlock")
	bool bRepeatable = true;

	/** Disabled entries remain visible to data tools but cannot be launched. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest|Unlock")
	bool bContentEnabled = false;

	/** Exposes an unfinished monster map as exploration only; never creates a quest reward run. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest|Unlock")
	bool bMapExplorationOnly = false;

	/** Gold paid to the active slot on a successful quest clear. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest|Rewards", meta=(ClampMin=0))
	int32 MoneyReward = 0;

	/** Each FknightRaidReward line is an independent roll on a successful clear. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest|Rewards", meta=(TitleProperty="Item"))
	TArray<FknightRaidReward> ClearRewards;

	/** 어려움 클리어마다 서로 다른 소켓 2종 중 하나를 보유 여부와 관계없이 균등 추첨한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest|Rewards")
	TArray<TObjectPtr<const UknightSocketItemDefinition>> HardSocketRewardPool;

	/** No shared monster/ability asset is modified. Applied once when the encounter's boss initializes. */
	float GetBossStatMultiplier() const { return Difficulty == EKnightQuestDifficulty::Hard ? 1.5f : 1.f; }

	/**
	 * 보스 최대 그로기 배율. 어려움 1.3(조정 값), 보통 1.
	 * 체력 배율(1.5)과 따로 둔다. 플레이어 그로기 피해는 공격력·강화와 무관한 고정값이라 1.5면 다운이 너무 늦다.
	 */
	float GetBossPoiseMultiplier() const { return Difficulty == EKnightQuestDifficulty::Hard ? 1.3f : 1.f; }

	/** Each reward needs a real RequiredBrokenPart before the quest can be enabled. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest|Rewards", meta=(TitleProperty="Part"))
	TArray<FKnightQuestPartBreakReward> PartBreakRewards;

	/** Proposed shared socket expansion on the first clear of BossId, across both difficulties. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest|Rewards", meta=(ClampMin=0))
	int32 FirstBossSocketSlots = 1;

	/** Checks local data only; no reward roll or player progress is changed. */
	bool HasValidConfiguration(FText& OutReason) const;
};

/** Ordered list for the phase-four quest menu. Duplicate or empty QuestIds are excluded from lookup. */
UCLASS(BlueprintType, Const)
class KNIGHT_API UKnightQuestCatalog : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** BossId and monster reference must agree with the existing codex row. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest")
	TSoftObjectPtr<UKnightCodexData> CodexData;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest", meta=(TitleProperty="QuestId"))
	TArray<TObjectPtr<UKnightQuestDefinition>> Quests;

	/** Display-only regions absent from StageCatalog. Never used as a raid stage. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest|Map", meta=(TitleProperty="RegionId"))
	TArray<FKnightQuestMapRegion> AdditionalMapRegions;

	/** Quest markers on existing or additional map regions; independent of QuestDefinition::StageId. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest|Map", meta=(TitleProperty="QuestId"))
	TArray<FKnightQuestMapPlacement> MapPlacements;

	UFUNCTION(BlueprintCallable, Category="Knight|Quest")
	void GetQuestDefinitions(TArray<UKnightQuestDefinition*>& OutQuests) const;

	/** Returns null for an empty, missing or duplicated ID. */
	UFUNCTION(BlueprintCallable, Category="Knight|Quest")
	UKnightQuestDefinition* FindQuest(FName QuestId) const;

	/** Per-profile presentation gate, shared with authoritative launch validation. Never edits this catalog. */
	UFUNCTION(BlueprintPure, Category="Knight|Quest")
	bool IsQuestVisibleForProfile(FName QuestId, UGameInstance* GameInstance) const;

	/** Data, stage, boss, save-slot and prerequisite gate for phase-four selection. Does not start a raid. */
	UFUNCTION(BlueprintCallable, Category="Knight|Quest")
	bool CanSelectQuest(FName QuestId, UGameInstance* GameInstance, FText& OutReason) const;

	/** Fail closed on duplicate pools instead of silently drawing from a shared/global pool. */
	bool HasValidHardSocketPools(FText& OutReason) const;
};

UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Knight Quests"))
class KNIGHT_API UKnightQuestSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(Config, EditAnywhere, Category="Quest")
	TSoftObjectPtr<UKnightQuestCatalog> Catalog;

	static const UKnightQuestCatalog* LoadCatalog();
};
