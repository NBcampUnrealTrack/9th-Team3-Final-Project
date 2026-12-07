#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterGlideAttack.h"
#include "Components/AudioComponent.h"

#include "Raid/knightRaidGameState.h"
#include "AbilitySystemComponent.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_Repeat.h"
#include "Animation/AnimInstance.h"
#include "Camera/knightPlayerCameraManager.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/RootMotionSource.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterAirTurnComponent.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDebug.h"
#include "Monster/knightMonsterHoverComponent.h"
#include "Monster/knightMonsterMovementComponent.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "Sound/SoundAttenuation.h"
#include "System/knightGameplayTags.h"
#include "knight.h"

namespace knightMonsterGlide
{
	constexpr float TickInterval = 1.f / 60.f;
	constexpr float MinAimTime = 0.1f;
	constexpr float MinStrikeLeadTime = .24f;
	// The HUD wave's third beep starts at .78 s. Leave .10 s to press guard.
	constexpr float ParryCueLeadTime = .88f;
	constexpr int32 MaxTicks = 100000;
}

UknightGameplayAbility_MonsterGlideAttack::UknightGameplayAbility_MonsterGlideAttack(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 직접 타깃을 겨누며 움직인다. 발동할 때 따로 몸을 돌리지 않는다.
	bAutoFaceTarget = false;
	Selection.MinRange = 1000.f;
	Selection.MaxRange = 2500.f;
	Selection.MaxAngle = 180.f;
}

void UknightGameplayAbility_MonsterGlideAttack::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	if (!StrikeMontage && Strikes.IsEmpty())
	{
		UE_LOG(LogknightAbility, Error, TEXT("%s has no StrikeMontage or Strikes."), *GetName());
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	const UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	const bool bEnraged = ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged);
	bUseEnragedStrikes = bEnraged && !EnragedStrikes.IsEmpty();
	const TArray<FknightMonsterGlideStrike>& StrikeList = bUseEnragedStrikes ? EnragedStrikes : Strikes;
	StrikesLeft = !StrikeList.IsEmpty() ? StrikeList.Num() : FMath::Max(1, bEnraged ? EnragedStrikeCount : StrikeCount);
	StrikeIndex = 0;
	LandingCue.Stop();
	bLandingCueLocked = false;
	Phase = EPhase::Roar;
	bRearApproachSoundPlayed = false;
	if (bDarkenView && RearApproachSound) UGameplayStatics::PrimeSound(RearApproachSound);
	PhaseTime = 0.f;
	bLanded = false;
	bCircling = false;
	MoveFlashElapsed = -1.f;
	DarkEchoTime = 0.f;
	RearBearingTarget.Reset();
	SetDarkness(bDarkenView);
	if (RoarMontage)
	{
		UAbilityTask_PlayMontageAndWait* const RoarTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, RoarMontage);
		RoarTask->ReadyForActivation();
	}
	UAbilityTask_Repeat* const Task = UAbilityTask_Repeat::RepeatAction(this, knightMonsterGlide::TickInterval, knightMonsterGlide::MaxTicks);
	Task->OnPerformAction.AddDynamic(this, &ThisClass::HandleTick);
	TickTask = Task;
	Task->ReadyForActivation();
}

void UknightGameplayAbility_MonsterGlideAttack::HandleTick(int32 ActionNumber)
{
	// 몬스터 시간으로 센다. 찌르기가 맞아 히트스톱으로 몸이 멈춘 동안 시계만 흐르면 찌르기가 덜 날아간 채 내려앉는다.
	const float DeltaTime = GetMonsterTimeStep(knightMonsterGlide::TickInterval);
	PhaseTime += DeltaTime;
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (!Monster)
	{
		return;
	}
	const UknightMonsterTargetingComponent* const Targeting = Monster->GetTargetingComponent();
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	UknightMonsterMovementComponent* const Movement = Monster->GetMonsterMovementComponent();
	if (bDarknessOn && Target)
	{
		if (RearBearingTarget.Get() != Target)
		{
			// Capture horizontal view once as darkness begins, including all rear passes of this cast.
			const APawn* const Pawn = Cast<APawn>(Target);
			const float Yaw = Pawn && Pawn->GetController() ? Pawn->GetControlRotation().Yaw : Target->GetActorRotation().Yaw;
			RearBearing = -FRotator(0.f, Yaw, 0.f).Vector();
			RearBearingTarget = Target;
			UE_LOG(LogknightAI, Verbose, TEXT("%s: ambush rear bearing locked at %.1f degrees."), *Monster->GetName(), RearBearing.Rotation().Yaw);
		}
		UpdateDarkEcho(*Monster);
	}

	switch (Phase)
	{
	case EPhase::Roar:
	case EPhase::Turn:
	{
		if (Movement && Target)
		{
			Movement->TurnTowards(Target->GetActorLocation(), DeltaTime, TurnRate, 2.f);
		}
		const float HoldTime = Phase == EPhase::Roar ? (bDarkenView ? FMath::Max(RoarTime, DarknessHoldTime) : RoarTime) : TurnTime;
		const bool bCircleNextStrike = ShouldCircleForNextStrike();
		// 포효 중에는 어둠이 다 덮인 뒤(CircleStartTime)부터, 찌르기 사이에는 바로 돈다.
		if (Target && bCircleNextStrike && (Phase == EPhase::Turn || PhaseTime >= CircleStartTime))
		{
			const bool bWasCircling = bCircling;
			UpdateCircle(*Monster, *Target, HoldTime);
			if (!bWasCircling && bCircling && bDarkenView && MoveFlashTime > 0.f && MoveFlashStrength > 0.f)
			{
				MoveFlashElapsed = 0.f;
			}
		}
		if (MoveFlashElapsed >= 0.f)
		{
			const float FlashProgress = MoveFlashElapsed / MoveFlashTime;
			SetWarning(FlashProgress < 1.f ? MoveFlashStrength * (1.f - FlashProgress * FlashProgress) : 0.f);
			MoveFlashElapsed = FlashProgress < 1.f ? MoveFlashElapsed + DeltaTime : -1.f;
		}
		if (bDarkenView && Target && RearApproachSound && !bRearApproachSoundPlayed && HoldTime - PhaseTime <= knightMonsterGlide::ParryCueLeadTime)
		{
			const FknightMonsterGlideStrike Next = GetStrike(StrikeIndex);
			const float Travel = FMath::Max(0.f, float(FVector::Dist2D(Monster->GetActorLocation(), Target->GetActorLocation())) - Next.Reach);
			float Start = FMath::Clamp(Next.StabTime - Travel / FMath::Max(MinGlideSpeed, UE_SMALL_NUMBER), 0.f, Next.StabTime);
			if (HomingTurnRate > 0.f && HomingMaxSpeed > 0.f) Start = FMath::Min(Start, GetLatestAimStart(Next));
			// During the circle, estimate contact at the stab pose the glide is aimed at.
			// The tail's damage window opens before it reaches the player.
			const float ContactTime = FMath::Clamp(Next.StabTime, Next.HitStartTime, Next.HitEndTime);
			TryPlayParryCue(*Monster, HoldTime - PhaseTime + ContactTime - Start);
		}
		if (PhaseTime >= HoldTime)
		{
			StartStrike();
		}
		else if (Target && LandingCue.IsConfigured())
		{
			const FVector Point = Target->GetActorLocation();
			const FVector Direction = (Point - Monster->GetActorLocation()).GetSafeNormal2D(UE_SMALL_NUMBER, Monster->GetActorForwardVector());
			LandingCue.Preview(*Monster, Point, Direction, GetStrike(StrikeIndex).HitRadius, FMath::Clamp(PhaseTime / HoldTime, 0.f, 1.f), DeltaTime);
		}
		else
		{
			LandingCue.Stop();
		}
		break;
	}
	case EPhase::Strike:
	{
		const float Stab = CurrentStrike.StabTime;
		const float LockTime = Stab - HomingLockTime;
		SetSilhouette(SilhouetteLeadTime > 0.f && PhaseTime >= Stab - SilhouetteLeadTime && PhaseTime < Stab);
		if (bDarkenView && WarningStartStrength > 0.f)
		{
			// 날아들기 시작하면 희미하게 켜서 방향을 고정하는 순간 가장 진하고, 찌르는 순간 끈다.
			const float Progress = FMath::Clamp((PhaseTime - StrikeStartTime) / FMath::Max(LockTime - StrikeStartTime, 0.05f), 0.f, 1.f);
			const bool bBeforeStab = PhaseTime < Stab;
			SetWarning(bBeforeStab && WarningStartStrength > 0.f ? FMath::Lerp(WarningStartStrength, 1.f, Progress * Progress) : 0.f);
		}
		if (bDarkenView && Target) TryPlayParryCue(*Monster, CurrentStrike.HitStartTime - PhaseTime);
		if (Target && bDarkenView && HomingTurnRate > 0.f && PhaseTime < LockTime)
		{
			// 고정되는 순간부터 찌르는 순간까지 타깃이 지금처럼 움직인다고 보고 그 자리를 겨눈다.
			const float Remaining = FMath::Max(Stab - PhaseTime, knightMonsterGlide::TickInterval);
			FVector TargetVelocity = Target->GetVelocity();
			TargetVelocity.Z = 0.f;
			const FVector Aim = Target->GetActorLocation() + TargetVelocity * FMath::Min(Remaining, HomingLockTime);
			const FVector ToAim = Aim - Monster->GetActorLocation();
			const FRotator Heading = FMath::RInterpConstantTo(GlideDirection.Rotation(), ToAim.GetSafeNormal2D(UE_SMALL_NUMBER, GlideDirection).Rotation(),
				DeltaTime, HomingTurnRate);
			GlideDirection = Heading.Vector();
			Monster->SetActorRotation(Heading);
			if (HomingMaxSpeed > 0.f)
			{
				// 남은 시간에 꼬리 끝(몸 앞 TailReach)이 겨눈 곳에 닿는 속도.
				const float MinSpeed = bShortApproach ? -HomingMaxSpeed : HomingMinSpeed;
				GlideSpeed = FMath::Clamp((static_cast<float>(ToAim.Size2D()) - CurrentStrike.Reach) / Remaining, MinSpeed, FMath::Max(HomingMinSpeed, HomingMaxSpeed));
			}
			SetGlideVelocity(GlideDirection * GlideSpeed);
		}
		UpdateStrikeLandingCue(*Monster, Target, DeltaTime);
		if (PhaseTime >= CurrentStrike.HitStartTime && PhaseTime <= CurrentStrike.HitEndTime)
		{
			ApplyHits();
			if (!IsActive())
			{
				return;
			}
		}
		if (bShortApproach && PhaseTime >= Stab)
		{
			// 간격을 벌리는 이동은 찌르는 순간까지다. 이후에는 기존처럼 앞으로 지나간다.
			bShortApproach = false;
			GlideSpeed = FMath::Max(GlideSpeed, MinGlideSpeed);
			SetGlideVelocity(GlideDirection * GlideSpeed);
		}
		if (PhaseTime >= StrikeEndTime)
		{
			LandingCue.Stop();
			SetNoFlinch(false);
			++StrikeIndex;
			if (--StrikesLeft > 0)
			{
				Phase = EPhase::Turn;
				bRearApproachSoundPlayed = false;
				PhaseTime = 0.f;
				// 등 뒤로 돌 때는 공중으로 올라가 어둠 밖으로 사라졌다가 다음 찌르기에서 다시 내려온다.
				UknightMonsterHoverComponent* const Hover = ShouldCircleForNextStrike() ? Monster->FindComponentByClass<UknightMonsterHoverComponent>() : nullptr;
				if (Hover)
				{
					Hover->SetAirborne(true, FMath::Max(0.1f, TurnTime * 0.5f));
				}
			}
			else if (bLand)
			{
				StartLand();
			}
			else
			{
				StartRise();
			}
		}
		break;
	}
	case EPhase::Rise:
		if (PhaseTime >= RiseTime)
		{
			EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, false);
		}
		break;
	case EPhase::Land:
		if (PhaseTime >= LandHoldTime)
		{
			Phase = EPhase::GetUp;
			SetGettingUp(true);
			if (!GetUpMontage)
			{
				HandleGetUpFinished();
				return;
			}
			UAbilityTask_PlayMontageAndWait* const GetUpTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, GetUpMontage, GetUpPlayRate);
			GetUpTask->OnCompleted.AddDynamic(this, &ThisClass::HandleGetUpFinished);
			GetUpTask->OnBlendOut.AddDynamic(this, &ThisClass::HandleGetUpFinished);
			GetUpTask->OnInterrupted.AddDynamic(this, &ThisClass::HandleGetUpFinished);
			GetUpTask->OnCancelled.AddDynamic(this, &ThisClass::HandleGetUpFinished);
			GetUpTask->ReadyForActivation();
		}
		break;
	case EPhase::GetUp:
		break;
	}
}

float UknightGameplayAbility_MonsterGlideAttack::GetLatestAimStart(const FknightMonsterGlideStrike& Strike) const
{
	return FMath::Max(0.f, FMath::Min(Strike.StabTime - HomingLockTime - knightMonsterGlide::MinAimTime, Strike.HitStartTime - knightMonsterGlide::MinStrikeLeadTime));
}

void UknightGameplayAbility_MonsterGlideAttack::TryPlayParryCue(AknightMonsterCharacterBase& Monster, float SecondsUntilHit)
{
	if (!RearApproachSound || bRearApproachSoundPlayed || SecondsUntilHit > knightMonsterGlide::ParryCueLeadTime) return;
	USkeletalMeshComponent* Mesh = Monster.GetMesh();
	const FName Socket = Mesh->DoesSocketExist(WarningBone) ? WarningBone : NAME_None;
	ParryCueAudio = UGameplayStatics::SpawnSoundAttached(RearApproachSound, Mesh, Socket, FVector::ZeroVector,
		EAttachLocation::KeepRelativeOffset, true, 1.f, 1.f, 0.f, CircleFlapAttenuation);
	bRearApproachSoundPlayed = true;
}

void UknightGameplayAbility_MonsterGlideAttack::StartStrike()
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	Phase = EPhase::Strike;
	CurrentStrike = GetStrike(StrikeIndex);
	bLandingCueLocked = false;
	const float Stab = CurrentStrike.StabTime;
	HitActors.Reset();
	SetNoFlinch(true);

	// 시작하는 순간의 타깃 위치로 고정한다. 꼬리 끝이 StabTime에 그곳에 오는 속도로 날고, 지나간 뒤에도 같은 속도를 유지한다.
	// 어둠 속에서는 속도만 고정하고 방향은 HandleTick이 찌르기 직전까지 꺾는다.
	bCircling = false;
	MoveFlashElapsed = -1.f;
	FVector Direction = Monster->GetActorForwardVector().GetSafeNormal2D();
	float Travel = 0.f;
	if (Target)
	{
		const FVector ToTarget = Target->GetActorLocation() - Monster->GetActorLocation();
		Direction = ToTarget.GetSafeNormal2D(UE_SMALL_NUMBER, Direction);
		Travel = static_cast<float>(ToTarget.Size2D()) - CurrentStrike.Reach;
	}
	const float ForwardTravel = FMath::Max(Travel, 0.f);
	float Speed = FMath::Max(ForwardTravel / Stab, MinGlideSpeed);
	// 최소 속도로 날면 일찍 도착하므로 그만큼 몽타주 앞부분을 건너뛴다. 판정 시각은 몽타주 시간 그대로다.
	float StartPosition = FMath::Clamp(Stab - ForwardTravel / FMath::Max(Speed, UE_SMALL_NUMBER), 0.f, Stab);
	const float LatestAimStart = GetLatestAimStart(CurrentStrike);
	bShortApproach = Target && bDarkenView && HomingTurnRate > 0.f && HomingMaxSpeed > 0.f && StartPosition > LatestAimStart;
	if (bShortApproach)
	{
		// 조준 고정과 활성 프레임을 건너뛰지 않는다. 이미 꼬리 사거리 안이면 찌르기 전까지 간격을 벌린다.
		StartPosition = LatestAimStart;
		Speed = FMath::Clamp(Travel / FMath::Max(Stab - StartPosition, knightMonsterGlide::TickInterval), -HomingMaxSpeed, HomingMaxSpeed);
	}
	PhaseTime = StartPosition;
	StrikeStartTime = StartPosition;
	Monster->SetActorRotation(Direction.Rotation());
	if (CurrentStrike.Montage)
	{
		UAbilityTask_PlayMontageAndWait* const StrikeTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, CurrentStrike.Montage,
			1.f, NAME_None, true, 1.f, StartPosition);
		StrikeTask->ReadyForActivation();
	}
	// 마지막이 아니면 타깃 너머 RepassDistance까지 지나간다(찌르는 순간 몸은 타깃 Reach 앞).
	const float PassSpeed = FMath::Max3(Speed, MinGlideSpeed, UE_KINDA_SMALL_NUMBER);
	const float AfterStab = StrikesLeft > 1 ? (CurrentStrike.Reach + RepassDistance) / PassSpeed : PassTime;
	StrikeEndTime = Stab + AfterStab;
	GlideDirection = Direction;
	GlideSpeed = Speed;
	StartGlideForce(Direction * Speed, StrikeEndTime - StartPosition);
	// 꼬리가 바닥 가까이의 타깃에 닿도록 찌르는 순간까지 낮게 내려온다.
	if (UknightMonsterHoverComponent* const Hover = Monster->FindComponentByClass<UknightMonsterHoverComponent>())
	{
		Hover->SetAirborne(false, FMath::Max(0.1f, Stab - StartPosition));
	}
	UE_LOG(LogknightAI, Log, TEXT("%s: glide strike at %.0f cm/s from %.2f s, %d left."), *GetNameSafe(Monster), Speed, StartPosition, StrikesLeft - 1);
}

void UknightGameplayAbility_MonsterGlideAttack::UpdateStrikeLandingCue(ACharacter& Character, const AActor* Target, float DeltaTime)
{
	if (!LandingCue.IsConfigured())
	{
		return;
	}
	if (PhaseTime > CurrentStrike.HitEndTime || (!Target && !bLandingCueLocked))
	{
		LandingCue.Stop();
		return;
	}
	const float Stab = CurrentStrike.StabTime;
	const float LockTime = bDarkenView && HomingTurnRate > 0.f ? FMath::Max(StrikeStartTime, Stab - HomingLockTime) : StrikeStartTime;
	if (PhaseTime < LockTime)
	{
		LandingCue.Preview(Character, Target->GetActorLocation(), GlideDirection, CurrentStrike.HitRadius, 1.f, DeltaTime);
		return;
	}
	if (!bLandingCueLocked)
	{
		// 마지막으로 확정된 방향·속도로 찌르는 순간의 꼬리 위치를 예측한다. 판정 자체는 기존 소켓을 쓴다.
		const FVector Point = Character.GetActorLocation() + GlideDirection * (GlideSpeed * FMath::Max(0.f, Stab - PhaseTime) + CurrentStrike.Reach);
		LandingCue.Lock(Character, Point, GlideDirection, CurrentStrike.HitRadius);
		bLandingCueLocked = true;
	}
	LandingCue.UpdateLocked(CurrentStrike.HitRadius, FMath::Clamp((PhaseTime - LockTime) / FMath::Max(Stab - LockTime, 0.01f), 0.f, 1.f));
}

void UknightGameplayAbility_MonsterGlideAttack::StartLand()
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (UknightMonsterAirTurnComponent* const AirTurn = Monster ? Monster->FindComponentByClass<UknightMonsterAirTurnComponent>() : nullptr)
	{
		AirTurn->EndAirTurnNow(0.3f);
	}
	bLanded = true;
	SetDarkness(false);
	SetCollapsed(true);
	// 분노 마무리로 StateTree 밖에서 발동했으면, 지쳐 떨어진 뒤 일어날 때까지 그 자리에 있게 한다(누운 채 플레이어 쪽으로 걸어가지 않게).
	// StateTree가 발동한 활공은 공격 상태가 이미 붙잡아 둔다. HoldPosition을 붙이면 StateTree가 반응으로 보고 이 어빌리티를 취소한다.
	const UAbilitySystemComponent* const HoldASC = GetAbilitySystemComponentFromActorInfo();
	if (HoldASC && HoldASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_EnrageFinale))
	{
		BeginHoldPosition();
	}
	Phase = EPhase::Land;
	PhaseTime = 0.f;
	if (!LandMontage)
	{
		HandleGetUpFinished();
		return;
	}
	UAbilityTask_PlayMontageAndWait* const LandTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, LandMontage);
	LandTask->ReadyForActivation();
	UE_LOG(LogknightAI, Log, TEXT("%s: glide ends, exhausted landing."), *GetNameSafe(Monster));
}

void UknightGameplayAbility_MonsterGlideAttack::StartRise()
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	SetDarkness(false);
	Phase = EPhase::Rise;
	PhaseTime = 0.f;
	if (UknightMonsterHoverComponent* const Hover = Monster ? Monster->FindComponentByClass<UknightMonsterHoverComponent>() : nullptr)
	{
		Hover->SetAirborne(true, RiseTime);
	}
	if (RiseMontage)
	{
		UAbilityTask_PlayMontageAndWait* const RiseTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, RiseMontage);
		RiseTask->ReadyForActivation();
	}
	UE_LOG(LogknightAI, Log, TEXT("%s: glide ends, rising back to the air turn."), *GetNameSafe(Monster));
}

FknightMonsterGlideStrike UknightGameplayAbility_MonsterGlideAttack::GetStrike(int32 Index) const
{
	const TArray<FknightMonsterGlideStrike>& StrikeList = bUseEnragedStrikes ? EnragedStrikes : Strikes;
	if (!StrikeList.IsEmpty())
	{
		return StrikeList[FMath::Clamp(Index, 0, StrikeList.Num() - 1)];
	}
	FknightMonsterGlideStrike Strike;
	Strike.Montage = StrikeMontage;
	Strike.StabTime = StabTime;
	Strike.Reach = TailReach;
	Strike.HitSocket = HitSocket;
	Strike.HitRadius = HitRadius;
	Strike.HitStartTime = HitStartTime;
	Strike.HitEndTime = HitEndTime;
	// 단일 값이면 첫 찌르기만 등 뒤에서 한다(분노 연속 찌르기는 지나간 뒤 돌아서 바로).
	Strike.bFromBehind = Index == 0;
	return Strike;
}

bool UknightGameplayAbility_MonsterGlideAttack::ShouldCircleForNextStrike() const
{
	return bDarkenView && BehindDistance > 0.f && GetStrike(StrikeIndex).bFromBehind;
}

void UknightGameplayAbility_MonsterGlideAttack::HandleGetUpFinished()
{
	if (IsActive())
	{
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, false);
	}
}

void UknightGameplayAbility_MonsterGlideAttack::ApplyHits()
{
	AActor* const Avatar = GetAvatarActorFromActorInfo();
	const USkeletalMeshComponent* const Mesh = GetCurrentActorInfo() ? GetCurrentActorInfo()->SkeletalMeshComponent.Get() : nullptr;
	if (!Avatar)
	{
		return;
	}
	FVector Center = Mesh && Mesh->DoesSocketExist(CurrentStrike.HitSocket) ? Mesh->GetSocketLocation(CurrentStrike.HitSocket) : Avatar->GetActorLocation();
	// 꼬리 끝이 타깃 머리 위로 지나가면 타깃 쪽으로 HitDropToTarget까지 내려서 판정한다(타깃 몸 중심 아래로는 내리지 않는다).
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Avatar);
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	if (const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr; Target && HitDropToTarget > 0.f)
	{
		const double TargetZ = Target->GetActorLocation().Z;
		if (Center.Z > TargetZ)
		{
			Center.Z = FMath::Max(TargetZ, Center.Z - HitDropToTarget);
		}
	}
	const int32 NewHits = UknightCombatLibrary::ApplyAreaMeleeHits(Avatar, Center, FCollisionShape::MakeSphere(CurrentStrike.HitRadius), HitParams, HitActors,
		[](const AActor&) { return true; },
		[this](AActor& Target, EknightHitOutcome Outcome)
		{
			if (Outcome == EknightHitOutcome::Parried)
			{
				LandingCue.Stop();
			}
			HandleGuardPush(Target, Outcome);
		});
	CheckNearMiss(Center, CurrentStrike.HitRadius, HitActors);
#if ENABLE_DRAW_DEBUG
	if (knightMonsterDebug::ShouldDrawAttacks())
	{
		DrawDebugSphere(GetWorld(), Center, CurrentStrike.HitRadius, 16, NewHits == 0 ? FColor::Red : FColor::Magenta, false, knightMonsterGlide::TickInterval, 0, 3.f);
	}
#endif
}

void UknightGameplayAbility_MonsterGlideAttack::SetNoFlinch(bool bOn)
{
	UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC || bOn == bNoFlinchApplied)
	{
		return;
	}
	if (bOn)
	{
		ASC->AddLooseGameplayTag(knightGameplayTags::State_Monster_NoFlinch);
	}
	else
	{
		ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_NoFlinch);
	}
	bNoFlinchApplied = bOn;
}

void UknightGameplayAbility_MonsterGlideAttack::SetGettingUp(bool bOn)
{
	UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC || bOn == bGettingUpApplied)
	{
		return;
	}
	if (bOn)
	{
		ASC->AddLooseGameplayTag(knightGameplayTags::State_Monster_GettingUp);
	}
	else
	{
		ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_GettingUp);
	}
	bGettingUpApplied = bOn;
}

void UknightGameplayAbility_MonsterGlideAttack::SetCollapsed(bool bOn)
{
	UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC || bOn == bCollapsedApplied)
	{
		return;
	}
	if (bOn)
	{
		ASC->AddLooseGameplayTag(knightGameplayTags::State_Monster_Collapsed);
	}
	else
	{
		ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_Collapsed);
	}
	bCollapsedApplied = bOn;
}

void UknightGameplayAbility_MonsterGlideAttack::UpdateCircle(AknightMonsterCharacterBase& Monster, const AActor& Target, float HoldTime)
{
	const float Remaining = HoldTime - PhaseTime;
	if (Remaining <= 0.f)
	{
		return;
	}
	// 타깃 둘레를 각도·반지름을 함께 좁혀 가며 돌아, 남은 시간 안에 등 뒤 지점에 닿는다. 타깃의 이동과 벽까지의 거리는 갱신하고, 진입 방위는 암전 시작 시점의 값을 쓴다.
	const FVector Center = Target.GetActorLocation();
	const FVector From = Monster.GetActorLocation() - Center;
	const FVector To = GetBehindLocation(Monster, Target) - Center;
	const float DeltaTime = FMath::Max(GetMonsterTimeStep(knightMonsterGlide::TickInterval), UE_KINDA_SMALL_NUMBER);
	const float Step = FMath::Min(1.f, DeltaTime / Remaining);
	const float FromAngle = FMath::Atan2(From.Y, From.X);
	const float Angle = FromAngle + FMath::FindDeltaAngleRadians(FromAngle, FMath::Atan2(To.Y, To.X)) * Step;
	const float Radius = FMath::Lerp(static_cast<float>(From.Size2D()), static_cast<float>(To.Size2D()), Step);
	const FVector Next = Center + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Radius;
	FVector Velocity = (Next - Monster.GetActorLocation()) / DeltaTime;
	Velocity.Z = 0.f;
	Velocity = Velocity.GetClampedToMaxSize(CircleMaxSpeed);
	if (!bCircling)
	{
		bCircling = true;
		CircleFlapTime = 0.f;
		StartGlideForce(Velocity, Remaining + 0.5f);
		UE_LOG(LogknightAI, Log, TEXT("%s: glide circles behind the target in the dark (%.2f s)."), *Monster.GetName(), Remaining);
	}
	else
	{
		SetGlideVelocity(Velocity);
	}
	CircleFlapTime -= knightMonsterGlide::TickInterval;
	if (CircleFlapSound && CircleFlapTime <= 0.f)
	{
		CircleFlapTime = CircleFlapInterval;
		UGameplayStatics::SpawnSoundAttached(CircleFlapSound, Monster.GetMesh(), NAME_None, FVector::ZeroVector, EAttachLocation::KeepRelativeOffset,
			false, 1.f, 1.f, 0.f, CircleFlapAttenuation);
	}
#if ENABLE_DRAW_DEBUG
	if (knightMonsterDebug::ShouldDrawAttacks())
	{
		DrawDebugSphere(GetWorld(), Center + To, 100.f, 12, FColor::Yellow, false, knightMonsterGlide::TickInterval, 0, 3.f);
	}
#endif
}

FVector UknightGameplayAbility_MonsterGlideAttack::GetBehindLocation(const AknightMonsterCharacterBase& Monster, const AActor& Target) const
{
	FVector Start = Target.GetActorLocation();
	Start.Z = Monster.GetActorLocation().Z;
	FVector Goal = Start + RearBearing * BehindDistance;
	// 벽 너머로 가지 않게 벽 앞(몸 반지름만큼)에서 멈춘다.
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(GlideBehind), false, &Monster);
	Params.AddIgnoredActor(&Target);
	if (GetWorld()->LineTraceSingleByChannel(Hit, Start, Goal, ECC_WorldStatic, Params))
	{
		Goal = Hit.Location - RearBearing * Monster.GetSimpleCollisionRadius();
	}
	return Goal;
}

void UknightGameplayAbility_MonsterGlideAttack::UpdateDarkEcho(AknightMonsterCharacterBase& Monster)
{
	DarkEchoTime -= knightMonsterGlide::TickInterval;
	if (!DarkEchoSound || DarkEchoTime > 0.f)
	{
		return;
	}
	DarkEchoTime = FMath::RandRange(DarkEchoInterval.Min, DarkEchoInterval.Max);
	UGameplayStatics::SpawnSoundAttached(DarkEchoSound, Monster.GetMesh(), WarningBone, FVector::ZeroVector,
		EAttachLocation::KeepRelativeOffset, true, DarkEchoVolume, FMath::RandRange(DarkEchoPitch.Min, DarkEchoPitch.Max), 0.f, CircleFlapAttenuation);
}

void UknightGameplayAbility_MonsterGlideAttack::StartGlideForce(const FVector& Velocity, float Duration)
{
	StopGlideForce();
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UCharacterMovementComponent* const Movement = Monster ? Monster->GetCharacterMovement() : nullptr;
	if (!Movement)
	{
		return;
	}
	// 방향을 매 틱 바꿔야 해서 루트 모션 태스크 대신 소스를 직접 들고 Force를 고친다.
	const TSharedPtr<FRootMotionSource_ConstantForce> Force = MakeShared<FRootMotionSource_ConstantForce>();
	Force->InstanceName = TEXT("Glide");
	Force->AccumulateMode = ERootMotionAccumulateMode::Override;
	Force->Priority = 5;
	Force->Force = Velocity;
	Force->Duration = Duration;
	Force->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::SetVelocity;
	Force->FinishVelocityParams.SetVelocity = FVector::ZeroVector;
	GlideForceID = Movement->ApplyRootMotionSource(Force);
}

void UknightGameplayAbility_MonsterGlideAttack::SetGlideVelocity(const FVector& Velocity)
{
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UCharacterMovementComponent* const Movement = Monster ? Monster->GetCharacterMovement() : nullptr;
	const TSharedPtr<FRootMotionSource> Source = Movement && GlideForceID != 0 ? Movement->GetRootMotionSourceByID(GlideForceID) : nullptr;
	if (Source.IsValid())
	{
		static_cast<FRootMotionSource_ConstantForce*>(Source.Get())->Force = Velocity;
	}
}

void UknightGameplayAbility_MonsterGlideAttack::StopGlideForce()
{
	if (GlideForceID == 0)
	{
		return;
	}
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (UCharacterMovementComponent* const Movement = Monster ? Monster->GetCharacterMovement() : nullptr)
	{
		if (Movement->GetRootMotionSourceByID(GlideForceID).IsValid())
		{
			Movement->RemoveRootMotionSourceByID(GlideForceID);
			Movement->Velocity = FVector::ZeroVector;
		}
	}
	GlideForceID = 0;
}

void UknightGameplayAbility_MonsterGlideAttack::SetDarkness(bool bOn)
{
	if (bOn == bDarknessOn)
	{
		return;
	}
	if (!bOn)
	{
		SetSilhouette(false);
	}
	UPrimitiveComponent* const Mesh = GetCurrentActorInfo() ? GetCurrentActorInfo()->SkeletalMeshComponent.Get() : nullptr;
	AknightPlayerCameraManager::ForEachLocalCamera(GetAvatarActorFromActorInfo(), [Mesh, bOn](AknightPlayerCameraManager& Camera)
	{
		if (bOn)
		{
			Camera.StartDarkness(Mesh);
		}
		else
		{
			Camera.StopDarkness(Mesh);
		}
	});
	bDarknessOn = bOn;
	if (bOn && !DarknessHintVoice.IsNull())
	{
		if (auto* Raid = GetWorld()->GetGameState<AknightRaidGameState>())
		{
			Raid->AnnounceBossHintOnce(DarknessHintVoice);
		}
	}
}

void UknightGameplayAbility_MonsterGlideAttack::SetWarning(float Strength)
{
	const AActor* const Avatar = GetAvatarActorFromActorInfo();
	const USkeletalMeshComponent* const Mesh = GetCurrentActorInfo() ? GetCurrentActorInfo()->SkeletalMeshComponent.Get() : nullptr;
	if (!Avatar || !bDarknessOn)
	{
		return;
	}
	// 메시는 낮게 내려오거나 떠오르므로 캡슐 대신 몸통(WarningBone)에 띄운다.
	const FVector Location = Mesh && Mesh->DoesSocketExist(WarningBone) ? Mesh->GetSocketLocation(WarningBone) : Avatar->GetActorLocation();
	AknightPlayerCameraManager::ForEachLocalCamera(Avatar, [Mesh, Location, Strength](AknightPlayerCameraManager& Camera)
	{
		Camera.SetDarknessWarning(Mesh, Location, Strength, 0.f, false);
	});
}

void UknightGameplayAbility_MonsterGlideAttack::SetSilhouette(bool bOn)
{
	bOn &= bDarknessOn;
	if (bOn == bSilhouetteOn)
	{
		return;
	}
	const UPrimitiveComponent* const Mesh = GetCurrentActorInfo() ? GetCurrentActorInfo()->SkeletalMeshComponent.Get() : nullptr;
	AknightPlayerCameraManager::ForEachLocalCamera(GetAvatarActorFromActorInfo(), [Mesh, bOn](AknightPlayerCameraManager& Camera)
	{
		Camera.SetDarknessSilhouette(Mesh, bOn);
	});
	bSilhouetteOn = bOn;
}

void UknightGameplayAbility_MonsterGlideAttack::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (ParryCueAudio.IsValid()) ParryCueAudio->Stop();
	ParryCueAudio.Reset();
	if (TickTask.IsValid())
	{
		TickTask->EndTask();
	}
	TickTask.Reset();
	LandingCue.Stop();
	StopGlideForce();
	SetNoFlinch(false);
	SetDarkness(false);
	SetCollapsed(false);
	SetGettingUp(false);

	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UknightMonsterAirTurnComponent* const AirTurn = Monster ? Monster->FindComponentByClass<UknightMonsterAirTurnComponent>() : nullptr;
	if (AirTurn && bLanded)
	{
		// 탈진 착지(딜 타임)가 끝난 뒤부터 지상 턴을 센다.
		AirTurn->RestartGroundTurn();
	}
	else if (AirTurn && AirTurn->IsAirborne() && !Monster->IsDead())
	{
		// 착지 전에 끊겼다(격추가 아닌 다른 반응). 공중 높이로 돌아간다.
		const UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
		UknightMonsterHoverComponent* const Hover = Monster->FindComponentByClass<UknightMonsterHoverComponent>();
		if (Hover && !(ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_HitReact_Knockdown)))
		{
			Hover->SetAirborne(true, 1.f);
		}
	}
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
