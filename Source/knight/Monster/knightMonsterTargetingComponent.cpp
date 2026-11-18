#include "Monster/knightMonsterTargetingComponent.h"
#include "Raid/knightRaidGameMode.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "Engine/World.h"
#include "GenericTeamAgentInterface.h"
#include "Interfaces/CombatInterface.h"
#include "System/knightGameplayTags.h"
#include "TimerManager.h"
#include "knight.h"
#include "knightPerfCounters.h"

UknightMonsterTargetingComponent::UknightMonsterTargetingComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UknightMonsterTargetingComponent::BeginPlay()
{
	Super::BeginPlay();
	LastEvaluationTime = GetWorld()->GetTimeSeconds();
	GetWorld()->GetTimerManager().SetTimer(EvaluationTimer, this, &ThisClass::EvaluateTarget, EvaluationInterval, true);
}

void UknightMonsterTargetingComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(EvaluationTimer);
	}
	if (BoundASC.IsValid())
	{
		if (const UknightCoreAttributeSet* const CoreSet = BoundASC->GetSet<UknightCoreAttributeSet>())
		{
			CoreSet->OnDamaged.RemoveAll(this);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void UknightMonsterTargetingComponent::InitializeTargeting(UAbilitySystemComponent* InASC)
{
	BoundASC = InASC;
	if (const UknightCoreAttributeSet* const CoreSet = InASC ? InASC->GetSet<UknightCoreAttributeSet>() : nullptr)
	{
		CoreSet->OnDamaged.AddUObject(this, &ThisClass::HandleDamaged);
	}
}

void UknightMonsterTargetingComponent::NotifyPerceived(AActor* Actor, bool bSensed)
{
	if (!Actor || Actor == GetOwner() || bStopped)
	{
		return;
	}
	FCandidate* Candidate = FindCandidate(Actor);
	if (!Candidate)
	{
		if (!bSensed)
		{
			return;
		}
		Candidate = &Candidates.AddDefaulted_GetRef();
		Candidate->Actor = Actor;
		Candidate->Priority = PerceivedPriority;
	}
	// Perception은 변화만 알려 주므로, 계속 보이는 타깃은 보이는 동안 갱신이 오지 않는다.
	// 따라서 놓친 순간이 마지막으로 감지된 시점이고, 유지 시간도 그때부터 센다.
	Candidate->bPerceived = bSensed;
	Candidate->LastSensedTime = GetWorld()->GetTimeSeconds();
	// 첫 접촉은 다음 타이머 틱을 기다리지 않고 바로 반응한다.
	if (bSensed && !CurrentTarget.IsValid())
	{
		EvaluateTarget();
	}
}

void UknightMonsterTargetingComponent::AddObjective(AActor* Objective, float Priority)
{
	if (!Objective)
	{
		return;
	}
	FCandidate* Candidate = FindCandidate(Objective);
	if (!Candidate)
	{
		Candidate = &Candidates.AddDefaulted_GetRef();
		Candidate->Actor = Objective;
	}
	Candidate->Priority = Priority;
	Candidate->bObjective = true;
}

void UknightMonsterTargetingComponent::RemoveCandidate(AActor* Actor)
{
	Candidates.RemoveAll([Actor](const FCandidate& Candidate) { return Candidate.Actor.Get() == Actor; });
	if (CurrentTarget.Get() == Actor)
	{
		EvaluateTarget();
	}
}

void UknightMonsterTargetingComponent::HandleDamaged(AActor* DamageInstigator, AActor* DamageCauser, const FGameplayEffectSpec* EffectSpec,
	float Magnitude, float OldValue, float NewValue)
{
	if (!DamageInstigator || DamageInstigator == GetOwner() || bStopped)
	{
		return;
	}
	FCandidate* Candidate = FindCandidate(DamageInstigator);
	if (!Candidate)
	{
		// 맞으면 시야 범위 밖이라도 공격자를 감지한 것으로 친다.
		Candidate = &Candidates.AddDefaulted_GetRef();
		Candidate->Actor = DamageInstigator;
		Candidate->Priority = PerceivedPriority;
		Candidate->bPerceived = true;
	}
	Candidate->LastSensedTime = GetWorld()->GetTimeSeconds();
	Candidate->Threat += Magnitude * ThreatPerDamage;
	if (!CurrentTarget.IsValid())
	{
		EvaluateTarget();
	}
}

void UknightMonsterTargetingComponent::EvaluateTarget()
{
	const AknightRaidGameMode* Raid = GetWorld() ? GetWorld()->GetAuthGameMode<AknightRaidGameMode>() : nullptr;
	if (Raid && (Raid->IsBossEntranceBlocking() || Raid->IsEntrancePendingFor(GetOwner()))) return;
	if (bStopped)
	{
		return;
	}
	KNIGHT_PERF_SCOPE("Monster.Targeting");
	const double Now = GetWorld()->GetTimeSeconds();
	const float Elapsed = static_cast<float>(Now - LastEvaluationTime);
	LastEvaluationTime = Now;
	const float Decay = FMath::Clamp(1.f - ThreatDecayPerSecond * Elapsed, 0.f, 1.f);

	Candidates.RemoveAll([](const FCandidate& Candidate) { return !Candidate.Actor.IsValid(); });

	AActor* Best = nullptr;
	float BestScore = 0.f;
	float CurrentScore = 0.f;
	const FVector OwnerLocation = GetOwner()->GetActorLocation();
	for (FCandidate& Candidate : Candidates)
	{
		Candidate.Threat *= Decay;
		if (CloseAwarenessRadius > 0.f && !Candidate.bObjective
			&& FVector::DistSquared2D(OwnerLocation, Candidate.Actor->GetActorLocation()) <= FMath::Square(CloseAwarenessRadius))
		{
			Candidate.LastSensedTime = Now;
		}
		if (!IsCandidateValid(Candidate, Now))
		{
			continue;
		}
		const float Score = ScoreCandidate(Candidate);
		if (Candidate.Actor == CurrentTarget)
		{
			CurrentScore = Score;
		}
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = Candidate.Actor.Get();
		}
	}

	const bool bKeepCurrent = Best && CurrentTarget.IsValid() && Best != CurrentTarget.Get() && CurrentScore > 0.f
		&& BestScore < CurrentScore * SwitchHysteresis;
	if (!bKeepCurrent)
	{
		SetCurrentTarget(Best);
	}
	UpdateTargetBehind(Now);
	UpdateTargetGuardAndAway(Now);
}

float UknightMonsterTargetingComponent::GetTargetBehindTime() const
{
	const UWorld* const World = GetWorld();
	return TargetBehindSince >= 0.0 && World ? static_cast<float>(World->GetTimeSeconds() - TargetBehindSince) : 0.f;
}

float UknightMonsterTargetingComponent::GetTargetGuardTime() const
{
	const UWorld* const World = GetWorld();
	return TargetGuardSince >= 0.0 && World ? static_cast<float>(World->GetTimeSeconds() - TargetGuardSince) : 0.f;
}

float UknightMonsterTargetingComponent::GetTargetAwayTime() const
{
	const UWorld* const World = GetWorld();
	return TargetAwaySince >= 0.0 && World ? static_cast<float>(World->GetTimeSeconds() - TargetAwaySince) : 0.f;
}

void UknightMonsterTargetingComponent::UpdateTargetGuardAndAway(double Now)
{
	const AActor* const Owner = GetOwner();
	const AActor* const Target = CurrentTarget.Get();
	const UAbilitySystemComponent* const TargetASC = Target ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target) : nullptr;
	const bool bGuarding = TargetASC && TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Guarding);
	if (!bGuarding)
	{
		TargetGuardSince = -1.0;
	}
	else if (TargetGuardSince < 0.0)
	{
		TargetGuardSince = Now;
	}

	if (!Owner || !Target)
	{
		TargetAwaySince = -1.0;
		bHasLastTargetLocation = false;
		return;
	}
	const FVector TargetLocation = Target->GetActorLocation();
	const double Elapsed = Now - LastTargetLocationTime;
	if (bHasLastTargetLocation && Elapsed > UE_KINDA_SMALL_NUMBER)
	{
		const FVector AwayDirection = (TargetLocation - Owner->GetActorLocation()).GetSafeNormal2D();
		const float AwayMove = FVector::DotProduct(TargetLocation - LastTargetLocation, AwayDirection);
		const bool bAway = !AwayDirection.IsNearlyZero() && AwayMove / Elapsed >= AwaySpeed;
		if (!bAway)
		{
			TargetAwaySince = -1.0;
		}
		else if (TargetAwaySince < 0.0)
		{
			// 멀어지기 시작한 것은 지난 평가 직후로 본다. 평가 간격만큼 늦게 세지 않게 한다.
			TargetAwaySince = LastTargetLocationTime;
		}
	}
	LastTargetLocation = TargetLocation;
	LastTargetLocationTime = Now;
	bHasLastTargetLocation = true;
}

void UknightMonsterTargetingComponent::UpdateTargetBehind(double Now)
{
	const AActor* const Owner = GetOwner();
	const AActor* const Target = CurrentTarget.Get();
	bool bBehind = false;
	if (Owner && Target)
	{
		const FVector ToTarget = (Target->GetActorLocation() - Owner->GetActorLocation()).GetSafeNormal2D();
		const float Angle = FMath::Abs(FRotator::NormalizeAxis(ToTarget.Rotation().Yaw - Owner->GetActorRotation().Yaw));
		bBehind = !ToTarget.IsNearlyZero() && Angle >= BehindAngle;
	}
	if (!bBehind)
	{
		TargetBehindSince = -1.0;
	}
	else if (TargetBehindSince < 0.0)
	{
		TargetBehindSince = Now;
	}
}

void UknightMonsterTargetingComponent::StopTargeting()
{
	// 이번 프레임에 이미 쌓인 Perception 이벤트는 사망 후에도 도착할 수 있으니 무시한다.
	bStopped = true;
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(EvaluationTimer);
	}
	Candidates.Reset();
	SetCurrentTarget(nullptr);
}

UknightMonsterTargetingComponent::FCandidate* UknightMonsterTargetingComponent::FindCandidate(const AActor* Actor)
{
	return Candidates.FindByPredicate([Actor](const FCandidate& Candidate) { return Candidate.Actor.Get() == Actor; });
}

float UknightMonsterTargetingComponent::ScoreCandidate(const FCandidate& Candidate) const
{
	const float Distance = FVector::Dist(GetOwner()->GetActorLocation(), Candidate.Actor->GetActorLocation());
	return Candidate.Priority / (1.f + Distance / DistanceFalloff) + Candidate.Threat;
}

bool UknightMonsterTargetingComponent::IsCandidateValid(const FCandidate& Candidate, double Now) const
{
	AActor* const Actor = Candidate.Actor.Get();
	if (!Actor)
	{
		return false;
	}
	const bool bRemembered = Now - Candidate.LastSensedTime <= LoseTargetDelay;
	if (!Candidate.bPerceived && !Candidate.bObjective && !bRemembered)
	{
		return false;
	}
	if (Actor->GetClass()->ImplementsInterface(UCombatInterface::StaticClass()) && ICombatInterface::Execute_IsDeadBP(Actor))
	{
		return false;
	}
	return FGenericTeamId::GetAttitude(GetOwner(), Actor) == ETeamAttitude::Hostile;
}

void UknightMonsterTargetingComponent::SetCurrentTarget(AActor* NewTarget)
{
	AActor* const OldTarget = CurrentTarget.Get();
	if (OldTarget == NewTarget)
	{
		return;
	}
	CurrentTarget = NewTarget;
	TargetBehindSince = -1.0;
	TargetGuardSince = -1.0;
	TargetAwaySince = -1.0;
	bHasLastTargetLocation = false;
	KNIGHT_PERF_COUNT("Monster.TargetChanges", 1);
	UE_LOG(LogknightAI, Log, TEXT("%s target: %s -> %s"), *GetNameSafe(GetOwner()), *GetNameSafe(OldTarget), *GetNameSafe(NewTarget));
	OnTargetChanged.Broadcast(OldTarget, NewTarget);
}
