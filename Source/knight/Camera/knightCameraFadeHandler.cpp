#include "Camera/knightCameraFadeHandler.h"

#include "Components/CapsuleComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Character.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Interfaces/TargetableInterface.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"

UknightCameraFadeHandler::UknightCameraFadeHandler()
{
	FadeObjectTypes.Add(UEngineTypes::ConvertToObjectType(ECC_Pawn));
	FadeObjectTypes.Add(UEngineTypes::ConvertToObjectType(ECC_PhysicsBody));
	FadeObjectTypes.Add(UEngineTypes::ConvertToObjectType(ECC_WorldDynamic));
	FadeObjectTypes.Add(UEngineTypes::ConvertToObjectType(ECC_WorldStatic));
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
	for (FknightCameraGhostedMesh& Entry : GhostedMeshes)
	{
		RestoreGhost(Entry);
	}
	GhostedMeshes.Reset();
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

	// 피벗(가슴 높이) 한 줄만 보면 머리·다리를 가리는 바위를 놓쳐 캐릭터가 바위에 가려 보였다.
	// 피벗 + 머리 + 무릎, 세 점으로 스윕한다(캡슐 높이 기준).
	TArray<FVector, TInlineAllocator<3>> TargetPoints;
	TargetPoints.Add(PivotLocation);
	float BodyRadius = 0.f;
	if (const ACharacter* const Character = Cast<ACharacter>(ViewOwner))
	{
		if (const UCapsuleComponent* const Capsule = Character->GetCapsuleComponent())
		{
			const FVector Center = Capsule->GetComponentLocation();
			const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
			BodyRadius = Capsule->GetScaledCapsuleRadius();
			TargetPoints.Add(Center + FVector::UpVector * HalfHeight * BodyProbeTopRatio);
			TargetPoints.Add(Center - FVector::UpVector * HalfHeight * BodyProbeBottomRatio);
		}
	}

	TArray<UPrimitiveComponent*> Candidates;
	for (const FVector& Point : TargetPoints)
	{
		// 스윕을 캐릭터 몸 앞에서 멈춘다. 끝까지 가면 스윕 구가 캐릭터 바로 옆·뒤에 붙은 바위까지 닿아,
		// 카메라와 캐릭터 사이가 아닌데도 반투명한 채로 남았다.
		const FVector ToPoint = Point - CameraLocation;
		const float Length = ToPoint.Size();
		const float StopShort = BodyRadius + ProbeRadius;
		if (Length <= StopShort + 1.f)
		{
			continue;
		}
		const FVector End = CameraLocation + ToPoint / Length * (Length - StopShort);
		TArray<FHitResult> Hits;
		World->SweepMultiByObjectType(Hits, CameraLocation, End, FQuat::Identity, ObjectParams, FCollisionShape::MakeSphere(ProbeRadius), QueryParams);
		for (const FHitResult& Hit : Hits)
		{
			Candidates.Add(Hit.GetComponent());
		}
	}
	// 카메라 근처 겹침은 몬스터·태그 소품만(카메라 옆에 있을 뿐 가리지 않는 바위까지 흐려지던 문제).
	if (CameraProximityRadius > 0.f)
	{
		TArray<FOverlapResult> Overlaps;
		World->OverlapMultiByObjectType(Overlaps, CameraLocation, FQuat::Identity, ObjectParams, FCollisionShape::MakeSphere(CameraProximityRadius), QueryParams);
		for (const FOverlapResult& Overlap : Overlaps)
		{
			UPrimitiveComponent* const Component = Overlap.GetComponent();
			const AActor* const Actor = Component ? Component->GetOwner() : nullptr;
			if (Actor && ((bFadeTargetableActors && Cast<ITargetableInterface>(Actor))
				|| (!FadeTag.IsNone() && (Actor->ActorHasTag(FadeTag) || Component->ComponentHasTag(FadeTag)))))
			{
				Candidates.Add(Component);
			}
		}
	}

	TSet<const AActor*> WholeActorsAdded;
	for (UPrimitiveComponent* const Component : Candidates)
	{
		AActor* const Actor = Component ? Component->GetOwner() : nullptr;
		if (!Actor || !ShouldFade(Actor, Component, ViewOwner))
		{
			continue;
		}
		// Monsters fade as a whole (body, armor, weapons); tagged props fade per component.
		if (bFadeTargetableActors && Cast<ITargetableInterface>(Actor))
		{
			if (!WholeActorsAdded.Contains(Actor))
			{
				WholeActorsAdded.Add(Actor);
				TArray<UPrimitiveComponent*> ActorPrimitives;
				Actor->GetComponents<UPrimitiveComponent>(ActorPrimitives);
				for (UPrimitiveComponent* const Primitive : ActorPrimitives)
				{
					if (Primitive->IsVisible())
					{
						OutOccluders.Add(Primitive);
					}
				}
			}
			continue;
		}
		OutOccluders.Add(Component);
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
	if (!FadeTag.IsNone() && (Actor->ActorHasTag(FadeTag) || Component->ComponentHasTag(FadeTag)))
	{
		return true;
	}
	return IsPassThroughOccluder(Component, ViewOwner);
}

bool UknightCameraFadeHandler::IsPassThroughOccluder(const UPrimitiveComponent* Component, const AActor* ViewOwner) const
{
	// 숨기기 모드는 순간적으로 사라지므로, 바위·지형은 반투명(유령·디더) 모드에서만 뚫고 지나간다.
	const bool bGhost = FadeMode == EknightCameraFadeMode::GhostMaterial && GhostMaterial;
	const bool bDither = FadeMode == EknightCameraFadeMode::DitherFade && !FadeParameterName.IsNone();
	if (!bFadeStaticMeshes || (!bGhost && !bDither))
	{
		return false;
	}
	const UStaticMeshComponent* const Mesh = Cast<UStaticMeshComponent>(Component);
	const AActor* const Owner = Mesh ? Mesh->GetOwner() : nullptr;
	if (!Owner || !Mesh->IsVisible() || Owner == ViewOwner || (ViewOwner && Owner->IsAttachedTo(ViewOwner)) || Cast<ITargetableInterface>(Owner))
	{
		return false;
	}
	const FBoxSphereBounds& Bounds = Mesh->Bounds;
	if (MaxStaticFadeRadius > 0.f && Bounds.SphereRadius > MaxStaticFadeRadius)
	{
		return false;
	}
	// 발밑 바닥은 흐리게 하지 않는다(카메라가 낮게 깔리면 카메라 근처 겹침에 바닥이 걸린다). 윗면이 몸 가운데보다 낮으면 바닥으로 본다.
	if (ViewOwner && Bounds.Origin.Z + Bounds.BoxExtent.Z < ViewOwner->GetActorLocation().Z)
	{
		return false;
	}
	const int32 NumMaterials = Mesh->GetNumMaterials();
	if (NumMaterials == 0)
	{
		return false;
	}
	if (bGhost)
	{
		// 유령 머티리얼은 원래 머티리얼과 상관없이 입힐 수 있다.
		return true;
	}
	for (int32 Index = 0; Index < NumMaterials; ++Index)
	{
		if (!MaterialSupportsFade(Mesh->GetMaterial(Index)))
		{
			return false;
		}
	}
	return true;
}

bool UknightCameraFadeHandler::MaterialSupportsFade(UMaterialInterface* Material) const
{
	if (!Material)
	{
		return false;
	}
	if (const bool* const Cached = FadeSupportCache.Find(Material))
	{
		return *Cached;
	}
	float DefaultValue = 0.f;
	const bool bSupports = Material->GetScalarParameterValue(FHashedMaterialParameterInfo(FadeParameterName), DefaultValue);
	FadeSupportCache.Add(Material, bSupports);
	return bSupports;
}

void UknightCameraFadeHandler::ApplyOpacity(UPrimitiveComponent* Component, float Opacity)
{
	if (FadeMode == EknightCameraFadeMode::GhostMaterial && ApplyGhost(Component, Opacity))
	{
		return;
	}
	if (FadeMode != EknightCameraFadeMode::HideFromView && !FadeParameterName.IsNone())
	{
		// 머티리얼은 '흐려진 정도'를 읽는다(기본 0 = 그대로 보임).
		Component->SetScalarParameterForCustomPrimitiveData(FadeParameterName, 1.f - Opacity);
	}
}

bool UknightCameraFadeHandler::ApplyGhost(UPrimitiveComponent* Component, float Opacity)
{
	UStaticMeshComponent* const Mesh = Cast<UStaticMeshComponent>(Component);
	if (!Mesh || !GhostMaterial)
	{
		return false;
	}
	const int32 Existing = GhostedMeshes.IndexOfByPredicate([Component](const FknightCameraGhostedMesh& Entry) { return Entry.Component.Get() == Component; });
	if (Opacity >= 0.999f)
	{
		if (Existing != INDEX_NONE)
		{
			RestoreGhost(GhostedMeshes[Existing]);
			GhostedMeshes.RemoveAtSwap(Existing);
		}
		return true;
	}

	FknightCameraGhostedMesh* Entry = Existing != INDEX_NONE ? &GhostedMeshes[Existing] : nullptr;
	if (!Entry)
	{
		// 원래 덮어쓰기를 기억하고 모든 칸을 유령 머티리얼 하나로 바꾼다(메시 에셋의 머티리얼은 그대로).
		Entry = &GhostedMeshes.AddDefaulted_GetRef();
		Entry->Component = Component;
		Entry->Ghost = UMaterialInstanceDynamic::Create(GhostMaterial, Mesh);
		const int32 NumMaterials = Mesh->GetNumMaterials();
		for (int32 Index = 0; Index < NumMaterials; ++Index)
		{
			// 지금 보이는 머티리얼(덮어쓰기·다이내믹 머티리얼 포함)을 그대로 기억했다가 되돌린다.
			Entry->OriginalOverrides.Add(Mesh->GetMaterial(Index));
			Mesh->SetMaterial(Index, Entry->Ghost);
		}
	}
	if (Entry->Ghost && !GhostOpacityParameter.IsNone())
	{
		Entry->Ghost->SetScalarParameterValue(GhostOpacityParameter, Opacity);
	}
	return true;
}

void UknightCameraFadeHandler::RestoreGhost(FknightCameraGhostedMesh& Entry)
{
	UStaticMeshComponent* const Mesh = Cast<UStaticMeshComponent>(Entry.Component.Get());
	if (!Mesh)
	{
		return;
	}
	for (int32 Index = 0; Index < Entry.OriginalOverrides.Num(); ++Index)
	{
		Mesh->SetMaterial(Index, Entry.OriginalOverrides[Index]);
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
