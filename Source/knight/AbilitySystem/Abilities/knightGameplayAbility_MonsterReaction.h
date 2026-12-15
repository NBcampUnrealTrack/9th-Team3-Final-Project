#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility.h"
#include "Combat/knightCombatTypes.h"
#include "Monster/knightMonsterKnockback.h"
#include "knightGameplayAbility_MonsterReaction.generated.h"

class ACharacter;
class UAnimInstance;
struct FAnimMontageInstance;
class UAnimMontage;
class UNiagaraSystem;
class USoundBase;

/**
 * 반응이 끊은 공격 몽타주 하나에 대한 설정. 패링 반동처럼 맞은 방향보다 어떤 공격이었는지가 중요한 반응에서 쓴다.
 */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightReactionInterruptOverride
{
	GENERATED_BODY()

	/** 비어 있지 않으면 방향별·기본 유지 몽타주 대신 쓴다(예: 휘두르던 발을 거둬들이는 반동). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reaction")
	TObjectPtr<UAnimMontage> HoldMontage;

	/** 0 이상이면 반응의 RewindTime 대신 쓴다. 0이면 되감지 않는다(내려찍기를 되감으면 두 팔이 머리 위 준비 자세로 돌아간다). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reaction", meta=(ClampMin=-1, Units="s"))
	float RewindTime = -1.f;

	/**
	 * 0 이상이면 접촉 순간 자세 보정 대신 끊긴 공격을 이 몽타주 시간으로 옮긴다. 히트스톱 동안 이 자세로 멈춘다.
	 * 두 발 내려찍기처럼 발마다 닿는 시각이 다를 때, 두 발이 모두 땅에 닿은 프레임을 넣는다. 이미 지났으면 옮기지 않는다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reaction", meta=(ClampMin=-1, Units="s"))
	float ContactPoseTime = -1.f;

	/** ContactPoseTime까지 이보다 많이 남았으면 옮기지 않는다(판정 창 초반에 막혀 자세가 크게 튀는 것을 막는다). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reaction", meta=(ClampMin=0, Units="s", EditCondition="ContactPoseTime >= 0"))
	float MaxContactPoseJump = 0.2f;
};

/**
 * 공격을 끊는 시간제 몬스터 반응. 유지 구간(다운, 포효, 경직)을 거친 뒤 회복한다.
 * 클래스는 하나이고, 트리거와 타이밍만 다른 Blueprint 하위 클래스 여러 개로 쓴다.
 *   다운          Triggers: Event.PoiseBroken                     StateTag State.HitReact.Knockdown, bRestorePoise
 *   부위 파괴 경직 Triggers: Event.PartBroken                      StateTag State.HitReact.Stagger
 *   분노 포효     Triggers: State.Monster.Enraged (When Tag Is Added)  StateTag State.SuperArmor, bReplayIfInterrupted
 *   2페이즈 포효  Triggers: State.Monster.Phase2 (When Tag Is Added)   StateTag State.SuperArmor, bReplayIfInterrupted
 *   (부위 파괴 경직·패링 반동은 ActivationBlockedTags에 State.SuperArmor와 State.HitReact.Knockdown을 두어 포효·다운을
 *    덮지 않는다. 다운은 포효를 끊고, 끊긴 포효는 기상 뒤 다시 나온다.)
 *
 * 실행 중에는 몬스터에 State.Monster.Reacting과 StateTag가 붙고 공격이 취소·차단된다. StateTree는
 * bIsReacting(Knight Monster Target)이 true인 동안 반응 상태에서 기다려야 한다. 이 어빌리티는 현재 기술을
 * 멈출 뿐 StateTree를 붙잡아 두지는 않는다.
 *
 * 타이밍: HoldMontage를 바로 재생하고(다운 루프가 필요하면 루프 섹션을 둔다) 유지 구간은 HoldTime 동안
 * 이어진다. 그 뒤 RecoverMontage를 재생하고, 없으면 RecoverTime만큼 기다린다. 두 몽타주 모두 선택 사항이라
 * 스켈레톤이 없는 대역도 타이밍만으로 반응한다.
 *
 * 되감기(패링 반동): RewindTime이 있으면 유지 구간 전에 끊긴 공격을 그만큼 거꾸로 재생해 "휘두르던 팔이 튕겨 나가는"
 * 모습을 보여 준다. 공격 몽타주가 아니라 그 아래 애니메이션 시퀀스를 재생하므로 몽타주에 단 판정·소리 노티파이는 다시
 * 켜지지 않는다. 몽타주 시간으로 재므로 패리 히트스톱(CustomTimeDilation)이 끝난 뒤에 보인다.
 * 되감기를 쓰면 반응이 켜지는 순간 끊긴 공격을 실제로 닿은 자세로 당겨 둔다. 판정은 프레임 끝 자세로 나므로 그대로 멈추면
 * 팔이 상대를 지나친 자세로 히트스톱을 버틴다(대형 몬스터의 빠른 휘두르기에서 발바닥이 카메라 쪽으로 튀어나와 보였다).
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_MonsterReaction : public UknightGameplayAbility
{
	GENERATED_BODY()

public:
	UknightGameplayAbility_MonsterReaction(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual bool ShouldAbilityRespondToEvent(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayEventData* Payload) const override;
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	/** Remaining game seconds while the knockdown hold montage is playing the given pose section. */
	float GetKnockdownPoseTimeRemaining(FName PoseSection) const;

	/**
	 * 남은 유지 구간(다운 등)을 건너뛰고 바로 회복(RecoverMontage 또는 RecoverTime)을 시작한다. 반응은 회복이 끝나면 정상적으로 끝난다.
	 * 어려움 최후 패턴이 그로기 중에 발동하면 몬스터가 먼저 일어선 뒤 패턴을 시작하게 할 때 쓴다.
	 * 회복 중이거나 회복을 시작했으면 true, 아직 유지 구간 전(되감기 중)이라 시작할 수 없으면 false.
	 */
	bool RecoverNow();

protected:
	/** 반응 내내 붙어 있는 루즈 태그. StateTree와 공격 차단이 이 태그를 읽는다. */
	UPROPERTY(EditDefaultsOnly, Category="Reaction", meta=(Categories="State"))
	FGameplayTag StateTag;

	UPROPERTY(EditDefaultsOnly, Category="Reaction", meta=(ClampMin=0, Units="s"))
	float HoldTime = 4.f;

	/**
	 * 연속 패링을 끝까지 해낸 패링(Event.Parried.ChainFinish)이면 HoldTime에 더하는 시간. 앞 타를 모두 막아 낸 보상으로 딜 타임을 더 준다.
	 * 0이면 평소와 같다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Reaction|Chain Parry", meta=(ClampMin=0, Units="s"))
	float ChainFinishExtraHoldTime = 0.f;

	/** 연속 패링 마무리일 때 유지 몽타주 재생 속도. 1보다 작으면 경직 모션이 늘어져 무겁게 보인다. */
	UPROPERTY(EditDefaultsOnly, Category="Reaction|Chain Parry", meta=(ClampMin=0.1, ClampMax=1))
	float ChainFinishHoldPlayRate = 1.f;

	/**
	 * 시작할 때 다른 반응(Ability.HitReact)을 취소한다. 다운처럼 다른 반응보다 우선하는 반응에 켠다. 패링으로 Poise가 깨지면
	 * 패리 경직과 다운이 같은 프레임에 켜지는데, 이게 없으면 나중에 끝나는 쪽의 몽타주가 다른 쪽을 덮어 자세가 튄다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Reaction")
	bool bCancelOtherReactions = false;

	/**
	 * 다른 반응(다운 등)에 취소되거나 다른 반응 중에 켜지면, 그 반응이 끝난 뒤(State.Monster.Reacting이 모두 빠진 뒤) 처음부터
	 * 다시 실행한다. 태그 트리거는 태그가 붙는 순간 한 번만 켜지므로, 페이즈·분노 포효처럼 놓치면 다시 볼 수 없는 반응에 켠다.
	 * 다시 실행할 때 트리거 태그가 빠져 있으면(분노 포효 중 그로기로 분노가 끝난 경우) 다시 실행하지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Reaction")
	bool bReplayIfInterrupted = false;

	/**
	 * HoldMontage의 이 구간들(몽타주 시간, Min~Max)에서 애니메이션의 회전을 타깃을 바라보는 방향으로 맞춘다(MotionWarping 회전 워프).
	 * 루트 회전이 조금 들어 있는 포효 애니메이션이 플레이어를 등지지 않게 한다. 비우면 끈다. 도는 동안 타깃 방향을 계속 다시 잰다.
	 * 회전만 바꾸고 이동은 애니메이션 그대로라, 애니가 발을 옮겨 크게 도는 구간을 상쇄하면 몸은 돌지 않고 이동만 남아 발이 바닥을 끈다
	 * (흑관 AN_Heukgwan_Equip_RM은 애니 1.35~4초에 -80도 돌며 옆으로 약 4.6m 간다). 그런 구간은 몽타주에서 빼고 작은 오차만 맞춘다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Reaction|Face Target")
	TArray<FFloatInterval> FaceTargetWarpWindows;

	/** RecoverMontage가 설정되지 않았을 때 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Reaction", meta=(ClampMin=0, Units="s"))
	float RecoverTime = 1.f;

	UPROPERTY(EditDefaultsOnly, Category="Reaction|Presentation")
	TObjectPtr<UAnimMontage> HoldMontage;

	UPROPERTY(EditDefaultsOnly, Category="Reaction|Presentation")
	TObjectPtr<UAnimMontage> RecoverMontage;

	/**
	 * RecoverMontage 재생 속도. 1보다 낮추면 천천히 일어나 회복 태그(RecoverTags, 잔향은 가슴 약점 노출)가 붙어 있는 시간이 길어진다.
	 * 0.8이면 1.25배. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Reaction", meta=(ClampMin=0.1, ClampMax=3))
	float RecoverPlayRate = 1.f;

	/**
	 * 선택 사항. 반응을 일으킨 쪽(트리거 이벤트의 Instigator, 부위 파괴면 부순 플레이어)이 몬스터의 뒤·왼쪽·오른쪽이면
	 * HoldMontage 대신 쓴다. 비어 있는 쪽은 HoldMontage를 쓴다(HoldMontage는 정면용).
	 */
	UPROPERTY(EditDefaultsOnly, Category="Reaction|Presentation")
	TObjectPtr<UAnimMontage> HoldMontageBack;

	UPROPERTY(EditDefaultsOnly, Category="Reaction|Presentation")
	TObjectPtr<UAnimMontage> HoldMontageLeft;

	UPROPERTY(EditDefaultsOnly, Category="Reaction|Presentation")
	TObjectPtr<UAnimMontage> HoldMontageRight;

	/** 선택 사항. 이 반응이 끊은 공격 몽타주별 유지 몽타주·되감기·멈춤 자세. 방향별 몽타주보다 먼저 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Reaction|Presentation")
	TMap<TObjectPtr<UAnimMontage>, FknightReactionInterruptOverride> InterruptOverrides;

	/** 회복(RecoverMontage 또는 RecoverTime) 동안 붙이는 루즈 태그. 잔향 다운: State.Monster.GettingUp(일어나는 동안 가슴 약점 노출). */
	UPROPERTY(EditDefaultsOnly, Category="Reaction", meta=(Categories="State"))
	FGameplayTagContainer RecoverTags;

	/**
	 * 반응이 시작될 때 끊긴 공격 애니메이션을 이만큼(애니메이션 시간) 되감는다. 0이면 끈다. 유지 구간(HoldTime)은 되감기가
	 * 끝난 뒤 시작하므로 반응 전체가 RewindTime / RewindRate만큼 길어진다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Reaction|Rewind", meta=(ClampMin=0, Units="s"))
	float RewindTime = 0.f;

	/** 되감는 속도(재생 속도 배수). */
	UPROPERTY(EditDefaultsOnly, Category="Reaction|Rewind", meta=(ClampMin=0.1, EditCondition="RewindTime > 0"))
	float RewindRate = 1.f;

	/** 반응이 정상적으로 끝나면 Poise를 다시 채운다(다운용). */
	UPROPERTY(EditDefaultsOnly, Category="Reaction|Poise")
	bool bRestorePoise = false;

	/** 매번 MaxPoise가 이 비율만큼 늘어나므로 다음 다운일수록 더 많이 몰아붙여야 한다(몬스터 헌터 방식). */
	UPROPERTY(EditDefaultsOnly, Category="Reaction|Poise", meta=(EditCondition="bRestorePoise", ClampMin=0, ClampMax=2))
	float MaxPoiseGrowth = 0.25f;

	/**
	 * MaxPoise가 늘어나는 상한 = 처음 MaxPoise의 이 배수. 3이면 100 → 125 → … → 300에서 멈춘다.
	 * 다운이 거듭될수록 그로기가 끝없이 어려워지지 않게 한다. 0이면 상한 없음. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Reaction|Poise", meta=(EditCondition="bRestorePoise", ClampMin=0))
	float MaxPoiseGrowthLimit = 3.f;

	/**
	 * 0보다 크면 유지 구간이 시작되고 ShockwaveTime(초)에 몬스터를 중심으로 이 반경의 충격파를 퍼뜨려, 안에 있는 플레이어를
	 * 몬스터 바깥으로 밀쳐낸다(흑관 분노 포효: 포효하는 동안 바로 옆에서 공짜로 때리지 못하게). 피해·가드·패링·회피는
	 * ShockwaveHitParams로 판정하므로, 피해 없이 밀기만 하려면 BaseDamage·MotionValue를 0으로 둔다. 구르기 무적이면 맞지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Reaction|Shockwave", meta=(ClampMin=0, Units="cm"))
	float ShockwaveRadius = 0.f;

	/** 유지 구간 시작부터 충격파까지의 시간(실제 초). 포효 몽타주의 입을 크게 벌리는 순간에 맞춘다. */
	UPROPERTY(EditDefaultsOnly, Category="Reaction|Shockwave", meta=(ClampMin=0, Units="s", EditCondition="ShockwaveRadius > 0"))
	float ShockwaveTime = 0.f;

	UPROPERTY(EditDefaultsOnly, Category="Reaction|Shockwave", meta=(EditCondition="ShockwaveRadius > 0"))
	FknightMeleeHitParams ShockwaveHitParams;

	/** 밀쳐내는 속도. 밀리는 거리는 ShockwaveKnockbackSpeed x ShockwaveKnockbackTime이다. */
	UPROPERTY(EditDefaultsOnly, Category="Reaction|Shockwave", meta=(ClampMin=0, Units="cm/s", EditCondition="ShockwaveRadius > 0"))
	float ShockwaveKnockbackSpeed = 3000.f;

	UPROPERTY(EditDefaultsOnly, Category="Reaction|Shockwave", meta=(ClampMin=0, Units="s", EditCondition="ShockwaveRadius > 0"))
	float ShockwaveKnockbackTime = 0.5f;

	/** 가드로 막았을 때 밀리는 속도 배율. */
	UPROPERTY(EditDefaultsOnly, Category="Reaction|Shockwave", meta=(ClampMin=0, ClampMax=1, EditCondition="ShockwaveRadius > 0"))
	float ShockwaveGuardKnockbackScale = 0.6f;

	/** 충격파 순간 몬스터 발밑에 재생하는 이펙트. */
	UPROPERTY(EditDefaultsOnly, Category="Reaction|Shockwave", meta=(EditCondition="ShockwaveRadius > 0"))
	TArray<TObjectPtr<UNiagaraSystem>> ShockwaveEffects;

	UPROPERTY(EditDefaultsOnly, Category="Reaction|Shockwave", meta=(ClampMin=0.01, EditCondition="ShockwaveRadius > 0"))
	float ShockwaveEffectScale = 1.f;

	UPROPERTY(EditDefaultsOnly, Category="Reaction|Shockwave", meta=(EditCondition="ShockwaveRadius > 0"))
	TObjectPtr<USoundBase> ShockwaveSound;

	/**
	 * 충격파에 맞은(가드 포함) 플레이어 화면에 몬스터 위치에서 바깥으로 퍼지는 화면 충격(UknightCameraModifier_RoarShockwave 버스트:
	 * 굴절 고리 + 몬스터 쪽 방사 블러, BurstLifetime 동안)을 이 세기로 넣는다. 1 = 큰 착지 정도. 0이면 끈다. 구르기로 피하면 넣지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Reaction|Shockwave", meta=(ClampMin=0, EditCondition="ShockwaveRadius > 0"))
	float ShockwaveScreenBurst = 0.f;

private:
	/** 끊긴 공격 몽타주를 찾아 되감기를 시작한다. 되감을 것이 없으면 false. */
	bool TryStartRewind(ACharacter& Character);

	/** 이 반응이 끊은 공격 몽타주(유지·회복 몽타주가 아닌 가장 최근 것). */
	FAnimMontageInstance* FindInterruptedMontage(UAnimInstance& AnimInstance) const;

	/** 이벤트에 실린 근접 판정 결과(스윕 비율 Time)로 끊긴 공격을 접촉 순간 자세까지 당긴다. */
	void SnapInterruptedToContact(ACharacter& Character, const FGameplayEventData& EventData);

	UFUNCTION()
	void HandleRewindDelayFinished();

	UFUNCTION()
	void HandleRewindFinished();

	/** 유지 몽타주와 유지 시간을 시작한다. 되감기 끝 알림이 여러 번 와도 한 번만 시작한다. */
	void StartHold();
	/** FaceTargetWarp* 구간에 타깃을 바라보는 회전 워프를 건다. */
	void StartFaceTargetWarp(UAnimMontage& Montage);
	UFUNCTION()
	void HandleFaceTargetTick(int32 ActionNumber);
	TWeakObjectPtr<const AActor> FaceTarget;

	UFUNCTION()
	void HandleHoldFinished();

	/** 회복 태그를 붙이고 RecoverMontage(없으면 RecoverTime)를 시작한다. */
	void StartRecover();

	UFUNCTION()
	void HandleRecoverFinished();

	void RestorePoise() const;

	UFUNCTION()
	void HandleShockwave();
	UFUNCTION()
	void HandleShockwaveKnockbackTick(int32 ActionNumber);
	FknightMonsterKnockback ShockwaveKnockback;

	/** bReplayIfInterrupted: 끼어든 반응이 모두 끝나면 다시 실행한다. */
	void HandleReactingChangedForReplay(const FGameplayTag Tag, int32 NewCount);
	/** 태그로 켜지는 반응이면 그 태그가 아직 붙어 있는지. 이벤트로 켜지는 반응은 늘 true. */
	bool HasTriggerTagFor(const UAbilitySystemComponent& ASC) const;

	TWeakObjectPtr<UAbilitySystemComponent> ReplayASC;
	FGameplayAbilitySpecHandle ReplayHandle;
	FDelegateHandle ReplayDelegateHandle;

	/** 처음 회복할 때의 MaxPoise(상한 기준). 어빌리티는 액터당 하나라 몬스터가 살아 있는 동안 유지된다. */
	mutable float InitialMaxPoise = -1.f;

	/** 이번 반응에 쓰는 유지 몽타주(방향에 따라 HoldMontage 또는 HoldMontageBack/Left/Right). */
	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> ActiveHoldMontage;

	bool bStateTagApplied = false;
	bool bRecoverTagsApplied = false;
	bool bHoldStarted = false;
	/** 이번 반응이 연속 패링 마무리 패링으로 켜졌다. */
	bool bChainFinish = false;
	/** 회복을 시작했다. 늦게 끝난 유지 타이머나 RecoverNow가 회복을 두 번 시작하지 않게 한다. */
	bool bRecoverStarted = false;
	/** 이번 반응의 되감기 시간(RewindTime 또는 끊긴 공격별 설정). */
	float ActiveRewindTime = 0.f;
	double HoldStartedAt = 0.;
};
