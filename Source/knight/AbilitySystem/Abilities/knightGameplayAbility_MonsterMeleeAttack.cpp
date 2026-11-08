#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterMeleeAttack.h"

#include "Abilities/Tasks/AbilityTask_ApplyRootMotionConstantForce.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_WaitDelay.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "Animation/AnimMontage.h"
#include "Animation/knightAnimNotifyState_MeleeTrace.h"
#include "Animation/knightAnimNotifyState_PlayRate.h"
#include "Combat/knightCombatLibrary.h"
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

	// 첫 판정 구간(Knight Melee Trace)이 열리는 위치까지.
	float FirstHit = -1.f;
	for (const FAnimNotifyEvent& Event : Montage->Notifies)
	{
		if (Cast<UknightAnimNotifyState_MeleeTrace>(Event.NotifyStateClass) && (FirstHit < 0.f || Event.GetTriggerTime() < FirstHit))
		{
			FirstHit = Event.GetTriggerTime();
		}
	}
	if (FirstHit > 0.f)
	{
		StartAttackWarning(UknightAnimNotifyState_PlayRate::GetPlaySeconds(*Montage, 0.f, FirstHit, PlayRate));
	}
}

void UknightGameplayAbility_MonsterMeleeAttack::HandleMontageFinished()
{
	EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, false);
}

void UknightGameplayAbility_MonsterMeleeAttack::HandleMeleeHit(FGameplayEventData Payload)
{
	const FHitResult* const Hit = Payload.TargetData.Num() > 0 && Payload.TargetData.Get(0) ? Payload.TargetData.Get(0)->GetHitResult() : nullptr;
	if (Hit)
	{
		const EknightHitOutcome Outcome = UknightCombatLibrary::ApplyMeleeHit(GetAvatarActorFromActorInfo(), *Hit, HitParams);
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
	const float Distance = FMath::Clamp(static_cast<float>(ToTarget.Size2D()) - LungeReach, 0.f, LungeMaxDistance);
	if (Distance < 1.f)
	{
		return;
	}
	const float Duration = LungeEndTime - LungeStartTime;
	UAbilityTask_ApplyRootMotionConstantForce* const LungeTask = UAbilityTask_ApplyRootMotionConstantForce::ApplyRootMotionConstantForce(
		this, TEXT("MeleeLunge"), ToTarget.GetSafeNormal2D(), Distance / Duration, Duration, false, nullptr,
		ERootMotionFinishVelocityMode::ClampVelocity, FVector::ZeroVector, 0.f, false);
	LungeTask->ReadyForActivation();
	UE_LOG(LogknightAI, Verbose, TEXT("%s: %s lunges %.0f cm over %.2f s."), *GetNameSafe(Monster), *GetName(), Distance, Duration);
}
