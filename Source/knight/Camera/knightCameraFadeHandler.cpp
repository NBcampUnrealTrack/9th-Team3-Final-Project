#include "Camera/knightCameraFadeHandler.h"

#include "Camera/knightCameraModifier_OcclusionMask.h"
#include "Components/CapsuleComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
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
#include "Monster/knightMonsterBreakPiece.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#include "knight.h"

namespace
{
	// 몬스터 가림 표본 선 화면 표시(조절용). 흐리기 기준(MinBlockedSamples)과 보스 가림 구도가 읽는 비율을 눈으로 맞춘다.
	TAutoConsoleVariable<int32> CVarDebugCameraFade(TEXT("knight.Camera.DebugFade"), 0,
		TEXT("1 = 카메라에서 기사 몸 표본 5곳으로 쏜 선(빨강 = 몬스터 몸에 막힘, 초록 = 보임)과 가린 비율을 화면에 표시, 0 = 끔."),
		ECVF_Cheat);
}

UknightCameraFadeHandler::UknightCameraFadeHandler()
{
	FadeObjectTypes.Add(UEngineTypes::ConvertToObjectType(ECC_Pawn));
	FadeObjectTypes.Add(UEngineTypes::ConvertToObjectType(ECC_PhysicsBody));
	FadeObjectTypes.Add(UEngineTypes::ConvertToObjectType(ECC_WorldDynamic));
	FadeObjectTypes.Add(UEngineTypes::ConvertToObjectType(ECC_WorldStatic));
	FadeObjectTypes.Add(UEngineTypes::ConvertToObjectType(ECC_Destructible));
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
	TSet<AActor*> InsideMonsters;
	if (bFadeTargetableActors)
	{
		GatherCoveringMonsters(ViewOwner, CameraLocation, CoveringMonsters, InsideMonsters);
	}
	else
	{
		MonsterCoverFraction = 0.f;
		MonsterCoverActor.Reset();
	}
	TSet<TWeakObjectPtr<UPrimitiveComponent>> InstantOccluders;
	// 보스 가림 부분 투명(knight.Camera.OcclusionMask)이 켜져 있으면 가리는 부분만 머티리얼이 비우므로,
	// 몸 전체 흐리기는 카메라가 몸 안 깊이 들어갔을 때만 한다(가릴 때마다 보스가 통째로 흐려져 공격 동작까지 안 보였다).
	const TSet<AActor*>& FadingMonsters = UknightCameraModifier_OcclusionMask::IsEnabled() ? InsideMonsters : CoveringMonsters;
	UpdateMonsterCover(FadingMonsters, InsideMonsters, DeltaTime, Occluders, InstantOccluders);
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
		// 카메라가 몸 안에 들어간 몬스터는 서서히 흐리면 그동안 몸속이 보이므로 바로 다 흐린다.
		Opacity = InstantOccluders.Contains(It.Key()) ? Target
			: FMath::FInterpTo(Opacity, Target, DeltaTime, bOccluding ? FadeOutSpeed : FadeInSpeed);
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
	// 카메라 근처 겹침은 몬스터·태그 소품, 그리고 카메라를 통과시키는 엄폐물(결정 기둥 등)만 처리한다.
	if (CameraProximityRadius > 0.f)
	{
		TArray<FOverlapResult> Overlaps;
		World->OverlapMultiByObjectType(Overlaps, CameraLocation, FQuat::Identity, ObjectParams, FCollisionShape::MakeSphere(CameraProximityRadius), QueryParams);
		for (const FOverlapResult& Overlap : Overlaps)
		{
			UPrimitiveComponent* const Component = Overlap.GetComponent();
			const AActor* const Actor = Component ? Component->GetOwner() : nullptr;
			const bool bCameraPassThroughStatic = Component
				&& Component->GetCollisionResponseToChannel(ECC_Camera) == ECR_Ignore
				&& IsPassThroughOccluder(Component, ViewOwner);
			if (Actor && ((bFadeTargetableActors && Cast<ITargetableInterface>(Actor))
				|| (!FadeTag.IsNone() && (Actor->ActorHasTag(FadeTag) || Component->ComponentHasTag(FadeTag)))
				|| bCameraPassThroughStatic))
			{
				Candidates.Add(Component);
			}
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

void UknightCameraFadeHandler::GatherCoveringMonsters(const AActor* ViewOwner, const FVector& CameraLocation, TSet<AActor*>& OutMonsters,
	TSet<AActor*>& OutInside)
{
	MonsterCoverFraction = 0.f;
	MonsterCoverActor.Reset();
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

	// 카메라가 몸 안 깊이(MonsterCameraInsideDepth 이상) 들어갔으면 표본과 상관없이 바로 흐린다.
	// 작은 구를 카메라 자리에 두고 바디 밖으로 밀어내는 거리(MTD)에서 구 반지름을 빼면 바디 표면에서 안쪽으로 들어간 깊이다.
	if (MonsterCameraInsideDepth > 0.f)
	{
		constexpr float ProbeSphere = 5.f;
		const FCollisionShape Sphere = FCollisionShape::MakeSphere(ProbeSphere);
		TArray<FOverlapResult> Overlaps;
		World->OverlapMultiByObjectType(Overlaps, CameraLocation, FQuat::Identity, ObjectParams, Sphere, QueryParams);
		for (const FOverlapResult& Overlap : Overlaps)
		{
			AActor* const Actor = Overlap.GetActor();
			const UPrimitiveComponent* const Component = Overlap.GetComponent();
			if (!IsMonster(Actor) || !Component || OutInside.Contains(Actor))
			{
				continue;
			}
			const FBodyInstance* const Body = Component->GetBodyInstance(NAME_None, true, Overlap.ItemIndex);
			FMTDResult MTD;
			if (Body && Body->OverlapTest(CameraLocation, FQuat::Identity, Sphere, &MTD) && MTD.Distance - ProbeSphere >= MonsterCameraInsideDepth)
			{
				OutInside.Add(Actor);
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
	constexpr int32 NumSamples = static_cast<int32>(UE_ARRAY_COUNT(Samples));
	bool SampleBlocked[NumSamples] = {};
	for (int32 SampleIndex = 0; SampleIndex < NumSamples; ++SampleIndex)
	{
		const FVector& Sample = Samples[SampleIndex];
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
				SampleBlocked[SampleIndex] = true;
			}
		}
	}
	// 가장 많이 가린 몬스터의 비율(보스 가림 구도가 읽는다).
	for (const TPair<AActor*, int32>& Entry : BlockedCount)
	{
		const float Fraction = static_cast<float>(Entry.Value) / static_cast<float>(NumSamples);
		if (Fraction > MonsterCoverFraction)
		{
			MonsterCoverFraction = Fraction;
			MonsterCoverActor = Entry.Key;
		}
	}
#if ENABLE_DRAW_DEBUG
	if (CVarDebugCameraFade.GetValueOnGameThread() != 0)
	{
		for (int32 SampleIndex = 0; SampleIndex < NumSamples; ++SampleIndex)
		{
			DrawDebugLine(World, CameraLocation, Samples[SampleIndex], SampleBlocked[SampleIndex] ? FColor::Red : FColor::Green, false, -1.f, 0, 1.5f);
		}
		if (GEngine)
		{
			const int32 Blocked = FMath::RoundToInt(MonsterCoverFraction * NumSamples);
			GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()) + 7310, 0.f, FColor::Orange, FString::Printf(
				TEXT("Camera fade cover: %s %d/%d (fade at %d)%s"), *GetNameSafe(MonsterCoverActor.Get()), Blocked,
				NumSamples, MinBlockedSamples, OutInside.IsEmpty() ? TEXT("") : TEXT(" | camera inside")));
		}
	}
#endif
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

void UknightCameraFadeHandler::UpdateMonsterCover(const TSet<AActor*>& Covering, const TSet<AActor*>& Inside, float DeltaTime,
	TSet<TWeakObjectPtr<UPrimitiveComponent>>& OutOccluders, TSet<TWeakObjectPtr<UPrimitiveComponent>>& OutInstant)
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
			Cover.bFading |= Cover.CoveredTime >= MonsterFadeDelay || Inside.Contains(Actor);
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
		// 떨어져 나간 조각은 별도 액터지만 스폰한 몬스터가 소유한다.
		for (AActor* const Child : Actor->Children)
		{
			const AknightMonsterBreakPiece* const Piece = Cast<AknightMonsterBreakPiece>(Child);
			if (!IsValid(Piece))
			{
				continue;
			}
			UStaticMeshComponent* const Mesh = Cast<UStaticMeshComponent>(Piece->GetRootComponent());
			if (Mesh && Mesh->GetCustomPrimitiveDataIndexForScalarParameter(FadeParameterName) != INDEX_NONE)
			{
				Primitives.Add(Mesh);
			}
		}
		const bool bInside = Inside.Contains(Actor);
		for (UPrimitiveComponent* const Primitive : Primitives)
		{
			if (Primitive->IsVisible())
			{
				OutOccluders.Add(Primitive);
				if (bInside)
				{
					OutInstant.Add(Primitive);
				}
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
	// 레벨에서 막으라고 표시한 벽(액터·컴포넌트 태그 BlockTag)은 크기와 상관없이 카메라를 당긴다.
	if (!BlockTag.IsNone() && (Owner->ActorHasTag(BlockTag) || Mesh->ComponentHasTag(BlockTag)))
	{
		return false;
	}
	// 통로 껍데기처럼 항상 막아야 하는 메시 에셋(BlockMeshFolders 안의 에셋). 레벨을 고치지 않고 카메라 설정에서 지정한다.
	if (const UStaticMesh* const MeshAsset = Mesh->GetStaticMesh(); MeshAsset && !BlockMeshFolders.IsEmpty())
	{
		const FString AssetPath = MeshAsset->GetPathName();
		for (const FDirectoryPath& Folder : BlockMeshFolders)
		{
			const FString Prefix = Folder.Path.EndsWith(TEXT("/")) ? Folder.Path : Folder.Path + TEXT("/");
			if (!Folder.Path.IsEmpty() && AssetPath.StartsWith(Prefix))
			{
				return false;
			}
		}
	}
	// 나이트를 감싸고 있는 메시(터널·통로·방의 껍데기 조각)는 뚫지 않는다. 뚫으면 껍데기 밖(맵 밖)이 보인다.
	// 단, 카메라 채널(ECC_Camera)을 무시하는 엄폐물(흑관 결정 기둥 등)은 카메라를 당길 수 없으므로
	// 기사가 바운드 박스 모서리에 바짝 붙어 엄폐하더라도 반투명 페이드 대상으로 허용한다.
	const bool bBlocksCamera = Mesh->GetCollisionResponseToChannel(ECC_Camera) == ECR_Block;
	if (bBlockEnclosingMeshes && bBlocksCamera && ViewOwner && Bounds.GetBox().IsInside(ViewOwner->GetActorLocation()))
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
	// 부착 메시와 카메라 디더를 지원하는 조각은 기존 머티리얼을 유지한다.
	const AActor* const Owner = Mesh->GetOwner();
	if (Cast<ITargetableInterface>(Owner)
		|| (Cast<AknightMonsterBreakPiece>(Owner) && Mesh->GetCustomPrimitiveDataIndexForScalarParameter(FadeParameterName) != INDEX_NONE))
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
