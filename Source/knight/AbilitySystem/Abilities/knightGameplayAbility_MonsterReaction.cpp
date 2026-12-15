#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterReaction.h"
#include "Tutorial/knightTutorialMonsterComponent.h"

#include "AIController.h"
#include "AbilitySystemComponent.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_WaitDelay.h"
#include "Abilities/Tasks/AbilityTask_Repeat.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "Camera/knightCameraModifier_RoarShockwave.h"
#include "Camera/PlayerCameraManager.h"
#include "Combat/knightCombatLibrary.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Components/CapsuleComponent.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDefinition.h"
#include "System/knightGameplayTags.h"
#include "knight.h"
#include "knightPerfCounters.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "MotionWarpingComponent.h"
#include "RootMotionModifier_SkewWarp.h"

namespace knightMonsterReaction
{
	const FName FaceTargetWarpName(TEXT("MonsterReactionFace"));
	/** 포효 중 바라볼 방향을 다시 맞추는 간격(실제 초). */
	constexpr float FaceTargetInterval = 0.1f;

	TAutoConsoleVariable<bool> CVarParrySnapToContact(
		TEXT("knight.Monster.ParrySnapToContact"),
		true,
		TEXT("Rewinding parry reactions first pull the interrupted attack back to the pose that actually made contact (0 = hold the end-of-frame pose)."));
}

UknightGameplayAbility_MonsterReaction::UknightGameplayAbility_MonsterReaction(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	ActivationGroup = EknightAbilityActivationGroup::Independent;
	// 다운 중에 Poise가 다시 깨져도 다운을 처음부터 다시 시작하지 않는다.
	bRetriggerInstancedAbility = false;

	SetAssetTags(FGameplayTagContainer(knightGameplayTags::Ability_HitReact));
	ActivationOwnedTags.AddTag(knightGameplayTags::State_Monster_Reacting);
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Dead);
	CancelAbilitiesWithTag.AddTag(knightGameplayTags::Ability_Attack);
	BlockAbilitiesWithTag.AddTag(knightGameplayTags::Ability_Attack);

	StateTag = knightGameplayTags::State_HitReact_Knockdown;

	// 기본값은 Poise가 깨질 때의 다운이다. 다른 반응은 Blueprint 하위 클래스에서 Triggers를 바꾼다.
	FAbilityTriggerData Trigger;
	Trigger.TriggerTag = knightGameplayTags::Event_PoiseBroken;
	Trigger.TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;
	AbilityTriggers.Add(Trigger);
}

bool UknightGameplayAbility_MonsterReaction::ShouldAbilityRespondToEvent(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayEventData* Payload) const
{
	// 그로기를 쌓지 않는 원거리 공격(브레스 등) 패링에는 경직 반응이 끼어들어 진행 중인 연사 공격을 끊지 않는다.
	if (Payload && Payload->EventTag == knightGameplayTags::Event_PoiseBroken && ActorInfo && ActorInfo->AvatarActor.IsValid())
	{
		const auto* Tutorial = ActorInfo->AvatarActor->FindComponentByClass<UknightTutorialMonsterComponent>();
		if (Tutorial && Tutorial->IsGuidedPractice() && !Tutorial->ShouldHoldKnockdown()) return false;
	}
	if (Payload && Payload->EventTag == knightGameplayTags::Event_Parried
		&& Payload->InstigatorTags.HasTagExact(knightGameplayTags::Event_Parried_NoPoise))
	{
		return false;
	}
	return Super::ShouldAbilityRespondToEvent(ActorInfo, Payload);
}

void UknightGameplayAbility_MonsterReaction::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	UAbilitySystemComponent* const ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	if (!ASC || !Character || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	KNIGHT_PERF_COUNT("Monster.Reactions", 1);

	bChainFinish = TriggerEventData && TriggerEventData->InstigatorTags.HasTagExact(knightGameplayTags::Event_Parried_ChainFinish);
	ActiveHoldMontage = HoldMontage;
	const AActor* const Instigator = TriggerEventData ? TriggerEventData->Instigator.Get() : nullptr;
	if (Instigator && Instigator != Character)
	{
		const EknightHitSide Side = AknightMonsterCharacterBase::GetHitSide(*Character, Instigator->GetActorLocation());
		UAnimMontage* const SideMontage = Side == EknightHitSide::Back ? HoldMontageBack.Get()
			: Side == EknightHitSide::Left ? HoldMontageLeft.Get()
			: Side == EknightHitSide::Right ? HoldMontageRight.Get() : nullptr;
		if (SideMontage)
		{
			ActiveHoldMontage = SideMontage;
		}
	}
	// 되감기의 블렌드 아웃이 유지 몽타주의 블렌드 인을 따르므로, 되감기를 시작하기 전에 정해 둔다.
	ActiveRewindTime = RewindTime;
	const FknightReactionInterruptOverride* InterruptOverride = nullptr;
	UAnimInstance* const AnimInstance = InterruptOverrides.IsEmpty() ? nullptr : Character->GetMesh()->GetAnimInstance();
	if (FAnimMontageInstance* const Interrupted = AnimInstance ? FindInterruptedMontage(*AnimInstance) : nullptr)
	{
		InterruptOverride = InterruptOverrides.Find(Interrupted->Montage);
		if (InterruptOverride)
		{
			if (InterruptOverride->HoldMontage)
			{
				ActiveHoldMontage = InterruptOverride->HoldMontage;
			}
			if (InterruptOverride->RewindTime >= 0.f)
			{
				ActiveRewindTime = InterruptOverride->RewindTime;
			}
			const float Position = Interrupted->GetPosition();
			if (InterruptOverride->ContactPoseTime >= 0.f && Position < InterruptOverride->ContactPoseTime
				&& InterruptOverride->ContactPoseTime - Position <= InterruptOverride->MaxContactPoseJump)
			{
				Interrupted->SetPosition(InterruptOverride->ContactPoseTime);
			}
			UE_LOG(LogknightAI, Verbose, TEXT("%s: %s interrupted %s at %.3f -> hold %s, rewind %.2f, pose %.3f."), *GetNameSafe(Character), *GetName(),
				*GetNameSafe(Interrupted->Montage), Position, *GetNameSafe(ActiveHoldMontage), ActiveRewindTime, Interrupted->GetPosition());
		}
	}

	// 다른 반응(다운 등) 중에 켜졌으면 그 몽타주를 덮지 않고 물러났다가, 그 반응이 끝난 뒤 EndAbility의 다시 실행 경로로 켜진다.
	// Reacting은 자기 ActivationOwnedTags로도 하나 붙어 있으므로 1보다 많아야 다른 반응이 있는 것이다.
	if (bReplayIfInterrupted && ASC->GetTagCount(knightGameplayTags::State_Monster_Reacting) > 1)
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: %s waits for the current reaction."), *GetNameSafe(Character), *GetName());
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	if (bCancelOtherReactions)
	{
		// 취소된 반응의 몽타주는 자기 블렌드 아웃으로 빠지고, 아래 유지 몽타주가 블렌드 인으로 이어받는다.
		const FGameplayTagContainer ReactionTags(knightGameplayTags::Ability_HitReact);
		ASC->CancelAbilities(&ReactionTags, nullptr, this);
	}

	if (StateTag.IsValid())
	{
		ASC->AddLooseGameplayTag(StateTag);
		bStateTagApplied = true;
	}

	// 현재 이동 경로를 멈춘다. 새 경로가 시작되지 않게 막는 것은 StateTree의 반응 상태가 맡는다.
	if (AAIController* const Controller = Cast<AAIController>(Character->GetController()))
	{
		Controller->StopMovement();
	}
	Character->GetCharacterMovement()->StopMovementImmediately();

	bHoldStarted = false;
	bRecoverStarted = false;
	if (RewindTime > 0.f)
	{
		// 멈출 자세를 공격별로 정해 둔 공격은 그 자세를 쓴다.
		if (TriggerEventData && !(InterruptOverride && InterruptOverride->ContactPoseTime >= 0.f))
		{
			SnapInterruptedToContact(*Character, *TriggerEventData);
		}
		// 한 프레임 뒤에 되감는다. 패링으로 Poise가 깨지면 다운이 같은 프레임에 켜져 이 반응을 취소하는데, 그 전에 되감기가
		// 블렌드 없이 시작되면 공격 몽타주가 즉시 사라져 다운이 대기 자세에서 블렌드를 시작한다(자세가 튐).
		UAbilityTask_WaitDelay* const RewindDelay = UAbilityTask_WaitDelay::WaitDelay(this, 0.f);
		RewindDelay->OnFinish.AddDynamic(this, &ThisClass::HandleRewindDelayFinished);
		RewindDelay->ReadyForActivation();
	}
	else
	{
		StartHold();
	}

	UE_LOG(LogknightAI, Log, TEXT("%s: %s started (%s)."), *GetNameSafe(Character), *GetName(),
		TriggerEventData ? *TriggerEventData->EventTag.ToString() : TEXT("tag trigger"));
}

bool UknightGameplayAbility_MonsterReaction::TryStartRewind(ACharacter& Character)
{
	UAnimInstance* const AnimInstance = Character.GetMesh() ? Character.GetMesh()->GetAnimInstance() : nullptr;
	if (!AnimInstance)
	{
		return false;
	}
	const FAnimMontageInstance* const Interrupted = FindInterruptedMontage(*AnimInstance);
	if (!Interrupted)
	{
		return false;
	}
	const UAnimMontage* const Montage = Interrupted->Montage;
	const float Position = Interrupted->GetPosition();
	for (const FSlotAnimationTrack& Track : Montage->SlotAnimTracks)
	{
		const FAnimSegment* const Segment = Track.AnimTrack.GetSegmentAtTime(Position);
		float AnimPosition = 0.f;
		UAnimSequenceBase* const Sequence = Segment ? Segment->GetAnimationData(Position, AnimPosition) : nullptr;
		if (!Sequence)
		{
			continue;
		}
		const float Start = FMath::Max(0.f, AnimPosition - ActiveRewindTime);
		if (AnimPosition - Start <= UE_KINDA_SMALL_NUMBER)
		{
			return false;
		}
		// 같은 자세에서 이어지므로 블렌드 인 없이 시작하고, 끝(되감긴 자세)에 도착하면 유지 몽타주의 블렌드 인과 같은 시간으로 넘긴다.
		// 블렌드 아웃 시점을 0으로 둬야 짧은 되감기 도중에 블렌드 아웃이 먼저 시작되지 않는다.
		const float BlendOutTime = ActiveHoldMontage ? ActiveHoldMontage->BlendIn.GetBlendTime() : 0.25f;
		UAnimMontage* const Rewind = UAnimMontage::CreateSlotAnimationAsDynamicMontage(Sequence, Track.SlotName, 0.f, BlendOutTime, 1.f, 1, 0.f);
		if (!Rewind || Rewind->SlotAnimTracks.IsEmpty() || Rewind->SlotAnimTracks[0].AnimTrack.AnimSegments.IsEmpty())
		{
			return false;
		}
		FAnimSegment& RewindSegment = Rewind->SlotAnimTracks[0].AnimTrack.AnimSegments[0];
		RewindSegment.AnimStartTime = Start;
		RewindSegment.AnimEndTime = AnimPosition;
		const float Length = RewindSegment.GetLength();
		Rewind->SetCompositeLength(Length);

		// 끝(지금 자세)에서 시작해 거꾸로 재생한다.
		UAbilityTask_PlayMontageAndWait* const RewindTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
			this, TEXT("Rewind"), Rewind, -RewindRate, NAME_None, true, 1.f, Length);
		RewindTask->OnCompleted.AddDynamic(this, &ThisClass::HandleRewindFinished);
		RewindTask->OnBlendOut.AddDynamic(this, &ThisClass::HandleRewindFinished);
		RewindTask->OnInterrupted.AddDynamic(this, &ThisClass::HandleRewindFinished);
		RewindTask->OnCancelled.AddDynamic(this, &ThisClass::HandleRewindFinished);
		RewindTask->ReadyForActivation();
		UE_LOG(LogknightAI, Verbose, TEXT("%s: rewinding %s %.2f -> %.2f s."), *GetNameSafe(&Character), *GetNameSafe(Sequence), AnimPosition, Start);
		return true;
	}
	return false;
}

FAnimMontageInstance* UknightGameplayAbility_MonsterReaction::FindInterruptedMontage(UAnimInstance& AnimInstance) const
{
	// 공격 어빌리티는 이 어빌리티가 켜지면서 취소되어(CancelAbilitiesWithTag) 그 몽타주가 막 블렌드 아웃을 시작했다.
	// 아직 목록에 남아 있는 가장 최근 몽타주가 끊긴 공격이다.
	FAnimMontageInstance* Interrupted = nullptr;
	for (FAnimMontageInstance* const Instance : AnimInstance.MontageInstances)
	{
		if (Instance && Instance->Montage && Instance->Montage != ActiveHoldMontage && Instance->Montage != RecoverMontage)
		{
			Interrupted = Instance;
		}
	}
	return Interrupted;
}

void UknightGameplayAbility_MonsterReaction::SnapInterruptedToContact(ACharacter& Character, const FGameplayEventData& EventData)
{
	const FHitResult* const Hit = EventData.ContextHandle.GetHitResult();
	UAnimInstance* const AnimInstance = Character.GetMesh() ? Character.GetMesh()->GetAnimInstance() : nullptr;
	FAnimMontageInstance* const Interrupted = Hit && AnimInstance && knightMonsterReaction::CVarParrySnapToContact.GetValueOnGameThread()
		? FindInterruptedMontage(*AnimInstance) : nullptr;
	if (!Interrupted)
	{
		return;
	}
	// 판정은 지난 프레임 자세에서 이번 프레임 자세까지 쓸고 Time 비율에서 닿았다. 이번 프레임 진행량 중 닿은 뒤 몫만큼 되돌리면
	// 히트스톱 동안 멈춰 있는 자세가 실제로 닿은 자세가 된다. 범위 판정처럼 쓸지 않은 판정은 Time이 1이라 그대로 둔다.
	const float Overshoot = 1.f - FMath::Clamp(Hit->Time, 0.f, 1.f);
	const float Delta = Interrupted->GetDeltaMoved();
	if (Overshoot * FMath::Abs(Delta) <= UE_KINDA_SMALL_NUMBER)
	{
		return;
	}
	const float Position = Interrupted->GetPosition();
	Interrupted->SetPosition(Position - Overshoot * Delta);
	UE_LOG(LogknightAI, Verbose, TEXT("%s: snapped %s to contact %.3f -> %.3f s (hit time %.2f)."), *GetNameSafe(&Character),
		*GetNameSafe(Interrupted->Montage), Position, Position - Overshoot * Delta, Hit->Time);
}

void UknightGameplayAbility_MonsterReaction::HandleRewindDelayFinished()
{
	ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	if (IsActive() && !(Character && TryStartRewind(*Character)))
	{
		StartHold();
	}
}

void UknightGameplayAbility_MonsterReaction::HandleRewindFinished()
{
	if (IsActive())
	{
		StartHold();
	}
}

void UknightGameplayAbility_MonsterReaction::StartFaceTargetWarp(UAnimMontage& Montage)
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UMotionWarpingComponent* const MotionWarping = Monster ? Monster->FindComponentByClass<UMotionWarpingComponent>() : nullptr;
	if (!MotionWarping || FaceTargetWarpWindows.IsEmpty())
	{
		return;
	}
	const UknightMonsterTargetingComponent* const Targeting = Monster->GetTargetingComponent();
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	const FVector ToTarget = Target ? (Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D() : FVector::ZeroVector;
	const float FacingYaw = ToTarget.IsNearlyZero() ? Monster->GetActorRotation().Yaw : ToTarget.Rotation().Yaw;
	float LastEnd = 0.f;
	for (const FFloatInterval& Window : FaceTargetWarpWindows)
	{
		const float End = FMath::Min(Window.Max, Montage.GetPlayLength());
		if (End <= Window.Min)
		{
			continue;
		}
		// 회전만 맞추고 이동은 애니메이션 그대로 둔다. 구간마다 같은 목표(지금 타깃 방향)를 쓴다.
		URootMotionModifier_SkewWarp::AddRootMotionModifierSkewWarp(MotionWarping, &Montage, Window.Min, End, knightMonsterReaction::FaceTargetWarpName,
			EWarpPointAnimProvider::None, FTransform::Identity, NAME_None, /*bInWarpTranslation*/ false, /*bInIgnoreZAxis*/ true, /*bInWarpRotation*/ true);
		LastEnd = FMath::Max(LastEnd, End);
	}
	MotionWarping->AddOrUpdateWarpTargetFromLocationAndRotation(knightMonsterReaction::FaceTargetWarpName, Monster->GetActorLocation(),
		FRotator(0.f, FacingYaw, 0.f));
	FaceTarget = Target;
	// 포효하며 몸이 앞으로 나가거나 플레이어가 움직이면 방향이 바뀐다. 마지막 구간이 끝날 때까지 바라볼 방향을 다시 맞춘다.
	if (Target && LastEnd > 0.f)
	{
		const int32 Steps = FMath::Max(1, FMath::CeilToInt(LastEnd / knightMonsterReaction::FaceTargetInterval) + 1);
		UAbilityTask_Repeat* const FaceTask = UAbilityTask_Repeat::RepeatAction(this, knightMonsterReaction::FaceTargetInterval, Steps);
		FaceTask->OnPerformAction.AddDynamic(this, &ThisClass::HandleFaceTargetTick);
		FaceTask->ReadyForActivation();
	}
	UE_LOG(LogknightAI, Verbose, TEXT("%s: %s faces %s (%.0f deg) in %d window(s) until %.2fs."), *GetNameSafe(Monster), *GetName(), *GetNameSafe(Target),
		FRotator::NormalizeAxis(FacingYaw - Monster->GetActorRotation().Yaw), FaceTargetWarpWindows.Num(), LastEnd);
}

void UknightGameplayAbility_MonsterReaction::HandleFaceTargetTick(int32 ActionNumber)
{
	const AActor* const Monster = GetAvatarActorFromActorInfo();
	const AActor* const Target = FaceTarget.Get();
	UMotionWarpingComponent* const MotionWarping = Monster ? Monster->FindComponentByClass<UMotionWarpingComponent>() : nullptr;
	const FVector ToTarget = Target && Monster ? (Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D() : FVector::ZeroVector;
	if (MotionWarping && !ToTarget.IsNearlyZero())
	{
		MotionWarping->AddOrUpdateWarpTargetFromLocationAndRotation(knightMonsterReaction::FaceTargetWarpName, Monster->GetActorLocation(),
			FRotator(0.f, ToTarget.Rotation().Yaw, 0.f));
	}
}

void UknightGameplayAbility_MonsterReaction::StartHold()
{
	if (bHoldStarted)
	{
		return;
	}
	bHoldStarted = true;
	HoldStartedAt = GetWorld()->GetTimeSeconds();
	// 연속 패링 마무리: 경직을 길게(딜 타임 보상).
	const float HoldPlayRate = bChainFinish ? ChainFinishHoldPlayRate : 1.f;
	const float ActiveHoldTime = HoldTime + (bChainFinish ? ChainFinishExtraHoldTime : 0.f);
	if (bChainFinish)
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: chain parry finish, hold %.2f -> %.2f s at rate %.2f."), *GetNameSafe(GetAvatarActorFromActorInfo()),
			HoldTime, ActiveHoldTime, HoldPlayRate);
	}
	if (ActiveHoldMontage)
	{
		UAbilityTask_PlayMontageAndWait* const HoldTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, TEXT("Hold"), ActiveHoldMontage, HoldPlayRate);
		HoldTask->ReadyForActivation();
		StartFaceTargetWarp(*ActiveHoldMontage);
	}
	UAbilityTask_WaitDelay* const HoldDelay = UAbilityTask_WaitDelay::WaitDelay(this, ActiveHoldTime);
	HoldDelay->OnFinish.AddDynamic(this, &ThisClass::HandleHoldFinished);
	HoldDelay->ReadyForActivation();
	if (ShockwaveRadius > 0.f)
	{
		UAbilityTask_WaitDelay* const ShockwaveDelay = UAbilityTask_WaitDelay::WaitDelay(this, ShockwaveTime);
		ShockwaveDelay->OnFinish.AddDynamic(this, &ThisClass::HandleShockwave);
		ShockwaveDelay->ReadyForActivation();
	}
}

float UknightGameplayAbility_MonsterReaction::GetKnockdownPoseTimeRemaining(FName PoseSection) const
{
	const auto* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!bStateTagApplied || StateTag != knightGameplayTags::State_HitReact_Knockdown || !bHoldStarted ||
		!ActiveHoldMontage || !ASC || ASC->GetCurrentMontage() != ActiveHoldMontage ||
		ASC->GetCurrentMontageSectionName() != PoseSection)
	{
		return 0.f;
	}
	return FMath::Max(0.f, HoldTime - float(GetWorld()->GetTimeSeconds() - HoldStartedAt));
}

namespace knightMonsterReaction
{
	/** 충격파 밀쳐내기를 진행하는 간격(실제 초). */
	constexpr float KnockbackTickInterval = 1.f / 30.f;
}

void UknightGameplayAbility_MonsterReaction::HandleShockwave()
{
	ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	UWorld* const World = GetWorld();
	if (!Character || !World)
	{
		return;
	}
	const FVector Center = Character->GetActorLocation();
	TSet<TWeakObjectPtr<AActor>> HitActors;
	UknightCombatLibrary::ApplyAreaMeleeHits(Character, Center, FCollisionShape::MakeSphere(ShockwaveRadius), ShockwaveHitParams, HitActors,
		[](const AActor&) { return true; },
		[this, Character](AActor& Target, EknightHitOutcome Outcome)
		{
			// 구르기 무적(Evaded)이면 밀리지 않는다.
			if (Outcome != EknightHitOutcome::Hit && Outcome != EknightHitOutcome::Guarded)
			{
				return;
			}
			if (ShockwaveScreenBurst > 0.f)
			{
				// 맞은 플레이어 화면에만: 몬스터에서 바깥으로 퍼지는 고리와 순간 블러로 "강하게 밀려났다"를 전한다.
				const APawn* const Pawn = Cast<APawn>(&Target);
				const APlayerController* const PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
				if (APlayerCameraManager* const Camera = PC && PC->IsLocalController() ? PC->PlayerCameraManager.Get() : nullptr)
				{
					if (UknightCameraModifier_RoarShockwave* const Modifier = UknightCameraModifier_RoarShockwave::FindOrAdd(*Camera))
					{
						Modifier->AddBurst(Character->GetActorLocation(), ShockwaveScreenBurst);
					}
				}
			}
			const float Speed = ShockwaveKnockbackSpeed * (Outcome == EknightHitOutcome::Guarded ? ShockwaveGuardKnockbackScale : 1.f);
			if (Speed <= 0.f || ShockwaveKnockbackTime <= 0.f)
			{
				return;
			}
			ShockwaveKnockback.StartAway(*Character, Target, Speed, ShockwaveKnockbackTime);
			const int32 Ticks = FMath::CeilToInt(ShockwaveKnockbackTime / knightMonsterReaction::KnockbackTickInterval);
			UAbilityTask_Repeat* const KnockbackTask = UAbilityTask_Repeat::RepeatAction(this, knightMonsterReaction::KnockbackTickInterval, Ticks);
			KnockbackTask->OnPerformAction.AddDynamic(this, &ThisClass::HandleShockwaveKnockbackTick);
			KnockbackTask->ReadyForActivation();
			UE_LOG(LogknightAI, Log, TEXT("%s: shockwave pushes %s away (%s)."), *GetNameSafe(Character), *GetNameSafe(&Target),
				Outcome == EknightHitOutcome::Guarded ? TEXT("guarded") : TEXT("hit"));
		});

	// 발밑(이동 캡슐 바닥)에서 퍼지게 놓는다.
	const UCapsuleComponent* const Capsule = Character->GetCapsuleComponent();
	const FVector Ground(Center.X, Center.Y, Capsule ? Capsule->GetComponentLocation().Z - Capsule->GetScaledCapsuleHalfHeight() : Center.Z);
	for (UNiagaraSystem* const Effect : ShockwaveEffects)
	{
		if (Effect)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Effect, Ground, Character->GetActorRotation(), FVector(ShockwaveEffectScale),
				true, true, ENCPoolMethod::AutoRelease);
		}
	}
	if (ShockwaveSound)
	{
		UGameplayStatics::PlaySoundAtLocation(World, ShockwaveSound, Ground);
	}
}

void UknightGameplayAbility_MonsterReaction::HandleShockwaveKnockbackTick(int32 ActionNumber)
{
	ShockwaveKnockback.Tick(knightMonsterReaction::KnockbackTickInterval);
}

bool UknightGameplayAbility_MonsterReaction::RecoverNow()
{
	if (!IsActive() || !bHoldStarted)
	{
		return false;
	}
	if (!bRecoverStarted)
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: %s skips the rest of the hold and recovers now."), *GetNameSafe(GetAvatarActorFromActorInfo()), *GetName());
		StartRecover();
	}
	return true;
}

void UknightGameplayAbility_MonsterReaction::HandleHoldFinished()
{
	// RecoverNow로 이미 일어나기 시작했으면 늦게 끝난 유지 타이머는 무시한다.
	if (bRecoverStarted)
	{
		return;
	}
	const auto* Avatar = GetAvatarActorFromActorInfo();
	if (const auto* Monster = Cast<AknightMonsterCharacterBase>(Avatar); Monster && StateTag == knightGameplayTags::State_HitReact_Knockdown)
	{
		const EknightFinalUltimatePhase Phase = Monster->GetFinalUltimatePhase();
		if (Phase == EknightFinalUltimatePhase::ExecutionReady || Phase == EknightFinalUltimatePhase::Executing)
		{
			return;
		}
	}
	const auto* Tutorial = Avatar ? Avatar->FindComponentByClass<UknightTutorialMonsterComponent>() : nullptr;
	// The tutorial releases its terminal down pose through the death ability.
	if (Tutorial && Tutorial->IsExhaustedForFinish()) return;
	if (StateTag == knightGameplayTags::State_HitReact_Knockdown && Tutorial && Tutorial->ShouldHoldKnockdown())
	{
		auto* Wait = UAbilityTask_WaitDelay::WaitDelay(this, 0.15f);
		Wait->OnFinish.AddDynamic(this, &ThisClass::HandleHoldFinished);
		Wait->ReadyForActivation();
		return;
	}
	StartRecover();
}

void UknightGameplayAbility_MonsterReaction::StartRecover()
{
	bRecoverStarted = true;
	UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	if (ASC && !RecoverTags.IsEmpty() && !bRecoverTagsApplied)
	{
		ASC->AddLooseGameplayTags(RecoverTags);
		bRecoverTagsApplied = true;
	}
	if (RecoverMontage)
	{
		UAbilityTask_PlayMontageAndWait* const RecoverTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, TEXT("Recover"), RecoverMontage, RecoverPlayRate);
		RecoverTask->OnCompleted.AddDynamic(this, &ThisClass::HandleRecoverFinished);
		RecoverTask->OnBlendOut.AddDynamic(this, &ThisClass::HandleRecoverFinished);
		RecoverTask->OnInterrupted.AddDynamic(this, &ThisClass::HandleRecoverFinished);
		RecoverTask->OnCancelled.AddDynamic(this, &ThisClass::HandleRecoverFinished);
		RecoverTask->ReadyForActivation();
		return;
	}
	UAbilityTask_WaitDelay* const RecoverDelay = UAbilityTask_WaitDelay::WaitDelay(this, RecoverTime);
	RecoverDelay->OnFinish.AddDynamic(this, &ThisClass::HandleRecoverFinished);
	RecoverDelay->ReadyForActivation();
}

void UknightGameplayAbility_MonsterReaction::HandleRecoverFinished()
{
	EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, false);
}

void UknightGameplayAbility_MonsterReaction::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	// 몽타주 블렌드 아웃과 완료가 둘 다 호출될 수 있으므로 처음 종료될 때만 Poise를 회복한다.
	if (!IsEndAbilityValid(Handle, ActorInfo))
	{
		return;
	}
	UAbilitySystemComponent* const ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	if (ASC && bStateTagApplied)
	{
		ASC->RemoveLooseGameplayTag(StateTag);
	}
	bStateTagApplied = false;
	if (ASC && bRecoverTagsApplied)
	{
		ASC->RemoveLooseGameplayTags(RecoverTags);
	}
	bRecoverTagsApplied = false;

	// 사망하면 반응이 취소되며, 시체는 깨진 Poise를 그대로 둔다.
	if (!bWasCancelled && bRestorePoise)
	{
		RestorePoise();
	}
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);

	// 자기 Reacting 태그가 빠진 뒤에도 남아 있으면 다른 반응이 이어받은 것이다. 그 밖의 취소(사망 등)는 다시 실행하지 않는다.
	if (bWasCancelled && bReplayIfInterrupted && ASC && !ReplayDelegateHandle.IsValid()
		&& !ASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead)
		&& ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Reacting))
	{
		ReplayASC = ASC;
		ReplayHandle = Handle;
		ReplayDelegateHandle = ASC->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Reacting, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &ThisClass::HandleReactingChangedForReplay);
		UE_LOG(LogknightAI, Log, TEXT("%s: %s interrupted, replays after the current reaction."), *GetNameSafe(ASC->GetAvatarActor()), *GetName());
	}
}

void UknightGameplayAbility_MonsterReaction::HandleReactingChangedForReplay(const FGameplayTag Tag, int32 NewCount)
{
	UAbilitySystemComponent* const ASC = ReplayASC.Get();
	if (NewCount > 0 || !ASC)
	{
		return;
	}
	ASC->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Reacting, EGameplayTagEventType::NewOrRemoved).Remove(ReplayDelegateHandle);
	ReplayDelegateHandle.Reset();
	if (ASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead))
	{
		return;
	}
	// 분노 포효 중 그로기로 분노가 끝났으면, 일어난 뒤 분노 포효를 다시 하지 않는다(분노가 아닌데 분노한 것처럼 보인다).
	if (!HasTriggerTagFor(*ASC))
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: %s replay skipped, its trigger tag is gone."), *GetNameSafe(ASC->GetAvatarActor()), *GetName());
		return;
	}
	ASC->TryActivateAbility(ReplayHandle);
}

bool UknightGameplayAbility_MonsterReaction::HasTriggerTagFor(const UAbilitySystemComponent& ASC) const
{
	for (const FAbilityTriggerData& Trigger : AbilityTriggers)
	{
		const bool bTagTrigger = Trigger.TriggerSource == EGameplayAbilityTriggerSource::OwnedTagAdded
			|| Trigger.TriggerSource == EGameplayAbilityTriggerSource::OwnedTagPresent;
		if (bTagTrigger && Trigger.TriggerTag.IsValid() && !ASC.HasMatchingGameplayTag(Trigger.TriggerTag))
		{
			return false;
		}
	}
	return true;
}

void UknightGameplayAbility_MonsterReaction::RestorePoise() const
{
	UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC || !ASC->GetSet<UknightCoreAttributeSet>())
	{
		return;
	}
	// 기본값(Base)을 바꾸므로 변경이 영구적이다. Poise가 0보다 커지면 Poise 붕괴 이벤트도 다시 발생할 수 있게 된다.
	const float CurrentMaxPoise = ASC->GetNumericAttributeBase(UknightCoreAttributeSet::GetMaxPoiseAttribute());
	if (InitialMaxPoise < 0.f)
	{
		InitialMaxPoise = CurrentMaxPoise;
	}
	float NewMaxPoise = CurrentMaxPoise * (1.f + MaxPoiseGrowth);
	// 처음 MaxPoise의 MaxPoiseGrowthLimit배에서 멈춘다(이미 넘었으면 줄이지 않는다).
	if (MaxPoiseGrowthLimit > 0.f)
	{
		NewMaxPoise = FMath::Max(CurrentMaxPoise, FMath::Min(NewMaxPoise, InitialMaxPoise * MaxPoiseGrowthLimit));
	}
	ASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetMaxPoiseAttribute(), NewMaxPoise);
	ASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetPoiseAttribute(), NewMaxPoise);
}
