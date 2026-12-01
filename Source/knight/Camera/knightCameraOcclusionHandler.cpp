#include "Camera/knightCameraOcclusionHandler.h"

#include "Camera/knightCameraFadeHandler.h"
#include "Combat/knightCombatLibrary.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/PrimitiveComponent.h"
#include "GameFramework/Character.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Interfaces/TargetableInterface.h"
#include "Environment/knightWaterRippleSubsystem.h"
#include "WaterBodyActor.h"

FVector UknightCameraOcclusionHandler::ResolveCameraLocation(const AActor* ViewOwner, const FVector& Pivot, const FVector& DesiredLocation, float DeltaTime,
	const UknightCameraFadeHandler* FadeHandler)
{
	UWorld* const World = ViewOwner ? ViewOwner->GetWorld() : nullptr;
	if (!World)
	{
		return DesiredLocation;
	}

	const float EffectiveProbeRadius = GetEffectiveProbeRadius();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightCameraOcclusion), false, ViewOwner);
	TArray<AActor*> Attached;
	ViewOwner->GetAttachedActors(Attached);
	Params.AddIgnoredActors(Attached);

	// 카메라를 막지 않는 것: 몬스터(페이드 핸들러가 처리), 반투명해지는 바위·지형(페이드 핸들러가 처리),
	// 물(아래 수면 높이 제한), 보이지 않는 벽.
	const auto IsIgnoredHit = [this, FadeHandler, ViewOwner, &DesiredLocation, EffectiveProbeRadius](const FHitResult& Hit)
	{
		const AActor* const Actor = Hit.GetActor();
		if (bIgnoreTargetableActors && Cast<ITargetableInterface>(Actor))
		{
			return true;
		}
		// 반투명해지는 바위는 카메라를 당기지 않는다. 단, 카메라 자리가 그 바위 안(또는 표면에 바짝)이면 당긴다.
		// 바위 안에 들어가면 안쪽 면이 그려지지 않아 바위가 통째로 사라져 보였다.
		if (FadeHandler && FadeHandler->IsPassThroughOccluder(Hit.GetComponent(), ViewOwner)
			&& !Hit.GetComponent()->OverlapComponent(DesiredLocation, FQuat::Identity, FCollisionShape::MakeSphere(EffectiveProbeRadius * PassThroughSurfaceMarginScale)))
		{
			return true;
		}
		if (bIgnoreWaterInSweep && Cast<AWaterBody>(Actor))
		{
			return true;
		}
		const UPrimitiveComponent* const Component = Hit.GetComponent();
		const bool bInvisible = UknightCombatLibrary::IsInvisibleBlocker(Hit);
		// 바위 경계를 따라 둘러친 투명벽처럼 막으라고 표시한 것은 보이지 않아도 카메라를 당긴다.
		// 무시하면 카메라가 투명벽을 지나 충돌이 메시보다 작은 바위 속까지 들어갔다.
		const bool bMarkedBlocker = !InvisibleBlockTag.IsNone()
			&& ((Actor && Actor->ActorHasTag(InvisibleBlockTag)) || (Component && Component->ComponentHasTag(InvisibleBlockTag)));
		return bIgnoreInvisibleBlockers && bInvisible && !bMarkedBlocker;
	};

	// 멀티 스윕은 처음 막는 것에서 멈춘다. 그게 무시할 것이면 그 액터를 빼고 다시 스윕한다(무시할 것이 연달아 있을 수 있어 몇 번까지).
	float BlockedFraction = 1.f;
	FCollisionQueryParams SweepParams = Params;
	for (int32 Attempt = 0; Attempt < 4; ++Attempt)
	{
		TArray<FHitResult> Hits;
		World->SweepMultiByChannel(Hits, Pivot, DesiredLocation, FQuat::Identity, ProbeChannel, FCollisionShape::MakeSphere(EffectiveProbeRadius), SweepParams);
		bool bSkippedBlockingHit = false;
		for (const FHitResult& Hit : Hits)
		{
			if (!Hit.bBlockingHit)
			{
				continue;
			}
			if (IsIgnoredHit(Hit))
			{
				if (AActor* const Actor = Hit.GetActor())
				{
					SweepParams.AddIgnoredActor(Actor);
				}
				else if (const UPrimitiveComponent* const Component = Hit.GetComponent())
				{
					SweepParams.AddIgnoredComponent(Component);
				}
				bSkippedBlockingHit = true;
				continue;
			}
			BlockedFraction = FMath::Min(BlockedFraction, Hit.Time);
		}
		if (BlockedFraction < 1.f || !bSkippedBlockingHit)
		{
			break;
		}
	}

	// 카메라 볼륨의 '나이트가 보이게': 피벗~카메라 선은 비어 있어도 몸 앞 바위 턱·처마가 가슴과 무릎을 둘 다 가리면,
	// 둘 중 하나가 보일 때까지 카메라를 피벗 쪽으로 당긴다(KeepVisibleMinFraction까지). 걸러내는 기준은 위 스윕과 같다.
	if (bKeepOwnerVisible && BlockedFraction > KeepVisibleMinFraction)
	{
		const ACharacter* const Character = Cast<ACharacter>(ViewOwner);
		const UCapsuleComponent* const Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
		const FVector Center = ViewOwner->GetActorLocation();
		const float HalfHeight = Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 90.f;
		const FVector BodyPoints[] = { Center + FVector::UpVector * HalfHeight * 0.3f, Center - FVector::UpVector * HalfHeight * 0.5f };
		const auto CanSeeBody = [&](const FVector& From)
		{
			for (const FVector& Point : BodyPoints)
			{
				TArray<FHitResult> Hits;
				World->LineTraceMultiByChannel(Hits, From, Point, ProbeChannel, SweepParams);
				const bool bBlocked = Hits.ContainsByPredicate([&IsIgnoredHit](const FHitResult& Hit)
				{
					return Hit.bBlockingHit && !Hit.bStartPenetrating && !IsIgnoredHit(Hit);
				});
				if (!bBlocked)
				{
					return true;
				}
			}
			return false;
		};
		float Fraction = BlockedFraction;
		while (Fraction > KeepVisibleMinFraction && !CanSeeBody(FMath::Lerp(Pivot, DesiredLocation, Fraction)))
		{
			Fraction -= 0.1f;
		}
		BlockedFraction = FMath::Max(Fraction, KeepVisibleMinFraction);
	}

	if (BlockedFraction < CurrentFraction)
	{
		if (CurrentFraction - BlockedFraction > 0.01f)
		{
			RecoveryHoldRemaining = RecoveryHoldTime;
		}
		CurrentFraction = BlockedFraction;
	}
	else if (RecoveryHoldRemaining > 0.f)
	{
		RecoveryHoldRemaining = FMath::Max(0.f, RecoveryHoldRemaining - FMath::Max(DeltaTime, 0.f));
	}
	else
	{
		CurrentFraction = FMath::FInterpTo(CurrentFraction, BlockedFraction, DeltaTime, RecoverySpeed);
	}
	FVector ResolvedLocation = FMath::Lerp(Pivot, DesiredLocation, CurrentFraction);

	// 당겨진 만큼 카메라를 올린다(시야각은 카메라 컴포넌트가 GetCloseUpExtraFOV로 넓힘). 위가 막히면 막힌 데까지만.
	// 벽에 비비면 흔들리던 문제: 당긴 정도는 프레임마다 바뀌고(당길 때 즉시), 벽에 닿은 자리에서 위로 검사하면
	// 닿은 프레임·안 닿은 프레임이 번갈아 40cm를 올렸다 내렸다 했다. → 올리기·시야각은 부드럽게 따라가고,
	// 위로 검사할 때 처음부터 닿아 있는 것(벽 옆면)은 막힌 것으로 치지 않는다.
	SmoothedCloseUp = FMath::FInterpTo(SmoothedCloseUp, 1.f - CurrentFraction, DeltaTime, CloseUpBlendSpeed);
	float AllowedRaise = CloseUpRaise * SmoothedCloseUp;
	if (AllowedRaise > KINDA_SMALL_NUMBER)
	{
		FHitResult RaiseHit;
		if (World->SweepSingleByChannel(RaiseHit, ResolvedLocation, ResolvedLocation + FVector::UpVector * AllowedRaise, FQuat::Identity,
			ProbeChannel, FCollisionShape::MakeSphere(EffectiveProbeRadius * 0.5f), SweepParams) && !RaiseHit.bStartPenetrating)
		{
			AllowedRaise = RaiseHit.Distance;
		}
	}
	// 천장에 막혀 낮춰야 할 때는 빨리, 올릴 때는 부드럽게.
	SmoothedRaise = FMath::FInterpTo(SmoothedRaise, AllowedRaise, DeltaTime,
		AllowedRaise < SmoothedRaise ? CloseUpBlendSpeed * 3.f : CloseUpBlendSpeed);
	ResolvedLocation.Z += SmoothedRaise;
	ResolvedLocation.Z = FMath::Max(ResolvedLocation.Z, ViewOwner->GetActorLocation().Z - 8.f);

	// (2026-10-20) 물 위 유지: 카메라 아래가 물이면 수면 + MinHeightAboveWater 아래로 내리지 않는다.
	// (제미나이 인수인계에 있다고 적혀 있던 기능인데 코드에는 없었다.)
	float SurfaceZ = 0.f;
	if (bKeepAboveWater && UknightWaterRippleSubsystem::FindWaterSurface(World, ResolvedLocation, SurfaceZ))
	{
		ResolvedLocation.Z = FMath::Max(ResolvedLocation.Z, SurfaceZ + MinHeightAboveWater);
	}
	return ResolvedLocation;
}
