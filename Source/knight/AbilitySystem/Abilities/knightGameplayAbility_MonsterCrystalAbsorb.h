#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
#include "knightGameplayAbility_MonsterCrystalAbsorb.generated.h"

class AknightMonsterCrystal;
class UAnimMontage;
class UGameplayEffect;
class UNiagaraComponent;
class UNiagaraSystem;
class USoundBase;

/**
 * 흑관 전역 필살기 "결정 거두기"(#528). 분노 마무리 공격(MonsterDefinition::EnrageFinaleAttack)으로 쓴다.
 *
 * 1. 시작(몽타주 첫 섹션): TetherTime에 맵의 터지지 않은 결정을 모두 오염시키고 줄기로 잇는다. 오염된 결정은 플레이어 강공격으로 터뜨릴 수 있다.
 * 2. 충전(LoopSection 반복, ChargeTime): State.Monster.CrystalAbsorbing이 붙어 WeakPointPart(목 아래)가 드러나고,
 *    이어진 결정을 하나씩 거둬 간다. 드러난 약점에 WeakPointBreakDamage만큼 피해가 쌓이면 취소되고 탈진한다.
 *    결정 폭발에 휘말려 분노가 풀려도(BreakEnrage) 취소된다.
 * 3. 방출(EndSection): BlastDelay 뒤 맵 전역의 플레이어에게 최대 체력 x BlastMaxHealthRatio 피해. 가드·회피로 막을 수 없다.
 *    거두지 못한 결정(시작 때 이미 터져 있었거나 거두기 전에 터진 결정) 하나당 PowerLossPerBrokenCrystal씩 약해진다.
 *
 * 시각은 월드 시간이다(히트스톱 동안 몽타주가 조금 밀려도 단계 전환은 몽타주 섹션 점프로 맞춘다).
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_MonsterCrystalAbsorb : public UknightGameplayAbility_MonsterAttack
{
	GENERATED_BODY()

public:
	UknightGameplayAbility_MonsterCrystalAbsorb(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif

protected:
	/** 시작 → 충전(반복) → 방출 섹션으로 된 몽타주. 충전 섹션은 자기 자신으로 이어져야 한다. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Montage")
	TObjectPtr<UAnimMontage> Montage;

	/** 충전 섹션. 이 섹션이 시작되는 시각에 충전이 시작된다. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Montage")
	FName LoopSection = TEXT("Loop");

	/** 방출 섹션. 충전이 끝나면 이 섹션으로 넘어간다. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Montage")
	FName EndSection = TEXT("End");

	/** 발동부터 결정을 오염시키고 줄기로 잇기까지(포효 시점). */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Timing", meta=(ClampMin=0, Units="s"))
	float TetherTime = 1.5f;

	/** 충전(약점이 드러나 있는) 시간. 이어진 결정을 이 시간 동안 고르게 나눠 거둔다. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Timing", meta=(ClampMin=0.1, Units="s"))
	float ChargeTime = 9.f;

	/** 방출 섹션 시작부터 전역 피해까지. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Timing", meta=(ClampMin=0, Units="s"))
	float BlastDelay = 1.2f;

	/** 충전 동안 드러나는 약점. 부위 데이터에서 ExposedTags에 State.Monster.CrystalAbsorbing을 둔 부위. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Weak Point", meta=(Categories="Monster.Part"))
	FGameplayTag WeakPointPart;

	/** 드러난 약점에 이만큼 피해가 쌓이면(부위 배율 적용 후) 취소되고 탈진한다. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Weak Point", meta=(ClampMin=1))
	float WeakPointBreakDamage = 600.f;

	/** 충전 동안 약점 자리에 붙여 재생한다(혼돈 색 빛). */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Weak Point")
	TObjectPtr<UNiagaraSystem> WeakPointEffect;

	UPROPERTY(EditDefaultsOnly, Category="Absorb|Weak Point")
	FName WeakPointSocket = TEXT("neck_01");

	UPROPERTY(EditDefaultsOnly, Category="Absorb|Weak Point", meta=(ClampMin=0.01))
	float WeakPointEffectScale = 1.f;

	/** 충전이 시작될 때 한 번 띄우는 [AI] 안내. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Weak Point", meta=(MultiLine=true))
	FText WeakPointHint;

	UPROPERTY(EditDefaultsOnly, Category="Absorb|Weak Point")
	TObjectPtr<USoundBase> CancelSound;

	/** 방출 피해 = 대상 최대 체력 x 이 값 x 위력. 가득 찬 체력이면 버틴다. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Blast", meta=(ClampMin=0, ClampMax=1))
	float BlastMaxHealthRatio = 0.8f;

	/** 거두지 못한 결정 하나당 줄어드는 위력. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Blast", meta=(ClampMin=0, ClampMax=1))
	float PowerLossPerBrokenCrystal = 0.1f;

	UPROPERTY(EditDefaultsOnly, Category="Absorb|Blast", meta=(ClampMin=0, ClampMax=1))
	float MinPower = 0.2f;

	/** 방출 피해 효과. SetByCaller.Damage로 피해량을 받는다. 기본은 가드·방어력·회피를 보지 않는 knightGameplayEffect_TrueDamage. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Blast")
	TSubclassOf<UGameplayEffect> BlastDamageEffect;

	/** 맞은 플레이어를 넘어뜨린다(Event.KnockedDown). */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Blast")
	bool bBlastKnockdown = true;

	/** 이어진 결정마다 결정에 붙여 재생하는 줄기. TetherEndParameter(벡터)에 몬스터 쪽 끝 위치를 매 틱 넣는다. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation")
	TObjectPtr<UNiagaraSystem> TetherEffect;

	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation")
	FName TetherEndParameter = TEXT("BeamEnd");

	/** 줄기의 몬스터 쪽 끝. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation")
	FName TetherSocket = TEXT("neck_01");

	/** 결정을 거둘 때 결정 자리에서 재생한다. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation")
	TObjectPtr<UNiagaraSystem> AbsorbEffect;

	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation", meta=(ClampMin=0.01))
	float AbsorbEffectScale = 1.f;

	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation")
	TObjectPtr<USoundBase> AbsorbSound;

	/** 방출 순간 몬스터 발밑에서 재생한다. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation")
	TObjectPtr<UNiagaraSystem> BlastEffect;

	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation", meta=(ClampMin=0.01))
	float BlastEffectScale = 1.f;

	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation")
	TObjectPtr<USoundBase> BlastSound;

private:
	void Tether();
	void StartCharge();
	void AbsorbNext();
	void StartRelease();
	void Blast();
	void UpdateTethers();
	void ClearTether(int32 Index);
	/** 거두지 못한 결정 수(시작 때 이미 터져 있던 결정 + 이어졌지만 거두기 전에 터지거나 사라진 결정). */
	int32 CountBrokenCrystals() const;

	void HandlePartHit(FGameplayTag PartTag, float Damage, AActor* DamageInstigator);
	void CancelByWeakPoint();
	void HandleEnragedChanged(const FGameplayTag Tag, int32 NewCount);

	UFUNCTION()
	void HandleMontageEnded();

	float GetSectionStartTime(FName Section) const;

	TArray<TWeakObjectPtr<AknightMonsterCrystal>> Tethered;
	TArray<TWeakObjectPtr<UNiagaraComponent>> TetherComponents;
	TSet<TWeakObjectPtr<AknightMonsterCrystal>> Absorbed;
	/** 이어졌지만 거두기 전에 터진 결정. 터진 결정이 시전 중에 복구되어(분노가 아닐 때) 다시 거둬져도 잃은 것으로 센다. */
	TSet<TWeakObjectPtr<AknightMonsterCrystal>> Lost;
	/** 아직 거두지 않은 결정 중 터졌거나(예고 포함) 사라진 결정을 Lost에 넣는다. */
	void MarkLostCrystals();
	int32 BrokenAtStart = 0;
	float WeakPointDamage = 0.f;
	bool bCharging = false;
	bool bReleased = false;
	bool bBlasted = false;
	bool bWeakPointBroken = false;

	TWeakObjectPtr<UNiagaraComponent> WeakPointComponent;
	FDelegateHandle PartHitHandle;
	FDelegateHandle EnragedHandle;
	FTimerHandle TetherTimer;
	FTimerHandle ChargeTimer;
	FTimerHandle AbsorbTimer;
	FTimerHandle ReleaseTimer;
	FTimerHandle BlastTimer;
	FTimerHandle TetherTickTimer;
};
