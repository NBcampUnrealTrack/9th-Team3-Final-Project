#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Item/knightItemDefinitions.h"
#include "Progression/KnightTutorialProgress.h"
#include "Raid/knightRaidTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "UObject/PrimaryAssetId.h"
#include "knightProgressionSubsystem.generated.h"

class UknightItemDefinition;
class UknightPartItemDefinition;
class UknightSaveGame;
class UknightCraftRecipeDefinition;
class UknightWeaponItemDefinition;
class UknightMaterialItemDefinition;
class UknightSocketItemDefinition;
enum class EKnightSocketEffect : uint8;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FknightProgressionChanged);

/** Receipt for one fully validated material sale. It is display data, not another inventory. */
USTRUCT(BlueprintType)
struct KNIGHT_API FKnightMaterialSaleReceipt
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Sale") FPrimaryAssetId ItemId;
	UPROPERTY(BlueprintReadOnly, Category="Sale") int32 Count = 0;
	UPROPERTY(BlueprintReadOnly, Category="Sale") int32 UnitPrice = 0;
	UPROPERTY(BlueprintReadOnly, Category="Sale") int64 TotalMoney = 0;
};

UENUM(BlueprintType)
enum class EKnightWeaponUpgradeAvailability : uint8
{
	Ready, NoSlot, NotOwned, InvalidSettings, MaxLevel, InsufficientMoney, MissingMaterial, SaveBlocked
};

USTRUCT(BlueprintType)
struct KNIGHT_API FKnightWeaponUpgradeQuote
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="Upgrade") EKnightWeaponUpgradeAvailability Availability = EKnightWeaponUpgradeAvailability::InvalidSettings;
	UPROPERTY(BlueprintReadOnly, Category="Upgrade") FPrimaryAssetId WeaponId;
	UPROPERTY(BlueprintReadOnly, Category="Upgrade") int32 CurrentLevel = 0;
	UPROPERTY(BlueprintReadOnly, Category="Upgrade") int32 TargetLevel = 0;
	UPROPERTY(BlueprintReadOnly, Category="Upgrade") int64 MoneyCost = 0;
	UPROPERTY(BlueprintReadOnly, Category="Upgrade") float BaseSuccessChance = 0.f;
	/** Chance used by the next roll, after saved failure compensation. */
	UPROPERTY(BlueprintReadOnly, Category="Upgrade") double EffectiveSuccessChance = 0.0;
	UPROPERTY(BlueprintReadOnly, Category="Upgrade") float CurrentWeaponAttack = 0.f;
	UPROPERTY(BlueprintReadOnly, Category="Upgrade") float NextWeaponAttack = 0.f;
	/** Weapon-only attack gained on success; derived from the same upgrade steps as NextWeaponAttack. */
	UPROPERTY(BlueprintReadOnly, Category="Upgrade") float NextWeaponAttackIncrease = 0.f;
	UPROPERTY(BlueprintReadOnly, Category="Upgrade") TObjectPtr<const UknightMaterialItemDefinition> GateMaterial;
	UPROPERTY(BlueprintReadOnly, Category="Upgrade") int32 GateMaterialNeeded = 0;
	UPROPERTY(BlueprintReadOnly, Category="Upgrade") int32 GateMaterialOwned = 0;
};

UENUM(BlueprintType)
enum class EKnightWeaponUpgradeOutcome : uint8 { Rejected, Success, ChanceFailed };

USTRUCT(BlueprintType)
struct KNIGHT_API FKnightWeaponUpgradeReceipt
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="Upgrade") EKnightWeaponUpgradeOutcome Outcome = EKnightWeaponUpgradeOutcome::Rejected;
	UPROPERTY(BlueprintReadOnly, Category="Upgrade") FPrimaryAssetId WeaponId;
	UPROPERTY(BlueprintReadOnly, Category="Upgrade") int32 PreviousLevel = 0;
	UPROPERTY(BlueprintReadOnly, Category="Upgrade") int32 NewLevel = 0;
	UPROPERTY(BlueprintReadOnly, Category="Upgrade") int64 MoneySpent = 0;
	UPROPERTY(BlueprintReadOnly, Category="Upgrade") int32 MaterialConsumed = 0;
};

/** One of the five visible equipment slots. Part is null when this slot is empty. */
USTRUCT(BlueprintType)
struct KNIGHT_API FKnightMainEquipmentSlot
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="Equipment") FGameplayTag SlotTag;
	UPROPERTY(BlueprintReadOnly, Category="Equipment") TObjectPtr<const UknightPartItemDefinition> Part;
};

/** One unlocked saved socket slot. A valid ItemId with null Item is unresolved, not an empty slot. */
USTRUCT(BlueprintType)
struct KNIGHT_API FKnightSocketAssignment
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="Socket") int32 SlotIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, Category="Socket") FPrimaryAssetId ItemId;
	UPROPERTY(BlueprintReadOnly, Category="Socket") TObjectPtr<const UknightSocketItemDefinition> Item;
};

/**
 * Gameplay-facing progress API over UknightSaveSubsystem: stage clears, the item box, upgrades and the
 * equipment loadout. Raid results (clear records and rewards) are applied automatically from
 * UknightRaidSubsystem. Every change requests a save.
 */
UCLASS()
class KNIGHT_API UknightProgressionSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// Stages
	UFUNCTION(BlueprintPure, Category="Knight|Progression")
	bool IsStageCleared(FName StageId) const;

	UFUNCTION(BlueprintPure, Category="Knight|Progression")
	bool IsStageUnlocked(FName StageId) const;

	UFUNCTION(BlueprintCallable, Category="Knight|Progression")
	bool UnlockStage(FName StageId);

	/** Call only after the quest system has confirmed completion. False for empty IDs, no selected save, or duplicates. */
	UFUNCTION(BlueprintCallable, Category="Knight|Progression|Quest")
	bool RecordQuestCompleted(FName QuestId);

	UFUNCTION(BlueprintPure, Category="Knight|Progression|Quest")
	bool IsQuestCompleted(FName QuestId) const;

	/** Read-only snapshot of the active slot; Incomplete when no readable slot is selected. */
	UFUNCTION(BlueprintPure, Category="Knight|Progression|Tutorial")
	EKnightTutorialProgress GetTutorialProgress() const;

	/** True only for explicit Completed/Skipped data. Does not grant access or migrate legacy slots. */
	UFUNCTION(BlueprintPure, Category="Knight|Progression|Tutorial")
	bool HasPassedTutorial() const;

	/** Pre-v10 slot has no tutorial history; later access policy must handle this separately. */
	UFUNCTION(BlueprintPure, Category="Knight|Progression|Tutorial")
	bool NeedsTutorialProgressMigration() const;

	/** Only a new, readable slot with explicit incomplete tutorial data requires the tutorial. */
	UFUNCTION(BlueprintPure, Category="Knight|Progression|Tutorial")
	bool RequiresTutorial() const;

	/** First-launch sortie guide, once per save slot. */
	bool HasShownOperationMapGuide() const;
	/** Sets the slot flag and saves. Call when the guide is finished (tutorial launch) or skipped. */
	void MarkOperationMapGuideShown();

	/** Tutorial-only access policy. Legacy profiles retain their existing access; never mutates a save. */
	UFUNCTION(BlueprintPure, Category="Knight|Tutorial")
	bool IsMaintenanceUnlocked() const;

	/** Tutorial access plus the saved first normal Janyeol clear; legacy profiles retain access. */
	UFUNCTION(BlueprintPure, Category="Knight|Progression|Socket")
	bool IsSocketUnlocked() const;

	UFUNCTION(BlueprintPure, Category="Knight|Progression|Rewards")
	int64 GetMoney() const;

	/** Credit positive currency, with overflow protection. */
	UFUNCTION(BlueprintCallable, Category="Knight|Progression|Rewards")
	bool AddMoney(int64 Amount);

	/** One validated save/notification: money, materials, and one of every socket. Never equips anything. */
	bool GrantCheatResources(int32& OutMaterialKinds, int32* OutSocketKinds = nullptr);

	/** True if this profile has ever used a development cheat command. */
	UFUNCTION(BlueprintPure, Category="Knight|Progression")
	bool AreCheatsUsed() const;

	/** False when the active profile is unready, marked with bCheatsUsed, or currently using session invulnerability. */
	UFUNCTION(BlueprintPure, Category="Knight|Progression")
	bool IsEligibleForAchievements() const;

	/** Spend only when the full amount is available. */
	UFUNCTION(BlueprintCallable, Category="Knight|Progression|Rewards")
	bool SpendMoney(int64 Amount);

	UFUNCTION(BlueprintPure, Category="Knight|Progression|Rewards")
	int32 GetUnlockedSharedSocketSlots() const;

	/** Null for an empty or locked slot. Uses saved item IDs; never grants or consumes inventory. */
	UFUNCTION(BlueprintCallable, Category="Knight|Progression|Socket")
	const UknightSocketItemDefinition* GetEquippedSocketItem(int32 SlotIndex) const;

	UFUNCTION(BlueprintPure, Category="Knight|Progression|Socket")
	int32 GetAvailableSocketItemCount(const UknightSocketItemDefinition* Item) const;

	/** Replaces one slot atomically after checking unlock, ownership, duplicates and save readiness. */
	UFUNCTION(BlueprintCallable, Category="Knight|Progression|Socket")
	bool EquipSocketItem(int32 SlotIndex, const UknightSocketItemDefinition* Item);

	UFUNCTION(BlueprintCallable, Category="Knight|Progression|Socket")
	bool UnequipSocketItem(int32 SlotIndex);

	/** Values are always recomputed from the equipped IDs; no accumulated modifier state is saved. */
	UFUNCTION(BlueprintPure, Category="Knight|Progression|Socket")
	float GetSocketEffectTotal(EKnightSocketEffect Effect) const;

	/** 이 효과를 가진 소켓을 몇 칸에 끼웠는지. 충전 보조(퍼펙트 가드 필요 횟수 -1)처럼 값 대신 개수로 쓰는 효과용. */
	UFUNCTION(BlueprintPure, Category="Knight|Progression|Socket")
	int32 GetSocketEffectCount(EKnightSocketEffect Effect) const;

	UFUNCTION(BlueprintPure, Category="Knight|Progression|Socket")
	int32 GetRepairKitCapacityBonus() const;

	UFUNCTION(BlueprintPure, Category="Knight|Progression|Socket")
	float GetAttackStaminaCostMultiplier() const;

	UFUNCTION(BlueprintPure, Category="Knight|Progression|Socket")
	float GetSocketGaugeChargeMultiplier() const;

	UFUNCTION(BlueprintPure, Category="Knight|Progression|Rewards")
	bool HasFirstDefeatedBoss(FName BossId) const;

	/** Best normal-difficulty time for the stage, or zero if none is recorded. */
	UFUNCTION(BlueprintPure, Category="Knight|Progression")
	float GetBestClearTime(FName StageId) const;

	/** Best time for the stage and the requested difficulty, or zero if none is recorded. */
	UFUNCTION(BlueprintPure, Category="Knight|Progression")
	float GetBestClearTimeForDifficulty(FName StageId, EKnightQuestDifficulty Difficulty) const;

	// Item box
	UFUNCTION(BlueprintPure, Category="Knight|Progression")
	int32 GetItemCount(const UknightItemDefinition* Item) const;

	UFUNCTION(BlueprintCallable, Category="Knight|Progression")
	void AddItem(const UknightItemDefinition* Item, int32 Count);

	/** Removes Count if available. Returns false and changes nothing otherwise. */
	UFUNCTION(BlueprintCallable, Category="Knight|Progression")
	bool ConsumeItem(const UknightItemDefinition* Item, int32 Count);

	/** Quotes a sale from the selected slot and the current item definition; never changes the save. */
	UFUNCTION(BlueprintCallable, Category="Knight|Progression|Sale")
	bool GetMaterialSaleQuote(FPrimaryAssetId ItemId, int32 Count, FKnightMaterialSaleReceipt& OutReceipt) const;

	/** Decrements one material and credits money in one save snapshot. Refuses overlapping requests. */
	UFUNCTION(BlueprintCallable, Category="Knight|Progression|Sale")
	bool SellMaterial(FPrimaryAssetId ItemId, int32 Count, FKnightMaterialSaleReceipt& OutReceipt);

	/** Every owned item with its definition loaded. Items whose asset no longer exists are skipped. */
	UFUNCTION(BlueprintCallable, Category="Knight|Progression")
	void GetOwnedItems(TArray<FknightItemStack>& OutItems) const;

	/** Active profile only. False means no profile or at least one owned definition could not be resolved. */
	UFUNCTION(BlueprintCallable, Category="Knight|Progression|Queries")
	bool GetOwnedMaterials(TArray<FknightItemStack>& OutMaterials) const;

	/** Asset-ID ownership; selecting an entry does not equip it. */
	UFUNCTION(BlueprintCallable, Category="Knight|Progression|Queries")
	bool GetOwnedWeapons(TArray<FknightItemStack>& OutWeapons) const;

	/** Active profile's owned armor for one main slot. False also reports unresolved owned definitions. */
	UFUNCTION(BlueprintCallable, Category="Knight|Progression|Queries")
	bool GetOwnedArmorForSlot(UPARAM(meta=(Categories="Equipment.Slot")) FGameplayTag SlotTag,
		TArray<FknightItemStack>& OutArmor) const;

	UFUNCTION(BlueprintCallable, Category="Knight|Progression|Queries")
	bool GetOwnedSockets(TArray<FknightItemStack>& OutSockets) const;

	/** Returns all unlocked saved assignments without imposing a three-slot UI limit. */
	UFUNCTION(BlueprintCallable, Category="Knight|Progression|Queries")
	bool GetSocketAssignments(TArray<FKnightSocketAssignment>& OutAssignments) const;

	/** Weapon, Head, Torso (the Body UI slot), Arms, Legs, including empty slots. */
	UFUNCTION(BlueprintCallable, Category="Knight|Progression|Queries")
	bool GetMainEquipmentSlots(TArray<FKnightMainEquipmentSlot>& OutSlots) const;

	// Upgrades
	UFUNCTION(BlueprintPure, Category="Knight|Progression")
	int32 GetUpgradeLevel(const UknightItemDefinition* Item) const;

	/** True if the part is owned, below its max level, and every material for the next step is in the box. */
	UFUNCTION(BlueprintPure, Category="Knight|Progression")
	bool CanUpgradePart(const UknightPartItemDefinition* Part) const;

	/** Spends the next step's materials and raises the level. Returns false and changes nothing if it cannot. */
	UFUNCTION(BlueprintCallable, Category="Knight|Progression")
	bool UpgradePart(const UknightPartItemDefinition* Part);

	/** Read-only next-step quote, including the chance actually used by the next roll. */
	UFUNCTION(BlueprintCallable, Category="Knight|Progression|Weapon Upgrade")
	void GetWeaponUpgradeQuote(const UknightWeaponItemDefinition* Weapon, FKnightWeaponUpgradeQuote& OutQuote) const;

	/** One roll and one save snapshot; rejected requests consume neither money nor RNG. */
	UFUNCTION(BlueprintCallable, Category="Knight|Progression|Weapon Upgrade")
	EKnightWeaponUpgradeOutcome TryUpgradeWeapon(const UknightWeaponItemDefinition* Weapon, FKnightWeaponUpgradeReceipt& OutReceipt);

	/** Internal progression state, never shown as an effective chance in the maintenance UI. */
	int32 GetWeaponUpgradeFailures(const UknightWeaponItemDefinition* Weapon) const;

#if WITH_EDITOR
	void SetDebugNextWeaponUpgradeOutcome(int32 Outcome) { DebugNextWeaponUpgradeOutcome = FMath::Clamp(Outcome, -1, 1); }
#endif

	/** Validates ownership, ingredients and stage unlocks without changing the save. */
	UFUNCTION(BlueprintPure, Category="Knight|Progression")
	bool CanCraftPart(const UknightCraftRecipeDefinition* Recipe) const;

	/** Read-only progression gate, independent of ownership and available materials. */
	UFUNCTION(BlueprintPure, Category="Knight|Crafting")
	bool IsCraftRecipeUnlocked(const UknightCraftRecipeDefinition* Recipe) const;

	/** Atomic single-save transaction. Never equips the result. */
	UFUNCTION(BlueprintCallable, Category="Knight|Progression")
	bool CraftPart(const UknightCraftRecipeDefinition* Recipe);

	// Loadout
	/** Equipped part for a slot, or null. Loads the definition if needed. */
	const UknightPartItemDefinition* GetEquippedPart(FGameplayTag SlotTag) const;

	bool IsSlotExplicitlyEmpty(FGameplayTag SlotTag) const;

	/** Current combat behavior: each charge socket removes one required perfect guard, minimum one. */
	UFUNCTION(BlueprintPure, Category="Knight|Progression|Socket")
	int32 GetSocketGaugeGuardsPerKit(int32 BaseGuardsPerKit) const;

	/** Equips an owned part into its slot. Returns false if it is not owned. */
	UFUNCTION(BlueprintCallable, Category="Knight|Progression")
	bool SetEquippedPart(const UknightPartItemDefinition* Part);

	UFUNCTION(BlueprintCallable, Category="Knight|Progression")
	void ClearEquippedSlot(UPARAM(meta=(Categories="Equipment.Slot")) FGameplayTag SlotTag);

	UPROPERTY(BlueprintAssignable, Category="Knight|Progression")
	FknightProgressionChanged OnProgressionChanged;

private:
	UFUNCTION()
	void HandleRaidResult(const FknightRaidResult& Result);

	UknightSaveGame* GetSave() const;
	void CommitChange();
#if WITH_EDITOR
	int32 DebugNextWeaponUpgradeOutcome = -1;
#endif
};
