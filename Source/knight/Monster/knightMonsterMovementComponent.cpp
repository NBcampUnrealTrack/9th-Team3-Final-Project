#include "Monster/knightMonsterMovementComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterCrystal.h"
#include "Monster/knightMonsterCrystalSubsystem.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "Monster/knightMonsterDefinition.h"
#include "Monster/knightMonsterSpikeProjectile.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "Monster/knightMonsterTurn.h"
#include "System/knightGameplayTags.h"
#include "knight.h"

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
	// 회전 몽타주가 돌아갈 방향도 바위를 돌아가는 방향이어야 한 번만 돈다.
	SteerAroundRock();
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

FVector UknightMonsterMovementComponent::CalcAnimRootMotionVelocity(const FVector& RootMotionDeltaMove, float DeltaSeconds, const FVector& CurrentVelocity) const
{
	FVector Delta = RootMotionDeltaMove;
	Delta.Z *= RootMotionHeightScale;
	return Super::CalcAnimRootMotionVelocity(Delta, DeltaSeconds, CurrentVelocity);
}

void UknightMonsterMovementComponent::ApplyRootMotionToVelocity(float DeltaTime)
{
	Super::ApplyRootMotionToVelocity(DeltaTime);
	// 부모는 애니메이션 루트 모션 속도로 매번 새로 덮어쓰고 돌아온다. 그 위에 한 번 더하므로 하위 스텝마다 쌓이지 않는다.
	if (HasAnimRootMotion() && DeltaTime > 0.f && CharacterOwner && CurrentRootMotion.HasAdditiveVelocity())
	{
		const FVector::FReal SavedZ = Velocity.Z;
		CurrentRootMotion.AccumulateAdditiveRootMotionVelocity(DeltaTime, *CharacterOwner, *this, Velocity);
		if (IsMovingOnGround())
		{
			Velocity.Z = SavedZ;
		}
	}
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

bool UknightMonsterMovementComponent::ComputeTurnStep(const float CurrentYaw, const float DesiredYaw, const float DeltaTime,
	float TurnRate, const float ToleranceDegrees, float& InOutTurnSpeed, float& OutStep, bool& OutCoasting) const
{
	OutStep = 0.f;
	OutCoasting = false;
	const float Delta = FRotator::NormalizeAxis(DesiredYaw - CurrentYaw);

	if (IsMovementSlowed())
	{
		// 지친 몬스터가 주위를 도는 타깃을 따라 계속 돌지 않게 한다. 이미 돌고 있으면 끝까지 돈다.
		if (FMath::IsNearlyZero(InOutTurnSpeed) && FMath::Abs(Delta) < SlowTurnStartAngle)
		{
			return true;
		}
		TurnRate *= SlowTurnScale;
	}

	if (FMath::Abs(Delta) <= ToleranceDegrees)
	{
		// 남은 속도는 TickComponent가 줄인다. 감속 곡선(v = sqrt(2 a d)) 덕분에 관성으로 돈 만큼이 남은 각도와 거의 같다.
		OutCoasting = TurnAcceleration > 0.f;
		if (!OutCoasting)
		{
			InOutTurnSpeed = 0.f;
		}
		return true;
	}

	if (TurnAcceleration > 0.f)
	{
		// 남은 각도 안에 멈출 수 있는 속도(v = sqrt(2 a d))를 넘지 않게 해서, 목표 근처에서 저절로 감속한다.
		const float StopSpeed = FMath::Sqrt(2.f * TurnAcceleration * FMath::Abs(Delta));
		const float DesiredSpeed = FMath::Sign(Delta) * FMath::Min(TurnRate, StopSpeed);
		InOutTurnSpeed = FMath::FInterpConstantTo(InOutTurnSpeed, DesiredSpeed, DeltaTime, TurnAcceleration);
		OutStep = InOutTurnSpeed * DeltaTime;
		if (FMath::Sign(OutStep) != FMath::Sign(Delta))
		{
			// 목표가 반대편으로 넘어갔다. 감속이 끝날 때까지 더 돌지 않는다.
			OutStep = 0.f;
		}
		else if (FMath::Abs(OutStep) > FMath::Abs(Delta))
		{
			OutStep = Delta;
		}
	}
	else
	{
		OutStep = FMath::Clamp(Delta, -TurnRate * DeltaTime, TurnRate * DeltaTime);
	}

	const bool bDone = FMath::Abs(Delta - OutStep) <= ToleranceDegrees;
	OutCoasting = bDone && TurnAcceleration > 0.f;
	if (bDone && !OutCoasting)
	{
		InOutTurnSpeed = 0.f;
	}
	return bDone;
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

	LastTurnTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	float Step = 0.f;
	const bool bDone = ComputeTurnStep(CurrentYaw, DesiredYaw, DeltaTime, TurnRate, ToleranceDegrees, TurnSpeed, Step, bCoastingTurn);
	if (!FMath::IsNearlyZero(Step))
	{
		Owner->SetActorRotation(FRotator(0.f, CurrentYaw + Step, 0.f));
	}
	return bDone;
}

float UknightMonsterMovementComponent::PredictTurnTowardsYawDelta(const FVector& WorldLocation, const float DurationSeconds,
	const float TurnRate, const float ToleranceDegrees) const
{
	const AActor* const Owner = GetOwner();
	if (!Owner || DurationSeconds <= 0.f || IsMovementLocked())
	{
		return 0.f;
	}
	const FVector ToTarget = (WorldLocation - Owner->GetActorLocation()).GetSafeNormal2D();
	if (ToTarget.IsNearlyZero())
	{
		return 0.f;
	}

	const float StartYaw = Owner->GetActorRotation().Yaw;
	const float DesiredYaw = ToTarget.Rotation().Yaw;
	float SimYaw = StartYaw;
	float SimSpeed = TurnSpeed;
	bool bReached = false;
	float Remaining = DurationSeconds;
	constexpr float FixedStep = 1.f / 30.f;
	while (Remaining > KINDA_SMALL_NUMBER)
	{
		const float Dt = FMath::Min(FixedStep, Remaining);
		Remaining -= Dt;
		if (!bReached)
		{
			float Step = 0.f;
			bool bCoasting = false;
			bReached = ComputeTurnStep(SimYaw, DesiredYaw, Dt, TurnRate, ToleranceDegrees, SimSpeed, Step, bCoasting);
			SimYaw += Step;
		}
		else if (!FMath::IsNearlyZero(SimSpeed) && TurnAcceleration > 0.f)
		{
			const float NewSpeed = FMath::FInterpConstantTo(SimSpeed, 0.f, Dt, TurnAcceleration);
			SimYaw += 0.5f * (SimSpeed + NewSpeed) * Dt;
			SimSpeed = NewSpeed;
		}
		else
		{
			break;
		}
	}
	return FRotator::NormalizeAxis(SimYaw - StartYaw);
}

FVector UknightMonsterMovementComponent::ComputeSlideVector(const FVector& Delta, const float Time, const FVector& Normal, const FHitResult& Hit) const
{
	const FVector Slide = Super::ComputeSlideVector(Delta, Time, Normal, Hit);
	const AActor* const Rock = Hit.GetActor();
	if (!IsMovingOnGround() || !Rock || !Rock->IsA<AknightMonsterCrystal>() || !UpdatedComponent)
	{
		return Slide;
	}
	const FVector Move2D(Delta.X, Delta.Y, 0.f);
	const FVector Away = (UpdatedComponent->GetComponentLocation() - Rock->GetActorLocation()).GetSafeNormal2D();
	if (Move2D.IsNearlyZero() || Away.IsNearlyZero())
	{
		return Slide;
	}
	// 바위는 대체로 둥글어서 표면 법선 대신 바위 중심에서 나가는 방향으로 둘레를 잡는다(울퉁불퉁한 면에서 떨지 않게).
	// 둥근 면에 정면으로 부딪히면 표면 방향 성분이 거의 0이라, 미는 거리 그대로 둘레를 따라 옮긴다.
	// SteerAroundRock의 Perp는 몬스터→바위 기준이라 여기(바위→몬스터 기준)와 부호가 반대다.
	const float Side = SteerRock.Get() == Rock && RockSteerSide != 0.f ? -RockSteerSide : (FVector::CrossProduct(Away, Move2D).Z >= 0.f ? 1.f : -1.f);
	const FVector Tangent = FVector(-Away.Y, Away.X, 0.f) * Side;
	return Tangent * (Move2D.Size() * Time) + FVector(0.f, 0.f, Slide.Z);
}

FVector UknightMonsterMovementComponent::SteerAroundRock(const FVector& Desired) const
{
	const FVector Desired2D(Desired.X, Desired.Y, 0.f);
	const UWorld* const World = GetWorld();
	const UknightMonsterCrystalSubsystem* const Crystals = World ? World->GetSubsystem<UknightMonsterCrystalSubsystem>() : nullptr;
	const AActor* const Owner = GetOwner();
	if (!Crystals || !Owner || !UpdatedComponent || !CharacterOwner || Desired2D.IsNearlyZero() || !IsMovingOnGround())
	{
		SteerRock.Reset();
		return Desired;
	}
	const FVector Location = UpdatedComponent->GetComponentLocation();
	const FVector Dir = Desired2D.GetSafeNormal();
	const float CapsuleRadius = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleRadius();
	// 가는 길을 가로막는 바위 중 가장 가까운 것: 몬스터에서 가는 방향으로 그은 선이 (엄폐 반경 + 캡슐 반경 + 여유) 원을 지난다.
	const AknightMonsterCrystal* Blocking = nullptr;
	float BlockingAlong = TNumericLimits<float>::Max();
	float BlockingRadius = 0.f;
	for (const TWeakObjectPtr<AknightMonsterCrystal>& Weak : Crystals->GetCrystals())
	{
		const AknightMonsterCrystal* const Crystal = Weak.Get();
		if (!Crystal || !Crystal->BlocksMonster(*Owner))
		{
			continue;
		}
		const float Radius = Crystal->GetMonsterBlockRadius() + CapsuleRadius + RockSteerMargin;
		const FVector ToRock = (Crystal->GetActorLocation() - Location) * FVector(1.f, 1.f, 0.f);
		const float Along = FVector::DotProduct(ToRock, Dir);
		const float Distance = ToRock.Size();
		if (Along <= 0.f || Distance > Radius + RockSteerRange || (ToRock - Dir * Along).SizeSquared() >= FMath::Square(Radius))
		{
			continue;
		}
		if (Along < BlockingAlong)
		{
			BlockingAlong = Along;
			Blocking = Crystal;
			BlockingRadius = Radius;
		}
	}
	if (!Blocking)
	{
		SteerRock.Reset();
		return Desired;
	}
	const FVector ToRock = (Blocking->GetActorLocation() - Location) * FVector(1.f, 1.f, 0.f);
	const float Distance = ToRock.Size();
	const FVector ToRockDir = ToRock.GetSafeNormal();
	const FVector Perp(-ToRockDir.Y, ToRockDir.X, 0.f);
	if (SteerRock.Get() != Blocking || RockSteerSide == 0.f)
	{
		// 가려던 방향이 바위 중심에서 기운 쪽으로 돈다. 정면이면 오른쪽.
		RockSteerSide = FVector::DotProduct(Dir, Perp) >= 0.f ? 1.f : -1.f;
		SteerRock = Blocking;
	}
	FVector Steered;
	if (Distance > BlockingRadius)
	{
		// 바위 테두리 원에 닿는 접선 방향.
		const float Angle = FMath::Asin(FMath::Clamp(BlockingRadius / Distance, 0.f, 1.f));
		Steered = ToRockDir * FMath::Cos(Angle) + Perp * (RockSteerSide * FMath::Sin(Angle));
	}
	else
	{
		// 이미 테두리 안: 둘레 방향으로 돌며 조금 바깥으로 벌린다.
		Steered = (Perp * RockSteerSide - ToRockDir * 0.3f).GetSafeNormal();
	}
	return Steered * Desired2D.Size() + FVector(0.f, 0.f, Desired.Z);
}

void UknightMonsterMovementComponent::SteerAroundRock()
{
	if (bHasRequestedVelocity)
	{
		RequestedVelocity = SteerAroundRock(RequestedVelocity);
	}
	else if (!Acceleration.IsNearlyZero())
	{
		Acceleration = SteerAroundRock(Acceleration);
	}
	else
	{
		SteerRock.Reset();
	}
}

float UknightMonsterMovementComponent::GetBodyReach(const FVector& Direction) const
{
	const USkeletalMeshComponent* const BodyMesh = CharacterOwner ? CharacterOwner->GetMesh() : nullptr;
	const FVector Flat = Direction.GetSafeNormal2D();
	if (!BodyMesh || Flat.IsNearlyZero())
	{
		return 0.f;
	}
	// 지금 자세의 뼈 위치(컴포넌트 공간)를 월드로 옮겨, 액터 가운데에서 그 방향으로 가장 먼 뼈까지의 투영 길이를 잰다.
	const FTransform& ComponentTransform = BodyMesh->GetComponentTransform();
	const FVector Origin = CharacterOwner->GetActorLocation();
	float Reach = 0.f;
	for (const FTransform& Bone : BodyMesh->GetComponentSpaceTransforms())
	{
		Reach = FMath::Max(Reach, static_cast<float>(FVector::DotProduct(ComponentTransform.TransformPosition(Bone.GetLocation()) - Origin, Flat)));
	}
	return Reach;
}

bool UknightMonsterMovementComponent::MoveUpdatedComponentImpl(const FVector& Delta, const FQuat& NewRotation, bool bSweep, FHitResult* OutHit,
	ETeleportType Teleport)
{
	// 순간 이동과 끼임 풀기(쓸지 않는 이동)는 그대로 둔다.
	return Super::MoveUpdatedComponentImpl(bSweep && Teleport == ETeleportType::None ? LimitMoveByBody(Delta) : Delta, NewRotation, bSweep, OutHit, Teleport);
}

FVector UknightMonsterMovementComponent::LimitMoveByBody(const FVector& Delta, bool bPredict, float MinBodyReach) const
{
	UWorld* const World = GetWorld();
	const UCapsuleComponent* const Capsule = CharacterOwner ? CharacterOwner->GetCapsuleComponent() : nullptr;
	if (!bLimitRootMotionByBody || !World || !Capsule || !UpdatedComponent || (!bPredict && !HasAnimRootMotion() && !CurrentRootMotion.HasActiveRootMotionSources()))
	{
		return Delta;
	}
	const FVector Flat(Delta.X, Delta.Y, 0.f);
	const float Length = Flat.Size();
	if (Length < 0.1f)
	{
		return Delta;
	}
	const FVector Direction = Flat / Length;
	// 몸 앞 끝을 작은 구로 보고, 캡슐 가운데에서 그 구가 앞 끝에 오기까지의 거리(Lead)만큼 더 내다본다.
	const float CapsuleRadius = Capsule->GetScaledCapsuleRadius();
	const float Radius = CapsuleRadius * 0.5f;
	const float Lead = FMath::Max(GetBodyReach(Direction), MinBodyReach) - Radius;
	if (Lead <= CapsuleRadius - Radius)
	{
		// 이쪽으로는 몸이 캡슐보다 나오지 않는다. 캡슐 충돌이 맡는다.
		return Delta;
	}
	const FVector Start = UpdatedComponent->GetComponentLocation();
	const FVector End = Start + Direction * (Lead + Length + BodyStopMargin);
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	// 기믹 바위(AknightMonsterCrystal)의 메시는 Destructible이다. WorldStatic만 보면 바위를 모두 놓친다.
	Objects.AddObjectTypesToQuery(ECC_Destructible);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	// 바위 둘레 몬스터 전용 벽(MonsterWall). 몸 앞 끝도 캡슐과 같은 거리에서 멈춘다.
	Objects.AddObjectTypesToQuery(ECC_knightMonsterWall);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightMonsterBodyFront), false, CharacterOwner);
	TArray<FHitResult> Hits;
	World->SweepMultiByObjectType(Hits, Start, End, FQuat::Identity, Objects, FCollisionShape::MakeSphere(Radius), Params);
	const ECollisionChannel PawnChannel = UpdatedComponent->GetCollisionObjectType();
	for (const FHitResult& Hit : Hits)
	{
		// 바닥·비탈(위를 보는 면)과 천장은 막는 면이 아니다. 시작부터 겹친 것은 이미 빠져나가는 중이다.
		const UPrimitiveComponent* const HitComponent = Hit.GetComponent();
		if (Hit.bStartPenetrating || FMath::Abs(Hit.ImpactNormal.Z) > 0.7f || !HitComponent)
		{
			continue;
		}
		if (HitComponent->GetCollisionObjectType() == ECC_WorldDynamic)
		{
			const AknightMonsterSpikeProjectile* const Spike = Cast<AknightMonsterSpikeProjectile>(Hit.GetActor());
			if (!Spike || !Spike->BlocksCharacter(*CharacterOwner))
			{
				continue;
			}
		}
		else if (const AknightMonsterCrystal* const Rock = Cast<AknightMonsterCrystal>(Hit.GetActor()))
		{
			// 몬스터를 막지 않는 바위(부서짐, 공중에서 뭉치는 중, 겹쳐 있어 빠져나가는 중)는 지나간다.
			if (!Rock->BlocksMonster(*CharacterOwner))
			{
				continue;
			}
		}
		else if (HitComponent->GetCollisionResponseToChannel(PawnChannel) != ECR_Block)
		{
			continue;
		}
		const float Allowed = FMath::Max(0.f, Hit.Distance - Lead - BodyStopMargin);
		if (Allowed >= Length)
		{
			return Delta;
		}
		// 닿는 데까지만 가고, 나머지는 벽면을 따라 돌린다(비스듬히 부딪히면 빗겨 간다).
		if (bPredict) return Direction * Allowed;
		const FVector Normal2D = FVector(Hit.ImpactNormal.X, Hit.ImpactNormal.Y, 0.f).GetSafeNormal();
		const FVector Slide = Normal2D.IsNearlyZero() ? FVector::ZeroVector : FVector::VectorPlaneProject(Direction * (Length - Allowed), Normal2D);
		const double Now = World->GetTimeSeconds();
		if (Now - LastBodyLimitLogTime > 1.0)
		{
			LastBodyLimitLogTime = Now;
			UE_LOG(LogknightAI, Log, TEXT("%s: body front (%.0f cm ahead) reached %s, move %.0f -> %.0f cm."), *GetNameSafe(CharacterOwner), Lead + Radius,
				*GetNameSafe(Hit.GetActor()), Length, Allowed);
		}
		return Direction * Allowed + Slide + FVector(0.f, 0.f, Delta.Z);
	}
	return Delta;
}
