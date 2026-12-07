#include "Character/knightMovementComponent.h"

#include "Combat/knightCombatLibrary.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Attributes/knightAttributeSet.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Camera/CameraShakeBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Combat/knightTargetLockComponent.h"
#include "Curves/CurveFloat.h"
#include "Environment/knightWaterRippleSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "System/knightGameplayTags.h"

namespace
{
	// 달리기 중. 달리기 공격 조건으로 쓴다(태그는 Config/Tags에 이미 있음).
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_State_Sprinting, "State.Sprinting");
	// 콘텐츠 태그 (Config/DefaultGameplayTags.ini). 칼을 든 전투 상태.
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_State_Combat_Movement, "State.Combat");

	// 락온 중 뒤로 이동(백스텝)할 때는 Shift를 눌러도 달리지 않고 걷는다.
	// 옆으로만 갈 때도 걷는다: 앞과 MinForwardDot 이상 겹칠 때만 달린다(UknightMovementComponent::LockOnRunMinForwardDot).
	bool IsMovingBackwardWhileLockedOn(const UCharacterMovementComponent& Movement, float MinForwardDot)
	{
		const ACharacter* const Character = Movement.GetCharacterOwner();
		const UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Character);
		if (!Character || !ASC || !ASC->HasMatchingGameplayTag(knightGameplayTags::State_LockedOn))
		{
			return false;
		}
		const FVector Forward = Character->GetActorForwardVector().GetSafeNormal2D();
		const FVector InputDir = Movement.GetCurrentAcceleration().GetSafeNormal2D();
		const FVector MoveDir = !InputDir.IsNearlyZero() ? InputDir : Movement.Velocity.GetSafeNormal2D();
		return !MoveDir.IsNearlyZero() && FVector::DotProduct(MoveDir, Forward) < MinForwardDot;
	}
}

UknightMovementComponent::UknightMovementComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 지상: 무겁게 출발·정지하고, 천천히 돈다.
	// 실제 지상 최대 속도는 GetMaxSpeed에서 BaseWalkSpeed/BaseRunSpeed와 스탯으로 계산한다.
	// 출발 가속은 GetMaxAcceleration에서 출발 곡선을, 방향키를 뗐을 때의 정지는 ApplyVelocityBraking에서 Stop 값을 쓴다.
	// BrakingDecelerationWalking·GroundFriction은 이동 잠금(가드·퀵스텝 경직) 중 정지와 방향 전환에 쓰인다.
	MaxWalkSpeed = BaseWalkSpeed;
	MinAnalogWalkSpeed = 20.f;
	// 1200 → 1100: 속도 -10%와 함께 최고 속도까지 걸리는 시간을 원래보다 약 20% 늘림(시간 ∝ 최고 속도 / 가속). 바뀔 수 있는 값.
	// 처음엔 900이었는데, 출발 곡선도 더 느리게 바뀌어(아래) 둘이 겹쳐 +50%가 돼서 1100으로 맞췄다.
	MaxAcceleration = 1100.f;
	BrakingDecelerationWalking = 1400.f;
	GroundFriction = 6.f;
	RotationRate = FRotator(0.f, 360.f, 0.f);
	bOrientRotationToMovement = true;

	// 출발 곡선 기본값: 느리게 떼고, 중간에 붙었다가, 최고 속도 근처에서 부드럽게 닿는다 (헤더 설명 참고).
	FRichCurve* const StartCurve = StartAccelerationCurve.GetRichCurve();
	// (2026-10-13) 로봇 느낌: 서 있다가 출발할 때 처음을 더 느리게(0.35 → 0.15, 0.2에서 0.45). 모터가 돌기 시작하는 느낌.
	StartCurve->AddKey(0.f, 0.15f);
	StartCurve->AddKey(0.2f, 0.45f);
	StartCurve->AddKey(0.5f, 1.f);
	StartCurve->AddKey(1.f, 0.6f);

	// 공중: 빨리 떨어지고, 방향 조절이 거의 안 된다.
	// 실제 점프 힘은 DoJump에서 BaseJumpZVelocity와 스탯으로 계산한다.
	GravityScale = 1.6f;
	JumpZVelocity = BaseJumpZVelocity;
	AirControl = 0.2f;
	BrakingDecelerationFalling = 800.f;

	// 부스트 비행.
	MaxFlySpeed = 1200.f;
	BrakingDecelerationFlying = 900.f;
}

bool UknightMovementComponent::StartFlight()
{
	if (!UpdatedComponent || IsInFlight())
	{
		return false;
	}
	SetMovementMode(MOVE_Flying);
	return IsInFlight();
}

void UknightMovementComponent::StopFlight()
{
	if (IsInFlight())
	{
		SetMovementMode(MOVE_Falling);
	}
}

void UknightMovementComponent::AddFlightVerticalInput(float Scale)
{
	if (IsInFlight() && PawnOwner && !FMath::IsNearlyZero(Scale))
	{
		PawnOwner->AddMovementInput(FVector::UpVector, Scale);
	}
}

float UknightMovementComponent::GetMechAttributeValue(const FGameplayAttribute& Attribute, float Fallback) const
{
	const UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	return ASC && ASC->HasAttributeSetForAttribute(Attribute) ? ASC->GetNumericAttribute(Attribute) : Fallback;
}

float UknightMovementComponent::GetLoadRatio() const
{
	const float Weight = GetMechAttributeValue(UknightAttributeSet::GetWeightAttribute(), 0.f);
	const float LoadCapacity = GetMechAttributeValue(UknightAttributeSet::GetLoadCapacityAttribute(), 1.f);

	// 적재 한도를 넘는 장착은 막을 예정이지만, 혹시 넘더라도 계수가 바닥 아래로 내려가지 않게 0~1로 자른다.
	return LoadCapacity > 0.f ? FMath::Clamp(Weight / LoadCapacity, 0.f, 1.f) : 0.f;
}

float UknightMovementComponent::GetWeightSpeedFactor() const
{
	const float LoadRatio = GetLoadRatio();
	if (WeightSpeedCurve)
	{
		return FMath::Max(0.f, WeightSpeedCurve->GetFloatValue(LoadRatio));
	}
	return FMath::Lerp(1.f, MinWeightSpeedFactor, LoadRatio);
}

float UknightMovementComponent::GetDodgeWeightFactor() const
{
	// 시작 적재율까지는 0, 적재율 1에서 1이 되는 비율로 바꿔서 1.0 → MinDodgeWeightFactor 직선에 넣는다.
	const float Alpha = FMath::GetRangePct(DodgeWeightStartRatio, 1.f, GetLoadRatio());
	return FMath::Lerp(1.f, MinDodgeWeightFactor, FMath::Clamp(Alpha, 0.f, 1.f));
}

float UknightMovementComponent::GetMaxSpeed() const
{
	// 지상 이동과 낙하(점프 포함)는 스탯을 따른다. 엔진도 낙하 중 수평 속도에 걷기 속도를 쓰므로,
	// 여기서 빼면 공중에 있는 동안 파츠·중량 효과가 사라진다. 비행 등 나머지는 엔진 기본 계산을 쓴다.
	if (MovementMode != MOVE_Walking && MovementMode != MOVE_NavWalking && MovementMode != MOVE_Falling)
	{
		return Super::GetMaxSpeed();
	}

	// 달리기 잠금(수리 키트 사용 중) 또는 락온 후진 중에는 달리기 키를 누르고 있어도 걷기 기준.
	const bool bRun = bWantsToRun && RunLockCount == 0 && !IsRunBlockedByLockOn();
	const float BaseSpeed = bRun ? BaseRunSpeed : BaseWalkSpeed;
	const float SpeedScale = bRun
		? GetMechAttributeValue(UknightAttributeSet::GetRunSpeedAttribute(), 1.f)
		: GetMechAttributeValue(UknightAttributeSet::GetWalkSpeedAttribute(), 1.f);
	return BaseSpeed * SpeedScale * GetWeightSpeedFactor();
}

bool UknightMovementComponent::IsRunning() const
{
	return bWantsToRun && RunLockCount == 0 && MoveInputLockCount == 0 && IsMovingOnGround()
		&& !GetCurrentAcceleration().IsNearlyZero() && !IsRunBlockedByLockOn();
}

bool UknightMovementComponent::IsRunBlockedByLockOn() const
{
	return !bLockOnRunFacesMove && IsMovingBackwardWhileLockedOn(*this, LockOnRunMinForwardDot);
}

float UknightMovementComponent::GetMaxAcceleration() const
{
	// 잠금 중에는 입력이 있어도 가속이 0 → 엔진이 제동을 걸어 미끄러지며 멈춘다. 이동 방향으로 몸도 돌지 않는다.
	// 착지 경직(bLandingRecovery, 2026-10-12)과 착지 후딜레이(LandingActionDelay)도 이동 잠금처럼 가속을 막는다.
	if (MoveInputLockCount > 0 || IsLandingMovementLocked())
	{
		return 0.f;
	}

	float MaxAccel = Super::GetMaxAcceleration();
	if (IsMovingOnGround())
	{
		// 출발 Easing: 지금 속도가 최고 속도의 몇 %인지로 곡선 배율을 읽는다. 곡선이 비어 있으면 1(일정한 가속).
		// 배율이 0이면 출발할 수 없으므로 0.05 아래로는 내리지 않는다.
		const float TopSpeed = GetMaxSpeed();
		const float SpeedRatio = TopSpeed > 0.f ? FMath::Clamp(static_cast<float>(Velocity.Size2D()) / TopSpeed, 0.f, 1.f) : 1.f;
		MaxAccel *= FMath::Max(0.05f, StartAccelerationCurve.GetRichCurveConst()->Eval(SpeedRatio, 1.f));
	}
	if (IsMovingOnGround() || IsFalling())
	{
		// 최고 속도(GetMaxSpeed)와 같은 중량 계수를 곱해, 무거워도 최고 속도까지 걸리는 시간은 가벼울 때와 같게 한다.
		MaxAccel *= GetWeightSpeedFactor();
	}
	return MaxAccel;
}

void UknightMovementComponent::ApplyVelocityBraking(float DeltaTime, float Friction, float BrakingDeceleration)
{
	if (IsMovingOnGround())
	{
		// 정지 Easing: 방향키를 뗐을 때(달리기 → 걷기처럼 최고 속도를 넘었을 때 포함) 부드러운 정지 값을 쓴다.
		// 이동 잠금(가드·퀵스텝 경직) 중에는 엔진이 넘겨준 값(GroundFriction·BrakingDecelerationWalking)으로 빨리 멈춘다.
		if (MoveInputLockCount == 0 && !IsLandingMovementLocked())
		{
			Friction = StopBrakingFriction;
			BrakingDeceleration = StopBrakingDeceleration;
		}
		// 일정한 감속에만 중량 계수를 곱한다. 마찰은 속도에 비례해서 이미 같은 비율로 줄어드므로,
		// 무거워도 멈추는 데 걸리는 시간은 가벼울 때와 같다(거리만 짧아짐).
		BrakingDeceleration *= GetWeightSpeedFactor();
	}
	Super::ApplyVelocityBraking(DeltaTime, Friction, BrakingDeceleration);
}

void UknightMovementComponent::ProcessLanded(const FHitResult& Hit, float remainingTime, int32 Iterations)
{
	// Super가 착지 처리를 하면서 수직 속도를 없애므로, 미리 떨어지던 속도를 읽어 둔다.
	const float ImpactSpeed = FMath::Max(0.f, -Velocity.Z);
	Super::ProcessLanded(Hit, remainingTime, Iterations);
	// 착지 후딜레이: 흔들림 기준보다 낮은 착지(제자리 점프 포함)에도 걸리게 HandleLandingImpact 앞에서 정한다.
	// 턱에서 걸어 내려간 낙하는 떨어진 높이가 LandingActionDelayMinLedgeDrop 이상일 때만(낮은 턱에서 멈춰 서지 않게).
	// 낮은 턱 낙하는 착지 자세도 안 나오니(IsFallingForAnimation) 흔들림·착지 소리·흙먼지도 내지 않는다.
	if (IsLowLedgeDrop())
	{
		StopLedgeFallMontage(LedgeFallBlendIn);
		return;
	}
	bool bLandingDelayStarted = false;
	if (const UWorld* const World = GetWorld(); World && LandingActionDelay > 0.f && ImpactSpeed >= LandingActionDelayMinSpeed)
	{
		LandingActionDelayEndTime = World->GetTimeSeconds() + LandingActionDelay;
		bLandingDelayStarted = true;
	}
	// 턱에서 걸어 내려간 높은 낙하: 땅에 닿는 순간 착지 자세만 낸다(애님BP는 이 낙하를 공중으로 보지 않아 점프 동작이 없다).
	if (bLandingDelayStarted && UsesLedgeFallMontages())
	{
		PlayLedgeLandingMontage();
	}
	else
	{
		StopLedgeFallMontage(LedgeFallBlendIn);
	}
	HandleLandingImpact(ImpactSpeed);
}

bool UknightMovementComponent::UsesLedgeFallMontages() const
{
	return bPlayLedgeFallMontages && !bFallStartedUpward && PickStanceAnim(LedgeLanding, TwoHandedLedgeLanding) != nullptr;
}

bool UknightMovementComponent::IsInAirForAnimStateMachine() const
{
	return IsFallingForAnimation() && !UsesLedgeFallMontages();
}

UAnimSequenceBase* UknightMovementComponent::PickStanceAnim(UAnimSequenceBase* OneHanded, UAnimSequenceBase* TwoHanded) const
{
	const UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	if (TwoHanded && ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Stance_TwoHanded))
	{
		return TwoHanded;
	}
	return OneHanded;
}

// 몽타주를 거는 슬롯. 구르기 등 다른 캐릭터 몽타주와 같은 전신 슬롯이다.
static const FName LedgeMontageSlot(TEXT("DefaultSlot"));

void UknightMovementComponent::UpdateLedgeFallMontage()
{
	// 걸어 내려간 낙하가 기준 높이를 넘었을 때만. 다른 몽타주(낙하 공격·피격 등)가 재생 중이면 끼어들지 않는다.
	if (!IsFalling() || IsLowLedgeDrop() || !UsesLedgeFallMontages() || !CharacterOwner || !CharacterOwner->GetMesh())
	{
		return;
	}
	UAnimInstance* const AnimInstance = CharacterOwner->GetMesh()->GetAnimInstance();
	UAnimSequenceBase* const Loop = PickStanceAnim(LedgeFallLoop, TwoHandedLedgeFallLoop);
	if (!AnimInstance || !Loop || AnimInstance->IsAnyMontagePlaying())
	{
		return;
	}
	// 땅에 닿을 때 착지 몽타주로 바뀌거나 StopLedgeFallMontage로 끊으므로 충분히 길게 반복시켜 둔다.
	constexpr int32 FallLoopCount = 1000;
	LedgeFallMontage = AnimInstance->PlaySlotAnimationAsDynamicMontage(Loop, LedgeMontageSlot, LedgeFallBlendIn, LedgeFallBlendIn, 1.f, FallLoopCount);
}

void UknightMovementComponent::PlayLedgeLandingMontage()
{
	UAnimInstance* const AnimInstance = CharacterOwner && CharacterOwner->GetMesh() ? CharacterOwner->GetMesh()->GetAnimInstance() : nullptr;
	UAnimSequenceBase* const Landing = PickStanceAnim(LedgeLanding, TwoHandedLedgeLanding);
	if (!AnimInstance || !Landing)
	{
		return;
	}
	// 구르다 높이 떨어져 착지: 구르기를 끝내야 남은 구르기 힘에 미끄러지지 않고, 구르기 몽타주 대신 착지 자세가 나온다.
	// 구르기를 끝내면 무적·이동 잠금·추진기도 같이 풀린다(구르기 어빌리티 EndAbility).
	if (bLedgeLandingEndsRoll)
	{
		UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
		if (ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Rolling))
		{
			const FGameplayTagContainer RollTags(knightGameplayTags::Ability_Boost_Dash);
			ASC->CancelAbilities(&RollTags);
		}
	}
	// 떨어지는 자세 말고 다른 몽타주(낙하 공격 등)가 돌고 있으면 그쪽이 착지를 맡는다.
	// 빠지는 중(블렌드 아웃)인 몽타주는 치지 않는다(GetCurrentActiveMontage는 멈추는 몽타주를 돌려주지 않는다).
	const UAnimMontage* const ActiveMontage = AnimInstance->GetCurrentActiveMontage();
	if (ActiveMontage && ActiveMontage != LedgeFallMontage.Get())
	{
		return;
	}
	float PlayRate = LedgeLandingPlayRate;
	if (PlayRate <= 0.f)
	{
		// 시퀀스 RateScale까지 셈한 실제 길이를 착지 후딜레이 길이에 맞춘다.
		const float RateScale = FMath::IsNearlyZero(Landing->RateScale) ? 1.f : FMath::Abs(Landing->RateScale);
		const float EffectiveLength = Landing->GetPlayLength() / RateScale;
		PlayRate = LandingActionDelay > KINDA_SMALL_NUMBER ? FMath::Max(EffectiveLength / LandingActionDelay, 0.1f) : 1.f;
	}
	// 같은 슬롯의 새 몽타주라 떨어지는 자세는 LedgeLandingBlendIn 동안 섞이며 자동으로 끝난다.
	AnimInstance->PlaySlotAnimationAsDynamicMontage(Landing, LedgeMontageSlot, LedgeLandingBlendIn, LedgeLandingBlendOut, PlayRate);
	LedgeFallMontage.Reset();
}

void UknightMovementComponent::StopLedgeFallMontage(const float BlendOutTime)
{
	UAnimMontage* const Montage = LedgeFallMontage.Get();
	LedgeFallMontage.Reset();
	UAnimInstance* const AnimInstance = CharacterOwner && CharacterOwner->GetMesh() ? CharacterOwner->GetMesh()->GetAnimInstance() : nullptr;
	if (Montage && AnimInstance && AnimInstance->Montage_IsPlaying(Montage))
	{
		AnimInstance->Montage_Stop(BlendOutTime, Montage);
	}
}

bool UknightMovementComponent::IsLowLedgeDrop() const
{
	// 턱 낙하는 위로 솟지 않으니 낙하 시작 높이가 가장 높은 곳이다.
	const double FallHeight = UpdatedComponent ? FallStartZ - UpdatedComponent->GetComponentLocation().Z : 0.0;
	return !bFallStartedUpward && LandingActionDelayMinLedgeDrop > 0.f && FallHeight < LandingActionDelayMinLedgeDrop;
}

bool UknightMovementComponent::IsFallingForAnimation() const
{
	return IsFalling() && !IsLowLedgeDrop();
}

bool UknightMovementComponent::IsInLandingActionDelay() const
{
	const UWorld* const World = GetWorld();
	return World && IsMovingOnGround() && World->GetTimeSeconds() < LandingActionDelayEndTime;
}

bool UknightMovementComponent::IsLandingMovementLocked() const
{
	return bLandingRecovery || (bLandingActionDelayLocksMovement && IsInLandingActionDelay());
}

void UknightMovementComponent::HandleLandingImpact(float ImpactSpeed)
{
	if (ImpactSpeed < LandingShakeMinSpeed || !CharacterOwner)
	{
		return;
	}
	const float MaxSpeed = FMath::Max(LandingShakeMaxSpeed, LandingShakeMinSpeed + 1.f);
	const float Alpha = FMath::Clamp((ImpactSpeed - LandingShakeMinSpeed) / (MaxSpeed - LandingShakeMinSpeed), 0.f, 1.f);

	if (LandingShake)
	{
		if (APlayerController* const PC = Cast<APlayerController>(CharacterOwner->GetController()))
		{
			PC->ClientStartCameraShake(LandingShake, FMath::Lerp(LandingShakeMinScale, LandingShakeMaxScale, Alpha));
		}
	}

	// (2026-10-22) 착지 소리: 발 밑(캡슐 바닥)에서, 세게 떨어질수록 크게.
	const FVector Feet = CharacterOwner->GetActorLocation() - FVector(0.f, 0.f, CharacterOwner->GetSimpleCollisionHalfHeight());
	if (LandingSound && !UknightCombatLibrary::IsShowcaseMuted(CharacterOwner))
	{
		UGameplayStatics::PlaySoundAtLocation(CharacterOwner, LandingSound, Feet, FMath::Lerp(LandingSoundMinVolume, LandingSoundMaxVolume, Alpha));
	}

	UWorld* const World = GetWorld();
	// 물 위 착지: 발밑이 수면 아래면 흙먼지 대신 발밑 수면에서 물용 흙먼지를 내고 물결을 퍼뜨린다.
	float WaterSurfaceZ = 0.f;
	const bool bOnWater = World && UknightWaterRippleSubsystem::FindWaterSurface(World, Feet, WaterSurfaceZ) && WaterSurfaceZ >= Feet.Z;
	if (bSpawnLandingDust && bOnWater)
	{
		const FVector Center(Feet.X, Feet.Y, WaterSurfaceZ);
		UNiagaraSystem* SplashAsset = LandingWaterSplashEffect;
		if (!SplashAsset)
		{
			SplashAsset = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/Knight/Character/Knights/Effects/NS_Knight_WaterDust.NS_Knight_WaterDust"));
		}
		if (SplashAsset)
		{
			// 매번 조금 돌려 같은 모양이 되풀이되지 않게 한다.
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, SplashAsset, Center, FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f),
				FVector(FMath::Lerp(LandingWaterSplashMinScale, LandingWaterSplashMaxScale, Alpha)), true, true, ENCPoolMethod::AutoRelease);
		}
		if (LandingWaterRippleRadius > 0.f && LandingWaterRippleDepth > 0.f)
		{
			if (UknightWaterRippleSubsystem* const Ripples = World->GetSubsystem<UknightWaterRippleSubsystem>())
			{
				Ripples->AddImpulse(Center, LandingWaterRippleRadius, LandingWaterRippleDepth * FMath::Lerp(0.5f, 1.f, Alpha));
			}
		}
	}
	else if (bSpawnLandingDust && World)
	{
		UNiagaraSystem* DustAsset = LandingDustEffect;
		if (!DustAsset)
		{
			DustAsset = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/Knight/Creatures/Shared/Effects/NS_Monster_GroundDust.NS_Monster_GroundDust"));
		}
		if (DustAsset)
		{
			const float DustScale = FMath::Lerp(LandingDustMinScale, LandingDustMaxScale, Alpha);
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, DustAsset, Feet, CharacterOwner->GetActorRotation(),
				FVector(DustScale), true, true, ENCPoolMethod::AutoRelease);
		}
	}

	// 세게 떨어지면 무게를 받아내느라 잠깐 출발하지 못한다. 퀵스텝·가드 잠금(MoveInputLockCount)과는 따로 둔다.
	if (World && LandingRecoveryMinSpeed > 0.f && LandingRecoveryMaxTime > 0.f && ImpactSpeed >= LandingRecoveryMinSpeed)
	{
		const float RecoveryAlpha = FMath::Clamp((ImpactSpeed - LandingRecoveryMinSpeed) / FMath::Max(MaxSpeed - LandingRecoveryMinSpeed, 1.f), 0.f, 1.f);
		const float Time = FMath::Max(0.05f, LandingRecoveryMaxTime * RecoveryAlpha);
		bLandingRecovery = true;
		World->GetTimerManager().SetTimer(LandingRecoveryTimer, this, &ThisClass::EndLandingRecovery, Time, false);
	}
	UE_LOG(LogTemp, Verbose, TEXT("Knight landing impact %.0f cm/s"), ImpactSpeed);
}

void UknightMovementComponent::EndLandingRecovery()
{
	bLandingRecovery = false;
}

bool UknightMovementComponent::DoJump(bool bReplayingMoves, float DeltaTime)
{
	// 점프 직전에 스탯으로 점프 힘을 정한다. 중량은 점프에 영향을 주지 않는다.
	JumpZVelocity = BaseJumpZVelocity * GetMechAttributeValue(UknightAttributeSet::GetJumpSpeedAttribute(), 1.f);
	return Super::DoJump(bReplayingMoves, DeltaTime);
}

void UknightMovementComponent::OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode)
{
	Super::OnMovementModeChanged(PreviousMovementMode, PreviousCustomMode);
	// 낙하 시작: 점프·날아가기(위로 솟는 속도)인지 턱에서 걸어 내려간 건지와 시작 높이를 적어 둔다(착지 후딜레이 판단).
	if (MovementMode == MOVE_Falling && PreviousMovementMode != MOVE_Falling && UpdatedComponent)
	{
		bFallStartedUpward = Velocity.Z >= LandingLaunchMinUpSpeed;
		FallStartZ = UpdatedComponent->GetComponentLocation().Z;
	}
	// 착지 말고 다른 이유(물·날기 등)로 낙하가 끝나면 떨어지는 자세를 끊는다. 착지는 ProcessLanded가 착지 자세로 바꾼다.
	if (PreviousMovementMode == MOVE_Falling && MovementMode != MOVE_Falling && MovementMode != MOVE_Walking && MovementMode != MOVE_NavWalking)
	{
		StopLedgeFallMontage(LedgeFallBlendIn);
	}
	SyncMovementTags();
}

bool UknightMovementComponent::ShouldHaveSprintTag() const
{
	if (!bWantsToRun || RunLockCount > 0 || !IsMovingOnGround() || IsRunBlockedByLockOn())
	{
		return false;
	}
	// 걷기 최대 속도(스탯·중량 반영)보다 빠를 때만. 제자리에서 Shift만 누르고 있으면 일반 공격이 나간다.
	const float WalkMax = BaseWalkSpeed * GetMechAttributeValue(UknightAttributeSet::GetWalkSpeedAttribute(), 1.f) * GetWeightSpeedFactor();
	return Velocity.SizeSquared2D() > FMath::Square(WalkMax * SprintTagSpeedRatio);
}

void UknightMovementComponent::BlockLockOnTurnFor(const float Seconds)
{
	if (const UWorld* const World = GetWorld(); World && Seconds > 0.f)
	{
		LockOnTurnBlockedUntil = FMath::Max(LockOnTurnBlockedUntil, World->GetTimeSeconds() + Seconds);
	}
}

void UknightMovementComponent::OnMovementUpdated(float DeltaSeconds, const FVector& OldLocation, const FVector& OldVelocity)
{
	Super::OnMovementUpdated(DeltaSeconds, OldLocation, OldVelocity);
	UpdateLedgeFallMontage();

	// 락온 중에는 이동 방향(bOrientRotationToMovement)으로 몸을 돌리지 않고, 항상 락온(패링) 대상을 바라보게 고정·회전한다.
	// 비락온 중 차지 공격(State.Charging) 중에도 이동 키 방향으로 몸이 돌지 않고 화면 중앙(카메라 방향)을 바라본다.
	// └ 화면 중앙을 계속 따라 도는 건 bTurnWhileCharging을 켰을 때만. 기본은 차지 시작·해방 순간에 맞춘 방향으로 고정(락온 중 차지도 같음).
	FVector TargetLocation = FVector::ZeroVector;
	const UknightTargetLockComponent* const TargetLock = CharacterOwner ? CharacterOwner->FindComponentByClass<UknightTargetLockComponent>() : nullptr;
	UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	// (2026-10-20) 칼을 든 전투 상태(State.Combat)일 때만 락온 대상을 보며 옆걸음한다. 칼이 등에 있으면 애님BP가 비전투 이동
	// (앞으로만 걷는 블렌드스페이스)이라, 몸을 대상에 고정하면 옆·뒤로 미끄러진다. 그때는 이동 방향을 본다(카메라 락온은 그대로).
	const bool bLockedOn = TargetLock && TargetLock->GetLockedTargetLocation(TargetLocation)
		&& ASC && ASC->HasMatchingGameplayTag(TAG_State_Combat_Movement);
	const bool bCharging = ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Charging);
	const bool bChargingUnlocked = !bLockedOn && bCharging;
	const bool bGuardingUnlocked = !bLockedOn && ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Guarding);
	// 락온 중이라도 달리는 동안은(bLockOnRunFacesMove) 대상 대신 달리는 방향으로 몸을 돌린다. 걸을 때는 대상을 본다.
	const bool bLockOnRunning = bLockedOn && bLockOnRunFacesMove && !bCharging && IsRunning();
	const bool bFaceLockTarget = bLockedOn && !bLockOnRunning;
	// 공격 도중(RotationLockCount)에도 이동 방향으로 돌지 않는다.
	bOrientRotationToMovement = !bFaceLockTarget && !bChargingUnlocked && !bGuardingUnlocked && RotationLockCount == 0;
	// 차지 중에는 bTurnWhileCharging을 켰을 때만 돈다(끄면 차지 시작·해방 순간에 어빌리티가 맞춘 방향 그대로).
	// 패링 창·패링 뒤 밀려나는 동안·공격 도중(회전 잠금)에는 락온 대상을 따라 돌지 않는다.
	const UWorld* const World = GetWorld();
	const bool bLockOnTurnBlocked = RotationLockCount > 0
		|| (ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Parrying))
		|| (World && World->GetTimeSeconds() < LockOnTurnBlockedUntil);
	const bool bTurnToFace = bCharging ? bTurnWhileCharging : (bFaceLockTarget && !bLockOnTurnBlocked);
	if (bTurnToFace && UpdatedComponent && MoveInputLockCount == 0 && !IsLandingMovementLocked() && !HasAnimRootMotion())
	{
		const bool bBlocked = ASC && (ASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead)
			|| ASC->HasMatchingGameplayTag(knightGameplayTags::State_HitReact));
		if (!bBlocked)
		{
			constexpr float LockOnTurnRate = 540.f;
			float DesiredYaw = UpdatedComponent->GetComponentRotation().Yaw;
			bool bHasDesiredYaw = false;
			if (bLockedOn)
			{
				const FVector ToTarget = (TargetLocation - CharacterOwner->GetActorLocation()).GetSafeNormal2D();
				if (!ToTarget.IsNearlyZero())
				{
					DesiredYaw = ToTarget.Rotation().Yaw;
					bHasDesiredYaw = true;
				}
			}
			else if (const AController* const Controller = CharacterOwner ? CharacterOwner->GetController() : nullptr)
			{
				DesiredYaw = Controller->GetControlRotation().Yaw;
				bHasDesiredYaw = true;
			}
			if (bHasDesiredYaw)
			{
				const FRotator CurrentRotation = UpdatedComponent->GetComponentRotation();
				FRotator NewRotation = CurrentRotation;
				NewRotation.Yaw = FMath::FixedTurn(CurrentRotation.Yaw, DesiredYaw, LockOnTurnRate * DeltaSeconds);
				NewRotation.Pitch = 0.f;
				NewRotation.Roll = 0.f;
				if (!NewRotation.Equals(CurrentRotation, 1e-3f))
				{
					MoveUpdatedComponent(FVector::ZeroVector, NewRotation, false);
				}
			}
		}
	}

	const bool bSprint = ShouldHaveSprintTag();
	if (bSprint != bSprintTagged)
	{
		if (ASC)
		{
			// (2026-10-28) 달리기 시동 소리. 달리기를 꺼다 켜다 해도 SprintStartCooldown마다 한 번만.
			if (bSprint && SprintStartSound && CharacterOwner && GetWorld() && !UknightCombatLibrary::IsShowcaseMuted(CharacterOwner))
			{
				const double Now = GetWorld()->GetTimeSeconds();
				if (Now - LastSprintStartSoundTime >= SprintStartCooldown)
				{
					LastSprintStartSoundTime = Now;
					UGameplayStatics::PlaySoundAtLocation(CharacterOwner, SprintStartSound, CharacterOwner->GetActorLocation(), SprintStartVolume);
				}
			}
			ASC->SetLooseGameplayTagCount(TAG_State_Sprinting, bSprint ? 1 : 0);
			bSprintTagged = bSprint;
		}
	}
}

void UknightMovementComponent::SyncMovementTags() const
{
	UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	if (!ASC)
	{
		return;
	}
	ASC->SetLooseGameplayTagCount(knightGameplayTags::State_Flying, IsInFlight() ? 1 : 0);
	ASC->SetLooseGameplayTagCount(knightGameplayTags::State_Airborne, (IsInFlight() || IsFalling()) ? 1 : 0);
}

void UknightMovementComponent::BlockMoveInput(const FVector& OutDirection, float Seconds, float InputScale)
{
	const UWorld* const World = GetWorld();
	BlockedOutDirection = OutDirection.GetSafeNormal2D();
	BlockedInputUntil = World ? World->GetTimeSeconds() + Seconds : -1.0;
	BlockedInputScale = FMath::Clamp(InputScale, 0.f, 1.f);
}

FVector UknightMovementComponent::ConstrainInputAcceleration(const FVector& InputAcceleration) const
{
	FVector Result = Super::ConstrainInputAcceleration(InputAcceleration);
	BlockedRawInput = Result;
	const UWorld* const World = GetWorld();
	if (World && World->GetTimeSeconds() < BlockedInputUntil && !BlockedOutDirection.IsNearlyZero())
	{
		// 몸 쪽으로 가는 성분은 버리고, 남은 입력은 줄인다.
		const float Along = FVector::DotProduct(Result, BlockedOutDirection);
		if (Along < 0.f)
		{
			Result -= BlockedOutDirection * Along;
		}
		Result *= BlockedInputScale;
	}
	return Result;
}

FRotator UknightMovementComponent::ComputeOrientToMovementRotation(const FRotator& CurrentRotation, float DeltaTime, FRotator& DeltaRotation) const
{
	const UWorld* const World = GetWorld();
	if (World && World->GetTimeSeconds() < BlockedInputUntil && BlockedRawInput.SizeSquared2D() > UE_KINDA_SMALL_NUMBER)
	{
		return BlockedRawInput.GetSafeNormal2D().Rotation();
	}
	return Super::ComputeOrientToMovementRotation(CurrentRotation, DeltaTime, DeltaRotation);
}
