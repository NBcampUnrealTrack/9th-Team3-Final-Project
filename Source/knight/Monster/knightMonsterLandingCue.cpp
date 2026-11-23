#include "Monster/knightMonsterLandingCue.h"

#include "Components/DecalComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Environment/knightWaterRippleSubsystem.h"
#include "GameFramework/Character.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	constexpr float LandingCueReferenceRadius = 50.f;
	constexpr float LandingCueWaterClearance = 16.f;
	const FName LandingCueOpacity(TEXT("Opacity"));

	bool FindLandingSurface(const ACharacter& Character, const FVector& Point, FVector& Surface, bool& bWater)
	{
		const UWorld* const World = Character.GetWorld();
		const FVector TraceStart = Point + FVector(0.f, 0.f, 500.f);
		FHitResult Hit;
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(knightLandingCue), false, &Character);
		const bool bGround = World->LineTraceSingleByObjectType(Hit, TraceStart, TraceStart - FVector(0.f, 0.f, 5000.f),
			FCollisionObjectQueryParams(ECC_WorldStatic), Params);
		float WaterZ = 0.f;
		bWater = UknightWaterRippleSubsystem::FindWaterSurface(World, TraceStart, WaterZ) && WaterZ <= TraceStart.Z
			&& (!bGround || WaterZ >= Hit.ImpactPoint.Z);
		if (bWater)
		{
			Surface = FVector(Point.X, Point.Y, WaterZ);
			return true;
		}
		if (bGround)
		{
			Surface = Hit.ImpactPoint;
		}
		return bGround;
	}
}

void FknightMonsterLandingCue::Preview(ACharacter& Character, const FVector& Point, const FVector& Direction, float HitRadius,
	float Progress, float DeltaSeconds)
{
	PlaceLandingCue(Character, Point, Direction);
	SetLandingCueAppearance(HitRadius * 1.55f, FMath::Lerp(0.36f, 0.62f, Progress));
	LandingRippleTimer -= DeltaSeconds;
	if (LandingRippleTimer <= 0.f)
	{
		AddLandingRipple(Character, HitRadius, -6.f);
		LandingRippleTimer = 0.25f;
	}
}

void FknightMonsterLandingCue::Lock(ACharacter& Character, const FVector& Point, const FVector& Direction, float HitRadius)
{
	PlaceLandingCue(Character, Point, Direction);
	UpdateLocked(HitRadius, 0.f);
	AddLandingRipple(Character, HitRadius, -10.f);
}

void FknightMonsterLandingCue::UpdateLocked(float HitRadius, float Progress)
{
	SetLandingCueAppearance(HitRadius * FMath::Lerp(1.55f, 1.f, Progress), FMath::Lerp(0.64f, 0.84f, Progress));
}

void FknightMonsterLandingCue::PlaceLandingCue(ACharacter& Character, const FVector& Point, const FVector& Direction)
{
	if (!IsConfigured() || !Character.GetWorld() || Character.GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	FVector Surface;
	bool bWater = false;
	if (!FindLandingSurface(Character, Point, Surface, bWater))
	{
		Stop();
		return;
	}

	if (bLandingCueOnWater != bWater)
	{
		Stop();
		bLandingCueOnWater = bWater;
	}
	if (!LandingCue.IsValid())
	{
		if (bWater && LandingShadowWater && LandingShadowPlane)
		{
			UStaticMeshComponent* const Plane = NewObject<UStaticMeshComponent>(&Character);
			Plane->SetStaticMesh(LandingShadowPlane);
			Plane->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Plane->SetGenerateOverlapEvents(false);
			Plane->SetCastShadow(false);
			Plane->SetReceivesDecals(false);
			LandingCueMaterial = Plane->CreateDynamicMaterialInstance(0, LandingShadowWater);
			LandingCue = Plane;
		}
		else if (!bWater && LandingShadowDecal)
		{
			UDecalComponent* const Decal = NewObject<UDecalComponent>(&Character);
			Decal->DecalSize = FVector(160.f, LandingCueReferenceRadius, LandingCueReferenceRadius);
			Decal->SetDecalMaterial(LandingShadowDecal);
			Decal->SetFadeScreenSize(0.f);
			LandingCueMaterial = Decal->CreateDynamicMaterialInstance();
			LandingCue = Decal;
		}
	}
	if (USceneComponent* const Cue = LandingCue.Get())
	{
		const float Yaw = Direction.Rotation().Yaw;
		// 수면 메시에 겹치지 않게 띄우고, 지면 데칼은 아래로 투영한다.
		Cue->SetWorldLocationAndRotation(Surface + FVector(0.f, 0.f, bWater ? LandingCueWaterClearance : 0.f),
			FRotator(bWater ? 0.f : -90.f, Yaw, 0.f));
	}
}

void FknightMonsterLandingCue::SetLandingCueAppearance(float Radius, float Opacity)
{
	if (USceneComponent* const Cue = LandingCue.Get())
	{
		constexpr float LengthScale = 1.3f;
		const float Scale = Radius / LandingCueReferenceRadius;
		Cue->SetWorldScale3D(bLandingCueOnWater ? FVector(Scale * LengthScale, Scale, 1.f) : FVector(1.f, Scale, Scale * LengthScale));
		if (UMaterialInstanceDynamic* const Material = LandingCueMaterial.Get())
		{
			Material->SetScalarParameterValue(LandingCueOpacity, Opacity);
		}
		if (!Cue->IsRegistered())
		{
			Cue->RegisterComponent();
		}
	}
}

void FknightMonsterLandingCue::Stop()
{
	if (USceneComponent* const Cue = LandingCue.Get())
	{
		Cue->DestroyComponent();
	}
	LandingCue.Reset();
	LandingCueMaterial.Reset();
	LandingRippleTimer = 0.f;
}

void FknightMonsterLandingCue::AddLandingRipple(ACharacter& Character, float Radius, float Depth) const
{
	if (const USceneComponent* const Cue = LandingCue.Get(); bLandingCueOnWater && Cue)
	{
		if (UknightWaterRippleSubsystem* const Ripples = Character.GetWorld()->GetSubsystem<UknightWaterRippleSubsystem>())
		{
			Ripples->AddImpulse(Cue->GetComponentLocation() - FVector(0.f, 0.f, LandingCueWaterClearance), Radius, Depth);
		}
	}
}
