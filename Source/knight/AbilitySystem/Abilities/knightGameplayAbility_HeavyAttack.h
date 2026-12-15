#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility.h"
#include "Combat/knightCombatTypes.h"
#include "Combat/knightGhostTrailActor.h"
#include "Input/knightMovePressTracker.h"
#include "knightGameplayAbility_HeavyAttack.generated.h"

class APlayerController;
class UAnimMontage;
class UAudioComponent;
class UForceFeedbackEffect;
class UMaterialInterface;
class UMeshComponent;
class UNiagaraComponent;
class UNiagaraSystem;
class USoundBase;

/**
 * 차지 이펙트 한 벌: 같은 테마의 검신·몸 오라·해방 궤적·해방 타격(SlashTrail 팩의 NS_Sword_/NS_AuraFX_/NS_SlashTrail_/NS_Hit_ 묶음).
 * 비운 칸은 쓰지 않는다. 검신을 비우면 스탠스 기본(OneHanded/TwoHandedChargeSwordEffect)을 쓴다.
 */
USTRUCT(BlueprintType)
struct FknightChargeFxTheme
{
	GENERATED_BODY()

	/** 차지 중 검신 이펙트. 비우면 스탠스 기본 검신 이펙트. */
	UPROPERTY(EditDefaultsOnly, Category="Charge FX")
	TObjectPtr<UNiagaraSystem> Sword;

	/** 검신 이펙트를 칼날 가운데에 붙일지(끄면 손잡이). 입자가 칼끝으로 날아오르는 이펙트는 끈다. Sword를 채웠을 때만 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Charge FX")
	bool bSwordOnBlade = true;

	/** 차지 중 몸 오라(캐릭터 발밑에 붙음). */
	UPROPERTY(EditDefaultsOnly, Category="Charge FX")
	TObjectPtr<UNiagaraSystem> Aura;

	/** 해방 휘두르기 동안 칼날에 붙는 궤적(판정이 끝나면 꺼진다). */
	UPROPERTY(EditDefaultsOnly, Category="Charge FX")
	TObjectPtr<UNiagaraSystem> ReleaseTrail;

	/** 해방이 처음 맞힌 자리에 터지는 타격. */
	UPROPERTY(EditDefaultsOnly, Category="Charge FX")
	TObjectPtr<UNiagaraSystem> ReleaseHit;

	/**
	 * 검신 이펙트 사용자 값 배율(이름 → 배율, 이름 앞 User. 없이). 팩 이펙트 입자가 거대 기계 칼에 비해 작을 때 키운다.
	 * 차지할수록 커짐(①)을 켜면 이 배율을 곱한 값을 기준으로 커진다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge FX")
	TMap<FName, float> SwordParamScale;

	/** 몸 오라 사용자 값 배율(이름 → 배율). 예: 얼음 오라 Cylinder Radius_Smoke·Size_Smoke를 키워 발밑에서 잘 보이게. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge FX")
	TMap<FName, float> AuraParamScale;

	/** 풀차지 순간부터 해방까지 칼에 더 붙는 이펙트(예: 한손 얼음 테마에 예전 번개 NS_Sword_Scifi). */
	UPROPERTY(EditDefaultsOnly, Category="Charge FX")
	TObjectPtr<UNiagaraSystem> FullChargeExtra;

	/** FullChargeExtra를 칼날 가운데에 붙일지(끄면 손잡이). 입자가 칼끝 쪽으로 날아오르는 번개는 끈다. */
	UPROPERTY(EditDefaultsOnly, Category="Charge FX")
	bool bFullChargeExtraOnBlade = false;

	/** FullChargeExtra를 칼날 방향으로 미는 거리(cm). 음수면 손잡이 쪽으로 내려온다. 칼날에 붙일 때만. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge FX")
	float FullChargeExtraBladeOffset = 0.f;

	/** FullChargeExtra가 켜지는 차지량(0~1). 1이면 풀차지 순간. 예: 0.6 = 60%부터 번개. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge FX", meta=(ClampMin=0, ClampMax=1))
	float FullChargeExtraStartCharge = 1.f;

	/** FullChargeExtra의 값 배율(이름 → 배율, User. 없이). 크기·빈도를 줄일 때. */
	UPROPERTY(EditDefaultsOnly, Category="Charge FX")
	TMap<FName, float> FullChargeExtraParamScale;

	/** FullChargeExtra가 풀차지 전에 켜질 때 생성 수 배율: 켜지는 순간 → 풀차지. 시작을 낮추면 천천히 생겨서 많아진다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge FX")
	FVector2D FullChargeExtraGrowScale = FVector2D(0.15f, 1.f);

	/** 이 테마 발밑 오라가 차지에 따라 커지는 범위(시작, 풀차지). 0,0이면 공통 값(ChargeFxAuraScale). */
	UPROPERTY(EditDefaultsOnly, Category="Charge FX")
	FVector2D AuraGrowScale = FVector2D::ZeroVector;

	/** 풀차지 순간 칼날 가운데서 한 번 터지는 이펙트(예: 양손 어둠 테마 NS_Hit_Dark_Once)와 크기. */
	UPROPERTY(EditDefaultsOnly, Category="Charge FX")
	TObjectPtr<UNiagaraSystem> FullChargeBurst;

	UPROPERTY(EditDefaultsOnly, Category="Charge FX", meta=(ClampMin=0.1))
	float FullChargeBurstScale = 1.5f;

	/** 검신 이펙트가 켜지는 차지량(0~1). 0이면 차지 시작부터. 예: 0.6 = 60%부터 번개. 차지할수록 커짐은 이때부터 풀차지까지로 센다. */
	UPROPERTY(EditDefaultsOnly, Category="Charge FX", meta=(ClampMin=0, ClampMax=0.95))
	float SwordStartCharge = 0.f;

	/** 풀차지가 된 뒤에만 나오는 검신 값(이름, User. 없이). 그 전에는 0. 예: Spawn Count_Spark = 불꽃이 풀차지부터 튄다. ①(차지할수록 커짐)이 켜져 있을 때만. */
	UPROPERTY(EditDefaultsOnly, Category="Charge FX")
	TArray<FName> FullChargeOnlySwordParams;

	/** 풀차지 뒤 검신 입자 수 배율(계속 유지). 1보다 크면 다 모은 뒤 확실히 많아진다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge FX", meta=(ClampMin=0.1))
	float FullChargeSpawnBoost = 1.f;
};

/**
 * Secondary attack key (mouse thumb button): tap for the heavy combo, hold to charge.
 *   released before HoldThreshold  -> activates the heavy combo step whose tags fit (HeavyAbilityTag, e.g.
 *                                     Ability.Attack.Heavy on GA_Knight_Heavy_1..4). If no step can start yet (an
 *                                     attack is still swinging), the tap is retried until TapBufferTime runs out,
 *                                     like the input buffer does for the light combo.
 *   held past HoldThreshold        -> charge: ChargeStartMontage, then ChargeLoopMontage repeats while held
 *                                     (its melee trace hits with LoopHitParams). Releasing plays ChargeReleaseMontage,
 *                                     whose hits use ReleaseHitParams scaled up to MaxChargeMultiplier after MaxChargeTime.
 * bChargeOnPress를 켜면 누르는 순간 차지를 시작하고, 짧게 떼도 강공격 콤보 대신 모은 만큼의 해방 공격이 나간다(아래 칸 설명).
 * Charging starts only when no other attack / guard / dash is running, or inside Window.Cancel (it cancels them).
 * 그때 바로 시작할 수 없으면 누르고 있는 동안 ChargeWaitTime까지 다시 본다(후딜에 누른 차지가 버려지지 않게).
 * While charging the owner has State.Charging and other attacks are blocked.
 *
 * 해방부터는 일반 공격과 같은 캔슬 규칙: 해방할 때 교체 가능 배타 그룹으로 바뀌어(ChangeActivationGroupWhileActive)
 *   캔슬 창(Window.Cancel) 전에는 가드·퀵스텝·점프가 안 되고, 캔슬 창 처음 AttackRecoveryDashOnlyTime(0.25초)은 퀵스텝과 다음 공격만,
 *   그 뒤에는 가드·이동·점프도 된다. 모으는 동안은 지금처럼 독립 그룹이라 가드·퀵스텝으로 그만둘 수 있다.
 *   행동 에너지: 모으는 동안 ChargeStaminaCost를 조금씩, 해방할 때 ReleaseStaminaCost. 계수·그로기는 FullCharge* 값까지 오른다.
 * 차지해서 치는 느낌: 차지량에 따라 해방 모션 배속 1 → FullChargeReleaseRate(1.4), 락온 중 돌진 거리
 *   MaxWarpDistance(4m) → LockOnFullChargeWarpDistance(7m → 10m). 돌진 중 대상 따라가기(bTrackTargetDuringLunge)는 기본 끔, 잔상을 남긴다(bReleaseGhostTrail).
 *   잔상은 해방 시작부터 휘두르기 끝까지 남긴다(bReleaseGhostTrailWholeSwing).
 *   중간 이상 모으면(ReleaseSuperArmorMinCharge 0.5) 돌진~내려찍기(판정 끝) 동안 슈퍼아머(State.SuperArmor).
 *
 * Bind to InputTag.Attack.Secondary. The heavy combo steps are ordinary knightGameplayAbility_MeleeAttack Blueprints
 * with no input tag; chain them with Combo tags exactly like the light combo.
 *
 * 행동 속도(ActionSpeed): 차지 몽타주 3개와 발사 돌진은 행동 속도 배속을 따른다(반복 몽타주가 빨라지면 차지 중 타격도 잦아진다).
 * HoldThreshold·MaxChargeTime·TapBufferTime은 버튼을 누르는 시간 기준이라 그대로 둔다.
 * 단 풀차지 시간은 스탠스 공격 속도로 나눈다(bScaleChargeTimeByStance). 행동 속도는 위처럼 따르지 않는다.
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_HeavyAttack : public UknightGameplayAbility
{
	GENERATED_BODY()

public:
	/** The release snapshots the full 0..1 range, including quick taps. */
	bool GetHapticReleaseAlpha(float& OutAlpha) const
	{
		OutAlpha = LastReleaseChargeAlpha;
		return Phase == EPhase::Releasing;
	}

	bool IsChargedReleaseHit() const
	{
		return Phase == EPhase::Releasing && LastReleaseChargeAlpha > 0.f
			&& (!bChargeOnPress || LastReleaseChargeAlpha * GetStanceMaxChargeTime() >= HoldThreshold);
	}
	UknightGameplayAbility_HeavyAttack(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/**
	 * 해방 모션 중 다시 차지: 실행 중에 다시 발동되면(bRetriggerInstancedAbility) 지금 해방을 끝내고 새로 시작한다.
	 * 실행 중에는 해방 모션의 캔슬 창(Window.Cancel)이 열렸을 때만 허용한다. 모으는 중·해방 휘두르기 중에는 막는다.
	 * 해방 중에 차지 키를 누르고 있으면(bRetryPressWhileHeld) 캔슬 창이 열리는 순간 다음 차지가 시작된다.
	 */
	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;
	virtual bool CheckCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;
	virtual bool IsPressRetryBlocked(const UAbilitySystemComponent& ASC) const override;
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	/** Holding longer than this (seconds) charges instead of a heavy combo step. */
	UPROPERTY(EditDefaultsOnly, Category="Heavy", meta=(ClampMin=0.05, Units="s"))
	float HoldThreshold = 0.3f;

	/**
	 * 켜면 누르는 순간 차지를 시작한다(HoldThreshold를 기다리지 않는다). 짧게 눌렀다 떼도 강공격 콤보 대신
	 * 모은 만큼(거의 0)의 가장 약한 해방 공격이 나간다. 앞 공격이 캔슬 창 전이라 바로 모으지 못한 채 떼면
	 * TapBufferTime 동안 다시 보고, 모을 수 있게 되는 순간 모으기 없이 바로 해방한다(끝내 안 되면 아무것도 안 나감).
	 * 끄면 예전처럼 짧게 누르면 강공격 콤보(HeavyAbilityTag), 길게 누르면 차지. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Heavy")
	bool bChargeOnPress = false;

	/** Tag of the heavy combo step abilities. */
	UPROPERTY(EditDefaultsOnly, Category="Heavy", meta=(Categories="Ability"))
	FGameplayTag HeavyAbilityTag;

	/** How long a tap keeps trying to start the next heavy step while the current attack is still swinging. */
	UPROPERTY(EditDefaultsOnly, Category="Heavy", meta=(ClampMin=0, Units="s"))
	float TapBufferTime = 0.35f;

	/**
	 * HoldThreshold가 지났는데 아직 차지를 시작할 수 없으면(앞 공격이 캔슬 창 전이거나 가드·퀵스텝 중)
	 * 누르고 있는 동안 0.05초마다 다시 보고, 되는 순간 차지를 시작한다. 이 시간이 지나도 안 되면 그만둔다.
	 * 기다리는 동안 키를 떼면 아무것도 하지 않는다(탭 강공격도 나가지 않는다). 0이면 예전처럼 한 번만 본다. 바뀔 수 있는 값.
	 * 1초 → 2초: 4타는 캔슬 창이 늦게 열려 한손 4타 중에 누른 차지가 1.02초 기다리고 0.1~0.3초 차이로 놓쳤다.
	 * 양손 4타는 더 느려서 시작하자마자 누르면 1.6~1.7초쯤 기다려야 한다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Heavy", meta=(ClampMin=0, Units="s"))
	float ChargeWaitTime = 2.f;

	UPROPERTY(EditDefaultsOnly, Category="Charge")
	TObjectPtr<UAnimMontage> ChargeStartMontage;

	/** Repeated while the key is held. */
	UPROPERTY(EditDefaultsOnly, Category="Charge")
	TObjectPtr<UAnimMontage> ChargeLoopMontage;

	UPROPERTY(EditDefaultsOnly, Category="Charge")
	TObjectPtr<UAnimMontage> ChargeReleaseMontage;

	/** 한손 스탠스 차지 시작·반복 몽타주(한손으로 칼을 든 채 모으기). 비우면 ChargeStartMontage·ChargeLoopMontage를 같이 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Charge")
	TObjectPtr<UAnimMontage> OneHandedChargeStartMontage;

	UPROPERTY(EditDefaultsOnly, Category="Charge")
	TObjectPtr<UAnimMontage> OneHandedChargeLoopMontage;

	/** 한손 스탠스 해방 몽타주. 비우면 ChargeReleaseMontage(양손 모션)를 두 스탠스가 같이 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Charge")
	TObjectPtr<UAnimMontage> OneHandedChargeReleaseMontage;

	/**
	 * 한손 해방 후보(비교용). 모션 전시 맵의 한손 나이트에 액터 태그 'ChargeReleaseVariant=N'이 붙어 있으면 N번째를 쓴다.
	 * 게임 캐릭터에는 이 태그가 없어서 영향이 없다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge")
	TArray<TObjectPtr<UAnimMontage>> OneHandedChargeReleaseVariants;

	/** Hits during the start / loop montages. */
	UPROPERTY(EditDefaultsOnly, Category="Charge")
	FknightMeleeHitParams LoopHitParams;

	/** Hits of the release montage at no charge; motion value and poise damage scale up with the charge time. */
	UPROPERTY(EditDefaultsOnly, Category="Charge")
	FknightMeleeHitParams ReleaseHitParams;

	/** Charge time (seconds, counted from the start of the charge) that reaches MaxChargeMultiplier. */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin=0.1, Units="s"))
	float MaxChargeTime = 2.f;

	/**
	 * 켜면 풀차지까지 걸리는 시간 = MaxChargeTime ÷ 스탠스 공격 속도(ASC 스탠스 보정 AttackSpeedScale).
	 * 한손(1.1) 약 1.82초, 양손(0.92) 약 2.17초. 차지는 버튼 시간이라 한손이 빨라도 이득이 없고 양손 배율만 남던 것을 맞춘다.
	 * 행동 속도(ActionSpeed)·공격 배속(AttackAnimationSpeed)은 여전히 따르지 않는다. 끄면 두 스탠스 모두 MaxChargeTime. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge")
	bool bScaleChargeTimeByStance = true;

	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin=1))
	float MaxChargeMultiplier = 2.f;

	/**
	 * 풀차지(MaxChargeTime) 때의 계수·그로기. 0보다 크면 MaxChargeMultiplier 대신
	 * ReleaseHitParams 값(기본 55/25)에서 이 값까지 차지 시간에 따라 오른다(풀차지 120/60). 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin=0))
	float FullChargeMotionValue = 120.f;

	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin=0))
	float FullChargePoiseDamage = 60.f;

	/**
	 * (2026-11-03 팀 피드백 '공격 무게에 따라 역경직 차등') 풀차지 때의 역경직(초). 0보다 크면 ReleaseHitParams.HitStopDuration
	 * (차지 없음, 기본 0.14)에서 이 값까지 차지 시간에 따라 오른다. 전에는 차지량과 상관없이 0.2초라 풀차지가 강공격 4타(0.22)보다
	 * 짧았다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin=0, Units="s"))
	float FullChargeHitStopDuration = 0.26f;

	/**
	 * (2026-11-03) 풀차지 해방의 카메라 킥 세기. 차지 없음(CameraKickScale)에서 이 값까지 차지량에 따라 오른다.
	 * 0이면 차지량과 상관없이 CameraKickScale. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin=0, ClampMax=3))
	float FullChargeCameraKickScale = 1.6f;

	virtual float GetCameraKickScale() const override;

	/**
	 * 차지 행동 에너지. 모으는 동안 MaxChargeTime에 걸쳐 ChargeStaminaCost만큼 조금씩 쓰고(풀차지면 25),
	 * 해방(돌진)할 때 ReleaseStaminaCost를 더 쓴다(풀차지 합 40). 0보다 많아야 모으기 시작하고, 시작한 뒤에는 모자라도
	 * 끝까지 쓴다(가불). 이 어빌리티의 StaminaCost(시작할 때 한 번)는 쓰지 않는다(0). 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Cost", meta=(ClampMin=0))
	float ChargeStaminaCost = 25.f;

	UPROPERTY(EditDefaultsOnly, Category="Charge|Cost", meta=(ClampMin=0))
	float ReleaseStaminaCost = 15.f;

	/** 해방 후딜을 이동으로 끊을 때 해방 모션이 빠지는 시간(일반 공격의 RecoveryCancelBlendOut과 같은 값). */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin=0, Units="s"))
	float ReleaseMoveCancelBlendOut = 0.25f;

	/**
	 * 해방 후딜을 이동으로 끊을 때, 빠지는 해방 모션의 루트 모션을 끈다(일반 공격의 bMoveCancelDropsRootMotion과 같음).
	 * 끄지 않으면 블렌드 아웃 동안 루트 모션이 이동 입력을 덮어 멈칫했다가 걷는다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge")
	bool bReleaseMoveCancelDropsRootMotion = true;

	/** Warp target of the release montage, set when the button is released. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Motion Warping")
	FName WarpTargetName = TEXT("AttackTarget");

	UPROPERTY(EditDefaultsOnly, Category="Charge|Motion Warping", meta=(ClampMin=0, Units="cm"))
	float MaxWarpDistance = 400.f;

	/** The warp stops this far in front of the target's surface (or part point), so the blade lands instead of the body. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Motion Warping", meta=(ClampMin=0, Units="cm"))
	float WarpStopDistance = 150.f;

	/** Without a lock, steer into the closest enemy in the attack direction. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Motion Warping")
	bool bUseSoftTarget = true;

	UPROPERTY(EditDefaultsOnly, Category="Charge|Motion Warping", meta=(ClampMin=0, Units="cm", EditCondition="bUseSoftTarget"))
	float SoftTargetRange = 500.f;

	UPROPERTY(EditDefaultsOnly, Category="Charge|Motion Warping", meta=(ClampMin=1, ClampMax=180, Units="deg", EditCondition="bUseSoftTarget"))
	float SoftTargetAngle = 75.f;

	/**
	 * 락온 중 해방 돌진 최대 거리. 차지량에 따라 MaxWarpDistance(4m)에서 이 값까지 늘어난다(풀차지 7m).
	 * 락온 없이 유도로 잡은 대상은 MaxWarpDistance 그대로. 바뀔 수 있는 값.
	 * 7m → 10m. 돌진은 해방 몽타주의 워프 구간(휘두르기 직전) 안에 끝나야 해서,
	 * 양손 풀차지 약 0.43초·한손 약 0.36초 안에 10m를 간다(7m일 때보다 1.5배쯤 빠름).
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Motion Warping", meta=(ClampMin=0, Units="cm"))
	float LockOnFullChargeWarpDistance = 1000.f;

	/**
	 * 해방 돌진 속도. 돌진 시간 = 거리 / 이 값(최소 0.25초, 휘두르기 직전까지만).
	 * 1600 = 4m를 0.25초에 가던 이전 속도. 7m 돌진이 순간 이동처럼 보이지 않게 거리만큼 시간을 늘린다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Motion Warping", meta=(ClampMin=100, Units="cm/s"))
	float ReleaseLungeSpeed = 1600.f;

	/**
	 * 약간의 유도: 해방 돌진 중 대상의 지금 위치를 따라간다(휘두르기 직전까지, 돌진 최대 거리 안).
	 * 패링 반격 돌진(MeleeAttack bWarpToParriedAttacker)과 같은 방식.
	 * 기본은 끔: 해방 순간에 정한 방향·지점으로만 날아가고, 날아가는 동안 방향이 바뀌지 않는다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Motion Warping")
	bool bTrackTargetDuringLunge = false;

	/**
	 * 해방하는 동안 매 프레임 가는 길의 몬스터 메시 바디(꼬리·다리 등)를 쓸어 보고, 닿기 전에 앞으로 가는 것을 멈춘다.
	 * - 락온 돌진(코드 이동): 바디 표면에서 WarpStopDistance 앞에서 돌진을 끝낸다.
	 * - 해방 모션의 루트 이동(한손 04·양손 해방은 약 5.5m): 바디 표면에서 ReleaseBodyStopGap 앞까지만 간다.
	 * 큰 몬스터의 메시 바디는 플레이어 캡슐을 막지 않아, 해방 순간 뒤 다가온 잔향 꼬리를 뚫고 지나가 꼬리 너머에서 휘둘렀다.
	 * 해방 순간 한 번 재는 비락온 멈춤(ReleaseBodyStopGap)과 달리 움직이는 꼬리를 따라 매 프레임 잰다.
	 * 끄면 예전처럼 해방 순간에 정한 거리만큼 그대로 간다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Motion Warping")
	bool bStopReleaseAtBodies = true;

	/**
	 * 풀차지 해방 모션 배속. 차지량에 따라 1에서 이 값까지 오른다(행동 속도에 곱함).
	 * 해방 모션·돌진·캔슬 창이 모두 그만큼 빨라진다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Release", meta=(ClampMin=0.5, ClampMax=2))
	float FullChargeReleaseRate = 1.4f;

	/**
	 * 해방 슈퍼아머: 해방 순간 차지량(0~1)이 이 값 이상이면 돌진하는 동안 State.SuperArmor를 붙인다(작은 피격 경직이 안 나옴,
	 * 피해·그로기 피해는 그대로). 1이면 풀차지일 때만, 1보다 크면 끔. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Release", meta=(ClampMin=0))
	float ReleaseSuperArmorMinCharge = 0.5f;

	/**
	 * 락온이 아닐 때 해방 돌진 거리(cm, 해방 모션 전체 루트 이동). 차지량에 따라 Min(바로 해방)에서 FullCharge(풀차지)까지.
	 * 해방 애니메이션 원래 이동(약 5.6m)에 대한 비율로 루트 모션 이동 배율(AnimRootMotionTranslationScale)을 정한다.
	 * 락온 중에는 MaxWarpDistance ~ LockOnFullChargeWarpDistance 규칙(대상 앞까지)을 그대로 쓴다. FullCharge를 0으로 하면 끔(원래 거리). 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Release", meta=(ClampMin=0, Units="cm"))
	float UnlockedReleaseMinTravel = 350.f;

	UPROPERTY(EditDefaultsOnly, Category="Charge|Release", meta=(ClampMin=0, Units="cm"))
	float UnlockedReleaseFullChargeTravel = 700.f;

	/**
	 * 락온 없는 해방 돌진이 앞에 있는 적 몸(캡슐·메시)에서 멈추는 간격(cm). 해방 순간 정면으로 플레이어 캡슐을 쓸어
	 * 적 몸까지 거리를 재고, 돌진 거리를 (그 거리 - 이 값)으로 줄인다. 몸 안으로 파고들었다가 공격 뒤 밀려 나오던 문제. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Release", meta=(ClampMin=0, Units="cm"))
	float ReleaseBodyStopGap = 30.f;

	/**
	 * 해방 슈퍼아머를 떼는 해방 몽타주 위치(초, 몽타주 기준). 0이면 휘두르기 판정(MeleeTrace)이 끝나는 위치
	 * = 칼을 내려찍고 멈춘 자세가 시작되는 때(지금 몽타주 0.65초). 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Release", meta=(ClampMin=0, Units="s"))
	float ReleaseSuperArmorEndTime = 0.f;

	/** 해방 돌진하는 동안 락온 돌진과 같은 잔상을 남긴다. 대상 1m(InRangeDistance) 안이면 남기지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Ghost Trail")
	bool bReleaseGhostTrail = true;

	/**
	 * 공격 전체에 잔상: 켜면 돌진할 때만이 아니라 해방 시작부터 휘두르기 판정이 끝날 때까지 잔상을 남긴다.
	 * 락온·돌진이 없어도, 대상 가까이 가도 끊지 않는다. 끄면 위 설명대로 돌진하는 동안만. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Ghost Trail", meta=(EditCondition="bReleaseGhostTrail"))
	bool bReleaseGhostTrailWholeSwing = true;

	UPROPERTY(EditDefaultsOnly, Category="Charge|Ghost Trail", meta=(EditCondition="bReleaseGhostTrail"))
	FknightGhostTrailSettings ReleaseGhostTrailSettings;

	/** 차지 중 기류·검신 발광·풀차지 섬광 및 해방 시 지면 균열 이펙트를 켤지 여부. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects")
	bool bPlayChargeEffects = true;

	/** 차지 홀드 중 발밑에서 소용돌이치는 기류 이펙트 (비우면 NS_Monster_WindStreak). */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(EditCondition="bPlayChargeEffects"))
	TObjectPtr<UNiagaraSystem> ChargeAuraEffect;

	/** 한손 스탠스 차지 중 검신에 감기는 푸른 에너지 이펙트(BP: NS_Sword_Scifi). 비우면 없음. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(EditCondition="bPlayChargeEffects"))
	TObjectPtr<UNiagaraSystem> OneHandedChargeSwordEffect;

	/** 양손 스탠스 차지 중 검신에 타오르는 화염 이펙트(BP: NS_Sword_Fire). 비우면 없음. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(EditCondition="bPlayChargeEffects"))
	TObjectPtr<UNiagaraSystem> TwoHandedChargeSwordEffect;

	/**
	 * 검신 이펙트를 붙일 칼날의 시작·끝 소켓(무기 메시). 팩 검신 이펙트는 붙인 점을 가운데로 User.SwordLength 길이의 원기둥에서 나와서,
	 * 무기 원점(손잡이)에 붙이면 손잡이 아래로 반이 내려가고 칼끝까지 닿지 않는다. 두 소켓이 있으면 그 가운데에 칼날 방향으로 붙이고 길이를 칼날 길이로 맞춘다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(EditCondition="bPlayChargeEffects"))
	FName ChargeSwordStartSocket = TEXT("weapon_start");

	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(EditCondition="bPlayChargeEffects"))
	FName ChargeSwordEndSocket = TEXT("weapon_end");

	/** 검신 이펙트 길이 = 칼날 길이 x 이 값(User.SwordLength). 1보다 크면 칼끝·손잡이 밖으로 조금 넘친다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(EditCondition="bPlayChargeEffects", ClampMin=0.1))
	float ChargeSwordLengthScale = 1.f;

	/**
	 * 스탠스별로 검신 이펙트를 칼날 가운데에 붙일지(끄면 예전처럼 무기 원점=손잡이에, 길이는 이펙트 기본값).
	 * 양손 불꽃(NS_Sword_Fire)은 생긴 자리에 머물러서 칼날 가운데에 붙여야 맞고(켬),
	 * 한손 번개(NS_Sword_Scifi)는 입자가 칼끝 쪽으로 날아올라서 손잡이에 붙여야 칼에 맞는다(끔).
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(EditCondition="bPlayChargeEffects"))
	bool bOneHandedChargeSwordOnBlade = false;

	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(EditCondition="bPlayChargeEffects"))
	bool bTwoHandedChargeSwordOnBlade = true;

	// ---- 차지 이펙트 꾸밈 ①~⑤. 전시 나이트는 액터 태그 'ShowcaseChargeFx=1234'(켤 번호)로 아래 켬/끔을 덮어쓴다. ----

	/** ① 모을수록 검신·몸 오라 이펙트가 굵고 많아지고, 풀차지 순간 한 번 확 커지며 하얗게 달아오른다. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(EditCondition="bPlayChargeEffects"))
	bool bChargeFxGrow = true;

	/** ① 이펙트의 생성 수(SpawnRate·Spawn Count 이름의 값) 배율: 차지 시작 → 풀차지. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(EditCondition="bChargeFxGrow"))
	FVector2D ChargeFxSpawnScale = FVector2D(0.3f, 1.f);

	/** ① 이펙트 크기(Size 이름의 값) 배율: 차지 시작 → 풀차지. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(EditCondition="bChargeFxGrow"))
	FVector2D ChargeFxSizeScale = FVector2D(0.7f, 1.f);

	/** ① 몸 오라의 생성 수·크기 배율: 차지 시작 → 풀차지. 오라는 차지 시작부터 보이게 검신보다 덜 줄인다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(EditCondition="bChargeFxGrow"))
	FVector2D ChargeFxAuraScale = FVector2D(0.8f, 1.f);

	/** ① 커지는 빠르기. 1이면 고르게, 1보다 작으면 초반에 빨리 늘고 후반에 천천히 는다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(EditCondition="bChargeFxGrow", ClampMin=0.05))
	float ChargeFxGrowExponent = 0.7f;

	/** ① 풀차지 순간 한 번 더 커지는 배율과 그 뒤 풀차지 크기로 돌아오는 시간(초). */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(EditCondition="bChargeFxGrow", ClampMin=1))
	float ChargeFxFullFlareScale = 1.25f;

	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(EditCondition="bChargeFxGrow", ClampMin=0.01, Units="s"))
	float ChargeFxFullFlareTime = 0.35f;

	/** ① 풀차지 때 이펙트 색(Color)을 흰색 쪽으로 섞는 정도(0~1). 달아오른 느낌. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(EditCondition="bChargeFxGrow", ClampMin=0, ClampMax=1))
	float ChargeFxFullWhiten = 0.15f;

	/** ② 차지 중 몸 오라를 스탠스 테마의 Aura로(끄면 ChargeAuraEffect 기류). */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(EditCondition="bPlayChargeEffects"))
	bool bChargeFxThemeAura = true;

	/** ② 테마 몸 오라 크기 배율(팩 오라는 사람 크기 기준이라 거대 기계에 맞춘다). 한손·양손 모두 이 값. 1.5에서 살짝 키움(팀 피드백). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(EditCondition="bChargeFxThemeAura", ClampMin=0.1))
	float ChargeThemeAuraScale = 1.7f;

	/**
	 * 몸 오라 바닥 맞춤: 오라는 발밑에 바닥 높이로 퍼져서, 경사의 높은 쪽이나 턱에서는 땅속에 묻힌다.
	 * 차지 중(0.05초마다) 발밑 가운데와 반지름(ChargeAuraGroundProbeRadius) 둘레 8곳의 바닥을 재서,
	 * 발밑 경사만큼 오라를 기울이고(최대 ChargeAuraMaxGroundTilt도), 그래도 묻히는 만큼(턱) 위로 올린다(최대 ChargeAuraMaxGroundLift).
	 * 반지름은 커진 오라가 바닥에 닿는 넓이쯤. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(ClampMin=0, Units="cm"))
	float ChargeAuraGroundProbeRadius = 150.f;

	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(ClampMin=0, ClampMax=60, Units="deg"))
	float ChargeAuraMaxGroundTilt = 30.f;

	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(ClampMin=0, Units="cm"))
	float ChargeAuraMaxGroundLift = 60.f;

	/** 바닥 맞춤이 따라가는 빠르기(클수록 바로 붙는다). 움직이며 모을 때 오라가 튀지 않게 부드럽게 따라간다. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(ClampMin=0))
	float ChargeAuraGroundFollowSpeed = 12.f;

	/** ③ 해방 휘두르기 궤적과 첫 타격 이펙트를 스탠스 테마로. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(EditCondition="bPlayChargeEffects"))
	bool bChargeFxThemeRelease = true;

	/** ③ 해방 타격 이펙트 크기 배율. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(EditCondition="bChargeFxThemeRelease", ClampMin=0.1))
	float ChargeReleaseHitScale = 1.5f;

	/** ④ 기계 열기: 차지 중 팔꿈치·등에서 열기가 새어 나오고(모을수록 커짐), 풀차지 때 증기가 한 번 뿜어진다. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(EditCondition="bPlayChargeEffects"))
	bool bChargeFxMechVents = false;

	/** ④ 열기 이펙트(비우면 NS_Knight_Thruster)와 붙일 캐릭터 소켓. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(EditCondition="bChargeFxMechVents"))
	TObjectPtr<UNiagaraSystem> ChargeVentEffect;

	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(EditCondition="bChargeFxMechVents"))
	TArray<FName> ChargeVentSockets = { TEXT("lowerarm_l"), TEXT("lowerarm_r"), TEXT("spine_05") };

	/** ④ 열기 크기: 차지 시작 → 풀차지. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(EditCondition="bChargeFxMechVents"))
	FVector2D ChargeVentScale = FVector2D(0.1f, 0.3f);

	/** ④ 풀차지 증기(비우면 NS_Knight_SlamDust)와 크기. 열기 소켓마다 한 번. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(EditCondition="bChargeFxMechVents"))
	TObjectPtr<UNiagaraSystem> FullChargeSteamEffect;

	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(EditCondition="bChargeFxMechVents", ClampMin=0))
	float FullChargeSteamScale = 0.35f;

	/** ⑤ 다른 테마 쓰기(아래 Alt 테마: 양손 어둠, 한손은 번개 그대로). */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style", meta=(EditCondition="bPlayChargeEffects"))
	bool bChargeFxAltTheme = true;

	/** 스탠스 기본 테마(②③에서 씀. 검신은 비워 두면 위 스탠스 기본 검신). 비운 칸은 C++ 기본 경로를 쓴다(한손 Scifi·양손 Fire). */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style")
	FknightChargeFxTheme OneHandedChargeTheme;

	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style")
	FknightChargeFxTheme TwoHandedChargeTheme;

	/** ⑤ 다른 테마. 비운 칸은 C++ 기본 경로를 쓴다(한손 Scifi·양손 Dark). */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style")
	FknightChargeFxTheme OneHandedAltChargeTheme;

	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects|Style")
	FknightChargeFxTheme TwoHandedAltChargeTheme;

	/** 최대 차지(MaxChargeTime) 도달 순간 검에서 터지는 풀차지 완료 스파크(BP: NS_Knight_ParrySpark). 비우면 없음. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(EditCondition="bPlayChargeEffects"))
	TObjectPtr<UNiagaraSystem> FullChargeBurstEffect;

	/** 풀차지 완료 스파크의 값 배율(이름 → 배율, User. 없이). 예: Spawn Count_Spark 0.4 = 불꽃 수를 0.4배로. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(EditCondition="bPlayChargeEffects"))
	TMap<FName, float> FullChargeBurstParamScale;

	/**
	 * 최대 차지 순간 검 주변이 일렁이는 굴절 이펙트 (비우면 NS_Hit_Distortion_Once).
	 * 전에는 칸 없이 코드에서 경로로 불렀다. 칸에 넣어 두면 맵과 함께 미리 읽히고 패키징에도 들어간다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(EditCondition="bPlayChargeEffects"))
	TObjectPtr<UNiagaraSystem> FullChargeDistortionEffect;

	/** 차지 해방 타격이 지면을 때릴 때 생성되는 바닥 균열 이펙트(BP: NS_Hit_GroundCrack). 비우면 없음. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(EditCondition="bPlayChargeEffects"))
	TObjectPtr<UNiagaraSystem> ReleaseGroundCrackEffect;

	/** 풀차지 또는 양손 차지 해방 시 추가로 터지는 대지 균열/파열 이펙트(BP: NS_Hit_GroundRift). 비우면 없음. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(EditCondition="bPlayChargeEffects"))
	TObjectPtr<UNiagaraSystem> ReleaseGroundRiftEffect;

	/** 차지 해방 타격 시 지면에서 피어오르는 흙먼지 이펙트(BP: NS_Knight_SlamDust). 비우면 없음. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(EditCondition="bPlayChargeEffects"))
	TObjectPtr<UNiagaraSystem> ReleaseGroundDustEffect;

	/**
	 * 해방 내려찍기 흙먼지 크기 배율. 차지량에 따른 크기(0.85 → 1.35)에 곱한다. 흙먼지는 GA에서 NS_Knight_SlamDust(플레이어 내려찍기용).
	 * 슈퍼아머 해방이면 SuperArmorImpactScale을 더 곱한다. 물 위에서는 흙먼지 대신 물보라. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(EditCondition="bPlayChargeEffects", ClampMin=0))
	float ReleaseGroundDustScale = 1.f;

	/** 물 위 해방 내려찍기 물보라(비우면 착지 물보라 NS_Knight_WaterDust). 흙먼지 대신 나온다. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(EditCondition="bPlayChargeEffects"))
	TObjectPtr<UNiagaraSystem> ReleaseWaterSplashEffect;

	/** 물보라 크기: X = 바로 해방, Y = 풀차지. 슈퍼아머 해방이면 SuperArmorImpactScale을 더 곱한다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(EditCondition="bPlayChargeEffects"))
	FVector2D ReleaseWaterSplashScale = FVector2D(1.6f, 2.4f);

	/** 물보라와 같이 퍼지는 물결 반지름(cm)·깊이. 착지 물결(300·25)보다 크게. 0이면 끔. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(EditCondition="bPlayChargeEffects", ClampMin=0, Units="cm"))
	float ReleaseWaterRippleRadius = 450.f;

	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(EditCondition="bPlayChargeEffects", ClampMin=0))
	float ReleaseWaterRippleDepth = 35.f;

	/**
	 * 해방 슈퍼아머 동안 몸(캐릭터 메시·장착 파츠·무기)에 겹쳐 그리는 빛남 머티리얼(비우면 M_Knight_SuperArmorOverlay, 금색 외곽광).
	 * 이미 다른 겹치기 머티리얼이 있는 메시(파괴된 부위의 그을림)는 건드리지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects")
	TObjectPtr<UMaterialInterface> SuperArmorOverlayMaterial;

	/**
	 * 슈퍼아머가 붙은 해방의 내려찍기 이펙트 크기 배율(균열·갈라짐·흙먼지). 슈퍼아머 해방은 갈라짐이 늘 나오고
	 * 바닥에 충격 왜곡(FullChargeDistortionEffect)이 더해진다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(ClampMin=1))
	float SuperArmorImpactScale = 1.3f;

	/**
	 * 차지 해방 몽타주의 MeleeTrace 판정 구간(시작~끝) 중 지면 균열 이펙트가 터질 진행 비율(0 = 휘두르기 시작, 0.8 = 베기 끝 무렵 지면 타격 순간, 1 = 판정 종료).
	 * 몽타주 재생 위치(Montage_GetPosition)를 직접 추적하므로 기갑 타이밍(Lock 멈춤)·히트스탑·슬로모션과 100% 동기화된다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(ClampMin=0.0, ClampMax=1.0, EditCondition="bPlayChargeEffects"))
	float ReleaseGroundCrackSwingProgress = 0.8f;

	/** 몽타주에 MeleeTrace 노티파이가 없을 때 사용할 폴백 몽타주 위치(초). */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Effects", meta=(ClampMin=0.02, Units="s", EditCondition="bPlayChargeEffects"))
	float ReleaseGroundCrackDelay = 0.60f;

	/**
	 * (2026-10-28) 차지 유지 루프 사운드. 차지 시작 후 ChargeLoopSoundDelay 뒤부터 페이드 인으로 깔리고, 해방·취소하면 페이드 아웃.
	 * 차지 시작 소리는 AM_Knight_Charge_Start 몽타주 노티파이가 낸다(터빈 가속음이 끝날 무렵 루프가 이어 받는다). 비우면 없다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Sound")
	TObjectPtr<USoundBase> ChargeLoopSound;

	UPROPERTY(EditDefaultsOnly, Category="Charge|Sound", meta=(ClampMin=0, Units="s"))
	float ChargeLoopSoundDelay = 0.7f;

	UPROPERTY(EditDefaultsOnly, Category="Charge|Sound", meta=(ClampMin=0, Units="s"))
	float ChargeLoopFadeIn = 0.3f;

	UPROPERTY(EditDefaultsOnly, Category="Charge|Sound", meta=(ClampMin=0, Units="s"))
	float ChargeLoopFadeOut = 0.15f;

	UPROPERTY(EditDefaultsOnly, Category="Charge|Sound", meta=(ClampMin=0))
	float ChargeLoopVolume = 0.8f;

	/** (2026-10-28) 최대 차지(MaxChargeTime) 도달 순간 사운드. 비우면 없다. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Sound")
	TObjectPtr<USoundBase> ChargeFullSound;

private:
	UFUNCTION()
	void OnReleased(float TimeHeld);

	UFUNCTION()
	void OnHoldThreshold();

	UFUNCTION()
	void OnChargeStartFinished();

	UFUNCTION()
	void OnChargeLoopFinished();

	UFUNCTION()
	void OnReleaseFinished();

	UFUNCTION()
	void OnMeleeHitEvent(FGameplayEventData Payload);

	void TryHeavyStep();
	/** 누르고 있는 동안 차지를 시작할 수 있는지 다시 본다(ChargeWaitTime까지). */
	void TryStartChargeWhileHeld();
	bool CanStartCharge() const;
	/** 차지·해방 비용이 있을 때 부스트 게이지가 과열(0 이하) 상태가 아닌지 확인한다. */
	bool HasEnoughBoostToCharge(const UAbilitySystemComponent* ASC) const;
	/** 이번 차지의 풀차지 시간(MaxChargeTime, 켜져 있으면 스탠스 공격 속도로 나눔). 모으는 동안은 스탠스를 바꿀 수 없다(State.Charging). */
	float GetStanceMaxChargeTime() const;
	void StartCharge();
	void UpdateChargeHaptics();
	void StopChargeHaptics();
	void StartChargeEffects();
	void StopChargeEffects();
	/** (2026-10-28) 차지 유지 루프 사운드. StopChargeEffects가 함께 끈다. */
	void StartChargeLoopSound();
	void StopChargeLoopSound();
	void OnFullChargeReached();
	void CheckReleaseGroundCrackTiming();
	/** 해방 슈퍼아머: 붙이기(끝 위치 계산·감시 시작), 끝 위치를 지나면 떼기, 떼기(끊기거나 끝날 때도). */
	void StartReleaseSuperArmor();
	void CheckReleaseSuperArmorEnd();
	void StopReleaseSuperArmor();
	void SpawnReleaseGroundCrack();
	void PlayLoop();
	void PlayMontage(UAnimMontage* Montage, FName TaskName, bool bLoopOnEnd);
	void Finish(bool bWasCancelled);
	/** 모으는 동안 행동 에너지를 조금씩 쓴다(ChargeStaminaCost를 MaxChargeTime에 걸쳐). */
	void TickChargeStamina();
	/** 해방 후딜: 캔슬 창이 열리고 후딜이 지난 뒤 새로 누른 이동 입력이면 해방 모션을 끊는다(일반 공격과 같은 규칙). */
	void CheckReleaseMoveCancel();

	// WaitingCharge: HoldThreshold는 지났는데 아직 차지를 시작할 수 없어 기다리는 중.
	enum class EPhase : uint8 { Deciding, TapBuffer, WaitingCharge, Charging, Releasing };
	EPhase Phase = EPhase::Deciding;
	FknightMeleeHitParams ActiveHitParams;
	double ChargeStartTime = 0.0;
	double TapDeadline = 0.0;
	double ChargeWaitStartTime = 0.0;
	FTimerHandle ChargeWaitTimer;
	FTimerHandle ChargeHapticTimer;
	TWeakObjectPtr<APlayerController> ChargeHapticController;
	TWeakObjectPtr<UForceFeedbackEffect> ChargeHoldEffect;
	float LastReleaseChargeAlpha = 0.f;
	/** 이번 해방 모션 배속(차지량에 따라 1 ~ FullChargeReleaseRate). 행동 속도에 곱한다. */
	float ReleaseRateScale = 1.f;
	float ReleaseCrackTargetPosition = 0.60f;
	bool bReleased = false;
	bool bChargeStateApplied = false;
	FTimerHandle TapTimer;
	FTimerHandle FullChargeTimer;
	FTimerHandle ChargeLoopSoundTimer;
	FTimerHandle GroundCrackTimer;

	// 차지 행동 에너지·해방 후딜.
	FTimerHandle ChargeStaminaTimer;
	FTimerHandle ReleaseMoveCancelTimer;
	/** 해방 돌진 잔상을 돌진이 시작될 때 켜는 타이머. */
	FTimerHandle ReleaseGhostTimer;
	FTimerHandle ReleaseSuperArmorTimer;
	/** 이번 해방에서 슈퍼아머를 붙였는지, 뗄 몽타주 위치(초). */
	bool bReleaseSuperArmorApplied = false;
	/** 이번 해방이 슈퍼아머 해방인지(내려찍기 이펙트를 키울지). 슈퍼아머는 균열보다 먼저 떨어질 수 있어서 따로 둔다. */
	bool bReleaseWasArmored = false;
	/** 슈퍼아머 빛남을 입힌 메시들(뗄 때 우리 머티리얼일 때만 지운다). */
	TArray<TWeakObjectPtr<UMeshComponent>> SuperArmorOverlayMeshes;
	TWeakObjectPtr<UMaterialInterface> AppliedSuperArmorOverlay;
	/** 비락온 해방 돌진 거리 때문에 루트 모션 이동 배율을 바꿨는지(끝날 때 1로 되돌림). */
	bool bReleaseRootMotionScaled = false;
	/** 해방 루트 이동을 바디 앞에서 멈추는 함수를 이동 컴포넌트(ProcessRootMotionPostConvertToWorld)에 걸었는지(끝날 때 뗌). */
	bool bReleaseBodyStopBound = false;
	/** bStopReleaseAtBodies: 해방 몽타주가 도는 동안 루트 이동을 매 프레임 바디 앞에서 자른다. */
	void BindReleaseBodyStop();
	void UnbindReleaseBodyStop();
	/** 이번 해방에 쓰는 몽타주(스탠스·전시 후보에 따라 PickReleaseMontage가 고름). */
	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> ActiveReleaseMontage;
	/** 스탠스에 맞는 해방 몽타주: 한손이면 (전시 후보 →) OneHandedChargeReleaseMontage → ChargeReleaseMontage. */
	UAnimMontage* PickReleaseMontage() const;
	/** 지금 한손 스탠스면 OneHanded(비어 있지 않을 때), 아니면 TwoHanded. 차지 시작·반복에 쓴다. */
	UAnimMontage* PickStanceMontage(UAnimMontage* TwoHanded, UAnimMontage* OneHanded) const;
	float ReleaseSuperArmorEndPosition = 0.f;
	double LastChargeStaminaTime = 0.0;
	float ChargeStaminaSpent = 0.f;
	/** 모으는 동안 다른 공격을 막아 둔 상태(해방하면 풀고 일반 공격 규칙에 맡긴다). */
	bool bAttackBlockApplied = false;
	FknightMovePressTracker ReleaseMovePress;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> ActiveChargeAuraFX;

	// 몸 오라 바닥 맞춤의 지금 값(기울기 회전·올린 높이). 부드럽게 따라가려고 둔다.
	FQuat ChargeAuraGroundTilt = FQuat::Identity;
	float ChargeAuraGroundLift = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> ActiveChargeSwordFX;

	// ---- 차지 이펙트 꾸밈 ①~⑤ ----
	/** 이번 차지에서 켤 꾸밈. BP 켬/끔을 쓰고, 전시 나이트는 태그 ShowcaseChargeFx=1234로 덮어쓴다. */
	struct FChargeFxFlags
	{
		bool bGrow = false;
		bool bAura = false;
		bool bRelease = false;
		bool bVents = false;
		bool bAlt = false;
	};
	FChargeFxFlags ResolveChargeFxFlags() const;
	/** 스탠스·⑤에 맞는 테마. 비운 칸은 SlashTrail 팩 기본 경로로 채운 사본. */
	FknightChargeFxTheme GetChargeTheme(bool bTwoHanded, bool bAlt) const;
	/**
	 * 정면으로 플레이어 캡슐을 MaxDistance만큼 쓸어 처음 닿는 적(적대 팀) 몸까지 거리(cm). 이미 겹쳐 있으면 0, 없으면 MaxDistance.
	 * 락온 없는 해방 돌진이 몬스터 몸 안으로 들어가지 않게 거리를 줄일 때 쓴다.
	 */
	float FindUnlockedReleaseBodyDistance(const ACharacter* Character, float MaxDistance) const;
	UMeshComponent* FindWeaponMesh() const;
	/** 무기 메시 칼날(시작~끝 소켓)의 가운데·방향(+Z가 칼날)·길이, 무기 메시 기준. 소켓이 없으면 false. */
	bool GetBladeAttach(const UMeshComponent* WeaponMesh, FVector& OutCenter, FRotator& OutRotation, float& OutLength) const;

	/** ① 이펙트 사용자 값 하나(이름이 SpawnRate·Spawn Count / Size / Color / Brightness인 것)의 기본값. */
	struct FGrowParam
	{
		FName Name;
		uint8 Kind = 0;	// 0 float, 1 int, 2 vec2, 3 vec3, 4 color
		uint8 Role = 0;	// 0 생성 수, 1 크기, 2 색, 3 밝기
		FVector4f Value = FVector4f(0.f, 0.f, 0.f, 0.f);
	};
	/** Boosts(이름 → 배율, 테마의 Sword/AuraParamScale)를 곱한 기본값으로 담는다. */
	static void CacheGrowParams(const UNiagaraSystem* System, const TMap<FName, float>& Boosts, TArray<FGrowParam>& OutParams);
	/** 테마 배율(Boosts)을 이펙트에 한 번 넣는다(①이 꺼져 있어도 커지게). */
	static void ApplyParamBoosts(UNiagaraComponent* Fx, const UNiagaraSystem* System, const TMap<FName, float>& Boosts);
	static void ApplyGrowParams(UNiagaraComponent* Fx, const TArray<FGrowParam>& Params, float SpawnScale, float SizeScale, float Whiten);
	/** ①④ 모으는 동안 차지량에 맞춰 이펙트 크기·수를 바꾼다(0.05초마다). */
	void TickChargeFx();
	/** 몸 오라를 발밑 바닥 경사에 맞춰 기울이고 턱에 묻히지 않게 올린다(ChargeAuraGround*). bSnap이면 바로 그 자리로. */
	void FitChargeAuraToGround(float DeltaTime, bool bSnap);
	/** 테마의 덧붙는 이펙트(FullChargeExtra)를 칼에 붙인다. 이미 있으면 그대로. */
	void StartChargeExtraFx();
	/** 테마의 FullChargeOnlySwordParams를 풀차지 전에는 0으로. */
	void ApplySwordFullOnly(bool bFull);
	/** ③ 해방 궤적을 칼날에 붙이고, 판정이 끝나면 끈다. */
	void StartReleaseThemeFx();
	void CheckReleaseTrailEnd();
	void StopReleaseThemeFx();

	FChargeFxFlags ActiveChargeFx;
	TArray<FGrowParam> SwordGrowParams;
	TArray<FGrowParam> AuraGrowParams;
	TArray<FGrowParam> ExtraGrowParams;
	FTimerHandle ChargeFxTimer;
	FTimerHandle ReleaseTrailTimer;
	double FullChargeFlareStart = -1.0;
	float ReleaseTrailEndPosition = 0.f;
	bool bReleaseHitFxSpawned = false;
	/** 검신 이펙트가 테마의 SwordStartCharge를 기다리는 중인지. */
	bool bChargeSwordPending = false;
	/** 차지 50% 도달 중간 펄스 쉐이크를 이미 재생했는지. */
	bool bMidChargePulseSent = false;

	class AknightPlayerCameraManager* GetLocalCameraManager() const;

	UPROPERTY(Transient)
	FknightChargeFxTheme ActiveChargeTheme;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UNiagaraComponent>> ActiveChargeVentFX;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> ActiveReleaseTrailFX;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> ActiveFullChargeExtraFX;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> ActiveChargeLoopAudio;
};
