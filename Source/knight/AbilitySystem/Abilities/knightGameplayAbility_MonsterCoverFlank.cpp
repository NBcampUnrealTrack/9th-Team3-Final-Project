#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterCoverFlank.h"

#include "Abilities/Tasks/AbilityTask_Repeat.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "knight.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterCrystal.h"
#include "Monster/knightMonsterCrystalSubsystem.h"
#include "Monster/knightMonsterMovementComponent.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "System/knightGameplayTags.h"

namespace knightMonsterCoverFlank
{
	constexpr float TickInterval = 1.f / 60.f;
	constexpr int32 MaxTicks = 100000;
	// 바위에 비벼서 조금씩 밀리는 것은 옆자리로 다가간 것으로 세지 않는다.
	constexpr float ProgressDistance = 40.f;
	constexpr float NoProgressTime = 2.f;
}

UknightGameplayAbility_MonsterCoverFlank::UknightGameplayAbility_MonsterCoverFlank(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	FGameplayTagContainer Tags = GetAssetTags();
	Tags.AddTag(knightGameplayTags::Ability_Attack_Ranged);
	Tags.AddTag(knightGameplayTags::Ability_Attack_Approach);
	SetAssetTags(Tags);
	// 걸어가며 방향을 잡는다. 도착한 뒤 연계 공격이 타깃 쪽으로 돈다.
	bAutoFaceTarget = false;
}

float UknightGameplayAbility_MonsterCoverFlank::GetSelectionWeight(const FknightMonsterAttackContext& Context) const
{
	const float Weight = Super::GetSelectionWeight(Context);
	if (Weight <= 0.f || !Context.Monster || !Context.Target)
	{
		return 0.f;
	}
	const AknightMonsterCrystal* const Crystal = FindHidingCrystal(Context.Monster->GetActorLocation(), *Context.Target);
	if (!Crystal)
	{
		return 0.f;
	}
	const FVector Goal = ComputeFlankPoint(*Context.Monster, *Context.Target, *Crystal);
	return FVector::Dist2D(Goal, Context.Monster->GetActorLocation()) >= MinMoveDistance ? Weight : 0.f;
}

AknightMonsterCrystal* UknightGameplayAbility_MonsterCoverFlank::FindHidingCrystal(const FVector& From, const AActor& Target) const
{
	const UWorld* const World = Target.GetWorld();
	const UknightMonsterCrystalSubsystem* const Crystals = World ? World->GetSubsystem<UknightMonsterCrystalSubsystem>() : nullptr;
	TArray<AknightMonsterCrystal*> Covering;
	if (!Crystals || !Crystals->FindCoveringCrystals(From, Target.GetActorLocation(), Covering))
	{
		return nullptr;
	}
	AknightMonsterCrystal* Best = nullptr;
	double BestDistance = MaxHideDistance;
	for (AknightMonsterCrystal* const Crystal : Covering)
	{
		// 뭉치는 중이거나 날아가는 바위는 엄폐가 아니다.
		if (!Crystal || Crystal->IsAirborne())
		{
			continue;
		}
		const double Distance = FVector::Dist2D(Crystal->GetActorLocation(), Target.GetActorLocation());
		if (Distance <= BestDistance)
		{
			BestDistance = Distance;
			Best = Crystal;
		}
	}
	return Best;
}

FVector UknightGameplayAbility_MonsterCoverFlank::ComputeFlankPoint(const AActor& Monster, const AActor& Target, const AknightMonsterCrystal& Crystal) const
{
	const FVector CrystalLocation = Crystal.GetActorLocation();
	const FVector MonsterLocation = Monster.GetActorLocation();
	const FVector ToTarget = Target.GetActorLocation() - CrystalLocation;
	FVector Behind = ToTarget.GetSafeNormal2D();
	if (Behind.IsNearlyZero())
	{
		Behind = (Target.GetActorLocation() - MonsterLocation).GetSafeNormal2D();
	}
	const FVector Side(-Behind.Y, Behind.X, 0.f);
	// 몬스터가 이미 있는 쪽으로 비켜서야 결정을 크게 돌아가지 않는다.
	const float SideSign = FVector::DotProduct(MonsterLocation - CrystalLocation, Side) >= 0.f ? 1.f : -1.f;
	const ACharacter* const Character = Cast<ACharacter>(&Monster);
	const float CapsuleRadius = Character && Character->GetCapsuleComponent() ? Character->GetCapsuleComponent()->GetScaledCapsuleRadius() : 0.f;
	const float SideDistance = Crystal.GetMonsterBlockRadius() + CapsuleRadius + SideMargin;
	const float BehindDistance = FMath::Min(BehindOffset, 0.5f * static_cast<float>(ToTarget.Size2D()));
	FVector Offset = Side * SideSign * SideDistance + Behind * BehindDistance;
	const float MaxReach = Crystal.GetExplosionRadius() * ExplosionRadiusRatio;
	if (MaxReach > 0.f && Offset.Size2D() > MaxReach)
	{
		Offset = Offset.GetSafeNormal2D() * MaxReach;
	}
	return FVector(CrystalLocation.X + Offset.X, CrystalLocation.Y + Offset.Y, MonsterLocation.Z);
}

void UknightGameplayAbility_MonsterCoverFlank::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	AknightMonsterCrystal* const Crystal = Monster && Target ? FindHidingCrystal(Monster->GetActorLocation(), *Target) : nullptr;
	if (!Crystal || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	FlankCrystal = Crystal;
	FlankStart = Monster->GetActorLocation();
	Elapsed = 0.f;
	SinceCoverCheck = 0.f;
	FlankGoal = ComputeFlankPoint(*Monster, *Target, *Crystal);
	ProgressGoalDistance = FVector::Dist2D(FlankStart, FlankGoal);
	LastProgressTime = 0.f;
	WalkDirection = (FlankGoal - FlankStart).GetSafeNormal2D();
	UE_LOG(LogknightAI, Log, TEXT("%s: target hides behind %s, flanks to %.0f cm from it."), *GetNameSafe(Monster), *GetNameSafe(Crystal),
		FVector::Dist2D(FlankGoal, Crystal->GetActorLocation()));

	UAbilityTask_Repeat* const TickTask = UAbilityTask_Repeat::RepeatAction(this, knightMonsterCoverFlank::TickInterval, knightMonsterCoverFlank::MaxTicks);
	TickTask->OnPerformAction.AddDynamic(this, &ThisClass::HandleTick);
	TickTask->ReadyForActivation();
}

void UknightGameplayAbility_MonsterCoverFlank::HandleTick(int32 ActionNumber)
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterMovementComponent* const Movement = Monster ? Monster->GetMonsterMovementComponent() : nullptr;
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	const AknightMonsterCrystal* const Crystal = FlankCrystal.Get();
	if (!Monster || !Movement || !Target || !Crystal || !Crystal->IsCover())
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
		return;
	}
	const float DeltaTime = GetMonsterTimeStep(knightMonsterCoverFlank::TickInterval);
	Elapsed += DeltaTime;
	const FVector ToGoal = FlankGoal - Monster->GetActorLocation();
	const float GoalDistance = static_cast<float>(ToGoal.Size2D());
	SinceCoverCheck += DeltaTime;
	if (SinceCoverCheck >= RepathInterval)
	{
		SinceCoverCheck = 0.f;
		// 타깃이 바위를 돌아 처음 숨었던 자리에서 벗어나면 새 옆자리까지 따라 돌지 않는다.
		const bool bTargetMovedOut = FindHidingCrystal(FlankStart, *Target) != Crystal;
		const bool bFlankOpen = !bTargetMovedOut
			&& FVector::DistSquared2D(Monster->GetActorLocation(), Crystal->GetActorLocation()) <= FMath::Square(Crystal->GetExplosionRadius())
			&& !IsBlockedByRock(*Target);
		if (bTargetMovedOut || bFlankOpen)
		{
			UE_LOG(LogknightAI, Log, TEXT("%s: cover flank ends after %.1f s (%s)."), *GetNameSafe(Monster), Elapsed,
				bTargetMovedOut ? TEXT("target moved out of initial cover") : TEXT("flank open"));
			EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
			return;
		}
	}
	if (ProgressGoalDistance - GoalDistance >= knightMonsterCoverFlank::ProgressDistance)
	{
		ProgressGoalDistance = GoalDistance;
		LastProgressTime = Elapsed;
	}
	const bool bArrived = GoalDistance <= AcceptanceRadius;
	const bool bStalled = Elapsed - LastProgressTime >= knightMonsterCoverFlank::NoProgressTime;
	// 결정에서 벗어난 타깃은 더 쫓지 않는다(StateTree가 다시 고른다).
	const bool bTargetLeft = FVector::Dist2D(Crystal->GetActorLocation(), Target->GetActorLocation()) > MaxHideDistance * 1.5f;
	if (bArrived || bTargetLeft || bStalled || Elapsed >= MaxMoveTime)
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: cover flank ends after %.1f s (%s, %.0f cm from the crystal)."), *GetNameSafe(Monster), Elapsed,
			bArrived ? TEXT("arrived") : bTargetLeft ? TEXT("target left the cover") : bStalled ? TEXT("no progress") : TEXT("timed out"),
			FVector::Dist2D(Monster->GetActorLocation(), Crystal->GetActorLocation()));
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
		return;
	}
	if (Movement->IsMovementLocked())
	{
		return;
	}
	const FVector Desired = ToGoal.GetSafeNormal2D();
	if (WalkDirection.IsNearlyZero() || TurnRate <= 0.f)
	{
		WalkDirection = Desired;
	}
	else
	{
		// 지금 걷는 방향에서 목표 방향까지 남은 각을 이번 틱에 돌 수 있는 만큼만 돈다.
		const float Remaining = FMath::RadiansToDegrees(FMath::Atan2(FVector::CrossProduct(WalkDirection, Desired).Z, FVector::DotProduct(WalkDirection, Desired)));
		const float Step = FMath::Clamp(Remaining, -TurnRate * DeltaTime, TurnRate * DeltaTime);
		WalkDirection = WalkDirection.RotateAngleAxis(Step, FVector::UpVector).GetSafeNormal2D();
	}
	// 아날로그 입력 크기만큼 최대 속도가 줄어 설 자리에 가까워지면 감속한다.
	const float Scale = FMath::Clamp(GoalDistance / SlowDownDistance, 0.3f, 1.f);
	Monster->AddMovementInput(WalkDirection, Scale);
}

void UknightGameplayAbility_MonsterCoverFlank::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	FlankCrystal.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
