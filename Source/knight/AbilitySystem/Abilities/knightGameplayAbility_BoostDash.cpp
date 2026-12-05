#include "AbilitySystem/Abilities/knightGameplayAbility_BoostDash.h"

#include "Combat/knightCombatLibrary.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystem/Attributes/knightAttributeSet.h"
#include "Abilities/Tasks/AbilityTask_ApplyRootMotionConstantForce.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Character/knightMovementComponent.h"
#include "Combat/knightGhostTrailActor.h"
#include "Combat/knightTargetLockComponent.h"
#include "Combat/knightTimeDilationSubsystem.h"
#include "Character/knightPartHealthComponent.h"
#include "Character/knightStatusFeedbackComponent.h"
#include "Components/MeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_WaitDelay.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/RootMotionSource.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "knight.h"
#include "Tutorial/KnightTutorialGameMode.h"
#include "Perception/AISense_Hearing.h"
#include "System/knightGameplayTags.h"

FknightRollEvaded UknightGameplayAbility_BoostDash::OnAnyRollEvaded;

UknightGameplayAbility_BoostDash::UknightGameplayAbility_BoostDash(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	ActivationPolicy = EknightAbilityActivationPolicy::OnInputTriggered;
	ActivationGroup = EknightAbilityActivationGroup::Exclusive_Replaceable;
	SetAssetTags(FGameplayTagContainer(knightGameplayTags::Ability_Boost_Dash));
	// 구르기로 바꾸며 State.Boosting 대신 State.Rolling을 단다.
	// State.Boosting이면 카메라가 Boost 모드(축소)로 바뀐다. State.Rolling 동안은 카메라가 뒤따라오는 거리를 그대로 둔다(knightCameraMode_ThirdPerson).
	ActivationOwnedTags.AddTag(knightGameplayTags::State_Rolling);
	// 착지하고 잠깐(착지 후딜레이)은 나가지 않는다.
	bBlockedDuringLandingDelay = true;
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Dead);
	ActivationBlockedTags.AddTag(knightGameplayTags::State_HitReact);
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Overheated);
	DashCueTag = knightGameplayTags::GameplayCue_Boost_Dash;

	// 회피음 임시 기본값: 퍼펙트 패링 울림(EvadeSoundPitch로 높여 패링과 구분). 전용 소리가 오면 BP에서 바꾼다.
	static ConstructorHelpers::FObjectFinder<USoundBase> EvadeSoundFinder(TEXT("/Game/Knight/Character/Knights/Audio/Final/Cues/SC_Knight_PerfectParry_Ring.SC_Knight_PerfectParry_Ring"));
	EvadeSound = EvadeSoundFinder.Object;

	// 경직 중 대시 캔슬: 실행 중에 다시 발동되면 지금 대시를 끝내고 새로 시작한다. 언제 허용할지는 CanActivateAbility가 정한다.
	bRetriggerInstancedAbility = true;

	// 퀵스텝은 행동 에너지가 비용만큼 있어야 나간다. 비용 값은 BP의 StaminaCost(전에는 Cost GE).
	// 퀵스텝도 다른 행동처럼 조금이라도 남아 있으면 나가고, 모자란 만큼 가불한다.
	bRequireFullStaminaCost = false;

	// 구르기를 시작하는 순간 구르는 반대쪽으로 짧게 뿜는다. 등은 가운데 한 줄, 발은 그보다 작게 살짝(기본은 발만 켬).
	// 이펙트(NS_Knight_Thruster)는 GA_Knight_BoostDash에서 정한다.
	RollBackThrust.Nozzles = { TEXT("Back_C") };
	RollBackThrust.Direction = EknightThrustDirection::OppositeMove;
	RollBackThrust.DownAngle = 20.f;
	RollBackThrust.Scale = 0.9f;
	RollBackThrust.Duration = 0.2f;
	RollFootThrust = RollBackThrust;
	RollFootThrust.Nozzles = { TEXT("Foot_L"), TEXT("Foot_R") };
	RollFootThrust.Scale = 0.45f;
}

float UknightGameplayAbility_BoostDash::GetMechAttributeValue(const FGameplayAttribute& Attribute, float Fallback) const
{
	const UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	return ASC && ASC->HasAttributeSetForAttribute(Attribute) ? ASC->GetNumericAttribute(Attribute) : Fallback;
}

bool UknightGameplayAbility_BoostDash::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	// 퀵스텝 비활성화 중이면 발동하지 않는다.
	if (!bQuickstepEnabled)
	{
		return false;
	}
	// 퀵스텝 쿨타임 중이면 발동하지 않는다.
	const UWorld* const World = GetWorld();
	if (World && World->GetTimeSeconds() < CooldownEndTime)
	{
		return false;
	}
	// bRequireMoveInput이 켜져 있으면 방향키 없이 누를 때 나가지 않는다(꺼져 있으면 StartDash가 뒤로 구른다).
	if (bRequireMoveInput)
	{
		const ACharacter* const Character = ActorInfo ? Cast<ACharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
		const UCharacterMovementComponent* const Movement = Character ? Character->GetCharacterMovement() : nullptr;
		if (!Movement || Movement->GetLastInputVector().IsNearlyZero())
		{
			// During the single tutorial cue the roll key alone uses StartDash's existing backward roll.
			const auto* Tutorial = World ? World->GetAuthGameMode<AKnightTutorialGameMode>() : nullptr;
			if (!Tutorial || !Tutorial->IsTeachingRoll(Character)) return false;
		}
	}
	// 구르기는 땅에서만 나간다. 점프·낙하 중에는 눌러도 나가지 않는다.
	{
		const ACharacter* const Character = ActorInfo ? Cast<ACharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
		const UCharacterMovementComponent* const Movement = Character ? Character->GetCharacterMovement() : nullptr;
		if (!Movement || !Movement->IsMovingOnGround())
		{
			return false;
		}
	}
	// 이미 구르는 중이면 몸이 다 일어선 뒤(bStoodUp)에만 다시 발동(새 구르기로 다시 시작)을 허용한다. 구르거나 일어나는 도중에는 끊지 않는다.
	if (IsActive() && !(bInRecovery && bStoodUp))
	{
		return false;
	}
	return Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags);
}

void UknightGameplayAbility_BoostDash::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	if (!Character || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	StartDash(*Character);
}

void UknightGameplayAbility_BoostDash::StartDash(ACharacter& Character)
{
	// 회피 성공 슬로는 구르기마다 한 번. 듣기는 어빌리티가 끝날 때(EndAbility) 멈춘다.
	bEvadeSlowMoPlayed = false;
	if ((bEvadeFlash || EvadeSound || bEvadeSlowMo) && !RollEvadedHandle.IsValid())
	{
		RollEvadedHandle = OnAnyRollEvaded.AddUObject(this, &ThisClass::HandleRollEvaded);
	}

	bCooldownPending = true;
	bStoodUp = false;
	bRollQueued = false;

	FVector Direction = Character.GetCharacterMovement()->GetLastInputVector().GetSafeNormal2D();
	const bool bHasInput = !Direction.IsNearlyZero();

	const UAbilitySystemComponent* const OwnerASC = GetAbilitySystemComponentFromActorInfo();
	const bool bLockedOn = OwnerASC && OwnerASC->HasMatchingGameplayTag(knightGameplayTags::State_LockedOn);
	if (bLockedOn)
	{
		if (const UknightTargetLockComponent* const TargetLock = Character.FindComponentByClass<UknightTargetLockComponent>())
		{
			FVector TargetLocation;
			if (TargetLock->GetLockedTargetLocation(TargetLocation))
			{
				const FVector ToTarget = (TargetLocation - Character.GetActorLocation()).GetSafeNormal2D();
				if (!ToTarget.IsNearlyZero())
				{
					Character.SetActorRotation(FRotator(0.f, ToTarget.Rotation().Yaw, 0.f));
				}
			}
		}
	}
	else if (bFaceDashDirectionWhenFree && bHasInput)
	{
		Character.SetActorRotation(FRotator(0.f, Direction.Rotation().Yaw, 0.f));
	}
	// 방향키 없이 누르면 바라보는 방향의 뒤로 구른다(bRequireMoveInput이 꺼져 있을 때).
	// 락온 중엔 위에서 대상을 보게 돌린 뒤에 계산해야 대상 반대쪽으로 구르고 뒤 구르기 몽타주가 골라진다.
	if (!bHasInput)
	{
		Direction = -Character.GetActorForwardVector().GetSafeNormal2D();
	}
	DashDirection = Direction;
	float MontageYaw = 0.f;
	UAnimMontage* const Montage = SelectDashMontage(Character, Direction, &MontageYaw);

	// 락온 중 대각선: 고른 구르기 방향(MontageYaw)이 실제 이동 방향과 맞도록 몸을 돌린다(대상 기준 최대 45°).
	if (bLockedOn && bAlignRollToDirectionWhenLockedOn && bHasInput)
	{
		Character.SetActorRotation(FRotator(0.f, Direction.Rotation().Yaw - MontageYaw, 0.f));
	}
	// 구르는 동안은 방향키를 받지 않는다(락온 여부와 상관없이 구르기 시작부터 끝까지).
	// 이동 잠금으로 가속을 0으로 만들어, 비락온 중 방향키 쪽으로 몸이 도는 것(bOrientRotationToMovement)과
	// 락온 회전(knightMovementComponent)을 모두 멈춘다. 그래서 구르는 도중 애니메이션 방향이 바뀌지 않는다.
	// 잠금은 입력 방향은 남겨서, 경직 중 다시 구르기 입력은 그대로 받는다. 어빌리티가 끝나면 푼다.
	UknightMovementComponent* const RollMovement = Cast<UknightMovementComponent>(Character.GetCharacterMovement());
	if (RollMovement && !bFacingLockApplied)
	{
		RollMovement->SetMoveInputLocked(true);
		bFacingLockApplied = true;
	}

	if (InvulnerableDuration > 0.f)
	{
		if (UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo())
		{
			ASC->AddLooseGameplayTag(knightGameplayTags::State_Invulnerable);
			bInvulnerableApplied = true;
		}
		UAbilityTask_WaitDelay* const Task = UAbilityTask_WaitDelay::WaitDelay(this, InvulnerableDuration);
		Task->OnFinish.AddDynamic(this, &ThisClass::OnInvulnerabilityEnded);
		Task->ReadyForActivation();
	}

	if (Montage)
	{
		DashBasePlayRate = GetMontagePlayRate(Montage);
		// 루트 모션 배율 0(이동은 루트 모션 소스가 맡음), 앞부분(MontageStartTime)은 건너뛰고 재생한다.
		UAbilityTask_PlayMontageAndWait* const Task = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
			this, NAME_None, Montage, DashBasePlayRate, NAME_None, true, 0.f, GetMontageStartTime());
		Task->ReadyForActivation();
		PlayingDashMontage = Montage;

		// 등이 닿는 구간에서만 느리게 재생한다. 몽타주 위치를 매 프레임 보고 배속을 바꾼다(UpdateContactPlayRate).
		bContactSlowApplied = false;
		if (UWorld* const World = GetWorld(); World && GetContactSlowLength() > 0.f)
		{
			World->GetTimerManager().SetTimer(ContactRateTimer, this, &ThisClass::UpdateContactPlayRate, 1.f / 60.f, true);
		}
	}

	// 거리 = 기본 거리 x 퀵스텝 속도 배율 x 중량 계수. 시간은 고정이라 거리가 늘면 속도도 빨라진다.
	// 중량 계수는 퀵스텝 전용(적재율 50%부터 최대 15%)을 쓴다. 이동용 계수는 0%부터 최대 30%라 회피가 너무 짧아졌다.
	const UknightMovementComponent* const KnightMovement = Cast<UknightMovementComponent>(Character.GetCharacterMovement());
	const float WeightFactor = KnightMovement ? KnightMovement->GetDodgeWeightFactor() : 1.f;
	const float Distance = DashDistance * GetMechAttributeValue(UknightAttributeSet::GetDodgeSpeedAttribute(), 1.f) * WeightFactor;
	const float Strength = Distance / DashDuration;
	UAbilityTask_ApplyRootMotionConstantForce* const DashTask = UAbilityTask_ApplyRootMotionConstantForce::ApplyRootMotionConstantForce(
		this, TEXT("BoostDash"), Direction, Strength, DashDuration, false, StrengthOverTime,
		ERootMotionFinishVelocityMode::ClampVelocity, FVector::ZeroVector, Character.GetCharacterMovement()->GetMaxSpeed(), bApplyGravityDuringRoll);
	DashTask->OnFinish.AddDynamic(this, &ThisClass::OnDashFinished);
	DashTask->ReadyForActivation();

	StopRollThrust();
	if (UknightThrusterComponent* const Thrusters = Character.FindComponentByClass<UknightThrusterComponent>())
	{
		RollBackThrustId = bUseRollBackThrust ? Thrusters->StartThrust(RollBackThrust, Direction) : 0;
		RollFootThrustId = bUseRollFootThrust ? Thrusters->StartThrust(RollFootThrust, Direction) : 0;
	}
	if (bSpawnGhostTrail)
	{
		SpawnGhostStep();
		if (UWorld* const World = GetWorld(); World && GhostSpawnInterval > 0.f)
		{
			World->GetTimerManager().SetTimer(GhostTrailTimer, this, &ThisClass::SpawnGhostStep, GhostSpawnInterval, true);
		}
	}

	UAbilitySystemComponent* const CueASC = DashCueTag.IsValid() ? GetAbilitySystemComponentFromActorInfo() : nullptr;
	if (UAbilitySystemComponent* const ASC = CueASC)
	{
		FGameplayCueParameters CueParams;
		CueParams.Location = Character.GetActorLocation();
		CueParams.Normal = Direction;
		CueParams.Instigator = &Character;
		ASC->ExecuteGameplayCue(DashCueTag, CueParams);
	}
	if (DashSound && !UknightCombatLibrary::IsShowcaseMuted(&Character))
	{
		UGameplayStatics::PlaySoundAtLocation(&Character, DashSound, Character.GetActorLocation(), DashSoundVolume);
	}

	// 추진기는 시끄럽다: 아직 나이트를 못 본 몬스터도 소리를 들을 수 있다 (AI 청각).
	UAISense_Hearing::ReportNoiseEvent(&Character, Character.GetActorLocation(), NoiseLoudness, &Character, NoiseRange, TEXT("Boost"));
}

float UknightGameplayAbility_BoostDash::GetMontagePlayRate(const UAnimMontage* Montage) const
{
	// MontageMoveEndTime이 있으면 몽타주의 이동 구간(MontageStartTime ~ MontageMoveEndTime)을 DashDuration에 맞춘다.
	// 나머지(일어나는 동작)는 경직이 시작될 때 OnDashFinished가 RecoveryDuration에 맞춰 배속을 바꾼다.
	// 등이 닿는 구간은 배속 x ContactPlayRateScale로 재생하므로 그 구간이 그만큼 길어진다. 나머지를 빠르게 해서 이동 구간 전체를 DashDuration에 맞춘다.
	if (MontageMoveEndTime > 0.f && DashDuration > 0.f)
	{
		const float SlowLength = GetContactSlowLength();
		const float PlayedLength = MontageMoveEndTime - GetMontageStartTime() - SlowLength + SlowLength / FMath::Max(ContactPlayRateScale, 0.1f);
		return PlayedLength / DashDuration;
	}
	// 그 밖의 규칙: 고정 배속(MontagePlayRate). 헤더 주석 참고 — 바뀔 수 있는 항목.
	return MontagePlayRate;
}

float UknightGameplayAbility_BoostDash::GetMontageStartTime() const
{
	if (MontageMoveEndTime <= 0.f)
	{
		return FMath::Max(MontageStartTime, 0.f);
	}
	// 이동 구간이 최소 0.1초는 남게 자른다(배속 계산이 0으로 나누지 않게).
	return FMath::Clamp(MontageStartTime, 0.f, FMath::Max(MontageMoveEndTime - 0.1f, 0.f));
}

void UknightGameplayAbility_BoostDash::HandleRollEvaded(AActor* Dodger, AActor* Attacker)
{
	if (bEvadeSlowMoPlayed || !Dodger || Dodger != GetAvatarActorFromActorInfo())
	{
		return;
	}
	bEvadeSlowMoPlayed = true;
	if (bEvadeFlash)
	{
		StartEvadeFlash();
	}
	if (EvadeSound && !UknightCombatLibrary::IsShowcaseMuted(Dodger))
	{
		UGameplayStatics::PlaySoundAtLocation(Dodger, EvadeSound, Dodger->GetActorLocation(), EvadeSoundVolume, EvadeSoundPitch);
	}
	if (bEvadeSlowMo)
	{
		UknightTimeDilationSubsystem::RequestSlowMotion(Dodger, EvadeSlowMoDilation, EvadeSlowMoDuration);
	}
}

void UknightGameplayAbility_BoostDash::StartEvadeFlash()
{
	AActor* const Avatar = GetAvatarActorFromActorInfo();
	UWorld* const World = GetWorld();
	if (!Avatar || !World)
	{
		return;
	}
	StopEvadeFlash();
	if (!EvadeFlashInstance)
	{
		UMaterialInterface* Material = EvadeFlashMaterial;
		if (!Material)
		{
			Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Knight/Abilities/Cues/M_Knight_StatusOverlay.M_Knight_StatusOverlay"));
		}
		if (!Material)
		{
			return;
		}
		EvadeFlashInstance = UMaterialInstanceDynamic::Create(Material, this);
		EvadeFlashInstance->SetVectorParameterValue(TEXT("Color"), EvadeFlashColor);
		EvadeFlashInstance->SetScalarParameterValue(TEXT("RimPower"), EvadeFlashRimPower);
		EvadeFlashInstance->SetScalarParameterValue(TEXT("Fill"), 0.f);
		EvadeFlashInstance->SetScalarParameterValue(TEXT("ExposureCompensation"), 1.f);
	}
	EvadeFlashInstance->SetScalarParameterValue(TEXT("Intensity"), EvadeFlashIntensity);

	// 본체·장착 파츠·무기에 겹치기로 입힌다. 기본 테두리 빛과 파괴 부위 그을림은 잠깐 덮고(끝나면 그을림을 다시 입힘),
	// 다른 겹치기(화상·슈퍼아머)는 그대로 둔다.
	const UknightPartHealthComponent* const PartHealth = Avatar->FindComponentByClass<UknightPartHealthComponent>();
	const UMaterialInterface* const BrokenOverlay = PartHealth ? PartHealth->GetBrokenOverlayMaterial() : nullptr;
	TArray<UMeshComponent*> Meshes;
	Avatar->GetComponents<UMeshComponent>(Meshes, true);
	for (UMeshComponent* const Mesh : Meshes)
	{
		const bool bBroken = BrokenOverlay && Mesh && Mesh->GetOverlayMaterial() == BrokenOverlay;
		if (Mesh && Mesh->IsVisible() && (bBroken || UknightStatusFeedbackComponent::CanTakeOverlay(Mesh)))
		{
			Mesh->SetOverlayMaterial(EvadeFlashInstance);
			EvadeFlashMeshes.Add(Mesh);
		}
	}
	// 실제 시간으로 줄인다(히트 스톱·슬로에도 길이가 같게).
	EvadeFlashStartTime = World->GetRealTimeSeconds();
	World->GetTimerManager().SetTimer(EvadeFlashTimer, this, &ThisClass::UpdateEvadeFlash, 1.f / 60.f, true);
}

void UknightGameplayAbility_BoostDash::UpdateEvadeFlash()
{
	const UWorld* const World = GetWorld();
	// EvadeFlashHoldTime 동안은 처음 세기, 그 뒤 EvadeFlashDuration 동안 사라진다.
	const float Elapsed = World ? static_cast<float>(World->GetRealTimeSeconds() - EvadeFlashStartTime) : 0.f;
	if (World && EvadeFlashInstance && Elapsed < EvadeFlashHoldTime)
	{
		EvadeFlashInstance->SetScalarParameterValue(TEXT("Intensity"), EvadeFlashIntensity);
		return;
	}
	const float Alpha = World && EvadeFlashDuration > 0.f ? (Elapsed - EvadeFlashHoldTime) / EvadeFlashDuration : 1.f;
	if (Alpha >= 1.f || !EvadeFlashInstance)
	{
		StopEvadeFlash();
		return;
	}
	// 빠르게 빠진다(1 - t)^2.
	EvadeFlashInstance->SetScalarParameterValue(TEXT("Intensity"), EvadeFlashIntensity * FMath::Square(1.f - Alpha));
}

void UknightGameplayAbility_BoostDash::StopEvadeFlash()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(EvadeFlashTimer);
	}
	// 그 사이 다른 겹치기로 바뀐 메시는 건드리지 않는다. 비운 메시에는 기본 테두리 빛이 곧 다시 켜진다(상태이상 피드백 컴포넌트).
	bool bCleared = false;
	for (const TWeakObjectPtr<UMeshComponent>& Mesh : EvadeFlashMeshes)
	{
		if (Mesh.IsValid() && EvadeFlashInstance && Mesh->GetOverlayMaterial() == EvadeFlashInstance)
		{
			Mesh->SetOverlayMaterial(nullptr);
			bCleared = true;
		}
	}
	EvadeFlashMeshes.Reset();
	// 덮었던 파괴 부위 그을림을 다시 입힌다(그 사이 수리됐으면 입히지 않는다).
	const AActor* const Avatar = GetAvatarActorFromActorInfo();
	if (UknightPartHealthComponent* const PartHealth = bCleared && Avatar ? Avatar->FindComponentByClass<UknightPartHealthComponent>() : nullptr)
	{
		PartHealth->ReapplyBrokenOverlay();
	}
}

float UknightGameplayAbility_BoostDash::GetContactSlowLength() const
{
	if (MontageMoveEndTime <= 0.f || ContactPlayRateScale >= 1.f)
	{
		return 0.f;
	}
	// 건너뛴 앞부분은 재생하지 않으므로 그 안의 느린 구간은 빼고 잰다.
	const float Start = FMath::Clamp(ContactSlowStartTime, GetMontageStartTime(), MontageMoveEndTime);
	const float End = FMath::Clamp(ContactSlowEndTime, GetMontageStartTime(), MontageMoveEndTime);
	return FMath::Max(End - Start, 0.f);
}

void UknightGameplayAbility_BoostDash::UpdateContactPlayRate()
{
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	UAnimInstance* const AnimInstance = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
	UAnimMontage* const Montage = PlayingDashMontage.Get();
	// 일어나는 구간은 OnDashFinished가 배속을 정한다.
	if (bInRecovery || !AnimInstance || !Montage || !AnimInstance->Montage_IsPlaying(Montage))
	{
		if (UWorld* const World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(ContactRateTimer);
		}
		return;
	}
	const float Position = AnimInstance->Montage_GetPosition(Montage);
	const bool bInContact = Position >= ContactSlowStartTime && Position < ContactSlowEndTime;
	if (bInContact != bContactSlowApplied)
	{
		bContactSlowApplied = bInContact;
		AnimInstance->Montage_SetPlayRate(Montage, DashBasePlayRate * (bInContact ? ContactPlayRateScale : 1.f));
	}
}

UAnimMontage* UknightGameplayAbility_BoostDash::SelectDashMontage(const ACharacter& Character, const FVector& Direction, float* OutMontageYaw) const
{
	const FVector Forward = Character.GetActorForwardVector().GetSafeNormal2D();
	const FVector Right = Character.GetActorRightVector().GetSafeNormal2D();
	const float ForwardDot = FVector::DotProduct(Direction, Forward);
	const float RightDot = FVector::DotProduct(Direction, Right);
	// 바라보는 방향 기준 대시 방향 각도(오른쪽 +, -180 ~ 180).
	const float RelativeYaw = FMath::RadiansToDegrees(FMath::Atan2(RightDot, ForwardDot));

	// 한손 스탠스면 한손 칸들을 쓴다. 한손 정면 칸이 비어 있으면 한손에서도 양손 칸을 쓴다.
	const UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	const bool bOneHanded = OneHandedDashMontage && !(ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Stance_TwoHanded));
	UAnimMontage* const Front = bOneHanded ? OneHandedDashMontage.Get() : DashMontage.Get();
	UAnimMontage* const Back = bOneHanded ? OneHandedDashMontageBack.Get() : DashMontageBack.Get();
	UAnimMontage* const BackRight = bOneHanded ? OneHandedDashMontageBackRight.Get() : DashMontageBackRight.Get();
	UAnimMontage* const Left = bOneHanded ? OneHandedDashMontageLeft.Get() : DashMontageLeft.Get();
	UAnimMontage* const RightMontage = bOneHanded ? OneHandedDashMontageRight.Get() : DashMontageRight.Get();

	// 가장 가까운 방향: 앞 ±45° 안, 뒤 ±135° 밖, 그 사이는 옆. 정확한 대각선(45°·135°)은 앞·뒤로 친다.
	// 방향 몽타주가 비어 있으면 정면(MontageYaw 0)을 쓴다.
	UAnimMontage* Picked = Front;
	float MontageYaw = 0.f;
	if (FMath::Abs(RelativeYaw) >= 135.f)
	{
		// 뒤: 오른쪽 뒤는 BackRight(BR, 오른쪽으로 몸을 틀며 뒤로), 왼쪽 뒤는 Back(BL).
		UAnimMontage* const BackPick = RelativeYaw > 0.f && BackRight ? BackRight : Back;
		if (BackPick)
		{
			Picked = BackPick;
			MontageYaw = RelativeYaw > 0.f ? 180.f : -180.f;
		}
	}
	else if (FMath::Abs(RelativeYaw) > 45.f)
	{
		UAnimMontage* const SidePick = RelativeYaw > 0.f ? RightMontage : Left;
		if (SidePick)
		{
			Picked = SidePick;
			MontageYaw = RelativeYaw > 0.f ? 90.f : -90.f;
		}
	}
	if (OutMontageYaw)
	{
		*OutMontageYaw = MontageYaw;
	}
	return Picked;
}

void UknightGameplayAbility_BoostDash::OnDashFinished()
{
	StopGhostTrail();
	// 부스터는 보통 등·발 부스터 시간(0.2초)에 스스로 꺼진다. 더 길게 잡아도 구르기 이동이 끝나면 끈다.
	StopRollThrust();
	// 쿨타임은 이동이 끝난 시점부터 센다. 그래야 경직 중에 쿨타임이 끝나 대시로 캔슬할 수 있다.
	StartCooldown();
	if (RecoveryDuration <= 0.f)
	{
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, false);
		return;
	}

	// 경직: 공격·가드가 대시를 대신할 수 있게 캔슬 창을 열고, 이동 입력으로는 가속하지 못하게 한다(미끄러지며 정지).
	bInRecovery = true;
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ContactRateTimer);
	}
	bool bStandUpTimerSet = false;

	// 몽타주의 나머지(일어나는 동작)를 경직 시간에 맞춰 재생한다. 남은 길이를 재서 정확히 경직 끝에 맞춘다.
	if (MontageMoveEndTime > 0.f)
	{
		const ACharacter* const AvatarCharacter = Cast<ACharacter>(GetAvatarActorFromActorInfo());
		UAnimInstance* const AnimInstance = AvatarCharacter && AvatarCharacter->GetMesh() ? AvatarCharacter->GetMesh()->GetAnimInstance() : nullptr;
		UAnimMontage* const Montage = PlayingDashMontage.Get();
		if (AnimInstance && Montage && AnimInstance->Montage_IsPlaying(Montage))
		{
			const float Position = AnimInstance->Montage_GetPosition(Montage);
			const float Remaining = Montage->GetPlayLength() - Position;
			if (Remaining > KINDA_SMALL_NUMBER)
			{
				const float StandUpRate = Remaining / RecoveryDuration;
				AnimInstance->Montage_SetPlayRate(Montage, StandUpRate);

				// 끝까지 일어나되, 몸이 다 일어선 뒤에는 방향키를 누르면 바로 출발한다.
				// 일어선 시각(몽타주 기준)이 될 때부터 매 프레임 방향키를 본다(CheckStandUpMove).
				const float* const MontageStandUp = MontageStandUpTimes.Find(Montage);
				const float StandUpTime = MontageStandUp ? *MontageStandUp : MontageStandUpTime;
				UWorld* const World = GetWorld();
				if (World && StandUpTime > 0.f && StandUpTime < Montage->GetPlayLength())
				{
					const float Delay = FMath::Max((StandUpTime - Position) / StandUpRate, KINDA_SMALL_NUMBER);
					World->GetTimerManager().SetTimer(StandUpMoveTimer, this, &ThisClass::CheckStandUpMove, 0.02f, true, Delay);
					bStandUpTimerSet = true;
				}
			}
		}
	}
	if (UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo())
	{
		ASC->AddLooseGameplayTag(knightGameplayTags::Window_Cancel);
		bCancelWindowApplied = true;
	}
	if (const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo()))
	{
		if (UknightMovementComponent* const KnightMovement = Cast<UknightMovementComponent>(Character->GetCharacterMovement()))
		{
			// 관성 이어가기: 대시 방향 쪽(CarryMomentumMaxAngle 안쪽)으로 방향키를 누르고 있으면 잠그지 않는다.
			// 대시가 끝날 때 속도는 걷기·달리기 최고 속도로 잘려 있어서, 잠그지 않으면 그 속도 그대로 이어서 움직인다.
			const FVector HeldInput = KnightMovement->GetLastInputVector().GetSafeNormal2D();
			const bool bCarryMomentum = CarryMomentumMaxAngle > 0.f && !HeldInput.IsNearlyZero()
				&& FVector::DotProduct(HeldInput, DashDirection) >= FMath::Cos(FMath::DegreesToRadians(CarryMomentumMaxAngle));
			if (!bCarryMomentum)
			{
				KnightMovement->SetMoveInputLocked(true);
				bMoveLockApplied = true;
			}
		}
	}

	// 경직 동안 대시 재발동 요청이 오면 CanActivateAbility가 허용하고, 엔진이 이 대시를 끝낸 뒤 새로 시작한다.
	UAbilityTask_WaitDelay* const Task = UAbilityTask_WaitDelay::WaitDelay(this, RecoveryDuration);
	Task->OnFinish.AddDynamic(this, &ThisClass::OnRecoveryFinished);
	Task->ReadyForActivation();

	// 일어선 시각을 모르면(몽타주 없음 등) 경직이 시작될 때부터 다음 구르기를 받는다. 맨 끝에서 해야 한다:
	// 기억해 둔 구르기가 나가면 이 구르기는 여기서 끝나고 새로 시작한다.
	if (!bStandUpTimerSet)
	{
		bStoodUp = true;
		const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
		const UCharacterMovementComponent* const Movement = Character ? Character->GetCharacterMovement() : nullptr;
		if (Movement && !Movement->GetLastInputVector().IsNearlyZero())
		{
			TryQueuedRoll();
		}
	}
}

bool UknightGameplayAbility_BoostDash::TryQueuedRoll()
{
	if (!bRollQueued)
	{
		return false;
	}
	bRollQueued = false;
	// 재발동(bRetriggerInstancedAbility): 성공하면 엔진이 이 구르기를 끝내고 같은 인스턴스로 새 구르기를 시작한다.
	UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	return ASC && ASC->TryActivateAbility(GetCurrentAbilitySpecHandle());
}

void UknightGameplayAbility_BoostDash::InputPressed(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo)
{
	Super::InputPressed(Handle, ActorInfo, ActivationInfo);
	// 다 일어선 뒤에 누른 키는 기억하지 않아도 입력 처리(ProcessAbilityInput)가 이어서 바로 재발동을 시도한다.
	if (bQueueRollDuringRoll && IsActive() && !bStoodUp)
	{
		bRollQueued = true;
	}
}

void UknightGameplayAbility_BoostDash::OnRecoveryFinished()
{
	ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, false);

	// 다 일어나는 순간 방향키를 누르고 있으면 가속 구간 없이 바로 그 방향으로 걷기·달리기 속도로 출발한다.
	// EndAbility가 이동 잠금을 푼 뒤라 GetMaxSpeed가 달리기 여부까지 반영한다.
	// 구르기 몽타주는 자동 블렌드 아웃을 꺼서(bEnableAutoBlendOut) 끝까지 일어선 자세를 유지하다가, 여기서 이동과 함께
	// BlendOut(0.2초)으로 빠진다. 켜 두면 끝나기 직전에 대기 자세가 먼저 섞여 '일어남 → 잠깐 섬 → 출발'로 끊겨 보인다.
	UCharacterMovementComponent* const Movement = Character ? Character->GetCharacterMovement() : nullptr;
	if (Movement && Movement->IsMovingOnGround())
	{
		const FVector HeldInput = Movement->GetLastInputVector().GetSafeNormal2D();
		if (!HeldInput.IsNearlyZero())
		{
			Movement->Velocity = HeldInput * Movement->GetMaxSpeed();
		}
	}
}

void UknightGameplayAbility_BoostDash::CheckStandUpMove()
{
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	const UCharacterMovementComponent* const Movement = Character ? Character->GetCharacterMovement() : nullptr;
	if (!bInRecovery || !Movement)
	{
		return;
	}
	// 몸이 다 일어섰다: 이제부터 다음 구르기를 받는다(CanActivateAbility).
	bStoodUp = true;
	// 이동 잠금은 가속만 막고 입력 방향은 남기므로, 경직 중에도 방향키를 읽을 수 있다.
	if (Movement->GetLastInputVector().IsNearlyZero())
	{
		return;
	}
	// 구르는 도중 눌러 둔 구르기가 있으면 다음 구르기로 잇는다. 나가면 이 구르기는 이미 끝나고 새로 시작했으므로 더 하지 않는다.
	if (TryQueuedRoll())
	{
		return;
	}
	OnRecoveryFinished();
}

void UknightGameplayAbility_BoostDash::ReleaseRecoveryState()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(StandUpMoveTimer);
		World->GetTimerManager().ClearTimer(ContactRateTimer);
	}
	bInRecovery = false;
	bStoodUp = false;
	bRollQueued = false;
	bContactSlowApplied = false;
	if (bCancelWindowApplied)
	{
		bCancelWindowApplied = false;
		if (UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo())
		{
			ASC->RemoveLooseGameplayTag(knightGameplayTags::Window_Cancel);
		}
	}
	if (bMoveLockApplied)
	{
		bMoveLockApplied = false;
		const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
		if (UknightMovementComponent* const KnightMovement = Character ? Cast<UknightMovementComponent>(Character->GetCharacterMovement()) : nullptr)
		{
			KnightMovement->SetMoveInputLocked(false);
		}
	}
	// 락온 중 구르기에 건 회전 고정용 이동 잠금. 풀면 락온 회전이 다시 몸을 대상 쪽으로 돌린다.
	if (bFacingLockApplied)
	{
		bFacingLockApplied = false;
		const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
		if (UknightMovementComponent* const KnightMovement = Character ? Cast<UknightMovementComponent>(Character->GetCharacterMovement()) : nullptr)
		{
			KnightMovement->SetMoveInputLocked(false);
		}
	}
	PlayingDashMontage.Reset();
}

void UknightGameplayAbility_BoostDash::StartCooldown()
{
	if (!bCooldownPending)
	{
		return;
	}
	bCooldownPending = false;
	const float Cooldown = GetMechAttributeValue(UknightAttributeSet::GetDodgeCooldownAttribute(), 0.f);
	if (const UWorld* const World = GetWorld(); World && Cooldown > 0.f)
	{
		CooldownEndTime = World->GetTimeSeconds() + Cooldown;
	}
}

void UknightGameplayAbility_BoostDash::StopRollThrust()
{
	if (RollBackThrustId == 0 && RollFootThrustId == 0)
	{
		return;
	}
	const AActor* const Avatar = GetAvatarActorFromActorInfo();
	if (UknightThrusterComponent* const Thrusters = Avatar ? Avatar->FindComponentByClass<UknightThrusterComponent>() : nullptr)
	{
		Thrusters->StopThrust(RollBackThrustId);
		Thrusters->StopThrust(RollFootThrustId);
	}
	RollBackThrustId = 0;
	RollFootThrustId = 0;
}

void UknightGameplayAbility_BoostDash::SpawnGhostStep()
{
	if (!bSpawnGhostTrail || !IsActive())
	{
		return;
	}
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	if (!Character)
	{
		return;
	}
	const UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	const bool bTwoHanded = ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Stance_TwoHanded);
	const FLinearColor GhostColor = bTwoHanded ? TwoHandedGhostColor : OneHandedGhostColor;
	AknightGhostTrailActor::SpawnGhostFromCharacter(Character, GhostMaterial, GhostColor, GhostLifetime, GhostInitialOpacity);
}

void UknightGameplayAbility_BoostDash::StopGhostTrail()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(GhostTrailTimer);
	}
}

void UknightGameplayAbility_BoostDash::OnInvulnerabilityEnded()
{
	RemoveInvulnerability();
}

void UknightGameplayAbility_BoostDash::RemoveInvulnerability()
{
	if (bInvulnerableApplied)
	{
		bInvulnerableApplied = false;
		if (UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo())
		{
			ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Invulnerable);
		}
	}
}

void UknightGameplayAbility_BoostDash::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	RemoveInvulnerability();
	ReleaseRecoveryState();
	StopRollThrust();
	StopGhostTrail();
	if (RollEvadedHandle.IsValid())
	{
		OnAnyRollEvaded.Remove(RollEvadedHandle);
		RollEvadedHandle.Reset();
	}

	// 이동이 끝나기 전에 끊긴 대시(피격 등)도 쿨타임은 건다. 비용 부족 등으로 시작도 못 했으면 걸지 않는다.
	StartCooldown();

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);

	// 엔진 EndAbility가 이 어빌리티의 타이머를 모두 지운다. 회피 테두리가 남아 있으면 사라지는 타이머를 다시 건다.
	if (!EvadeFlashMeshes.IsEmpty())
	{
		if (UWorld* const World = GetWorld())
		{
			World->GetTimerManager().SetTimer(EvadeFlashTimer, this, &ThisClass::UpdateEvadeFlash, 1.f / 60.f, true);
		}
	}
}
