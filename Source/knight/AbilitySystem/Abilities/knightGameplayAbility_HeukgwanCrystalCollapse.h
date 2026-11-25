#pragma once

#include "AbilitySystem/Abilities/knightGameplayAbility.h"
#include "Combat/knightCombatTypes.h"
#include "knightGameplayAbility_HeukgwanCrystalCollapse.generated.h"

class AknightMonsterCharacterBase;
class AknightMonsterCrystal;

UENUM(BlueprintType)
enum class EknightCrystalCollapseStage : uint8
{
	Inactive, Absorb, PillarWarning, Rise, BlinkWarning, BreathReady, Sweep,
	SpearWarning, Spear, Reflected, Stagger, BlastWarning, Blast, Collapse
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FknightCollapseStageChanged, EknightCrystalCollapseStage, Stage);

/** Heukgwan's final ultimate. Stage changes expose the same locations and directions used by combat. */
UCLASS()
class KNIGHT_API UknightGameplayAbility_HeukgwanCrystalCollapse : public UknightGameplayAbility
{
	GENERATED_BODY()
public:
	UknightGameplayAbility_HeukgwanCrystalCollapse(const FObjectInitializer& Initializer);
	UPROPERTY(BlueprintAssignable, Category="Knight|Crystal Collapse")
	FknightCollapseStageChanged OnStageChanged;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Crystal Collapse")
	EknightCrystalCollapseStage Stage = EknightCrystalCollapseStage::Inactive;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Crystal Collapse")
	TArray<FVector> PillarLocations;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Crystal Collapse")
	FVector BlinkDestination = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Crystal Collapse")
	bool bCenterBlink = false;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Crystal Collapse")
	int32 SweepNumber = 0;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Crystal Collapse")
	float BreathYaw = 0.f;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Crystal Collapse")
	FVector SpearPosition = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Crystal Collapse")
	int32 SpearNumber = 0;

protected:
	virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
		FGameplayAbilityActivationInfo Activation, const FGameplayEventData* Event) override;
	virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
		FGameplayAbilityActivationInfo Activation, bool bReplicateEnd, bool bCancelled) override;
private:
	void Step();
	void SetStage(EknightCrystalCollapseStage Next);
	bool PlanPillars();
	void RaisePillars();
	bool BlinkGroundAt(const FVector& Desired, FVector& Out) const;
	bool WarnBlink(bool bToCenter);
	void Blink();
	void Sweep(float Before);
	AknightMonsterCrystal* CoverFor(const APawn& Player) const;
	EknightHitOutcome Hit(APawn& Player, float Damage, bool bParry, const FVector& From) const;
	void PrepareSpear();
	FVector SpearPoint(float Alpha) const;
	void AdvanceSpear();
	void AfterSpear();
	void BeginBlast();
	void FinishPattern();
	bool GroundAt(const FVector& At, FVector& Ground) const;
	APawn* Target() const;
	FVector Chest() const;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse")
	TSoftClassPtr<AknightMonsterCrystal> PillarClass;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse")
	TSoftObjectPtr<UAnimMontage> AbsorbMontage;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse")
	TSoftObjectPtr<UAnimMontage> BlinkMontage;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse")
	TSoftObjectPtr<UAnimMontage> StaggerMontage;
	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> Playing;
	TWeakObjectPtr<AknightMonsterCharacterBase> Boss;
	TArray<TWeakObjectPtr<AknightMonsterCrystal>> Pillars;
	TArray<TWeakObjectPtr<AknightMonsterCrystal>> Absorbed;
	TSet<TWeakObjectPtr<AknightMonsterCrystal>> Blocked;
	TSet<TWeakObjectPtr<APawn>> Contacts;
	FVector Center = FVector::ZeroVector;
	FVector Layout = FVector::ZeroVector;
	FVector SpearStart = FVector::ZeroVector;
	FVector SpearBend = FVector::ZeroVector;
	FVector SpearEnd = FVector::ZeroVector;
	FVector ReturnStart = FVector::ZeroVector;
	float SpearTime = 0.f;
	float AimYaw = 0.f;
	float Age = 0.f;
	double LastTime = 0.;
	int32 BlinkRetries = 0;
	FTimerHandle Clock;
};
