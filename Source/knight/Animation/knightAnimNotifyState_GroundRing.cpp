#include "Animation/knightAnimNotifyState_GroundRing.h"

#include "Combat/knightCombatLibrary.h"
#include "Components/DecalComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

namespace knightGroundRing
{
	bool TraceGround(UWorld& World, const FVector& Source, float Reach, const FCollisionQueryParams& Params, FVector& OutGround)
	{
		FHitResult Hit;
		if (!World.LineTraceSingleByObjectType(Hit, Source + FVector(0.f, 0.f, Reach), Source - FVector(0.f, 0.f, Reach),
			FCollisionObjectQueryParams(ECC_WorldStatic), Params))
		{
			return false;
		}
		OutGround = Hit.ImpactPoint;
		return true;
	}
}

void UknightAnimNotifyState_GroundRing::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	AActor* const Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	UWorld* const World = Owner ? Owner->GetWorld() : nullptr;
	if (!World || !World->IsGameWorld())
	{
		return;
	}
	if (FActiveRing* const Previous = ActiveRings.Find(MeshComp))
	{
		StopRing(*Previous);
	}

	const FCollisionQueryParams Params(SCENE_QUERY_STAT(knightGroundRing), false, Owner);
	FVector Center;
	if (!knightGroundRing::TraceGround(*World, Owner->GetActorLocation(), MaxGroundDistance, Params, Center))
	{
		return;
	}

	FActiveRing& Ring = ActiveRings.Add(MeshComp);
	if (DecalMaterial)
	{
		// 아래(-Z)로 투영한다. 데칼 크기는 반 길이(투영 깊이, 가로, 세로).
		const float Half = Radius * RingBoxScale;
		if (UDecalComponent* const Decal = UGameplayStatics::SpawnDecalAtLocation(World, DecalMaterial, FVector(DecalDepth, Half, Half), Center,
			FRotator(-90.f, Owner->GetActorRotation().Yaw, 0.f)))
		{
			Decal->SetFadeIn(0.f, FadeIn);
			Ring.Decal = Decal;
		}
	}

	if (EdgeTemplate && EdgePointCount > 0)
	{
		// 둘레 지점마다 그 자리 바닥에 놓는다. 위로 찾을 때 절벽 위로 올라가지 않게 중심 높이 기준으로 찾는다.
		for (int32 Index = 0; Index < EdgePointCount; ++Index)
		{
			const float Angle = 2.f * UE_PI * Index / EdgePointCount;
			const FVector Source = Center + FVector(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, 0.f);
			FVector Ground;
			if (!knightGroundRing::TraceGround(*World, Source, MaxGroundDistance, Params, Ground))
			{
				continue;
			}
			UNiagaraComponent* const Edge = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, EdgeTemplate, Ground,
				FRotator(0.f, FMath::RadiansToDegrees(Angle) + 90.f, 0.f), FVector::OneVector, true, true, ENCPoolMethod::None);
			if (Edge)
			{
				UknightCombatLibrary::MuteShowcaseEffectAudio(Owner, Edge);
				Ring.Edges.Add(Edge);
			}
		}
	}
}

void UknightAnimNotifyState_GroundRing::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);

	FActiveRing Ring;
	if (ActiveRings.RemoveAndCopyValue(MeshComp, Ring))
	{
		StopRing(Ring);
	}
	// 사라진 메시의 항목도 정리한다(몬스터가 죽어 지워진 경우).
	for (auto It = ActiveRings.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			StopRing(It.Value());
			It.RemoveCurrent();
		}
	}
}

void UknightAnimNotifyState_GroundRing::StopRing(FActiveRing& Ring) const
{
	if (UDecalComponent* const Decal = Ring.Decal.Get())
	{
		// 데칼의 주인은 월드 세팅 액터라 주인을 지우면 안 된다.
		Decal->SetFadeOut(0.f, FMath::Max(FadeOut, 0.01f), false);
	}
	for (const TWeakObjectPtr<UNiagaraComponent>& Edge : Ring.Edges)
	{
		if (UNiagaraComponent* const Component = Edge.Get())
		{
			// 생성만 멈추고 남은 불길은 수명대로 진다. 자동 파괴라 다 지면 사라진다.
			Component->Deactivate();
		}
	}
	Ring.Decal.Reset();
	Ring.Edges.Reset();
}

FString UknightAnimNotifyState_GroundRing::GetNotifyName_Implementation() const
{
	return FString::Printf(TEXT("Ground Ring (%.0f m)"), Radius / 100.f);
}
