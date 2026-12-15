#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemInterface.h"
#include "AbilitySystem/knightAbilitySet.h"
#include "GameFramework/Character.h"
#include "GenericTeamAgentInterface.h"
#include "NativeGameplayTags.h"
#include "Interfaces/CombatInterface.h"
#include "Interfaces/TargetableInterface.h"
#include "knightMonsterCharacterBase.generated.h"

class UAnimSequence;
class UGameplayAbility;
class UAudioComponent;
enum class EknightHitSide : uint8;
class UknightAbilitySystemComponent;
class UknightCoreAttributeSet;
class UknightGameplayAbility_MonsterAttack;
struct FAbilityEndedData;
class UknightHitReactionComponent;
class UknightHitStopComponent;
class UknightMeleeTraceComponent;
class UknightMonsterAttributeSet;
class UknightMonsterDefinition;
class UknightMonsterGuardPushComponent;
class UknightMonsterHoverComponent;
class UknightMonsterAirTurnComponent;
class UknightMonsterMovementComponent;
class UknightMonsterPartComponent;
class UknightMonsterPartShellComponent;
class UknightMonsterEnrageMaterialComponent;
class UknightMonsterFootDustComponent;
class UknightMonsterDownContactComponent;
class UknightMonsterDownRagdollComponent;
class UknightMonsterPushOutComponent;
class UknightMonsterTargetingComponent;
class UMotionWarpingComponent;
class UNiagaraComponent;
struct FGameplayAbilitySpec;
struct FGameplayEventData;
struct FGameplayEffectSpec;
struct FGameplayEffectContextHandle;

class AknightMonsterCharacterBase;

namespace knightMonsterTags
{
	KNIGHT_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_FinalUltimate);
}

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FknightMonsterDefeated, AknightMonsterCharacterBase*, Monster, AActor*, Killer);

UENUM(BlueprintType)
enum class EknightFinalUltimatePhase : uint8
{
	Disabled, Armed, Preparing, Active, ExecutionReady, Executing, Finished
};

/** Preparing requests the intro cut. Active with Round 0 starts the pattern. Positive rounds are announced in order. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FknightFinalUltimateChanged, AknightMonsterCharacterBase*, Monster,
	EknightFinalUltimatePhase, Phase, int32, Round);

/**
 * Base for every monster. One Blueprint per species sets the mesh, anim Blueprint, AI controller,
 * StateTree (on the controller) and MonsterDefinition.
 *
 * Collision: the capsule stays small and only handles movement. Hits land on the mesh's physics asset
 * bodies (object type PhysicsBody, query enabled), which UknightMonsterPartComponent maps to parts.
 */
/** 지금 얹을 덧셈 피격(Knight Hit Flinch 애님 노드가 읽는다). Count가 바뀌면 새 피격이다. */
struct FknightHitFlinchState
{
	const UAnimSequence* Sequence = nullptr;
	FName PreservedBone;
	float Strength = 0.f;
	float PlayRate = 1.f;
	float BlendIn = 0.05f;
	float BlendOut = 0.3f;
	int32 Count = 0;

	/** 맞은 뼈만 젖히는 움찔(FknightMonsterHitFlinch::bBonePunch). PunchCount가 바뀌면 새 피격이다. */
	FName PunchBone;
	/** 컴포넌트 공간 회전축(단위 벡터). */
	FVector PunchAxis = FVector::ZeroVector;
	float PunchAngle = 0.f;
	float PunchDuration = 0.3f;
	float PunchParentShare = 0.4f;
	int32 PunchCount = 0;
};

UCLASS(Abstract)
class KNIGHT_API AknightMonsterCharacterBase : public ACharacter, public IAbilitySystemInterface, public ICombatInterface,
	public ITargetableInterface, public IGenericTeamAgentInterface
{
	GENERATED_BODY()

public:
	AknightMonsterCharacterBase(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	//~ IAbilitySystemInterface
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

	//~ ICombatInterface
	virtual bool CanReceiveHit(const AActor* Attacker) const override;
	virtual FGameplayTag ResolveHitPart(const FHitResult& Hit) const override;
	virtual float GetPartDamageMultiplier(const FGameplayTag& PartTag) const override;
	virtual bool IsDead() const override;

	/** Actor가 죽은 몬스터면 true. 몬스터가 남긴 투사체·장판이 처치 뒤에 더 맞히지 않게 확인한다. */
	/** 공중에서 죽어 캡슐이 떨어지는 중(땅에 닿으면 false). */
	bool IsFallingToDeath() const { return bFallingToDeath; }

	UknightMonsterHoverComponent* GetHoverComponent() const { return Hover; }

	static bool IsDefeatedMonster(const AActor* Actor)
	{
		const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Actor);
		return Monster && Monster->IsDead();
	}

	//~ ITargetableInterface
	virtual bool IsTargetable() const override;
	virtual void GetTargetPoints(TArray<FknightTargetPoint>& OutPoints) const override;
	virtual float GetTargetRadius() const override;

	//~ IGenericTeamAgentInterface
	virtual FGenericTeamId GetGenericTeamId() const override;

	UknightAbilitySystemComponent* GetKnightAbilitySystemComponent() const { return AbilitySystemComponent; }
	UknightMonsterPartComponent* GetPartComponent() const { return PartComponent; }
	UknightMonsterPartShellComponent* GetPartShell() const { return PartShell; }
	UknightMonsterTargetingComponent* GetTargetingComponent() const { return TargetingComponent; }
	/** Entrance supplied the encounter roar; do not replay its ability on first perception. */
	void MarkEntrancePresented();

	/** 첫 조우 여부. */
	bool HasEngaged() const { return bHasEngaged; }

	/** 첫 조우 이후 지난 시간(초). 아직 조우 전이면 0을 돌려준다. */
	float GetTimeSinceEngage(double WorldTime) const;

	/**
	 * 연속 패링 기록. 앞 타(패링해도 공격이 이어지는 타)의 결과를 남긴다. 패링이면 연속 횟수를 늘리고, 패링하지 못했으면(맞음·가드)
	 * 이번 연속을 끊는다. 공격을 넘어(흑관 ClawCombo → Bite) 이어지도록 어빌리티가 아니라 몬스터가 기억한다.
	 */
	void NoteChainLeadIn(bool bParried);
	/** 앞 타를 모두 패링하고 마지막 타를 기다리는 중인가(마지막 앞 타 패링 뒤 ChainParryWindow초 안). */
	bool IsChainParryFinishReady() const;
	/** 마지막 타가 판정됐다(패링이든 아니든). 기록을 비운다. */
	void ClearChainParry() { ChainParryStreak = 0; ChainParryTime = -1.0; }
	/**
	 * 앞 타가 패링당했다: 지금 Target과의 거리를 기억해 두고, Delay초 뒤 그 거리로 돌아갈 만큼(최대 MaxDistance) Duration 동안 밀고 들어온다.
	 * 패링 순간보다 가까이 붙지는 않는다. 앞 공격이 끝나 다음 공격(흑관 ClawCombo → Bite)으로 넘어가도 이어지도록
	 * 어빌리티가 아니라 이동 컴포넌트에 가산 루트 모션으로 건다(애니메이션 루트 모션은 그대로 둔다).
	 */
	void BeginChainParryAdvance(const AActor& Target, float MaxDistance, float Delay, float Duration);
	/**
	 * Direction(수평)으로 Duration 동안 Distance만큼 밀고 나간다. 애니메이션 루트 모션을 끄지 않고 그 위에 더한다(가산).
	 * 반환값은 이동 컴포넌트의 루트 모션 소스 ID(멈출 때 RemoveRootMotionSourceByID에 쓴다). 걸지 못했으면 0.
	 */
	uint16 ApplyAdditiveAdvance(const FVector& Direction, float Distance, float Duration, FName InstanceName);
	UknightMonsterMovementComponent* GetMonsterMovementComponent() const;
	const UknightMonsterDefinition* GetMonsterDefinition() const { return MonsterDefinition; }
	bool ShouldShowParryTell() const { return bShowParryTell; }
	/** Per-run fixed damage scale. Attribute-based attack power is already scaled at initialization. */
	float GetQuestDifficultyMultiplier() const { return QuestDifficultyMultiplier; }

	/** 반격 기회 동안 이 몬스터가 건 오라만 지운다. 종료 직전에는 피해 없이 가루를 먼저 보여 준다. */
	void SuspendEnragedAura(float Duration, float WarningLeadTime);
	void ResumeEnragedAura();
	void SetNextAttackMinimumPreparation(float Seconds);
	bool BeginAttackPreparation();
	void ExtendAttackPreparation(float MonsterSecondsToHit);
	void FinishAttackPreparation();
	void UpdateFollowupAuraWindow(float SecondsUntilDamageEnd);
	void FinishFollowupAuraWindow();

	/**
	 * 공격이 머리 방향을 직접 정할 때(브레스로 타깃을 쓸며 따라가기, 물기 조준) 몸 정면 기준 yaw(도)와 pitch(도, +가 위)를 넣는다.
	 * 켜져 있으면 Look At 노드가 공격 중에도 공격 모션 위에 이만큼 목을 더 돌린다. 공격이 끝나면 ClearHeadAimYaw로 끈다.
	 */
	void SetHeadAimYaw(float Yaw, float Pitch = 0.f) { bHeadAimActive = true; HeadAimYaw = Yaw; HeadAimPitch = Pitch; }
	void ClearHeadAimYaw() { bHeadAimActive = false; HeadAimYaw = 0.f; HeadAimPitch = 0.f; }
	bool GetHeadAimYaw(float& OutYaw) const { OutYaw = HeadAimYaw; return bHeadAimActive; }
	float GetHeadAimPitch() const { return HeadAimPitch; }

	/** 처음 나타난 자리(BeginPlay 위치). 보스는 경기장 가운데에 놓이므로 순간이동처럼 자리를 고르는 행동이 경기장 중심 대신 쓴다. */
	const FVector& GetHomeLocation() const { return HomeLocation; }

	/** 지금 얹을 덧셈 피격. Knight Hit Flinch 애님 노드가 게임 스레드(PreUpdate)에서 읽는다. */
	const FknightHitFlinchState& GetHitFlinch() const { return HitFlinchState; }
	/** 반사 음파가 실제 명중한 뒤 호출한다. 그로기 전환이 우선한다. */
	void PlayReflectedSonicFlinch(const FVector& ImpactPoint, FName MuzzleSocket);
	/**
	 * 피해 없이 맞는 연출(최후 궁극기 처형)용 움찔. MonsterDefinition::HitFlinch의 방향별 애니메이션을 From 쪽에서
	 * Strength(0~1) 세기로, VisualDuration(초, 애니메이션 시간) 길이로 얹는다. 평소 피격의 세기 계산·최소 간격은 거치지 않는다.
	 */
	void PlayScriptedHitFlinch(const FVector& From, float Strength, float VisualDuration);

	/** Victim 기준으로 From(맞은 자리나 공격한 쪽)이 어느 쪽인가. 앞뒤 ±45° 안이면 앞·뒤, 아니면 좌·우. */
	static EknightHitSide GetHitSide(const AActor& Victim, const FVector& From);

	/** 환경(결정 폭발 등)이 분노를 끊는다. 분노 중이면 분노를 끝내고 탈진을 건 뒤 true, 아니면 아무것도 안 하고 false. */
	bool BreakEnrage();

	/** 결정 폭발이 최대 강인도의 일정 비율을 깎는다. 0 도달 시 일반 그로기 경로를 탄다. */
	void ApplyCrystalExplosionPoiseDamage(float Ratio, AActor* Crystal);

	/**
	 * 플레이어가 기폭한 결정에 맞은 반응. 우선순위: 이번 폭발로 시작한 그로기 다운·부위 파괴 경직 > 결정 폭발 경직
	 * (Event.Monster.CrystalBlastStagger를 받는 반응 어빌리티) > 비명과 덧셈 움찔. 그로기 게이지가 이미 꽉 찼으면(Poise 0) 경직하지 않는다.
	 */
	void PlayCrystalExplosionFeedback(const FVector& Center, bool bBrokeEnrage, const UAnimMontage* PreviousMontage, AActor* Crystal);

	/** 발동 중인 어빌리티 한 개가 자연 만료 전에 붙잡은 분노 태그를 관리한다. */
	void HoldEnrageForAbility(FGameplayAbilitySpecHandle Handle);
	void ReleaseEnrageHold(FGameplayAbilitySpecHandle Handle);

	/** 문턱 궁극기는 예약을 통해서만 쓰며, 예약이 우선권을 가진 동안 다른 공격을 막는다. */
	bool IsAttackBlockedByEnrageThreshold(const UClass* AttackClass, FGameplayAbilitySpecHandle Candidate = {}) const;

	/** WorldLocation에서 가장 가까운, 아직 부서지지 않은 파괴 가능 부위에 피해를 더한다. 그런 부위가 없으면 아무것도 안 한다. */
	void ApplyNearestPartDamage(const FVector& WorldLocation, float Damage, AActor* DamageInstigator);

	/** 원거리 견제 공격을 잇달아 쓴 횟수. 몬스터 공격이 발동할 때 센다(UknightGameplayAbility_MonsterAttack). */
	int32 GetRangedAttackStreak() const { return RangedAttackStreak; }
	void SetRangedAttackStreak(int32 Streak) { RangedAttackStreak = Streak; }
	/** 원거리 견제를 MonsterDefinition의 MaxRangedAttackStreak만큼 잇달아 써서, 다음에는 다가가야 하는가. */
	bool MustApproach() const;
	/** 공용 쿨타임 대상인 원거리 견제 공격을 마지막으로 쓴 월드 시간. 몬스터 공격이 발동할 때 적는다. */
	double GetLastRangedHarassTime() const { return LastRangedHarassTime; }
	void SetLastRangedHarassTime(double WorldTime) { LastRangedHarassTime = WorldTime; }
	/** MonsterDefinition의 RangedHarassCooldown이 아직 지나지 않아 원거리 견제 공격을 고르면 안 되는가. */
	bool IsRangedHarassOnCooldown(double WorldTime) const;

	/** 측면 응시(SideGlareAngle 밖) 경과 시간을 갱신하고, 조건 충족 시 뒤로 뛰기(BackHop)로 거리를 벌린다. */
	void UpdateSideGlare(float DeltaTime, const AActor* Target);
	float GetSideGlareSeconds() const { return SideGlareSeconds; }
	bool CanSideGlareBackHop(const AActor& Target, bool bRequireHoldElapsed = true) const;
	bool TryActivateSideGlareBackHop(const AActor& Target);
	/** 쉬기 시작할 때(Knight Rest) 뒤로 뛰기. 각도와 상관없이 RestBackHopMaxDistance 안이면 뛴다. 측면 응시 백홉과 쿨다운을 같이 쓴다. */
	bool TryActivateRestBackHop(const AActor& Target);
	/**
	 * 끝난 공격에 바로 잇는 연계 공격을 발동하는 중인가. 연계는 앞 공격의 일부라서 공격 뒤 휴식(State.Monster.AttackRest)에 막히지 않는다.
	 * StateTree가 연계를 발동하는 동안만 켠다(FknightStateTreeActivateAbilityTask).
	 */
	bool IsActivatingFollowUp() const { return bActivatingFollowUp; }
	void SetActivatingFollowUp(const bool bActivating) { bActivatingFollowUp = bActivating; }
	bool IsBackHopActive() const;

	/** Fires once when the monster dies. The raid flow listens to this to clear the hunt. */
	UPROPERTY(BlueprintAssignable, Category="Knight|Monster")
	FknightMonsterDefeated OnMonsterDefeated;

#if !UE_BUILD_SHIPPING
	// Explicit preview hooks for the development console outside a Hard quest.
	bool ArmFinalUltimateForPreview();
	bool StartFinalUltimatePreview();
#endif

	UFUNCTION(BlueprintPure, Category="Knight|Monster|Final Ultimate")
	EknightFinalUltimatePhase GetFinalUltimatePhase() const { return FinalUltimatePhase; }
	int32 GetFinalUltimateRound() const { return FinalUltimateRound; }

	bool CanAdvanceFinalUltimate(EknightFinalUltimatePhase Expected) const;

	bool IsInFinalUltimate() const { return FinalUltimatePhase >= EknightFinalUltimatePhase::Preparing && FinalUltimatePhase < EknightFinalUltimatePhase::Finished; }

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Knight|Monster|Final Ultimate")
	bool StartFinalUltimateRound(int32 Round);

	/**
	 * Pattern has finished. Enter the existing terminal knockdown before offering execution.
	 * bStanding이면 넉다운 없이 서 있는 채로 처형 준비가 된다(잔열 4페이즈: 서서 헐떡임, 자세는 패턴 능력이 맡는다).
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Knight|Monster|Final Ultimate")
	bool FinishFinalUltimate(bool bStanding = false);

	/** 넉다운 없이 서 있는 채로 처형을 기다리는지(FinishFinalUltimate(true)). */
	bool IsFinalExecutionStanding() const { return bFinalExecutionStanding; }

	/** Start the execution cut. Janyeol's final successful core stab starts it directly from Active. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Knight|Monster|Final Ultimate")
	bool BeginFinalExecution(bool bSkipKnockdown = false);

	UPROPERTY(BlueprintAssignable, Category="Knight|Monster|Final Ultimate")
	FknightFinalUltimateChanged OnFinalUltimateChanged;

	/**
	 * 무적(State.Invulnerable) 중에 막힌 근접 타격을 알린다. 피해는 들어가지 않는다.
	 * 공격자, 맞은 지점, 그 타격을 낸 어빌리티, 무적이 아니었다면 들어갔을 피해(EstimatedDamage, 치명타 제외)를 넘긴다.
	 * 잔열 노심 폭주가 '노심을 강하게 친 공격'을 가려내고, 그 밖의 공격으로 에너지 핵 체력을 깎을 때 쓴다.
	 */
	DECLARE_MULTICAST_DELEGATE_FourParams(FknightBlockedHit, AActor* /*Attacker*/, const FHitResult& /*Hit*/, const UGameplayAbility* /*SourceAbility*/, float /*EstimatedDamage*/);
	FknightBlockedHit OnHitWhileInvulnerable;

	/**
	 * 최후 궁극기 패턴(Active)·처형 대기(ExecutionReady) 중에도 근접 타격이 몸에 닿게 한다(평소 궁극기 중에는 맞지 않는다). 무적 태그는 그대로라 피해는 없고
	 * OnHitWhileInvulnerable만 울린다. 잔열 노심 폭주가 노심을 칠 수 있는 동안 켠다.
	 */
	void SetUltimateHitWindowOpen(bool bOpen) { bUltimateHitWindowOpen = bOpen; }

	/**
	 * 락온 지점을 이 소켓 하나로 좁힌다(잔열 노심 노출 동안 에너지 핵만 락온). NAME_None이면 평소 부위 지점으로 돌아간다.
	 * Part는 락온 부위 보정(그 부위 근처 타격을 락온 부위로)에 쓰는 부위 태그.
	 */
	/** 최후 궁극기 동안 락온 지점을 하나로 좁힌다. Component를 주면 그 컴포넌트 위치(소켓 대신, 잔열 에너지 핵 지점). */
	void SetUltimateLockOnPoint(FName Socket, FGameplayTag Part, USceneComponent* Component = nullptr)
	{
		UltimateLockSocket = Socket;
		UltimateLockPart = Part;
		UltimateLockComponent = Component;
	}

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void PossessedBy(AController* NewController) override;

	void InitializeAbilitySystem();

	/** MonsterDefinition의 PrewarmEffects를 숨긴 채 한 번 켜서 PSO 준비를 미리 걸어 둔다. */
	void PrewarmEffects();

	void HandleOutOfHealth(AActor* DamageInstigator, AActor* DamageCauser, const FGameplayEffectSpec* EffectSpec,
		float Magnitude, float OldValue, float NewValue);
	void HandleRageMaxed(AActor* EffectInstigator, AActor* EffectCauser, const FGameplayEffectSpec* EffectSpec,
		float Magnitude, float OldValue, float NewValue);
	void HandleStaminaDepleted(AActor* EffectInstigator, AActor* EffectCauser, const FGameplayEffectSpec* EffectSpec,
		float Magnitude, float OldValue, float NewValue);

	/** 받은 피해로 Rage를 올리고(RageFullDamageRatio), 체력이 Phase2HealthRatio 밑으로 내려가면 2페이즈로 넘어간다. */
	void HandleDamaged(AActor* DamageInstigator, AActor* DamageCauser, const FGameplayEffectSpec* EffectSpec,
		float Magnitude, float OldValue, float NewValue);
	void HandleReactingChanged(const FGameplayTag Tag, int32 NewCount);
	void EnterPhase2();
	void AddRageFromDamage(float Damage, AActor* DamageInstigator);

	/** 퍼펙트 가드를 당하면(Event.Parried) MonsterDefinition의 ParriedPoiseDamageRatio만큼 경직도를 깎는다. */
	void HandleParried(const FGameplayEventData* Payload);

	/** 연속 패링 앞 타 연속 횟수. 음수면 이번 연속은 끊겼다(앞 타 하나를 패링하지 못함). */
	int32 ChainParryStreak = 0;
	/** 마지막으로 앞 타가 판정된 월드 시각. */
	double ChainParryTime = -1.0;

	void StartChainParryAdvance();
	FTimerHandle ChainParryAdvanceTimer;
	TWeakObjectPtr<const AActor> ChainParryAdvanceTarget;
	/** 앞 타 패링 순간의 타깃과의 수평 거리. 이 거리까지만 다가간다. */
	float ChainParryAdvanceFromDistance = 0.f;
	float ChainParryAdvanceMaxDistance = 0.f;
	float ChainParryAdvanceDuration = 0.f;

	/** ParriedPoiseBlockedTags가 붙으면 경직도를 가득 채운다. */
	void HandleParriedPoiseBlockedChanged(const FGameplayTag Tag, int32 NewCount);

	void HandleEnragedChanged(const FGameplayTag Tag, int32 NewCount);

	/** MonsterDefinition::ExhaustFeedback: 탈진에 들어가면 진입 연출을 한 번 내고 유지 효과를 붙이며, 끝나면 유지 효과를 끈다. */
	void HandleExhaustedChanged(const FGameplayTag Tag, int32 NewCount);
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> ExhaustLoopComponent;

	/** 분노·반응 상태에 맞춰 MonsterDefinition의 EnragedTimeScale을 걸거나 푼다. 히트스톱 중이면 끝난 뒤 돌아갈 값을 바꾼다. */
	void UpdateEnragedTimeScale();
	void HandleReactingChangedForTimeScale(const FGameplayTag Tag, int32 NewCount);
	/** 지금 걸어 둔 분노 시간 배율. 다른 기능(그로기 연출 등)이 바꾼 시간 배율은 덮지 않으려고 기억한다. */
	float AppliedEnragedTimeScale = 1.f;
	float NextAttackMinimumPreparation = 0.f;
	float AttackPreparationScale = 1.f;
	double AttackPreparationDeadline = 0.0;
	FTimerHandle AttackPreparationTimer;

	/** 분노 중에만 가드 불가 태그와 가루 오라(MonsterDefinition의 bEnragedUnguardable, EnragedAura*)를 켠다. */
	void UpdateEnragedAura();
	/**
	 * 가루 오라 판정(EnragedAuraInterval마다): 반경 안 플레이어의 오염 게이지를 채우고 밖이면 같은 속도로 줄인다.
	 * 게이지가 가득 찬 채 안에 있는 동안만 EnragedAuraEffect를 건다. 분노가 끝나도 게이지가 다 빠질 때까지 돈다.
	 */
	void ApplyEnragedAura();
	/** 이 몬스터가 건 EnragedAuraEffect를 지운다. */
	void RemoveEnragedAuraEffect(UAbilitySystemComponent* TargetASC) const;
	/** 모든 플레이어의 오염 게이지를 0으로 하고 HUD에 알린다(몬스터가 죽거나 사라질 때). */
	void ClearAuraContamination();
	FTimerHandle EnragedAuraTimer;
	/** 분노 중이라 가루 오라가 켜져 있다(UpdateEnragedAura). 꺼져도 게이지가 남아 있으면 타이머는 줄이기만 하며 돈다. */
	bool bEnragedAuraOn = false;
	struct FAuraExposure
	{
		/** 오라 안에 머문 시간(실제 시간, 0..EnragedAuraFillTime). */
		float Seconds = 0.f;
		bool bInside = false;
	};
	TMap<TWeakObjectPtr<APawn>, FAuraExposure> AuraExposure;
	double AuraSuspendedUntil = 0.0;
	double AuraResumeNotBefore = 0.0;
	double AuraWarningStartsAt = 0.0;
	bool bFollowupAuraProtected = false;
	bool bFollowupAuraEndKnown = false;
	/** 가루 오라 중심(월드). 액터 위치에 MonsterDefinition의 EnragedAuraOffset을 더한다. */
	FVector GetEnragedAuraCenter() const;

	/** 분노 중 패링한 플레이어와 반격 보너스(EnragedCounterPoiseDamageRatio)를 기다리는 끝 시각(실제 시간). */
	TWeakObjectPtr<AActor> CounterPoiseDefender;
	double CounterPoiseExpireTime = 0.0;
	/** 패링 반격이 맞았으면 반격 보너스 경직도를 깎는다. 피해 처리 중이라 다음 틱에 건다. */
	void TryApplyCounterPoise(AActor* DamageInstigator);
	/** 경직도를 깎는다(UknightGameplayEffect_ParriedPoiseDamage). Defender는 깎은 쪽으로 기록한다. */
	void ApplyParriedPoiseDamage(AActor* Defender, float PoiseDamage);
	void ApplyDirectPoiseDamage(AActor* Source, float PoiseDamage);

	/**
	 * State.Monster.Enraged가 붙거나 떨어질 때 부른다(분노 시작·끝). 분노 외형(잔향 공명 날개 색 등)을 Blueprint에서 바꾼다.
	 * 분노 중에 죽어도 끝(false)은 부르지 않는다.
	 */
	UFUNCTION(BlueprintImplementableEvent, Category="Knight|Monster")
	void OnEnragedChanged(bool bEnraged);

	/** The first target of this life sends Event.Monster.Engaged (an encounter roar ability triggers on it). */
	UFUNCTION()
	void HandleTargetChanged(AActor* OldTarget, AActor* NewTarget);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Knight|Monster")
	TObjectPtr<const UknightMonsterDefinition> MonsterDefinition;

	/**
	 * 패링할 수 있는 타격 직전에 공격 부위를 붉게 달아오르게 하는 패링 예고(UknightParryTellSubsystem)를 띄울지.
	 * 패링을 처음 배우는 튜토리얼 철산만 켜 두고, 보스(잔열·잔향·흑관)는 공격 동작만 보고 패링하게 끈다.
	 * 다른 경고(가드 불가 섬광·불씨, 공명·결정 붕괴의 박자 신호)와는 관계없다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Knight|Monster")
	bool bShowParryTell = true;

	/**
	 * 어려움 최후 패턴이 그로기(다운) 중에 발동하면 먼저 일어서는 동작을 끝내고 패턴을 시작한다. 일어서기가 이 시간(초)보다 길어지면
	 * 기다리지 않고 다운을 끊은 뒤 패턴을 시작한다(일어서기가 끝나지 않는 경우를 막는 안전 시간). 0이면 기다리지 않는다(예전 동작).
	 * 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Knight|Monster", meta=(ClampMin=0, Units="s"))
	float FinalUltimateStandUpMaxWait = 6.f;

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UknightAbilitySystemComponent> AbilitySystemComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UknightMonsterPartComponent> PartComponent;

	/** 부위 와이어프레임 셸. 락온한 부위와 첫 조우 스캔 때 부위를 몸 위에 그린다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UknightMonsterPartShellComponent> PartShell;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UknightMonsterTargetingComponent> TargetingComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UknightMeleeTraceComponent> MeleeTrace;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UknightHitStopComponent> HitStop;

	float HeadAimYaw = 0.f;
	float HeadAimPitch = 0.f;
	int32 RangedAttackStreak = 0;
	double LastRangedHarassTime = -1.0e9;

	FVector HomeLocation = FVector::ZeroVector;
	bool bHeadAimActive = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UknightHitReactionComponent> HitReaction;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UMotionWarpingComponent> MotionWarping;

	/** 몸(몸 아래 차단 상자, 설정하면 메시 바디)과 겹친 플레이어를 밀어낸다. 검사할 몸이 없는 몬스터에서는 쉰다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UknightMonsterPushOutComponent> PushOut;

	/** 분노 동안 몸 머티리얼을 번지듯 바꾼다(몬스터 정의의 EnrageMaterial). 설정이 없으면 쉰다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UknightMonsterEnrageMaterialComponent> EnrageMaterial;

	/** 걸을 때 발을 딛는 순간 발밑에 흙먼지를 낸다(몬스터 정의의 FootDust). 설정이 없으면 쉰다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UknightMonsterFootDustComponent> FootDust;

	/** 다운 동안 날개·꼬리를 래그돌로 늘어뜨린다(몬스터 정의의 DownRagdoll). 설정이 없으면 쉰다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UknightMonsterDownRagdollComponent> DownRagdoll;

	/** 누워 있는 동안 몸이 닿은 바닥에 효과를 깔아 둔다(몬스터 정의의 DownContact). 설정이 없으면 쉰다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UknightMonsterDownContactComponent> DownContact;

	/** 공격을 가드로 막은 대상을 공격 무게만큼 밀어내고 밀림·가드 브레이크 이벤트를 보낸다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UknightMonsterGuardPushComponent> GuardPush;

	/** 떠 있게 만든 애니메이션을 바닥 가까이 내린다(날짐승). HoverDrop이 0인 몬스터에서는 쉰다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UknightMonsterHoverComponent> Hover;

	/** 지상 턴과 공중 턴을 번갈아 돌린다(날짐승). GroundTurnTime이 0이면 꺼져 있다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UknightMonsterAirTurnComponent> AirTurn;

	UPROPERTY()
	TObjectPtr<UknightCoreAttributeSet> CoreAttributeSet;

	UPROPERTY()
	TObjectPtr<UknightMonsterAttributeSet> MonsterAttributeSet;

	UPROPERTY()
	FknightAbilitySet_GrantedHandles GrantedHandles;

	bool bAbilitySystemInitialized = false;
	float QuestDifficultyMultiplier = 1.f;
	bool bIsDying = false;
	EknightFinalUltimatePhase FinalUltimatePhase = EknightFinalUltimatePhase::Disabled;
	bool bFinalExecutionStanding = false;
	bool bUltimateHitWindowOpen = false;
	FName UltimateLockSocket;
	FGameplayTag UltimateLockPart;
	TWeakObjectPtr<USceneComponent> UltimateLockComponent;
	int32 FinalUltimateRound = 0;
	friend class AknightRaidGameMode;
#if !UE_BUILD_SHIPPING
	void CheatDefeat(AActor* Killer);
#endif
	bool PrepareFinalUltimate();
	/** 일어서기를 기다린 뒤(또는 바로) 반응을 정리하고 Preparing을 알린다. */
	void FinishPrepareFinalUltimate();
	void HandleFinalUltimateStandUpTag(const FGameplayTag Tag, int32 NewCount);
	FDelegateHandle FinalUltimateStandUpHandle;
	FTimerHandle FinalUltimateStandUpTimer;
	/** 개발용 미리보기가 일어서기를 기다렸다가 패턴을 시작해야 한다. */
	bool bStartPreviewAfterStandUp = false;
	bool StartFinalUltimate();
	/** Uses the normal death path once the raid has accepted the execution request ID. */
	bool CompleteFinalExecution(AActor* Executor);
	void Die(AActor* Killer, float Magnitude, const FGameplayEffectContextHandle& Context);
	bool bHasEngaged = false;
	/** 첫 조우(또는 등장 연출 종료 후 전투 개시) 시각(월드 초). */
	double EngageTime = -1.0;
	bool bInPhase2 = false;
	/** 반응 중에 2페이즈 체력을 넘겨 State.Monster.Reacting이 풀리기를 기다리는 중. */
	bool bPhase2Pending = false;
	FDelegateHandle ReactingChangedHandle;
	/** Counted in the Monster.Alive perf gauge. */
	bool bCountedAlive = false;

	void SetCountedAlive(bool bAlive);

	/** MonsterDefinition의 LoopSounds 중 bWaitForEngage가 bEngaged와 같은 것을 튼다. */
	void StartLoopSounds(bool bEngaged);
	void StopLoopSounds();

	/** 죽을 때: 이 몬스터가 다른 대상(플레이어)에 걸어 둔 화상 같은 지속 효과를 지운다. */
	void RemoveLingeringEffectsOnOthers();

	virtual void Landed(const FHitResult& Hit) override;

	/** 공중에서 죽어 떨어지는 중. 땅에 닿으면 이동을 끈다. */
	bool bFallingToDeath = false;
	void HandleLoopSoundMuteChanged(const FGameplayTag Tag, int32 NewCount);
	/** 태그로 줄여 두거나 BurstTime 사이에 쉬는 중이면 줄인 볼륨, 아니면 원래 볼륨. */
	float GetLoopVolume(int32 Index) const;
	/** BurstTime을 쓰는 소리를 들림 ↔ 쉼으로 바꾸고 다음 전환을 예약한다. */
	void ToggleLoopBurst(int32 Index);

	/** 분노 마무리 공격(MonsterDefinition::EnrageFinaleAttack) 진행 단계: 분노 중 대기 → 남은 시간이 짧아져 쓸 준비 → 쓰는 중. */
	/** Rage가 찬 뒤 분노에 들어가기까지: 다운·탈진이 끝나기를 기다림 → (bEnrageTakeOffFirst) 이륙이 끝나기를 기다림. */
	enum class EEnrageStart : uint8 { None, Waiting, TakingOff };
	EEnrageStart EnrageStart = EEnrageStart::None;
	FTimerHandle EnrageStartTimer;
	void UpdateEnrageStart();

	enum class EEnrageFinale : uint8 { None, Waiting, Pending, Running };
	EEnrageFinale EnrageFinale = EEnrageFinale::None;
	double EnrageFinaleGiveUpTime = 0.0;
	/** 마무리 공격을 쓴 횟수와 마지막으로 시작한 시각(EnrageFinaleCooldown·EnrageFinaleMaxCount). */
	int32 EnrageFinaleCount = 0;
	double LastEnrageFinaleTime = -1.0;
	/** 횟수·간격 제한에 걸려 이번 분노에 마무리 공격을 쓰지 않는지. 걸리면 이유를 남기고 대기를 끝낸다. */
	bool IsEnrageFinaleLimited(double Now) const;
	void MarkEnrageFinaleStarted(double Now);
	FTimerHandle EnrageFinaleTimer;
	void UpdateEnrageFinale();
	void EndEnrageFinale();
	FGameplayAbilitySpecHandle EnrageHoldAbility;

	/** 분노 시작 공격(MonsterDefinition::EnrageOpenerAttack). 진입 포효가 끝나면 쓰고, EnrageOpenerGiveUpTime이 지나면 포기한다. */
	double EnrageOpenerGiveUpTime = 0.0;
	FTimerHandle EnrageOpenerTimer;
	void UpdateEnrageOpener();
	void EndEnrageOpener();

	enum class EEnrageThreshold : uint8 { Idle, Waiting, UltPending, LeadRunning, FollowUpUltPending, UltRunning, FinalePending, FinaleRunning };
	EEnrageThreshold EnrageThreshold = EEnrageThreshold::Idle;
	/** 예약 취소나 체력 회복 이후에도 도달 기록은 남고, 실제 시전한 문턱만 소비한다. */
	int32 HighestEnrageThresholdCrossed = INDEX_NONE;
	int32 HighestThresholdCrossedInRage = INDEX_NONE;
	int32 NextEnrageThresholdIndex = 0;
	int32 EnrageThresholdCount = 0;
	double EnrageThresholdDelayUntil = -1.0;
	double EnrageThresholdGiveUpAt = 0.0;
	bool bThresholdDeferredForCurrentRage = false;
	bool bChainThresholdFinale = false;
	FGameplayAbilitySpecHandle ThresholdActivationRequest;
	FGameplayAbilitySpecHandle ActiveThresholdAttack;
	FGameplayAbilitySpecHandle ThresholdEnrageHold;
	TOptional<bool> bThresholdAttackCancelled;
	FDelegateHandle ThresholdAbilityEndedHandle;
	FTimerHandle EnrageThresholdTimer;
	void RecordEnrageThresholdCrossing(float OldHealth, float NewHealth);
	void RefreshEnrageThresholdReservation();
	void UpdateEnrageThreshold();
	void HandleThresholdAbilityEnded(const FAbilityEndedData& Data);
	void EndEnrageThreshold(bool bCancelAttack);

	/**
	 * 지금 공격·반응이 끝났으면 Spec을 발동한다. 공중/지상 공격이면 먼저 뜨거나 내린다. 발동했으면 true, 아직 기다려야 하면 false.
	 * 분노 마무리·시작 공격이 같이 쓴다.
	 */
	bool TryActivateWhenFree(const FGameplayAbilitySpec& Spec, TSubclassOf<UknightGameplayAbility_MonsterAttack> AttackClass);

	/** 경직도가 깨졌을 때: 분노 중이면 분노를 끝내고(bPoiseBreakEndsEnrage), 아니면 다운 뒤 분노를 예약한다(bEnrageAfterPoiseBreak). */
	void HandlePoiseBroken(AActor* EffectInstigator, AActor* EffectCauser, const FGameplayEffectSpec* EffectSpec,
		float Magnitude, float OldValue, float NewValue);

	/** 분노 효과를 지우고 Rage를 0으로 만든다. 탈진은 걸지 않는다. */
	void EndEnrage();

	/** 분노 중 부위가 파괴되면 분노를 풀고 탈진시킨다(bPartBreakEndsEnrage). */
	void HandlePartBrokenForEnrage(FGameplayTag PartTag, AActor* BreakInstigator, AActor* PartOwner);

	/** LoopSounds와 같은 순서. 아직 틀지 않은 소리는 비어 있다. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAudioComponent>> LoopAudios;

	/** 맞은 쪽에서 움찔하는 덧셈 피격을 건다(MonsterDefinition::HitFlinch). */
	void TriggerHitFlinch(AActor* DamageInstigator, const FGameplayEffectSpec* EffectSpec, float Damage);
	void PlayHitFlinch(const FVector& From, float Damage, bool bHeavy, float VisualDuration = 0.f, FName PreservedBone = NAME_None);
	/** 맞은 뼈만 맞은 쪽에서 밀려 젖혀지게 한다(bBonePunch). */
	void PlayBonePunch(const FHitResult* Hit, const FVector& From, const AActor* Source, float Damage, bool bHeavy);
	FknightHitFlinchState HitFlinchState;
	double LastHitFlinchTime = -1.e9;
	/** 강공격 움찔이 끝나는 시각. 그 전에는 더 센 타격만 움찔을 다시 시작한다. */
	double HeavyFlinchEndTime = -1.e9;
	/** LoopSounds와 같은 순서. BurstTime을 쓰는 소리가 지금 쉬는 중인지. */
	TArray<bool> LoopResting;
	TArray<FTimerHandle> LoopBurstTimers;

	/** 측면 응시 누적 시간 및 마지막 AI 측면 백홉 발동 시각. */
	float SideGlareSeconds = 0.f;
	double LastSideGlareBackHopTime = -100.0;
	bool bActivatingFollowUp = false;
	/** 측면 응시·휴식 백홉이 함께 보는 조건(반응·공격 중 아님, 거리, 쿨다운, 뒤쪽 여유, 발동 가능). */
	bool CanBackHopNow(const AActor& Target, float MaxDistance) const;
};
