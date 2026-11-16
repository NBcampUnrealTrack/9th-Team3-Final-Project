#include "Character/knightStatusFeedbackComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Camera/knightPlayerCameraManager.h"
#include "Components/MeshComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Sound/SoundBase.h"
#include "System/knightGameplayTags.h"

UknightStatusFeedbackComponent::UknightStatusFeedbackComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	// 걸려 있는 동안에만 돈다.
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UknightStatusFeedbackComponent::BeginPlay()
{
	Super::BeginPlay();

	AbilitySystem = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	UAbilitySystemComponent* const ASC = AbilitySystem.Get();
	if (!ASC || !FeedbackSet)
	{
		return;
	}
	for (const FknightStatusFeedback& Status : FeedbackSet->Statuses)
	{
		if (Status.StatusTag.IsValid() && !TagHandles.Contains(Status.StatusTag))
		{
			TagHandles.Add(Status.StatusTag, ASC->RegisterGameplayTagEvent(Status.StatusTag, EGameplayTagEventType::NewOrRemoved)
				.AddUObject(this, &ThisClass::HandleStatusTagChanged));
		}
	}
	SuperArmorHandle = ASC->RegisterGameplayTagEvent(knightGameplayTags::State_SuperArmor, EGameplayTagEventType::NewOrRemoved)
		.AddUObject(this, &ThisClass::HandleSuperArmorChanged);
	bSuperArmor = ASC->HasMatchingGameplayTag(knightGameplayTags::State_SuperArmor);
	// 이미 걸린 채로 시작했으면 소리 없이 맞춘다.
	RefreshActiveStatus(false);
}

void UknightStatusFeedbackComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearOverlay();
	if (UAbilitySystemComponent* const ASC = AbilitySystem.Get())
	{
		for (const TPair<FGameplayTag, FDelegateHandle>& Pair : TagHandles)
		{
			ASC->RegisterGameplayTagEvent(Pair.Key, EGameplayTagEventType::NewOrRemoved).Remove(Pair.Value);
		}
		ASC->RegisterGameplayTagEvent(knightGameplayTags::State_SuperArmor, EGameplayTagEventType::NewOrRemoved).Remove(SuperArmorHandle);
	}
	TagHandles.Reset();
	Super::EndPlay(EndPlayReason);
}

void UknightStatusFeedbackComponent::HandleStatusTagChanged(const FGameplayTag Tag, int32 NewCount)
{
	RefreshActiveStatus(true);
}

void UknightStatusFeedbackComponent::HandleSuperArmorChanged(const FGameplayTag Tag, int32 NewCount)
{
	bSuperArmor = NewCount > 0;
	if (bSuperArmor)
	{
		// 슈퍼아머 빛남은 겹치기가 없는 메시에만 들어가므로, 켜지는 순간 자리를 비워 준다.
		ClearOverlay();
	}
	else if (ActiveIndex != INDEX_NONE)
	{
		ApplyOverlay();
	}
}

const FknightStatusFeedback* UknightStatusFeedbackComponent::GetActiveStatus() const
{
	return FeedbackSet && FeedbackSet->Statuses.IsValidIndex(ActiveIndex) ? &FeedbackSet->Statuses[ActiveIndex] : nullptr;
}

bool UknightStatusFeedbackComponent::IsLocallyViewed() const
{
	const APawn* const Pawn = Cast<APawn>(GetOwner());
	const APlayerController* const Controller = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	return Controller && Controller->IsLocalController();
}

void UknightStatusFeedbackComponent::RefreshActiveStatus(const bool bPlaySounds)
{
	const UAbilitySystemComponent* const ASC = AbilitySystem.Get();
	int32 NewIndex = INDEX_NONE;
	if (ASC && FeedbackSet)
	{
		for (int32 Index = 0; Index < FeedbackSet->Statuses.Num(); ++Index)
		{
			const FGameplayTag& StatusTag = FeedbackSet->Statuses[Index].StatusTag;
			if (StatusTag.IsValid() && ASC->HasMatchingGameplayTag(StatusTag))
			{
				NewIndex = Index;
				break;
			}
		}
	}
	if (NewIndex == ActiveIndex)
	{
		return;
	}

	const FknightStatusFeedback* const Old = GetActiveStatus();
	ClearOverlay();
	OverlayInstance = nullptr;
	if (Old && bPlaySounds && Old->RemoveSound && IsLocallyViewed())
	{
		UGameplayStatics::PlaySound2D(this, Old->RemoveSound);
	}

	ActiveIndex = NewIndex;
	ActiveTime = 0.f;
	OverlayRefreshAge = 0.f;
	// 걸리자마자 화면 가장자리가 한 번 조여 오게 한다.
	ScreenPulseAge = TNumericLimits<float>::Max();
	const FknightStatusFeedback* const New = GetActiveStatus();
	if (New)
	{
		if (New->BodyOverlay)
		{
			OverlayInstance = UMaterialInstanceDynamic::Create(New->BodyOverlay, this);
		}
		if (!bSuperArmor)
		{
			ApplyOverlay();
		}
		if (bPlaySounds && New->ApplySound && IsLocallyViewed())
		{
			UGameplayStatics::PlaySound2D(this, New->ApplySound);
		}
	}
	SetComponentTickEnabled(New != nullptr);
}

void UknightStatusFeedbackComponent::ApplyOverlay()
{
	AActor* const Owner = GetOwner();
	if (!OverlayInstance || !Owner)
	{
		return;
	}
	TArray<UMeshComponent*> Meshes;
	Owner->GetComponents<UMeshComponent>(Meshes, true);
	for (UMeshComponent* const Mesh : Meshes)
	{
		if (Mesh && Mesh->IsVisible() && !Mesh->GetOverlayMaterial())
		{
			Mesh->SetOverlayMaterial(OverlayInstance);
			OverlayMeshes.AddUnique(Mesh);
		}
	}
}

void UknightStatusFeedbackComponent::ClearOverlay()
{
	for (const TWeakObjectPtr<UMeshComponent>& Mesh : OverlayMeshes)
	{
		if (Mesh.IsValid() && OverlayInstance && Mesh->GetOverlayMaterial() == OverlayInstance)
		{
			Mesh->SetOverlayMaterial(nullptr);
		}
	}
	OverlayMeshes.Reset();
}

void UknightStatusFeedbackComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const FknightStatusFeedback* const Status = GetActiveStatus();
	if (!Status)
	{
		SetComponentTickEnabled(false);
		return;
	}
	ActiveTime += DeltaTime;

	// 몸: 숨 쉬듯 변하는 세기 + 걸리는 순간 잠깐 밝게.
	if (OverlayInstance)
	{
		const float Breath = 1.f + Status->BodyPulseAmount * FMath::Sin(ActiveTime * UE_TWO_PI / Status->BodyPulseTime);
		const float Flash = FMath::Lerp(Status->ApplyFlashScale, 1.f, FMath::Clamp(ActiveTime / Status->ApplyFlashTime, 0.f, 1.f));
		OverlayInstance->SetVectorParameterValue(Status->BodyColorParameter, Status->BodyColor);
		OverlayInstance->SetScalarParameterValue(Status->BodyIntensityParameter, Status->BodyIntensity * Breath * Flash);

		// 걸려 있는 동안 장착이 바뀌어 새 메시가 생기거나, 다른 겹치기가 빠진 메시에 다시 입힌다.
		OverlayRefreshAge += DeltaTime;
		if (!bSuperArmor && OverlayRefreshAge >= OverlayRefreshInterval)
		{
			OverlayRefreshAge = 0.f;
			ApplyOverlay();
		}
	}

	// 화면: 간격마다 가장자리 색을 다시 잡는다(부를 때마다 한 번 조여 오고, 안 부르면 스스로 걷힌다).
	if (Status->ScreenStrength > 0.f)
	{
		ScreenPulseAge += DeltaTime;
		if (ScreenPulseAge >= Status->ScreenPulseInterval)
		{
			ScreenPulseAge = 0.f;
			const APawn* const Pawn = Cast<APawn>(GetOwner());
			const APlayerController* const Controller = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
			if (Controller && Controller->IsLocalController())
			{
				if (AknightPlayerCameraManager* const Camera = Cast<AknightPlayerCameraManager>(Controller->PlayerCameraManager))
				{
					Camera->HoldStatusEdge(Status->ScreenTint, Status->ScreenStrength);
				}
			}
		}
	}
}
