#include "Animation/knightAnimNotify_UltShockwave.h"

#include "Combat/knightCombatLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Monster/knightMonsterCrystal.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"

void UknightAnimNotify_UltShockwave::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);

	AActor* const Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	UWorld* const World = Owner ? Owner->GetWorld() : nullptr;
	if (!World || !World->IsGameWorld() || !SectorTemplate || SectorCount <= 0)
	{
		return;
	}
	FHitResult Hit;
	const FVector Source = Owner->GetActorLocation();
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(knightUltShockwave), false, Owner);
	if (!World->LineTraceSingleByObjectType(Hit, Source + FVector(0.f, 0.f, MaxGroundDistance), Source - FVector(0.f, 0.f, MaxGroundDistance),
		FCollisionObjectQueryParams(ECC_WorldStatic), Params))
	{
		return;
	}
	const FVector Center(Source.X, Source.Y, Hit.ImpactPoint.Z);

	struct FCover
	{
		TWeakObjectPtr<AknightMonsterCrystal> Crystal;
		FVector2D Location;
		float CoverRadius = 0.f;
		bool bBlocked = false;
	};
	TArray<FCover> Covers;
	for (TActorIterator<AknightMonsterCrystal> It(World); It; ++It)
	{
		AknightMonsterCrystal* const Crystal = *It;
		if (Crystal && Crystal->IsCover()
			&& FVector::DistSquared2D(Crystal->GetActorLocation(), Center) <= FMath::Square(Radius + Crystal->GetCoverRadius()))
		{
			Covers.Add({ Crystal, FVector2D(Crystal->GetActorLocation() - Center), Crystal->GetCoverRadius() });
		}
	}

	for (int32 Index = 0; Index < SectorCount; ++Index)
	{
		const float Yaw = 360.f * Index / SectorCount;
		const FVector2D Direction(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw)));
		// 이 방향 선분(중심 → 반지름 끝)을 가로막는 가장 가까운 바위 앞에서 멈춘다.
		float Reach = Radius;
		for (FCover& Cover : Covers)
		{
			const float Along = FVector2D::DotProduct(Cover.Location, Direction);
			const float Across = FMath::Abs(FVector2D::CrossProduct(Direction, Cover.Location));
			if (Along > 0.f && Along < Radius && Across <= Cover.CoverRadius)
			{
				const float Stop = Along - Cover.CoverRadius * CoverStopScale;
				if (Stop < Reach)
				{
					Reach = Stop;
				}
				Cover.bBlocked = true;
			}
		}
		if (Reach < MinReach)
		{
			continue;
		}
		// 생성 전에 Reach를 넣어야 첫 입자부터 그 거리로 나간다.
		if (UNiagaraComponent* const Sector = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, SectorTemplate, Center, FRotator(0.f, Yaw, 0.f),
			FVector::OneVector, true, false))
		{
			Sector->SetVariableFloat(TEXT("User.Reach"), Reach);
			Sector->Activate(true);
		}
	}

	if (!BlockedTemplate)
	{
		return;
	}
	const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	if (EffectsQuality == 0)
	{
		// Q0에서는 SectorTemplate(User.Reach)의 엄폐 컷아웃만으로 안전지대 경계를 명확히 보여준다.
		return;
	}
	const float BlockedScaleMultiplier = EffectsQuality >= 3 ? 1.f : (EffectsQuality == 2 ? 0.88f : 0.70f);
	// 충격파가 바위에 닿는 순간 바위 앞면에서 흙먼지가 튄다.
	const float WaveSpeed = Radius / WaveTime;
	for (const FCover& Cover : Covers)
	{
		if (!Cover.bBlocked)
		{
			continue;
		}
		const FVector2D Toward = Cover.Location.GetSafeNormal();
		const float Distance = FMath::Max(Cover.Location.Size() - Cover.CoverRadius, 0.f);
		const FVector Face = Center + FVector(Toward * Distance, 0.f);
		const FRotator Facing(0.f, FMath::RadiansToDegrees(FMath::Atan2(-Toward.Y, -Toward.X)), 0.f);
		TWeakObjectPtr<UWorld> WeakWorld(World);
		TObjectPtr<UNiagaraSystem> Template = BlockedTemplate;
		const float Scale = BlockedScale * BlockedScaleMultiplier;
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(World, [WeakWorld, Template, Face, Facing, Scale]()
		{
			if (UWorld* const Target = WeakWorld.Get())
			{
				UNiagaraFunctionLibrary::SpawnSystemAtLocation(Target, Template, Face, Facing, FVector(Scale));
			}
		}), FMath::Max(Distance / WaveSpeed, 0.01f), false);
	}
}

FString UknightAnimNotify_UltShockwave::GetNotifyName_Implementation() const
{
	return TEXT("Ult Shockwave");
}
