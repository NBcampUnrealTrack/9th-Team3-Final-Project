#include "Camera/knightCameraFadeHandler.h"

#include "Components/CapsuleComponent.h"
#include "Components/PrimitiveComponent.h"
#include "GameFramework/Character.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Interfaces/TargetableInterface.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialParameterCollection.h"
#include "knight.h"

UknightCameraFadeHandler::UknightCameraFadeHandler()
{
	FadeObjectTypes.Add(UEngineTypes::ConvertToObjectType(ECC_Pawn));
	FadeObjectTypes.Add(UEngineTypes::ConvertToObjectType(ECC_PhysicsBody));
	FadeObjectTypes.Add(UEngineTypes::ConvertToObjectType(ECC_WorldDynamic));
	FadeObjectTypes.Add(UEngineTypes::ConvertToObjectType(ECC_WorldStatic));
	MonsterBlockObjectTypes.Add(UEngineTypes::ConvertToObjectType(ECC_PhysicsBody));
}

void UknightCameraFadeHandler::UpdateFade(const AActor* ViewOwner, const FVector& PivotLocation, const FVector& CameraLocation, float DeltaTime)
{
	const APawn* const Pawn = Cast<APawn>(ViewOwner);
	APlayerController* const PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (PC != ViewController.Get())
	{
		// A different viewer: its hidden list does not contain our entries, so start clean.
		RestoreAll();
		ViewController = PC;
	}

	TSet<TWeakObjectPtr<UPrimitiveComponent>> Occluders;
	GatherOccluders(ViewOwner, PivotLocation, CameraLocation, Occluders);
	TSet<AActor*> CoveringMonsters;
	if (bFadeTargetableActors)
	{
		GatherCoveringMonsters(ViewOwner, CameraLocation, CoveringMonsters);
	}
	UpdateMonsterCover(CoveringMonsters, DeltaTime, Occluders);
	bAnyOccluder = !Occluders.IsEmpty();

	for (const TWeakObjectPtr<UPrimitiveComponent>& Occluder : Occluders)
	{
		if (!FadedComponents.Contains(Occluder))
		{
			FadedComponents.Add(Occluder, 1.f);
		}
	}

	for (auto It = FadedComponents.CreateIterator(); It; ++It)
	{
		UPrimitiveComponent* const Component = It.Key().Get();
		if (!Component)
		{
			It.RemoveCurrent();
			continue;
		}
		const bool bOccluding = Occluders.Contains(It.Key());
		if (FadeMode == EknightCameraFadeMode::HideFromView)
		{
			SetHiddenFromView(Component, bOccluding);
			if (!bOccluding)
			{
				It.RemoveCurrent();
			}
			continue;
		}

		const float Target = bOccluding ? FadedOpacity : 1.f;
		float& Opacity = It.Value();
		Opacity = FMath::FInterpTo(Opacity, Target, DeltaTime, bOccluding ? FadeOutSpeed : FadeInSpeed);
		if (!bOccluding && Opacity > 0.99f)
		{
			ApplyOpacity(Component, 1.f);
			It.RemoveCurrent();
			continue;
		}
		ApplyOpacity(Component, Opacity);
	}

	UpdateParameterCollection(ViewOwner, PivotLocation, CameraLocation, DeltaTime);
}

void UknightCameraFadeHandler::RestoreAll()
{
	for (const TPair<TWeakObjectPtr<UPrimitiveComponent>, float>& Entry : FadedComponents)
	{
		if (UPrimitiveComponent* const Component = Entry.Key.Get())
		{
			ApplyOpacity(Component, 1.f);
			SetHiddenFromView(Component, false);
		}
	}
	FadedComponents.Reset();
	MonsterCover.Reset();
	bAnyOccluder = false;
	OcclusionAmount = 0.f;
}

void UknightCameraFadeHandler::GatherOccluders(const AActor* ViewOwner, const FVector& PivotLocation, const FVector& CameraLocation,
	TSet<TWeakObjectPtr<UPrimitiveComponent>>& OutOccluders) const
{
	UWorld* const World = ViewOwner ? ViewOwner->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}

	FCollisionObjectQueryParams ObjectParams;
	for (const TEnumAsByte<EObjectTypeQuery>& ObjectType : FadeObjectTypes)
	{
		ObjectParams.AddObjectTypesToQuery(UEngineTypes::ConvertToCollisionChannel(ObjectType));
	}
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(knightCameraFade), false, ViewOwner);

	TArray<UPrimitiveComponent*> Candidates;
	TArray<FHitResult> Hits;
	World->SweepMultiByObjectType(Hits, CameraLocation, PivotLocation, FQuat::Identity, ObjectParams, FCollisionShape::MakeSphere(ProbeRadius), QueryParams);
	for (const FHitResult& Hit : Hits)
	{
		Candidates.Add(Hit.GetComponent());
	}
	if (CameraProximityRadius > 0.f)
	{
		TArray<FOverlapResult> Overlaps;
		World->OverlapMultiByObjectType(Overlaps, CameraLocation, FQuat::Identity, ObjectParams, FCollisionShape::MakeSphere(CameraProximityRadius), QueryParams);
		for (const FOverlapResult& Overlap : Overlaps)
		{
			Candidates.Add(Overlap.GetComponent());
		}
	}

	for (UPrimitiveComponent* const Component : Candidates)
	{
		AActor* const Actor = Component ? Component->GetOwner() : nullptr;
		// 몬스터는 GatherCoveringMonsters가 실제로 가리는지 따로 본다. 여기서는 태그 단 소품만.
		if (!Actor || Cast<ITargetableInterface>(Actor) || !ShouldFade(Actor, Component, ViewOwner))
		{
			continue;
		}
		OutOccluders.Add(Component);
	}
}

void UknightCameraFadeHandler::GatherCoveringMonsters(const AActor* ViewOwner, const FVector& CameraLocation, TSet<AActor*>& OutMonsters) const
{
	const ACharacter* const Knight = Cast<ACharacter>(ViewOwner);
	UWorld* const World = ViewOwner ? ViewOwner->GetWorld() : nullptr;
	const UCapsuleComponent* const Capsule = Knight ? Knight->GetCapsuleComponent() : nullptr;
	if (!World || !Capsule || MonsterBlockObjectTypes.IsEmpty())
	{
		return;
	}
	FCollisionObjectQueryParams ObjectParams;
	for (const TEnumAsByte<EObjectTypeQuery>& ObjectType : MonsterBlockObjectTypes)
	{
		ObjectParams.AddObjectTypesToQuery(UEngineTypes::ConvertToCollisionChannel(ObjectType));
	}
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(knightCameraFadeMonster), false, ViewOwner);

	auto IsMonster = [ViewOwner](const AActor* Actor)
	{
		return Actor && Actor != ViewOwner && Cast<ITargetableInterface>(Actor) != nullptr;
	};

	// 카메라가 몸 안에 들어갔으면 화면이 몸속으로 덮인다.
	if (MonsterCameraInsideRadius > 0.f)
	{
		TArray<FOverlapResult> Overlaps;
		World->OverlapMultiByObjectType(Overlaps, CameraLocation, FQuat::Identity, ObjectParams, FCollisionShape::MakeSphere(MonsterCameraInsideRadius), QueryParams);
		for (const FOverlapResult& Overlap : Overlaps)
		{
			if (AActor* const Actor = Overlap.GetActor(); IsMonster(Actor))
			{
				OutMonsters.Add(Actor);
			}
		}
	}

	// 기사 몸의 표본 5곳: 가슴, 머리, 발, 화면에서 본 좌우.
	const FVector Center = Capsule->GetComponentLocation();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, (Center - CameraLocation).GetSafeNormal2D());
	const FVector Samples[] = {
		Center,
		Center + FVector::UpVector * HalfHeight * 0.75f,
		Center - FVector::UpVector * HalfHeight * 0.7f,
		Center + Right * Radius * 0.9f,
		Center - Right * Radius * 0.9f,
	};
	TMap<AActor*, int32> BlockedCount;
	TArray<FHitResult> Hits;
	for (const FVector& Sample : Samples)
	{
		Hits.Reset();
		World->LineTraceMultiByObjectType(Hits, CameraLocation, Sample, ObjectParams, QueryParams);
		TSet<AActor*> CountedThisRay;
		for (const FHitResult& Hit : Hits)
		{
			AActor* const Actor = Hit.GetActor();
			// 피격 바디는 보이는 몸보다 통통해서, 카메라가 배 밑이나 다리 사이에 있으면 바디 안에서 선이 시작한다. 그런 접촉은 가림이 아니다.
			if (Hit.bStartPenetrating)
			{
				continue;
			}
			if (IsMonster(Actor) && !CountedThisRay.Contains(Actor))
			{
				CountedThisRay.Add(Actor);
				++BlockedCount.FindOrAdd(Actor);
			}
		}
	}
	for (const TPair<AActor*, int32>& Entry : BlockedCount)
	{
		UE_LOG(LogknightCamera, VeryVerbose, TEXT("Camera fade: %s blocks %d/5 samples%s."), *GetNameSafe(Entry.Key), Entry.Value,
			OutMonsters.Contains(Entry.Key) ? TEXT(" (camera inside)") : TEXT(""));
		if (Entry.Value >= MinBlockedSamples)
		{
			OutMonsters.Add(Entry.Key);
		}
	}
}

void UknightCameraFadeHandler::UpdateMonsterCover(const TSet<AActor*>& Covering, float DeltaTime, TSet<TWeakObjectPtr<UPrimitiveComponent>>& OutOccluders)
{
	for (AActor* const Actor : Covering)
	{
		MonsterCover.FindOrAdd(Actor);
	}
	for (auto It = MonsterCover.CreateIterator(); It; ++It)
	{
		AActor* const Actor = It.Key().Get();
		if (!Actor)
		{
			It.RemoveCurrent();
			continue;
		}
		FMonsterCover& Cover = It.Value();
		if (Covering.Contains(Actor))
		{
			Cover.CoveredTime += DeltaTime;
			Cover.ClearTime = 0.f;
			Cover.bFading |= Cover.CoveredTime >= MonsterFadeDelay;
		}
		else
		{
			Cover.ClearTime += DeltaTime;
			Cover.CoveredTime = 0.f;
			if (Cover.ClearTime >= MonsterClearDelay)
			{
				It.RemoveCurrent();
				continue;
			}
		}
		if (!Cover.bFading)
		{
			continue;
		}
		// 몬스터는 몸 전체(갑옷, 무기, 부속 메시)를 함께 흐린다.
		TArray<UPrimitiveComponent*> Primitives;
		Actor->GetComponents<UPrimitiveComponent>(Primitives);
		for (UPrimitiveComponent* const Primitive : Primitives)
		{
			if (Primitive->IsVisible())
			{
				OutOccluders.Add(Primitive);
			}
		}
	}
}

bool UknightCameraFadeHandler::ShouldFade(const AActor* Actor, const UPrimitiveComponent* Component, const AActor* ViewOwner) const
{
	if (Actor == ViewOwner || Actor->IsAttachedTo(ViewOwner))
	{
		return false;
	}
	if (bFadeTargetableActors && Cast<ITargetableInterface>(Actor))
	{
		return true;
	}
	return !FadeTag.IsNone() && (Actor->ActorHasTag(FadeTag) || Component->ComponentHasTag(FadeTag));
}

void UknightCameraFadeHandler::ApplyOpacity(UPrimitiveComponent* Component, float Opacity) const
{
	if (FadeMode == EknightCameraFadeMode::DitherFade && !FadeParameterName.IsNone())
	{
		Component->SetScalarParameterForCustomPrimitiveData(FadeParameterName, 1.f - Opacity);
	}
}

void UknightCameraFadeHandler::SetHiddenFromView(UPrimitiveComponent* Component, bool bHidden)
{
	APlayerController* const PC = ViewController.Get();
	if (!PC)
	{
		return;
	}
	if (bHidden)
	{
		PC->HiddenPrimitiveComponents.AddUnique(Component);
	}
	else
	{
		PC->HiddenPrimitiveComponents.Remove(Component);
	}
}

void UknightCameraFadeHandler::UpdateParameterCollection(const AActor* ViewOwner, const FVector& PivotLocation, const FVector& CameraLocation, float DeltaTime)
{
	if (!OcclusionParameterCollection || !ViewOwner)
	{
		return;
	}
	UObject* const WorldContext = const_cast<AActor*>(ViewOwner);
	OcclusionAmount = FMath::FInterpTo(OcclusionAmount, bAnyOccluder ? 1.f : 0.f, DeltaTime, bAnyOccluder ? FadeOutSpeed : FadeInSpeed);
	UKismetMaterialLibrary::SetVectorParameterValue(WorldContext, OcclusionParameterCollection, TEXT("CameraLocation"), FLinearColor(CameraLocation));
	UKismetMaterialLibrary::SetVectorParameterValue(WorldContext, OcclusionParameterCollection, TEXT("PivotLocation"), FLinearColor(PivotLocation));
	UKismetMaterialLibrary::SetScalarParameterValue(WorldContext, OcclusionParameterCollection, TEXT("OcclusionAmount"), OcclusionAmount);
}
