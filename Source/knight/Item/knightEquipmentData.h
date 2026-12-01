#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Engine/DataAsset.h"
#include "Item/knightItemDefinitions.h"
#include "knightEquipmentData.generated.h"

/** Stat tier applied once when the equipped count reaches its threshold. */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightSetTier
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Set", meta=(ClampMin=2, ClampMax=5))
	int32 RequiredCount = 2;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Set", meta=(MultiLine=true))
	FText Description;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Set")
	TArray<FknightPartStatModifier> StatModifiers;
};

UCLASS(BlueprintType, Const)
class KNIGHT_API UknightEquipmentSetDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Set", meta=(Categories="Equipment.Set"))
	FGameplayTag SetTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Set")
	FText DisplayName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Set")
	FknightSetTier TwoPiece;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Set")
	FknightSetTier FourPiece;

	UknightEquipmentSetDefinition() { FourPiece.RequiredCount = 4; }
};

UCLASS(BlueprintType, Const)
class KNIGHT_API UknightCraftRecipeDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()
public:
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Craft")
	TObjectPtr<const UknightPartItemDefinition> Result;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Craft")
	TArray<FknightItemCost> Costs;

	/** Existing stage clear record gates the recipe. None means available immediately. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Craft")
	FName RequiredClearedStageId;

	/** Normal boss quest completion in the active profile. None leaves non-boss recipes unchanged. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Craft")
	FName RequiredCompletedQuestId;
};

/** Registry for the maintenance menu. Owned equipment still comes from the active save. */
UCLASS(BlueprintType, Const)
class KNIGHT_API UknightMaintenanceCatalog : public UPrimaryDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Maintenance")
	TArray<TObjectPtr<const UknightCraftRecipeDefinition>> Recipes;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Maintenance")
	TArray<TObjectPtr<const UknightEquipmentSetDefinition>> Sets;

	/** Character class supplies the same starter loadout used by combat. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Maintenance")
	TSoftClassPtr<class ACharacter> PlayerCharacterClass;

	/**
	 * 기본 장착 에셋. 나이트 Parts 컴포넌트의 Default Loadout Asset과 같은 에셋을 넣는다.
	 * 넣으면 ReadLoadout이 PlayerCharacterClass를 읽지 않는다. PlayerCharacterClass를 읽으면 BP_Knight와 딸린 에셋
	 * 1,000여 개를 그 자리에서 로드해서 정비소 첫 진입이 4~5초 멈췄다. 비어 있으면 예전처럼 PlayerCharacterClass를 쓴다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Maintenance")
	TObjectPtr<const UknightLoadoutDefinition> DefaultLoadout;

	/**
	 * 파츠 없이도 붙는 기본 몸체 효과. 정비소 능력치에 더한다(예: GE_Knight_BaseStats의 기본 방어력).
	 * 나이트 기본 어빌리티 세트(DA_Knight_AbilitySet)의 Granted Gameplay Effects와 같은 GE를 넣는다.
	 * 어빌리티 세트를 직접 읽지 않는 이유: 세트가 GA와 몽타주를 끌고 와서 위 DefaultLoadout 설명처럼 정비소 첫 진입이 멈춘다.
	 * 지속(Infinite) 효과의 고정 수치만 더한다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Maintenance")
	TArray<TSubclassOf<class UGameplayEffect>> BaseStatEffects;
};

UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Knight Equipment"))
class KNIGHT_API UknightEquipmentSettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	UPROPERTY(Config, EditAnywhere, Category="Maintenance")
	TSoftObjectPtr<UknightMaintenanceCatalog> Catalog;

	static const UknightMaintenanceCatalog* LoadCatalog();
};
