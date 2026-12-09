#include "Debug/knightCollisionDebugSubsystem.h"

#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "DrawDebugHelpers.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "HAL/IConsoleManager.h"
#include "Monster/knightMonsterCrystal.h"
#include "PhysicsEngine/BodySetup.h"
#include "knight.h"

namespace knightCollisionDebug
{
	static int32 DrawCollisions = 0;
	static FAutoConsoleVariableRef CVarDrawCollisions(
		TEXT("knight.Combat.DrawCollisions"), DrawCollisions,
		TEXT("Draw collision shapes of every character and gimmick rock. Cyan: movement capsule, orange: other collision shapes (BodyBlocker), ")
		TEXT("green: mesh physics bodies, purple: rock cover radius and mesh bounds, yellow: monster-only rock walls. 0: off, 1: on"), ECVF_Cheat);

	const FColor CapsuleColor(0, 220, 255);
	const FColor ShapeColor(255, 150, 0);
	const FColor BodyColor(60, 230, 60);
	const FColor RockColor(190, 80, 255);
	const FColor MonsterWallColor(255, 230, 0);

	void DrawShape(const UWorld* World, const UShapeComponent& Shape, const FColor& Color)
	{
		const FVector Location = Shape.GetComponentLocation();
		const FQuat Rotation = Shape.GetComponentQuat();
		if (const UCapsuleComponent* const Capsule = Cast<UCapsuleComponent>(&Shape))
		{
			DrawDebugCapsule(World, Location, Capsule->GetScaledCapsuleHalfHeight(), Capsule->GetScaledCapsuleRadius(), Rotation, Color, false, -1.f, 0, 2.f);
		}
		else if (const UBoxComponent* const Box = Cast<UBoxComponent>(&Shape))
		{
			DrawDebugBox(World, Location, Box->GetScaledBoxExtent(), Rotation, Color, false, -1.f, 0, 2.f);
		}
		else if (const USphereComponent* const Sphere = Cast<USphereComponent>(&Shape))
		{
			DrawDebugSphere(World, Location, Sphere->GetScaledSphereRadius(), 16, Color, false, -1.f, 0, 1.f);
		}
	}

	/** 메시 물리 바디를 뼈의 지금 위치에 그린다. */
	void DrawBodies(const UWorld* World, const USkeletalMeshComponent& Mesh)
	{
		for (const FBodyInstance* const Body : Mesh.Bodies)
		{
			const UBodySetup* const Setup = Body ? Body->GetBodySetup() : nullptr;
			const int32 BoneIndex = Setup ? Mesh.GetBoneIndex(Setup->BoneName) : INDEX_NONE;
			if (BoneIndex == INDEX_NONE)
			{
				continue;
			}
			const FTransform Bone = Mesh.GetBoneTransform(BoneIndex);
			const float Scale = Bone.GetMaximumAxisScale();
			const FTransform BoneNoScale(Bone.GetRotation(), Bone.GetLocation());
			for (const FKSphereElem& Sphere : Setup->AggGeom.SphereElems)
			{
				DrawDebugSphere(World, Bone.TransformPosition(Sphere.Center), Sphere.Radius * Scale, 12, BodyColor, false, -1.f, 0, 1.f);
			}
			for (const FKSphylElem& Sphyl : Setup->AggGeom.SphylElems)
			{
				const FTransform Element = FTransform(Sphyl.Rotation, Sphyl.Center * Bone.GetScale3D()) * BoneNoScale;
				DrawDebugCapsule(World, Element.GetLocation(), (Sphyl.Length * 0.5f + Sphyl.Radius) * Scale, Sphyl.Radius * Scale, Element.GetRotation(),
					BodyColor, false, -1.f, 0, 1.f);
			}
			for (const FKBoxElem& Box : Setup->AggGeom.BoxElems)
			{
				const FTransform Element = FTransform(Box.Rotation, Box.Center * Bone.GetScale3D()) * BoneNoScale;
				DrawDebugBox(World, Element.GetLocation(), FVector(Box.X, Box.Y, Box.Z) * 0.5f * Scale, Element.GetRotation(), BodyColor, false, -1.f, 0, 1.f);
			}
			for (const FKTaperedCapsuleElem& Tapered : Setup->AggGeom.TaperedCapsuleElems)
			{
				const FTransform Element = FTransform(Tapered.Rotation, Tapered.Center * Bone.GetScale3D()) * BoneNoScale;
				const float Radius = FMath::Max(Tapered.Radius0, Tapered.Radius1);
				DrawDebugCapsule(World, Element.GetLocation(), (Tapered.Length * 0.5f + Radius) * Scale, Radius * Scale, Element.GetRotation(),
					BodyColor, false, -1.f, 0, 1.f);
			}
		}
	}
}

void UknightCollisionDebugSubsystem::Tick(float DeltaTime)
{
#if ENABLE_DRAW_DEBUG
	const UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	for (TActorIterator<ACharacter> It(World); It; ++It)
	{
		const ACharacter* const Character = *It;
		TArray<const UShapeComponent*> Shapes;
		Character->GetComponents(Shapes);
		for (const UShapeComponent* const Shape : Shapes)
		{
			if (Shape && Shape->IsCollisionEnabled())
			{
				knightCollisionDebug::DrawShape(World, *Shape,
					Shape == Character->GetCapsuleComponent() ? knightCollisionDebug::CapsuleColor : knightCollisionDebug::ShapeColor);
			}
		}
		if (const USkeletalMeshComponent* const Mesh = Character->GetMesh())
		{
			knightCollisionDebug::DrawBodies(World, *Mesh);
		}
	}
	for (TActorIterator<AknightMonsterCrystal> It(World); It; ++It)
	{
		const AknightMonsterCrystal* const Rock = *It;
		if (!Rock->IsCover())
		{
			continue;
		}
		const FBox Bounds = Rock->GetComponentsBoundingBox(false);
		const FVector Bottom(Rock->GetActorLocation().X, Rock->GetActorLocation().Y, Bounds.Min.Z);
		DrawDebugCylinder(World, Bottom, FVector(Bottom.X, Bottom.Y, Bounds.Max.Z), Rock->GetCoverRadius(), 24, knightCollisionDebug::RockColor, false, -1.f, 0, 2.f);
		DrawDebugBox(World, Bounds.GetCenter(), Bounds.GetExtent(), knightCollisionDebug::RockColor, false, -1.f, 0, 1.f);
		// 몬스터 전용 벽(켜진 것만): 플레이어는 지나가고 몬스터 캡슐만 막힌다.
		TInlineComponentArray<USphereComponent*> Spheres(Rock);
		for (const USphereComponent* const Sphere : Spheres)
		{
			if (Sphere->IsCollisionEnabled() && Sphere->GetCollisionObjectType() == ECC_knightMonsterWall)
			{
				knightCollisionDebug::DrawShape(World, *Sphere, knightCollisionDebug::MonsterWallColor);
			}
		}
	}
#endif
}

TStatId UknightCollisionDebugSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UknightCollisionDebugSubsystem, STATGROUP_Tickables);
}

bool UknightCollisionDebugSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
#if ENABLE_DRAW_DEBUG
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
#else
	return false;
#endif
}

bool UknightCollisionDebugSubsystem::IsTickable() const
{
	return knightCollisionDebug::DrawCollisions != 0;
}
