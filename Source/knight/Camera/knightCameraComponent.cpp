#include "Camera/knightCameraComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Camera/knightCameraFadeHandler.h"
#include "Camera/knightCameraMode.h"
#include "Camera/knightCameraOcclusionHandler.h"
#include "Combat/knightTargetLockComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "HAL/IConsoleManager.h"
#include "Interfaces/TargetableInterface.h"

namespace
{
	// 공격 휘두르기 카메라 연출 켜고 끄기(PIE에서 비교용). BP의 bAttackCameraKick과 둘 다 켜져야 동작한다.
	TAutoConsoleVariable<int32> CVarAttackCameraKick(TEXT("knight.Camera.AttackKick"), 1,
		TEXT("1 = 공격 휘두르기 카메라 연출(준비 동작 조임, 휘두를 때 시야각 튐·앞으로 밀기), 0 = 끔."),
		ECVF_Cheat);
}

void UknightCameraComponent::StartAttackWindup(float Strength)
{
	const UWorld* const World = GetWorld();
	if (!World || !bAttackCameraKick || CVarAttackCameraKick.GetValueOnGameThread() == 0)
	{
		return;
	}
	WindupStartTime = World->GetRealTimeSeconds();
	WindupStrength = FMath::Max(0.f, Strength);
}

void UknightCameraComponent::StartAttackSwing(float Strength)
{
	const UWorld* const World = GetWorld();
	if (!World || !bAttackCameraKick || CVarAttackCameraKick.GetValueOnGameThread() == 0)
	{
		return;
	}
	// 남아 있던 조임·앞 공격 연출은 휘두르는 동안 부드럽게 푼다(한 번에 풀면 화면이 툭 끊겼다).
	// (출력을 멤버에 바로 받으면 계산 중에 이전 값을 0으로 덮으므로 임시 변수로 받는다.)
	float CurrentFOV = 0.f;
	float CurrentPush = 0.f;
	EvaluateAttackKick(CurrentFOV, CurrentPush);
	CarriedFOVAtSwing = CurrentFOV;
	CarriedPushAtSwing = CurrentPush;
	WindupStartTime = -1.0;
	SwingStartTime = World->GetRealTimeSeconds();
	SwingStrength = FMath::Max(0.f, Strength);
}

void UknightCameraComponent::EvaluateAttackKick(float& OutFOV, float& OutPush) const
{
	OutFOV = 0.f;
	OutPush = 0.f;
	const UWorld* const World = GetWorld();
	if (!World || !bAttackCameraKick || CVarAttackCameraKick.GetValueOnGameThread() == 0)
	{
		return;
	}
	// 실제 시간 기준: 히트스탑·그로기 슬로 중에도 연출 길이가 바뀌지 않게.
	// 모든 변화는 SmoothStep(천천히 시작해 천천히 멈춤)으로 — 한 프레임에 튀면 인위적으로 보였다.
	const double Now = World->GetRealTimeSeconds();
	if (WindupStartTime >= 0.0 && Now - WindupStartTime < WindupTimeout)
	{
		const float Blend = FMath::SmoothStep(0.f, 1.f, static_cast<float>((Now - WindupStartTime) / WindupBlendTime));
		OutFOV += WindupFOV * WindupStrength * Blend;
	}
	if (SwingStartTime >= 0.0 && Now - SwingStartTime < SwingKickDuration)
	{
		// SwingRiseTime 동안 0 → 최대로 올라가고, 남은 시간 동안 최대 → 0으로 내려온다. 준비 동작 조임은 올라가는 동안 풀린다.
		const float Elapsed = static_cast<float>(Now - SwingStartTime);
		const float Rise = FMath::SmoothStep(0.f, 1.f, Elapsed / SwingRiseTime);
		const float Fall = 1.f - FMath::SmoothStep(0.f, 1.f, (Elapsed - SwingRiseTime) / FMath::Max(SwingKickDuration - SwingRiseTime, KINDA_SMALL_NUMBER));
		const float Kick = SwingStrength * (Elapsed < SwingRiseTime ? Rise : Fall);
		OutFOV += SwingFOV * Kick + CarriedFOVAtSwing * (1.f - Rise);
		OutPush += SwingPush * Kick + CarriedPushAtSwing * (1.f - Rise);
	}
}

UknightCameraComponent::UknightCameraComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	OcclusionHandler = CreateDefaultSubobject<UknightCameraOcclusionHandler>(TEXT("OcclusionHandler"));
	FadeHandler = CreateDefaultSubobject<UknightCameraFadeHandler>(TEXT("FadeHandler"));
}

void UknightCameraComponent::OnRegister()
{
	Super::OnRegister();
	if (!ModeStack)
	{
		ModeStack = NewObject<UknightCameraModeStack>(this);
	}
}

void UknightCameraComponent::OnUnregister()
{
	if (FadeHandler)
	{
		FadeHandler->RestoreAll();
	}
	Super::OnUnregister();
}

void UknightCameraComponent::GetCameraView(float DeltaTime, FMinimalViewInfo& DesiredView)
{
	if (!DefaultCameraMode || !ModeStack)
	{
		Super::GetCameraView(DeltaTime, DesiredView);
		return;
	}

	ModeStack->PushCameraMode(DetermineCameraMode());
	FknightCameraModeView ModeView;
	if (!ModeStack->EvaluateStack(DeltaTime, ModeView))
	{
		Super::GetCameraView(DeltaTime, DesiredView);
		return;
	}

	// 몬스터에 붙으면 카메라를 뒤·위로 빼고 시야각을 넓힌다(벽 판정 전에 빼야 벽에 막힐 때 당겨진다).
	// 락온 모드가 이미 거리를 늘렸으면 CloseTargetMaxArmLength까지 남은 만큼만 뺀다.
	const float CloseTarget = EvaluateCloseTargetAlpha(DeltaTime);
	const float CurrentArm = FVector::Dist(ModeView.PivotLocation, ModeView.Location);
	const float PullBack = FMath::Min(CloseTargetPullBack * CloseTarget, FMath::Max(0.f, CloseTargetMaxArmLength - CurrentArm));
	ModeView.Location += -ModeView.Rotation.Vector() * PullBack + FVector::UpVector * (CloseTargetRaise * CloseTarget);

	const FVector CameraLocation = OcclusionHandler
		? OcclusionHandler->ResolveCameraLocation(GetOwner(), ModeView.PivotLocation, ModeView.Location, DeltaTime, FadeHandler)
		: ModeView.Location;
	if (FadeHandler)
	{
		FadeHandler->UpdateFade(GetOwner(), ModeView.PivotLocation, CameraLocation, DeltaTime);
	}

	// 벽에 막혀 당겨진 만큼 시야각을 넓히고, 공격 휘두르기 연출(시야각 + 앞으로 밀기)을 더한다.
	// 벽 근접과 몬스터 근접은 둘 다 '너무 가까워 좁아 보임'을 푸는 것이라 더하지 않고 큰 쪽만 쓴다(둘 다 켜지면 22도까지 벌어졌다).
	float KickFOV = 0.f;
	float KickPush = 0.f;
	EvaluateAttackKick(KickFOV, KickPush);
	const float CloseUpFOV = FMath::Max(OcclusionHandler ? OcclusionHandler->GetCloseUpExtraFOV() : 0.f, CloseTargetExtraFOV * CloseTarget);
	const float ViewFOV = FMath::Clamp(ModeView.FieldOfView + CloseUpFOV + KickFOV, 5.f, 170.f);
	const FVector ViewLocation = CameraLocation + ModeView.Rotation.Vector() * KickPush;

	// Keep the component transform in sync so anything reading it (audio listener, debug) agrees with the view.
	SetWorldLocationAndRotation(ViewLocation, ModeView.Rotation);
	FieldOfView = ViewFOV;

	DesiredView.Location = ViewLocation;
	DesiredView.Rotation = ModeView.Rotation;
	DesiredView.FOV = ViewFOV;

	DesiredView.OrthoWidth = OrthoWidth;
	DesiredView.OrthoNearClipPlane = OrthoNearClipPlane;
	DesiredView.OrthoFarClipPlane = OrthoFarClipPlane;
	DesiredView.AspectRatio = AspectRatio;
	DesiredView.bConstrainAspectRatio = bConstrainAspectRatio;
	DesiredView.bUseFieldOfViewForLOD = bUseFieldOfViewForLOD;
	DesiredView.ProjectionMode = ProjectionMode;
	DesiredView.PostProcessBlendWeight = PostProcessBlendWeight;
	if (PostProcessBlendWeight > 0.f)
	{
		DesiredView.PostProcessSettings = PostProcessSettings;
	}
}

float UknightCameraComponent::EvaluateCloseTargetAlpha(float DeltaTime)
{
	float Target = 0.f;
	const AActor* const Owner = GetOwner();
	const UWorld* const World = GetWorld();
	if (bCloseTargetFraming && Owner && World)
	{
		// 기준 몬스터: 락온 대상, 아니면 주기적으로 찾은 가장 가까운 몬스터.
		const UknightTargetLockComponent* const TargetLock = Owner->FindComponentByClass<UknightTargetLockComponent>();
		AActor* Candidate = TargetLock ? TargetLock->GetLockedTarget() : nullptr;
		if (!Candidate)
		{
			const double Now = World->GetTimeSeconds();
			if (Now >= NextCloseTargetSearchTime)
			{
				NextCloseTargetSearchTime = Now + 0.25;
				CachedCloseTarget = FindClosestTargetable(Owner, CloseTargetSearchRadius);
			}
			Candidate = CachedCloseTarget.Get();
		}

		const bool bTargetable = Candidate && Candidate->GetClass()->ImplementsInterface(UTargetableInterface::StaticClass())
			&& ITargetableInterface::Execute_CanBeTargeted(Candidate);
		if (bTargetable && CloseTargetStartDistance > CloseTargetFullDistance)
		{
			// 몸 표면까지의 수평 거리(캡슐이 없으면 중심 거리).
			const ACharacter* const TargetCharacter = Cast<ACharacter>(Candidate);
			const float BodyRadius = TargetCharacter && TargetCharacter->GetCapsuleComponent()
				? TargetCharacter->GetCapsuleComponent()->GetScaledCapsuleRadius() : 0.f;
			const float Gap = FVector::Dist2D(Owner->GetActorLocation(), Candidate->GetActorLocation()) - BodyRadius;
			const float Closeness = 1.f - FMath::Clamp((Gap - CloseTargetFullDistance) / (CloseTargetStartDistance - CloseTargetFullDistance), 0.f, 1.f);
			const float SizeScale = FMath::Clamp(ITargetableInterface::Execute_QueryTargetRadius(Candidate) / CloseTargetReferenceRadius, 0.f, 1.f);
			Target = FMath::SmoothStep(0.f, 1.f, Closeness) * SizeScale;
		}
	}
	SmoothedCloseTarget = FMath::FInterpTo(SmoothedCloseTarget, Target, DeltaTime, CloseTargetBlendSpeed);
	return SmoothedCloseTarget;
}

AActor* UknightCameraComponent::FindClosestTargetable(const AActor* Owner, float Radius)
{
	UWorld* const World = Owner ? Owner->GetWorld() : nullptr;
	if (!World || Radius <= 0.f)
	{
		return nullptr;
	}
	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightCameraCloseTarget), false, Owner);
	World->OverlapMultiByObjectType(Overlaps, Owner->GetActorLocation(), FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(Radius), Params);

	AActor* Closest = nullptr;
	float ClosestDistSq = TNumericLimits<float>::Max();
	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* const Actor = Overlap.GetActor();
		if (!Actor || Actor == Owner || !Actor->GetClass()->ImplementsInterface(UTargetableInterface::StaticClass())
			|| !ITargetableInterface::Execute_CanBeTargeted(Actor))
		{
			continue;
		}
		const float DistSq = FVector::DistSquared2D(Owner->GetActorLocation(), Actor->GetActorLocation());
		if (DistSq < ClosestDistSq)
		{
			ClosestDistSq = DistSq;
			Closest = Actor;
		}
	}
	return Closest;
}

TSubclassOf<UknightCameraMode> UknightCameraComponent::DetermineCameraMode() const
{
	const UWorld* const World = GetWorld();
	if (TemporaryMode && World && World->GetTimeSeconds() < TemporaryModeEndTime)
	{
		return TemporaryMode;
	}
	if (const UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner()))
	{
		for (const FknightCameraModeRule& Rule : CameraModeRules)
		{
			if (Rule.CameraMode && Rule.RequiredTag.IsValid() && ASC->HasMatchingGameplayTag(Rule.RequiredTag))
			{
				return Rule.CameraMode;
			}
		}
	}
	return DefaultCameraMode;
}

void UknightCameraComponent::SetTemporaryCameraMode(TSubclassOf<UknightCameraMode> CameraMode, float Duration)
{
	const UWorld* const World = GetWorld();
	if (!CameraMode || !World || Duration <= 0.f)
	{
		return;
	}
	TemporaryMode = CameraMode;
	TemporaryModeEndTime = World->GetTimeSeconds() + Duration;
}

void UknightCameraComponent::ClearTemporaryCameraMode()
{
	TemporaryMode = nullptr;
	TemporaryModeEndTime = 0.0;
}

UknightCameraMode* UknightCameraComponent::GetActiveCameraMode() const
{
	return ModeStack ? ModeStack->GetTopMode() : nullptr;
}
