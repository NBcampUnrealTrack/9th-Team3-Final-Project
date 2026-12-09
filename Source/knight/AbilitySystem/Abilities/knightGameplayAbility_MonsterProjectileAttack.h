#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
#include "Combat/knightCombatTypes.h"
#include "Monster/knightMonsterSonicProjectile.h"
#include "knightGameplayAbility_MonsterProjectileAttack.generated.h"

class UAbilityTask_Repeat;
class UAnimMontage;
class UGameplayEffect;
class UNiagaraSystem;
class USoundBase;

/**
 * 몬스터가 MuzzleSocket에서 타깃 쪽으로 직선 투사체(AknightMonsterSonicProjectile)를 쏘는 원거리 공격(잔향 초음파 발사).
 * 발동 뒤 FireTime에 첫 발을 쏘고, ShotInterval 간격으로 ShotCount발(분노 중이면 EnragedShotCount발)을 쏜다.
 * 쏠 때마다 그 순간의 타깃 위치를 겨눈다. 쏘기 전까지는 타깃 쪽으로 몸을 돌린다.
 * 마지막 발 뒤 RecoveryTime이 지나면 끝난다.
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_MonsterProjectileAttack : public UknightGameplayAbility_MonsterAttack
{
	GENERATED_BODY()

public:
	UknightGameplayAbility_MonsterProjectileAttack(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	/** 분노 여부에 따라 이번 발사 투사체에 적용할 타격 설정을 반환한다. */
	FknightMeleeHitParams ResolveShotHitParams(bool bEnraged) const;
	float GetEnragedMaxFlinchDuration() const { return EnragedMaxFlinchDuration; }
	float GetShotInterval() const { return ShotInterval; }

protected:
	/** 선택 사항. 연출용으로 재생하며 어빌리티가 끝나면 멈춘다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack")
	TObjectPtr<UAnimMontage> Montage;

	UPROPERTY(EditDefaultsOnly, Category="Attack")
	FknightMeleeHitParams HitParams;
	virtual FknightMeleeHitParams* GetEditableHitParams() override { return &HitParams; }

	/** 발동부터 첫 발까지. 예고 동작 시간이다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile", meta=(ClampMin=0, Units="s"))
	float FireTime = 0.6f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile", meta=(ClampMin=1))
	int32 ShotCount = 1;

	/** State.Monster.Enraged일 때 쏘는 발 수(잔향 공명해방 3연발). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile", meta=(ClampMin=1))
	int32 EnragedShotCount = 1;

	/** State.Monster.Enraged일 때 한 발마다 부채꼴로 함께 쏘는 투사체 수(잔향 공명해방 3갈래). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile", meta=(ClampMin=1))
	int32 EnragedProjectilesPerShot = 1;

	/** EnragedProjectilesPerShot이 2 이상일 때 양 끝 투사체 사이 각도. 가운데 투사체가 타깃을 겨눈다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile", meta=(ClampMin=0, ClampMax=180, Units="deg"))
	float EnragedSpreadAngle = 40.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile", meta=(ClampMin=0, Units="s"))
	float ShotInterval = 0.6f;

	/**
	 * 비우지 않으면 발동부터 이 시각(초)마다 한 발씩 쏜다. FireTime·ShotInterval·ShotCount 대신 쓴다(분노 중에도 같은 수).
	 * 시작·루프·끝을 이어 붙인 몽타주처럼 발사 간격이 일정하지 않을 때 쓴다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile")
	TArray<float> ShotTimes;

	/** 투사체가 나가는 뼈(가슴). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile")
	FName MuzzleSocket = TEXT("spine_02");

	/** MuzzleSocket에서 몬스터 방향 기준으로 더하는 오프셋(X가 정면). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile")
	FVector MuzzleOffset = FVector(200.f, 0.f, 0.f);

	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile", meta=(ClampMin=1, Units="cm/s"))
	float ProjectileSpeed = 3000.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile", meta=(ClampMin=1, Units="cm"))
	float ProjectileRadius = 120.f;

	/** 패링 반사탄이 원래 몬스터에 명중할 때의 기본 그로기. 0이면 반사하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile", meta=(ClampMin=0))
	float ReflectionPoise = 0.f;

	/** 분노 다발의 양 끝 탄 판정 반경. 0이면 기본 반경을 사용한다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile", meta=(ClampMin=0, Units="cm"))
	float EnragedOuterProjectileRadius = 0.f;

	/** 분노 연발 투사체에 맞았을 때 플레이어 약경직(Flinch) 최대 시간(초). 0이면 기본 경직 길이를 사용한다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile", meta=(ClampMin=0, Units="s"))
	float EnragedMaxFlinchDuration = 0.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile", meta=(ClampMin=1, Units="cm"))
	float MaxDistance = 4000.f;

	/** 선택 사항. 없으면 기본 구체가 보인다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile")
	TObjectPtr<UNiagaraSystem> ProjectileEffect;

	/** 선택 사항. State.Monster.Enraged일 때 쏘는 투사체의 외형(잔향 공명해방). 없으면 ProjectileEffect를 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile")
	TObjectPtr<UNiagaraSystem> EnragedProjectileEffect;

	/** 쏠 때마다 MuzzleSocket에서 재생한다(연발이면 발마다). 비우면 소리 없음. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile")
	TObjectPtr<USoundBase> FireSound;

	/** 투사체가 맞거나 막히거나 벽·물에 닿았을 때 남기는 이펙트. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile")
	FknightSonicImpactEffects ImpactEffects;

	/** 마지막 발을 쏠 때까지 타깃 쪽으로 몸을 돌리는 속도(도/초). 낮추면 옆으로 달리는 타깃을 몸이 다 따라가지 못한다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile", meta=(ClampMin=0, Units="deg"))
	float AimTurnRate = 180.f;

	/**
	 * 몸 정면에서 좌우로 이 각도까지만 꺾어 쏜다. 타깃이 그보다 옆에 있으면 이 각도로 쏴서 빗나간다. 180이면 제한 없이 타깃을 겨눈다.
	 * AimTurnRate를 낮춘 공격에서 투사체가 입 옆으로 꺾여 나가지 않게 한다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile", meta=(ClampMin=0, ClampMax=180, Units="deg"))
	float AimMaxYaw = 180.f;

	/** 맞은 플레이어의 소리가 줄었다가 이 시간 동안 돌아온다(잔향 초음파). 가드·패링·회피하면 없다. 0이면 끈다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile", meta=(ClampMin=0, Units="s"))
	float DeafenTime = 0.f;

	/** 선택 사항. 실제로 맞은 대상(가드·패링·회피 제외)에게 추가로 거는 효과(흑관 3연발 브레스 방깎 등). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Projectile")
	TSubclassOf<UGameplayEffect> HitTargetEffect;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Timing", meta=(ClampMin=0, Units="s"))
	float RecoveryTime = 0.8f;

	/** 마지막 발부터 실제 시간으로 회복한다. 플레이어의 반격 시간은 분노 배속으로 줄이지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Timing")
	bool bWorldTimeRecovery = false;

	/** 마지막 발 직후 이어지는 회복 동작. bWorldTimeRecovery에서는 몬스터 배속을 상쇄한다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Timing")
	TObjectPtr<UAnimMontage> RecoveryMontage;

	/** 회복 중 자신의 분노 오라 피해를 멈추고, 마지막 0.9초에는 가루로 재개를 예고한다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Timing")
	bool bSuspendAuraDuringRecovery = false;

	/** 반격 자세를 AI 이동·제자리 회전 몽타주가 덮지 못하게 한다. 발사 중 조준은 유지한다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Timing")
	bool bHoldPositionDuringRecovery = false;

	/** 발사 전 조준 확정 시간(실제 초). 비어 있으면 기존 순간 조준을 유지한다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Timing")
	TArray<float> AimLockLeadTimes;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Timing")
	TArray<float> EnragedAimLockLeadTimes;

	/** 0보다 크면 준비부터 오라를 멈추고, 마지막 발 뒤 이 시간에 재개한다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Timing", meta=(ClampMin=0))
	float AuraResumeAfterLastShot = 0.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Timing", meta=(ClampMin=0))
	float NextAttackMinimumPreparation = 0.f;

	/**
	 * 켜면 발동할 때의 몸 돌리기(StartTurn)가 끝난 뒤에 몽타주와 발사 시간(FireTime)을 시작한다.
	 * 돌면서 발사 모션이 먼저 지나가 버려 플레이어가 반응할 틈이 없어지는 것을 막는다. 최대 대기 시간은 StartTurnMaxTime.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Timing")
	bool bStartAfterTurn = false;

private:
	UFUNCTION()
	void HandleTick(int32 ActionNumber);

	/** 몽타주를 틀고 발사 시간을 0부터 센다. bStartAfterTurn이면 몸 돌리기가 끝난 뒤 부른다. */
	void BeginShots();
	bool bWaitingForTurn = false;

	void Fire();
	void ReleaseAimHold();

	TWeakObjectPtr<UAbilityTask_Repeat> TickTask;
	float Elapsed = 0.f;
	float NextShotTime = 0.f;
	int32 ShotsLeft = 0;
	int32 ShotIndex = 0;
	int32 ProjectilesPerShot = 1;
	/** 발동할 때 분노 여부로 고른 외형. 연발 도중 분노가 바뀌어도 한 번의 공격은 같은 외형으로 쏜다. */
	UPROPERTY()
	TObjectPtr<UNiagaraSystem> ShotEffect;
	float EndTime = 0.f;
	double RecoveryEndsAt = 0.0;
	bool bRecovering = false;
	bool bAuraSuspended = false;
	bool bRecoveryHoldApplied = false;
	bool bAimLocked = false;
	bool bAimHoldApplied = false;
	bool bStartedEnraged = false;
	bool bAimingTagApplied = false;
	FVector LockedAim = FVector::ZeroVector;
};
