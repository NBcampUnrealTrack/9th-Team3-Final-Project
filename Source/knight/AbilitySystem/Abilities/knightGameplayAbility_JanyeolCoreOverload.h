#pragma once

#include "AbilitySystem/Abilities/knightGameplayAbility.h"
#include "Monster/knightMonsterKnockback.h"
#include "knightGameplayAbility_JanyeolCoreOverload.generated.h"

class AknightMonsterCharacterBase;
class AknightMonsterGroundFire;
class UMaterialInterface;

UENUM(BlueprintType)
enum class EknightCoreOverloadStage : uint8
{
	Inactive, BodyDrop, Breath, RingWarning, Ring, CoreExposed, Push
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FknightCoreOverloadChanged, EknightCoreOverloadStage, Stage, int32, Round, int32, Ring);

/** Granted to Janyeol. The final-ultimate event starts it independently of ordinary attack selection. */
UCLASS()
class KNIGHT_API UknightGameplayAbility_JanyeolCoreOverload : public UknightGameplayAbility
{
	GENERATED_BODY()

public:
	static constexpr int32 RoundCount = 3;

	UknightGameplayAbility_JanyeolCoreOverload(const FObjectInitializer& Initializer);

	/** Player interaction checks the same window, distance and round before playing its stab. */
	UFUNCTION(BlueprintPure, Category="Knight|Core Overload")
	bool CanStabCore(APawn* Player, int32 ExpectedRound) const;
	static constexpr float CoreReach = 550.f;

	/** Called after stab 1/2, or on the execution interaction in round 3. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Knight|Core Overload")
	bool ConfirmCoreStab(APawn* Player, int32 ExpectedRound);

	UPROPERTY(BlueprintAssignable, Category="Knight|Core Overload")
	FknightCoreOverloadChanged OnStageChanged;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Core Overload")
	EknightCoreOverloadStage Stage = EknightCoreOverloadStage::Inactive;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Core Overload")
	int32 Round = 0;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Core Overload")
	int32 Ring = 0;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Core Overload")
	FVector Center = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Core Overload")
	float RingRadius = 0.f;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Core Overload")
	float GapYaw = 0.f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Knight|Core Overload")
	float GapHalfAngle = 26.f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Knight|Core Overload")
	float RingHalfWidth = 45.f;

protected:
	virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

private:
	friend class AknightRaidGameMode;
	bool ApplyCoreStab(APawn* Player, int32 ExpectedRound);

	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload")
	TSoftObjectPtr<UAnimMontage> BodyDropMontage;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload")
	TSoftObjectPtr<UAnimMontage> BreathMontage;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload")
	TSoftObjectPtr<UAnimMontage> PushMontage;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload")
	TSoftObjectPtr<UMaterialInterface> ScorchMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> PlayingMontage;

	void SetStage(EknightCoreOverloadStage NewStage);
	void StartRound();
	void Step();
	void SpreadFire(float Progress);
	void PrepareRing();
	void AdvanceRing(float Delta);
	void ClearFire();
	bool CanContinue() const;
	TWeakObjectPtr<AknightMonsterCharacterBase> Boss;
	TArray<TWeakObjectPtr<AknightMonsterGroundFire>> FireZones;
	TSet<TWeakObjectPtr<APawn>> RingContacts;
	TMap<TWeakObjectPtr<APawn>, float> PreviousDistances;
	FknightMonsterKnockback Push;
	FTimerHandle Clock;
	double LastTick = 0.;
	float StageTime = 0.f;
	float ApproachYaw = 0.f;
	int32 FireCount = 0;
	FVector JumpStart;
	bool bJumping = false;
};
