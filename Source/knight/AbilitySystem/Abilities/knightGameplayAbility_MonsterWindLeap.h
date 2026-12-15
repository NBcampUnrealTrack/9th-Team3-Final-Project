#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterBlinkBack.h"
#include "Combat/knightCombatTypes.h"
#include "Monster/knightMonsterGuardPushComponent.h"
#include "Monster/knightMonsterKnockback.h"
#include "knightGameplayAbility_MonsterWindLeap.generated.h"

class UCameraShakeBase;
class UMaterialInterface;
class UknightGameplayAbility_MonsterRockThrow;
class AknightMonsterCrystal;

/**
 * 제자리에서 날갯짓으로 떠올라 강한 역풍으로 플레이어를 밀어내 거리를 만든 뒤, 공중에서 브레스를 한 번 쏘는 몬스터 공격(흑관).
 * 순간이동 브레스(MonsterBlinkBack)를 대신하는 근접전 거리 벌리기 패턴이다. 거리는 몬스터가 아니라 바람이 만든다.
 *
 * 흐름(시각은 발동부터 지난 몬스터 시간):
 * - 몽타주는 이륙 동작 없이 공중에서 날갯짓하는 구간부터 재생한다(다른 비행 공격과 시작 모습이 다르다).
 *   그 구간은 몸이 이미 높이 떠 있으므로, 처음에는 메시를 LiftDrop만큼 내려 두었다가 LiftStartTime ~ LiftEndTime 동안
 *   (첫 날갯짓) 되돌린다. 날개를 내리치는 힘으로 몸이 떠오르는 것처럼 보인다.
 * - GustTimes: 떠오르는 날갯짓. 아래로 내려친 바람이 땅에 부딪혀 바깥으로 쓸려 나가는 흙먼지와 약한 흔들림만(공격 아님).
 * - HoldStartTime: 큰 날갯짓 전에 날개를 높이 든 채 멈칫한다(몽타주 재생 속도 구간). 몸 아래로 흙먼지가 빨려 들고 바람 소리가 차오른다.
 * - WindBlastTime: 날개를 크게 내리친다. 몸 아래에서 흙먼지 벽(바람 전선)이 WindFrontSpeed로 바닥을 따라 퍼져 나가고,
 *   전선이 닿는 순간 플레이어를 바깥으로 날린다(피해 없음). 가드하면 버티며 밀려 발 끌린 자국이 남는다.
 *   화면 흔들림·바람 파동·카메라 반응과 플레이어 몸에서 터지는 흙먼지·바람 소리도 닿는 순간에 낸다.
 * - WindupTime: 브레스가 맞거나 공중 바위가 날아가는 시각. 그전까지 타깃 쪽으로 몸을 돌린다.
 * RockThrowTemplate을 지정한 변형은 역풍이 모두 퍼진 뒤 공중 바위를 만든다.
 * bLeapBack이면 예전처럼 도착점을 찾아 뒤로 날아간다(기본 꺼짐).
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_MonsterWindLeap : public UknightGameplayAbility_MonsterBlinkBack
{
	GENERATED_BODY()

public:
	UknightGameplayAbility_MonsterWindLeap(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	// 근접 거리에서 골라도 역풍으로 거리를 벌리는 견제 패턴이다.
	virtual bool IsRangedHarass() const override { return true; }
	virtual float GetSelectionWeight(const FknightMonsterAttackContext& Context) const override;
	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	virtual bool NeedsDestination() const override { return bLeapBack; }
	virtual bool AcceptDestination(const FVector& Direction, const FVector& Away, const FVector& FromCenter, const FVector& ToCenter) const override;
	virtual void OnImpact() override;

	/** 지정하면 역풍 뒤 브레스 대신 이 바위 투척 설정으로 공중 바위를 만든다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Rock")
	TSubclassOf<UknightGameplayAbility_MonsterRockThrow> RockThrowTemplate;

	/** 브레스 버전과 비교할 때만 AI 후보에 넣는다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Rock", meta=(EditCondition="RockThrowTemplate != nullptr"))
	bool bAllowRockVariantSelection = false;

	/** 날개를 크게 내리쳐 바람 전선이 퍼지기 시작하는 시각(초, 몬스터 시간). */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind", meta=(ClampMin=0, Units="s"))
	float WindBlastTime = 2.33f;

	/** 바람 전선이 바닥을 따라 퍼지는 속도. 플레이어는 전선이 닿을 때 밀린다(가까울수록 빨리). */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind", meta=(ClampMin=1, Units="CentimetersPerSecond"))
	float WindFrontSpeed = 2500.f;

	/** 내리치는 순간 이미 바람이 덮은 반지름(몸 바로 아래). */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind", meta=(ClampMin=0, Units="cm"))
	float WindFrontStartRadius = 300.f;

	/** 바람 전선이 퍼지는 최대 반지름(수평, 몬스터 발밑 기준). 이 밖은 밀리지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind", meta=(ClampMin=0, Units="cm"))
	float WindBlastRadius = 2600.f;

	/** 바람 전선은 바닥을 따라 퍼지므로 이 높이 차(cm) 안의 플레이어만 민다(높이 뜬 플레이어는 지나간다). */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind", meta=(ClampMin=0, Units="cm"))
	float WindFrontMaxHeight = 900.f;

	/**
	 * 역풍 값. 바람은 피격 처리(피해 이펙트·피격 큐·피격 화면)를 거치지 않는다: 회피 무적이면 그냥 지나가고, 가드 범위 안에서 가드 중이면
	 * 버티며 밀리고, 아니면 날아간다. 여기서는 HitStopDuration(닿을 때 플레이어와 몬스터를 함께 멈추는 시간, 가드는 절반)만 쓴다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind")
	FknightMeleeHitParams WindHitParams;

	/** 맞은 플레이어를 몬스터에서 바깥으로 날리는 수평 속도(위로는 그 0.25배). 수평으로 밀리는 거리는 WindPushSpeed x WindPushTime이다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float WindPushSpeed = 2200.f;

	/**
	 * 수평으로 밀어내는 시간. 공격·부스트 중인 플레이어는 그 동작의 루트 모션이 속도를 덮어써 LaunchCharacter로는 옆으로 밀리지 않으므로
	 * 수평 밀림은 위치를 직접 옮긴다(FknightMonsterKnockback, 처음에 세게 튀고 점점 느려진다).
	 */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind", meta=(ClampMin=0.05, Units="s", EditCondition="WindPushSpeed > 0"))
	float WindPushTime = 0.6f;

	/** 가드·패링으로 버틴 플레이어의 가드 반응(밀림 애니메이션 크기). 밀리는 거리는 WindGuardPushSpeed가 정한다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind")
	EknightMonsterGuardReaction WindGuardReaction = EknightMonsterGuardReaction::Heavy;

	/** 가드로 버틴 플레이어도 바람에 바깥으로 밀려나는 수평 속도. 거리가 벌어져야 공중 브레스 각도가 맞는다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float WindGuardPushSpeed = 2400.f;

	/** 날개를 내리칠 때마다(몬스터 시간, 초) 흙먼지·흔들림을 낸다. WindBlastTime의 날갯짓은 여기 없어도 가장 세게 낸다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind")
	TArray<float> GustTimes = { 0.6f };

	/** 날갯짓 바람에 바닥을 따라 바깥으로 쓸려 나가는 흙먼지. 역풍(WindBlastTime)에는 GustBlastScale배로 낸다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind")
	TObjectPtr<UNiagaraSystem> GustEffect;

	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind", meta=(ClampMin=0.01))
	float GustEffectScale = 0.7f;

	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind", meta=(ClampMin=0.01))
	float GustBlastScale = 1.f;

	/** 떠오르는 날갯짓(GustTimes) 흔들림 세기. 바람 전선이 닿을 때는 1. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind", meta=(ClampMin=0))
	float GustShakeScale = 0.2f;

	/** 큰 날갯짓을 내리치는 순간(전선이 닿기 전) 몬스터 둘레 흔들림 세기. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind", meta=(ClampMin=0))
	float BlastShakeScale = 0.35f;

	/** 멈칫이 시작되는 시각(몬스터 시간). 몽타주의 재생 속도 구간과 맞춘다. 음수면 끈다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Hold", meta=(Units="s"))
	float HoldStartTime = 1.56f;

	/** 멈칫하는 동안 몸 아래로 빨려 드는 흙먼지(발밑에 스폰). */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Hold")
	TObjectPtr<UNiagaraSystem> HoldEffect;

	UPROPERTY(EditDefaultsOnly, Category="Leap|Hold", meta=(ClampMin=0.01))
	float HoldEffectScale = 1.f;

	/** 멈칫하는 동안 차오르는 바람 소리(반복 소리도 된다). 바람 전선이 다 퍼지면 줄어든다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Hold")
	TObjectPtr<USoundBase> HoldSound;

	UPROPERTY(EditDefaultsOnly, Category="Leap|Hold", meta=(ClampMin=0, Units="s"))
	float HoldSoundFadeIn = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category="Leap|Hold", meta=(ClampMin=0))
	float HoldSoundVolume = 1.3f;

	/** 역풍이 터질 때 몬스터 발밑에서 지면을 따라 퍼지는 충격파 링. 발밑 먼지(DepartureEffect)와 같이 낸다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind")
	TObjectPtr<UNiagaraSystem> WindBlastEffect;

	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind", meta=(ClampMin=0.01))
	float WindBlastEffectScale = 1.f;

	/** 바람 전선이 닿는 순간 플레이어 몸에서 밀리는 방향으로 터지는 흙먼지(로컬 +X = 밀리는 방향). */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind|Contact")
	TObjectPtr<UNiagaraSystem> WindHitEffect;

	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind|Contact", meta=(ClampMin=0.01))
	float WindHitEffectScale = 1.f;

	/** 바람 전선이 닿는 순간 플레이어 자리에서 나는 바람 소리. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind|Contact")
	TObjectPtr<USoundBase> WindHitSound;

	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind")
	TSubclassOf<UCameraShakeBase> WindBlastShake;

	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind", meta=(ClampMin=0, Units="cm"))
	float WindBlastShakeRadius = 4500.f;

	/** 이 거리 안에서는 흔들림이 줄지 않는다(멀수록 약해지는 건 그 밖부터). */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind", meta=(ClampMin=0, Units="cm"))
	float WindBlastShakeInnerRadius = 2000.f;

	/** 바람 전선이 닿는 순간 몬스터 발밑에서 화면으로 퍼지는 바람 파동(화면 왜곡 고리) 세기. 1 = 큰 착지 충격파 기본값. 떠오르는 날갯짓에는 없다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind|Screen", meta=(ClampMin=0))
	float WindWaveStrength = 2.5f;

	/**
	 * 이 거리(cm, 수평) 안의 플레이어 카메라가 역풍 반응(DA_CameraImpact의 MonsterWindBlast: 시야 넓어짐, 뒤로 밀림, 번짐)을 한다.
	 * 가까울수록 세다. 0이면 끈다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind|Screen", meta=(ClampMin=0, Units="cm"))
	float WindCameraRadius = 3500.f;

	/** 역풍 순간 화면에 퍼지는 일렁임(포효 충격파와 같은 효과)이 나오는 몬스터 소켓. None이면 끈다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind|Screen")
	FName WindRippleSocket = TEXT("head");

	/** 일렁임을 유지하는 시간(초). 링이 한 번 퍼질 만큼 짧게 둔다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind|Screen", meta=(ClampMin=0.05, Units="s"))
	float WindRippleTime = 0.35f;

	/** 화면 전체가 출렁이는 세기(포효 Wiggle). 0이면 링만. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind|Screen", meta=(ClampMin=0, ClampMax=3))
	float WindRippleWiggle = 0.f;

	/** 가드로 버틴 플레이어 발밑에 밀린 방향으로 남는 끌린 자국. 없으면 남기지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind|Guard")
	TObjectPtr<UMaterialInterface> GuardSkidDecal;

	/** 끌린 자국 길이(cm). 가드 밀림 거리(Heavy 250 cm)보다 조금 길게. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind|Guard", meta=(ClampMin=0, Units="cm"))
	float GuardSkidLength = 650.f;

	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind|Guard", meta=(ClampMin=0, Units="cm"))
	float GuardSkidWidth = 130.f;

	/** 자국이 남아 있는 시간(초). 뒤쪽 절반 동안 흐려진다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Wind|Guard", meta=(ClampMin=0.1, Units="s"))
	float GuardSkidTime = 4.f;

	/** 켜면 도착점을 찾아 뒤로 날아간다(예전 방식). 끄면 제자리에서 체공한다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Retreat")
	bool bLeapBack = false;

	/** 몽타주 첫 자세(공중)에서 메시를 내려 두는 높이(cm). 발끝이 땅에 닿을 만큼. 0이면 보정하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Lift", meta=(ClampMin=0, Units="cm"))
	float LiftDrop = 450.f;

	/** 내려 둔 메시를 되돌리는 구간(몬스터 시간). 첫 날갯짓에 맞춘다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Lift", meta=(ClampMin=0, Units="s"))
	float LiftStartTime = 0.f;

	UPROPERTY(EditDefaultsOnly, Category="Leap|Lift", meta=(ClampMin=0, Units="s"))
	float LiftEndTime = 0.85f;

	/** 뒤로 날아가기 시작하는 시각(초, 몬스터 시간). 발이 땅에서 떨어질 때로 맞춘다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Retreat", meta=(ClampMin=0, Units="s"))
	float RetreatStartTime = 1.6f;

	/** 도착점에 닿는 시각(초, 몬스터 시간). 중간이 빠르고 처음과 끝이 느리다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Retreat", meta=(ClampMin=0, Units="s"))
	float RetreatEndTime = 3.6f;

	/** 타깃 쪽으로 몸을 돌리는 속도(도/초). 브레스를 쏠 때까지 돈다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Retreat", meta=(ClampMin=0, Units="deg"))
	float FaceTargetRate = 120.f;

	/**
	 * 도착 후보 방향과 타깃→몬스터 방향 사이 최대 각도(도). 이보다 크면 타깃 너머(머리 위를 넘어가는 쪽)라 뺀다.
	 * 180이면 거르지 않는다. 기본 110: 뒤가 막히면 옆이나 비스듬한 앞쪽으로 빠진다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Retreat", meta=(ClampMin=0, ClampMax=180, Units="deg"))
	float MaxEscapeAngle = 110.f;

	/** 날아가는 길 높이(바닥에서, cm). 출발점과 도착점 사이 이 높이 선이 벽·지형에 막히면 그 자리는 뺀다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Retreat", meta=(ClampMin=0, Units="cm"))
	float PathCheckHeight = 600.f;

private:
	UFUNCTION()
	void HandleLeapTick(int32 ActionNumber);
	void BlastWind();
	/** 날갯짓 한 번: 발밑 흙먼지(DustScale배)와 몬스터 둘레 흔들림(ShakeScale). */
	void Gust(float DustScale, float ShakeScale) const;
	void StartHold();
	void StopHoldSound(float FadeTime);
	/** 바람 전선을 넓히고, 새로 닿은 플레이어를 민다. */
	void UpdateFront(float Now);
	/** 바람 전선이 Character에 닿았다: 밀기(가드면 버티며 밀림)와 그 플레이어 쪽 연출. */
	void HandleWindContact(ACharacter& Character, EknightHitOutcome Outcome);
	UFUNCTION()
	void HandleWindKnockbackTick(int32 ActionNumber);
	FknightMonsterKnockback WindKnockback;
	/** 바람이 닿을 때 결과: 회피 무적(Evaded), 가드 범위 안 가드(Guarded), 그 밖(Hit). 죽었으면 Ignored. */
	EknightHitOutcome ResolveWindOutcome(const ACharacter& Character) const;
	/** 메시를 내려 둔 높이를 지금 시각에 맞춘다(몽타주가 섞여 드는 만큼만). */
	void UpdateLift(float Now);
	void RestoreMesh();
	FVector GetGroundBelow(const FVector& Location) const;
	void StopWindRipple();
	void SpawnGuardSkid(const ACharacter& Character, const FVector& Away) const;
	void UpdateRockFollowUp(AknightMonsterCharacterBase& Monster, float Now);

	FTimerHandle WindRippleTimer;

	FVector LeapStart = FVector::ZeroVector;
	FVector LeapEnd = FVector::ZeroVector;
	float LastTickElapsed = 0.f;
	bool bBlasted = false;
	bool bRetreatStarted = false;
	bool bRetreatDone = false;
	int32 NextGust = 0;
	bool bHoldStarted = false;
	bool bFrontActive = false;
	float FrontStartTime = 0.f;
	FVector FrontOrigin = FVector::ZeroVector;
	TSet<TWeakObjectPtr<AActor>> FrontHitActors;
	TWeakObjectPtr<class UAudioComponent> HoldAudio;
	TWeakObjectPtr<AknightMonsterCrystal> FormingRock;
	FVector RockAimPoint = FVector::ZeroVector;
	int32 RockWarningId = 0;
	bool bRockFormationAttempted = false;
	bool bRockAimLocked = false;
	/** 발동할 때 메시의 상대 위치(되돌릴 값). */
	FVector MeshBaseLocation = FVector::ZeroVector;
	bool bMeshLowered = false;
};
