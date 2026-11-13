#include "Animation/knightAnimNotifyState_CoverFog.h"

#include "Components/DecalComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "TimerManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Monster/knightMonsterCrystal.h"

void UknightAnimNotifyState_CoverFog::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	AActor* const Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	UWorld* const World = Owner ? Owner->GetWorld() : nullptr;
	if (!World || !World->IsGameWorld() || !DecalMaterial)
	{
		return;
	}
	if (FActiveFog* const Previous = ActiveFogs.Find(MeshComp))
	{
		StopFog(*Previous);
	}

	FHitResult Hit;
	const FVector Source = Owner->GetActorLocation();
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(knightCoverFog), false, Owner);
	if (!World->LineTraceSingleByObjectType(Hit, Source + FVector(0.f, 0.f, MaxGroundDistance), Source - FVector(0.f, 0.f, MaxGroundDistance),
		FCollisionObjectQueryParams(ECC_WorldStatic), Params))
	{
		return;
	}

	FActiveFog& Fog = ActiveFogs.Add(MeshComp);
	// 엄폐 판정의 중심은 몬스터의 수평 위치다(높이는 판정에 쓰지 않는다).
	Fog.Center = FVector(Source.X, Source.Y, Hit.ImpactPoint.Z);
	const float Half = Radius * 1.05f;
	UDecalComponent* const Decal = UGameplayStatics::SpawnDecalAtLocation(World, DecalMaterial, FVector(DecalDepth, Half, Half), Fog.Center,
		FRotator(-90.f, 0.f, 0.f));
	if (!Decal)
	{
		ActiveFogs.Remove(MeshComp);
		return;
	}
	Decal->SetFadeIn(0.f, FadeIn);
	Fog.Decal = Decal;
	UMaterialInstanceDynamic* const Material = Decal->CreateDynamicMaterialInstance();
	Fog.Material = Material;
	if (Material)
	{
		Material->SetVectorParameterValue(TEXT("Center"), FLinearColor(Fog.Center.X, Fog.Center.Y, Fog.Center.Z, 0.f));
		Material->SetScalarParameterValue(TEXT("Radius"), Radius);
		Material->SetScalarParameterValue(TEXT("Expand"), 0.f);
	}
	SpawnVolume(*Owner, *World, Fog);
	UpdateCovers(*World, Fog);
}

void UknightAnimNotifyState_CoverFog::SpawnVolume(AActor& Owner, UWorld& World, FActiveFog& Fog) const
{
	if (!VolumeMesh || !VolumeMaterial)
	{
		return;
	}
	UStaticMeshComponent* const Volume = NewObject<UStaticMeshComponent>(&Owner);
	Volume->SetMobility(EComponentMobility::Movable);
	Volume->SetStaticMesh(VolumeMesh);
	Volume->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Volume->SetCastShadow(false);
	Volume->SetReceivesDecals(false);
	Volume->SetCanEverAffectNavigation(false);
	// 몬스터에 붙이지 않는다(날아올라도 그 자리에 남는다).
	Volume->SetUsingAbsoluteLocation(true);
	Volume->SetUsingAbsoluteRotation(true);
	Volume->SetUsingAbsoluteScale(true);
	Volume->RegisterComponent();
	Volume->SetWorldLocationAndRotation(Fog.Center + FVector(0.f, 0.f, VolumeHeight * 0.5f), FRotator::ZeroRotator);
	Volume->SetWorldScale3D(FVector(Radius * 2.f / 100.f, Radius * 2.f / 100.f, VolumeHeight / 100.f));
	UMaterialInstanceDynamic* const Material = Volume->CreateDynamicMaterialInstance(0, VolumeMaterial);
	if (Material)
	{
		Material->SetVectorParameterValue(TEXT("Center"), FLinearColor(Fog.Center.X, Fog.Center.Y, Fog.Center.Z, 0.f));
		Material->SetScalarParameterValue(TEXT("Radius"), Radius);
		Material->SetScalarParameterValue(TEXT("Height"), VolumeHeight);
		Material->SetScalarParameterValue(TEXT("Expand"), 0.f);
		Material->SetScalarParameterValue(TEXT("StartTime"), World.GetTimeSeconds());
		Material->SetScalarParameterValue(TEXT("EndTime"), 1.0e7f);
		Material->SetScalarParameterValue(TEXT("FadeIn"), FMath::Max(FadeIn, 0.01f));
		Material->SetScalarParameterValue(TEXT("FadeOut"), FMath::Max(FadeOut, 0.01f));
	}
	Fog.Volume = Volume;
	Fog.VolumeMaterial = Material;
}

void UknightAnimNotifyState_CoverFog::NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyTick(MeshComp, Animation, FrameDeltaTime, EventReference);

	FActiveFog* const Fog = ActiveFogs.Find(MeshComp);
	UWorld* const World = MeshComp ? MeshComp->GetWorld() : nullptr;
	if (!Fog || !World)
	{
		return;
	}
	Fog->Age += FrameDeltaTime;
	const float Expand = FMath::Clamp(Fog->Age / ExpandTime, 0.f, 1.f);
	for (UMaterialInstanceDynamic* const Material : { Fog->Material.Get(), Fog->VolumeMaterial.Get() })
	{
		if (Material)
		{
			Material->SetScalarParameterValue(TEXT("Expand"), Expand);
		}
	}
	// 모으는 도중에 바위가 터지거나 거둬지면 그 자리도 안개로 덮인다.
	UpdateCovers(*World, *Fog);
}

void UknightAnimNotifyState_CoverFog::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);

	FActiveFog Fog;
	if (ActiveFogs.RemoveAndCopyValue(MeshComp, Fog))
	{
		StopFog(Fog);
	}
	for (auto It = ActiveFogs.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			StopFog(It.Value());
			It.RemoveCurrent();
		}
	}
}

void UknightAnimNotifyState_CoverFog::UpdateCovers(UWorld& World, FActiveFog& Fog) const
{
	UMaterialInstanceDynamic* const DecalMaterialInstance = Fog.Material.Get();
	UMaterialInstanceDynamic* const VolumeMaterialInstance = Fog.VolumeMaterial.Get();
	if (!DecalMaterialInstance && !VolumeMaterialInstance)
	{
		return;
	}
	struct FCover
	{
		FVector Location;
		float CoverRadius;
		double DistanceSquared;
	};
	TArray<FCover> Covers;
	for (TActorIterator<AknightMonsterCrystal> It(&World); It; ++It)
	{
		const AknightMonsterCrystal* const Crystal = *It;
		if (!Crystal->IsCover())
		{
			continue;
		}
		const FVector Location = Crystal->GetActorLocation();
		const double DistanceSquared = FVector::DistSquared2D(Location, Fog.Center);
		if (DistanceSquared <= FMath::Square(Radius + Crystal->GetCoverRadius()))
		{
			Covers.Add({Location, Crystal->GetCoverRadius(), DistanceSquared});
		}
	}
	Covers.Sort([](const FCover& A, const FCover& B) { return A.DistanceSquared < B.DistanceSquared; });
	for (int32 Index = 0; Index < MaxCovers; ++Index)
	{
		const FName Name(*FString::Printf(TEXT("Cover%d"), Index));
		const FLinearColor Value = Covers.IsValidIndex(Index)
			? FLinearColor(Covers[Index].Location.X, Covers[Index].Location.Y, Covers[Index].CoverRadius, 1.f)
			: FLinearColor(0.f, 0.f, 0.f, 0.f);
		for (UMaterialInstanceDynamic* const Material : { DecalMaterialInstance, VolumeMaterialInstance })
		{
			if (Material)
			{
				Material->SetVectorParameterValue(Name, Value);
			}
		}
	}
	const float Count = static_cast<float>(FMath::Min(Covers.Num(), MaxCovers));
	for (UMaterialInstanceDynamic* const Material : { DecalMaterialInstance, VolumeMaterialInstance })
	{
		if (Material)
		{
			Material->SetScalarParameterValue(TEXT("CoverCount"), Count);
		}
	}
}

void UknightAnimNotifyState_CoverFog::StopFog(FActiveFog& Fog) const
{
	if (UDecalComponent* const Decal = Fog.Decal.Get())
	{
		// 데칼의 주인은 월드 세팅 액터라 주인을 지우면 안 된다.
		Decal->SetFadeOut(0.f, FMath::Max(FadeOut, 0.01f), false);
	}
	if (UStaticMeshComponent* const Volume = Fog.Volume.Get())
	{
		// 머티리얼이 EndTime부터 FadeOut 동안 사라지게 하고, 다 사라지면 지운다.
		UWorld* const World = Volume->GetWorld();
		if (UMaterialInstanceDynamic* const Material = Fog.VolumeMaterial.Get(); Material && World)
		{
			Material->SetScalarParameterValue(TEXT("EndTime"), World->GetTimeSeconds());
		}
		if (World)
		{
			FTimerHandle Handle;
			World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(Volume, [Volume]() { Volume->DestroyComponent(); }),
				FMath::Max(FadeOut, 0.01f) + 0.1f, false);
		}
		else
		{
			Volume->DestroyComponent();
		}
	}
	Fog.Decal.Reset();
	Fog.Material.Reset();
	Fog.Volume.Reset();
	Fog.VolumeMaterial.Reset();
}

FString UknightAnimNotifyState_CoverFog::GetNotifyName_Implementation() const
{
	return FString::Printf(TEXT("Cover Fog (%.0f m)"), Radius / 100.f);
}
