#include "Animation/knightAnimNotify_MeleeArea.h"

#include "Combat/knightMeleeTraceComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

void UknightAnimNotify_MeleeArea::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);
	// 에디터 미리보기 액터에는 판정 컴포넌트가 없어 피해 판정은 건너뛴다.
	const AActor* const Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	if (UknightMeleeTraceComponent* const Trace = Owner ? Owner->FindComponentByClass<UknightMeleeTraceComponent>() : nullptr)
	{
		Trace->HitArea(Owner->GetActorTransform().TransformPosition(Offset), Radius, bKnockbackFromCenter ? FMath::Max(KnockbackScale, KINDA_SMALL_NUMBER) : 0.f, bUnparryable);
	}
	UWorld* const World = MeshComp ? MeshComp->GetWorld() : nullptr;
	if (ImpactRingEffect && World && World->GetNetMode() != NM_DedicatedServer)
	{
		const FTransform Basis = Owner ? Owner->GetActorTransform() : MeshComp->GetComponentTransform();
		const FVector Center = Basis.TransformPosition(Offset);
		FHitResult GroundHit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(knightMeleeAreaRing), false, Owner);
		const bool bGround = World->LineTraceSingleByObjectType(GroundHit, Center + FVector(0.f, 0.f, 300.f), Center - FVector(0.f, 0.f, 1000.f),
			FCollisionObjectQueryParams(ECC_WorldStatic), Params);
		const FVector RingLoc = bGround ? GroundHit.ImpactPoint : Center;
		const float RingScale = Radius / FMath::Max(ImpactRingReferenceRadius, 1.f);
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, ImpactRingEffect, RingLoc, FRotator(0.f, Basis.Rotator().Yaw, 0.f),
			FVector(RingScale), true, true, ENCPoolMethod::AutoRelease);
	}
}

FString UknightAnimNotify_MeleeArea::GetNotifyName_Implementation() const
{
	return FString::Printf(TEXT("Melee Area (r%.0f)"), Radius);
}
