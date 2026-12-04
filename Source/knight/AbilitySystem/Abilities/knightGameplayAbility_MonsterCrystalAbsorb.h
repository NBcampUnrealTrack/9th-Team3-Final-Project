#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
#include "Monster/knightMonsterChargeGather.h"
#include "knightGameplayAbility_MonsterCrystalAbsorb.generated.h"

class AknightMonsterCrystal;
class UAnimMontage;
class UCameraShakeBase;
class UDecalComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UGameplayEffect;
class UNiagaraComponent;
class UNiagaraSystem;
class USoundBase;

/**
 * 흑관 전역 필살기 "결정 거두기". 분노 중 오염된 결정이 쌓이면 AI가 고르며, 강제 피날레에서도 쓸 수 있다.
 *
 * 1. 시작(몽타주 첫 섹션): TetherTime에 맵의 터지지 않은 결정을 모두 오염시키고 줄기로 잇는다. 오염된 결정은 플레이어 강공격으로 터뜨릴 수 있다.
 * 2. 충전(LoopSection 반복, ChargeTime): State.Monster.CrystalAbsorbing이 붙어 WeakPointPart(목 아래)가 드러나고,
 *    이어진 결정을 한 번에 하나씩 거둔다. 남은 충전 시간을 남은 결정 수로 나눈 칸 동안 차례인 결정의 균열이 점점 밝아지고(Drain)
 *    발밑 고리가 차오르며, 칸이 끝나면 거둔다. 차례인 결정을 부수면 고리가 깨지고 다음 결정으로 넘어간다(남은 시간은 다시 나눈다).
 *    드러난 약점을 때려 파훼 게이지(WeakPointBreakGauge)를 채우면 취소되고 탈진한다.
 *    결정 폭발에 휘말려 분노가 풀려도(BreakEnrage) 취소된다.
 * 3. 방출(EndSection): BlastDelay 뒤 맵 전역의 플레이어에게 최대 체력 x BlastMaxHealthRatio 피해. 가드·회피로 막을 수 없다.
 *    거두지 못한 결정(시작 때 이미 터져 있었거나 거두기 전에 터진 결정) 하나당 PowerLossPerBrokenCrystal씩 약해진다.
 *
 * 시작할 때 플레이어 쪽으로 돌아(bStartTurnToTarget) 목 아래 약점이 플레이어를 보게 한다.
 * 보이는 것: 차례인 결정의 균열 발광과 발밑 고리, 균열에서 피어올라 약점으로 감겨 드는 아지랑이(bChargeGather),
 * 거둘 때마다 몸에서 울리는 충격과 커지는 약점 빛,
 * 약점이 깨질 때 약점 자리의 파열·화면 충격, 방출 순간 화면 충격·카메라 흔들림.
 *
 * 시각은 월드 시간이다(히트스톱 동안 몽타주가 조금 밀려도 단계 전환은 몽타주 섹션 점프로 맞춘다).
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_MonsterCrystalAbsorb : public UknightGameplayAbility_MonsterAttack
{
	GENERATED_BODY()

public:
	UknightGameplayAbility_MonsterCrystalAbsorb(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/** 발동부터 방출 직전까지 결정 폭발로 시전을 끊을 수 있다. */
	bool IsVulnerableToCrystalExplosion() const { return IsActive() && !bBlasted; }

	virtual float GetSelectionWeight(const FknightMonsterAttackContext& Context) const override;
	virtual float GetCooldownRemaining(double WorldTime) const override;
	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif

protected:
	/** 평시 AI가 고르기 위해 필드에 서 있어야 하는 오염 결정의 최소 개수. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Selection", meta=(ClampMin=1))
	int32 MinContaminatedCrystals = 3;

	/** 전투당 평시 발동 상한. 0이면 무제한이며 강제 피날레는 이 횟수에 포함하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Selection", meta=(ClampMin=0))
	int32 MaxAbsorbCount = 2;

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

	/**
	 * 파훼 게이지. 드러난 약점을 때릴 때마다 그 타격의 기본 그로기 값(SetByCaller.PoiseDamage: 약공격 1타 12 ~ 강공격 4타 38)이
	 * 쌓이고, 이 값에 닿으면 취소되고 탈진한다. 피해량과 따로 세서 약한 공격을 많이 넣는 것보다 무거운 공격이 유리하다.
	 * 약점 피해(체력·부위 피해)는 이와 별개로 그대로 들어간다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Weak Point", meta=(ClampMin=1))
	float WeakPointBreakGauge = 150.f;

	/** 충전 동안 약점 자리에 붙여 재생한다(혼돈 색 빛). */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Weak Point")
	TObjectPtr<UNiagaraSystem> WeakPointEffect;

	UPROPERTY(EditDefaultsOnly, Category="Absorb|Weak Point")
	FName WeakPointSocket = TEXT("neck_01");

	UPROPERTY(EditDefaultsOnly, Category="Absorb|Weak Point", meta=(ClampMin=0.01))
	float WeakPointEffectScale = 1.f;

	/** 결정을 거둘수록 약점 빛이 커진다. 이어진 결정을 다 거두면 WeakPointEffectScale x (1 + 이 값). */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Weak Point", meta=(ClampMin=0))
	float WeakPointGrowth = 0.f;

	/** 약점이 깨져 시전이 끊길 때 약점 자리에서 재생한다. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Weak Point")
	TObjectPtr<UNiagaraSystem> CancelEffect;

	UPROPERTY(EditDefaultsOnly, Category="Absorb|Weak Point", meta=(ClampMin=0.01))
	float CancelEffectScale = 1.f;

	/** 약점이 깨질 때 약점 자리에서 퍼지는 화면 충격 세기(1 = 큰 착지 정도). 0이면 끈다. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Weak Point", meta=(ClampMin=0))
	float CancelScreenShockwave = 0.f;

	UPROPERTY(EditDefaultsOnly, Category="Absorb|Weak Point")
	TSubclassOf<UCameraShakeBase> CancelCameraShake;

	/** 충전이 시작될 때 한 번 띄우는 [AI] 안내. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Weak Point", meta=(MultiLine=true))
	FText WeakPointHint;

	UPROPERTY(EditDefaultsOnly, Category="Absorb|Weak Point")
	TSoftObjectPtr<USoundBase> WeakPointHintVoice;

	UPROPERTY(EditDefaultsOnly, Category="Absorb|Weak Point")
	TObjectPtr<USoundBase> CancelSound;

	/** 방출 피해 = 대상 최대 체력 x 이 값 x 위력. 가득 찬 체력이면 버틴다. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Blast", meta=(ClampMin=0, ClampMax=1))
	float BlastMaxHealthRatio = 0.8f;

	/** 양수면 방출 성공 시 바위를 정리하고, 분노 중에도 이 시간 뒤 배치 바위를 복구한다. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Blast", meta=(ClampMin=0, Units="s"))
	float EnragedCrystalRestoreDelay = 0.f;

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

	/** 이어졌지만 차례가 아닌 결정의 균열 밝기(결정 Drain, 0~1). 차례인 결정은 칸 동안 이 값에서 1까지 오른다. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation", meta=(ClampMin=0, ClampMax=1))
	float BackgroundDrain = 0.15f;

	/**
	 * 차례인 결정 발밑에 까는 고리 데칼. 재질 스칼라 Progress(칸 진행 0 → 1, 고리가 그만큼 차오른다)와 Break(부서짐 0 → 1)를 받는다.
	 * 비우면 고리를 그리지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation")
	TObjectPtr<UMaterialInterface> RingDecalMaterial;

	/** 고리 반지름 = 결정 엄폐 반경 x 이 값. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation", meta=(ClampMin=0.1))
	float RingRadiusScale = 1.5f;

	/** 차례인 결정이 부서졌을 때 고리가 깨져 사라지는 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation", meta=(ClampMin=0.05, Units="s"))
	float RingBreakTime = 0.4f;

	/** 결정을 하나 거둘 때마다 몸(ChargeGatherSocket)에서 퍼지는 화면 충격 세기. 0이면 끈다. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation", meta=(ClampMin=0))
	float AbsorbScreenShockwave = 0.f;

	/**
	 * 켜면 줄로 이어진 결정마다 흙먼지·잔돌·기운이 줄지어 몸으로 끌려오고, 가슴에 코어가 차오른다(AknightMonsterChargeGather).
	 * 바위는 아직 거두지 않은 결정만 쓴다. 진행률은 충전 경과(0 → 1)이고 방출 순간 남은 것이 빨려 든다.
	 * 궁극기와 구분되게 바닥·천장·벽·안개 비율과 빛 흡수는 0으로 두는 것을 권한다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation")
	bool bChargeGather = false;

	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation", meta=(EditCondition="bChargeGather"))
	FName ChargeGatherSocket = TEXT("chest");

	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation", meta=(EditCondition="bChargeGather"))
	FknightChargeGatherSettings ChargeGatherSettings;

	/** 방출 순간 몬스터 발밑에서 재생한다. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation")
	TObjectPtr<UNiagaraSystem> BlastEffect;

	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation", meta=(ClampMin=0.01))
	float BlastEffectScale = 1.f;

	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation")
	TObjectPtr<USoundBase> BlastSound;

	/** 방출 순간 몸에서 퍼지는 화면 충격 세기. 0이면 끈다. */
	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation", meta=(ClampMin=0))
	float BlastScreenShockwave = 0.f;

	UPROPERTY(EditDefaultsOnly, Category="Absorb|Presentation")
	TSubclassOf<UCameraShakeBase> BlastCameraShake;

private:
	bool CanStartNormalAbsorb(const UAbilitySystemComponent& ASC) const;
	int32 NormalActivationCount = 0;
	double LastNormalActivationTime = -1.e9;

	void SpawnChargeGather();
	void ReleaseChargeGather();
	/** 아직 거두지 않은 결정을 흐름 출처로 넘기고, 거둔 비율로 약점 빛 크기를 바꾼다. */
	void RefreshAbsorbFeedback();
	void PlayScreenFeedback(const FVector& Location, float Shockwave, TSubclassOf<UCameraShakeBase> Shake) const;

	void Tether();
	void StartCharge();
	/** 충전 중 매 틱: 차례인 결정의 균열 밝기·고리·아지랑이를 칸 진행에 맞추고, 칸이 끝나면 거둔다. */
	void UpdateAbsorbSlot();
	/** 거둘 수 있는 다음 결정에 남은 충전 시간을 나눠 칸을 연다. 없으면 차례를 비운다. */
	void StartNextSlot();
	/** Tethered[Index]를 거둔다. bFeedback이면 몸에서 충격이 울린다. */
	bool AbsorbCrystal(int32 Index, bool bFeedback);
	/** 방출 직전 남은 결정을 하나 거둔다(울림 없이). 거뒀으면 true. */
	bool AbsorbNext();
	void SpawnSlotRing(const AknightMonsterCrystal& Crystal);
	/** 지금 고리를 깨뜨린다(bBroken) 또는 바로 지운다. */
	void ReleaseSlotRing(bool bBroken);
	void UpdateBreakingRings(float DeltaSeconds);
	/** 아직 거두지 않은 결정의 균열 밝기를 0으로 되돌린다. */
	void ResetDrain();
	void StartRelease();
	void Blast();
	void UpdateTethers();
	void ClearTether(int32 Index);
	/** 거두지 못한 결정 수(시작 때 이미 터져 있던 결정 + 이어졌지만 거두기 전에 터지거나 사라진 결정). */
	int32 CountBrokenCrystals() const;

	void HandlePartHit(FGameplayTag PartTag, float Damage, AActor* DamageInstigator, float PoiseDamage);
	void CancelByWeakPoint();
	void HandleEnragedChanged(const FGameplayTag Tag, int32 NewCount);

	UFUNCTION()
	void HandleMontageEnded();

	float GetSectionStartTime(FName Section) const;

	TArray<TWeakObjectPtr<AknightMonsterCrystal>> Tethered;
	TSet<TWeakObjectPtr<AknightMonsterCrystal>> HeldCrystals;
	TArray<TWeakObjectPtr<UNiagaraComponent>> TetherComponents;
	TSet<TWeakObjectPtr<AknightMonsterCrystal>> Absorbed;
	/** 이어졌지만 거두기 전에 터진 결정. 터진 결정이 시전 중에 복구되어(분노가 아닐 때) 다시 거둬져도 잃은 것으로 센다. */
	TSet<TWeakObjectPtr<AknightMonsterCrystal>> Lost;
	/** 아직 거두지 않은 결정 중 터졌거나(예고 포함) 사라진 결정을 Lost에 넣는다. */
	void MarkLostCrystals();
	int32 BrokenAtStart = 0;
	float WeakPointGauge = 0.f;
	bool bCharging = false;
	bool bReleased = false;
	bool bBlasted = false;
	bool bWeakPointBroken = false;

	TWeakObjectPtr<UNiagaraComponent> WeakPointComponent;
	/** 지금 차례인 결정(Tethered 안 위치)과 그 칸의 시작·끝 월드 시각. */
	int32 SlotIndex = INDEX_NONE;
	float SlotStart = 0.f;
	float SlotEnd = 0.f;
	TWeakObjectPtr<UDecalComponent> SlotRing;
	TWeakObjectPtr<UMaterialInstanceDynamic> SlotRingMaterial;
	struct FBreakingRing
	{
		TWeakObjectPtr<UDecalComponent> Decal;
		TWeakObjectPtr<UMaterialInstanceDynamic> Material;
		float Age = 0.f;
	};
	TArray<FBreakingRing> BreakingRings;
	float LastTetherUpdate = -1.f;
	TWeakObjectPtr<AknightMonsterChargeGather> ChargeGatherActor;
	/** 충전을 시작한 월드 시각. 충전 전에는 음수. */
	float ChargeStartTime = -1.f;
	bool bTetherHoldApplied = false;
	FDelegateHandle PartHitHandle;
	FDelegateHandle EnragedHandle;
	FTimerHandle TetherTimer;
	FTimerHandle ChargeTimer;
	FTimerHandle ReleaseTimer;
	FTimerHandle BlastTimer;
	FTimerHandle TetherTickTimer;
};
