#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterMeleeAttack.h"

#include "Abilities/Tasks/AbilityTask_ApplyRootMotionConstantForce.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_Repeat.h"
#include "Abilities/Tasks/AbilityTask_WaitDelay.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Animation/knightAnimNotify_MeleeArea.h"
#include "Animation/knightAnimNotifyState_MeleeTrace.h"
#include "Animation/knightAnimNotifyState_PlayRate.h"
#include "Combat/knightCombatLibrary.h"
#include "Combat/knightMeleeTraceComponent.h"
#include "Combat/knightParryTellSubsystem.h"
#include "GameFramework/Character.h"
#include "GameFramework/RootMotionSource.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "System/knightGameplayTags.h"
#include "knight.h"

void UknightGameplayAbility_MonsterMeleeAttack::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	if (!Montage)
	{
		UE_LOG(LogknightAbility, Error, TEXT("%s has no Montage."), *GetName());
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	// 몽타주보다 먼저 듣기 시작해야 첫 프레임부터 열린 판정 구간의 타격도 받는다.
	UAbilityTask_WaitGameplayEvent* const HitTask = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(this, knightGameplayTags::Event_Melee_Hit, nullptr, false, true);
	HitTask->EventReceived.AddDynamic(this, &ThisClass::HandleMeleeHit);
	HitTask->ReadyForActivation();

	UAbilityTask_PlayMontageAndWait* const MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, Montage, PlayRate);
	MontageTask->OnCompleted.AddDynamic(this, &ThisClass::HandleMontageFinished);
	MontageTask->OnBlendOut.AddDynamic(this, &ThisClass::HandleMontageFinished);
	MontageTask->OnInterrupted.AddDynamic(this, &ThisClass::HandleMontageFinished);
	MontageTask->OnCancelled.AddDynamic(this, &ThisClass::HandleMontageFinished);
	MontageTask->ReadyForActivation();

	if (LungeMaxDistance > 0.f && LungeEndTime > LungeStartTime)
	{
		if (LungeStartTime <= 0.f)
		{
			StartLunge();
		}
		else
		{
			UAbilityTask_WaitDelay* const LungeDelay = UAbilityTask_WaitDelay::WaitDelay(this, LungeStartTime);
			LungeDelay->OnFinish.AddDynamic(this, &ThisClass::StartLunge);
			LungeDelay->ReadyForActivation();
		}
	}

	if (RecoilDistance > 0.f && RecoilEndTime > RecoilStartTime)
	{
		if (RecoilStartTime <= 0.f)
		{
			StartRecoil();
		}
		else
		{
			UAbilityTask_WaitDelay* const RecoilDelay = UAbilityTask_WaitDelay::WaitDelay(this, RecoilStartTime);
			RecoilDelay->OnFinish.AddDynamic(this, &ThisClass::StartRecoil);
			RecoilDelay->ReadyForActivation();
		}
	}

	AimYaw = 0.f;
	AimPitch = 0.f;
	LockedHeadAimPoint.Reset();
	bHeadAiming = false;
	if (bAimHeadAtTarget && HeadAimEndTime > HeadAimStartTime)
	{
		// 몽타주 위치를 보며 구간 안에서만 고친다. 30 Hz면 목이 따라가는 데 충분하다.
		UAbilityTask_Repeat* const AimTask = UAbilityTask_Repeat::RepeatAction(this, 1.f / 30.f, 1000);
		AimTask->OnPerformAction.AddDynamic(this, &ThisClass::UpdateHeadAim);
		AimTask->ReadyForActivation();
	}

	const float TimeToHit = GetWarningTimeToHit();
	if (TimeToHit > 0.f)
	{
		StartAttackWarning(TimeToHit);
	}
}

float UknightGameplayAbility_MonsterMeleeAttack::FindFirstHitTime(const UAnimMontage& InMontage, float FromTime)
{
	// 첫 판정(Knight Melee Trace 구간 또는 Knight Melee Area 한 번)이 나오는 위치. 범위 판정만 있는 내려찍기도 잡힌다.
	float FirstHit = -1.f;
	for (const FAnimNotifyEvent& Event : InMontage.Notifies)
	{
		const bool bHit = Cast<UknightAnimNotifyState_MeleeTrace>(Event.NotifyStateClass) || Cast<UknightAnimNotify_MeleeArea>(Event.Notify);
		const float Time = Event.GetTriggerTime();
		if (bHit && Time >= FromTime && (FirstHit < 0.f || Time < FirstHit))
		{
			FirstHit = Time;
		}
	}
	return FirstHit;
}

float UknightGameplayAbility_MonsterMeleeAttack::GetWarningTimeToHit() const
{
	const float FirstHit = Montage ? FindFirstHitTime(*Montage, 0.f) : -1.f;
	return FirstHit > 0.f ? UknightAnimNotifyState_PlayRate::GetPlaySeconds(*Montage, 0.f, FirstHit, PlayRate) : 0.f;
}

void UknightGameplayAbility_MonsterMeleeAttack::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	StopHeadAim();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UknightGameplayAbility_MonsterMeleeAttack::UpdateHeadAim(int32 ActionNumber)
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const USkeletalMeshComponent* const Mesh = Monster ? Monster->GetMesh() : nullptr;
	const UAnimInstance* const AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	if (!AnimInstance || !AnimInstance->Montage_IsPlaying(Montage))
	{
		return;
	}
	const float Position = AnimInstance->Montage_GetPosition(Montage);
	if ((!Target && !LockedHeadAimPoint.IsSet()) || Position < HeadAimStartTime || Position > HeadAimEndTime
		|| !Mesh->DoesSocketExist(HeadAimBone) || !Mesh->DoesSocketExist(HeadAimPivotBone))
	{
		StopHeadAim();
		return;
	}
	// 지금 포즈(지난 프레임에 얹은 보정 포함)에서 입과 타깃을 목 뿌리에서 본 방향 차이만큼 더 돌린다.
	// 노드가 정해진 속도로 따라오므로 한 번에 다 고치지 않고 차이의 일부씩 쌓는다.
	const FVector Pivot = Mesh->GetSocketLocation(HeadAimPivotBone);
	const FQuat ActorQuat = Monster->GetActorQuat();
	const FRotator ToBite = ActorQuat.UnrotateVector(Mesh->GetSocketLocation(HeadAimBone) - Pivot).Rotation();
	const FVector AimPoint = LockedHeadAimPoint.IsSet() ? LockedHeadAimPoint.GetValue() : Target->GetActorLocation() + FVector::UpVector * HeadAimTargetHeight;
	if (!LockedHeadAimPoint.IsSet() && HeadAimLockTime >= 0.f && Position >= HeadAimLockTime)
	{
		LockedHeadAimPoint = AimPoint;
	}
	const FRotator ToTarget = ActorQuat.UnrotateVector(AimPoint - Pivot).Rotation();
	constexpr float Gain = 8.f / 30.f;
	AimYaw = FMath::Clamp(AimYaw + FMath::FindDeltaAngleDegrees(ToBite.Yaw, ToTarget.Yaw) * Gain, -HeadAimMaxYaw, HeadAimMaxYaw);
	AimPitch = FMath::Clamp(AimPitch + FMath::FindDeltaAngleDegrees(ToBite.Pitch, ToTarget.Pitch) * Gain, -HeadAimMaxPitch, HeadAimMaxPitch);
	if (HeadAimGroundClearance > 0.f)
	{
		// 입 끝이 바닥에 너무 가까우면 타깃보다 바닥을 먼저 피한다. 모자란 높이만큼 목을 든다(쌓이며 몇 프레임에 걸쳐 올라온다).
		const FVector Tip = Mesh->GetSocketTransform(HeadAimBone).TransformPosition(HeadAimTipOffset);
		FHitResult Ground;
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(knightMonsterHeadAimGround), false, Monster);
		if (GetWorld()->LineTraceSingleByObjectType(Ground, Tip + FVector(0.f, 0.f, 1000.f), Tip - FVector(0.f, 0.f, 2000.f),
			FCollisionObjectQueryParams(ECC_WorldStatic), Params))
		{
			const float Missing = HeadAimGroundClearance - static_cast<float>(Tip.Z - Ground.ImpactPoint.Z);
			const float Reach = FMath::Max(static_cast<float>(FVector::Dist(Tip, Pivot)), 1.f);
			if (Missing > 0.f)
			{
				AimPitch = FMath::Min(AimPitch + FMath::RadiansToDegrees(FMath::Asin(FMath::Min(Missing / Reach, 1.f))), HeadAimMaxPitch);
			}
		}
	}
	Monster->SetHeadAimYaw(AimYaw, AimPitch);
	UE_LOG(LogknightAI, VeryVerbose, TEXT("%s: %s head aim at %.2fs: bite yaw %.1f pitch %.1f, target yaw %.1f pitch %.1f -> aim yaw %.1f pitch %.1f."),
		*GetNameSafe(Monster), *GetName(), Position, ToBite.Yaw, ToBite.Pitch, ToTarget.Yaw, ToTarget.Pitch, AimYaw, AimPitch);
	bHeadAiming = true;
}

void UknightGameplayAbility_MonsterMeleeAttack::StopHeadAim()
{
	if (!bHeadAiming)
	{
		return;
	}
	bHeadAiming = false;
	if (AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo()))
	{
		Monster->ClearHeadAimYaw();
	}
}

void UknightGameplayAbility_MonsterMeleeAttack::HandleMontageFinished()
{
	EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, false);
}

void UknightGameplayAbility_MonsterMeleeAttack::HandleMeleeHit(FGameplayEventData Payload)
{
	const FHitResult* const Hit = Payload.TargetData.Num() > 0 && Payload.TargetData.Get(0) ? Payload.TargetData.Get(0)->GetHitResult() : nullptr;
	// 바위 뒤의 대상은 바위가 막는다(이동이 바위에 막히는 것과 같다).
	if (Hit && Hit->GetActor() && IsBlockedByRock(*Hit->GetActor()))
	{
		return;
	}
	if (Hit)
	{
		// 착지 충격파(Knight Melee Area의 bUnparryable)는 같은 피해 설정에서 패링만 막는다.
		FknightMeleeHitParams Params = HitParams;
		const AActor* const Avatar = GetAvatarActorFromActorInfo();
		const UknightMeleeTraceComponent* const Trace = Avatar ? Avatar->FindComponentByClass<UknightMeleeTraceComponent>() : nullptr;
		if (Trace && Trace->IsDispatchingUnparryableArea())
		{
			Params.bCanBeParried = false;
		}
		PrepareChainParry(Params, Trace);
		const EknightHitOutcome Outcome = UknightCombatLibrary::ApplyMeleeHit(GetAvatarActorFromActorInfo(), *Hit, Params);
		NoteChainParryOutcome(Outcome, Params);
		UE_LOG(LogknightAI, Verbose, TEXT("%s: %s melee hit %s (outcome %d)."), *GetNameSafe(GetAvatarActorFromActorInfo()), *GetName(),
			*GetNameSafe(Hit->GetActor()), static_cast<int32>(Outcome));
		if (AActor* const Target = Hit->GetActor())
		{
			HandleGuardPush(*Target, Outcome);
		}
	}
}

void UknightGameplayAbility_MonsterMeleeAttack::StartLunge()
{
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	if (!Target)
	{
		return;
	}
	const FVector ToTarget = Target->GetActorLocation() - Monster->GetActorLocation();
	FVector Direction = ToTarget.GetSafeNormal2D();
	float TargetDistance = static_cast<float>(ToTarget.Size2D());
	if (bLungeAlongFacing)
	{
		// 노린 자리를 들이받는다: 방향은 몸이 보는 쪽, 거리는 타깃을 그 방향으로 본 만큼. 몸을 다시 돌리지 않는다.
		StopStartTurn();
		Direction = Monster->GetActorForwardVector().GetSafeNormal2D();
		TargetDistance = static_cast<float>(FVector::DotProduct(ToTarget, Direction));
	}
	const float Distance = FMath::Clamp(TargetDistance - LungeReach, 0.f, LungeMaxDistance);
	if (Distance < 1.f)
	{
		return;
	}
	const float Duration = LungeEndTime - LungeStartTime;
	UAbilityTask_ApplyRootMotionConstantForce* const LungeTask = UAbilityTask_ApplyRootMotionConstantForce::ApplyRootMotionConstantForce(
		this, TEXT("MeleeLunge"), Direction, Distance / Duration, Duration, false, nullptr,
		ERootMotionFinishVelocityMode::ClampVelocity, FVector::ZeroVector, 0.f, false);
	// 애니 루트 모션이 있으면 엔진이 이 힘을 무시한다. 힘이 걸린 동안만 끈다.
	PushIgnoreAnimRootMotion();
	LungeTask->OnFinish.AddDynamic(this, &ThisClass::PopIgnoreAnimRootMotion);
	LungeTask->ReadyForActivation();
	UE_LOG(LogknightAI, Verbose, TEXT("%s: %s lunges %.0f cm over %.2f s."), *GetNameSafe(Monster), *GetName(), Distance, Duration);
}

void UknightGameplayAbility_MonsterMeleeAttack::StartRecoil()
{
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (!Monster)
	{
		return;
	}
	const UknightMonsterTargetingComponent* const Targeting = Monster->GetTargetingComponent();
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	// 타깃이 없으면 바라보는 방향의 반대로 물러난다.
	FVector Away = Target ? (Monster->GetActorLocation() - Target->GetActorLocation()).GetSafeNormal2D() : -Monster->GetActorForwardVector().GetSafeNormal2D();
	if (Away.IsNearlyZero())
	{
		Away = -Monster->GetActorForwardVector().GetSafeNormal2D();
	}
	const float Duration = RecoilEndTime - RecoilStartTime;
	UAbilityTask_ApplyRootMotionConstantForce* const RecoilTask = UAbilityTask_ApplyRootMotionConstantForce::ApplyRootMotionConstantForce(
		this, TEXT("MeleeRecoil"), Away, RecoilDistance / Duration, Duration, false, nullptr,
		ERootMotionFinishVelocityMode::ClampVelocity, FVector::ZeroVector, 0.f, false);
	PushIgnoreAnimRootMotion();
	RecoilTask->OnFinish.AddDynamic(this, &ThisClass::PopIgnoreAnimRootMotion);
	RecoilTask->ReadyForActivation();
	UE_LOG(LogknightAI, Verbose, TEXT("%s: %s recoils %.0f cm over %.2f s."), *GetNameSafe(Monster), *GetName(), RecoilDistance, Duration);
}

bool UknightGameplayAbility_MonsterMeleeAttack::GetParryTell(FknightParryTellTarget& Out) const
{
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	return Character && Montage && GetTraceParryTell(*Character, *Montage, PlayRate, Out);
}

bool UknightGameplayAbility_MonsterMeleeAttack::GetTraceParryTell(const ACharacter& InCharacter, const UAnimMontage& InMontage, float InPlayRate,
	FknightParryTellTarget& Out)
{
	const ACharacter* const Character = &InCharacter;
	const float PlayRate = InPlayRate;
	USkeletalMeshComponent* const Mesh = Character->GetMesh();
	UAnimInstance* const Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
	const UAnimMontage* const Active = Anim ? Anim->GetCurrentActiveMontage() : nullptr;
	if (!Active || Active != &InMontage)
	{
		return false;
	}
	const float Position = Anim->Montage_GetPosition(Active);
	float NextHit = -1.f;
	for (const FAnimNotifyEvent& Event : Active->Notifies)
	{
		const float Time = Event.GetTriggerTime();
		if (Cast<UknightAnimNotifyState_MeleeTrace>(Event.NotifyStateClass) && Time > Position && (NextHit < 0.f || Time < NextHit))
		{
			NextHit = Time;
		}
	}
	if (NextHit < 0.f)
	{
		return false;
	}
	// 같은 순간에 열리는 판정(양손, 팔과 주먹)은 함께 달아오른다. 부위는 판정 선의 끝 소켓이다.
	for (const FAnimNotifyEvent& Event : Active->Notifies)
	{
		const UknightAnimNotifyState_MeleeTrace* const Trace = Cast<UknightAnimNotifyState_MeleeTrace>(Event.NotifyStateClass);
		if (!Trace || !FMath::IsNearlyEqual(Event.GetTriggerTime(), NextHit, 0.05f))
		{
			continue;
		}
		const FknightMeleeTraceParams& Params = Trace->GetTraceParams();
		if (!Params.bParryTell)
		{
			continue;
		}
		USceneComponent* TraceMesh = Mesh;
		if (!Params.MeshComponentTag.IsNone())
		{
			TraceMesh = Character->FindComponentByTag<USkeletalMeshComponent>(Params.MeshComponentTag);
		}
		const bool bKnown = Out.Parts.ContainsByPredicate([&](const FknightParryTellPart& Part) { return Part.Mesh == TraceMesh && Part.Socket == Params.EndSocket; });
		if (TraceMesh && !bKnown)
		{
			Out.Parts.Add({ TraceMesh, Params.EndSocket });
		}
	}
	// Play Rate 구간은 몽타주 재생 속도를 직접 바꾸므로, 지금 속도가 아니라 공격의 기본 속도로 나눈다(구간 감속은 GetPlaySeconds가 센다).
	Out.SecondsToHit = UknightAnimNotifyState_PlayRate::GetPlaySeconds(*Active, Position, NextHit, FMath::Max(PlayRate, 0.01f));
	return !Out.Parts.IsEmpty();
}
