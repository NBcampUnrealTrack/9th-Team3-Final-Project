#include "Animation/knightAnimNotify_SpawnGroundDecal.h"

#include "Combat/knightCombatLibrary.h"
#include "Components/DecalComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "knight.h"

void UknightAnimNotify_SpawnGroundDecal::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);

	AActor* const Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	UWorld* const World = Owner ? Owner->GetWorld() : nullptr;
	if (!DecalMaterial || !World || !World->IsGameWorld())
	{
		UE_LOG(LogknightCombat, Verbose, TEXT("SpawnGroundDecal: skipped (material %s, world %s)"), *GetNameSafe(DecalMaterial), *GetNameSafe(World));
		return;
	}
	const FRotator Facing(0.f, Owner->GetActorRotation().Yaw, 0.f);
	const FVector Source = Owner->GetActorLocation() + Facing.RotateVector(FVector(Offset.X, Offset.Y, 0.0));

	// 앞쪽 지형이 높거나 낮을 수 있어 위아래로 찾는다. 물이면 물속 땅을 찾되, 물 위에는 남기지 않는다.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightSpawnGroundDecal), false, Owner);
	FVector Ground;
	bool bUnderWater = false;
	float WaterSurfaceZ = 0.f;
	if (!UknightCombatLibrary::TraceGroundBelowWater(World, Source + FVector(0.f, 0.f, MaxGroundDistance), Source - FVector(0.f, 0.f, MaxGroundDistance),
		Params, Ground, bUnderWater, WaterSurfaceZ) || bUnderWater)
	{
		UE_LOG(LogknightCombat, Log, TEXT("SpawnGroundDecal: no ground (under water %d) at %s"), bUnderWater ? 1 : 0, *Source.ToCompactString());
		return;
	}
	// 데칼은 X축으로 투영한다 → 아래(-Z)를 보게 피치 -90.
	const float Yaw = bRandomYaw ? FMath::FRandRange(0.f, 360.f) : Facing.Yaw;
	UDecalComponent* const Decal = UGameplayStatics::SpawnDecalAtLocation(World, DecalMaterial, FVector(ProjectionDepth, Radius, Radius),
		Ground, FRotator(-90.f, Yaw, 0.f), 0.f);
	if (!Decal)
	{
		UE_LOG(LogknightCombat, Warning, TEXT("SpawnGroundDecal: failed to spawn %s"), *GetNameSafe(DecalMaterial));
		return;
	}
	Decal->SetFadeScreenSize(0.f);
	// 데칼의 주인은 월드 설정 액터라 '페이드 뒤 주인 지우기'를 쓰면 안 된다 → 컴포넌트 수명으로 지운다.
	Decal->SetFadeOut(LifeTime, FadeTime, false);
	Decal->SetLifeSpan(LifeTime + FadeTime);
	UE_LOG(LogknightCombat, Log, TEXT("SpawnGroundDecal: %s at %s (r%.0f, %.1fs)"), *GetNameSafe(DecalMaterial), *Ground.ToCompactString(), Radius, LifeTime + FadeTime);
}

FString UknightAnimNotify_SpawnGroundDecal::GetNotifyName_Implementation() const
{
	return FString::Printf(TEXT("Ground Decal (r%.0f, %.1fs)"), Radius, LifeTime);
}
