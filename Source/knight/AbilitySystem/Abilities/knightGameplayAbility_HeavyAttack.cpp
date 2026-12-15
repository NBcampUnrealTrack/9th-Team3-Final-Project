#include "AbilitySystem/Abilities/knightGameplayAbility_HeavyAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_StanceSwitch.h"

#include "Character/knightStatusFeedbackComponent.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "AbilitySystem/Attributes/knightAttributeSet.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_WaitDelay.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "Abilities/Tasks/AbilityTask_WaitInputRelease.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/knightAnimNotifyState_MeleeTrace.h"
#include "Camera/knightPlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Combat/knightCombatLibrary.h"
#include "Combat/knightGroggyFeedbackComponent.h"
#include "Combat/knightTargetLockComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Volume.h"
#include "WaterBodyActor.h"
#include "GenericTeamAgentInterface.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/ForceFeedbackEffect.h"
#include "GameFramework/PlayerController.h"
#include "KnightCombatHaptics.h"
#include "Kismet/GameplayStatics.h"
#include "Environment/knightWaterRippleSubsystem.h"
#include "Materials/MaterialInterface.h"
#include "Input/knightInputBufferComponent.h"
#include "MotionWarpingComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "System/knightGameplayTags.h"
#include "knight.h"

namespace
{
	// 락온 상태가 아닐 때 공격하면 화면 중앙(카메라/컨트롤러 수평 방향)을 바라보게 한다.
	// 락온 중이면 락온 대상 쪽을 바로 본다. 차지 중에는 몸이 계속 돌지 않으므로(UknightMovementComponent::bTurnWhileCharging)
	// 차지 시작·해방 두 순간에 여기서 방향을 맞추고, 그 사이에는 이 방향이 유지된다.
	void FaceScreenCenterForHeavyAttack(ACharacter* Character, const UAbilitySystemComponent* ASC)
	{
		if (!Character)
		{
			return;
		}
		if (ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_LockedOn))
		{
			FVector TargetLocation;
			const UknightTargetLockComponent* const TargetLock = Character->FindComponentByClass<UknightTargetLockComponent>();
			if (TargetLock && TargetLock->GetLockedTargetLocation(TargetLocation))
			{
				const FVector ToTarget = (TargetLocation - Character->GetActorLocation()).GetSafeNormal2D();
				if (!ToTarget.IsNearlyZero())
				{
					Character->SetActorRotation(FRotator(0.f, ToTarget.Rotation().Yaw, 0.f));
				}
			}
			return;
		}
		if (const AController* const Controller = Character->GetController())
		{
			Character->SetActorRotation(FRotator(0.f, Controller->GetControlRotation().Yaw, 0.f));
		}
	}
}

UknightGameplayAbility_HeavyAttack::UknightGameplayAbility_HeavyAttack(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	ActivationPolicy = EknightAbilityActivationPolicy::OnInputTriggered;
	// Independent while deciding, so the heavy step it starts is not blocked by this ability itself.
	ActivationGroup = EknightAbilityActivationGroup::Independent;
	SetAssetTags(FGameplayTagContainer(knightGameplayTags::Ability_Attack_Charge));
	// 착지하고 잠깐(착지 후딜레이)은 나가지 않는다.
	bBlockedDuringLandingDelay = true;
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Dead);
	ActivationBlockedTags.AddTag(knightGameplayTags::State_HitReact);
	// 수리 중·점프(공중) 중에는 차지가 나가지 않는다. 그때 누른 키로 수리가 끝나거나 착지한 뒤에 차지를 시작하지도 않는다.
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Repairing);
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Airborne);
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Overheated);
	NoRetryPressTags.AddTag(knightGameplayTags::State_Repairing);
	NoRetryPressTags.AddTag(knightGameplayTags::State_Airborne);
	NoRetryPressTags.AddTag(knightGameplayTags::State_Overheated);
	// 다른 테마(⑤) 기본 배율: 양손 어둠 검신 입자는 칼에 맞게 조금 키우되 수는 줄인다(많으면 눈이 아프다).
	// 한손(검신·덧붙는 번개 에셋은 BP에서 고른다): 검신 연기는 조금 줄이고, 덧붙는 번개는 수·크기를 줄여 손잡이에 붙인다.
	// 발밑 오라는 작게 시작해 풀차지에 제 크기가 된다.
	OneHandedAltChargeTheme.SwordParamScale = { { TEXT("Spawn Count_Smoke"), 0.6f }, { TEXT("Size_Smoke"), 0.8f } };
	OneHandedAltChargeTheme.FullChargeExtraParamScale = {
		{ TEXT("SpawnRate_Lightning"), 0.6f }, { TEXT("Size_Lightning"), 0.8f }, { TEXT("Spawn Count_Scifi"), 0.5f } };
	OneHandedAltChargeTheme.AuraParamScale = { { TEXT("Radius"), 0.7f }, { TEXT("Size_Ember"), 1.05f }, { TEXT("Size_Ember2"), 1.05f } };
	OneHandedAltChargeTheme.AuraGrowScale = FVector2D(0.4f, 1.f);
	TwoHandedAltChargeTheme.SwordParamScale = {
		{ TEXT("Sprite Size"), 1.6f }, { TEXT("Size_Spark"), 1.4f }, { TEXT("Spawn Count"), 0.5f }, { TEXT("Spawn Count_Spark"), 0.6f } };
	// 양손: 검신에서 불꽃이 튀는 것은 풀차지부터, 풀차지 뒤에는 입자가 계속 많다.
	TwoHandedAltChargeTheme.FullChargeOnlySwordParams = { TEXT("Spawn Count_Spark") };
	TwoHandedAltChargeTheme.FullChargeSpawnBoost = 1.f;
	// 한손: 푸른 검신은 처음부터, 덧붙는 번개(FullChargeExtra)는 차지 60%부터.
	OneHandedAltChargeTheme.FullChargeExtraStartCharge = 0.5f;
	// 양손: 어둠 검신에 신비(칼끝 번개)가 차지 50%부터 덧붙는다.
	TwoHandedAltChargeTheme.FullChargeExtraStartCharge = 0.5f;
	TwoHandedAltChargeTheme.bFullChargeExtraOnBlade = true;
	TwoHandedAltChargeTheme.FullChargeExtraBladeOffset = -30.f;
	// 풀차지 순간 터지는 노란 불꽃은 수·크기를 줄여서 낸다(많으면 눈이 아프다).
	FullChargeBurstParamScale = { { TEXT("Spawn Count_Spark"), 0.4f }, { TEXT("Size_Spark"), 0.7f }, { TEXT("Size_Flare"), 0.7f } };
	LoopHitParams.MotionValue = 15.f;
	LoopHitParams.PoiseDamage = 5.f;
	// 80/40 → 55/25(짧게 누르면 강공격 1~2타 수준). 풀차지는 FullChargeMotionValue·FullChargePoiseDamage(120/60).
	ReleaseHitParams.MotionValue = 55.f;
	ReleaseHitParams.PoiseDamage = 25.f;
	// 차지를 시작할 때 쓰는 행동 에너지. 탭 강공격 콤보는 각 강공격 단계(일반 공격 BP)의 값을 쓴다. 임시값.
	// 시작 비용 20 → 0. 대신 모으는 동안 ChargeStaminaCost, 해방할 때 ReleaseStaminaCost를 쓴다.
	StaminaCost = 0.f;
	// 해방 모션 중 다시 차지(CanActivateAbility 설명 참고). 해방 중 누르고 있으면 캔슬 창이 열릴 때까지 다시 시도한다.
	bRetriggerInstancedAbility = true;
	bRetryPressWhileHeld = true;
}

bool UknightGameplayAbility_HeavyAttack::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	// 실행 중(다시 발동 시도): 해방 모션의 캔슬 창에서만. 캔슬 창 처음 후딜(퀵스텝만 되는 시간)에 공격을 막는 설정이면 그동안도 막는다.
	if (IsActive())
	{
		const UknightAbilitySystemComponent* const KnightASC = GetKnightAbilitySystemComponentFromActorInfo();
		if (Phase != EPhase::Releasing || !KnightASC || !KnightASC->HasMatchingGameplayTag(knightGameplayTags::Window_Cancel)
			|| KnightASC->IsAttackRecoveryBlockingAttacks())
		{
			return false;
		}
	}
	return Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags);
}

bool UknightGameplayAbility_HeavyAttack::HasEnoughBoostToCharge(const UAbilitySystemComponent* ASC) const
{
	const float ChargeTotalCost = ChargeStaminaCost + ReleaseStaminaCost;
	const FGameplayAttribute Gauge = UknightAttributeSet::GetBoostGaugeAttribute();
	if (ChargeTotalCost <= 0.f || !ASC || !ASC->HasAttributeSetForAttribute(Gauge))
	{
		return true;
	}
	const float Stamina = ASC->GetNumericAttribute(Gauge);
	return bRequireFullStaminaCost ? Stamina >= ChargeTotalCost : Stamina > 0.f;
}

bool UknightGameplayAbility_HeavyAttack::CheckCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CheckCost(Handle, ActorInfo, OptionalRelevantTags))
	{
		return false;
	}
	const UAbilitySystemComponent* const ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	if (!HasEnoughBoostToCharge(ASC))
	{
		if (OptionalRelevantTags)
		{
			OptionalRelevantTags->AddTag(knightGameplayTags::Ability_ActivateFail_Cost);
		}
		return false;
	}
	return true;
}

bool UknightGameplayAbility_HeavyAttack::IsPressRetryBlocked(const UAbilitySystemComponent& ASC) const
{
	return Super::IsPressRetryBlocked(ASC) || !HasEnoughBoostToCharge(&ASC);
}

void UknightGameplayAbility_HeavyAttack::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	Phase = EPhase::Deciding;
	bReleased = false;
	ReleaseRateScale = 1.f;

	// 누르자마자 차지: 떼기 감시보다 먼저 차지를 시작해야, 이미 뗀 채 발동돼도 탭 콤보가 아니라 해방으로 간다.
	if (bChargeOnPress)
	{
		OnHoldThreshold();
		if (!IsActive())
		{
			return;
		}
	}

	UAbilityTask_WaitInputRelease* const Release = UAbilityTask_WaitInputRelease::WaitInputRelease(this, true);
	Release->OnRelease.AddDynamic(this, &ThisClass::OnReleased);
	Release->ReadyForActivation();

	if (!bChargeOnPress)
	{
		UAbilityTask_WaitDelay* const Hold = UAbilityTask_WaitDelay::WaitDelay(this, HoldThreshold);
		Hold->OnFinish.AddDynamic(this, &ThisClass::OnHoldThreshold);
		Hold->ReadyForActivation();
	}
}

void UknightGameplayAbility_HeavyAttack::OnReleased(float TimeHeld)
{
	bReleased = true;
	if (Phase == EPhase::Deciding)
	{
		// Tap: heavy combo step, retried for a short while if the current swing cannot be replaced yet.
		Phase = EPhase::TapBuffer;
		const UWorld* const World = GetWorld();
		TapDeadline = (World ? World->GetTimeSeconds() : 0.0) + TapBufferTime;
		TryHeavyStep();
	}
	else if (Phase == EPhase::WaitingCharge)
	{
		if (bChargeOnPress)
		{
			// 누르자마자 차지: 앞 공격 때문에 아직 못 모았으면 TapBufferTime 동안 더 보고(TryStartChargeWhileHeld),
			// 모을 수 있게 되는 순간 바로 가장 약한 해방을 한다.
			const UWorld* const World = GetWorld();
			TapDeadline = (World ? World->GetTimeSeconds() : 0.0) + TapBufferTime;
			return;
		}
		// 차지를 기다리다 떼면 아무것도 하지 않는다(예전에 HoldThreshold에서 차지를 못 시작했을 때와 같다).
		Finish(false);
	}
	else if (Phase == EPhase::Charging)
	{
		// Input may be processed before timers on the frame the charge becomes full.
		UpdateChargeHaptics();
		StopChargeEffects();
		// 마지막 틱 뒤에 모은 몫까지 쓰고 모으기 소모를 멈춘 뒤, 해방(돌진) 비용을 쓴다. 모자라도 쓴다(가불).
		TickChargeStamina();
		Phase = EPhase::Releasing;
		UWorld* const World = GetWorld();
		if (World)
		{
			World->GetTimerManager().ClearTimer(ChargeStaminaTimer);
		}
		ApplyStaminaCost(ReleaseStaminaCost);

		// 해방부터는 일반 공격과 같은 캔슬 규칙을 받는다(교체 가능 배타 그룹, 클래스 설명 참고).
		// 모으는 동안 막아 둔 다른 공격도 풀어서, 다음 공격은 그룹 규칙(캔슬 창부터)대로 나간다.
		ChangeActivationGroupWhileActive(EknightAbilityActivationGroup::Exclusive_Replaceable);
		if (bAttackBlockApplied)
		{
			bAttackBlockApplied = false;
			if (UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo())
			{
				ASC->UnBlockAbilitiesWithTags(FGameplayTagContainer(knightGameplayTags::Ability_Attack));
			}
		}
		if (const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo()); Character && World)
		{
			ReleaseMovePress.Reset(*Character);
			World->GetTimerManager().SetTimer(ReleaseMoveCancelTimer, this, &ThisClass::CheckReleaseMoveCancel, 0.02f, true);
		}

		const double Held = (World ? World->GetTimeSeconds() : ChargeStartTime) - ChargeStartTime;
		const float FullChargeTime = GetStanceMaxChargeTime();
		const float Alpha = FMath::Clamp(static_cast<float>(Held) / FullChargeTime, 0.f, 1.f);
		LastReleaseChargeAlpha = Alpha;
		// (2026-11-03) 카메라 킥도 차지량을 따른다(GetCameraKickScale이 LastReleaseChargeAlpha를 읽는다).
		// 풀차지 값(FullCharge*)이 있으면 ReleaseHitParams 값에서 그 값까지, 없으면 MaxChargeMultiplier배까지 오른다.
		const float MotionScale = FMath::Lerp(1.f, FullChargeMotionValue > 0.f && ReleaseHitParams.MotionValue > 0.f
			? FullChargeMotionValue / ReleaseHitParams.MotionValue : MaxChargeMultiplier, Alpha);
		const float PoiseScale = FMath::Lerp(1.f, FullChargePoiseDamage > 0.f && ReleaseHitParams.PoiseDamage > 0.f
			? FullChargePoiseDamage / ReleaseHitParams.PoiseDamage : MaxChargeMultiplier, Alpha);
		// (2026-10-20) 스탠스 보정(한손/양손)을 먼저 곱하고 차지 배율을 곱한다.
		ActiveHitParams = GetStanceScaledHitParams(ReleaseHitParams);
		ActiveHitParams.MotionValue *= MotionScale;
		ActiveHitParams.PoiseDamage *= PoiseScale;
		// (2026-11-03) 역경직도 차지량에 따라 ReleaseHitParams 값에서 FullChargeHitStopDuration까지 오른다(0이면 그대로).
		if (FullChargeHitStopDuration > 0.f)
		{
			ActiveHitParams.HitStopDuration = FMath::Lerp(ReleaseHitParams.HitStopDuration, FullChargeHitStopDuration, Alpha);
		}
		UE_LOG(LogknightAbility, Log, TEXT("%s: released after %.2fs charge (full at %.2fs), MV x%.2f (%.0f), poise x%.2f (%.0f), hit stop %.2fs, stamina %.1f + %.1f"),
			*GetName(), Held, FullChargeTime, MotionScale, ActiveHitParams.MotionValue, PoiseScale, ActiveHitParams.PoiseDamage, ActiveHitParams.HitStopDuration, ChargeStaminaSpent, ReleaseStaminaCost);
		ActiveReleaseMontage = PickReleaseMontage();
		if (ActiveReleaseMontage)
		{
			AActor* const Avatar = GetAvatarActorFromActorInfo();
			FaceScreenCenterForHeavyAttack(Cast<ACharacter>(Avatar), GetAbilitySystemComponentFromActorInfo());
			// 차지량에 따라 해방 모션이 빨라지고(풀차지 FullChargeReleaseRate배), 락온 중이면 돌진 거리도 는다.
			ReleaseRateScale = FMath::Lerp(1.f, FullChargeReleaseRate, Alpha);
			const UAbilitySystemComponent* const OwnerASC = GetAbilitySystemComponentFromActorInfo();
			const bool bLockedOn = OwnerASC && OwnerASC->HasMatchingGameplayTag(knightGameplayTags::State_LockedOn);
			const float WarpDistance = bLockedOn ? FMath::Lerp(MaxWarpDistance, FMath::Max(MaxWarpDistance, LockOnFullChargeWarpDistance), Alpha)
				: MaxWarpDistance;
			FVector WarpLocation;
			FRotator WarpRotation;
			float WarpTravel = 0.f;
			const bool bWarp = UknightCombatLibrary::SetAttackWarpTarget(Avatar, WarpTargetName, WarpDistance,
				WarpStopDistance, bUseSoftTarget, SoftTargetRange, SoftTargetAngle)
				&& UknightCombatLibrary::ComputeAttackWarp(Avatar, WarpDistance, WarpStopDistance,
					bUseSoftTarget, SoftTargetRange, SoftTargetAngle, WarpLocation, WarpRotation, WarpTravel);
			PlayMontage(ActiveReleaseMontage, TEXT("ChargeRelease"), false);
			if (bStopReleaseAtBodies)
			{
				BindReleaseBodyStop();
			}
			// ③ 해방 휘두르기 동안 칼날에 스탠스 테마 궤적(판정이 끝나면 꺼짐). 첫 타격 이펙트는 OnMeleeHitEvent.
			if (bPlayChargeEffects)
			{
				StartReleaseThemeFx();
			}
			// 락온이 아니면 차지량에 따라 돌진 거리를 바꾼다: 해방 모션의 루트 이동을 원하는 거리만큼 늘이거나 줄인다.
			if (!bLockedOn && UnlockedReleaseFullChargeTravel > 0.f)
			{
				if (ACharacter* const Character = Cast<ACharacter>(Avatar))
				{
					const float NaturalTravel = ActiveReleaseMontage->ExtractRootMotionFromTrackRange(
						0.f, ActiveReleaseMontage->GetPlayLength(), FAnimExtractContext()).GetTranslation().Size2D();
					if (NaturalTravel > 1.f)
					{
						float Travel = FMath::Lerp(UnlockedReleaseMinTravel, UnlockedReleaseFullChargeTravel, Alpha);
						// 몬스터 몸은 플레이어를 막지 않아서(밀어내기 컴포넌트가 천천히 밀어냄) 그대로 가면 몸 안으로 들어갔다가 공격 뒤에 빠져나온다.
						// 정면으로 캡슐을 쓸어 적 몸까지 거리를 재고, 그 앞(ReleaseBodyStopGap)에서 멈추게 이동을 줄인다.
						const float BodyDistance = FindUnlockedReleaseBodyDistance(Character, Travel);
						if (BodyDistance < Travel)
						{
							const float Stopped = FMath::Max(0.f, BodyDistance - ReleaseBodyStopGap);
							UE_LOG(LogknightAbility, Log, TEXT("%s: unlocked release stops at an enemy body %.0f cm ahead (travel %.0f -> %.0f)."),
								*GetName(), BodyDistance, Travel, Stopped);
							Travel = Stopped;
						}
						Character->SetAnimRootMotionTranslationScale(Travel / NaturalTravel);
						bReleaseRootMotionScaled = true;
						UE_LOG(LogknightAbility, Log, TEXT("%s: unlocked release travel %.0f (animation %.0f, scale %.2f)"),
							*GetName(), Travel, NaturalTravel, Travel / NaturalTravel);
					}
				}
			}
			// 중간 이상 모았으면(ReleaseSuperArmorMinCharge) 돌진~내려찍기 동안 작은 피격 경직 없이 밀고 들어간다.
			bReleaseWasArmored = false;
			if (Alpha >= ReleaseSuperArmorMinCharge)
			{
				StartReleaseSuperArmor();
			}
			// 공격 전체에 잔상: 해방 시작부터 휘두르기 판정이 끝날 때까지 남긴다(락온·돌진과 상관없이).
			// 기계식 타이밍으로 실제 휘두르는 시각이 늦어지므로 시간이 아니라 몽타주 재생 위치(판정 끝)로 멈춘다(지면 균열과 같은 방식).
			if (bReleaseGhostTrail && bReleaseGhostTrailWholeSwing && Avatar)
			{
				float SwingEnd = 0.f;
				for (const FAnimNotifyEvent& Event : ActiveReleaseMontage->Notifies)
				{
					if (Event.NotifyStateClass && Event.NotifyStateClass->IsA<UknightAnimNotifyState_MeleeTrace>())
					{
						SwingEnd = FMath::Max(SwingEnd, Event.GetEndTriggerTime());
					}
				}
				if (SwingEnd > 0.f)
				{
					FknightGhostTrailSettings WholeSwingSettings = ReleaseGhostTrailSettings;
					// 대상 가까이 가도 끊지 않는다(남은 거리 검사가 늘 거짓이 되게).
					WholeSwingSettings.InRangeDistance = -1.f;
					const TWeakObjectPtr<ThisClass> WeakThis(this);
					// 시간은 넉넉히(몽타주 길이) 주고, 실제로는 판정 끝 위치를 지나면 멈춘다.
					AknightGhostTrailActor::StartGhostTrailForAbility(this, WholeSwingSettings, ActiveReleaseMontage->GetPlayLength(),
						Avatar->GetActorLocation(), [WeakThis, SwingEnd]()
						{
							const ThisClass* const Self = WeakThis.Get();
							const ACharacter* const Character = Self ? Cast<ACharacter>(Self->GetAvatarActorFromActorInfo()) : nullptr;
							const UAnimInstance* const Anim = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
							return Anim && Anim->Montage_IsPlaying(Self->ActiveReleaseMontage)
								&& Anim->Montage_GetPosition(Self->ActiveReleaseMontage) >= SwingEnd;
						});
				}
			}
			if (bWarp && Avatar)
			{
				// 발사 몽타주와 같은 배속(행동 속도 x 해방 배속)을 넘겨야 돌진이 모션과 같이 끝난다.
				const float Rate = GetAttackSpeed() * ReleaseRateScale;
				// 먼 돌진이 순간 이동처럼 보이지 않게 거리만큼 시간을 늘린다(최소 0.25초, 휘두르기 직전까지만).
				const float LungeTime = FMath::Max(0.25f, WarpTravel / FMath::Max(ReleaseLungeSpeed, 1.f));
				TFunction<bool(FVector&)> TrackTarget;
				if (bTrackTargetDuringLunge)
				{
					// 약간의 유도: 돌진하는 동안 대상의 지금 위치 앞으로 목표를 옮긴다.
					// 돌진을 시작한 자리에서 WarpDistance 밖으로는 가지 않는다(UknightGameplayAbility_MeleeAttack::UpdateTrackedWarpTarget과 같은 규칙).
					const FVector LungeStart = Avatar->GetActorLocation();
					TrackTarget = [WeakThis = TWeakObjectPtr<ThisClass>(this), LungeStart, WarpDistance](FVector& OutLocation)
					{
						ThisClass* const Self = WeakThis.Get();
						AActor* const Owner = Self ? Self->GetAvatarActorFromActorInfo() : nullptr;
						FRotator Rotation;
						float Travel = 0.f;
						if (!Owner || !UknightCombatLibrary::ComputeAttackWarp(Owner, WarpDistance + 10000.f, Self->WarpStopDistance,
							Self->bUseSoftTarget, Self->SoftTargetRange, Self->SoftTargetAngle, OutLocation, Rotation, Travel))
						{
							return false;
						}
						FVector FromStart = OutLocation - LungeStart;
						FromStart.Z = 0.f;
						if (FromStart.Size() > WarpDistance)
						{
							const FVector Clamped = LungeStart + FromStart.GetSafeNormal() * WarpDistance;
							OutLocation = FVector(Clamped.X, Clamped.Y, OutLocation.Z);
						}
						// 몽타주의 워프 구간(몸 돌리기)도 같은 지점을 보게 한다.
						if (UMotionWarpingComponent* const MotionWarping = Owner->FindComponentByClass<UMotionWarpingComponent>())
						{
							MotionWarping->AddOrUpdateWarpTargetFromLocationAndRotation(Self->WarpTargetName, OutLocation, Rotation);
						}
						return true;
					};
				}
				UknightCombatLibrary::StartAttackLunge(this, ActiveReleaseMontage, Rate, WarpLocation, WarpTravel, LungeTime, 20.f, MoveTemp(TrackTarget),
					bStopReleaseAtBodies ? WarpStopDistance : -1.f);

				// 돌진 잔상: 실제로 움직이는 동안(돌진 시작 ~ 휘두르기 직전)만 남긴다. 그 전 준비 동작에는 남기지 않는다.
				// 시작·길이는 StartAttackLunge와 같은 계산(워프 구간 끝에 도착하도록 LungeTime만큼).
				const float WindowSeconds = UknightCombatLibrary::GetWarpWindowEnd(ActiveReleaseMontage) / FMath::Max(Rate, 0.01f);
				if (bReleaseGhostTrail && !bReleaseGhostTrailWholeSwing && World && WindowSeconds > 0.f)
				{
					const float LungeDuration = FMath::Clamp(WindowSeconds, 0.05f, LungeTime);
					const float GhostDelay = WindowSeconds - LungeDuration;
					const auto StartGhost = [WeakThis = TWeakObjectPtr<ThisClass>(this), LungeDuration, WarpLocation]()
					{
						if (ThisClass* const Self = WeakThis.Get(); Self && Self->IsActive())
						{
							AknightGhostTrailActor::StartGhostTrailForAbility(Self, Self->ReleaseGhostTrailSettings, LungeDuration, WarpLocation);
						}
					};
					if (GhostDelay > KINDA_SMALL_NUMBER)
					{
						World->GetTimerManager().SetTimer(ReleaseGhostTimer, FTimerDelegate::CreateLambda(StartGhost), GhostDelay, false);
					}
					else
					{
						StartGhost();
					}
				}
			}
			if (bPlayChargeEffects && World)
			{
				// 기갑 타이밍(Windup 감속 + Lock 정지)·히트스탑·슬로모션으로 실제 휘두르기 시각이 늦춰지므로,
				// 단순 시간 타이머 대신 몽타주의 실제 MeleeTrace 구간(예: 0.47s~0.65s) 재생 위치를 추적해 검이 땅을 가르는 순간에 균열을 생성한다.
				ReleaseCrackTargetPosition = ReleaseGroundCrackDelay;
				for (const FAnimNotifyEvent& Event : ActiveReleaseMontage->Notifies)
				{
					if (Event.NotifyStateClass && Event.NotifyStateClass->IsA<UknightAnimNotifyState_MeleeTrace>())
					{
						const float TraceStart = Event.GetTriggerTime();
						const float TraceEnd = Event.GetEndTriggerTime();
						ReleaseCrackTargetPosition = FMath::Lerp(TraceStart, TraceEnd, FMath::Clamp(ReleaseGroundCrackSwingProgress, 0.f, 1.f));
						break;
					}
				}
				World->GetTimerManager().SetTimer(GroundCrackTimer, this, &ThisClass::CheckReleaseGroundCrackTiming, 0.015f, true);
			}
		}
		else
		{
			Finish(false);
		}
	}
}

void UknightGameplayAbility_HeavyAttack::TryHeavyStep()
{
	UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	UWorld* const World = GetWorld();
	if (!ASC || !World || !IsActive())
	{
		return;
	}
	if (HeavyAbilityTag.IsValid() && ASC->TryActivateAbilitiesByTag(FGameplayTagContainer(HeavyAbilityTag)))
	{
		Finish(false);
		return;
	}
	if (World->GetTimeSeconds() >= TapDeadline)
	{
		Finish(false);
		return;
	}
	World->GetTimerManager().SetTimer(TapTimer, this, &ThisClass::TryHeavyStep, 0.05f, false);
}

bool UknightGameplayAbility_HeavyAttack::CanStartCharge() const
{
	const UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC || !ChargeLoopMontage)
	{
		return false;
	}
	// 시작 비용이 없어도 행동 에너지가 0보다 많아야 모으기 시작한다(0 이하면 행동 불가, 다른 행동과 같은 규칙).
	if (!HasEnoughBoostToCharge(ASC))
	{
		return false;
	}
	// 공격 후딜은 퀵스텝만 끊는다 → 그때는 캔슬 창이어도 차지를 시작하지 않는다(아래에서 실행 중인 공격에 걸림).
	// 후딜에 다음 공격을 허용하면(ASC bAttacksCancelAttackRecovery) 차지도 시작할 수 있다.
	const UknightAbilitySystemComponent* const KnightASC = GetKnightAbilitySystemComponentFromActorInfo();
	if (ASC->HasMatchingGameplayTag(knightGameplayTags::Window_Cancel) && !(KnightASC && KnightASC->IsAttackRecoveryBlockingAttacks()))
	{
		return true;
	}
	FGameplayTagContainer Busy;
	Busy.AddTag(knightGameplayTags::Ability_Guard);
	Busy.AddTag(knightGameplayTags::Ability_Boost_Dash);
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		if (!Spec.IsActive() || !Spec.Ability || Spec.Ability == GetClass()->GetDefaultObject())
		{
			continue;
		}
		const FGameplayTagContainer& Tags = Spec.Ability->GetAssetTags();
		const bool bAttack = Tags.HasTag(knightGameplayTags::Ability_Attack) && !Tags.HasTagExact(knightGameplayTags::Ability_Attack_Charge);
		if (bAttack || Tags.HasAny(Busy))
		{
			return false;
		}
	}
	return true;
}

float UknightGameplayAbility_HeavyAttack::GetStanceMaxChargeTime() const
{
	const UknightAbilitySystemComponent* const ASC = GetKnightAbilitySystemComponentFromActorInfo();
	const float SpeedScale = bScaleChargeTimeByStance && ASC ? ASC->GetStanceModifiers().AttackSpeedScale : 1.f;
	return MaxChargeTime / FMath::Max(SpeedScale, 0.1f);
}

void UknightGameplayAbility_HeavyAttack::OnHoldThreshold()
{
	if (Phase != EPhase::Deciding || bReleased)
	{
		return;
	}
	if (CanStartCharge())
	{
		StartCharge();
		return;
	}
	// 앞 공격이 아직 캔슬 창 전이면 바로 버리지 않고, 누르고 있는 동안 ChargeWaitTime까지 다시 본다.
	UWorld* const World = GetWorld();
	if (ChargeWaitTime <= 0.f || !World)
	{
		Finish(false);
		return;
	}
	Phase = EPhase::WaitingCharge;
	ChargeWaitStartTime = World->GetTimeSeconds();
	World->GetTimerManager().SetTimer(ChargeWaitTimer, this, &ThisClass::TryStartChargeWhileHeld, 0.05f, false);
}

void UknightGameplayAbility_HeavyAttack::TryStartChargeWhileHeld()
{
	UWorld* const World = GetWorld();
	const UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	if (!World || !ASC || !IsActive() || Phase != EPhase::WaitingCharge)
	{
		return;
	}
	// 맞거나 죽으면(발동을 막는 태그) 그만둔다. 맞을 때는 보통 피격 어빌리티가 이 어빌리티를 먼저 끊는다.
	if (ASC->HasAnyMatchingGameplayTags(ActivationBlockedTags))
	{
		Finish(false);
		return;
	}
	if (!HasEnoughBoostToCharge(ASC))
	{
		Finish(false);
		return;
	}
	const double Waited = World->GetTimeSeconds() - ChargeWaitStartTime;
	if (CanStartCharge())
	{
		// 다음 플레이 로그에서 '기다렸다가 시작한 차지'를 셀 수 있게 남긴다.
		UE_LOG(LogknightAbility, Log, TEXT("%s: charge started after waiting %.2fs while held"), *GetName(), Waited);
		StartCharge();
		// 누르자마자 차지에서 기다리는 동안 이미 뗐으면 모으지 않고 바로 해방한다.
		if (bReleased && Phase == EPhase::Charging)
		{
			OnReleased(0.f);
		}
		return;
	}
	if (bReleased && World->GetTimeSeconds() >= TapDeadline)
	{
		UE_LOG(LogknightAbility, Log, TEXT("%s: released while waiting, gave up after %.2fs"), *GetName(), Waited);
		Finish(false);
		return;
	}
	if (Waited >= ChargeWaitTime)
	{
		UE_LOG(LogknightAbility, Log, TEXT("%s: charge wait timed out after %.2fs"), *GetName(), Waited);
		Finish(false);
		return;
	}
	World->GetTimerManager().SetTimer(ChargeWaitTimer, this, &ThisClass::TryStartChargeWhileHeld, 0.05f, false);
}

AknightPlayerCameraManager* UknightGameplayAbility_HeavyAttack::GetLocalCameraManager() const
{
	const APawn* const Pawn = Cast<APawn>(GetAvatarActorFromActorInfo());
	if (!Pawn || UknightCombatLibrary::IsShowcaseActor(Pawn))
	{
		return nullptr;
	}
	const APlayerController* const PC = Pawn->GetController<APlayerController>();
	return (PC && PC->IsLocalPlayerController()) ? Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager) : nullptr;
}

void UknightGameplayAbility_HeavyAttack::StartCharge()
{
	UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC)
	{
		Finish(true);
		return;
	}
	// 차지를 시작할 때 비용(행동 에너지 StaminaCost)을 낸다. 탭으로 끝나면 이 어빌리티는 비용을 내지 않는다.
	if (!CommitAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo()))
	{
		Finish(true);
		return;
	}
	Phase = EPhase::Charging;
	bMidChargePulseSent = false;
	if (!bReleased)
	{
		if (AknightPlayerCameraManager* const CameraManager = GetLocalCameraManager())
		{
			CameraManager->SetChargeFocus(0.18f, true);
		}
	}
	// 락온 중이 아니면 화면 중앙(카메라 방향)을 바로 본다(차지는 겨누는 공격이라 일반 공격과 달리 카메라 쪽을 본다).
	FaceScreenCenterForHeavyAttack(Cast<ACharacter>(GetAvatarActorFromActorInfo()), ASC);
	// 차지·해방 도중에는 이동 입력(카메라 기준) 쪽으로 몸이 돌지 않는다. 끝날 때 EndAbility가 푼다.
	SetFacingLocked(true);
	const UWorld* const World = GetWorld();
	ChargeStartTime = World ? World->GetTimeSeconds() : 0.0;
	ActiveHitParams = GetStanceScaledHitParams(LoopHitParams);

	FGameplayTagContainer Interrupt;
	Interrupt.AddTag(knightGameplayTags::Ability_Attack);
	Interrupt.AddTag(knightGameplayTags::Ability_Guard);
	Interrupt.AddTag(knightGameplayTags::Ability_Boost_Dash);
	ASC->CancelAbilities(&Interrupt, nullptr, this);
	FGameplayTagContainer Blocked(knightGameplayTags::Ability_Attack);
	ASC->BlockAbilitiesWithTags(Blocked);
	bAttackBlockApplied = true;
	ASC->AddLooseGameplayTag(knightGameplayTags::State_Charging);
	bChargeStateApplied = true;

	// 모으는 동안 행동 에너지를 조금씩 쓴다(TickChargeStamina).
	ChargeStaminaSpent = 0.f;
	LastChargeStaminaTime = ChargeStartTime;
	if (ChargeStaminaCost > 0.f && GetWorld())
	{
		GetWorld()->GetTimerManager().SetTimer(ChargeStaminaTimer, this, &ThisClass::TickChargeStamina, 0.1f, true);
	}

	UAbilityTask_WaitGameplayEvent* const HitTask = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(this, knightGameplayTags::Event_Melee_Hit, nullptr, false, true);
	HitTask->EventReceived.AddDynamic(this, &ThisClass::OnMeleeHitEvent);
	HitTask->ReadyForActivation();

	if (bPlayChargeEffects)
	{
		StartChargeEffects();
	}
	const APawn* Pawn = Cast<APawn>(GetAvatarActorFromActorInfo());
	APlayerController* PC = Pawn ? Pawn->GetController<APlayerController>() : nullptr;
	if (!bReleased && PC && PC->IsLocalPlayerController() && !UknightCombatLibrary::IsShowcaseActor(Pawn))
	{
		ChargeHapticController = PC;
		UpdateChargeHaptics();
	}
	// (2026-10-28) 차지 유지 루프는 이펙트 설정과 따로 켠다. 시작 소리(몽타주 노티파이)가 잦아들 무렵 이어 받는다.
	if (ChargeLoopSound && GetWorld())
	{
		GetWorld()->GetTimerManager().SetTimer(ChargeLoopSoundTimer, this, &ThisClass::StartChargeLoopSound,
			FMath::Max(ChargeLoopSoundDelay, 0.01f), false);
	}

	if (UAnimMontage* const StartMontage = PickStanceMontage(ChargeStartMontage, OneHandedChargeStartMontage))
	{
		PlayMontage(StartMontage, TEXT("ChargeStart"), false);
	}
	else
	{
		PlayLoop();
	}
}

void UknightGameplayAbility_HeavyAttack::UpdateChargeHaptics()
{
	APlayerController* PC = ChargeHapticController.Get();
	UWorld* World = GetWorld();
	if (!PC || !World || !IsActive() || Phase != EPhase::Charging || PC->GetPawn() != GetAvatarActorFromActorInfo())
	{
		StopChargeHaptics();
		return;
	}

	const float Held = static_cast<float>(World->GetTimeSeconds() - ChargeStartTime);
	const float FullTime = GetStanceMaxChargeTime();
	// In press-to-charge mode even a tap enters Charging. In tap/hold mode the gate was already passed.
	const float HoldGate = bChargeOnPress ? HoldThreshold : 0.f;
	const bool bTwoHanded = UknightGameplayAbility_StanceSwitch::IsTwoHanded(GetAbilitySystemComponentFromActorInfo());
	if (Held >= FMath::Max(FullTime, HoldGate))
	{
		StopChargeHaptics();
		FKnightCombatHaptics::Play(PC, bTwoHanded ? EKnightHapticEvent::ChargeFull2H : EKnightHapticEvent::ChargeFull1H);
		return;
	}
	if (bReleased)
	{
		StopChargeHaptics();
		return;
	}

	float UntilNext = HoldGate - Held;
	if (UntilNext <= 0.f)
	{
		if (!ChargeHoldEffect.IsValid())
		{
			const EKnightHapticEvent Event = bTwoHanded ? EKnightHapticEvent::ChargeHold2H : EKnightHapticEvent::ChargeHold1H;
			ChargeHoldEffect = FKnightCombatHaptics::StartChargeHold(PC, Event, FullTime, Held);
		}
		UntilNext = FullTime - Held;
	}
	World->GetTimerManager().SetTimer(ChargeHapticTimer, this, &ThisClass::UpdateChargeHaptics, UntilNext, false);
}

void UknightGameplayAbility_HeavyAttack::StopChargeHaptics()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ChargeHapticTimer);
	}
	FKnightCombatHaptics::StopChargeHold(ChargeHapticController.Get(), ChargeHoldEffect.Get());
	ChargeHoldEffect.Reset();
	ChargeHapticController.Reset();
}

void UknightGameplayAbility_HeavyAttack::StartChargeEffects()
{
	StopChargeEffects();
	ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	USkeletalMeshComponent* const CharacterMesh = Character ? Character->GetMesh() : nullptr;
	if (!Character || !CharacterMesh)
	{
		return;
	}
	const UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	const bool bTwoHanded = ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Stance_TwoHanded);
	// 이번 차지의 꾸밈(①~⑤)과 테마. 해방(③)도 이 값을 쓴다.
	ActiveChargeFx = ResolveChargeFxFlags();
	ActiveChargeTheme = GetChargeTheme(bTwoHanded, ActiveChargeFx.bAlt);
	// 개발용(모션 전시 맵): 아바타 태그 ShowcaseChargeSword=Fire 면 검신을 그 묶음(NS_Sword_Fire)으로,
	// ShowcaseChargeExtra=Mystic 이면 덧붙는 이펙트를 그 묶음으로 바꾼다(None이면 뺀다). 후보를 나란히 볼 때 쓴다.
	for (const FName& ActorTag : Character->Tags)
	{
		FString TagText = ActorTag.ToString();
		const bool bSwordTag = TagText.RemoveFromStart(TEXT("ShowcaseChargeSword="));
		if (bSwordTag || TagText.RemoveFromStart(TEXT("ShowcaseChargeExtra=")))
		{
			UNiagaraSystem* const Picked = TagText == TEXT("None") ? nullptr : LoadObject<UNiagaraSystem>(nullptr,
				*FString::Printf(TEXT("/Game/SlashTrail_SoftTofu/Niagara/%s/NS_Sword_%s.NS_Sword_%s"), *TagText, *TagText, *TagText));
			if (bSwordTag)
			{
				ActiveChargeTheme.Sword = Picked;
			}
			else
			{
				ActiveChargeTheme.FullChargeExtra = Picked;
			}
		}
	}

	// 몸 오라: ②면 스탠스 테마 오라(거대 기계 크기로 키움), 아니면 발밑 기류.
	// 보스에게 시선이 고정돼 있어도 차징 적용이 확연히 보이도록 오라 기본 크기를 키운다.
	constexpr float ChargeAuraVisibilityBoost = 1.45f;
	if (ActiveChargeFx.bAura && ActiveChargeTheme.Aura)
	{
		// 테마 배율(AuraParamScale)을 넣은 뒤 켠다.
		ActiveChargeAuraFX = UNiagaraFunctionLibrary::SpawnSystemAttached(
			ActiveChargeTheme.Aura, CharacterMesh, NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
			FVector(ChargeThemeAuraScale * ChargeAuraVisibilityBoost), EAttachLocation::SnapToTarget, true, ENCPoolMethod::None, false);
		if (ActiveChargeAuraFX)
		{
			ApplyParamBoosts(ActiveChargeAuraFX, ActiveChargeTheme.Aura, ActiveChargeTheme.AuraParamScale);
			if (ActiveChargeFx.bGrow)
			{
				CacheGrowParams(ActiveChargeTheme.Aura, ActiveChargeTheme.AuraParamScale, AuraGrowParams);
				const float AuraStart = FMath::Max(ActiveChargeTheme.AuraGrowScale.IsNearlyZero() ? ChargeFxAuraScale.X : ActiveChargeTheme.AuraGrowScale.X, 0.65f);
				ApplyGrowParams(ActiveChargeAuraFX, AuraGrowParams, AuraStart, AuraStart, 0.f);
			}
			ActiveChargeAuraFX->Activate(true);
		}
	}
	else
	{
		UNiagaraSystem* AuraAsset = ChargeAuraEffect;
		if (!AuraAsset)
		{
			AuraAsset = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/Knight/Creatures/Shared/Effects/NS_Monster_WindStreak.NS_Monster_WindStreak"));
		}
		if (AuraAsset)
		{
			ActiveChargeAuraFX = UNiagaraFunctionLibrary::SpawnSystemAttached(
				AuraAsset, CharacterMesh, NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
				FVector(ChargeAuraVisibilityBoost), EAttachLocation::SnapToTarget, true, ENCPoolMethod::None, true);
		}
	}
	// 경사·턱에서 땅속에 묻히지 않게 처음부터 바닥에 맞춘다(그 뒤로는 TickChargeFx가 따라간다).
	FitChargeAuraToGround(0.f, true);

	UMeshComponent* const WeaponMesh = FindWeaponMesh();
	// 검신: ⑤면 다른 테마 검신, 아니면 스탠스 기본 검신.
	const bool bThemeSword = ActiveChargeFx.bAlt && ActiveChargeTheme.Sword;
	UNiagaraSystem* SwordAsset = bThemeSword ? ActiveChargeTheme.Sword.Get()
		: (bTwoHanded ? TwoHandedChargeSwordEffect.Get() : OneHandedChargeSwordEffect.Get());
	if (SwordAsset)
	{
		UMeshComponent* const AttachTarget = WeaponMesh ? WeaponMesh : CharacterMesh;
		const FName AttachSocket = WeaponMesh ? NAME_None : FName(TEXT("weapon_r"));
		// 칼날 가운데에 칼날 방향(이펙트 +Z)으로 붙이고 길이를 칼날 길이로 맞춘다(그 스탠스·테마에서 꺼져 있거나 소켓이 없으면 예전처럼 무기 원점).
		FVector BladeCenter = FVector::ZeroVector;
		FRotator BladeRotation = FRotator::ZeroRotator;
		float BladeLength = 0.f;
		const bool bOnBlade = bThemeSword ? ActiveChargeTheme.bSwordOnBlade
			: (bTwoHanded ? bTwoHandedChargeSwordOnBlade : bOneHandedChargeSwordOnBlade);
		if (!bOnBlade || !GetBladeAttach(WeaponMesh, BladeCenter, BladeRotation, BladeLength))
		{
			BladeCenter = FVector::ZeroVector;
			BladeRotation = FRotator::ZeroRotator;
			BladeLength = 0.f;
		}
		ActiveChargeSwordFX = UNiagaraFunctionLibrary::SpawnSystemAttached(
			SwordAsset, AttachTarget, AttachSocket, BladeCenter, BladeRotation,
			EAttachLocation::KeepRelativeOffset, true, false);
		if (ActiveChargeSwordFX)
		{
			// 첫 프레임부터 칼날 길이로 나오게 길이를 넣은 뒤 켠다.
			if (BladeLength > KINDA_SMALL_NUMBER)
			{
				ActiveChargeSwordFX->SetVariableFloat(TEXT("User.SwordLength"), BladeLength * ChargeSwordLengthScale);
			}
			ApplyParamBoosts(ActiveChargeSwordFX, SwordAsset, ActiveChargeTheme.SwordParamScale);
			if (ActiveChargeFx.bGrow)
			{
				CacheGrowParams(SwordAsset, ActiveChargeTheme.SwordParamScale, SwordGrowParams);
				ApplyGrowParams(ActiveChargeSwordFX, SwordGrowParams, ChargeFxSpawnScale.X, ChargeFxSizeScale.X, 0.f);
			}
			// 테마가 정한 차지량(SwordStartCharge)부터 켠다(TickChargeFx). 0이면 바로.
			bChargeSwordPending = ActiveChargeTheme.SwordStartCharge > 0.f;
			ApplySwordFullOnly(false);
			if (!bChargeSwordPending)
			{
				ActiveChargeSwordFX->Activate(true);
			}
		}
	}

	// ④ 팔꿈치·등 열기(모을수록 커짐, TickChargeFx).
	if (ActiveChargeFx.bVents)
	{
		UNiagaraSystem* VentAsset = ChargeVentEffect;
		if (!VentAsset)
		{
			VentAsset = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/Knight/Abilities/Cues/NS_Knight_Thruster.NS_Knight_Thruster"));
		}
		for (const FName Socket : ChargeVentSockets)
		{
			if (VentAsset && !Socket.IsNone() && CharacterMesh->DoesSocketExist(Socket))
			{
				if (UNiagaraComponent* const Vent = UNiagaraFunctionLibrary::SpawnSystemAttached(VentAsset, CharacterMesh, Socket,
					FVector::ZeroVector, FRotator::ZeroRotator, FVector(ChargeVentScale.X), EAttachLocation::SnapToTarget, true, ENCPoolMethod::None))
				{
					ActiveChargeVentFX.Add(Vent);
				}
			}
		}
	}

	if (UWorld* const World = GetWorld())
	{
		// 풀차지 시간은 스탠스 공격 속도를 따른다(GetStanceMaxChargeTime).
		if (const float FullChargeTime = GetStanceMaxChargeTime(); FullChargeTime > 0.f)
		{
			World->GetTimerManager().SetTimer(FullChargeTimer, this, &ThisClass::OnFullChargeReached, FullChargeTime, false);
		}
		FullChargeFlareStart = -1.0;
		const bool bExtraBeforeFull = ActiveChargeTheme.FullChargeExtra && ActiveChargeTheme.FullChargeExtraStartCharge < 1.f;
		if (ActiveChargeFx.bGrow || ActiveChargeFx.bVents || bChargeSwordPending || bExtraBeforeFull || GetLocalCameraManager() != nullptr)
		{
			World->GetTimerManager().SetTimer(ChargeFxTimer, this, &ThisClass::TickChargeFx, 0.05f, true);
		}
	}
}

UknightGameplayAbility_HeavyAttack::FChargeFxFlags UknightGameplayAbility_HeavyAttack::ResolveChargeFxFlags() const
{
	FChargeFxFlags Flags;
	Flags.bGrow = bChargeFxGrow;
	Flags.bAura = bChargeFxThemeAura;
	Flags.bRelease = bChargeFxThemeRelease;
	Flags.bVents = bChargeFxMechVents;
	Flags.bAlt = bChargeFxAltTheme;
	// 개발용(모션 전시 맵): 아바타 태그 ShowcaseChargeFx=135 이면 그 번호만 켠다(0이면 모두 끔).
	if (const AActor* const Avatar = GetAvatarActorFromActorInfo())
	{
		for (const FName& ActorTag : Avatar->Tags)
		{
			FString TagText = ActorTag.ToString();
			if (TagText.RemoveFromStart(TEXT("ShowcaseChargeFx=")))
			{
				Flags.bGrow = TagText.Contains(TEXT("1"));
				Flags.bAura = TagText.Contains(TEXT("2"));
				Flags.bRelease = TagText.Contains(TEXT("3"));
				Flags.bVents = TagText.Contains(TEXT("4"));
				Flags.bAlt = TagText.Contains(TEXT("5"));
				break;
			}
		}
	}
	return Flags;
}

UAnimMontage* UknightGameplayAbility_HeavyAttack::PickStanceMontage(UAnimMontage* const TwoHanded, UAnimMontage* const OneHanded) const
{
	const UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	const bool bOneHanded = !(ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Stance_TwoHanded));
	return bOneHanded && OneHanded ? OneHanded : TwoHanded;
}

UAnimMontage* UknightGameplayAbility_HeavyAttack::PickReleaseMontage() const
{
	const UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	const bool bOneHanded = !(ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Stance_TwoHanded));
	if (bOneHanded)
	{
		// 개발용(모션 전시 맵): 아바타 액터 태그 'ChargeReleaseVariant=N'이면 한손 해방 후보 목록의 N번째. 게임 캐릭터에는 이 태그가 없다.
		if (const AActor* const Avatar = GetAvatarActorFromActorInfo())
		{
			for (const FName& ActorTag : Avatar->Tags)
			{
				FString TagText = ActorTag.ToString();
				if (TagText.RemoveFromStart(TEXT("ChargeReleaseVariant=")))
				{
					const int32 Index = FCString::Atoi(*TagText);
					if (OneHandedChargeReleaseVariants.IsValidIndex(Index) && OneHandedChargeReleaseVariants[Index])
					{
						return OneHandedChargeReleaseVariants[Index];
					}
				}
			}
		}
		if (OneHandedChargeReleaseMontage)
		{
			return OneHandedChargeReleaseMontage;
		}
	}
	return ChargeReleaseMontage;
}

float UknightGameplayAbility_HeavyAttack::FindUnlockedReleaseBodyDistance(const ACharacter* Character, const float MaxDistance) const
{
	const UCapsuleComponent* const Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	UWorld* const World = Character ? Character->GetWorld() : nullptr;
	if (!Capsule || !World || MaxDistance <= 0.f)
	{
		return MaxDistance;
	}
	const FVector Forward = Character->GetActorForwardVector().GetSafeNormal2D();
	const FVector Start = Capsule->GetComponentLocation();
	const FVector End = Start + Forward * MaxDistance;
	// 몬스터 캡슐(Pawn)과 몸 메시(물리 바디) 둘 다 본다. 공격 판정(ApplyAreaMeleeHits)과 같은 종류.
	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_Pawn);
	ObjectParams.AddObjectTypesToQuery(ECC_PhysicsBody);
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(knightHeavyReleaseBodySweep), false, Character);
	TArray<FHitResult> Hits;
	World->SweepMultiByObjectType(Hits, Start, End, Capsule->GetComponentQuat(), ObjectParams,
		FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight()), QueryParams);
	float Nearest = MaxDistance;
	for (const FHitResult& Hit : Hits)
	{
		const AActor* const Target = Hit.GetActor();
		// 적 몸만 멈춘다(동료·소품은 무시).
		if (!Target || FGenericTeamId::GetAttitude(Character, Target) != ETeamAttitude::Hostile)
		{
			continue;
		}
		Nearest = FMath::Min(Nearest, Hit.bStartPenetrating ? 0.f : Hit.Distance);
	}
	return Nearest;
}

FknightChargeFxTheme UknightGameplayAbility_HeavyAttack::GetChargeTheme(const bool bTwoHanded, const bool bAlt) const
{
	FknightChargeFxTheme Theme = bAlt ? (bTwoHanded ? TwoHandedAltChargeTheme : OneHandedAltChargeTheme)
		: (bTwoHanded ? TwoHandedChargeTheme : OneHandedChargeTheme);
	// 비운 칸은 SlashTrail 팩의 같은 테마 묶음으로 채운다(한손 Scifi·양손 Fire, ⑤ 양손 Dark·한손은 그대로 Scifi 번개).
	const FString ThemeName = bAlt ? (bTwoHanded ? TEXT("Dark") : TEXT("Scifi")) : (bTwoHanded ? TEXT("Fire") : TEXT("Scifi"));
	const auto Fill = [&ThemeName](TObjectPtr<UNiagaraSystem>& Slot, const TCHAR* Prefix, const TCHAR* Suffix)
	{
		if (!Slot)
		{
			const FString AssetName = FString::Printf(TEXT("%s%s%s"), Prefix, *ThemeName, Suffix);
			Slot = LoadObject<UNiagaraSystem>(nullptr, *FString::Printf(TEXT("/Game/SlashTrail_SoftTofu/Niagara/%s/%s.%s"), *ThemeName, *AssetName, *AssetName));
		}
	};
	if (bAlt)
	{
		Fill(Theme.Sword, TEXT("NS_Sword_"), TEXT(""));
	}
	Fill(Theme.Aura, TEXT("NS_AuraFX_"), TEXT(""));
	Fill(Theme.ReleaseTrail, TEXT("NS_SlashTrail_"), TEXT("_Loop"));
	Fill(Theme.ReleaseHit, TEXT("NS_Hit_"), TEXT("_Once"));
	return Theme;
}

UMeshComponent* UknightGameplayAbility_HeavyAttack::FindWeaponMesh() const
{
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	if (!Character)
	{
		return nullptr;
	}
	TArray<UMeshComponent*> Meshes;
	Character->GetComponents<UMeshComponent>(Meshes);
	for (UMeshComponent* const Mesh : Meshes)
	{
		if (Mesh != Character->GetMesh() && Mesh->ComponentHasTag(TEXT("Weapon")))
		{
			return Mesh;
		}
	}
	return nullptr;
}

bool UknightGameplayAbility_HeavyAttack::GetBladeAttach(const UMeshComponent* WeaponMesh, FVector& OutCenter, FRotator& OutRotation, float& OutLength) const
{
	if (!WeaponMesh || !WeaponMesh->DoesSocketExist(ChargeSwordStartSocket) || !WeaponMesh->DoesSocketExist(ChargeSwordEndSocket))
	{
		return false;
	}
	const FTransform WeaponTransform = WeaponMesh->GetComponentTransform();
	const FVector BladeStart = WeaponTransform.InverseTransformPosition(WeaponMesh->GetSocketLocation(ChargeSwordStartSocket));
	const FVector BladeEnd = WeaponTransform.InverseTransformPosition(WeaponMesh->GetSocketLocation(ChargeSwordEndSocket));
	OutCenter = (BladeStart + BladeEnd) * 0.5f;
	OutLength = FVector::Distance(BladeStart, BladeEnd);
	OutRotation = FRotationMatrix::MakeFromZ((BladeEnd - BladeStart).GetSafeNormal()).Rotator();
	return OutLength > KINDA_SMALL_NUMBER;
}

void UknightGameplayAbility_HeavyAttack::ApplyParamBoosts(UNiagaraComponent* Fx, const UNiagaraSystem* System, const TMap<FName, float>& Boosts)
{
	if (!Fx || !System || Boosts.IsEmpty())
	{
		return;
	}
	const FNiagaraUserRedirectionParameterStore& Store = System->GetExposedParameters();
	TArray<FNiagaraVariable> Variables;
	Store.GetUserParameters(Variables);
	for (const FNiagaraVariable& Variable : Variables)
	{
		FString Name = Variable.GetName().ToString();
		Name.RemoveFromStart(TEXT("User."));
		const float* const Boost = Boosts.Find(FName(*Name));
		if (!Boost)
		{
			continue;
		}
		const FName SetName(*(TEXT("User.") + Name));
		const FNiagaraTypeDefinition& Type = Variable.GetType();
		if (Type == FNiagaraTypeDefinition::GetFloatDef())
		{
			Fx->SetVariableFloat(SetName, Store.GetParameterValue<float>(Variable) * *Boost);
		}
		else if (Type == FNiagaraTypeDefinition::GetIntDef())
		{
			Fx->SetVariableInt(SetName, FMath::Max(1, FMath::RoundToInt(Store.GetParameterValue<int32>(Variable) * *Boost)));
		}
		else if (Type == FNiagaraTypeDefinition::GetVec2Def())
		{
			const FVector2f Value = Store.GetParameterValue<FVector2f>(Variable) * *Boost;
			Fx->SetVariableVec2(SetName, FVector2D(Value.X, Value.Y));
		}
		else if (Type == FNiagaraTypeDefinition::GetVec3Def())
		{
			const FVector3f Value = Store.GetParameterValue<FVector3f>(Variable) * *Boost;
			Fx->SetVariableVec3(SetName, FVector(Value));
		}
	}
}

void UknightGameplayAbility_HeavyAttack::CacheGrowParams(const UNiagaraSystem* System, const TMap<FName, float>& Boosts, TArray<FGrowParam>& OutParams)
{
	OutParams.Reset();
	if (!System)
	{
		return;
	}
	// 팩 이펙트는 사용자 값 이름이 일정하다(SpawnRate_*, Spawn Count*, Size*, Color, Brightness). 이름으로 역할을 정한다.
	const FNiagaraUserRedirectionParameterStore& Store = System->GetExposedParameters();
	TArray<FNiagaraVariable> Variables;
	Store.GetUserParameters(Variables);
	for (const FNiagaraVariable& Variable : Variables)
	{
		FString Name = Variable.GetName().ToString();
		Name.RemoveFromStart(TEXT("User."));
		FGrowParam Param;
		if (Name.StartsWith(TEXT("SpawnRate")) || Name.StartsWith(TEXT("Spawn Count")) || Name.StartsWith(TEXT("Spawn_Count")))
		{
			Param.Role = 0;
		}
		else if (Name.StartsWith(TEXT("Size")) || Name.StartsWith(TEXT("Sprite Size")) || Name.StartsWith(TEXT("Mesh Scale")))
		{
			Param.Role = 1;
		}
		else if (Name.StartsWith(TEXT("Color")))
		{
			Param.Role = 2;
		}
		else if (Name.Equals(TEXT("Brightness")))
		{
			Param.Role = 3;
		}
		else
		{
			continue;
		}
		Param.Name = FName(*(TEXT("User.") + Name));
		const FNiagaraTypeDefinition& Type = Variable.GetType();
		if (Type == FNiagaraTypeDefinition::GetFloatDef())
		{
			Param.Kind = 0;
			Param.Value.X = Store.GetParameterValue<float>(Variable);
		}
		else if (Type == FNiagaraTypeDefinition::GetIntDef())
		{
			Param.Kind = 1;
			Param.Value.X = static_cast<float>(Store.GetParameterValue<int32>(Variable));
		}
		else if (Type == FNiagaraTypeDefinition::GetVec2Def())
		{
			const FVector2f Value = Store.GetParameterValue<FVector2f>(Variable);
			Param.Kind = 2;
			Param.Value = FVector4f(Value.X, Value.Y, 0.f, 0.f);
		}
		else if (Type == FNiagaraTypeDefinition::GetVec3Def())
		{
			const FVector3f Value = Store.GetParameterValue<FVector3f>(Variable);
			Param.Kind = 3;
			Param.Value = FVector4f(Value.X, Value.Y, Value.Z, 0.f);
		}
		else if (Type == FNiagaraTypeDefinition::GetColorDef())
		{
			const FLinearColor Value = Store.GetParameterValue<FLinearColor>(Variable);
			Param.Kind = 4;
			Param.Value = FVector4f(Value.R, Value.G, Value.B, Value.A);
		}
		else
		{
			continue;
		}
		// 색은 벡터·색만, 밝기는 실수만, 크기는 색이 아닌 것만 쓴다.
		if ((Param.Role == 2 && Param.Kind < 3) || (Param.Role == 3 && Param.Kind != 0) || (Param.Role == 1 && Param.Kind == 4))
		{
			continue;
		}
		// 테마 배율을 곱한 값을 기준으로 커진다(색은 그대로).
		if (const float* const Boost = Boosts.Find(FName(*Name)); Boost && Param.Role != 2)
		{
			Param.Value = FVector4f(Param.Value.X * *Boost, Param.Value.Y * *Boost, Param.Value.Z * *Boost, Param.Value.W);
		}
		OutParams.Add(Param);
	}
}

void UknightGameplayAbility_HeavyAttack::ApplyGrowParams(UNiagaraComponent* Fx, const TArray<FGrowParam>& Params,
	const float SpawnScale, const float SizeScale, const float Whiten)
{
	if (!Fx)
	{
		return;
	}
	for (const FGrowParam& Param : Params)
	{
		const float Scale = Param.Role == 0 ? SpawnScale : (Param.Role == 1 ? SizeScale : 1.f);
		switch (Param.Kind)
		{
		case 0:
			Fx->SetVariableFloat(Param.Name, Param.Role == 3 ? Param.Value.X * (1.f + Whiten * 2.f) : Param.Value.X * Scale);
			break;
		case 1:
			Fx->SetVariableInt(Param.Name, FMath::Max(1, FMath::RoundToInt(Param.Value.X * Scale)));
			break;
		case 2:
			Fx->SetVariableVec2(Param.Name, FVector2D(Param.Value.X * Scale, Param.Value.Y * Scale));
			break;
		case 3:
			if (Param.Role == 1)
			{
				// 크기(예: Mesh Scale) 벡터
				Fx->SetVariableVec3(Param.Name, FVector(Param.Value.X * Scale, Param.Value.Y * Scale, Param.Value.Z * Scale));
				break;
			}
			[[fallthrough]];
		default:
		{
			// 색: 가장 밝은 채널 값의 흰색 쪽으로 Whiten만큼 섞는다(달아오름).
			const float Brightest = FMath::Max3(Param.Value.X, Param.Value.Y, Param.Value.Z);
			const FVector Color(FMath::Lerp(Param.Value.X, Brightest, Whiten), FMath::Lerp(Param.Value.Y, Brightest, Whiten),
				FMath::Lerp(Param.Value.Z, Brightest, Whiten));
			if (Param.Kind == 3)
			{
				Fx->SetVariableVec3(Param.Name, Color);
			}
			else
			{
				Fx->SetVariableLinearColor(Param.Name, FLinearColor(Color.X, Color.Y, Color.Z, Param.Value.W));
			}
			break;
		}
		}
	}
}

void UknightGameplayAbility_HeavyAttack::ApplySwordFullOnly(const bool bFull)
{
	// 풀차지 전에는 테마가 고른 값(FullChargeOnlySwordParams, 예: 불꽃 튀는 수)을 0으로 둔다. 풀차지 뒤에는 ApplyGrowParams 값 그대로.
	if (!ActiveChargeSwordFX || bFull)
	{
		return;
	}
	for (const FName Name : ActiveChargeTheme.FullChargeOnlySwordParams)
	{
		const FName UserName(*(TEXT("User.") + Name.ToString()));
		const FGrowParam* const Param = SwordGrowParams.FindByPredicate([UserName](const FGrowParam& P) { return P.Name == UserName; });
		if (Param && Param->Kind == 1)
		{
			ActiveChargeSwordFX->SetVariableInt(UserName, 0);
		}
		else if (Param && Param->Kind == 0)
		{
			ActiveChargeSwordFX->SetVariableFloat(UserName, 0.f);
		}
	}
}

void UknightGameplayAbility_HeavyAttack::StartChargeExtraFx()
{
	// 테마의 덧붙는 이펙트(FullChargeExtra)를 해방까지 칼에 붙인다. 이미 켜져 있으면 그대로 둔다.
	UMeshComponent* const WeaponMesh = FindWeaponMesh();
	if (ActiveFullChargeExtraFX || !WeaponMesh || !ActiveChargeTheme.FullChargeExtra)
	{
		return;
	}
	FVector BladeCenter;
	FRotator BladeRotation;
	float BladeLength = 0.f;
	const bool bOnBlade = ActiveChargeTheme.bFullChargeExtraOnBlade && GetBladeAttach(WeaponMesh, BladeCenter, BladeRotation, BladeLength);
	if (bOnBlade)
	{
		// 칼날 방향(이펙트 +Z)으로 밀기: 음수면 손잡이 쪽으로 내려온다.
		BladeCenter += BladeRotation.RotateVector(FVector(0.f, 0.f, ActiveChargeTheme.FullChargeExtraBladeOffset));
	}
	ActiveFullChargeExtraFX = UNiagaraFunctionLibrary::SpawnSystemAttached(ActiveChargeTheme.FullChargeExtra, WeaponMesh, NAME_None,
		bOnBlade ? BladeCenter : FVector::ZeroVector, bOnBlade ? BladeRotation : FRotator::ZeroRotator,
		EAttachLocation::KeepRelativeOffset, true, false);
	if (ActiveFullChargeExtraFX)
	{
		if (bOnBlade)
		{
			ActiveFullChargeExtraFX->SetVariableFloat(TEXT("User.SwordLength"), BladeLength * ChargeSwordLengthScale);
		}
		ApplyParamBoosts(ActiveFullChargeExtraFX, ActiveChargeTheme.FullChargeExtra, ActiveChargeTheme.FullChargeExtraParamScale);
		// 풀차지 전에 켜지면 적게 시작해 풀차지까지 늘어난다(TickChargeFx).
		ExtraGrowParams.Reset();
		if (ActiveChargeFx.bGrow && ActiveChargeTheme.FullChargeExtraStartCharge < 1.f)
		{
			CacheGrowParams(ActiveChargeTheme.FullChargeExtra, ActiveChargeTheme.FullChargeExtraParamScale, ExtraGrowParams);
			ApplyGrowParams(ActiveFullChargeExtraFX, ExtraGrowParams, ActiveChargeTheme.FullChargeExtraGrowScale.X, ChargeFxSizeScale.X, 0.f);
		}
		ActiveFullChargeExtraFX->Activate(true);
	}
}

void UknightGameplayAbility_HeavyAttack::FitChargeAuraToGround(const float DeltaTime, const bool bSnap)
{
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	const USkeletalMeshComponent* const CharacterMesh = Character ? Character->GetMesh() : nullptr;
	UWorld* const World = GetWorld();
	if (!ActiveChargeAuraFX || !CharacterMesh || !World)
	{
		return;
	}
	// 발(메시 원점)에서 가운데와 둘레 8곳의 바닥을 위에서 아래로 잰다. 시작은 최대 기울기·올림보다 높게.
	const FVector Feet = CharacterMesh->GetComponentLocation();
	const float Radius = FMath::Max(ChargeAuraGroundProbeRadius, 0.f);
	const float MaxTilt = FMath::DegreesToRadians(FMath::Clamp(ChargeAuraMaxGroundTilt, 0.f, 60.f));
	const float MaxLift = FMath::Max(ChargeAuraMaxGroundLift, 0.f);
	const float Above = Radius * FMath::Tan(MaxTilt) + MaxLift + 50.f;
	const float Below = Radius * FMath::Tan(MaxTilt) + 100.f;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(knightChargeAuraGround), false, Character);
	const FCollisionObjectQueryParams Objects(FCollisionObjectQueryParams::AllStaticObjects);
	// 다리 바닥 맞춤(knightAnimNode_LegPlacement)과 같이 볼륨·물은 바닥으로 치지 않는다.
	const auto TraceFloor = [&](const FVector& Point, FHitResult& OutHit)
	{
		TArray<FHitResult> Hits;
		World->LineTraceMultiByObjectType(Hits, Point + FVector(0.f, 0.f, Above), Point - FVector(0.f, 0.f, Below), Objects, Query);
		for (const FHitResult& Hit : Hits)
		{
			if (!Hit.bStartPenetrating && !Cast<AVolume>(Hit.GetActor()) && !Cast<AWaterBody>(Hit.GetActor()) && Hit.ImpactNormal.Z > UE_KINDA_SMALL_NUMBER)
			{
				OutHit = Hit;
				return true;
			}
		}
		return false;
	};

	// 기울기: 발밑 가운데 바닥의 경사(최대 MaxTilt). 가운데를 못 찾으면 평평하게.
	FVector Up = FVector::UpVector;
	FHitResult CenterHit;
	if (TraceFloor(Feet, CenterHit) && CenterHit.ImpactNormal.Z > 0.f)
	{
		Up = CenterHit.ImpactNormal.GetSafeNormal();
		const float Angle = FMath::Acos(FMath::Clamp(Up.Z, -1.f, 1.f));
		if (Angle > MaxTilt && Angle > KINDA_SMALL_NUMBER)
		{
			Up = FQuat(FVector::CrossProduct(FVector::UpVector, Up).GetSafeNormal(), MaxTilt).RotateVector(FVector::UpVector);
		}
	}
	const FQuat TargetTilt = FQuat::FindBetweenNormals(FVector::UpVector, Up);

	// 올림: 기울인 면보다 높이 솟은 바닥(턱·더 가파른 오르막)만큼 올린다(최대 MaxLift). 둘레 밖으로 떨어지는 곳은 무시.
	float TargetLift = 0.f;
	for (int32 Index = 0; Index < 8; ++Index)
	{
		const float Yaw = Index * UE_TWO_PI / 8.f;
		FHitResult Hit;
		if (TraceFloor(Feet + FVector(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f) * Radius, Hit))
		{
			TargetLift = FMath::Max(TargetLift, static_cast<float>(FVector::DotProduct(Hit.ImpactPoint - Feet, Up)));
		}
	}
	TargetLift = FMath::Min(TargetLift, MaxLift);

	if (bSnap || ChargeAuraGroundFollowSpeed <= 0.f)
	{
		ChargeAuraGroundTilt = TargetTilt;
		ChargeAuraGroundLift = TargetLift;
	}
	else
	{
		const float Alpha = FMath::Clamp(DeltaTime * ChargeAuraGroundFollowSpeed, 0.f, 1.f);
		ChargeAuraGroundTilt = FQuat::Slerp(ChargeAuraGroundTilt, TargetTilt, Alpha).GetNormalized();
		ChargeAuraGroundLift = FMath::Lerp(ChargeAuraGroundLift, TargetLift, Alpha);
	}
	// 오라는 메시에 붙어 있으니 메시 회전에 기울기를 얹고, 기울인 위쪽으로 올린다.
	ActiveChargeAuraFX->SetWorldLocationAndRotation(
		Feet + ChargeAuraGroundTilt.RotateVector(FVector::UpVector) * ChargeAuraGroundLift,
		ChargeAuraGroundTilt * CharacterMesh->GetComponentQuat());
}

void UknightGameplayAbility_HeavyAttack::TickChargeFx()
{
	const UWorld* const World = GetWorld();
	if (!World || Phase != EPhase::Charging)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	const float FullChargeTime = GetStanceMaxChargeTime();
	const float Ratio = FullChargeTime > 0.f ? FMath::Clamp(static_cast<float>(Now - ChargeStartTime) / FullChargeTime, 0.f, 1.f) : 1.f;
	// 몸 오라가 경사·턱에 묻히지 않게 바닥을 따라간다(이 틱은 0.05초마다).
	FitChargeAuraToGround(0.05f, false);
	// 보스를 주시 중에도 차징 진행이 체감되도록 카메라 집중 FOV를 연동하고, 50% 도달 시 짧은 단계 상승 쉐이크를 준다.
	if (AknightPlayerCameraManager* const CameraManager = GetLocalCameraManager())
	{
		CameraManager->SetChargeFocus(FMath::Lerp(0.18f, 1.f, Ratio), true);
		if (!bMidChargePulseSent && Ratio >= 0.5f && Ratio < 0.99f)
		{
			bMidChargePulseSent = true;
			CameraManager->PlayHitShake(0.35f);
		}
	}
	// 검신은 켜지는 차지량(SwordStartCharge)부터 풀차지까지를 0~1로 본다.
	const float SwordStart = FMath::Clamp(ActiveChargeTheme.SwordStartCharge, 0.f, 0.95f);
	const float SwordRatio = FMath::Clamp((Ratio - SwordStart) / (1.f - SwordStart), 0.f, 1.f);
	if (bChargeSwordPending && Ratio >= SwordStart)
	{
		bChargeSwordPending = false;
		if (ActiveChargeSwordFX)
		{
			ActiveChargeSwordFX->Activate(true);
		}
	}
	// 테마의 덧붙는 이펙트(예: 한손 번개)는 정한 차지량부터 켠다. 1이면 풀차지 때(OnFullChargeReached).
	if (ActiveChargeTheme.FullChargeExtraStartCharge < 1.f && Ratio >= ActiveChargeTheme.FullChargeExtraStartCharge)
	{
		StartChargeExtraFx();
	}
	const bool bFull = FullChargeFlareStart >= 0.0;
	// 지수가 1보다 작으면 초반에 빨리 늘고 후반에 천천히 는다.
	const float GrowExponent = FMath::Max(ChargeFxGrowExponent, 0.05f);
	const float SwordAlpha = FMath::Pow(SwordRatio, GrowExponent);
	// 주변 시야에서도 무기 차징 이펙트가 뚜렷하게 읽히도록 생성 수·입자 크기·풀차지 팽창 배율을 보강한다.
	float SpawnScale = FMath::Lerp(ChargeFxSpawnScale.X, ChargeFxSpawnScale.Y, SwordAlpha) * 1.25f;
	float SizeScale = FMath::Lerp(ChargeFxSizeScale.X, ChargeFxSizeScale.Y, SwordAlpha) * 1.38f;
	float Whiten = 0.f;
	float VentScale = FMath::Lerp(ChargeVentScale.X, ChargeVentScale.Y, Ratio);
	if (FullChargeFlareStart >= 0.0)
	{
		// 풀차지 순간 한 번 확 커졌다가 ChargeFxFullFlareTime 동안 풀차지 크기로 돌아온다.
		const float FlareAlpha = FMath::Clamp(static_cast<float>(Now - FullChargeFlareStart) / FMath::Max(ChargeFxFullFlareTime, 0.01f), 0.f, 1.f);
		const float EffectiveFlareScale = FMath::Max(ChargeFxFullFlareScale, 1.55f);
		const float Flare = FMath::Lerp(EffectiveFlareScale, 1.f, FlareAlpha);
		SpawnScale *= Flare;
		SizeScale *= 1.f + (Flare - 1.f) * 0.55f;
		VentScale *= 1.f + (Flare - 1.f) * 0.55f;
		Whiten = FMath::Max(ChargeFxFullWhiten, 0.24f);
	}
	if (ActiveChargeFx.bGrow)
	{
		// 풀차지 뒤에는 테마 배율(FullChargeSpawnBoost)만큼 입자가 계속 많다(다 모은 느낌).
		ApplyGrowParams(ActiveChargeSwordFX, SwordGrowParams, SpawnScale * (bFull ? ActiveChargeTheme.FullChargeSpawnBoost : 1.f), SizeScale, Whiten);
		ApplySwordFullOnly(bFull);
		// 덧붙는 이펙트는 켜진 차지량부터 풀차지까지 고르게 늘어난다(확 나타나지 않게).
		if (ActiveFullChargeExtraFX && ExtraGrowParams.Num() > 0)
		{
			const float ExtraStart = FMath::Clamp(ActiveChargeTheme.FullChargeExtraStartCharge, 0.f, 0.95f);
			const float ExtraRatio = FMath::Clamp((Ratio - ExtraStart) / (1.f - ExtraStart), 0.f, 1.f);
			ApplyGrowParams(ActiveFullChargeExtraFX, ExtraGrowParams,
				FMath::Lerp(ActiveChargeTheme.FullChargeExtraGrowScale.X, ActiveChargeTheme.FullChargeExtraGrowScale.Y, ExtraRatio) * 1.25f,
				FMath::Lerp(ChargeFxSizeScale.X, ChargeFxSizeScale.Y, ExtraRatio) * 1.35f, Whiten);
		}
		// 몸 오라는 시작부터 보이게 따로 정한 범위(ChargeFxAuraScale)로, 풀차지 확 커짐은 같이 받는다.
		FVector2D AuraRange = ActiveChargeTheme.AuraGrowScale.IsNearlyZero() ? ChargeFxAuraScale : ActiveChargeTheme.AuraGrowScale;
		AuraRange.X = FMath::Max(AuraRange.X, 0.65f);
		const float AuraScale = FMath::Lerp(AuraRange.X, AuraRange.Y, FMath::Pow(Ratio, GrowExponent)) * 1.30f
			* (FullChargeFlareStart >= 0.0 ? SpawnScale / FMath::Max(ChargeFxSpawnScale.Y * 1.25f, 0.01f) : 1.f);
		ApplyGrowParams(ActiveChargeAuraFX, AuraGrowParams, AuraScale, AuraScale, Whiten);
	}
	if (ActiveChargeFx.bVents)
	{
		for (UNiagaraComponent* const Vent : ActiveChargeVentFX)
		{
			if (Vent)
			{
				Vent->SetRelativeScale3D(FVector(VentScale));
			}
		}
	}
}

void UknightGameplayAbility_HeavyAttack::StartReleaseThemeFx()
{
	StopReleaseThemeFx();
	bReleaseHitFxSpawned = false;
	UWorld* const World = GetWorld();
	UMeshComponent* const WeaponMesh = FindWeaponMesh();
	if (!World || !ActiveChargeFx.bRelease || !ActiveChargeTheme.ReleaseTrail || !WeaponMesh || !ActiveReleaseMontage)
	{
		return;
	}
	FVector BladeCenter;
	FRotator BladeRotation;
	float BladeLength = 0.f;
	if (!GetBladeAttach(WeaponMesh, BladeCenter, BladeRotation, BladeLength))
	{
		return;
	}
	ActiveReleaseTrailFX = UNiagaraFunctionLibrary::SpawnSystemAttached(ActiveChargeTheme.ReleaseTrail, WeaponMesh, NAME_None,
		BladeCenter, BladeRotation, EAttachLocation::KeepRelativeOffset, true, false);
	if (!ActiveReleaseTrailFX)
	{
		return;
	}
	ActiveReleaseTrailFX->SetVariableFloat(TEXT("User.SwordLength"), BladeLength * ChargeSwordLengthScale);
	ActiveReleaseTrailFX->Activate(true);
	// 휘두르기 판정이 끝나고 조금 뒤(몽타주 위치)에 끈다. 기계식 타이밍·히트 스톱으로 시간이 늘어나니 위치로 본다.
	ReleaseTrailEndPosition = 0.f;
	for (const FAnimNotifyEvent& Event : ActiveReleaseMontage->Notifies)
	{
		if (Event.NotifyStateClass && Event.NotifyStateClass->IsA<UknightAnimNotifyState_MeleeTrace>())
		{
			ReleaseTrailEndPosition = FMath::Max(ReleaseTrailEndPosition, Event.GetEndTriggerTime() + 0.1f);
		}
	}
	World->GetTimerManager().SetTimer(ReleaseTrailTimer, this, &ThisClass::CheckReleaseTrailEnd, 0.02f, true);
}

void UknightGameplayAbility_HeavyAttack::CheckReleaseTrailEnd()
{
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	const UAnimInstance* const Anim = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
	if (!Anim || !Anim->Montage_IsPlaying(ActiveReleaseMontage) || Anim->Montage_GetPosition(ActiveReleaseMontage) >= ReleaseTrailEndPosition)
	{
		StopReleaseThemeFx();
	}
}

void UknightGameplayAbility_HeavyAttack::StopReleaseThemeFx()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ReleaseTrailTimer);
	}
	if (ActiveReleaseTrailFX)
	{
		ActiveReleaseTrailFX->Deactivate();
		ActiveReleaseTrailFX = nullptr;
	}
}

void UknightGameplayAbility_HeavyAttack::StartChargeLoopSound()
{
	if (Phase != EPhase::Charging || !IsActive() || !ChargeLoopSound)
	{
		return;
	}
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	USkeletalMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr;
	if (!Mesh || UknightCombatLibrary::IsShowcaseMuted(Mesh))
	{
		return;
	}
	if (ActiveChargeLoopAudio)
	{
		ActiveChargeLoopAudio->Stop();
	}
	ActiveChargeLoopAudio = UGameplayStatics::SpawnSoundAttached(ChargeLoopSound, Mesh, NAME_None, FVector::ZeroVector,
		EAttachLocation::SnapToTarget, true, ChargeLoopVolume);
	if (ActiveChargeLoopAudio)
	{
		ActiveChargeLoopAudio->FadeIn(ChargeLoopFadeIn);
	}
}

void UknightGameplayAbility_HeavyAttack::StopChargeLoopSound()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ChargeLoopSoundTimer);
	}
	if (ActiveChargeLoopAudio)
	{
		ActiveChargeLoopAudio->FadeOut(ChargeLoopFadeOut, 0.f);
		ActiveChargeLoopAudio = nullptr;
	}
}

void UknightGameplayAbility_HeavyAttack::StopChargeEffects()
{
	StopChargeLoopSound();
	if (AknightPlayerCameraManager* const CameraManager = GetLocalCameraManager())
	{
		CameraManager->SetChargeFocus(0.f, false);
	}
	bMidChargePulseSent = false;
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(FullChargeTimer);
	}
	if (ActiveChargeAuraFX)
	{
		ActiveChargeAuraFX->Deactivate();
		ActiveChargeAuraFX = nullptr;
	}
	if (ActiveChargeSwordFX)
	{
		ActiveChargeSwordFX->Deactivate();
		ActiveChargeSwordFX = nullptr;
	}
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ChargeFxTimer);
	}
	for (UNiagaraComponent* const Vent : ActiveChargeVentFX)
	{
		if (Vent)
		{
			Vent->Deactivate();
		}
	}
	ActiveChargeVentFX.Reset();
	if (ActiveFullChargeExtraFX)
	{
		ActiveFullChargeExtraFX->Deactivate();
		ActiveFullChargeExtraFX = nullptr;
	}
	FullChargeFlareStart = -1.0;
}

void UknightGameplayAbility_HeavyAttack::OnFullChargeReached()
{
	if (Phase != EPhase::Charging || !IsActive())
	{
		return;
	}
	if (AknightPlayerCameraManager* const CameraManager = GetLocalCameraManager())
	{
		CameraManager->TriggerFullChargePulse();
	}
	if (ChargeFullSound && !UknightCombatLibrary::IsShowcaseMuted(this))
	{
		if (const AActor* const Avatar = GetAvatarActorFromActorInfo())
		{
			UGameplayStatics::PlaySoundAtLocation(Avatar, ChargeFullSound, Avatar->GetActorLocation());
		}
	}
	ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	USkeletalMeshComponent* const CharacterMesh = Character ? Character->GetMesh() : nullptr;
	if (!Character || !CharacterMesh)
	{
		return;
	}

	UMeshComponent* WeaponMesh = nullptr;
	TArray<UMeshComponent*> Meshes;
	Character->GetComponents<UMeshComponent>(Meshes);
	for (UMeshComponent* const Mesh : Meshes)
	{
		if (Mesh != CharacterMesh && Mesh->ComponentHasTag(TEXT("Weapon")))
		{
			WeaponMesh = Mesh;
			break;
		}
	}
	UMeshComponent* const AttachTarget = WeaponMesh ? WeaponMesh : CharacterMesh;
	const FName AttachSocket = WeaponMesh ? NAME_None : FName(TEXT("weapon_r"));

	UNiagaraSystem* BurstAsset = FullChargeBurstEffect;
	if (BurstAsset)
	{
		// 값 배율(FullChargeBurstParamScale)을 넣은 뒤, 보스를 주시 중에도 풀차지 완료가 눈에 띄도록 스케일을 키운다.
		if (UNiagaraComponent* const Burst = UNiagaraFunctionLibrary::SpawnSystemAttached(
			BurstAsset, AttachTarget, AttachSocket, FVector::ZeroVector, FRotator::ZeroRotator,
			FVector(1.45f), EAttachLocation::SnapToTarget, true, ENCPoolMethod::None, false))
		{
			ApplyParamBoosts(Burst, BurstAsset, FullChargeBurstParamScale);
			Burst->Activate(true);
		}
	}

	// 테마 풀차지 연출: 해방까지 칼에 붙는 이펙트(더 일찍 켜졌으면 그대로)와 칼날에서 한 번 터지는 이펙트(예: 양손 어둠).
	StartChargeExtraFx();
	if (WeaponMesh && ActiveChargeTheme.FullChargeBurst)
	{
		FVector BladeCenter;
		FRotator BladeRotation;
		float BladeLength = 0.f;
		if (GetBladeAttach(WeaponMesh, BladeCenter, BladeRotation, BladeLength))
		{
			UknightCombatLibrary::MuteShowcaseEffectAudio(Character, UNiagaraFunctionLibrary::SpawnSystemAttached(ActiveChargeTheme.FullChargeBurst,
				WeaponMesh, NAME_None, BladeCenter, BladeRotation, FVector(ActiveChargeTheme.FullChargeBurstScale * 1.35f),
				EAttachLocation::KeepRelativeOffset, true, ENCPoolMethod::None));
		}
	}

	// ① 풀차지 순간 한 번 확 커졌다가 돌아온다(TickChargeFx). ④ 열기 소켓마다 증기가 한 번 뿜어진다.
	if (ActiveChargeFx.bGrow || ActiveChargeFx.bVents)
	{
		FullChargeFlareStart = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	}
	if (ActiveChargeFx.bVents)
	{
		UNiagaraSystem* SteamAsset = FullChargeSteamEffect;
		if (!SteamAsset)
		{
			SteamAsset = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/Knight/Abilities/Cues/NS_Knight_SlamDust.NS_Knight_SlamDust"));
		}
		for (const FName Socket : ChargeVentSockets)
		{
			if (SteamAsset && !Socket.IsNone() && CharacterMesh->DoesSocketExist(Socket))
			{
				UknightCombatLibrary::MuteShowcaseEffectAudio(Character, UNiagaraFunctionLibrary::SpawnSystemAttached(SteamAsset, CharacterMesh, Socket,
					FVector::ZeroVector, FRotator::ZeroRotator, FVector(FullChargeSteamScale), EAttachLocation::SnapToTarget, true, ENCPoolMethod::None));
			}
		}
	}

	UNiagaraSystem* DistortionAsset = FullChargeDistortionEffect;
	if (!DistortionAsset)
	{
		DistortionAsset = LoadObject<UNiagaraSystem>(nullptr,
			TEXT("/Game/SlashTrail_SoftTofu/Niagara/Distortion_Only/NS_Hit_Distortion_Once.NS_Hit_Distortion_Once"));
	}
	if (DistortionAsset)
	{
		UNiagaraFunctionLibrary::SpawnSystemAttached(
			DistortionAsset, AttachTarget, AttachSocket, FVector::ZeroVector, FRotator::ZeroRotator,
			EAttachLocation::SnapToTarget, true, true);
	}
}

void UknightGameplayAbility_HeavyAttack::CheckReleaseGroundCrackTiming()
{
	UWorld* const World = GetWorld();
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	const UAnimInstance* const Anim = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
	if (!IsActive() || Phase != EPhase::Releasing || !ActiveReleaseMontage || !Anim || !Anim->Montage_IsPlaying(ActiveReleaseMontage))
	{
		if (World)
		{
			World->GetTimerManager().ClearTimer(GroundCrackTimer);
		}
		return;
	}

	if (Anim->Montage_GetPosition(ActiveReleaseMontage) >= ReleaseCrackTargetPosition)
	{
		if (World)
		{
			World->GetTimerManager().ClearTimer(GroundCrackTimer);
		}
		SpawnReleaseGroundCrack();
	}
}

void UknightGameplayAbility_HeavyAttack::SpawnReleaseGroundCrack()
{
	AActor* const Avatar = GetAvatarActorFromActorInfo();
	UWorld* const World = GetWorld();
	if (!IsActive() || !Avatar || !World)
	{
		return;
	}

	const ACharacter* const Character = Cast<ACharacter>(Avatar);
	const float HalfHeight = Character && Character->GetCapsuleComponent()
		? Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f;
	const FVector Forward = Avatar->GetActorForwardVector();
	const FVector StrikeOrigin = Avatar->GetActorLocation() + Forward * 180.f;

	// 수면(물 바디)은 건너뛰고 물속 땅을 찾는다. 수면에 균열이 생기던 문제.
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(knightHeavyGroundCrack), false, Avatar);
	FVector ImpactLocation = StrikeOrigin - FVector(0.f, 0.f, HalfHeight);
	bool bUnderWater = false;
	float WaterSurfaceZ = 0.f;
	UknightCombatLibrary::TraceGroundBelowWater(World, StrikeOrigin + FVector(0.f, 0.f, 120.f), StrikeOrigin - FVector(0.f, 0.f, 400.f),
		QueryParams, ImpactLocation, bUnderWater, WaterSurfaceZ);

	const FRotator ImpactRotation = Avatar->GetActorRotation();
	// ③ 아직 아무것도 맞히지 못했으면 칼이 땅을 친 자리에 스탠스 테마 타격 이펙트(맞혔으면 OnMeleeHitEvent가 이미 냈다).
	if (ActiveChargeFx.bRelease && !bReleaseHitFxSpawned && ActiveChargeTheme.ReleaseHit)
	{
		bReleaseHitFxSpawned = true;
		UknightCombatLibrary::MuteShowcaseEffectAudio(this, UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, ActiveChargeTheme.ReleaseHit,
			ImpactLocation + FVector(0.f, 0.f, 30.f), ImpactRotation, FVector(ChargeReleaseHitScale), true, true, ENCPoolMethod::None));
	}
	const UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	const bool bTwoHanded = ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Stance_TwoHanded);
	// 슈퍼아머 해방은 내려찍기를 더 크게: 균열·갈라짐·흙먼지 SuperArmorImpactScale배, 갈라짐은 늘, 바닥 충격 왜곡을 더한다.
	const bool bArmored = bReleaseWasArmored;
	const float ImpactScale = bArmored ? SuperArmorImpactScale : 1.f;
	const bool bHeavyImpact = bTwoHanded || LastReleaseChargeAlpha >= 0.85f || bArmored;
	if (bArmored)
	{
		UNiagaraSystem* DistortionAsset = FullChargeDistortionEffect;
		if (!DistortionAsset)
		{
			DistortionAsset = LoadObject<UNiagaraSystem>(nullptr,
				TEXT("/Game/SlashTrail_SoftTofu/Niagara/Distortion_Only/NS_Hit_Distortion_Once.NS_Hit_Distortion_Once"));
		}
		if (DistortionAsset)
		{
			UknightCombatLibrary::MuteShowcaseEffectAudio(this, UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, DistortionAsset, ImpactLocation + FVector(0.f, 0.f, 40.f), ImpactRotation,
				FVector(1.5f), true, true, ENCPoolMethod::AutoRelease));
		}
	}

	UNiagaraSystem* CrackAsset = ReleaseGroundCrackEffect;
	if (CrackAsset)
	{
		const float CrackScale = FMath::Lerp(0.85f, bTwoHanded ? 1.45f : 1.2f, LastReleaseChargeAlpha) * ImpactScale;
		UknightCombatLibrary::MuteShowcaseEffectAudio(this, UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, CrackAsset, ImpactLocation, ImpactRotation,
			FVector(CrackScale), true, true, ENCPoolMethod::AutoRelease));
	}

	if (bHeavyImpact)
	{
		UNiagaraSystem* RiftAsset = ReleaseGroundRiftEffect;
		if (RiftAsset)
		{
			UknightCombatLibrary::MuteShowcaseEffectAudio(this, UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, RiftAsset, ImpactLocation, ImpactRotation,
				FVector((bTwoHanded ? 1.15f : 0.95f) * ImpactScale), true, true, ENCPoolMethod::AutoRelease));
		}
	}

	// 물속이면 흙먼지 대신 수면에 물보라와 물결. 점프 공격의 큰 물보라(SpawnWaterImpact) 대신 착지 물보라를 키워 쓴다.
	if (bUnderWater)
	{
		const FVector Surface(ImpactLocation.X, ImpactLocation.Y, WaterSurfaceZ);
		UNiagaraSystem* SplashAsset = ReleaseWaterSplashEffect;
		if (!SplashAsset)
		{
			SplashAsset = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/Knight/Character/Knights/Effects/NS_Knight_WaterDust.NS_Knight_WaterDust"));
		}
		if (SplashAsset)
		{
			const float SplashScale = FMath::Lerp(ReleaseWaterSplashScale.X, ReleaseWaterSplashScale.Y, LastReleaseChargeAlpha) * ImpactScale;
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, SplashAsset, Surface, FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f),
				FVector(SplashScale), true, true, ENCPoolMethod::AutoRelease);
		}
		if (ReleaseWaterRippleRadius > 0.f && ReleaseWaterRippleDepth > 0.f)
		{
			if (UknightWaterRippleSubsystem* const Ripples = World->GetSubsystem<UknightWaterRippleSubsystem>())
			{
				Ripples->AddImpulse(Surface, ReleaseWaterRippleRadius * ImpactScale, ReleaseWaterRippleDepth * FMath::Lerp(0.6f, 1.f, LastReleaseChargeAlpha));
			}
		}
		return;
	}
	UNiagaraSystem* DustAsset = ReleaseGroundDustEffect;
	if (DustAsset)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, DustAsset, ImpactLocation, ImpactRotation,
			FVector(FMath::Lerp(0.85f, 1.35f, LastReleaseChargeAlpha) * ReleaseGroundDustScale * ImpactScale), true, true, ENCPoolMethod::AutoRelease);
	}
}

void UknightGameplayAbility_HeavyAttack::PlayLoop()
{
	if (Phase == EPhase::Charging)
	{
		PlayMontage(PickStanceMontage(ChargeLoopMontage, OneHandedChargeLoopMontage), TEXT("ChargeLoop"), true);
	}
}

void UknightGameplayAbility_HeavyAttack::PlayMontage(UAnimMontage* Montage, FName TaskName, bool bLoopOnEnd)
{
	// 차지 시작·반복·발사 몽타주 모두 행동 속도 배속으로 재생한다.
	// 발사(해방)는 차지량에 따른 해방 배속(ReleaseRateScale)을 더 곱한다.
	const float Rate = GetAttackSpeed() * (Phase == EPhase::Releasing ? ReleaseRateScale : 1.f);
	UAbilityTask_PlayMontageAndWait* const Task = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, TaskName, Montage, Rate);
	if (Phase == EPhase::Releasing)
	{
		Task->OnCompleted.AddDynamic(this, &ThisClass::OnReleaseFinished);
		Task->OnBlendOut.AddDynamic(this, &ThisClass::OnReleaseFinished);
		Task->OnInterrupted.AddDynamic(this, &ThisClass::OnReleaseFinished);
		Task->OnCancelled.AddDynamic(this, &ThisClass::OnReleaseFinished);
	}
	else if (bLoopOnEnd)
	{
		Task->OnCompleted.AddDynamic(this, &ThisClass::OnChargeLoopFinished);
		Task->OnBlendOut.AddDynamic(this, &ThisClass::OnChargeLoopFinished);
	}
	else
	{
		Task->OnCompleted.AddDynamic(this, &ThisClass::OnChargeStartFinished);
		Task->OnBlendOut.AddDynamic(this, &ThisClass::OnChargeStartFinished);
	}
	Task->ReadyForActivation();
	if (Phase == EPhase::Releasing)
	{
		// (2026-10-20) 차지 발사에만 기계식 타이밍(차지 시작·반복은 그대로).
		StartMechTiming(Montage, Rate);
	}
	if (AActor* const Avatar = GetAvatarActorFromActorInfo())
	{
		if (UknightGroggyFeedbackComponent* const Feedback = Avatar->FindComponentByClass<UknightGroggyFeedbackComponent>())
		{
			Feedback->WatchAttack(this, Montage, ActiveHitParams);
		}
	}
}

void UknightGameplayAbility_HeavyAttack::OnChargeStartFinished()
{
	PlayLoop();
}

void UknightGameplayAbility_HeavyAttack::OnChargeLoopFinished()
{
	PlayLoop();
}

void UknightGameplayAbility_HeavyAttack::OnReleaseFinished()
{
	Finish(false);
}

void UknightGameplayAbility_HeavyAttack::OnMeleeHitEvent(FGameplayEventData Payload)
{
	const FHitResult* const Hit = Payload.TargetData.Num() > 0 && Payload.TargetData.Get(0) ? Payload.TargetData.Get(0)->GetHitResult() : nullptr;
	if (Hit && (Phase == EPhase::Charging || Phase == EPhase::Releasing))
	{
		UknightCombatLibrary::ApplyMeleeHit(GetAvatarActorFromActorInfo(), *Hit, ActiveHitParams, this);
	}
	// ③ 해방이 처음 맞힌 자리에 스탠스 테마 타격 이펙트.
	if (Hit && Phase == EPhase::Releasing && ActiveChargeFx.bRelease && !bReleaseHitFxSpawned && ActiveChargeTheme.ReleaseHit && GetWorld())
	{
		bReleaseHitFxSpawned = true;
		const FVector Location = Hit->ImpactPoint.IsNearlyZero() ? FVector(Hit->Location) : FVector(Hit->ImpactPoint);
		UknightCombatLibrary::MuteShowcaseEffectAudio(GetAvatarActorFromActorInfo(), UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(),
			ActiveChargeTheme.ReleaseHit, Location, FRotator::ZeroRotator, FVector(ChargeReleaseHitScale), true, true, ENCPoolMethod::None));
	}
}

void UknightGameplayAbility_HeavyAttack::TickChargeStamina()
{
	UWorld* const World = GetWorld();
	if (!World || Phase != EPhase::Charging || ChargeStaminaSpent >= ChargeStaminaCost)
	{
		if (World)
		{
			World->GetTimerManager().ClearTimer(ChargeStaminaTimer);
		}
		return;
	}
	// 풀차지(MaxChargeTime)까지 ChargeStaminaCost를 고르게 나눠 쓴다. 풀차지 뒤에 더 누르고 있어도 더 쓰지 않는다.
	// 풀차지 시간은 스탠스를 따르므로(GetStanceMaxChargeTime) 합은 두 스탠스 모두 ChargeStaminaCost.
	const double Now = World->GetTimeSeconds();
	const float Amount = FMath::Min(ChargeStaminaCost * static_cast<float>(Now - LastChargeStaminaTime) / FMath::Max(GetStanceMaxChargeTime(), 0.1f),
		ChargeStaminaCost - ChargeStaminaSpent);
	LastChargeStaminaTime = Now;
	if (Amount > 0.f)
	{
		ChargeStaminaSpent += Amount;
		ApplyStaminaCost(Amount);
	}
}

void UknightGameplayAbility_HeavyAttack::CheckReleaseMoveCancel()
{
	UWorld* const World = GetWorld();
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	const UknightAbilitySystemComponent* const KnightASC = GetKnightAbilitySystemComponentFromActorInfo();
	if (!World || !Character || !KnightASC || !IsActive() || Phase != EPhase::Releasing)
	{
		if (World)
		{
			World->GetTimerManager().ClearTimer(ReleaseMoveCancelTimer);
		}
		return;
	}
	// 일반 공격(UknightGameplayAbility_MeleeAttack::CheckMoveCancel)과 같은 규칙: 캔슬 창 밖에서도 새 누름은 추적하고,
	// 캔슬 창이 열리고 후딜(퀵스텝만 되는 시간)이 지나면 이동 입력으로 해방 모션을 끊는다.
	// 누르고 있던 방향키도 끊는다(ASC CanHeldMoveCancelAttack, 해방에는 콤보 창이 없다).
	ReleaseMovePress.Update(*Character);
	if (!KnightASC->HasMatchingGameplayTag(knightGameplayTags::Window_Cancel) || KnightASC->IsAttackRecoveryDashOnly())
	{
		return;
	}
	if (Character->GetLastMovementInputVector().IsNearlyZero()
		|| (!ReleaseMovePress.HasFreshPress() && !KnightASC->CanHeldMoveCancelAttack()))
	{
		return;
	}
	// 공격·가드·대시 입력이 버퍼에 남아 있으면 이동 캔슬보다 그 입력을 우선한다(일반 공격과 같음).
	if (const UknightInputBufferComponent* const InputBuffer = Character->FindComponentByClass<UknightInputBufferComponent>())
	{
		if (InputBuffer->HasBufferedInput(InputBuffer->GetBufferedInputTag()))
		{
			return;
		}
	}
	World->GetTimerManager().ClearTimer(ReleaseMoveCancelTimer);
	if (bReleaseMoveCancelDropsRootMotion)
	{
		DisableCurrentMontageRootMotion();
	}
	MontageStop(ReleaseMoveCancelBlendOut);
	Finish(false);
}

void UknightGameplayAbility_HeavyAttack::StartReleaseSuperArmor()
{
	UWorld* const World = GetWorld();
	UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	if (!World || !ASC || !ActiveReleaseMontage || bReleaseSuperArmorApplied)
	{
		return;
	}
	// 뗄 위치: 정한 값이 없으면 휘두르기 판정이 끝나는 위치(칼을 내려찍고 멈추는 자세 직전).
	float EndPosition = ReleaseSuperArmorEndTime;
	if (EndPosition <= 0.f)
	{
		for (const FAnimNotifyEvent& Event : ActiveReleaseMontage->Notifies)
		{
			if (Event.NotifyStateClass && Event.NotifyStateClass->IsA<UknightAnimNotifyState_MeleeTrace>())
			{
				EndPosition = FMath::Max(EndPosition, Event.GetEndTriggerTime());
			}
		}
	}
	if (EndPosition <= 0.f)
	{
		return;
	}
	ReleaseSuperArmorEndPosition = EndPosition;
	ASC->AddLooseGameplayTag(knightGameplayTags::State_SuperArmor);
	bReleaseSuperArmorApplied = true;
	bReleaseWasArmored = true;

	// 몸 빛남: 캐릭터에 붙은 메시(본체·장착 파츠·무기)에 겹치기 머티리얼. 다른 겹치기(파괴 부위 그을림)가 있으면 그대로 두고, 기본 테두리 빛은 덮는다.
	UMaterialInterface* Overlay = SuperArmorOverlayMaterial;
	if (!Overlay)
	{
		Overlay = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Knight/Abilities/Cues/M_Knight_SuperArmorOverlay.M_Knight_SuperArmorOverlay"));
	}
	AActor* const Avatar = GetAvatarActorFromActorInfo();
	if (Overlay && Avatar)
	{
		TArray<UMeshComponent*> Meshes;
		Avatar->GetComponents<UMeshComponent>(Meshes, true);
		SuperArmorOverlayMeshes.Reset();
		for (UMeshComponent* const Mesh : Meshes)
		{
			if (Mesh && Mesh->IsVisible() && UknightStatusFeedbackComponent::CanTakeOverlay(Mesh))
			{
				Mesh->SetOverlayMaterial(Overlay);
				SuperArmorOverlayMeshes.Add(Mesh);
			}
		}
		AppliedSuperArmorOverlay = Overlay;
	}
	// 배속·히트 스톱으로 실제 시간이 달라지므로 시간이 아니라 몽타주 재생 위치로 뗀다(균열·잔상과 같은 방식).
	World->GetTimerManager().SetTimer(ReleaseSuperArmorTimer, this, &ThisClass::CheckReleaseSuperArmorEnd, 0.02f, true);
}

void UknightGameplayAbility_HeavyAttack::CheckReleaseSuperArmorEnd()
{
	const FGameplayAbilityActorInfo* const ActorInfo = GetCurrentActorInfo();
	const UAnimInstance* const Anim = ActorInfo ? ActorInfo->GetAnimInstance() : nullptr;
	if (!IsActive() || Phase != EPhase::Releasing || !Anim || !Anim->Montage_IsPlaying(ActiveReleaseMontage)
		|| Anim->Montage_GetPosition(ActiveReleaseMontage) >= ReleaseSuperArmorEndPosition)
	{
		StopReleaseSuperArmor();
	}
}

void UknightGameplayAbility_HeavyAttack::StopReleaseSuperArmor()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ReleaseSuperArmorTimer);
	}
	// 몸 빛남 지우기: 그 사이 다른 겹치기로 바뀐 메시는 건드리지 않는다.
	for (const TWeakObjectPtr<UMeshComponent>& Mesh : SuperArmorOverlayMeshes)
	{
		if (Mesh.IsValid() && Mesh->GetOverlayMaterial() == AppliedSuperArmorOverlay.Get())
		{
			Mesh->SetOverlayMaterial(nullptr);
		}
	}
	SuperArmorOverlayMeshes.Reset();
	AppliedSuperArmorOverlay.Reset();
	if (!bReleaseSuperArmorApplied)
	{
		return;
	}
	bReleaseSuperArmorApplied = false;
	if (UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo())
	{
		ASC->RemoveLooseGameplayTag(knightGameplayTags::State_SuperArmor);
	}
}

void UknightGameplayAbility_HeavyAttack::Finish(bool bWasCancelled)
{
	if (IsActive())
	{
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, bWasCancelled);
	}
}

void UknightGameplayAbility_HeavyAttack::BindReleaseBodyStop()
{
	ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	UCharacterMovementComponent* const Movement = Character ? Character->GetCharacterMovement() : nullptr;
	// 다른 곳에서 이미 걸어 둔 함수는 덮지 않는다(엔진 모션 워핑은 Pre 쪽을 쓴다).
	if (!Movement || bReleaseBodyStopBound || Movement->ProcessRootMotionPostConvertToWorld.IsBound())
	{
		return;
	}
	// 해방 모션의 루트 이동(월드 기준 이번 프레임 이동)을 가는 길의 메시 바디 표면에서 ReleaseBodyStopGap 앞까지로 줄인다.
	// 꼬리처럼 플레이어를 막지 않는 가는 바디를 해방 순간 뒤에 만나도 넘어가지 않게 한다. 높이(Z) 이동은 그대로 둔다.
	Movement->ProcessRootMotionPostConvertToWorld.BindWeakLambda(this,
		[this](const FTransform& RootMotion, UCharacterMovementComponent* InMovement, float) -> FTransform
		{
			const ACharacter* const Owner = InMovement ? InMovement->GetCharacterOwner() : nullptr;
			const UAnimInstance* const Anim = Owner && Owner->GetMesh() ? Owner->GetMesh()->GetAnimInstance() : nullptr;
			if (!Anim || !ActiveReleaseMontage || !Anim->Montage_IsPlaying(ActiveReleaseMontage))
			{
				return RootMotion;
			}
			const FVector Translation = RootMotion.GetTranslation();
			const FVector Flat(Translation.X, Translation.Y, 0.f);
			const float Length = Flat.Size();
			if (Length < KINDA_SMALL_NUMBER)
			{
				return RootMotion;
			}
			const FVector Direction = Flat / Length;
			const float Contact = UknightCombatLibrary::ClampTravelToNearbyBodies(Owner, Direction, Length + ReleaseBodyStopGap);
			const float Allowed = FMath::Max(0.f, Contact - ReleaseBodyStopGap);
			if (Allowed >= Length)
			{
				return RootMotion;
			}
			FTransform Clamped = RootMotion;
			Clamped.SetTranslation(FVector(Direction.X * Allowed, Direction.Y * Allowed, Translation.Z));
			return Clamped;
		});
	bReleaseBodyStopBound = true;
}

void UknightGameplayAbility_HeavyAttack::UnbindReleaseBodyStop()
{
	if (!bReleaseBodyStopBound)
	{
		return;
	}
	bReleaseBodyStopBound = false;
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	if (UCharacterMovementComponent* const Movement = Character ? Character->GetCharacterMovement() : nullptr)
	{
		Movement->ProcessRootMotionPostConvertToWorld.Unbind();
	}
}

void UknightGameplayAbility_HeavyAttack::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (AActor* const Avatar = GetAvatarActorFromActorInfo())
	{
		if (UknightGroggyFeedbackComponent* const Feedback = Avatar->FindComponentByClass<UknightGroggyFeedbackComponent>())
		{
			Feedback->EndPredictionForAttack(this);
		}
	}
	StopChargeHaptics();
	StopChargeEffects();
	StopReleaseThemeFx();
	// 해방이 끊기거나(맞음·다른 행동·다시 차지) 끝나도 해방 슈퍼아머는 반드시 뗀다.
	StopReleaseSuperArmor();
	UnbindReleaseBodyStop();
	// 비락온 돌진 거리로 바꾼 루트 모션 이동 배율도 되돌린다.
	if (bReleaseRootMotionScaled)
	{
		bReleaseRootMotionScaled = false;
		if (ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo()))
		{
			Character->SetAnimRootMotionTranslationScale(1.f);
		}
	}
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(TapTimer);
		World->GetTimerManager().ClearTimer(ChargeWaitTimer);
		World->GetTimerManager().ClearTimer(GroundCrackTimer);
		World->GetTimerManager().ClearTimer(ChargeStaminaTimer);
		World->GetTimerManager().ClearTimer(ReleaseMoveCancelTimer);
		World->GetTimerManager().ClearTimer(ReleaseGhostTimer);
	}
	UAbilitySystemComponent* const OwnerASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	if (bAttackBlockApplied)
	{
		bAttackBlockApplied = false;
		if (OwnerASC)
		{
			OwnerASC->UnBlockAbilitiesWithTags(FGameplayTagContainer(knightGameplayTags::Ability_Attack));
		}
	}
	if (bChargeStateApplied)
	{
		bChargeStateApplied = false;
		if (OwnerASC)
		{
			OwnerASC->RemoveLooseGameplayTag(knightGameplayTags::State_Charging);
		}
		if (bWasCancelled)
		{
			MontageStop(0.2f);
		}
	}
	Phase = EPhase::Deciding;
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
	// 해방 때 바꾼 활성화 그룹을 되돌린다. 다음 발동은 다시 독립 그룹으로 시작한다(탭 강공격 단계를 막지 않게).
	// ASC의 그룹 수는 위 EndAbility가 바뀐 그룹 기준으로 이미 뺐다.
	ChangeActivationGroupWhileActive(EknightAbilityActivationGroup::Independent);
}

float UknightGameplayAbility_HeavyAttack::GetCameraKickScale() const
{
	// (2026-11-03) 해방은 차지량만큼 CameraKickScale → FullChargeCameraKickScale.
	if (Phase == EPhase::Releasing && FullChargeCameraKickScale > 0.f)
	{
		return FMath::Lerp(CameraKickScale, FullChargeCameraKickScale, LastReleaseChargeAlpha);
	}
	return CameraKickScale;
}
