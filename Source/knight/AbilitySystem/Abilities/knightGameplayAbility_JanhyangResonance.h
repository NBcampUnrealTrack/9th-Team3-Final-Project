#pragma once

#include "AbilitySystem/Abilities/knightGameplayAbility.h"
#include "Combat/knightCombatTypes.h"
#include "knightGameplayAbility_JanhyangResonance.generated.h"

class AknightMonsterCharacterBase;
class UAnimSequence;
class UknightMonsterHoverComponent;

UENUM(BlueprintType)
enum class EknightResonanceStage : uint8
{
	Inactive, Ascend, Wingbeat, Outward, WallWarning, Echo, GrandResonance, RoarRecovery, Fall
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FknightResonanceStageChanged, EknightResonanceStage, Stage);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FknightResonanceBeat, int32, Beat);

/** Monster-side final ultimate. The wall cue and expanding waves use the same origins as combat. */
UCLASS()
class KNIGHT_API UknightGameplayAbility_JanhyangResonance : public UknightGameplayAbility
{
	GENERATED_BODY()

public:
	UknightGameplayAbility_JanhyangResonance(const FObjectInitializer& Initializer);

	UPROPERTY(BlueprintAssignable, Category="Knight|Resonance")
	FknightResonanceStageChanged OnStageChanged;
	UPROPERTY(BlueprintAssignable, Category="Knight|Resonance")
	FknightResonanceBeat OnGrandBeat;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Resonance")
	EknightResonanceStage Stage = EknightResonanceStage::Inactive;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Resonance")
	int32 WaveNumber = 0;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Resonance")
	FVector WaveOrigin = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Resonance")
	float WaveRadius = 0.f;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Resonance")
	FVector WallPoint = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Resonance")
	bool bScreamReflected = false;

protected:
	virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event) override;
	virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

private:
	void Step();
	void SetStage(EknightResonanceStage NewStage);
	void PrepareWingbeat();
	void BeginWave(bool bEcho);
	void AdvanceWave(float Delta);
	void BeginGrandResonance();
	void BeginFall();
	void PlayMotion(UAnimSequence* Sequence, float Rate = 1.f);
	EknightHitOutcome HitPlayer(APawn& Player, bool bScream);

	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance")
	TSoftObjectPtr<UAnimSequence> WingMotion;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance")
	TSoftObjectPtr<UAnimMontage> RoarMotion;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance")
	TSoftObjectPtr<UAnimSequence> FallMotion;
	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> PlayingMontage;
	TWeakObjectPtr<AknightMonsterCharacterBase> Boss;
	TWeakObjectPtr<UknightMonsterHoverComponent> Hover;
	FTimerHandle Clock;
	FVector Start = FVector::ZeroVector;
	FVector Center = FVector::ZeroVector;
	FBox Arena{ForceInit};
	float WaveReach = 0.f;
	float StageTime = 0.f;
	float WingRate = 1.f;
	double LastTime = 0.;
	TSet<TWeakObjectPtr<APawn>> Contacts;
	TMap<TWeakObjectPtr<APawn>, float> PreviousOffsets;
};
