#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterLeapSlam.h"

#include "Abilities/Tasks/AbilityTask_ApplyRootMotionConstantForce.h"
#include "Abilities/Tasks/AbilityTask_Repeat.h"
#include "Abilities/Tasks/AbilityTask_WaitDelay.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/knightAnimNotifyState_PlayRate.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/RootMotionSource.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "Tutorial/KnightTutorialGameMode.h"
#include "Tutorial/knightTutorialMonsterComponent.h"
#include "knight.h"

namespace knightLeapSlam
{
	constexpr float StepInterval = 1.f / 60.f;
}

void UknightGameplayAbility_MonsterLeapSlam::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Phase = EPhase::Crouch;
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	if (!IsActive())
	{
		return;
	}
	UAbilityTask_WaitDelay* const Crouch = UAbilityTask_WaitDelay::WaitDelay(this, CrouchSeconds);
	Crouch->OnFinish.AddDynamic(this, &ThisClass::FinishCrouch);
	Crouch->ReadyForActivation();
}

float UknightGameplayAbility_MonsterLeapSlam::GetWarningTimeToHit() const
{
	float LandToHit = 0.f;
	const int32 LandIndex = Montage ? Montage->GetSectionIndex(LandSection) : INDEX_NONE;
	if (LandIndex != INDEX_NONE)
	{
		float LandStart = 0.f;
		float LandEnd = 0.f;
		Montage->GetSectionStartAndEndTime(LandIndex, LandStart, LandEnd);
		const float FirstHit = FindFirstHitTime(*Montage, LandStart);
		if (FirstHit >= 0.f)
		{
			LandToHit = UknightAnimNotifyState_PlayRate::GetPlaySeconds(*Montage, LandStart, FirstHit, PlayRate);
		}
	}
	return CrouchSeconds + (DashSection.IsNone() ? 0.f : DashTime) + RiseTime + HangTime + DiveTime + LandToHit;
}

void UknightGameplayAbility_MonsterLeapSlam::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (Phase == EPhase::Rise || Phase == EPhase::Hang || Phase == EPhase::Dive)
	{
		// 공중에서 끊기면(사망 등) 그 자리에서 떨어지게 걷기 모드로 돌린다.
		if (const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo()))
		{
			Character->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
		}
		Phase = EPhase::Landed;
	}
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UknightGameplayAbility_MonsterLeapSlam::FinishCrouch()
{
	if (DashSection.IsNone())
	{
		StartRise();
		return;
	}
	StartDash();
}

void UknightGameplayAbility_MonsterLeapSlam::StartDash()
{
	ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Character);
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	if (!Character)
	{
		return;
	}
	FVector ToTarget = Target ? Target->GetActorLocation() - Character->GetActorLocation() : Character->GetActorForwardVector() * 600.f;
	ToTarget.Z = 0.f;
	const FVector Direction = ToTarget.GetSafeNormal();
	const float Travel = FMath::Max(static_cast<float>(ToTarget.Size()) - LandShortOfTarget, 0.f);
	const float Distance = FMath::Min(Travel * DashShare, MaxDashDistance);
	if (!Direction.IsNearlyZero())
	{
		Character->SetActorRotation(Direction.Rotation());
	}
	Phase = EPhase::Dash;
	JumpToSection(DashSection);
	UE_LOG(LogknightAI, Log, TEXT("%s: %s dash %.0f cm of %.0f before the leap."), *Character->GetName(), *GetName(), Distance, Travel);
	if (Distance < 1.f)
	{
		// 이미 가까우면 달리기 몸짓만 하고 뛰어오른다(도약 타이밍은 그대로).
		UAbilityTask_WaitDelay* const Wait = UAbilityTask_WaitDelay::WaitDelay(this, DashTime);
		Wait->OnFinish.AddDynamic(this, &ThisClass::StartRise);
		Wait->ReadyForActivation();
		return;
	}
	// 애니 루트 모션은 이 어빌리티가 끈다(bIgnoreAnimRootMotion). 돌진 거리는 타깃 거리에 맞춘 힘으로 간다.
	UAbilityTask_ApplyRootMotionConstantForce* const Dash = UAbilityTask_ApplyRootMotionConstantForce::ApplyRootMotionConstantForce(
		this, TEXT("LeapDash"), Direction, Distance / DashTime, DashTime, false, nullptr,
		ERootMotionFinishVelocityMode::ClampVelocity, FVector::ZeroVector, 0.f, false);
	Dash->OnFinish.AddDynamic(this, &ThisClass::StartRise);
	Dash->ReadyForActivation();
}

void UknightGameplayAbility_MonsterLeapSlam::StartRise()
{
	if (Phase != EPhase::Crouch && Phase != EPhase::Dash)
	{
		return;
	}
	ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Character);
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	if (!Character)
	{
		return;
	}
	const FVector Forward = Target ? (Target->GetActorLocation() - Character->GetActorLocation()).GetSafeNormal2D() : Character->GetActorForwardVector();
	StartLocation = Character->GetActorLocation();
	// 꼭대기가 타깃을 지나치지 않게 남은 거리의 40%까지만 나간다(나머지는 내리꽂기).
	const float Room = Target ? FMath::Max(static_cast<float>(FVector::Dist2D(Target->GetActorLocation(), StartLocation)) - LandShortOfTarget, 0.f) : ApexForward;
	const float ApexAdvance = FMath::Min(ApexForward, Room * .4f);
	ApexLocation = StartLocation + Forward * ApexAdvance + FVector(0.f, 0.f, ApexHeight);
	UCharacterMovementComponent* const Movement = Character->GetCharacterMovement();
	Movement->StopMovementImmediately();
	Movement->SetMovementMode(MOVE_Flying);
	Phase = EPhase::Rise;
	PhaseTime = 0.f;
	LastStepTime = GetWorld()->GetTimeSeconds();
	JumpToSection(RiseSection);
	UE_LOG(LogknightAI, Log, TEXT("%s: %s rise to %.0f cm."), *Character->GetName(), *GetName(), ApexHeight);

	UAbilityTask_Repeat* const Mover = UAbilityTask_Repeat::RepeatAction(this, knightLeapSlam::StepInterval, 100000);
	Mover->OnPerformAction.AddDynamic(this, &ThisClass::Step);
	Mover->ReadyForActivation();
}

void UknightGameplayAbility_MonsterLeapSlam::Step(int32 ActionNumber)
{
	ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	if (!Character || Phase == EPhase::Landed || Phase == EPhase::Crouch)
	{
		return;
	}
	// 몬스터 시간으로 진행한다(Freeze·히트스톱 동안 멈춘다).
	const double Now = GetWorld()->GetTimeSeconds();
	PhaseTime += static_cast<float>(Now - LastStepTime) * FMath::Max(Character->CustomTimeDilation, 0.f);
	LastStepTime = Now;

	if (Phase == EPhase::Rise)
	{
		const float Alpha = FMath::Clamp(PhaseTime / RiseTime, 0.f, 1.f);
		const float Eased = FMath::Sin(Alpha * UE_HALF_PI);  // 처음 빠르게 솟았다가 꼭대기에서 느려진다
		Character->SetActorLocation(FMath::Lerp(StartLocation, ApexLocation, Eased));
		if (Alpha >= 1.f)
		{
			Phase = EPhase::Hang;
			PhaseTime = 0.f;
			JumpToSection(AirSection);
			// 꼭대기에 닿는 순간의 타깃 위치로 내리꽂는다.
			const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Character);
			const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
			const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
			FVector Goal = Target ? Target->GetActorLocation() : StartLocation + Character->GetActorForwardVector() * 600.f;
			FVector Flat = Goal - ApexLocation;
			Flat.Z = 0.f;
			const float FlatDistance = static_cast<float>(Flat.Size());
			const float Travel = FMath::Clamp(FlatDistance - LandShortOfTarget, 0.f, MaxDiveDistance);
			Goal = ApexLocation + Flat.GetSafeNormal() * Travel;
			LandLocation = FindFloor(Goal);
			if (!Flat.IsNearlyZero())
			{
				Character->SetActorRotation(Flat.Rotation());
			}
			// The dive destination is now fixed. A tutorial guard forecast can use the real landing volume.
			if (auto* Trainer = Character->FindComponentByClass<UknightTutorialMonsterComponent>())
				Trainer->NotifyPausePoint(UknightTutorialMonsterComponent::GuardWindup);
			UE_LOG(LogknightAI, Log, TEXT("%s: %s apex, dive %.0f cm to %s."), *Character->GetName(), *GetName(), Travel, *LandLocation.ToCompactString());
		}
	}
	else if (Phase == EPhase::Hang)
	{
		if (PhaseTime >= HangTime)
		{
			Phase = EPhase::Dive;
			PhaseTime = 0.f;
			if (auto* Trainer = Character->FindComponentByClass<UknightTutorialMonsterComponent>())
				Trainer->NotifyPausePoint(UknightTutorialMonsterComponent::DiveApproach);
		}
	}
	else if (Phase == EPhase::Dive)
	{
		// Retain the last descent frames and the landing damage section even if a long frame
		// arrives while the tutorial is fading into its world pause.
		const auto* Tutorial = GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>();
		if (Tutorial && Tutorial->GetCombatHint() == EKnightCombatHint::Roll)
			PhaseTime = FMath::Min(PhaseTime, DiveTime * .94f);
		const float Alpha = FMath::Clamp(PhaseTime / DiveTime, 0.f, 1.f);
		Character->SetActorLocation(FMath::Lerp(ApexLocation, LandLocation, Alpha * Alpha));  // 갈수록 빨라진다
		if (Alpha >= 1.f)
		{
			Land();
		}
	}
}

void UknightGameplayAbility_MonsterLeapSlam::Land()
{
	Phase = EPhase::Landed;
	if (ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo()))
	{
		Character->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
		UE_LOG(LogknightAI, Log, TEXT("%s: %s landed at %s."), *Character->GetName(), *GetName(), *Character->GetActorLocation().ToCompactString());
	}
	JumpToSection(LandSection);
}

FVector UknightGameplayAbility_MonsterLeapSlam::FindFloor(const FVector& Around) const
{
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	const float HalfHeight = Character ? Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 0.f;
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightLeapSlamFloor), false, Character);
	FVector Top(Around.X, Around.Y, ApexLocation.Z);
	if (GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>() && Character)
	{
		// The tunnel has walkable overhead pipes. Probe from the combat floor, below those pipes.
		const auto* Monster = Cast<AknightMonsterCharacterBase>(Character);
		const auto* Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
		const auto* Target = Targeting ? Cast<ACharacter>(Targeting->GetCurrentTarget()) : nullptr;
		const auto* Movement = Target ? Target->GetCharacterMovement() : nullptr;
		const double FloorZ = Movement && Movement->IsMovingOnGround() && Movement->CurrentFloor.IsWalkableFloor()
			? Movement->CurrentFloor.HitResult.ImpactPoint.Z : StartLocation.Z - HalfHeight;
		Top.Z = FloorZ + Character->GetCharacterMovement()->MaxStepHeight + 5.f;
	}
	if (GetWorld()->LineTraceSingleByObjectType(Hit, Top, Top - FVector(0.f, 0.f, ApexHeight + 3000.f), FCollisionObjectQueryParams(ECC_WorldStatic), Params))
	{
		return Hit.ImpactPoint + FVector(0.f, 0.f, HalfHeight + 2.f);
	}
	return FVector(Around.X, Around.Y, StartLocation.Z);
}

void UknightGameplayAbility_MonsterLeapSlam::JumpToSection(FName Section) const
{
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	UAnimInstance* const AnimInstance = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
	if (AnimInstance && Montage && AnimInstance->Montage_IsPlaying(Montage))
	{
		AnimInstance->Montage_JumpToSection(Section, Montage);
	}
}
