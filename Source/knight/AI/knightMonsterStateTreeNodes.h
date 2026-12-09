#pragma once

#include "CoreMinimal.h"
#include "GameplayAbilitySpecHandle.h"
#include "GameplayTagContainer.h"
#include "StateTreeConditionBase.h"
#include "StateTreeEvaluatorBase.h"
#include "StateTreeTaskBase.h"
#include "knightMonsterStateTreeNodes.generated.h"

class AknightMonsterCharacterBase;
class UAnimMontage;
class UAbilitySystemComponent;

/*
 * 몬스터용 StateTree 구성 요소. 의도한 구성은 다음과 같다.
 *   Evaluator  Knight Monster Target   -> 타깃, 거리, 각도, 공중 여부, 체력, 분노 상태를 출력한다
 *   Conditions 위 출력에 바인딩한 엔진 Float/Bool 비교 노드, Knight Has Gameplay Tag, Knight Can Use Ability
 *   Tasks      접근은 엔진 Move To, 회전은 Knight Face Target, 기술 사용은 Knight Activate Ability
 * 공격은 GAS 어빌리티로 유지하므로 타격 판정, 피해, 반응이 플레이어와 같은 규칙을 따른다.
 */

USTRUCT()
struct FknightMonsterTargetEvaluatorInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Context")
	TObjectPtr<AknightMonsterCharacterBase> Monster;

	UPROPERTY(EditAnywhere, Category="Output")
	TObjectPtr<AActor> Target;

	UPROPERTY(EditAnywhere, Category="Output")
	bool bHasTarget = false;

	/** 타깃까지의 수평 거리(cm). */
	UPROPERTY(EditAnywhere, Category="Output")
	float Distance = 0.f;

	/** 몬스터 정면에서 타깃까지의 부호 있는 yaw(도). 양수면 오른쪽이다. */
	UPROPERTY(EditAnywhere, Category="Output")
	float AngleToTarget = 0.f;

	/** |AngleToTarget|. 엔진 Float 비교 노드로 "옆·뒤에 있다"를 검사할 때 쓴다. */
	UPROPERTY(EditAnywhere, Category="Output")
	float AbsAngleToTarget = 0.f;

	/** 타깃 높이에서 몬스터 높이를 뺀 값(cm). */
	UPROPERTY(EditAnywhere, Category="Output")
	float HeightDifference = 0.f;

	/** 타깃에 State.Airborne이 있다(부스트 비행 또는 점프). 대공 기술을 고른다. */
	UPROPERTY(EditAnywhere, Category="Output")
	bool bTargetAirborne = false;

	/** 0..1 범위 */
	UPROPERTY(EditAnywhere, Category="Output")
	float HealthPercent = 1.f;

	UPROPERTY(EditAnywhere, Category="Output")
	bool bEnraged = false;

	UPROPERTY(EditAnywhere, Category="Output")
	bool bExhausted = false;

	/** 반응(다운, 경직, 포효)이나 제자리를 지키는 기술이 진행 중이다: State.Monster.Reacting / HoldPosition. 행동하지 말고 기다린다. */
	UPROPERTY(EditAnywhere, Category="Output")
	bool bIsReacting = false;

	/** 몬스터 정의(UknightMonsterDefinition)의 AI 거리. 공용 StateTree가 몬스터 크기에 맞춰 추격·원거리 판단을 하도록 바인딩한다. */
	UPROPERTY(EditAnywhere, Category="Output")
	float ChaseStopDistance = 900.f;

	UPROPERTY(EditAnywhere, Category="Output")
	float RangedMinDistance = 533.f;

	UPROPERTY(EditAnywhere, Category="Output")
	float RangedMaxDistance = 2000.f;

	/** 몬스터 정의의 RecoverRetreatChance. Recover 상태의 물러나기 확률 조건(엔진 Random의 Threshold)에 바인딩한다. */
	UPROPERTY(EditAnywhere, Category="Output")
	float RecoverRetreatChance = 0.f;

	/** ChaseStopDistance + 몬스터 정의의 SpacingDistanceSlack. Spacing 상태의 거리 조건에 바인딩한다. */
	UPROPERTY(EditAnywhere, Category="Output")
	float SpacingMaxDistance = 1300.f;

	/** 플레이어 상태 반응(Punish) 조건. 수리 중(State.Repairing). */
	UPROPERTY(EditAnywhere, Category="Output")
	bool bPunishRepair = false;

	/** 몬스터 정의의 PunishFleeTime 이상 계속 멀어지고 PunishFleeDistance 이상 떨어져 있다. */
	UPROPERTY(EditAnywhere, Category="Output")
	bool bPunishFlee = false;

	/** 몬스터 정의의 PunishGuardTime 이상 가드를 계속 올리고 있다. */
	UPROPERTY(EditAnywhere, Category="Output")
	bool bPunishGuard = false;

	/** 위 셋 중 하나라도 참. 쉬기·간 보기·추격 상태가 Punish로 넘어가는 전이에 바인딩한다. */
	UPROPERTY(EditAnywhere, Category="Output")
	bool bPunishAny = false;
};

USTRUCT(meta=(DisplayName="Knight Monster Target", Category="Knight"))
struct KNIGHT_API FknightStateTreeMonsterTargetEvaluator : public FStateTreeEvaluatorCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FknightMonsterTargetEvaluatorInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	virtual void TreeStart(FStateTreeExecutionContext& Context) const override;
	virtual void Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;

private:
	static void Update(FInstanceDataType& InstanceData);
};

////////////////////////////////////////////////////////////////////

USTRUCT()
struct FknightActivateAbilityTaskInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Context")
	TObjectPtr<AActor> Actor;

	/** 선택 사항. Evaluator의 Target에 바인딩하면 몬스터 공격을 사거리, 각도, 공중 규칙으로 거른다. */
	UPROPERTY(EditAnywhere, Category="Input", meta=(Optional))
	TObjectPtr<AActor> Target;

	/** 에셋 태그가 이 태그를 모두 만족하는 어빌리티가 후보가 된다. */
	UPROPERTY(EditAnywhere, Category="Parameter")
	FGameplayTagContainer AbilityTags;

	/** 어빌리티가 끝나기 전에 상태를 벗어나면 취소한다(전이가 기술을 끊는 경우). */
	UPROPERTY(EditAnywhere, Category="Parameter")
	bool bCancelOnExit = true;

	/**
	 * 쓸 수 있는 것이 없을 때(모두 쿨다운 중이거나 타깃이 사거리 밖) 이 시간만큼 기다린 뒤 실패한다.
	 * 트리가 매 프레임 공격 상태에 다시 들어가지 않게 하기 위함이다. 0이면 즉시 실패한다.
	 */
	UPROPERTY(EditAnywhere, Category="Parameter", meta=(ClampMin=0, Units="s"))
	float RetryDelay = 0.5f;

	/**
	 * 몬스터가 달려오다 들어왔으면 걷는 속도까지 감속(이동 컴포넌트의 RunBrakingDeceleration)할 때까지 최대 이 시간(초)
	 * 기다린 뒤 공격을 고른다. 달리는 자세에서 바로 공격 몽타주로 넘어가면 몸이 뚝 멈추기 때문이다. 0이면 기다리지 않는다.
	 */
	UPROPERTY(EditAnywhere, Category="Parameter", meta=(ClampMin=0, Units="s"))
	float MaxStopWaitTime = 1.f;

	/**
	 * 켜면 몬스터 공격이 끝난 뒤 MonsterDefinition의 AttackRestTime만큼 이 Task 안에서 서 있다가 성공한다(예전 방식).
	 * 끄면 공격(과 연계)이 끝나는 즉시 성공하고, 공격 사이 틈은 다음 상태(Recover)가 맡는다.
	 */
	UPROPERTY(EditAnywhere, Category="Parameter")
	bool bRestAfterAttack = true;

	FGameplayAbilitySpecHandle ActiveHandle;
	FDelegateHandle EndedDelegateHandle;
	TWeakObjectPtr<UAbilitySystemComponent> AbilitySystem;
	double FailAtTime = -1.0;
	/** 발동한 몬스터 공격이 끝난 뒤 쉴 시간(MonsterDefinition의 AttackRestTime). 0이면 어빌리티가 끝나는 즉시 성공한다. */
	float RestTime = 0.f;
	double SucceedAtTime = -1.0;
	/** 0 이상이면 달리기 감속을 기다리는 중이고, 이 시각까지만 기다린다. */
	double StopWaitUntil = -1.0;
	/** 감속을 기다린 뒤 다시 고를 때 한 번 더 기다리지 않게 한다(시간이 다 됐는데 아직 빠른 경우). */
	bool bStopWaitDone = false;
	/** 발동한 공격이 연계(FollowUpAttacks)를 가질 수 있어 끝난 뒤 Tick에서 이어 쓸지 본다. 이어 쓴 공격은 다시 잇지 않는다. */
	bool bMayFollowUp = false;
	/** 공격 전에 도는 회전 몽타주(몬스터 정의의 AttackTurnMontageMinAngle). 끝나면 PendingHandle을 발동한다. */
	TWeakObjectPtr<UAnimMontage> PreTurnMontage;
	FGameplayAbilitySpecHandle PendingHandle;
	/** PendingHandle이 연계인가. 연계면 발동하지 못해도 다시 고르지 않고 쉬는 시간으로 넘어간다. */
	bool bPendingFollowUp = false;
	float PreTurnStartYaw = 0.f;
	/** 지금까지 워프 목표로 잡은 회전량(PreTurnStartYaw 기준). */
	float PreTurnAmount = 0.f;
	/** 바라볼 방향을 타깃 방향에서 튼 각도(공격의 StartTurnYaw). */
	float PreTurnYawOffset = 0.f;
};

/**
 * 액터의 GAS 어빌리티 하나를 발동하고, 그 어빌리티가 끝나면 성공한다(취소되었거나 아무것도 시작하지
 * 못하면 실패). 몬스터 공격(UknightGameplayAbility_MonsterAttack)은 Selection이 현재 타깃을 허용하는 것들 중
 * 가중치 랜덤으로 고른다. 조건에 맞는 다른 어빌리티는 가중치 1로 친다.
 * bRestAfterAttack이면 몬스터 공격이 끝난 뒤 MonsterDefinition의 AttackRestTime(2페이즈는 Phase2AttackRestTime)만큼 더 서 있다가 성공한다.
 * AbilityTags에 Ability.Move가 없으면 이동 행동(Ability.Move 태그 어빌리티)은 후보에서 뺀다. 이동 행동은 그 태그로 따로 고른다.
 * 끝난 공격에 연계(FollowUpAttacks)가 있으면 쉬지 않고 이어 쓰고, 그 공격이 끝날 때까지 기다린다.
 */
USTRUCT(meta=(DisplayName="Knight Activate Ability", Category="Knight"))
struct KNIGHT_API FknightStateTreeActivateAbilityTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	FknightStateTreeActivateAbilityTask()
	{
		// Tick은 재시도 대기, 연계, 공격 뒤 쉬는 시간을 끝내는 용도로만 쓴다. 실행 중인 어빌리티는 종료 델리게이트로 Task를 끝낸다.
		bShouldCallTick = true;
	}

	using FInstanceDataType = FknightActivateAbilityTaskInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

private:
	/** Handle이 끝나는 것을 지켜본다(취소되면 실패, 쉬는 시간·연계가 없으면 바로 성공). 이전 바인딩은 푼다. */
	static void BindAbilityEnded(FStateTreeExecutionContext& Context, FInstanceDataType& InstanceData, FGameplayAbilitySpecHandle Handle);
	/** 방금 끝난 공격의 연계를 하나 발동한다(회전 몽타주를 먼저 시작했어도). 발동했으면 true. */
	static bool TryFollowUp(FStateTreeExecutionContext& Context, FInstanceDataType& InstanceData);
	/** 고른 공격을 발동한 뒤의 공통 처리(쉬는 시간, 연계 여부, 종료 바인딩). 즉발 기술처럼 이미 끝났으면 Succeeded. */
	static EStateTreeRunStatus HandleAttackActivated(FStateTreeExecutionContext& Context, FInstanceDataType& InstanceData, FGameplayAbilitySpecHandle Handle);
	/**
	 * Handle 공격이 시작하며 몬스터 정의의 AttackTurnMontageMinAngle 이상 돌아야 하면 회전 몽타주를 먼저 재생하고 true.
	 * 몽타주가 끝나면 Tick이 FinishPreAttackTurn으로 발동한다.
	 */
	static bool TryStartPreAttackTurn(FInstanceDataType& InstanceData, FGameplayAbilitySpecHandle Handle, bool bFollowUp);
	EStateTreeRunStatus FinishPreAttackTurn(FStateTreeExecutionContext& Context, FInstanceDataType& InstanceData) const;
};

////////////////////////////////////////////////////////////////////

USTRUCT()
struct FknightFaceTargetTaskInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Context")
	TObjectPtr<AknightMonsterCharacterBase> Monster;

	/** 보통 Knight Monster Target Evaluator의 Target 출력에 바인딩한다. */
	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<AActor> Target;

	UPROPERTY(EditAnywhere, Category="Parameter", meta=(ClampMin=1, Units="deg"))
	float TurnRate = 90.f;

	UPROPERTY(EditAnywhere, Category="Parameter", meta=(ClampMin=0, Units="deg"))
	float Tolerance = 10.f;

	/** 이 시간이 지나면 다 돌지 못해도 성공으로 끝낸다(타깃이 계속 옆으로 돌 때 공격이 영영 안 나가지 않게). 0이면 제한 없음. */
	UPROPERTY(EditAnywhere, Category="Parameter", meta=(ClampMin=0, Units="s"))
	float MaxTime = 1.5f;

	/**
	 * 지금 각도에서 쓸 수 있는 옆·뒤 공격(Selection.MinAngle이 있는 옆·뒤 전용 공격, 또는 타깃이 TurnMontageMinAngle 이상
	 * 벗어났을 때 MaxAngle 180으로 둘레 전체를 덮는 주변 범위 공격)이 있으면 돌지 않고 바로 성공한다.
	 * 옆·뒤 전용 공격은 돌아서 타깃을 정면에 두면 고를 수 없게 되고, 주변 범위 공격은 돌 필요 없이 바로 쓰는 게 반응이 빠르기 때문이다.
	 */
	UPROPERTY(EditAnywhere, Category="Parameter")
	bool bSkipForSideAttacks = true;

	/**
	 * 건너뛸 근거로 볼 옆·뒤 공격의 태그. 이어지는 Knight Activate Ability의 AbilityTags와 같게 둔다(원거리 상태의 조준이면
	 * Ability.Attack.Ranged). 다음 단계가 쓸 수 없는 공격 때문에 건너뛰면 아무것도 못 하고 다시 들어오는 루프가 된다. 비면 모든 공격.
	 */
	UPROPERTY(EditAnywhere, Category="Parameter", meta=(EditCondition="bSkipForSideAttacks"))
	FGameplayTagContainer SideAttackTags;

	float ElapsedTime = 0.f;
	/** 재생 중인 회전 몽타주(몬스터 정의의 TurnLeft/RightMontage). */
	TWeakObjectPtr<UAnimMontage> TurnMontage;
	float TurnStartYaw = 0.f;
	/** 지금까지 워프 목표로 잡은 회전량(시작 yaw 기준, 부호 = 몽타주 방향). 다음 각도는 여기서 이어서 잰다. */
	float TurnAmount = 0.f;
	/** 회전 몽타주가 없는 고정 자세 몬스터가 백홉 불가 시 전진 호 걷기로 회전 중인지. */
	bool bWalkArcTurning = false;
	/** 이번 태스크 안에서 측면 응시 백홉이 실행되었는지(착지 후 즉시 성공 처리). */
	bool bHadBackHop = false;
};

/**
 * 몬스터를 제자리에서 타깃 쪽으로 돌리고, 타깃을 바라보면 성공한다.
 * 몬스터 정의에 회전 몽타주가 있고 타깃이 TurnMontageMinAngle 이상 벗어나 있으면 몽타주로 돌고(발을 디디며 돈다),
 * 남은 작은 각도는 이동 컴포넌트의 보간 회전으로 맞추고, 관성 회전까지 멈춘 뒤에 성공한다. MaxTime은 몽타주가 끝난 뒤부터 센다.
 */
USTRUCT(meta=(DisplayName="Knight Face Target", Category="Knight"))
struct KNIGHT_API FknightStateTreeFaceTargetTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	FknightStateTreeFaceTargetTask()
	{
		bShouldCallTick = true;
	}

	using FInstanceDataType = FknightFaceTargetTaskInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

private:
	static bool TryStartTurnMontage(FInstanceDataType& InstanceData);
	static bool IsTurnMontagePlaying(const FInstanceDataType& InstanceData);
	static void UpdateTurnWarpTarget(FInstanceDataType& InstanceData);
};

////////////////////////////////////////////////////////////////////

USTRUCT()
struct FknightRestTaskInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Context")
	TObjectPtr<AknightMonsterCharacterBase> Monster;

	/** 보통 Knight Monster Target Evaluator의 Target 출력에 바인딩한다. 비어 있으면 몸을 돌리지 않고 서 있기만 한다. */
	UPROPERTY(EditAnywhere, Category="Input", meta=(Optional))
	TObjectPtr<AActor> Target;

	/**
	 * 0보다 크면 이 시간만큼 쉰다. 0이면 몬스터 정의의 AttackRestTime~AttackRestTimeMax 사이에서 고른다
	 * (2페이즈는 Phase2AttackRestTime~Phase2AttackRestTimeMax).
	 */
	UPROPERTY(EditAnywhere, Category="Parameter", meta=(ClampMin=0, Units="s"))
	float Duration = 0.f;

	/** 쉬는 동안 타깃 쪽으로 도는 속도. 공격 전 조준(Knight Face Target)보다 느리게 두어 노려보는 느낌을 준다. 0이면 돌지 않는다. */
	UPROPERTY(EditAnywhere, Category="Parameter", meta=(ClampMin=0, Units="deg"))
	float TurnRate = 45.f;

	/**
	 * 타깃이 정면에서 이 각도 안에 있을 때만 돈다. 더 벗어나 있으면 발을 디디지 않고 미끄러지며 크게 도는 모습이 되므로 서 있기만 하고,
	 * 큰 회전은 다음 공격 전 조준(회전 몽타주)에 맡긴다.
	 */
	UPROPERTY(EditAnywhere, Category="Parameter", meta=(ClampMin=0, ClampMax=180, Units="deg"))
	float MaxTurnAngle = 60.f;

	UPROPERTY(EditAnywhere, Category="Parameter", meta=(ClampMin=0, Units="deg"))
	float Tolerance = 10.f;

	float RemainingTime = 0.f;
	bool bHadBackHop = false;
	/** 쉬는 동안 쓰는 이동 행동(몬스터 정의의 RestMoveTags). 끝날 때까지는 쉬는 시간이 다 돼도 기다린다. */
	FGameplayAbilitySpecHandle RestMoveHandle;
};

/**
 * 공격 사이 틈. 정해진 시간 동안 서서 타깃 쪽으로 천천히 몸을 돌리고(노려보기), 시간이 다 되면 성공한다.
 * Recover 상태에서 물러나기·돌아보기 조건에 맞지 않을 때 쓴다. 시간이 0이면 바로 성공한다.
 * 몬스터 정의에 쉬는 동안의 행동 확률(RestBackHopChance, RestMoveChance)이 있으면 들어올 때 한 번 굴려서
 * 뒤로 뛰거나(BackHop) 이동 행동(예: 타깃 둘레 걷기)을 쓴다. 둘 다 0이면 예전처럼 서 있기만 한다.
 */
USTRUCT(meta=(DisplayName="Knight Rest", Category="Knight"))
struct KNIGHT_API FknightStateTreeRestTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	FknightStateTreeRestTask()
	{
		bShouldCallTick = true;
	}

	using FInstanceDataType = FknightRestTaskInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

private:
	/** 몬스터 정의의 확률대로 쉬는 동안의 행동을 하나 시작한다. 시작했으면 true. */
	static bool TryStartRestAction(FInstanceDataType& InstanceData);
};

////////////////////////////////////////////////////////////////////

USTRUCT()
struct FknightHasGameplayTagConditionInstanceData
{
	GENERATED_BODY()

	/** ASC가 있는 아무 액터. 몬스터 자신이나 Evaluator가 준 타깃. */
	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<AActor> Actor;

	UPROPERTY(EditAnywhere, Category="Parameter")
	FGameplayTagContainer Tags;

	/** true면 액터에 Tags가 모두 있어야 한다. false면 하나만 있어도 된다. */
	UPROPERTY(EditAnywhere, Category="Parameter")
	bool bRequireAll = false;

	UPROPERTY(EditAnywhere, Category="Parameter")
	bool bInvert = false;
};

/** 액터 ASC의 게임플레이 태그를 검사한다(State.Monster.Enraged, State.HitReact, 타깃의 State.Flying 등). */
USTRUCT(meta=(DisplayName="Knight Has Gameplay Tag", Category="Knight"))
struct KNIGHT_API FknightStateTreeHasGameplayTagCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FknightHasGameplayTagConditionInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
};

////////////////////////////////////////////////////////////////////

USTRUCT()
struct FknightCanUseAbilityConditionInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Context")
	TObjectPtr<AActor> Actor;

	/** Evaluator의 Target에 바인딩한다. 몬스터 공격의 사거리와 각도를 이 타깃 기준으로 본다. */
	UPROPERTY(EditAnywhere, Category="Input", meta=(Optional))
	TObjectPtr<AActor> Target;

	/** Knight Activate Ability와 같은 규칙: 에셋 태그가 이 태그를 모두 만족하는 어빌리티가 후보다. */
	UPROPERTY(EditAnywhere, Category="Parameter")
	FGameplayTagContainer AbilityTags;

	/** 각도 제한을 무시한다. 발동 전에 Knight Face Target으로 몸을 돌리는 상태에 쓴다. */
	UPROPERTY(EditAnywhere, Category="Parameter")
	bool bIgnoreAngle = true;

	UPROPERTY(EditAnywhere, Category="Parameter")
	bool bInvert = false;
};

/**
 * Knight Activate Ability가 지금 고를 수 있는 어빌리티가 있는지 검사한다(사거리, 쿨다운, 소유 태그).
 * 추적 중 원거리 공격으로 끼어드는 전이처럼, 쿨다운 중이면 상태를 오가지 않아야 하는 곳에 쓴다.
 */
USTRUCT(meta=(DisplayName="Knight Can Use Ability", Category="Knight"))
struct KNIGHT_API FknightStateTreeCanUseAbilityCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FknightCanUseAbilityConditionInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
};
