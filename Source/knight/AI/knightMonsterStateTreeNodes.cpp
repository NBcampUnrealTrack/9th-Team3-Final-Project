#include "AI/knightMonsterStateTreeNodes.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "Abilities/GameplayAbility.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "MotionWarpingComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDefinition.h"
#include "Monster/knightMonsterMovementComponent.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "Monster/knightMonsterTurn.h"
#include "StateTreeAsyncExecutionContext.h"
#include "StateTreeExecutionContext.h"
#include "System/knightGameplayTags.h"
#include "Tutorial/knightTutorialMonsterComponent.h"
#include "knight.h"
#include "knightPerfCounters.h"

namespace knightMonsterStateTree
{
	/** 연계 공격은 앞 공격의 일부라 공격 뒤 휴식(튜토리얼)에 막히지 않게, 발동·확인하는 동안만 연계 표시를 켠다. */
	struct FFollowUpActivationScope
	{
		explicit FFollowUpActivationScope(AActor* Actor, const bool bFollowUp)
			: Monster(bFollowUp ? Cast<AknightMonsterCharacterBase>(Actor) : nullptr)
		{
			if (Monster)
			{
				Monster->SetActivatingFollowUp(true);
			}
		}
		~FFollowUpActivationScope()
		{
			if (Monster)
			{
				Monster->SetActivatingFollowUp(false);
			}
		}
		AknightMonsterCharacterBase* Monster;
	};

	/**
	 * 이동 행동(Ability.Move 태그: 뒷걸음, 물러나기)은 공격 후보에서 뺀다. 공격을 고르는 상태(Ability.Attack)가 옆걸음·뒷걸음을
	 * 확률로 섞지 않고, 공격 사이 상태가 이동 행동을 Ability.Move 태그로 따로 고르게 하기 위함이다.
	 * 이동 행동도 Ability.Attack을 함께 가진다(반응 어빌리티가 공격과 똑같이 끊고 막도록).
	 */
	static bool IsExcludedMove(const UGameplayAbility& Ability, const FGameplayTagContainer& RequestedTags)
	{
		return Ability.GetAssetTags().HasTag(knightGameplayTags::Ability_Move) && !RequestedTags.HasTag(knightGameplayTags::Ability_Move);
	}
}

// Knight Monster Target

void FknightStateTreeMonsterTargetEvaluator::TreeStart(FStateTreeExecutionContext& Context) const
{
	Update(Context.GetInstanceData(*this));
}

void FknightStateTreeMonsterTargetEvaluator::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	KNIGHT_PERF_SCOPE("Monster.Evaluator");
	KNIGHT_PERF_COUNT("Monster.EvaluatorUpdates", 1);
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	Update(InstanceData);
	if (InstanceData.Monster)
	{
		InstanceData.Monster->UpdateSideGlare(DeltaTime, InstanceData.Target);
	}
}

void FknightStateTreeMonsterTargetEvaluator::Update(FInstanceDataType& InstanceData)
{
	const AknightMonsterCharacterBase* const Monster = InstanceData.Monster;
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;

	InstanceData.Target = Target;
	InstanceData.bHasTarget = Target != nullptr;
	if (Target)
	{
		const FVector ToTarget = Target->GetActorLocation() - Monster->GetActorLocation();
		InstanceData.Distance = ToTarget.Size2D();
		InstanceData.HeightDifference = ToTarget.Z;
		const float TargetYaw = ToTarget.GetSafeNormal2D().Rotation().Yaw;
		InstanceData.AngleToTarget = FRotator::NormalizeAxis(TargetYaw - Monster->GetActorRotation().Yaw);
		InstanceData.AbsAngleToTarget = FMath::Abs(InstanceData.AngleToTarget);
		const UAbilitySystemComponent* const TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target);
		InstanceData.bTargetAirborne = TargetASC && TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Airborne);
	}
	else
	{
		InstanceData.Distance = 0.f;
		InstanceData.HeightDifference = 0.f;
		InstanceData.AngleToTarget = 0.f;
		InstanceData.AbsAngleToTarget = 0.f;
		InstanceData.bTargetAirborne = false;
	}

	const UAbilitySystemComponent* const ASC = Monster ? Monster->GetAbilitySystemComponent() : nullptr;
	if (ASC)
	{
		bool bFound = false;
		const float Health = ASC->GetGameplayAttributeValue(UknightCoreAttributeSet::GetHealthAttribute(), bFound);
		const float MaxHealth = ASC->GetGameplayAttributeValue(UknightCoreAttributeSet::GetMaxHealthAttribute(), bFound);
		InstanceData.HealthPercent = MaxHealth > 0.f ? Health / MaxHealth : 0.f;
		InstanceData.bEnraged = ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged);
		InstanceData.bExhausted = ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Exhausted);
		// 제자리를 지키는 기술(State.Monster.HoldPosition)도 반응처럼 기다린다. StateTree 밖에서 발동해 공격 상태가 붙잡아 두지 않기 때문이다.
		InstanceData.bIsReacting = ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Reacting)
			|| ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_HoldPosition);
	}

	if (const UknightMonsterDefinition* const Definition = Monster ? Monster->GetMonsterDefinition() : nullptr)
	{
		InstanceData.ChaseStopDistance = Definition->AirChaseStopDistance > 0.f && ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Airborne)
			? Definition->AirChaseStopDistance : Definition->ChaseStopDistance;
		InstanceData.RangedMinDistance = Definition->RangedMinDistance;
		InstanceData.RangedMaxDistance = Definition->RangedMaxDistance;
		InstanceData.RecoverRetreatChance = Definition->RecoverRetreatChance;
		InstanceData.SpacingMaxDistance = InstanceData.ChaseStopDistance + Definition->SpacingDistanceSlack;
	}

	const UknightMonsterDefinition* const Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	const UAbilitySystemComponent* const TargetASC = Target ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target) : nullptr;
	InstanceData.bPunishRepair = TargetASC && TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Repairing);
	InstanceData.bPunishFlee = Definition && Targeting && Definition->PunishFleeTime > 0.f
		&& Targeting->GetTargetAwayTime() >= Definition->PunishFleeTime && InstanceData.Distance >= Definition->PunishFleeDistance;
	InstanceData.bPunishGuard = Definition && Targeting && Definition->PunishGuardTime > 0.f
		&& Targeting->GetTargetGuardTime() >= Definition->PunishGuardTime;
	InstanceData.bPunishAny = InstanceData.bPunishRepair || InstanceData.bPunishFlee || InstanceData.bPunishGuard;
}

// Knight Activate Ability

EStateTreeRunStatus FknightStateTreeActivateAbilityTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	KNIGHT_PERF_SCOPE("Monster.SelectAbility");
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	InstanceData.ActiveHandle = FGameplayAbilitySpecHandle();
	InstanceData.EndedDelegateHandle.Reset();
	InstanceData.FailAtTime = -1.0;
	InstanceData.RestTime = 0.f;
	InstanceData.SucceedAtTime = -1.0;
	InstanceData.bMayFollowUp = false;
	InstanceData.StopWaitUntil = -1.0;
	InstanceData.PendingHandle = FGameplayAbilitySpecHandle();
	InstanceData.PreTurnMontage.Reset();
	const bool bStopWaitDone = InstanceData.bStopWaitDone;
	InstanceData.bStopWaitDone = false;

	// 달려오다 들어왔으면 걷는 속도까지 줄인 뒤에 고른다(Tick이 기다렸다가 다시 부른다).
	const AknightMonsterCharacterBase* const WaitingMonster = Cast<AknightMonsterCharacterBase>(InstanceData.Actor);
	const UknightMonsterMovementComponent* const Movement = WaitingMonster ? WaitingMonster->GetMonsterMovementComponent() : nullptr;
	if (!bStopWaitDone && InstanceData.MaxStopWaitTime > 0.f && Movement && Movement->IsSlowingFromRun())
	{
		UE_LOG(LogknightAI, Verbose, TEXT("%s: waits for the run to slow down (%.0f cm/s) before attacking."), *GetNameSafe(InstanceData.Actor), Movement->Velocity.Size2D());
		InstanceData.StopWaitUntil = Context.GetWorld()->GetTimeSeconds() + InstanceData.MaxStopWaitTime;
		return EStateTreeRunStatus::Running;
	}

	UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(InstanceData.Actor);
	InstanceData.AbilitySystem = ASC;
	if (!ASC || InstanceData.AbilityTags.IsEmpty())
	{
		return EStateTreeRunStatus::Failed;
	}

	// 가중치가 붙은 후보 목록. 몬스터 공격은 타깃을 보고 스스로 가중치를 정하고, 나머지는 1로 친다.
	const FknightMonsterAttackContext AttackContext = FknightMonsterAttackContext::Make(InstanceData.Actor, InstanceData.Target);
	TArray<FGameplayAbilitySpec*> Specs;
	ASC->GetActivatableGameplayAbilitySpecsByAllMatchingTags(InstanceData.AbilityTags, Specs, true);
	TArray<TPair<FGameplayAbilitySpecHandle, float>> Candidates;
	float TotalWeight = 0.f;
	for (const FGameplayAbilitySpec* const Spec : Specs)
	{
		if (!Spec || Spec->IsActive())
		{
			continue;
		}
		float Weight = 1.f;
		const UGameplayAbility* const Instance = Spec->GetPrimaryInstance() ? Spec->GetPrimaryInstance() : Spec->Ability.Get();
		if (!Instance || knightMonsterStateTree::IsExcludedMove(*Instance, InstanceData.AbilityTags))
		{
			continue;
		}
		if (const UknightGameplayAbility_MonsterAttack* const Attack = Cast<UknightGameplayAbility_MonsterAttack>(Instance))
		{
			Weight = Attack->GetSelectionWeight(AttackContext);
		}
		if (Weight > 0.f)
		{
			Candidates.Emplace(Spec->Handle, Weight);
			TotalWeight += Weight;
		}
	}

	// 직전 공격 연속 금지. 이 상태의 후보만이 아니라 모든 몬스터 공격 중 마지막에 쓴 것을 뺀다(원거리 → 근접 상태가 바뀌어도 같다).
	// 그것 하나만 남으면 그대로 둔다. 쓸 공격이 없어 멈춰 서는 것보다 같은 공격을 한 번 더 쓰는 편이 낫다.
	const AknightMonsterCharacterBase* const MonsterActor = Cast<AknightMonsterCharacterBase>(InstanceData.Actor);
	const UknightMonsterDefinition* const Definition = MonsterActor ? MonsterActor->GetMonsterDefinition() : nullptr;
	if (Definition && Definition->bAvoidRepeatingLastAttack && Candidates.Num() > 1)
	{
		FGameplayAbilitySpecHandle LastHandle;
		double LastTime = -UE_BIG_NUMBER;
		for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
		{
			const UknightGameplayAbility_MonsterAttack* const Attack = Cast<UknightGameplayAbility_MonsterAttack>(Spec.GetPrimaryInstance());
			if (Attack && Attack->GetLastActivationTime() > LastTime)
			{
				LastTime = Attack->GetLastActivationTime();
				LastHandle = Spec.Handle;
			}
		}
		const int32 LastIndex = Candidates.IndexOfByPredicate([LastHandle](const TPair<FGameplayAbilitySpecHandle, float>& Candidate) { return Candidate.Key == LastHandle; });
		if (LastIndex != INDEX_NONE)
		{
			TotalWeight -= Candidates[LastIndex].Value;
			Candidates.RemoveAtSwap(LastIndex);
		}
	}

	// 가중치로 뽑는다. 발동을 거부한 후보(차단, 비용 부족)는 빼고 다시 뽑는다.
	while (Candidates.Num() > 0)
	{
		float Roll = FMath::FRandRange(0.f, TotalWeight);
		int32 Picked = Candidates.Num() - 1;
		for (int32 Index = 0; Index < Candidates.Num(); ++Index)
		{
			Roll -= Candidates[Index].Value;
			if (Roll <= 0.f)
			{
				Picked = Index;
				break;
			}
		}
		const FGameplayAbilitySpecHandle Handle = Candidates[Picked].Key;
		TotalWeight -= Candidates[Picked].Value;
		Candidates.RemoveAtSwap(Picked);
		if (TryStartPreAttackTurn(InstanceData, Handle, false))
		{
			return EStateTreeRunStatus::Running;
		}
		if (!ASC->TryActivateAbility(Handle))
		{
			continue;
		}
		return HandleAttackActivated(Context, InstanceData, Handle);
	}

	KNIGHT_PERF_COUNT("Monster.AbilitySelectFailed", 1);
	UE_LOG(LogknightAI, Verbose, TEXT("%s: no usable ability for %s."), *GetNameSafe(InstanceData.Actor), *InstanceData.AbilityTags.ToStringSimple());
	if (InstanceData.RetryDelay > 0.f)
	{
		// 바로 실패해서 즉시 재진입하지 않도록 잠시 상태를 유지한다.
		InstanceData.FailAtTime = Context.GetWorld()->GetTimeSeconds() + InstanceData.RetryDelay;
		return EStateTreeRunStatus::Running;
	}
	return EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FknightStateTreeActivateAbilityTask::HandleAttackActivated(FStateTreeExecutionContext& Context, FInstanceDataType& InstanceData,
	const FGameplayAbilitySpecHandle Handle)
{
	KNIGHT_PERF_COUNT("Monster.AbilitiesActivated", 1);
	const UAbilitySystemComponent* const ASC = InstanceData.AbilitySystem.Get();
	const FGameplayAbilitySpec* const Spec = ASC ? ASC->FindAbilitySpecFromHandle(Handle) : nullptr;
	UE_LOG(LogknightAI, Verbose, TEXT("%s: [%s] activates %s."), *GetNameSafe(InstanceData.Actor), *InstanceData.AbilityTags.ToStringSimple(),
		Spec ? *GetNameSafe(Spec->Ability) : TEXT("none"));
	if (!Spec || !Spec->IsActive())
	{
		// 발동 도중에 이미 끝났다(즉발 기술).
		return EStateTreeRunStatus::Succeeded;
	}
	if (const UknightGameplayAbility_MonsterAttack* const Attack = Cast<UknightGameplayAbility_MonsterAttack>(Spec->GetPrimaryInstance()))
	{
		const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(InstanceData.Actor);
		const UknightMonsterDefinition* const Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
		if (Definition && InstanceData.bRestAfterAttack)
		{
			InstanceData.RestTime = Definition->PickAttackRestTime(ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Phase2));
		}
		InstanceData.bMayFollowUp = Attack->HasFollowUps();
	}
	BindAbilityEnded(Context, InstanceData, Handle);
	return EStateTreeRunStatus::Running;
}

bool FknightStateTreeActivateAbilityTask::TryStartPreAttackTurn(FInstanceDataType& InstanceData, const FGameplayAbilitySpecHandle Handle, const bool bFollowUp)
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(InstanceData.Actor);
	const UknightMonsterDefinition* const Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	UAbilitySystemComponent* const ASC = InstanceData.AbilitySystem.Get();
	if (!Definition || Definition->AttackTurnMontageMinAngle <= 0.f || !ASC || !InstanceData.Target)
	{
		return false;
	}
	const FGameplayAbilitySpec* const Spec = ASC->FindAbilitySpecFromHandle(Handle);
	const UknightGameplayAbility_MonsterAttack* const Attack = Spec ? Cast<UknightGameplayAbility_MonsterAttack>(Spec->GetPrimaryInstance()) : nullptr;
	float YawOffset = 0.f;
	// 돌고 나서 발동이 막히면 헛돈 셈이니, 지금 발동할 수 있는 공격만 먼저 돈다.
	if (!Attack || !Attack->WillTurnAtStart(YawOffset))
	{
		return false;
	}
	{
		const knightMonsterStateTree::FFollowUpActivationScope FollowUpScope(Monster, bFollowUp);
		if (!Attack->CanActivateAbility(Handle, ASC->AbilityActorInfo.Get()))
		{
			return false;
		}
	}
	const FVector ToTarget = (InstanceData.Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
	if (ToTarget.IsNearlyZero())
	{
		return false;
	}
	const float FacingYaw = ToTarget.Rotation().Yaw + YawOffset;
	const float Delta = FRotator::NormalizeAxis(FacingYaw - Monster->GetActorRotation().Yaw);
	UAnimMontage* const Montage = knightMonsterTurn::StartTurnMontage(*Monster, Delta, Definition->AttackTurnMontageMinAngle);
	if (!Montage)
	{
		return false;
	}
	InstanceData.PreTurnMontage = Montage;
	InstanceData.PendingHandle = Handle;
	InstanceData.bPendingFollowUp = bFollowUp;
	InstanceData.PreTurnStartYaw = Monster->GetActorRotation().Yaw;
	InstanceData.PreTurnYawOffset = YawOffset;
	InstanceData.PreTurnAmount = knightMonsterTurn::UpdateTurnWarp(*Monster, *Montage, FacingYaw, InstanceData.PreTurnStartYaw, Delta);
	UE_LOG(LogknightAI, Log, TEXT("%s: turns %.0f deg with %s before %s."), *GetNameSafe(Monster), Delta, *GetNameSafe(Montage), *GetNameSafe(Attack));
	return true;
}

EStateTreeRunStatus FknightStateTreeActivateAbilityTask::FinishPreAttackTurn(FStateTreeExecutionContext& Context, FInstanceDataType& InstanceData) const
{
	const FGameplayAbilitySpecHandle Handle = InstanceData.PendingHandle;
	const bool bFollowUp = InstanceData.bPendingFollowUp;
	InstanceData.PendingHandle = FGameplayAbilitySpecHandle();
	InstanceData.PreTurnMontage.Reset();
	UAbilitySystemComponent* const ASC = InstanceData.AbilitySystem.Get();
	const FGameplayAbilitySpec* const PendingSpec = ASC ? ASC->FindAbilitySpecFromHandle(Handle) : nullptr;
	const UknightGameplayAbility_MonsterAttack* const PendingAttack = PendingSpec ? Cast<UknightGameplayAbility_MonsterAttack>(PendingSpec->GetPrimaryInstance()) : nullptr;
	if (PendingAttack && PendingAttack->GetAssetTags().HasTagExact(knightGameplayTags::Ability_Attack_Ranged)
		&& !PendingAttack->GetAssetTags().HasTagExact(knightGameplayTags::Ability_Attack_Approach))
	{
		const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(InstanceData.Actor);
		const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
		const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
		const bool bHasTarget = IsValid(Target);
		const float Distance = bHasTarget ? (Target->GetActorLocation() - Monster->GetActorLocation()).Size2D() : 0.f;
		const FknightMonsterAttackSelection& Selection = PendingAttack->GetSelection();
		if (!bHasTarget || Distance < PendingAttack->GetMinRange() || Distance > Selection.MaxRange)
		{
			UE_LOG(LogknightAI, Verbose, TEXT("%s: %s outside its selection range after the turn montage (target %s, %.1f cm, min %.1f, max %.1f)."),
				*GetNameSafe(Monster), *GetNameSafe(PendingAttack), *GetNameSafe(Target), Distance, PendingAttack->GetMinRange(), Selection.MaxRange);
			// 일반 공격은 상위 상태에서 다시 고르고, 연계는 직전 공격의 휴식으로 돌아간다.
			return bFollowUp ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
		}
	}
	bool bActivated = false;
	if (ASC)
	{
		const knightMonsterStateTree::FFollowUpActivationScope FollowUpScope(InstanceData.Actor, bFollowUp);
		bActivated = ASC->TryActivateAbility(Handle);
	}
	if (bActivated)
	{
		if (!bFollowUp)
		{
			return HandleAttackActivated(Context, InstanceData, Handle);
		}
		const FGameplayAbilitySpec* const Spec = ASC->FindAbilitySpecFromHandle(Handle);
		if (Spec && Spec->IsActive())
		{
			BindAbilityEnded(Context, InstanceData, Handle);
		}
		return EStateTreeRunStatus::Running;
	}
	UE_LOG(LogknightAI, Verbose, TEXT("%s: the attack after the turn montage was blocked."), *GetNameSafe(InstanceData.Actor));
	// 연계는 끝난 공격(ActiveHandle)을 보고 Tick이 쉬는 시간으로 넘긴다. 처음 고른 공격이면 지금 각도로 다시 고른다.
	return bFollowUp ? EStateTreeRunStatus::Running : EnterState(Context, FStateTreeTransitionResult());
}

void FknightStateTreeActivateAbilityTask::BindAbilityEnded(FStateTreeExecutionContext& Context, FInstanceDataType& InstanceData,
	FGameplayAbilitySpecHandle Handle)
{
	UAbilitySystemComponent* const ASC = InstanceData.AbilitySystem.Get();
	if (InstanceData.EndedDelegateHandle.IsValid())
	{
		ASC->OnAbilityEnded.Remove(InstanceData.EndedDelegateHandle);
	}
	// 발동 후에 바인딩해서 EnterState가 아직 실행 중일 때 콜백이 Task를 끝내는 일이 없게 한다.
	// 쉬는 시간이나 연계가 있으면 정상 종료는 Tick이 맡는다(어빌리티가 끝난 걸 보고 연계를 쓰거나 RestTime 뒤에 성공).
	InstanceData.EndedDelegateHandle = ASC->OnAbilityEnded.AddLambda(
		[WeakContext = Context.MakeWeakExecutionContext(), Handle, bWaitInTick = InstanceData.RestTime > 0.f || InstanceData.bMayFollowUp](const FAbilityEndedData& Data)
		{
			if (Data.AbilitySpecHandle != Handle)
			{
				return;
			}
			if (Data.bWasCancelled)
			{
				WeakContext.FinishTask(EStateTreeFinishTaskType::Failed);
			}
			else if (!bWaitInTick)
			{
				WeakContext.FinishTask(EStateTreeFinishTaskType::Succeeded);
			}
		});
	InstanceData.ActiveHandle = Handle;
}

bool FknightStateTreeActivateAbilityTask::TryFollowUp(FStateTreeExecutionContext& Context, FInstanceDataType& InstanceData)
{
	InstanceData.bMayFollowUp = false;
	UAbilitySystemComponent* const ASC = InstanceData.AbilitySystem.Get();
	const FGameplayAbilitySpec* const Ended = ASC ? ASC->FindAbilitySpecFromHandle(InstanceData.ActiveHandle) : nullptr;
	const UknightGameplayAbility_MonsterAttack* const Attack = Ended ? Cast<UknightGameplayAbility_MonsterAttack>(Ended->GetPrimaryInstance()) : nullptr;
	if (!Attack)
	{
		return false;
	}
	const FknightMonsterAttackContext AttackContext = FknightMonsterAttackContext::Make(InstanceData.Actor, InstanceData.Target);
	const FGameplayAbilitySpecHandle Next = Attack->PickFollowUp(*ASC, AttackContext);
	if (Next.IsValid() && TryStartPreAttackTurn(InstanceData, Next, true))
	{
		return true;
	}
	bool bActivated = false;
	if (Next.IsValid())
	{
		const knightMonsterStateTree::FFollowUpActivationScope FollowUpScope(InstanceData.Actor, true);
		bActivated = ASC->TryActivateAbility(Next);
	}
	if (!bActivated)
	{
		UE_LOG(LogknightAI, Verbose, TEXT("%s: %s has no usable follow-up (%s, %.0f cm, %.0f deg)."), *GetNameSafe(InstanceData.Actor), *GetNameSafe(Attack),
			Next.IsValid() ? TEXT("activation blocked") : TEXT("none passes selection"), AttackContext.Distance, AttackContext.AngleToTarget);
		return false;
	}
	const FGameplayAbilitySpec* const Spec = ASC->FindAbilitySpecFromHandle(Next);
	UE_LOG(LogknightAI, Log, TEXT("%s: %s follows up with %s."), *GetNameSafe(InstanceData.Actor), *GetNameSafe(Attack),
		Spec ? *GetNameSafe(Spec->GetPrimaryInstance()) : TEXT("none"));
	if (!Spec || !Spec->IsActive())
	{
		return false;
	}
	// 연계는 한 단계만 잇는다. 여러 단계를 잇도록 표시한 공격(광란 연타)만 다음 연계를 이어 간다.
	if (const UknightGameplayAbility_MonsterAttack* const NextAttack = Cast<UknightGameplayAbility_MonsterAttack>(Spec->GetPrimaryInstance()))
	{
		InstanceData.bMayFollowUp = NextAttack->ChainsFollowUps();
	}
	BindAbilityEnded(Context, InstanceData, Next);
	return true;
}

EStateTreeRunStatus FknightStateTreeActivateAbilityTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	const double Now = Context.GetWorld()->GetTimeSeconds();
	if (InstanceData.StopWaitUntil >= 0.0)
	{
		const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(InstanceData.Actor);
		const UknightMonsterMovementComponent* const Movement = Monster ? Monster->GetMonsterMovementComponent() : nullptr;
		if (Movement && Movement->IsSlowingFromRun() && Now < InstanceData.StopWaitUntil)
		{
			return EStateTreeRunStatus::Running;
		}
		// 다 줄었다. 줄이는 동안 거리가 바뀌었으니 지금 상황으로 다시 고른다.
		InstanceData.bStopWaitDone = true;
		return EnterState(Context, FStateTreeTransitionResult());
	}
	if (InstanceData.FailAtTime >= 0.0 && Now >= InstanceData.FailAtTime)
	{
		return EStateTreeRunStatus::Failed;
	}
	if (InstanceData.PendingHandle.IsValid())
	{
		// 공격 전 회전 몽타주. 도는 동안 움직인 타깃을 따라가고, 다 돌면 공격을 발동한다.
		AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(InstanceData.Actor);
		const UAnimMontage* const Montage = InstanceData.PreTurnMontage.Get();
		if (Monster && Montage && knightMonsterTurn::IsTurnMontagePlaying(*Monster, Montage))
		{
			if (InstanceData.Target)
			{
				const FVector ToTarget = (InstanceData.Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
				InstanceData.PreTurnAmount = knightMonsterTurn::UpdateTurnWarp(*Monster, *Montage, ToTarget.Rotation().Yaw + InstanceData.PreTurnYawOffset,
					InstanceData.PreTurnStartYaw, InstanceData.PreTurnAmount);
			}
			// 정지 동작만 남았으면 기다리지 않고 공격한다. 공격 몽타주가 꼬리를 덮는다.
			if (!knightMonsterTurn::IsTurnMontageInAttackExit(*Monster, Montage))
			{
				return EStateTreeRunStatus::Running;
			}
		}
		return FinishPreAttackTurn(Context, InstanceData);
	}
	if ((InstanceData.RestTime > 0.f || InstanceData.bMayFollowUp) && InstanceData.ActiveHandle.IsValid())
	{
		if (InstanceData.SucceedAtTime < 0.0)
		{
			const UAbilitySystemComponent* const ASC = InstanceData.AbilitySystem.Get();
			const FGameplayAbilitySpec* const Spec = ASC ? ASC->FindAbilitySpecFromHandle(InstanceData.ActiveHandle) : nullptr;
			if (!Spec || !Spec->IsActive())
			{
				if (InstanceData.bMayFollowUp && TryFollowUp(Context, InstanceData))
				{
					return EStateTreeRunStatus::Running;
				}
				if (InstanceData.RestTime <= 0.f)
				{
					return EStateTreeRunStatus::Succeeded;
				}
				InstanceData.SucceedAtTime = Now + InstanceData.RestTime;
			}
		}
		else if (Now >= InstanceData.SucceedAtTime)
		{
			return EStateTreeRunStatus::Succeeded;
		}
	}
	return EStateTreeRunStatus::Running;
}

void FknightStateTreeActivateAbilityTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	UAbilitySystemComponent* const ASC = InstanceData.AbilitySystem.Get();
	if (ASC)
	{
		if (InstanceData.EndedDelegateHandle.IsValid())
		{
			ASC->OnAbilityEnded.Remove(InstanceData.EndedDelegateHandle);
		}
		if (InstanceData.bCancelOnExit && InstanceData.ActiveHandle.IsValid())
		{
			const FGameplayAbilitySpec* const Spec = ASC->FindAbilitySpecFromHandle(InstanceData.ActiveHandle);
			if (Spec && Spec->IsActive())
			{
				ASC->CancelAbilityHandle(InstanceData.ActiveHandle);
			}
		}
	}
	InstanceData.EndedDelegateHandle.Reset();
	InstanceData.ActiveHandle = FGameplayAbilitySpecHandle();

	// 공격 전 회전 중에 상태를 벗어났다. 반응 몽타주가 끊었으면 이미 멈춰 있다.
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(InstanceData.Actor);
	UAnimMontage* const PreTurn = InstanceData.PreTurnMontage.Get();
	UAnimInstance* const AnimInstance = Monster && Monster->GetMesh() ? Monster->GetMesh()->GetAnimInstance() : nullptr;
	if (PreTurn && AnimInstance && knightMonsterTurn::IsTurnMontagePlaying(*Monster, PreTurn))
	{
		AnimInstance->Montage_Stop(0.25f, PreTurn);
	}
	InstanceData.PreTurnMontage.Reset();
	InstanceData.PendingHandle = FGameplayAbilitySpecHandle();
}

// Knight Face Target

namespace knightMonsterStateTree
{
	/**
	 * 지금 각도에서 고를 수 있는 옆·뒤 공격이 있는가. 옆·뒤 전용(MinAngle > 0)과 둘레 전체를 덮는 공격(MaxAngle 180, 예: 주변 범위)을
	 * 센다. 둘레 전체 공격은 타깃이 회전 몽타주가 필요할 만큼(TurnMontageMinAngle) 벗어났을 때만 센다. 조금 벗어났을 때는 짧게
	 * 조준하고 정면 공격을 고르는 게 맞다. Tags가 있으면 그 태그를 모두 가진 공격만 본다.
	 */
	static bool HasUsableSideAttack(const AknightMonsterCharacterBase& Monster, const AActor* Target, const FGameplayTagContainer& Tags)
	{
		UAbilitySystemComponent* const ASC = Monster.GetAbilitySystemComponent();
		if (!ASC || !Target)
		{
			return false;
		}
		const FknightMonsterAttackContext AttackContext = FknightMonsterAttackContext::Make(&Monster, Target);
		const UknightMonsterDefinition* const Definition = Monster.GetMonsterDefinition();
		const bool bNeedsTurnMontage = FMath::Abs(AttackContext.AngleToTarget) >= (Definition ? Definition->TurnMontageMinAngle : 45.f);
		for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
		{
			const UGameplayAbility* const Instance = Spec.GetPrimaryInstance() ? Spec.GetPrimaryInstance() : Spec.Ability.Get();
			const UknightGameplayAbility_MonsterAttack* const Attack = Cast<UknightGameplayAbility_MonsterAttack>(Instance);
			const bool bCoversSides = Attack && !IsExcludedMove(*Attack, Tags)
				&& (Attack->GetSelection().MinAngle > 0.f || (Attack->GetSelection().MaxAngle >= 180.f && bNeedsTurnMontage));
			if (bCoversSides && (Tags.IsEmpty() || Attack->GetAssetTags().HasAll(Tags)) && Attack->GetSelectionWeight(AttackContext) > 0.f)
			{
				return true;
			}
		}
		return false;
	}

	/** 현재 몸 각도에서(각도 무시 없이) 고를 수 있는 공격이 하나라도 있는가. */
	static bool HasSelectableAttackAtCurrentAngle(const AknightMonsterCharacterBase& Monster, const AActor* Target, const FGameplayTagContainer& Tags)
	{
		UAbilitySystemComponent* const ASC = Monster.GetAbilitySystemComponent();
		if (!ASC || !Target)
		{
			return false;
		}
		const FknightMonsterAttackContext AttackContext = FknightMonsterAttackContext::Make(&Monster, Target);
		for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
		{
			if (Spec.IsActive())
			{
				continue;
			}
			const UGameplayAbility* const Instance = Spec.GetPrimaryInstance() ? Spec.GetPrimaryInstance() : Spec.Ability.Get();
			const UknightGameplayAbility_MonsterAttack* const Attack = Cast<UknightGameplayAbility_MonsterAttack>(Instance);
			if (Attack && !IsExcludedMove(*Attack, Tags)
				&& (Tags.IsEmpty() || Attack->GetAssetTags().HasAll(Tags))
				&& Attack->GetSelectionWeight(AttackContext) > 0.f)
			{
				return true;
			}
		}
		return false;
	}

	/**
	 * 회전 몽타주를 (더) 돌지 않고 공격으로 넘겨도 되는가(몬스터 정의 bSkipTurnWhenAttackUsable). 타깃이 공격이 스스로 도는 각도
	 * (AttackTurnMontageMinAngle 미만) 안에 있고, 지금 각도로 고를 수 있는 공격이 있어야 한다. 각도를 넓게 잡으면 선택 각도가 넓은
	 * 공격 하나만 남아 같은 공격만 반복하고, 공격 시작 코드 회전이 커져 디딘 앞발이 끌린다.
	 */
	static bool CanSkipTurnForAttack(const AknightMonsterCharacterBase& Monster, const AActor* Target)
	{
		const UknightMonsterDefinition* const Definition = Monster.GetMonsterDefinition();
		if (!Definition || !Definition->bSkipTurnWhenAttackUsable || !Target)
		{
			return false;
		}
		const FVector ToTarget = (Target->GetActorLocation() - Monster.GetActorLocation()).GetSafeNormal2D();
		const float AbsAngle = FMath::Abs(FRotator::NormalizeAxis(ToTarget.Rotation().Yaw - Monster.GetActorRotation().Yaw));
		return AbsAngle < Definition->AttackTurnMontageMinAngle && HasSelectableAttackAtCurrentAngle(Monster, Target, FGameplayTagContainer());
	}

	static void StopWalkArcTurning(FknightFaceTargetTaskInstanceData& InstanceData, AknightMonsterCharacterBase* Monster, UknightMonsterMovementComponent* Movement)
	{
		if (Monster)
		{
			Monster->ConsumeMovementInputVector();
		}
		if (InstanceData.bWalkArcTurning && Movement)
		{
			Movement->StopActiveMovement();
			Movement->Velocity = FVector::ZeroVector;
		}
		InstanceData.bWalkArcTurning = false;
	}

	/** 튜토리얼 최초 가드 수업 완료 전에는 정면(<= 15°)을 맞춰 스윙·가드 예측이 빗나가지 않게 한다. */
	static bool NeedsGuardLessonFrontAlign(const AknightMonsterCharacterBase& Monster)
	{
		const UknightTutorialMonsterComponent* const Trainer = Monster.FindComponentByClass<UknightTutorialMonsterComponent>();
		return Trainer && Trainer->IsRestrictedToAttackSubset();
	}
}

EStateTreeRunStatus FknightStateTreeFaceTargetTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	InstanceData.ElapsedTime = 0.f;
	InstanceData.bWalkArcTurning = false;
	InstanceData.bHadBackHop = false;
	if (!InstanceData.Monster || !InstanceData.Target)
	{
		return EStateTreeRunStatus::Failed;
	}
	if (InstanceData.bSkipForSideAttacks && knightMonsterStateTree::HasUsableSideAttack(*InstanceData.Monster, InstanceData.Target, InstanceData.SideAttackTags))
	{
		UE_LOG(LogknightAI, Verbose, TEXT("%s: Face Target skipped, a side attack is usable."), *GetNameSafe(InstanceData.Monster));
		return EStateTreeRunStatus::Succeeded;
	}
	const UknightMonsterDefinition* const Definition = InstanceData.Monster->GetMonsterDefinition();
	// 공격이 시작하며 스스로 돌 만큼만 벗어났고 지금 쓸 공격이 있으면, 회전 몽타주 없이 공격으로 넘긴다.
	if (knightMonsterStateTree::CanSkipTurnForAttack(*InstanceData.Monster, InstanceData.Target))
	{
		UE_LOG(LogknightAI, Verbose, TEXT("%s: Face Target skipped, an attack is usable at this angle."), *GetNameSafe(InstanceData.Monster));
		return EStateTreeRunStatus::Succeeded;
	}
	if (Definition && Definition->bTurnInPlaceWithMontageOnly && !Definition->TurnLeftMontage && !Definition->TurnRightMontage)
	{
		if (InstanceData.Monster->IsBackHopActive())
		{
			InstanceData.bHadBackHop = true;
			return EStateTreeRunStatus::Running;
		}
		const FVector ToTarget = (InstanceData.Target->GetActorLocation() - InstanceData.Monster->GetActorLocation()).GetSafeNormal2D();
		if (ToTarget.IsNearlyZero())
		{
			return EStateTreeRunStatus::Succeeded;
		}
		const float AbsAngle = FMath::Abs(FRotator::NormalizeAxis(ToTarget.Rotation().Yaw - InstanceData.Monster->GetActorRotation().Yaw));
		const bool bGuardLessonAlign = knightMonsterStateTree::NeedsGuardLessonFrontAlign(*InstanceData.Monster);
		const bool bFacingReady = bGuardLessonAlign
			? (AbsAngle <= 15.f)
			: (AbsAngle <= Definition->SideGlareAngle
				&& (!InstanceData.bSkipForSideAttacks || knightMonsterStateTree::HasSelectableAttackAtCurrentAngle(*InstanceData.Monster, InstanceData.Target, InstanceData.SideAttackTags)));
		if (bFacingReady)
		{
			return EStateTreeRunStatus::Succeeded;
		}
		return EStateTreeRunStatus::Running;
	}
	TryStartTurnMontage(InstanceData);
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FknightStateTreeFaceTargetTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	UknightMonsterMovementComponent* const Movement = InstanceData.Monster ? InstanceData.Monster->GetMonsterMovementComponent() : nullptr;
	if (!Movement || !InstanceData.Target)
	{
		return EStateTreeRunStatus::Failed;
	}
	if (InstanceData.TurnMontage.IsValid())
	{
		if (IsTurnMontagePlaying(InstanceData))
		{
			UpdateTurnWarpTarget(InstanceData);
			// 정지 동작만 남았고 지금 각도로 공격할 수 있으면 끝낸다. ExitState가 몽타주를 섞어 멈추고 공격 몽타주가 덮는다.
			if (knightMonsterTurn::IsTurnMontageInAttackExit(*InstanceData.Monster, InstanceData.TurnMontage.Get())
				&& knightMonsterStateTree::CanSkipTurnForAttack(*InstanceData.Monster, InstanceData.Target))
			{
				UE_LOG(LogknightAI, Verbose, TEXT("%s: Face Target hands the turn tail to an attack."), *GetNameSafe(InstanceData.Monster));
				return EStateTreeRunStatus::Succeeded;
			}
			return EStateTreeRunStatus::Running;
		}
		// 몽타주가 끝났다. 그사이 등 뒤 공격을 쓸 수 있게 됐으면(타깃이 계속 뒤로 돈다) 멈추고 공격으로 넘긴다.
		// 아니면 많이 남았을 때 한 번 더 돌고, 적게 남았으면 보간 회전으로 맞춘다.
		InstanceData.TurnMontage.Reset();
		InstanceData.ElapsedTime = 0.f;
		if (InstanceData.bSkipForSideAttacks && knightMonsterStateTree::HasUsableSideAttack(*InstanceData.Monster, InstanceData.Target, InstanceData.SideAttackTags))
		{
			UE_LOG(LogknightAI, Verbose, TEXT("%s: Face Target ended between turns, a side attack is usable."), *GetNameSafe(InstanceData.Monster));
			return EStateTreeRunStatus::Succeeded;
		}
		// 도는 동안 타깃이 옆으로 움직여 조금 남았어도, 지금 각도로 쓸 공격이 있으면 한 번 더 돌지 않는다.
		if (knightMonsterStateTree::CanSkipTurnForAttack(*InstanceData.Monster, InstanceData.Target))
		{
			UE_LOG(LogknightAI, Verbose, TEXT("%s: Face Target skips the extra turn, an attack is usable at this angle."), *GetNameSafe(InstanceData.Monster));
			return EStateTreeRunStatus::Succeeded;
		}
		if (TryStartTurnMontage(InstanceData))
		{
			return EStateTreeRunStatus::Running;
		}
	}
	// 몽타주로만 도는 몬스터 중 회전 몽타주가 없으면 제자리 미끄러짐 대신 측면 응시 백홉 또는 전진 호 걷기로 대응한다.
	const UknightMonsterDefinition* const Definition = InstanceData.Monster->GetMonsterDefinition();
	if (Definition && Definition->bTurnInPlaceWithMontageOnly && !Definition->TurnLeftMontage && !Definition->TurnRightMontage)
	{
		if (InstanceData.Monster->IsBackHopActive())
		{
			InstanceData.bHadBackHop = true;
			return EStateTreeRunStatus::Running;
		}
		if (InstanceData.bHadBackHop)
		{
			InstanceData.bHadBackHop = false;
			return EStateTreeRunStatus::Succeeded;
		}

		const FVector ToTarget = (InstanceData.Target->GetActorLocation() - InstanceData.Monster->GetActorLocation()).GetSafeNormal2D();
		if (ToTarget.IsNearlyZero())
		{
			knightMonsterStateTree::StopWalkArcTurning(InstanceData, InstanceData.Monster, Movement);
			return EStateTreeRunStatus::Succeeded;
		}
		const float AbsAngle = FMath::Abs(FRotator::NormalizeAxis(ToTarget.Rotation().Yaw - InstanceData.Monster->GetActorRotation().Yaw));
		const bool bGuardLessonAlign = knightMonsterStateTree::NeedsGuardLessonFrontAlign(*InstanceData.Monster);
		const float GoalAngle = bGuardLessonAlign
			? 15.f
			: (InstanceData.bSkipForSideAttacks ? FMath::Min(35.f, Definition->SideGlareAngle) : FMath::Min(45.f, Definition->SideGlareAngle));
		const bool bAngleSatisfied = AbsAngle <= GoalAngle
			|| (!bGuardLessonAlign && InstanceData.bSkipForSideAttacks && AbsAngle <= Definition->SideGlareAngle
				&& knightMonsterStateTree::HasSelectableAttackAtCurrentAngle(*InstanceData.Monster, InstanceData.Target, InstanceData.SideAttackTags));
		if (bAngleSatisfied)
		{
			knightMonsterStateTree::StopWalkArcTurning(InstanceData, InstanceData.Monster, Movement);
			return EStateTreeRunStatus::Succeeded;
		}

		// 아직 호 걷기를 시작하지 않았고 백홉 여건이 맞으면, 고개 고정 응시 시간 뒤 백홉으로 거리를 벌린다.
		if (!InstanceData.bWalkArcTurning && InstanceData.Monster->CanSideGlareBackHop(*InstanceData.Target, /*bRequireHoldElapsed=*/false))
		{
			if (InstanceData.Monster->GetSideGlareSeconds() >= Definition->SideGlareHoldTime
				&& InstanceData.Monster->TryActivateSideGlareBackHop(*InstanceData.Target))
			{
				InstanceData.bHadBackHop = true;
			}
			return EStateTreeRunStatus::Running;
		}

		// 백홉이 쿨다운·벽·거리 조건에 걸리면 실제 걷기 동작(FacingMoveAngle 호 걷기)으로 선회한다.
		InstanceData.bWalkArcTurning = true;
		InstanceData.Monster->AddMovementInput(ToTarget, 1.f);
		InstanceData.ElapsedTime += DeltaTime;
		if (InstanceData.MaxTime > 0.f && InstanceData.ElapsedTime >= InstanceData.MaxTime)
		{
			knightMonsterStateTree::StopWalkArcTurning(InstanceData, InstanceData.Monster, Movement);
			UE_LOG(LogknightAI, Verbose, TEXT("%s: Face Target walk-arc timed out after %.1fs."), *GetNameSafe(InstanceData.Monster), InstanceData.ElapsedTime);
			return EStateTreeRunStatus::Succeeded;
		}
		return EStateTreeRunStatus::Running;
	}
	// 몽타주로만 도는 몬스터는 몽타주가 필요 없는 작은 각도면 몸을 돌리지 않는다(고개 추적이 따라간다).
	if (Definition && Definition->bTurnInPlaceWithMontageOnly && !Movement->IsTurning())
	{
		return EStateTreeRunStatus::Succeeded;
	}
	// 허용 각도에 들어와도 관성 회전이 다 멈춘 뒤에 끝낸다. 남은 회전이 다음 공격 첫머리까지 이어지면 공격 중에 몸이 돌며 발이 미끄러진다.
	if (Movement->TurnTowards(InstanceData.Target->GetActorLocation(), DeltaTime, InstanceData.TurnRate, InstanceData.Tolerance)
		&& !Movement->IsTurning())
	{
		return EStateTreeRunStatus::Succeeded;
	}
	InstanceData.ElapsedTime += DeltaTime;
	if (InstanceData.MaxTime > 0.f && InstanceData.ElapsedTime >= InstanceData.MaxTime)
	{
		UE_LOG(LogknightAI, Verbose, TEXT("%s: Face Target gave up after %.1fs."), *GetNameSafe(InstanceData.Monster), InstanceData.ElapsedTime);
		return EStateTreeRunStatus::Succeeded;
	}
	return EStateTreeRunStatus::Running;
}

void FknightStateTreeFaceTargetTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	knightMonsterStateTree::StopWalkArcTurning(InstanceData, InstanceData.Monster, InstanceData.Monster ? InstanceData.Monster->GetMonsterMovementComponent() : nullptr);
	InstanceData.bHadBackHop = false;
	UAnimMontage* const Montage = InstanceData.TurnMontage.Get();
	USkeletalMeshComponent* const Mesh = InstanceData.Monster ? InstanceData.Monster->GetMesh() : nullptr;
	UAnimInstance* const AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
	// 반응 몽타주가 끊었으면 이미 멈춰 있다. 다른 전이로 상태를 벗어날 때만 여기서 멈춘다.
	if (Montage && AnimInstance && AnimInstance->Montage_IsActive(Montage) && IsTurnMontagePlaying(InstanceData))
	{
		AnimInstance->Montage_Stop(0.25f, Montage);
	}
	InstanceData.TurnMontage.Reset();
}

bool FknightStateTreeFaceTargetTask::TryStartTurnMontage(FInstanceDataType& InstanceData)
{
	AknightMonsterCharacterBase* const Monster = InstanceData.Monster;
	if (!Monster || !InstanceData.Target)
	{
		return false;
	}
	const FVector ToTarget = (InstanceData.Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
	if (ToTarget.IsNearlyZero())
	{
		return false;
	}
	const float Delta = FRotator::NormalizeAxis(ToTarget.Rotation().Yaw - Monster->GetActorRotation().Yaw);
	UAnimMontage* const Montage = knightMonsterTurn::StartTurnMontage(*Monster, Delta);
	if (!Montage)
	{
		return false;
	}
	InstanceData.TurnMontage = Montage;
	InstanceData.TurnStartYaw = Monster->GetActorRotation().Yaw;
	// 바로 뒤(±180°)라도 여기서 고른 방향으로 끝까지 돈다.
	InstanceData.TurnAmount = Delta;
	UpdateTurnWarpTarget(InstanceData);
	return true;
}

bool FknightStateTreeFaceTargetTask::IsTurnMontagePlaying(const FInstanceDataType& InstanceData)
{
	return InstanceData.Monster && knightMonsterTurn::IsTurnMontagePlaying(*InstanceData.Monster, InstanceData.TurnMontage.Get());
}

void FknightStateTreeFaceTargetTask::UpdateTurnWarpTarget(FInstanceDataType& InstanceData)
{
	AknightMonsterCharacterBase* const Monster = InstanceData.Monster;
	const UAnimMontage* const Montage = InstanceData.TurnMontage.Get();
	if (!Monster || !Montage || !InstanceData.Target)
	{
		return;
	}
	// 도는 동안 움직인 타깃을 따라간다.
	const FVector ToTarget = (InstanceData.Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
	InstanceData.TurnAmount = knightMonsterTurn::UpdateTurnWarp(*Monster, *Montage, ToTarget.Rotation().Yaw, InstanceData.TurnStartYaw, InstanceData.TurnAmount);
}

// Knight Rest

EStateTreeRunStatus FknightStateTreeRestTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	InstanceData.bHadBackHop = false;
	InstanceData.RestMoveHandle = FGameplayAbilitySpecHandle();
	InstanceData.RemainingTime = InstanceData.Duration;
	if (InstanceData.RemainingTime <= 0.f && InstanceData.Monster)
	{
		const UknightMonsterDefinition* const Definition = InstanceData.Monster->GetMonsterDefinition();
		const UAbilitySystemComponent* const ASC = InstanceData.Monster->GetAbilitySystemComponent();
		if (Definition)
		{
			InstanceData.RemainingTime = Definition->PickAttackRestTime(ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Phase2));
		}
	}
	UE_LOG(LogknightAI, Verbose, TEXT("%s: rests %.2fs."), *GetNameSafe(InstanceData.Monster), InstanceData.RemainingTime);
	if (InstanceData.RemainingTime <= 0.f)
	{
		return EStateTreeRunStatus::Succeeded;
	}
	TryStartRestAction(InstanceData);
	return EStateTreeRunStatus::Running;
}

bool FknightStateTreeRestTask::TryStartRestAction(FInstanceDataType& InstanceData)
{
	AknightMonsterCharacterBase* const Monster = InstanceData.Monster;
	const UknightMonsterDefinition* const Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	UAbilitySystemComponent* const ASC = Monster ? Monster->GetAbilitySystemComponent() : nullptr;
	if (!Definition || !ASC || !InstanceData.Target || (Definition->RestBackHopChance <= 0.f && Definition->RestMoveChance <= 0.f))
	{
		return false;
	}
	// 튜토리얼 가드 수업 전에는 정면을 맞춰 서 있어야 가드 안내가 맞는다. 쉬는 동안의 행동도 하지 않는다.
	if (knightMonsterStateTree::NeedsGuardLessonFrontAlign(*Monster))
	{
		return false;
	}

	const float Roll = FMath::FRand();
	if (Roll < Definition->RestBackHopChance)
	{
		if (Monster->TryActivateRestBackHop(*InstanceData.Target))
		{
			InstanceData.bHadBackHop = true;
			return true;
		}
		// 뛸 수 없으면(멀다, 쿨다운, 뒤가 막힘) 이동 행동으로 넘어가지 않고 서 있는다. 확률이 서로 섞이지 않게 한다.
		return false;
	}
	if (Roll >= Definition->RestBackHopChance + Definition->RestMoveChance || Definition->RestMoveTags.IsEmpty())
	{
		return false;
	}

	const FknightMonsterAttackContext AttackContext = FknightMonsterAttackContext::Make(Monster, InstanceData.Target);
	TArray<FGameplayAbilitySpec*> Specs;
	ASC->GetActivatableGameplayAbilitySpecsByAllMatchingTags(Definition->RestMoveTags, Specs, true);
	TArray<TPair<FGameplayAbilitySpecHandle, float>> Candidates;
	float TotalWeight = 0.f;
	for (const FGameplayAbilitySpec* const Spec : Specs)
	{
		const UknightGameplayAbility_MonsterAttack* const Move = Spec && !Spec->IsActive()
			? Cast<UknightGameplayAbility_MonsterAttack>(Spec->GetPrimaryInstance() ? Spec->GetPrimaryInstance() : Spec->Ability.Get()) : nullptr;
		const float Weight = Move ? Move->GetRestMoveWeight(AttackContext) : 0.f;
		if (Weight > 0.f)
		{
			Candidates.Emplace(Spec->Handle, Weight);
			TotalWeight += Weight;
		}
	}
	float Pick = FMath::FRandRange(0.f, TotalWeight);
	for (const TPair<FGameplayAbilitySpecHandle, float>& Candidate : Candidates)
	{
		Pick -= Candidate.Value;
		if (Pick <= 0.f || &Candidate == &Candidates.Last())
		{
			if (!ASC->TryActivateAbility(Candidate.Key))
			{
				return false;
			}
			const FGameplayAbilitySpec* const Spec = ASC->FindAbilitySpecFromHandle(Candidate.Key);
			if (!Spec || !Spec->IsActive())
			{
				return false;
			}
			InstanceData.RestMoveHandle = Candidate.Key;
			UE_LOG(LogknightAI, Log, TEXT("%s: rest move %s (rest %.2fs)."), *GetNameSafe(Monster), *GetNameSafe(Spec->GetPrimaryInstance()), InstanceData.RemainingTime);
			return true;
		}
	}
	return false;
}

EStateTreeRunStatus FknightStateTreeRestTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	if (InstanceData.Monster && InstanceData.Monster->IsBackHopActive())
	{
		InstanceData.bHadBackHop = true;
		return EStateTreeRunStatus::Running;
	}
	if (InstanceData.bHadBackHop)
	{
		InstanceData.bHadBackHop = false;
		return EStateTreeRunStatus::Succeeded;
	}
	if (InstanceData.RestMoveHandle.IsValid())
	{
		const UAbilitySystemComponent* const ASC = InstanceData.Monster ? InstanceData.Monster->GetAbilitySystemComponent() : nullptr;
		const FGameplayAbilitySpec* const Spec = ASC ? ASC->FindAbilitySpecFromHandle(InstanceData.RestMoveHandle) : nullptr;
		if (Spec && Spec->IsActive())
		{
			return EStateTreeRunStatus::Running;
		}
		// 둘레를 걷고 나면 타깃이 옆에 있다. 남은 시간을 서서 보내지 않고 바로 다음 공격(조준 회전 포함)으로 넘긴다.
		InstanceData.RestMoveHandle = FGameplayAbilitySpecHandle();
		return EStateTreeRunStatus::Succeeded;
	}
	InstanceData.RemainingTime -= DeltaTime;
	if (InstanceData.RemainingTime <= 0.f)
	{
		return EStateTreeRunStatus::Succeeded;
	}
	UknightMonsterMovementComponent* const Movement = InstanceData.Monster ? InstanceData.Monster->GetMonsterMovementComponent() : nullptr;
	const UknightMonsterDefinition* const Definition = InstanceData.Monster ? InstanceData.Monster->GetMonsterDefinition() : nullptr;
	if (Definition && Definition->bTurnInPlaceWithMontageOnly && Definition->bBackHopOnSideGlare
		&& InstanceData.Monster && InstanceData.Target
		&& InstanceData.Monster->TryActivateSideGlareBackHop(*InstanceData.Target))
	{
		InstanceData.bHadBackHop = true;
		return EStateTreeRunStatus::Running;
	}
	// 몽타주로만 도는 몬스터는 쉬는 동안 몸을 돌리지 않는다(고개 추적이 따라가고, 다음 Face Target이 대응한다).
	if (Movement && InstanceData.Target && InstanceData.TurnRate > 0.f && !(Definition && Definition->bTurnInPlaceWithMontageOnly))
	{
		const FVector ToTarget = InstanceData.Target->GetActorLocation() - InstanceData.Monster->GetActorLocation();
		const float Angle = FMath::Abs(FRotator::NormalizeAxis(ToTarget.GetSafeNormal2D().Rotation().Yaw - InstanceData.Monster->GetActorRotation().Yaw));
		if (Angle <= InstanceData.MaxTurnAngle)
		{
			Movement->TurnTowards(InstanceData.Target->GetActorLocation(), DeltaTime, InstanceData.TurnRate, InstanceData.Tolerance);
		}
	}
	return EStateTreeRunStatus::Running;
}

void FknightStateTreeRestTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	// 반응·응징 전이로 쉬기를 벗어나면 걷던 이동 행동도 멈춘다(반응 어빌리티가 이미 끊었으면 아무 일도 없다).
	if (InstanceData.RestMoveHandle.IsValid() && InstanceData.Monster)
	{
		if (UAbilitySystemComponent* const ASC = InstanceData.Monster->GetAbilitySystemComponent())
		{
			const FGameplayAbilitySpec* const Spec = ASC->FindAbilitySpecFromHandle(InstanceData.RestMoveHandle);
			if (Spec && Spec->IsActive())
			{
				ASC->CancelAbilityHandle(InstanceData.RestMoveHandle);
			}
		}
	}
	InstanceData.RestMoveHandle = FGameplayAbilitySpecHandle();
}

// Knight Has Gameplay Tag

bool FknightStateTreeHasGameplayTagCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	const UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(InstanceData.Actor);
	bool bResult = false;
	if (ASC && !InstanceData.Tags.IsEmpty())
	{
		bResult = InstanceData.bRequireAll ? ASC->HasAllMatchingGameplayTags(InstanceData.Tags) : ASC->HasAnyMatchingGameplayTags(InstanceData.Tags);
	}
	return InstanceData.bInvert ? !bResult : bResult;
}

// Knight Can Use Ability

bool FknightStateTreeCanUseAbilityCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(InstanceData.Actor);
	bool bResult = false;
	if (ASC && !InstanceData.AbilityTags.IsEmpty())
	{
		FknightMonsterAttackContext AttackContext = FknightMonsterAttackContext::Make(InstanceData.Actor, InstanceData.Target);
		AttackContext.bIgnoreAngle = InstanceData.bIgnoreAngle;
		TArray<FGameplayAbilitySpec*> Specs;
		ASC->GetActivatableGameplayAbilitySpecsByAllMatchingTags(InstanceData.AbilityTags, Specs, true);
		for (const FGameplayAbilitySpec* const Spec : Specs)
		{
			if (!Spec || Spec->IsActive())
			{
				continue;
			}
			// Activate Ability 태스크와 같은 판정: 몬스터 공격은 Selection 가중치, 나머지는 쓸 수 있으면 통과.
			const UGameplayAbility* const Instance = Spec->GetPrimaryInstance() ? Spec->GetPrimaryInstance() : Spec->Ability.Get();
			if (!Instance || knightMonsterStateTree::IsExcludedMove(*Instance, InstanceData.AbilityTags))
			{
				continue;
			}
			const UknightGameplayAbility_MonsterAttack* const Attack = Cast<UknightGameplayAbility_MonsterAttack>(Instance);
			if (!Attack || Attack->GetSelectionWeight(AttackContext) > 0.f)
			{
				bResult = true;
				break;
			}
		}
	}
	return InstanceData.bInvert ? !bResult : bResult;
}
