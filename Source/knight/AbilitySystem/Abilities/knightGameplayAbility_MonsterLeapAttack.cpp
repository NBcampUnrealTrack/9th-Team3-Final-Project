#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterLeapAttack.h"

#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_Repeat.h"
#include "Abilities/Tasks/AbilityTask_WaitDelay.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/knightAnimNotifyState_PlayRate.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterMovementComponent.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "Monster/knightMonsterDebug.h"
#include "knight.h"

namespace knightMonsterLeap
{
	constexpr float TickInterval = 1.f / 30.f;
	/** 반복 작업의 횟수 상한. 실제로는 몽타주가 끝날 때 작업을 끝낸다. */
	constexpr int32 MaxTicks = 100000;
}

UknightGameplayAbility_MonsterLeapAttack::UknightGameplayAbility_MonsterLeapAttack(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 직접 타깃을 겨누며 움직인다. 발동할 때 따로 몸을 돌리지 않는다.
	bAutoFaceTarget = false;
	Selection.MinRange = 1900.f;
	Selection.MaxRange = 4000.f;
	Selection.MaxAngle = 30.f;
}

void UknightGameplayAbility_MonsterLeapAttack::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (!Montage || !Monster)
	{
		UE_LOG(LogknightAbility, Error, TEXT("%s needs a Montage and a monster avatar."), *GetName());
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	HitActors.Reset();
	// 반복 작업은 시작하자마자 한 번 돈다. 지난 발동이 남긴 단계(후딜)를 그 전에 지운다.
	Phase = EPhase::Windup;
	bAirborne = false;
	bSwitchingMontage = false;
	RunScale = 1.f;
	MeshScale = Monster->GetMesh() ? Monster->GetMesh()->GetComponentScale().X : 1.f;

	// 도약 거리를 LeapDistance로 고정하는 기본 배율과, 그 배율과 상관없이 높이를 맞추기 위한 원래 최고 높이.
	const float AnimLeapTravel = GetTravel(TakeoffTime, LandTime);
	NominalLeapScale = LeapDistance > 0.f && AnimLeapTravel > KINDA_SMALL_NUMBER ? LeapDistance / AnimLeapTravel : 1.f;
	LeapScale = NominalLeapScale;
	AnimLeapHeight = 0.f;
	for (int32 Step = 1; Step < 20; ++Step)
	{
		const float Time = FMath::Lerp(TakeoffTime, LandTime, Step / 20.f);
		AnimLeapHeight = FMath::Max(AnimLeapHeight, Montage->ExtractRootMotionFromTrackRange(TakeoffTime, Time, FAnimExtractContext()).GetTranslation().Z * MeshScale);
	}

	// 준비 동작은 블렌드 아웃이 시작될 때 본 몽타주로 넘어가므로 그때까지의 이동과 시간만 센다.
	const float WindupEnd = WindupMontage ? FMath::Max(0.f, WindupMontage->GetPlayLength() - WindupMontage->BlendOut.GetBlendTime()) : 0.f;
	const float WindupTravel = WindupMontage ? GetTravel(*WindupMontage, 0.f, WindupEnd) : 0.f;
	const float WindupSeconds = WindupMontage ? UknightAnimNotifyState_PlayRate::GetPlaySeconds(*WindupMontage, 0.f, WindupEnd) : 0.f;

	// 가까운 타깃이면 달리기 앞부분을 건너뛴다. 도약은 기본 거리로 두고, 남은 차이와 타깃의 움직임은 달리기(넘치면 도약) 이동 배율이 맞춘다.
	const UknightMonsterTargetingComponent* const Targeting = Monster->GetTargetingComponent();
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	const float Distance = Target ? FVector::Dist2D(Monster->GetActorLocation(), Target->GetActorLocation()) : 0.f;
	StartTime = Target ? FindStartTime(Distance - WindupTravel - BiteReach - GetTravel(LeapStartTime, BiteTime) * NominalLeapScale)
		: FMath::Min(MaxStartTime, LeapStartTime);
	UE_LOG(LogknightAI, Verbose, TEXT("%s: %s leap at %.0f cm, windup %.2fs (%.0f cm), run from %.2fs, leap %.0f cm x%.2f, height %.0f -> %.0f cm."),
		*GetNameSafe(Monster), *GetName(), Distance, WindupSeconds, WindupTravel, StartTime, LeapDistance, NominalLeapScale, AnimLeapHeight * NominalLeapScale, LeapHeight);

	// 달리기 앞부분을 건너뛰면 그만큼 예고도 짧아진다. 준비 동작은 앞에 더한다.
	StartAttackWarning(WindupSeconds + UknightAnimNotifyState_PlayRate::GetPlaySeconds(*Montage, StartTime, HitStartTime));

	UAbilityTask_Repeat* const Task = UAbilityTask_Repeat::RepeatAction(this, knightMonsterLeap::TickInterval, knightMonsterLeap::MaxTicks);
	Task->OnPerformAction.AddDynamic(this, &ThisClass::HandleTick);
	TickTask = Task;
	Task->ReadyForActivation();

	if (WindupMontage)
	{
		UAbilityTask_PlayMontageAndWait* const WindupTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, WindupMontage);
		WindupTask->OnBlendOut.AddDynamic(this, &ThisClass::HandleWindupFinished);
		WindupTask->OnCompleted.AddDynamic(this, &ThisClass::HandleWindupFinished);
		WindupTask->OnInterrupted.AddDynamic(this, &ThisClass::HandleMontageInterrupted);
		WindupTask->OnCancelled.AddDynamic(this, &ThisClass::HandleMontageInterrupted);
		WindupTask->ReadyForActivation();
	}
	else
	{
		StartRun();
	}
}

void UknightGameplayAbility_MonsterLeapAttack::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	SetAirborne(false);
	SetHeightScale(1.f);
	RushEffects.Stop();
	if (ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo()))
	{
		Character->SetAnimRootMotionTranslationScale(1.f);
	}
	HitActors.Reset();
	TickTask.Reset();
	Phase = EPhase::Recovery;
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UknightGameplayAbility_MonsterLeapAttack::StartRun()
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (!Monster)
	{
		return;
	}
	Phase = EPhase::Run;
	RushEffects.Start(*Monster);
	const UknightMonsterTargetingComponent* const Targeting = Monster->GetTargetingComponent();
	if (const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr)
	{
		UpdateMoveScales(*Target, StartTime);
	}
	Monster->SetAnimRootMotionTranslationScale(StartTime >= LeapStartTime ? LeapScale : RunScale);

	TGuardValue<bool> Switching(bSwitchingMontage, true);
	UAbilityTask_PlayMontageAndWait* const MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, Montage,
		1.f, NAME_None, true, 1.f, StartTime);
	MontageTask->OnCompleted.AddDynamic(this, &ThisClass::HandleMontageEnded);
	MontageTask->OnBlendOut.AddDynamic(this, &ThisClass::HandleMontageEnded);
	MontageTask->OnInterrupted.AddDynamic(this, &ThisClass::HandleMontageInterrupted);
	MontageTask->OnCancelled.AddDynamic(this, &ThisClass::HandleMontageInterrupted);
	MontageTask->ReadyForActivation();
}

void UknightGameplayAbility_MonsterLeapAttack::StartLand()
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (!Monster || !LandMontage)
	{
		return;
	}
	Phase = EPhase::Land;
	SetAirborne(false);
	SetHeightScale(1.f);
	RushEffects.Stop();

	// 미끄러져 멈췄을 때 타깃을 PassDistance만큼 지나쳐 있도록 급제동의 이동을 늘이거나 줄인다.
	float LandScale = 1.f;
	const UknightMonsterTargetingComponent* const Targeting = Monster->GetTargetingComponent();
	const float LandTravel = GetTravel(*LandMontage, 0.f, LandMontage->GetPlayLength());
	if (const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr; Target && LandTravel > KINDA_SMALL_NUMBER)
	{
		const float Ahead = FVector::DotProduct(Target->GetActorLocation() - Monster->GetActorLocation(), Monster->GetActorForwardVector().GetSafeNormal2D());
		LandScale = FMath::Clamp((Ahead + PassDistance) / LandTravel, MinLandScale, MaxLandScale);
		UE_LOG(LogknightAI, Verbose, TEXT("%s: %s landed %.0f cm before the target, skid x%.2f (%.0f cm)."),
			*GetNameSafe(Monster), *GetName(), Ahead, LandScale, LandTravel * LandScale);
	}
	Monster->SetAnimRootMotionTranslationScale(LandScale);

	TGuardValue<bool> Switching(bSwitchingMontage, true);
	UAbilityTask_PlayMontageAndWait* const LandTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, LandMontage);
	LandTask->OnCompleted.AddDynamic(this, &ThisClass::HandleMontageEnded);
	LandTask->OnBlendOut.AddDynamic(this, &ThisClass::HandleMontageEnded);
	LandTask->OnInterrupted.AddDynamic(this, &ThisClass::HandleMontageInterrupted);
	LandTask->OnCancelled.AddDynamic(this, &ThisClass::HandleMontageInterrupted);
	LandTask->ReadyForActivation();
}

void UknightGameplayAbility_MonsterLeapAttack::StartRecovery()
{
	Phase = EPhase::Recovery;
	SetAirborne(false);
	SetHeightScale(1.f);
	RushEffects.Stop();
	// 후딜 동안 다른 루트 모션이 끼어들어도 이동 배율이 남지 않게 바로 되돌린다.
	if (ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo()))
	{
		Character->SetAnimRootMotionTranslationScale(1.f);
	}
	UAbilityTask_WaitDelay* const RecoveryTask = UAbilityTask_WaitDelay::WaitDelay(this, RecoveryTime);
	RecoveryTask->OnFinish.AddDynamic(this, &ThisClass::HandleRecoveryFinished);
	RecoveryTask->ReadyForActivation();
}

float UknightGameplayAbility_MonsterLeapAttack::GetTravel(const UAnimMontage& InMontage, float From, float To) const
{
	return From >= To ? 0.f : InMontage.ExtractRootMotionFromTrackRange(From, To, FAnimExtractContext()).GetTranslation().Size2D() * MeshScale;
}

float UknightGameplayAbility_MonsterLeapAttack::FindStartTime(float RunDistance) const
{
	// 시작 시각이 늦을수록 LeapStartTime까지 달리는 거리가 짧다. 이분 탐색으로 그 거리가 RunDistance가 되는 시각을 찾는다.
	float Low = 0.f;
	float High = FMath::Min(MaxStartTime, LeapStartTime);
	if (GetTravel(Low, LeapStartTime) <= RunDistance)
	{
		return Low;
	}
	if (GetTravel(High, LeapStartTime) >= RunDistance)
	{
		return High;
	}
	for (int32 Step = 0; Step < 12; ++Step)
	{
		const float Mid = 0.5f * (Low + High);
		(GetTravel(Mid, LeapStartTime) > RunDistance ? Low : High) = Mid;
	}
	return High;
}

void UknightGameplayAbility_MonsterLeapAttack::UpdateMoveScales(const AActor& Target, float Position)
{
	const AActor* const Avatar = GetAvatarActorFromActorInfo();
	if (!Avatar)
	{
		return;
	}
	// 도약은 기본 거리로 두고 남은 달리기가 차이를 맞춘다. 달리기 배율 범위를 넘는 만큼만 도약 거리를 늘이거나 줄인다.
	const float Remaining = FVector::Dist2D(Avatar->GetActorLocation(), Target.GetActorLocation()) - BiteReach;
	const float Run = GetTravel(Position, LeapStartTime);
	const float Leap = GetTravel(FMath::Max(Position, LeapStartTime), BiteTime);
	if (Run > KINDA_SMALL_NUMBER)
	{
		RunScale = FMath::Clamp((Remaining - Leap * NominalLeapScale) / Run, MinRunScale, MaxRunScale);
	}
	if (Leap > KINDA_SMALL_NUMBER)
	{
		LeapScale = FMath::Clamp((Remaining - Run * RunScale) / Leap, NominalLeapScale * MinLeapFit, NominalLeapScale * MaxLeapFit);
	}
}

void UknightGameplayAbility_MonsterLeapAttack::HandleTick(int32 ActionNumber)
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UAnimInstance* const AnimInstance = GetCurrentActorInfo() ? GetCurrentActorInfo()->GetAnimInstance() : nullptr;
	if (!Monster || !AnimInstance || Phase == EPhase::Recovery)
	{
		if (TickTask.IsValid())
		{
			TickTask->EndTask();
		}
		return;
	}
	if (Phase == EPhase::Land)
	{
		return;
	}

	const float DeltaTime = GetMonsterTimeStep(knightMonsterLeap::TickInterval);
	const UknightMonsterTargetingComponent* const Targeting = Monster->GetTargetingComponent();
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	const float Position = Phase == EPhase::Run ? AnimInstance->Montage_GetPosition(Montage) : 0.f;

	// 준비 동작 동안, 그리고 도약 방향이 고정될 때까지 몸을 타깃 쪽으로 튼다.
	const float SteerRate = Phase == EPhase::Windup ? WindupSteerRate : (Position <= TrackTargetUntil ? RunSteerRate : 0.f);
	if (Target && SteerRate > 0.f)
	{
		const FRotator Current = Monster->GetActorRotation();
		const float DesiredYaw = (Target->GetActorLocation() - Monster->GetActorLocation()).Rotation().Yaw;
		const float Step = FMath::Clamp(FMath::FindDeltaAngleDegrees(Current.Yaw, DesiredYaw), -SteerRate * DeltaTime, SteerRate * DeltaTime);
		Monster->SetActorRotation(FRotator(Current.Pitch, Current.Yaw + Step, Current.Roll));
	}
	if (Phase == EPhase::Windup)
	{
		return;
	}

	if (Target && Position <= TrackTargetUntil)
	{
		UpdateMoveScales(*Target, Position);
	}
	Monster->SetAnimRootMotionTranslationScale(Position >= LeapStartTime ? LeapScale : RunScale);
	SetAirborne(Position >= TakeoffTime && Position < LandTime);
	if (bAirborne)
	{
		// 이동 배율은 높이까지 줄이므로 높이에는 그 역수를 곱해 LeapHeight에 맞춘다.
		SetHeightScale(LeapHeight > 0.f && AnimLeapHeight * LeapScale > KINDA_SMALL_NUMBER ? LeapHeight / (AnimLeapHeight * LeapScale) : 1.f);
	}
	if (Position >= LandTime)
	{
		RushEffects.Stop();
		if (LandMontage)
		{
			StartLand();
			return;
		}
	}
	RushEffects.Tick(*Monster, DeltaTime, !bAirborne);
	if (Position >= HitStartTime && Position <= HitEndTime)
	{
		ApplyHits();
	}

#if ENABLE_DRAW_DEBUG
	if (knightMonsterDebug::ShouldDrawAttacks() && Position <= BiteTime)
	{
		const float Ahead = GetTravel(Position, LeapStartTime) * RunScale + GetTravel(FMath::Max(Position, LeapStartTime), BiteTime) * LeapScale + BiteReach;
		const FVector BitePoint = Monster->GetActorLocation() + Monster->GetActorForwardVector().GetSafeNormal2D() * Ahead;
		DrawDebugSphere(GetWorld(), BitePoint, 50.f, 8, FColor::Yellow, false, knightMonsterLeap::TickInterval, 0, 3.f);
	}
#endif
}

void UknightGameplayAbility_MonsterLeapAttack::SetAirborne(bool bInAirborne)
{
	if (bAirborne == bInAirborne)
	{
		return;
	}
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UCharacterMovementComponent* const Movement = Monster ? Monster->GetCharacterMovement() : nullptr;
	if (!Movement)
	{
		return;
	}
	bAirborne = bInAirborne;
	// 걷기 모드는 루트 모션의 Z를 버린다. 공중 구간만 비행 모드로 높이를 따르고, 끝나면 떨어뜨려 바닥에 붙인다.
	Movement->SetMovementMode(bAirborne ? MOVE_Flying : MOVE_Falling);
	UE_LOG(LogknightAI, Verbose, TEXT("%s: %s %s."), *GetNameSafe(Monster), *GetName(), bAirborne ? TEXT("took off") : TEXT("landed"));
}

void UknightGameplayAbility_MonsterLeapAttack::SetHeightScale(float Scale) const
{
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (UknightMonsterMovementComponent* const Movement = Monster ? Cast<UknightMonsterMovementComponent>(Monster->GetCharacterMovement()) : nullptr)
	{
		Movement->SetRootMotionHeightScale(Scale);
	}
}

void UknightGameplayAbility_MonsterLeapAttack::ApplyHits()
{
	AActor* const Avatar = GetAvatarActorFromActorInfo();
	UWorld* const World = GetWorld();
	if (!Avatar || !World)
	{
		return;
	}

	const USkeletalMeshComponent* const Mesh = GetCurrentActorInfo() ? GetCurrentActorInfo()->SkeletalMeshComponent.Get() : nullptr;
	const FVector Anchor = Mesh && !HitSocket.IsNone() && Mesh->DoesSocketExist(HitSocket) ? Mesh->GetSocketLocation(HitSocket) : Avatar->GetActorLocation();
	const FVector Center = Anchor + Avatar->GetActorQuat().RotateVector(HitOffset);
	const int32 NewHits = UknightCombatLibrary::ApplyAreaMeleeHits(Avatar, Center, FCollisionShape::MakeSphere(HitRadius), HitParams, HitActors,
		[this](const AActor& Target) { return !IsBlockedByRock(Target); },
		[this](AActor& Target, EknightHitOutcome Outcome) { HandleGuardPush(Target, Outcome); });
	CheckNearMiss(Center, HitRadius, HitActors);

#if ENABLE_DRAW_DEBUG
	if (knightMonsterDebug::ShouldDrawAttacks())
	{
		DrawDebugSphere(World, Center, HitRadius, 16, NewHits == 0 ? FColor::Red : FColor::Magenta, false, knightMonsterLeap::TickInterval, 0, 3.f);
	}
#endif
}

void UknightGameplayAbility_MonsterLeapAttack::HandleWindupFinished()
{
	if (Phase == EPhase::Windup)
	{
		StartRun();
	}
}

void UknightGameplayAbility_MonsterLeapAttack::HandleMontageEnded()
{
	// 본 몽타주는 착지 몽타주가 있으면 끊기므로(끝까지 가지 않음) 여기 오는 건 마지막 몽타주다.
	if (Phase == EPhase::Run || Phase == EPhase::Land)
	{
		StartRecovery();
	}
}

void UknightGameplayAbility_MonsterLeapAttack::HandleMontageInterrupted()
{
	if (Phase == EPhase::Recovery || bSwitchingMontage)
	{
		return;
	}
	// 다음 몽타주로 넘어가며 끊긴 앞 몽타주의 알림이면 무시한다. 지금 단계의 몽타주가 끊겼을 때만(경직·패링 등) 끝낸다.
	const UAnimMontage* const Current = Phase == EPhase::Windup ? WindupMontage.Get() : Phase == EPhase::Run ? Montage.Get() : LandMontage.Get();
	const UAnimInstance* const AnimInstance = GetCurrentActorInfo() ? GetCurrentActorInfo()->GetAnimInstance() : nullptr;
	if (AnimInstance && Current && AnimInstance->Montage_IsPlaying(Current))
	{
		return;
	}
	EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, true);
}

void UknightGameplayAbility_MonsterLeapAttack::HandleRecoveryFinished()
{
	EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, false);
}
