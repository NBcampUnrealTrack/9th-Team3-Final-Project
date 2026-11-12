#include "Monster/knightMonsterMovementComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDefinition.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "Monster/knightMonsterTurn.h"
#include "System/knightGameplayTags.h"

UknightMonsterMovementComponent::UknightMonsterMovementComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	MaxWalkSpeed = 700.f;
	MaxAcceleration = 800.f;
	BrakingDecelerationWalking = 800.f;
	RotationRate = FRotator(0.f, 90.f, 0.f);
	bOrientRotationToMovement = true;
	bUseControllerDesiredRotation = false;
	GravityScale = 1.5f;

	// 경로 추종 시 곧바로 최고 속도를 내지 않고 무거운 몸체처럼 가속한다.
	bRequestedMoveUseAcceleration = true;
	bUseRVOAvoidance = false;

	LockTags.AddTag(knightGameplayTags::State_Monster_Reacting);
	LockTags.AddTag(knightGameplayTags::State_Dead);
	LockTags.AddTag(knightGameplayTags::State_Monster_HoldPosition);
	SlowTags.AddTag(knightGameplayTags::State_Monster_Exhausted);
}

UAbilitySystemComponent* UknightMonsterMovementComponent::GetOwnerASC() const
{
	if (!CachedASC.IsValid())
	{
		CachedASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	}
	return CachedASC.Get();
}

bool UknightMonsterMovementComponent::IsMovementLocked() const
{
	const UAbilitySystemComponent* const ASC = GetOwnerASC();
	return ASC && ASC->HasAnyMatchingGameplayTags(LockTags);
}

bool UknightMonsterMovementComponent::IsMovementSlowed() const
{
	const UAbilitySystemComponent* const ASC = GetOwnerASC();
	return ASC && ASC->HasAnyMatchingGameplayTags(SlowTags);
}

float UknightMonsterMovementComponent::GetMaxSpeed() const
{
	if (IsMovementLocked())
	{
		return 0.f;
	}
	if (IsMovementSlowed())
	{
		bRunning = false;
		return Super::GetMaxSpeed() * SlowSpeedScale;
	}
	if (RunSpeed > 0.f && MovementMode == MOVE_Walking)
	{
		const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetOwner());
		const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
		const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
		const double Distance = Target ? FVector::Dist2D(Target->GetActorLocation(), Monster->GetActorLocation()) : 0.0;
		bRunning = Target && (Distance > RunStartDistance || (bRunning && Distance > RunStopDistance));
		if (bRunning)
		{
			return RunSpeed;
		}
	}
	return Super::GetMaxSpeed();
}

bool UknightMonsterMovementComponent::IsSlowingFromRun() const
{
	return RunSpeed > 0.f && RunBrakingDeceleration > 0.f && IsMovingOnGround() && Velocity.SizeSquared2D() > FMath::Square(MaxWalkSpeed + 1.f);
}

bool UknightMonsterMovementComponent::ApplyRequestedMove(float DeltaTime, float MaxAccel, float MaxSpeed, float Friction, float BrakingDeceleration,
	FVector& OutAcceleration, float& OutRequestedSpeed)
{
	const FVector OldVelocity = Velocity;
	const bool bApplied = Super::ApplyRequestedMove(DeltaTime, MaxAccel, MaxSpeed, Friction, BrakingDeceleration, OutAcceleration, OutRequestedSpeed);
	// 엔진은 요청 속도보다 빠르면 속도를 바로 요청 속도로 맞춘다. 달리다 걷기로 바뀔 때는 방향만 따르고 크기는 두어서
	// CalcVelocity의 제동(ApplyVelocityBraking)이 RunBrakingDeceleration으로 줄이게 한다.
	if (bApplied && OldVelocity.SizeSquared() > Velocity.SizeSquared() && RunSpeed > 0.f && RunBrakingDeceleration > 0.f
		&& IsMovingOnGround() && OldVelocity.SizeSquared2D() > FMath::Square(MaxWalkSpeed + 1.f))
	{
		Velocity = Velocity.GetSafeNormal() * OldVelocity.Size();
	}
	return bApplied;
}

void UknightMonsterMovementComponent::CalcVelocity(float DeltaTime, float Friction, bool bFluid, float BrakingDeceleration)
{
	if (TryStartMoveTurn())
	{
		// 회전 몽타주가 다음 프레임부터 루트 모션으로 옮긴다. 이번 프레임은 출발하지 않는다.
		Velocity.X = 0.0;
		Velocity.Y = 0.0;
		return;
	}
	Super::CalcVelocity(DeltaTime, Friction, bFluid, BrakingDeceleration);

	// 걸으려 할 때만(입력 가속이나 AI 요청 속도가 있을 때) 제한한다. 밀려나며 미끄러지는 감속은 건드리지 않는다.
	const AActor* const Owner = GetOwner();
	if (FacingMoveAngle <= 0.f || !Owner || !IsMovingOnGround() || HasAnimRootMotion() || (Acceleration.IsNearlyZero() && !bHasRequestedVelocity))
	{
		return;
	}
	// 몸이 다 돌기 전에는 정면 쪽으로만 걷는다. 회전(Orient to Movement)은 가속·요청 속도 방향을 보고 돌아서 그대로 타깃 쪽으로 돈다.
	const FVector Forward = Owner->GetActorForwardVector().GetSafeNormal2D();
	const FVector MoveDir = Velocity.GetSafeNormal2D();
	if (Forward.IsNearlyZero() || MoveDir.IsNearlyZero())
	{
		return;
	}
	const float Angle = FMath::RadiansToDegrees(FMath::Atan2(FVector::CrossProduct(Forward, MoveDir).Z, FVector::DotProduct(Forward, MoveDir)));
	const float Excess = FMath::Abs(Angle) - FacingMoveAngle;
	if (Excess > 0.f)
	{
		const FVector Clamped = Forward.RotateAngleAxis(FMath::Sign(Angle) * FacingMoveAngle, FVector::UpVector);
		const float Speed2D = Velocity.Size2D() * FMath::Max(FacingMoveMinSpeedRatio, FMath::Cos(FMath::DegreesToRadians(Excess)));
		Velocity = FVector(Clamped.X * Speed2D, Clamped.Y * Speed2D, Velocity.Z);
	}
}

bool UknightMonsterMovementComponent::TryStartMoveTurn()
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(CharacterOwner);
	const UknightMonsterDefinition* const Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	if (!Definition || !Definition->bTurnMontageBeforeMove || !IsMovingOnGround() || HasAnimRootMotion() || IsMovementLocked())
	{
		return false;
	}
	// 출발할 때만 본다. 이미 걷고 있으면 이동 방향 회전과 FacingMoveAngle로 호를 그리며 돈다.
	if (Velocity.SizeSquared2D() > FMath::Square(0.25f * MaxWalkSpeed))
	{
		return false;
	}
	const FVector Desired = bHasRequestedVelocity ? RequestedVelocity : Acceleration;
	const FVector Direction = Desired.GetSafeNormal2D();
	const UAnimInstance* const AnimInstance = Monster->GetMesh() ? Monster->GetMesh()->GetAnimInstance() : nullptr;
	if (Direction.IsNearlyZero() || !AnimInstance || AnimInstance->IsAnyMontagePlaying())
	{
		return false;
	}
	const float Delta = FRotator::NormalizeAxis(Direction.Rotation().Yaw - Monster->GetActorRotation().Yaw);
	// 걸으면서 FacingMoveAngle 안쪽으로 걸을 수 있는 각도는 몽타주 없이 걸으며 돈다.
	return knightMonsterTurn::StartTurnMontage(*Monster, Delta, FMath::Max(Definition->TurnMontageMinAngle, FacingMoveAngle)) != nullptr;
}

void UknightMonsterMovementComponent::SetTurnMontage(const UAnimMontage* const Montage, const float BaseRate)
{
	TurnMontage = Montage;
	TurnMontageBaseRate = BaseRate;
	UpdateTurnMontageRate();
}

void UknightMonsterMovementComponent::UpdateTurnMontageRate()
{
	const UAnimMontage* const Montage = TurnMontage.Get();
	if (!Montage)
	{
		return;
	}
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(CharacterOwner);
	const UknightMonsterDefinition* const Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	UAnimInstance* const AnimInstance = Monster && Monster->GetMesh() ? Monster->GetMesh()->GetAnimInstance() : nullptr;
	const FAnimMontageInstance* const Instance = AnimInstance ? AnimInstance->GetActiveInstanceForMontage(Montage) : nullptr;
	if (!Definition || !Instance || Instance->IsStopped())
	{
		TurnMontage.Reset();
		return;
	}
	AnimInstance->Montage_SetPlayRate(Montage, TurnMontageBaseRate * knightMonsterTurn::GetEaseScale(*Definition, *Montage, Instance->GetPosition()));
}

void UknightMonsterMovementComponent::ApplyVelocityBraking(float DeltaTime, float Friction, float BrakingDeceleration)
{
	if (IsSlowingFromRun())
	{
		// 마찰 없이 일정한 감속으로 줄인다. 걷는 속도 아래로 내려가면 다음 프레임부터 원래 제동을 쓴다.
		Super::ApplyVelocityBraking(DeltaTime, 0.f, RunBrakingDeceleration);
		return;
	}
	Super::ApplyVelocityBraking(DeltaTime, Friction, BrakingDeceleration);
}

void UknightMonsterMovementComponent::StopMovementImmediately()
{
	// AI 이동이 끝나거나 끊길 때(StopMovementKeepPathing) 엔진은 속도를 바로 0으로 만든다. 달리던 중이면 요청 이동만 지우고
	// 속도는 남겨서 RunBrakingDeceleration으로 줄인다. 경직·다운 같은 다른 정지는 그대로 바로 선다.
	if (!GetNavMovementProperties()->bStopMovementAbortPaths && IsSlowingFromRun())
	{
		StopActiveMovement();
		return;
	}
	Super::StopMovementImmediately();
}

FRotator UknightMonsterMovementComponent::GetDeltaRotation(float DeltaTime) const
{
	const FRotator DeltaRotation = Super::GetDeltaRotation(DeltaTime);
	return IsMovementSlowed() ? DeltaRotation * SlowTurnScale : DeltaRotation;
}

void UknightMonsterMovementComponent::PhysicsRotation(float DeltaTime)
{
	// 이렇게 하지 않으면 몬스터가 휘청이는 동안 Orient-to-movement가 마지막 경로 쪽으로 계속 회전시킨다.
	if (!IsMovementLocked())
	{
		Super::PhysicsRotation(DeltaTime);
	}
}

void UknightMonsterMovementComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	UpdateTurnMontageRate();

	if (FMath::IsNearlyZero(TurnSpeed))
	{
		return;
	}
	// 회전이 끝났거나(허용 각도 도달) 회전을 요청하던 쪽이 멈췄으면(최대 시간 등) 남은 속도를 관성으로 줄인다.
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (!bCoastingTurn && Now - LastTurnTime < 0.1)
	{
		return;
	}
	AActor* const Owner = GetOwner();
	if (!Owner || IsMovementLocked() || TurnAcceleration <= 0.f)
	{
		TurnSpeed = 0.f;
		return;
	}
	const float NewSpeed = FMath::FInterpConstantTo(TurnSpeed, 0.f, DeltaTime, TurnAcceleration);
	const float Step = 0.5f * (TurnSpeed + NewSpeed) * DeltaTime;
	TurnSpeed = NewSpeed;
	Owner->SetActorRotation(FRotator(0.f, Owner->GetActorRotation().Yaw + Step, 0.f));
}

bool UknightMonsterMovementComponent::TurnTowards(const FVector& WorldLocation, float DeltaTime, float TurnRate, float ToleranceDegrees)
{
	AActor* const Owner = GetOwner();
	if (!Owner)
	{
		return true;
	}
	if (IsMovementLocked())
	{
		return false;
	}
	const FVector ToTarget = (WorldLocation - Owner->GetActorLocation()).GetSafeNormal2D();
	if (ToTarget.IsNearlyZero())
	{
		return true;
	}
	const float CurrentYaw = Owner->GetActorRotation().Yaw;
	const float DesiredYaw = ToTarget.Rotation().Yaw;
	const float Delta = FRotator::NormalizeAxis(DesiredYaw - CurrentYaw);

	if (IsMovementSlowed())
	{
		// 지친 몬스터가 주위를 도는 타깃을 따라 계속 돌지 않게 한다. 이미 돌고 있으면 끝까지 돈다.
		if (FMath::IsNearlyZero(TurnSpeed) && FMath::Abs(Delta) < SlowTurnStartAngle)
		{
			return true;
		}
		TurnRate *= SlowTurnScale;
	}

	LastTurnTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (FMath::Abs(Delta) <= ToleranceDegrees)
	{
		// 남은 속도는 TickComponent가 줄인다. 감속 곡선(v = sqrt(2 a d)) 덕분에 관성으로 돈 만큼이 남은 각도와 거의 같다.
		bCoastingTurn = TurnAcceleration > 0.f;
		if (!bCoastingTurn)
		{
			TurnSpeed = 0.f;
		}
		return true;
	}
	bCoastingTurn = false;

	float Step;
	if (TurnAcceleration > 0.f)
	{
		// 남은 각도 안에 멈출 수 있는 속도(v = sqrt(2 a d))를 넘지 않게 해서, 목표 근처에서 저절로 감속한다.
		const float StopSpeed = FMath::Sqrt(2.f * TurnAcceleration * FMath::Abs(Delta));
		const float DesiredSpeed = FMath::Sign(Delta) * FMath::Min(TurnRate, StopSpeed);
		TurnSpeed = FMath::FInterpConstantTo(TurnSpeed, DesiredSpeed, DeltaTime, TurnAcceleration);
		Step = TurnSpeed * DeltaTime;
		if (FMath::Sign(Step) != FMath::Sign(Delta))
		{
			// 목표가 반대편으로 넘어갔다. 감속이 끝날 때까지 더 돌지 않는다.
			Step = 0.f;
		}
		else if (FMath::Abs(Step) > FMath::Abs(Delta))
		{
			Step = Delta;
		}
	}
	else
	{
		Step = FMath::Clamp(Delta, -TurnRate * DeltaTime, TurnRate * DeltaTime);
	}
	Owner->SetActorRotation(FRotator(0.f, CurrentYaw + Step, 0.f));
	const bool bDone = FMath::Abs(Delta - Step) <= ToleranceDegrees;
	bCoastingTurn = bDone && TurnAcceleration > 0.f;
	if (bDone && !bCoastingTurn)
	{
		TurnSpeed = 0.f;
	}
	return bDone;
}
