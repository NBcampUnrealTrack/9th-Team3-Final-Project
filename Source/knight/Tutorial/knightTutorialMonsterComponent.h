#pragma once

#include "Components/ActorComponent.h"
#include "Engine/TimerHandle.h"
#include "GameplayTagContainer.h"
#include "NativeGameplayTags.h"
#include "knightTutorialMonsterComponent.generated.h"

class AknightMonsterCharacterBase;
class APawn;
class UAbilitySystemComponent;
class UGameplayAbility;
struct FAbilityEndedData;
struct FGameplayEffectSpec;
struct FGameplayEventData;

namespace knightTutorialMonsterTags
{
	/** 이 태그가 있는 몬스터는 체력이 소진되어도 사망 처리를 보류한다. 튜토리얼 탈진 → 무기 스킬 마무리에 쓴다. */
	KNIGHT_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Monster_LastStand);
}

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FknightTutorialMonsterAttackEvent, TSubclassOf<UGameplayAbility>, Attack);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FknightTutorialMonsterAttackEndedEvent, TSubclassOf<UGameplayAbility>, Attack, bool, bPerfectGuarded);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FknightTutorialMonsterPausePointEvent, TSubclassOf<UGameplayAbility>, Attack, FName, Point);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FknightTutorialMonsterEvent);

/**
 * 튜토리얼 진행(레벨 쪽)이 몬스터를 단계별로 조종하는 창구. 튜토리얼 몬스터 BP에 붙인다.
 *
 * - 진행기가 없으면 아무것도 막지 않는다: 자유 AI로 싸우고, 체력 0에서 탈진했다가 무기 스킬로 마무리된다.
 * - 공격 제한은 공격 GA의 Selection.RequiredOwnerTags(허용 태그)로 건다. 이 컴포넌트가 허용 태그를 몬스터에 붙였다 뗀다.
 * - ForceAttack은 허용 태그와 상관없이 바로 발동한다(실패 시 같은 공격 반복).
 */
UCLASS(ClassGroup=(Knight), meta=(BlueprintSpawnableComponent, DisplayName="Knight Tutorial Monster"))
class KNIGHT_API UknightTutorialMonsterComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UknightTutorialMonsterComponent();

	/** 등장·브리핑 단계: 무적 + AI/공격 정지 + LastStand 비활성. */
	UFUNCTION(BlueprintCallable, Category="Knight|Tutorial")
	void PrepareForBriefing();

	/** 가이드 전투 단계(카운터·약공격 콤보·그로기·차지 등): 무적 해제 + LastStand 활성(HP >= 1 유지, OnResolvedPlayerHit 정상 발화, 조기 탈진/분노 차단). */
	UFUNCTION(BlueprintCallable, Category="Knight|Tutorial")
	void BeginGuidedPractice();

	/** 자유전투 단계 전환. bEnableLastStand가 true면 HP 0 도달 시 탈진(OnExhausted) → FinishAbilityClass 마무리(OnDied) 흐름을 켠다. */
	UFUNCTION(BlueprintCallable, Category="Knight|Tutorial")
	void BeginFreePractice(bool bEnableLastStand = false);

	void EngagePlayer(APawn& Player);

	UFUNCTION(BlueprintPure, Category="Knight|Tutorial")
	bool IsGuidedPractice() const { return bGuidedPractice; }

	UFUNCTION(BlueprintPure, Category="Knight|Tutorial")
	bool IsBriefingInvulnerable() const { return bBriefingInvulnerable; }

	UFUNCTION(BlueprintPure, Category="Knight|Tutorial")
	bool IsLastStandEnabled() const { return bLastStand; }

	/** 자유 전투 중 체력이 이 값 아래로 내려가면 피격 처리 뒤 되돌린다(0이면 끔). 남은 수업이 있는 동안 탈진을 미룬다. */
	void SetHealthFloor(float Floor) { HealthFloor = FMath::Max(0.f, Floor); }
	float GetHealthFloor() const { return HealthFloor; }
	void AllowFinishingHit() { bAcceptFinisher = bExhaustedForFinish; }
	bool HasConfirmedFinisher() const { return bFinishing; }
	void HoldKnockdown(bool bHold) { bHoldKnockdown = bHold; }
	bool ShouldHoldKnockdown() const { return bHoldKnockdown; }
	DECLARE_MULTICAST_DELEGATE_TwoParams(FPlayerDamage, const UGameplayAbility*, float);
	FPlayerDamage OnResolvedPlayerHit;
	void NotifyResolvedDamage(const FGameplayEffectSpec& Spec, float Damage);

	// ---- 명령 ----

	/** 끄면 추격·공격을 멈추고 제자리에서 피격·반응만 한다. ForceAttack은 꺼져 있어도 쓸 수 있다. */
	UFUNCTION(BlueprintCallable, Category="Knight|Tutorial")
	void SetAIEnabled(bool bEnabled);

	UFUNCTION(BlueprintPure, Category="Knight|Tutorial")
	bool IsAIEnabled() const { return bAIEnabled; }

	/** 자유 AI가 고를 수 있는 공격을 이 허용 태그들로 바꾼다(AttackAllowTags 중 일부). 비우면 아무 공격도 고르지 않는다. */
	UFUNCTION(BlueprintCallable, Category="Knight|Tutorial", meta=(GameplayTagFilter="State.Monster.Tutorial.Allow"))
	void SetAllowedAttacks(FGameplayTagContainer AllowTags);

	/** 모든 공격을 다시 허용한다(AttackAllowTags 전부). */
	UFUNCTION(BlueprintCallable, Category="Knight|Tutorial")
	void AllowAllAttacks();

	/** 전체 허용 공격(AttackAllowTags) 중 일부만 허용된 상태인가(튜토리얼 최초 가드 수업 전 제한 구간). */
	bool IsRestrictedToAttackSubset() const { return !bGuidedPractice && !AttackAllowTags.IsEmpty() && !GrantedAllowTags.HasAll(AttackAllowTags); }

	/** 지정한 공격 GA를 바로 발동한다. 진행 중인 다른 공격은 끊는다. 반응(그로기 등) 중이거나 사망해 발동하지 못하면 false. */
	UFUNCTION(BlueprintCallable, Category="Knight|Tutorial")
	bool ForceAttack(TSubclassOf<UGameplayAbility> Attack);

	/** 분노에 들어간다(Rage를 가득 채움 → 반응이 끝나면 분노 포효와 분노 공격 허용). */
	UFUNCTION(BlueprintCallable, Category="Knight|Tutorial")
	void EnterRage();

	/** 몬스터만 멈춘다(애니메이션, 이동, 공격 시계, AI). 플레이어 입력과 시간은 그대로 흐른다. */
	UFUNCTION(BlueprintCallable, Category="Knight|Tutorial")
	void Freeze();

	UFUNCTION(BlueprintCallable, Category="Knight|Tutorial")
	void Resume();

	UFUNCTION(BlueprintPure, Category="Knight|Tutorial")
	bool IsFrozen() const { return bFrozen; }

	/** 체력 0에서 탈진 루프에 들어가고 무기 스킬로만 쓰러지게 할지. 끄면 일반 몬스터처럼 바로 죽는다. */
	UFUNCTION(BlueprintCallable, Category="Knight|Tutorial")
	void SetLastStandEnabled(bool bEnabled);

	UFUNCTION(BlueprintPure, Category="Knight|Tutorial")
	bool IsExhaustedForFinish() const { return bExhaustedForFinish; }

	// ---- 이벤트 ----

	/** 공격 GA 발동(Ability.Attack). */
	UPROPERTY(BlueprintAssignable, Category="Knight|Tutorial")
	FknightTutorialMonsterAttackEvent OnAttackStarted;

	/** 공격 GA 종료. 그 공격 동안 플레이어가 퍼펙트 가드에 성공했는지 함께 알린다(실패 시 반복 판단). */
	UPROPERTY(BlueprintAssignable, Category="Knight|Tutorial")
	FknightTutorialMonsterAttackEndedEvent OnAttackEnded;

	/** 공격 몽타주의 Knight Tutorial Pause Point 노티파이: 안내를 위해 멈추기 좋은 순간(퍼펙트 가드 타이밍, 점프 낙하 직전). */
	UPROPERTY(BlueprintAssignable, Category="Knight|Tutorial")
	FknightTutorialMonsterPausePointEvent OnPausePoint;

	/** 플레이어가 이 몬스터의 공격을 퍼펙트 가드했다(Event.Parried). */
	UPROPERTY(BlueprintAssignable, Category="Knight|Tutorial")
	FknightTutorialMonsterAttackEvent OnPerfectGuarded;

	/** 이 몬스터의 공격이 플레이어 체력을 깎았다. */
	UPROPERTY(BlueprintAssignable, Category="Knight|Tutorial")
	FknightTutorialMonsterAttackEvent OnPlayerHit;

	/** 그로기(다운) 시작 / 일어남. */
	UPROPERTY(BlueprintAssignable, Category="Knight|Tutorial")
	FknightTutorialMonsterEvent OnGroggyStart;

	UPROPERTY(BlueprintAssignable, Category="Knight|Tutorial")
	FknightTutorialMonsterEvent OnGroggyEnd;

	/** 분노 시작(State.Monster.Enraged). */
	UPROPERTY(BlueprintAssignable, Category="Knight|Tutorial")
	FknightTutorialMonsterEvent OnRageStart;

	/** 체력 0 → 탈진 루프 시작. 이후 무기 스킬로만 마무리된다. */
	UPROPERTY(BlueprintAssignable, Category="Knight|Tutorial")
	FknightTutorialMonsterEvent OnExhausted;

	/** 사망. */
	UPROPERTY(BlueprintAssignable, Category="Knight|Tutorial")
	FknightTutorialMonsterEvent OnDied;

	/** 몽타주 노티파이가 부른다. */
	void NotifyPausePoint(FName Point);
	inline static const FName DiveApproach = TEXT("DiveApproach");
	inline static const FName GuardSwing = TEXT("GuardSwing");
	inline static const FName GuardWindup = TEXT("GuardWindup");
	inline static const FName BeforeAreaImpact = TEXT("BeforeAreaImpact");
	/** 구르기를 가르칠 돌진이 출발 순간 타깃과 너무 가까워 수업 없이 돌진한다(튜토리얼이 수업을 다음 돌진으로 미룬다). */
	inline static const FName ChargeTooClose = TEXT("ChargeTooClose");

	/** 구르기를 가르칠 돌진이 출발할 때 이 거리(cm)보다 가까우면 그 돌진의 수업을 건너뛴다. 0이면 끈다. 튜토리얼 진행이 정한다. */
	void SetChargeLessonMinRange(float Range) { ChargeLessonMinRange = Range; }
	float GetChargeLessonMinRange() const { return ChargeLessonMinRange; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** 이 몬스터의 공격 GA들이 Selection.RequiredOwnerTags로 요구하는 허용 태그 전부. 시작할 때 모두 붙인다(자유 AI). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Tutorial", meta=(Categories="State.Monster.Tutorial.Allow"))
	FGameplayTagContainer AttackAllowTags;

	/** 시작할 때 탈진 마무리를 켤지. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Tutorial")
	bool bLastStandOnStart = true;

	/** 이 어빌리티(와 자식)의 피해만 탈진한 몬스터를 쓰러뜨린다. 비우면 모든 무기 스킬을 허용한다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Tutorial")
	TSubclassOf<UGameplayAbility> FinishAbilityClass;

	/** 탈진할 때 거는 효과. 비우면 몬스터 정의의 ExhaustEffect. 지속 시간은 무한으로 두는 편이 좋다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Tutorial")
	TSubclassOf<class UGameplayEffect> ExhaustEffectOverride;

private:
	AknightMonsterCharacterBase* GetMonster() const;
	UAbilitySystemComponent* GetASC() const;
	void ApplyAllowTags(const FGameplayTagContainer& Tags);
	void SetBriefingInvulnerable(bool bInvulnerable);
	void BindPlayer();
	void StartAttackRest();
	void ClearAttackRest();

	void HandleAbilityActivated(UGameplayAbility* Ability);
	void HandleAbilityEnded(const FAbilityEndedData& Data);
	void HandleParried(const FGameplayEventData* Payload);
	void HandleKnockdownChanged(const FGameplayTag Tag, int32 NewCount);
	void HandleEnragedChanged(const FGameplayTag Tag, int32 NewCount);
	void HandlePlayerDamaged(AActor* Instigator, AActor* Causer, const FGameplayEffectSpec* Spec, float Magnitude, float OldValue, float NewValue);
	UFUNCTION()
	void HandleDefeated(AknightMonsterCharacterBase* Monster, AActor* Killer);

	void EnterExhausted();
	void Finish(AActor* Killer);

	UPROPERTY(Transient)
	FGameplayTagContainer GrantedAllowTags;

	TWeakObjectPtr<UGameplayAbility> CurrentAttack;
	TSubclassOf<UGameplayAbility> CurrentAttackClass;
	bool bCurrentAttackParried = false;
	TWeakObjectPtr<UAbilitySystemComponent> AttackRestASC;
	FTimerHandle AttackRestTimer;

	TWeakObjectPtr<const class UknightCoreAttributeSet> BoundPlayerSet;
	FDelegateHandle PlayerDamagedHandle;
	FDelegateHandle ActivatedHandle;
	FDelegateHandle EndedHandle;
	FDelegateHandle ParriedHandle;
	FDelegateHandle KnockdownHandle;
	FDelegateHandle EnragedHandle;

	bool bGuidedPractice = false;
	bool bBriefingInvulnerable = false;
	bool bAppliedBriefingInvulnerableTag = false;
	bool bHoldKnockdown = false;
	bool bFinishing = false;
	bool bAcceptFinisher = false;
	bool bAIEnabled = true;
	bool bFrozen = false;
	float FrozenRestoreDilation = 1.f;
	bool bLastStand = false;
	bool bLastStandConfigured = false;
	bool bExhaustedForFinish = false;
	float ChargeLessonMinRange = 0.f;
	float HealthFloor = 0.f;
};
