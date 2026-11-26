#include "Combat/knightFinalUltimateInteractPoint.h"

#include "Combat/knightFinalUltimateExecutionComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"

AknightFinalUltimateInteractPoint::AknightFinalUltimateInteractPoint()
{
	PrimaryActorTick.bCanEverTick = false;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	InteractSphere = CreateDefaultSubobject<USphereComponent>(TEXT("InteractSphere"));
	InteractSphere->SetupAttachment(Root);
	InteractSphere->SetSphereRadius(300.f);
	// 상호작용은 오브젝트 타입 오버랩으로 찾으므로 질의만 켜고, 다른 판정(이동·공격·카메라)에는 걸리지 않게 반응은 다 끈다.
	InteractSphere->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	InteractSphere->SetCollisionObjectType(ECC_WorldDynamic);
	InteractSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractSphere->SetGenerateOverlapEvents(false);

	MarkerComponent = CreateDefaultSubobject<UNiagaraComponent>(TEXT("MarkerComponent"));
	MarkerComponent->SetupAttachment(Root);
	MarkerComponent->bAutoActivate = false;
}

void AknightFinalUltimateInteractPoint::Configure(UknightFinalUltimateExecutionComponent* InOwnerComponent, float InSphereRadius,
	const FText& InPrompt, UNiagaraSystem* InMarkerEffect, float InMarkerScale)
{
	OwnerComponent = InOwnerComponent;
	PromptText = InPrompt;
	if (InteractSphere)
	{
		InteractSphere->SetSphereRadius(FMath::Max(50.f, InSphereRadius));
	}
	if (MarkerComponent)
	{
		MarkerComponent->SetAsset(InMarkerEffect);
		MarkerComponent->SetRelativeScale3D(FVector(FMath::Max(0.01f, InMarkerScale)));
	}
}

void AknightFinalUltimateInteractPoint::SetPointActive(bool bInActive)
{
	bPointActive = bInActive;
	SetActorHiddenInGame(!bInActive);
	if (InteractSphere)
	{
		InteractSphere->SetCollisionEnabled(bInActive ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
	}
	if (MarkerComponent)
	{
		if (bInActive && MarkerComponent->GetAsset())
		{
			MarkerComponent->Activate(true);
		}
		else
		{
			MarkerComponent->DeactivateImmediate();
		}
	}
}

bool AknightFinalUltimateInteractPoint::CanInteract_Implementation(AActor* Interactor) const
{
	if (!bPointActive || !OwnerComponent.IsValid())
	{
		return false;
	}
	return OwnerComponent->CanInteractPoint(Interactor);
}

FText AknightFinalUltimateInteractPoint::GetInteractionPrompt_Implementation() const
{
	return PromptText;
}

float AknightFinalUltimateInteractPoint::GetInteractionDuration_Implementation() const
{
	return 0.f;
}

void AknightFinalUltimateInteractPoint::Interact_Implementation(AActor* Interactor)
{
	if (!bPointActive || !OwnerComponent.IsValid())
	{
		return;
	}
	OwnerComponent->HandlePointInteract(Interactor);
}
