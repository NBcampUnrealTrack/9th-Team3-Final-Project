#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Abilities/knightAbilityTask_FrameTick.h"
#include "Abilities/Tasks/AbilityTask_WaitDelay.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_BoostDash.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AIController.h"
#include "Animation/AnimInstance.h"
#include "Animation/knightAnimNotifyState_PlayRate.h"
#include "Animation/AnimMontage.h"
#include "Combat/knightMeleeTraceComponent.h"
#include "Combat/knightParryTellSubsystem.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "TimerManager.h"
#include "knight.h"
#include "Monster/knightMonsterCrystal.h"
#include "Monster/knightMonsterCrystalSubsystem.h"
#include "Monster/knightMonsterDefinition.h"
#include "Monster/knightMonsterNearMissSubsystem.h"
#include "Monster/knightMonsterMovementComponent.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "System/knightGameplayTags.h"

namespace knightMonsterAttack
{
	constexpr float StartTurnTolerance = 3.f;
}

FknightMonsterAttackContext FknightMonsterAttackContext::Make(const AActor* Monster, const AActor* Target)
{
	FknightMonsterAttackContext Context;
	Context.MonsterASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Monster);
	Context.Monster = Monster;
	Context.Target = Target;
	Context.WorldTime = Monster && Monster->GetWorld() ? Monster->GetWorld()->GetTimeSeconds() : 0.0;
	if (const AknightMonsterCharacterBase* const MonsterCharacter = Cast<AknightMonsterCharacterBase>(Monster))
	{
		Context.bMustApproach = MonsterCharacter->MustApproach();
		Context.bRangedHarassOnCooldown = MonsterCharacter->IsRangedHarassOnCooldown(Context.WorldTime);
		Context.TimeSinceEngage = MonsterCharacter->GetTimeSinceEngage(Context.WorldTime);
	}
	if (const UknightCoreAttributeSet* const CoreSet = Context.MonsterASC ? Context.MonsterASC->GetSet<UknightCoreAttributeSet>() : nullptr)
	{
		Context.TimeSinceHit = static_cast<float>(Context.WorldTime - CoreSet->GetLastHitTime());
	}
	if (Monster && Target)
	{
		const FVector ToTarget = Target->GetActorLocation() - Monster->GetActorLocation();
		Context.bHasTarget = true;
		Context.Distance = ToTarget.Size2D();
		Context.AngleToTarget = FRotator::NormalizeAxis(ToTarget.GetSafeNormal2D().Rotation().Yaw - Monster->GetActorRotation().Yaw);
		const UAbilitySystemComponent* const TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target);
		Context.bTargetAirborne = TargetASC && TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Airborne);
		const AknightMonsterCharacterBase* const MonsterCharacter = Cast<AknightMonsterCharacterBase>(Monster);
		const UknightMonsterTargetingComponent* const Targeting = MonsterCharacter ? MonsterCharacter->GetTargetingComponent() : nullptr;
		Context.TargetBehindTime = Targeting && Targeting->GetCurrentTarget() == Target ? Targeting->GetTargetBehindTime() : 0.f;
	}
	return Context;
}

UknightGameplayAbility_MonsterAttack::UknightGameplayAbility_MonsterAttack(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 입력이 아니라 몬스터의 StateTree가 발동한다.
	ActivationGroup = EknightAbilityActivationGroup::Exclusive_Replaceable;
	SetAssetTags(FGameplayTagContainer(knightGameplayTags::Ability_Attack));
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Dead);
	ActivationBlockedTags.AddTag(knightGameplayTags::State_HitReact);
}

float UknightGameplayAbility_MonsterAttack::GetSelectionWeight(const FknightMonsterAttackContext& Context) const
{
	// 연계 전용은 PickFollowUp(GetSelectionWeightInternal 직접 호출)에서만 고른다.
	if (Selection.bOnlyAsFollowUp)
	{
		return 0.f;
	}
	return GetSelectionWeightInternal(Context, true);
}

FGameplayAbilitySpecHandle UknightGameplayAbility_MonsterAttack::PickFollowUp(UAbilitySystemComponent& ASC, const FknightMonsterAttackContext& Context) const
{
	// 연속 패링: 앞 타가 패링당했으면 경직 대신 다음 타로 바로 잇는다.
	if (bChainParried && !ParriedFollowUpAttacks.IsEmpty())
	{
		const FGameplayAbilitySpecHandle Chain = PickWeighted(ASC, Context, ParriedFollowUpAttacks);
		if (Chain.IsValid())
		{
			return Chain;
		}
		UE_LOG(LogknightAI, Log, TEXT("%s: %s was parried as a chain lead-in but no chain follow-up passes selection now."),
			*GetNameSafe(Context.Monster), *GetName());
	}
	const float Chance = ASC.HasAllMatchingGameplayTags(FollowUpRequiredTags) ? FollowUpChance : FollowUpChanceWithoutTags;
	if (!FollowUpAttacks.IsEmpty() && Chance > 0.f && FMath::FRand() <= Chance)
	{
		const FGameplayAbilitySpecHandle FollowUp = PickWeighted(ASC, Context, FollowUpAttacks);
		if (FollowUp.IsValid())
		{
			return FollowUp;
		}
	}
	// 연계가 없으면 공격 후 이동(물러나기 등)을 본다. 각자 Selection 조건(맞지 않은 시간 등)으로 걸러진다.
	if (AfterAttackMoves.IsEmpty() || FMath::FRand() > AfterAttackMoveChance)
	{
		return FGameplayAbilitySpecHandle();
	}
	return PickWeighted(ASC, Context, AfterAttackMoves);
}

void UknightGameplayAbility_MonsterAttack::PrepareChainParry(FknightMeleeHitParams& Params, const UknightMeleeTraceComponent* Trace) const
{
	if (!Params.bCanBeParried)
	{
		return;
	}
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	bool bLeadIn = Trace && Trace->IsParryContinueTraceActive();
	if (!bLeadIn && !ParriedFollowUpAttacks.IsEmpty())
	{
		// 패링 순간에 이어 쓸 공격이 없으면 평소처럼 경직을 낸다(패링했는데 아무 일도 없는 일이 없게).
		UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
		const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
		AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
		bLeadIn = ASC && Target && PickWeighted(*ASC, FknightMonsterAttackContext::Make(Monster, Target), ParriedFollowUpAttacks).IsValid();
	}
	Params.bParryContinuesAttack = bLeadIn;
	Params.bParryChainFinish = !bLeadIn && Monster && Monster->IsChainParryFinishReady();
}

void UknightGameplayAbility_MonsterAttack::NoteChainParryOutcome(EknightHitOutcome Outcome, const FknightMeleeHitParams& Params)
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (!Monster || Outcome == EknightHitOutcome::Ignored)
	{
		return;
	}
	if (Params.bParryContinuesAttack)
	{
		Monster->NoteChainLeadIn(Outcome == EknightHitOutcome::Parried);
		if (Outcome == EknightHitOutcome::Parried && !ParriedFollowUpAttacks.IsEmpty())
		{
			bChainParried = true;
		}
		const UknightMonsterTargetingComponent* const Targeting = Monster->GetTargetingComponent();
		const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
		if (Outcome == EknightHitOutcome::Parried && Target && ChainParryAdvanceMaxDistance > 0.f)
		{
			Monster->BeginChainParryAdvance(*Target, ChainParryAdvanceMaxDistance, ChainParryAdvanceDelay, ChainParryAdvanceDuration);
		}
		return;
	}
	// 앞 타가 아닌 판정이 나오면 연속은 여기서 끝난다(마지막 타를 패링했든 아니든).
	if (Params.bParryChainFinish && Outcome == EknightHitOutcome::Parried)
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: chain parry finished by %s."), *GetNameSafe(Monster), *GetName());
	}
	Monster->ClearChainParry();
}

FGameplayAbilitySpecHandle UknightGameplayAbility_MonsterAttack::PickWeighted(UAbilitySystemComponent& ASC, const FknightMonsterAttackContext& Context,
	const TArray<TSubclassOf<UknightGameplayAbility_MonsterAttack>>& Classes) const
{
	TArray<TPair<FGameplayAbilitySpecHandle, float>> Candidates;
	float TotalWeight = 0.f;
	for (const TSubclassOf<UknightGameplayAbility_MonsterAttack>& AttackClass : Classes)
	{
		const FGameplayAbilitySpec* const Spec = AttackClass ? ASC.FindAbilitySpecFromClass(AttackClass) : nullptr;
		const UknightGameplayAbility_MonsterAttack* const Attack = Spec && !Spec->IsActive()
			? Cast<UknightGameplayAbility_MonsterAttack>(Spec->GetPrimaryInstance() ? Spec->GetPrimaryInstance() : Spec->Ability.Get()) : nullptr;
		const float Weight = Attack ? Attack->GetSelectionWeightInternal(Context, false) : 0.f;
		if (Weight > 0.f)
		{
			Candidates.Emplace(Spec->Handle, Weight);
			TotalWeight += Weight;
		}
	}
	float Roll = FMath::FRandRange(0.f, TotalWeight);
	for (const TPair<FGameplayAbilitySpecHandle, float>& Candidate : Candidates)
	{
		Roll -= Candidate.Value;
		if (Roll <= 0.f)
		{
			return Candidate.Key;
		}
	}
	return Candidates.IsEmpty() ? FGameplayAbilitySpecHandle() : Candidates.Last().Key;
}

float UknightGameplayAbility_MonsterAttack::GetSelectionWeightInternal(const FknightMonsterAttackContext& Context, bool bCheckCooldown) const
{
	if (const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Context.Monster);
		Monster && Monster->IsAttackBlockedByEnrageThreshold(GetClass()))
	{
		return 0.f;
	}
	if (Selection.Weight <= 0.f || (bCheckCooldown && GetCooldownRemaining(Context.WorldTime) > 0.f))
	{
		return 0.f;
	}
	if (Context.MonsterASC)
	{
		// 분노 마무리·시작 공격은 몬스터가 직접 쓴다. 그동안 AI는 다른 공격을 고르지 않는다.
		if (Context.MonsterASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_EnrageFinale)
			|| Context.MonsterASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_EnrageOpener))
		{
			return 0.f;
		}
		if (!Context.MonsterASC->HasAllMatchingGameplayTags(Selection.RequiredOwnerTags)
			|| Context.MonsterASC->HasAnyMatchingGameplayTags(Selection.BlockedOwnerTags))
		{
			return 0.f;
		}
	}
	if (Context.bMustApproach && IsRangedHarass())
	{
		return 0.f;
	}
	// 공격별 쿨다운과 달리 bCheckCooldown과 상관없이 본다. 물러나기 뒤 연계 브레스도 막는다.
	if (Context.bRangedHarassOnCooldown && UsesRangedHarassCooldown())
	{
		return 0.f;
	}
	// 타깃이 없으면 사거리와 각도를 판단할 수 없으므로 타깃이 필요 없는 기술(포효, 버프)만 통과시킨다.
	if (!Context.bHasTarget)
	{
		return GetMinRange() <= 0.f && Selection.MaxAngle >= 180.f ? Selection.Weight : 0.f;
	}
	const float AbsAngle = FMath::Abs(Context.AngleToTarget);
	const bool bCheckAngle = !Context.bIgnoreAngle || Selection.TargetSide != EknightTargetSide::Any;
	// AngleToTarget은 오른쪽이 +다.
	const bool bWrongSide = (Selection.TargetSide == EknightTargetSide::Left && Context.AngleToTarget > 0.f)
		|| (Selection.TargetSide == EknightTargetSide::Right && Context.AngleToTarget < 0.f);
	if (Context.Distance < GetMinRange() || Context.Distance > Selection.MaxRange
		|| (bCheckAngle && (AbsAngle > Selection.MaxAngle || AbsAngle < Selection.MinAngle || bWrongSide)))
	{
		return 0.f;
	}
	if ((Selection.AirborneRule == EknightTargetAirborneRule::OnlyAirborne && !Context.bTargetAirborne)
		|| (Selection.AirborneRule == EknightTargetAirborneRule::OnlyGrounded && Context.bTargetAirborne))
	{
		return 0.f;
	}
	if (Selection.MinTargetBehindTime > 0.f && Context.TargetBehindTime < Selection.MinTargetBehindTime)
	{
		return 0.f;
	}
	if (Selection.MinTimeSinceHit > 0.f && Context.TimeSinceHit < Selection.MinTimeSinceHit)
	{
		return 0.f;
	}
	if (Selection.MinTimeSinceEngage > 0.f && Context.TimeSinceEngage < Selection.MinTimeSinceEngage)
	{
		return 0.f;
	}
	return Selection.Weight;
}

bool UknightGameplayAbility_MonsterAttack::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	if (const AknightMonsterCharacterBase* const Monster = ActorInfo ? Cast<AknightMonsterCharacterBase>(ActorInfo->AvatarActor.Get()) : nullptr;
		Monster && (Monster->IsAttackBlockedByEnrageThreshold(GetClass(), Handle)
			|| (Monster->IsInFinalUltimate() && Monster->GetFinalUltimatePhase() != EknightFinalUltimatePhase::Active)))
	{
		return false;
	}
	if (Selection.MinTimeSinceEngage > 0.f)
	{
		const AknightMonsterCharacterBase* const Monster = ActorInfo ? Cast<AknightMonsterCharacterBase>(ActorInfo->AvatarActor.Get()) : nullptr;
		const UWorld* const World = Monster ? Monster->GetWorld() : nullptr;
		if (Monster && World && Monster->GetTimeSinceEngage(World->GetTimeSeconds()) < Selection.MinTimeSinceEngage)
		{
			return false;
		}
	}
	if (ActorInfo && ActorInfo->AbilitySystemComponent.IsValid()
		&& ActorInfo->AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Exhausted))
	{
		return false;
	}
	// 공격 뒤 휴식(튜토리얼): 다음 공격은 기다리지만, 쉬는 동안의 이동 행동(둘레 걷기 등)과 앞 공격에 바로 잇는 연계는 쓴다.
	if (ActorInfo && ActorInfo->AbilitySystemComponent.IsValid()
		&& ActorInfo->AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_AttackRest)
		&& !GetAssetTags().HasTag(knightGameplayTags::Ability_Move))
	{
		const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(ActorInfo->AvatarActor.Get());
		if (!Monster || !Monster->IsActivatingFollowUp())
		{
			return false;
		}
	}
	return Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags);
}

bool UknightGameplayAbility_MonsterAttack::HandleGuardPush(AActor& Target, EknightHitOutcome Outcome, float ExistingPushDistance) const
{
	// 몬스터 공격의 타격 결과는 모두 여기를 지나므로 스친 바람 소리도 여기서 정한다.
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UknightMonsterNearMissSubsystem* const NearMiss = GetWorld() ? GetWorld()->GetSubsystem<UknightMonsterNearMissSubsystem>() : nullptr;
	if (Monster && NearMiss)
	{
		if (Outcome == EknightHitOutcome::Evaded)
		{
			NearMiss->ReportNearMiss(*Monster, Target, Target.GetActorLocation(), true);
		}
		else if (Outcome != EknightHitOutcome::Ignored)
		{
			NearMiss->ReportContact(Target);
		}
	}
	// 구르기 무적으로 흘렸으면 구르기 어빌리티에 알린다(회피 성공 슬로).
	if (Outcome == EknightHitOutcome::Evaded)
	{
		const UAbilitySystemComponent* const TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(&Target);
		if (TargetASC && TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Rolling))
		{
			UknightGameplayAbility_BoostDash::OnAnyRollEvaded.Broadcast(&Target, GetAvatarActorFromActorInfo());
		}
	}
	return UknightMonsterGuardPushComponent::HandleHit(GetAvatarActorFromActorInfo(), Target, Outcome, GuardReaction, ExistingPushDistance);
}

void UknightGameplayAbility_MonsterAttack::CheckNearMiss(const FVector& Center, float Radius, const TSet<TWeakObjectPtr<AActor>>& HitActors) const
{
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterDefinition* const Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	UWorld* const World = GetWorld();
	UknightMonsterNearMissSubsystem* const NearMiss = World ? World->GetSubsystem<UknightMonsterNearMissSubsystem>() : nullptr;
	if (!Definition || !Definition->NearMissSound || !NearMiss)
	{
		return;
	}
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		ACharacter* const Player = It->Get() ? Cast<ACharacter>(It->Get()->GetPawn()) : nullptr;
		if (!Player || HitActors.Contains(Player))
		{
			continue;
		}
		// 판정 구체 겉면에서 플레이어 캡슐 겉면까지의 거리. 겹쳤으면(0 이하) 이번 틱 판정이 맞히거나 무적으로 흘렸다.
		const UCapsuleComponent* const Capsule = Player->GetCapsuleComponent();
		const FVector Up = Capsule->GetUpVector() * Capsule->GetScaledCapsuleHalfHeight_WithoutHemisphere();
		const FVector Closest = FMath::ClosestPointOnSegment(Center, Player->GetActorLocation() - Up, Player->GetActorLocation() + Up);
		const float Gap = FVector::Dist(Center, Closest) - Capsule->GetScaledCapsuleRadius() - Radius;
		if (Gap > 0.f && Gap <= Definition->NearMissMargin)
		{
			// 스친 쪽(판정 겉면에서 플레이어를 향한 점)에서 소리가 나야 어느 쪽으로 지나갔는지 들린다.
			NearMiss->ReportNearMiss(*Monster, *Player, Center + (Closest - Center).GetSafeNormal() * Radius, false);
		}
	}
}

void UknightGameplayAbility_MonsterAttack::BeginHoldPosition()
{
	if (bHoldTagApplied)
	{
		return;
	}
	if (UAbilitySystemComponent* const HoldASC = GetAbilitySystemComponentFromActorInfo())
	{
		HoldASC->AddLooseGameplayTag(knightGameplayTags::State_Monster_HoldPosition);
		bHoldTagApplied = true;
	}
	// 태그는 새 이동만 막는다. 걷던 경로와 남은 속도는 여기서 끊는다.
	if (ACharacter* const HoldCharacter = Cast<ACharacter>(GetAvatarActorFromActorInfo()))
	{
		if (AAIController* const Controller = Cast<AAIController>(HoldCharacter->GetController()))
		{
			Controller->StopMovement();
		}
		HoldCharacter->GetCharacterMovement()->StopMovementImmediately();
	}
}

float UknightGameplayAbility_MonsterAttack::GetMonsterTimeStep(float Interval) const
{
	const AActor* const Avatar = GetAvatarActorFromActorInfo();
	return Avatar ? Interval * FMath::Max(Avatar->CustomTimeDilation, 0.f) : Interval;
}

float UknightGameplayAbility_MonsterAttack::GetCooldownRemaining(double WorldTime) const
{
	return FMath::Max(0.f, static_cast<float>(LastActivationTime + Selection.Cooldown - WorldTime));
}

void UknightGameplayAbility_MonsterAttack::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	if (const UWorld* const World = GetWorld())
	{
		LastActivationTime = World->GetTimeSeconds();
	}
	UpdateRangedAttackStreak();
	if (UsesRangedHarassCooldown())
	{
		if (AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo()); Monster && GetWorld())
		{
			Monster->SetLastRangedHarassTime(GetWorld()->GetTimeSeconds());
		}
	}
	UpdateEnragedParry();
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	bCounterFollowup = false;
	bChainParried = false;
	if (CountsAsAttack())
	{
		if (AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo()))
		{
			bCounterFollowup = Monster->BeginAttackPreparation();
		}
	}

	if (bHoldPosition)
	{
		BeginHoldPosition();
	}
	if (bIgnoreAnimRootMotion)
	{
		PushIgnoreAnimRootMotion();
	}
	FitRootMotionToTarget();

	AttackAdvanceId = 0;
	if (AdvanceMaxDistance > 0.f && AdvanceEndTime > AdvanceStartTime)
	{
		const AActor* const Avatar = GetAvatarActorFromActorInfo();
		// 몬스터 시간으로 적은 값이다. 광폭 시간 배율(CustomTimeDilation)만큼 월드 시간으로는 빨리 온다.
		const float Delay = AdvanceStartTime / FMath::Max(Avatar ? Avatar->CustomTimeDilation : 1.f, 0.01f);
		if (Delay <= 0.f)
		{
			StartAttackAdvance();
		}
		else
		{
			UAbilityTask_WaitDelay* const AdvanceDelay = UAbilityTask_WaitDelay::WaitDelay(this, Delay);
			AdvanceDelay->OnFinish.AddDynamic(this, &ThisClass::StartAttackAdvance);
			AdvanceDelay->ReadyForActivation();
		}
	}

	float UnusedYawOffset = 0.f;
	if (WillTurnAtStart(UnusedYawOffset))
	{
		// 매 프레임 돈다. 고정 주기로 돌리면 60프레임을 넘는 화면에서 루트 모션·이동 회전과 프레임마다 번갈아 겹쳐 몸이 좌우로 떤다.
		UknightAbilityTask_FrameTick* const TurnTask = UknightAbilityTask_FrameTick::FrameTick(this);
		TurnTask->OnTick.AddDynamic(this, &ThisClass::HandleStartTurnTick);
		StartTurnTask = TurnTask;
		TurnTask->ReadyForActivation();
	}
}

void UknightGameplayAbility_MonsterAttack::PushIgnoreAnimRootMotion()
{
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	UAnimInstance* const AnimInstance = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
	if (!AnimInstance)
	{
		return;
	}
	if (IgnoreAnimRootMotionCount++ == 0)
	{
		SavedRootMotionMode = static_cast<uint8>(AnimInstance->RootMotionMode.GetValue());
		AnimInstance->SetRootMotionMode(ERootMotionMode::IgnoreRootMotion);
	}
}

void UknightGameplayAbility_MonsterAttack::PopIgnoreAnimRootMotion()
{
	if (IgnoreAnimRootMotionCount <= 0 || --IgnoreAnimRootMotionCount > 0)
	{
		return;
	}
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	if (UAnimInstance* const AnimInstance = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr)
	{
		AnimInstance->SetRootMotionMode(static_cast<ERootMotionMode::Type>(SavedRootMotionMode));
	}
}

void UknightGameplayAbility_MonsterAttack::FitRootMotionToTarget()
{
	const UAnimMontage* const AttackMontage = RootMotionReach > 0.f ? GetRootMotionMontage() : nullptr;
	if (!AttackMontage)
	{
		return;
	}
	const float FitTime = FMath::Clamp(GetRootMotionFitTime(), 0.f, AttackMontage->GetPlayLength());
	if (FitTime <= 0.f)
	{
		FitRootMotionAfter(0.f);
		return;
	}
	// FitTime은 몽타주 위치다. Knight Play Rate 구간(준비 감속 등)을 반영한 실제 초만큼 기다린다.
	UAbilityTask_WaitDelay* const Wait = UAbilityTask_WaitDelay::WaitDelay(this, UknightAnimNotifyState_PlayRate::GetPlaySeconds(*AttackMontage, 0.f, FitTime));
	Wait->OnFinish.AddDynamic(this, &ThisClass::HandleRootMotionFitTime);
	Wait->ReadyForActivation();
}

void UknightGameplayAbility_MonsterAttack::HandleRootMotionFitTime()
{
	FitRootMotionAfter(FMath::Max(GetRootMotionFitTime(), 0.f));
}

void UknightGameplayAbility_MonsterAttack::FitRootMotionAfter(float FromTime)
{
	const UAnimMontage* const AttackMontage = GetRootMotionMontage();
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	if (!AttackMontage || !Target || !Monster->GetMesh())
	{
		return;
	}
	const FAnimExtractContext Context;
	const float Natural = AttackMontage->ExtractRootMotionFromTrackRange(FromTime, AttackMontage->GetPlayLength(), Context).GetTranslation().Size2D()
		* Monster->GetMesh()->GetComponentScale().X;
	const float Wanted = FMath::Max(static_cast<float>(FVector::Dist2D(Target->GetActorLocation(), Monster->GetActorLocation())) - RootMotionReach, 0.f);
	if (Natural > Wanted && Natural > KINDA_SMALL_NUMBER)
	{
		Monster->SetAnimRootMotionTranslationScale(Wanted / Natural);
		bRootMotionScaled = true;
	}
	UE_LOG(LogknightAI, Verbose, TEXT("%s: %s root motion after %.2f s is %.0f cm, room %.0f cm, scale %.2f."), *GetNameSafe(Monster), *GetName(),
		FromTime, Natural, Wanted, Monster->GetAnimRootMotionTranslationScale());
}

void UknightGameplayAbility_MonsterAttack::StartAttackAdvance()
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	if (!Target)
	{
		return;
	}
	const FVector ToTarget = Target->GetActorLocation() - Monster->GetActorLocation();
	const float Gap = static_cast<float>(ToTarget.Size2D());
	const float Distance = FMath::Clamp(Gap - AdvanceStopDistance, 0.f, AdvanceMaxDistance);
	if (Distance < 1.f)
	{
		UE_LOG(LogknightAI, Verbose, TEXT("%s: %s advance skipped (target %.0f cm, stop %.0f cm)."), *Monster->GetName(), *GetName(), Gap, AdvanceStopDistance);
		return;
	}
	const float Duration = AdvanceEndTime - AdvanceStartTime;
	AttackAdvanceId = Monster->ApplyAdditiveAdvance(ToTarget, Distance, Duration, TEXT("AttackAdvance"));
	UE_LOG(LogknightAI, Log, TEXT("%s: %s advances %.0f cm over %.2f s (target %.0f cm)."), *Monster->GetName(), *GetName(), Distance, Duration, Gap);
}

bool UknightGameplayAbility_MonsterAttack::WillTurnAtStart(float& OutYawOffset) const
{
	OutYawOffset = StartTurnYaw;
	return (bStartTurnToTarget || !FMath::IsNearlyZero(StartTurnYaw) || ShouldAutoFaceTarget()) && StartTurnMaxTime > 0.f;
}

float UknightGameplayAbility_MonsterAttack::PredictRemainingStartTurnYaw(const AActor& Target, const float TimeFromNow) const
{
	if (!StartTurnTask.IsValid() || TimeFromNow <= 0.f)
	{
		return 0.f;
	}
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterMovementComponent* const Movement = Monster ? Monster->GetMonsterMovementComponent() : nullptr;
	const UWorld* const World = Monster ? Monster->GetWorld() : nullptr;
	if (!Monster || !Movement || !World)
	{
		return 0.f;
	}
	const float Elapsed = FMath::Max(0.f, static_cast<float>(World->GetTimeSeconds() - LastActivationTime));
	const float TurnBudget = FMath::Min(TimeFromNow, FMath::Max(0.f, StartTurnMaxTime - Elapsed));
	if (TurnBudget <= 0.f)
	{
		return 0.f;
	}
	const FVector ToTarget = (Target.GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
	if (ToTarget.IsNearlyZero())
	{
		return 0.f;
	}
	const FVector Facing = Monster->GetActorLocation() + ToTarget.RotateAngleAxis(StartTurnYaw, FVector::UpVector) * 100.f;
	return Movement->PredictTurnTowardsYawDelta(Facing, TurnBudget, StartTurnRate, knightMonsterAttack::StartTurnTolerance);
}

bool UknightGameplayAbility_MonsterAttack::ShouldAutoFaceTarget() const
{
	// 옆·뒤 전용 공격, 둘레 전체를 덮는 공격, 이동 행동(옆걸음, 물러나기)은 몸을 돌리면 안 된다.
	if (!bAutoFaceTarget || Selection.TargetSide != EknightTargetSide::Any || Selection.MinAngle > 0.f || Selection.MaxAngle >= 180.f
		|| GetAssetTags().HasTag(knightGameplayTags::Ability_Move))
	{
		return false;
	}
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UAbilitySystemComponent* const ASC = Monster ? Monster->GetAbilitySystemComponent() : nullptr;
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	if (!Target || (ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Airborne)))
	{
		return false;
	}
	const FVector Forward = Monster->GetActorForwardVector().GetSafeNormal2D();
	const FVector ToTarget = (Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
	const float CosAngle = FVector::DotProduct(Forward, ToTarget);
	return CosAngle < FMath::Cos(FMath::DegreesToRadians(AutoFaceMinAngle));
}

bool UknightGameplayAbility_MonsterAttack::IsStartTurning() const
{
	return StartTurnTask.IsValid() && StartTurnTask->GetState() != EGameplayTaskState::Finished;
}

void UknightGameplayAbility_MonsterAttack::StopStartTurn()
{
	if (StartTurnTask.IsValid())
	{
		StartTurnTask->EndTask();
	}
}

void UknightGameplayAbility_MonsterAttack::HandleStartTurnTick(const float DeltaTime)
{
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UknightMonsterMovementComponent* const Movement = Monster ? Monster->GetMonsterMovementComponent() : nullptr;
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	const UWorld* const World = GetWorld();
	// StartTurnMaxTime은 발동 시각부터 잰 월드 시간이다(PredictRemainingStartTurnYaw와 같은 기준).
	bool bDone = !Movement || !Target || !World || World->GetTimeSeconds() - LastActivationTime >= StartTurnMaxTime;
	if (!bDone)
	{
		// 타깃이 움직여도 따라가도록 매번 방향을 다시 잡는다.
		const FVector ToTarget = (Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
		const FVector Facing = Monster->GetActorLocation() + ToTarget.RotateAngleAxis(StartTurnYaw, FVector::UpVector) * 100.f;
		bDone = Movement->TurnTowards(Facing, DeltaTime, StartTurnRate, knightMonsterAttack::StartTurnTolerance);
	}
	if (bDone && StartTurnTask.IsValid())
	{
		StartTurnTask->EndTask();
	}
}

void UknightGameplayAbility_MonsterAttack::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	FinishFollowupDamage();
	StopAttackWarning();
	if (UknightParryTellSubsystem* const Tells = GetWorld() ? GetWorld()->GetSubsystem<UknightParryTellSubsystem>() : nullptr)
	{
		Tells->Stop(*this);
	}
	if (bWasCancelled && IsEndAbilityValid(Handle, ActorInfo))
	{
		// 공격이 왜 끊겼는지 추적할 수 있게, 얼마나 진행됐고 그 순간 무엇이 켜져 있었는지 남긴다.
		const UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
		const UWorld* const World = GetWorld();
		FString ActiveNames;
		if (ASC)
		{
			for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
			{
				if (Spec.IsActive() && Spec.Handle != Handle)
				{
					ActiveNames += (ActiveNames.IsEmpty() ? TEXT("") : TEXT(", ")) + GetNameSafe(Spec.Ability);
				}
			}
		}
		UE_LOG(LogknightAI, Log, TEXT("%s: %s cancelled %.2f s after it started (reacting %d, other active: %s)."),
			*GetNameSafe(GetAvatarActorFromActorInfo()), *GetName(), World ? World->GetTimeSeconds() - LastActivationTime : 0.0,
			ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Reacting) ? 1 : 0,
			ActiveNames.IsEmpty() ? TEXT("none") : *ActiveNames);
	}
	if (IgnoreAnimRootMotionCount > 0)
	{
		IgnoreAnimRootMotionCount = 1;
		PopIgnoreAnimRootMotion();
	}
	if (AttackAdvanceId != 0)
	{
		// 끊긴 공격(경직·패링)이 남은 전진으로 미끄러져 들어오지 않게 멈춘다. 이미 끝났으면 아무 일도 없다.
		const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
		if (UCharacterMovementComponent* const Movement = Character ? Character->GetCharacterMovement() : nullptr)
		{
			Movement->RemoveRootMotionSourceByID(AttackAdvanceId);
		}
		AttackAdvanceId = 0;
	}
	if (bRootMotionScaled)
	{
		bRootMotionScaled = false;
		if (ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo()))
		{
			Character->SetAnimRootMotionTranslationScale(1.f);
		}
	}
	if (bHoldTagApplied)
	{
		bHoldTagApplied = false;
		if (UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo())
		{
			ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_HoldPosition);
		}
	}
	if (CountsAsAttack())
	{
		if (AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo()))
		{
			Monster->FinishAttackPreparation();
		}
	}
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UknightGameplayAbility_MonsterAttack::FinishFollowupDamage()
{
	if (bCounterFollowup)
	{
		if (AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo()))
		{
			Monster->FinishFollowupAuraWindow();
		}
	}
}

void UknightGameplayAbility_MonsterAttack::StartAttackWarning(float TimeToHit)
{
	if (CountsAsAttack())
	{
		if (AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo()))
		{
			Monster->ExtendAttackPreparation(TimeToHit);
		}
	}
	StopAttackWarning();
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	UknightAttackWarningSubsystem* const Warnings = GetWorld() ? GetWorld()->GetSubsystem<UknightAttackWarningSubsystem>() : nullptr;
	if ((Warning.bEnabled || bEnragedUnparryableActive) && Character && Warnings)
	{
		// 분노 중 패링 불가로 켜진 예고는 Warning이 꺼져 있어도 그 소켓·크기 설정으로 띄운다.
		FknightAttackWarningSettings Settings = Warning;
		// 분노 중 패링 불가로만 켜진 예고는 가드로 받을 수 있으므로 구르기 경고음을 내지 않는다.
		Settings.bRollOnly = Warning.bEnabled && Warning.bRollOnly;
		Settings.bEnabled = true;
		// 평소에는 패링되는 공격도 분노 중에는 패링 불가로 알린다.
		Settings.bParryable = Warning.bParryable && !bEnragedUnparryableActive;
		ActiveWarningId = Warnings->Start(Character->GetMesh(), Settings, TimeToHit);
	}
	// 패링할 수 있는 타격 직전에 공격 부위를 달아오르게 한다. 다음 타격과 부위는 공격이 끝날 때까지 매 프레임 GetParryTell로 다시 읽는다.
	if (CountsAsAttack())
	{
		if (UknightParryTellSubsystem* const Tells = GetWorld() ? GetWorld()->GetSubsystem<UknightParryTellSubsystem>() : nullptr)
		{
			Tells->Start(*this);
		}
	}
}

bool UknightGameplayAbility_MonsterAttack::IsParryTellAllowed() const
{
	if ((Warning.bEnabled && !Warning.bParryable) || bEnragedUnparryableActive)
	{
		return false;
	}
	// GetEditableHitParams는 값을 바꾸려는 하위 클래스용이라 const가 아니다. 여기서는 읽기만 한다.
	const FknightMeleeHitParams* const Params = const_cast<UknightGameplayAbility_MonsterAttack*>(this)->GetEditableHitParams();
	return Params && Params->bCanBeParried;
}

bool UknightGameplayAbility_MonsterAttack::IsBlockedByRock(const AActor& Target) const
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UWorld* const World = GetWorld();
	const UknightMonsterCrystalSubsystem* const Crystals = World ? World->GetSubsystem<UknightMonsterCrystalSubsystem>() : nullptr;
	if (!Monster || !Crystals || Target.IsA<AknightMonsterCharacterBase>())
	{
		return false;
	}
	const UAbilitySystemComponent* const ASC = Monster->GetAbilitySystemComponent();
	if (ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Airborne))
	{
		return false;
	}
	TArray<AknightMonsterCrystal*> Covering;
	if (!Crystals->FindCoveringCrystals(Monster->GetActorLocation(), Target.GetActorLocation(), Covering))
	{
		return false;
	}
	UE_LOG(LogknightAI, Verbose, TEXT("%s: %s on %s blocked by %s."), *GetNameSafe(Monster), *GetName(), *Target.GetName(), *GetNameSafe(Covering[0]));
	return true;
}

bool UknightGameplayAbility_MonsterAttack::IsRangedHarass() const
{
	const FGameplayTagContainer& Tags = GetAssetTags();
	return CountsAsAttack() && Tags.HasTagExact(knightGameplayTags::Ability_Attack_Ranged) && !Tags.HasTagExact(knightGameplayTags::Ability_Attack_Approach);
}

float UknightGameplayAbility_MonsterAttack::GetMinRange() const
{
	if (MinRangeFromAttack && MinRangeFromAttack != GetClass())
	{
		return GetDefault<UknightGameplayAbility_MonsterAttack>(MinRangeFromAttack)->GetSelection().MaxRange;
	}
	return Selection.MinRange;
}

bool UknightGameplayAbility_MonsterAttack::UsesRangedHarassCooldown() const
{
	return IsRangedHarass() && Selection.MinAngle <= 0.f;
}

void UknightGameplayAbility_MonsterAttack::UpdateRangedAttackStreak() const
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (!Monster)
	{
		return;
	}
	if (IsRangedHarass())
	{
		Monster->SetRangedAttackStreak(Monster->GetRangedAttackStreak() + 1);
		if (Monster->MustApproach())
		{
			UE_LOG(LogknightAI, Log, TEXT("%s: %d ranged attacks in a row (%s), closes in next."), *GetNameSafe(Monster), Monster->GetRangedAttackStreak(), *GetName());
		}
	}
	else if (CountsAsAttack() || GetAssetTags().HasTagExact(knightGameplayTags::Ability_Attack_Approach))
	{
		Monster->SetRangedAttackStreak(0);
	}
}

void UknightGameplayAbility_MonsterAttack::UpdateEnragedParry()
{
	bEnragedUnparryableActive = false;
	FknightMeleeHitParams* const Params = bUnparryableWhenEnraged ? GetEditableHitParams() : nullptr;
	if (!Params)
	{
		return;
	}
	// 어빌리티는 몬스터마다 인스턴스라 자기 사본을 바꾼다. 처음 값(에셋 설정)을 기억해 두고 매번 그 값에서 정한다.
	if (!bHasBaseCanBeParried)
	{
		bHasBaseCanBeParried = true;
		bBaseCanBeParried = Params->bCanBeParried;
	}
	const UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	bEnragedUnparryableActive = ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged);
	Params->bCanBeParried = bBaseCanBeParried && !bEnragedUnparryableActive;
}

void UknightGameplayAbility_MonsterAttack::StopAttackWarning()
{
	if (ActiveWarningId == 0)
	{
		return;
	}
	if (UknightAttackWarningSubsystem* const Warnings = GetWorld() ? GetWorld()->GetSubsystem<UknightAttackWarningSubsystem>() : nullptr)
	{
		Warnings->Stop(ActiveWarningId);
	}
	ActiveWarningId = 0;
}
