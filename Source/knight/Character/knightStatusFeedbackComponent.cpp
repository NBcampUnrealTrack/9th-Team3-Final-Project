#include "Character/knightStatusFeedbackComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Camera/knightPlayerCameraManager.h"
#include "Components/MeshComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "Engine/SkinnedAsset.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "System/knightGameplayTags.h"
#include "UObject/ConstructorHelpers.h"

const FName UknightStatusFeedbackComponent::BaseRimInstanceName(TEXT("KnightBaseRimOverlay"));

UknightStatusFeedbackComponent::UknightStatusFeedbackComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	// 걸려 있는 동안이나 기본 테두리 빛이 켜져 있을 때만 돈다(BeginPlay에서 정함).
	PrimaryComponentTick.bStartWithTickEnabled = false;

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> BaseRimFinder(TEXT("/Game/Knight/Abilities/Cues/M_Knight_StatusOverlay.M_Knight_StatusOverlay"));
	if (BaseRimFinder.Succeeded())
	{
		BaseRimMaterial = BaseRimFinder.Object;
	}
	// 흑관 몸통은 각진 망토 면마다 테두리 빛이 얹혀 반들거려 보여서 기본 테두리 빛에서 뺀다.
	BaseRimExcludedMeshes.Add(TSoftObjectPtr<USkinnedAsset>(FSoftObjectPath(TEXT("/Game/Knights/Parts/Heukgwan/Body/V1/SK_Heukgwan_Body_V1.SK_Heukgwan_Body_V1"))));
	BaseRimExcludedMeshes.Add(TSoftObjectPtr<USkinnedAsset>(FSoftObjectPath(TEXT("/Game/Knights/Parts/Heukgwan/Body/V2/SK_Heukgwan_Body_V2.SK_Heukgwan_Body_V2"))));
}

bool UknightStatusFeedbackComponent::IsBaseRimExcluded(const UMeshComponent* Mesh) const
{
	const USkinnedMeshComponent* const Skinned = Cast<USkinnedMeshComponent>(Mesh);
	const USkinnedAsset* const Asset = Skinned ? Skinned->GetSkinnedAsset() : nullptr;
	if (!Asset)
	{
		return false;
	}
	const FSoftObjectPath AssetPath(Asset);
	for (const TSoftObjectPtr<USkinnedAsset>& Excluded : BaseRimExcludedMeshes)
	{
		if (Excluded.ToSoftObjectPath() == AssetPath)
		{
			return true;
		}
	}
	return false;
}

bool UknightStatusFeedbackComponent::CanTakeOverlay(const UMeshComponent* Mesh)
{
	if (!Mesh)
	{
		return false;
	}
	const UMaterialInterface* const Current = Mesh->GetOverlayMaterial();
	return !Current || (Current->GetFName() == BaseRimInstanceName && Current->GetOuter() && Current->GetOuter()->IsA<UknightStatusFeedbackComponent>());
}

void UknightStatusFeedbackComponent::CreateBaseRim()
{
	BaseRimInstance = nullptr;
	if (!bBaseRim || !BaseRimMaterial)
	{
		return;
	}
	// 다른 겹치기 쪽(CanTakeOverlay)이 이름으로 알아보므로 정해진 이름으로 만든다. 색·세기는 상태이상 몸 효과와 같은 파라미터를 쓴다.
	BaseRimInstance = UMaterialInstanceDynamic::Create(BaseRimMaterial, this, BaseRimInstanceName);
	BaseRimInstance->SetVectorParameterValue(TEXT("Color"), BaseRimColor);
	BaseRimInstance->SetScalarParameterValue(TEXT("Intensity"), BaseRimIntensity);
	BaseRimInstance->SetScalarParameterValue(BaseRimPowerParameter, BaseRimPower);
	BaseRimInstance->SetScalarParameterValue(TEXT("ExposureCompensation"), BaseRimExposureCompensation);
}

void UknightStatusFeedbackComponent::BeginPlay()
{
	Super::BeginPlay();

	CreateBaseRim();
	AbilitySystem = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	UAbilitySystemComponent* const ASC = AbilitySystem.Get();
	if (!ASC || !FeedbackSet)
	{
		ApplyOverlay();
		SetComponentTickEnabled(BaseRimInstance != nullptr);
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
	if (!bSuperArmor)
	{
		ApplyOverlay();
	}
	SetComponentTickEnabled(GetActiveStatus() != nullptr || BaseRimInstance != nullptr);
}

void UknightStatusFeedbackComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearOverlay();
	ClearStatusParticle();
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
	else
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
	ClearStatusParticle();
	OverlayInstance = nullptr;
	if (Old && bPlaySounds && Old->RemoveSound && IsLocallyViewed())
	{
		UGameplayStatics::PlaySound2D(this, Old->RemoveSound);
	}

	ActiveIndex = NewIndex;
	ActiveStackCount = 1;
	ActiveTime = 0.f;
	OverlayRefreshAge = 0.f;
	// 걸리자마자 화면 가장자리가 한 번 조여 오게 한다.
	ScreenPulseAge = TNumericLimits<float>::Max();
	const FknightStatusFeedback* const New = GetActiveStatus();
	if (New)
	{
		ActiveStackCount = QueryStatusStackCount(New->StatusTag);
		if (New->BodyOverlay)
		{
			OverlayInstance = UMaterialInstanceDynamic::Create(New->BodyOverlay, this);
		}
		StartStatusParticle(*New);
		if (bPlaySounds && New->ApplySound && IsLocallyViewed())
		{
			UGameplayStatics::PlaySound2D(this, New->ApplySound);
		}
	}
	// 상태이상 몸 효과를 입히거나, 풀렸으면 기본 테두리 빛으로 되돌린다.
	if (!bSuperArmor)
	{
		ApplyOverlay();
	}
	SetComponentTickEnabled(New != nullptr || BaseRimInstance != nullptr);
}

void UknightStatusFeedbackComponent::ApplyOverlay()
{
	AActor* const Owner = GetOwner();
	// 상태이상 몸 효과가 있으면 그것, 없으면 기본 테두리 빛.
	UMaterialInstanceDynamic* const Wanted = GetActiveStatus() && OverlayInstance ? OverlayInstance.Get() : BaseRimInstance.Get();
	if (!Wanted || !Owner)
	{
		return;
	}
	TArray<UMeshComponent*> Meshes;
	Owner->GetComponents<UMeshComponent>(Meshes, true);
	for (UMeshComponent* const Mesh : Meshes)
	{
		if (!Mesh || !Mesh->IsVisible())
		{
			continue;
		}
		// 비어 있거나 이 컴포넌트 것만 바꿔 끼운다. 다른 겹치기(파괴 부위 그을림, 슈퍼아머 빛남)는 그대로 둔다.
		const UMaterialInterface* const Current = Mesh->GetOverlayMaterial();
		// 기본 테두리 빛을 빼는 메시: 넣지 않고, 이미 들어가 있으면 걷어 낸다(장비를 바꿔 입은 경우).
		if (Wanted == BaseRimInstance && IsBaseRimExcluded(Mesh))
		{
			if (Current == BaseRimInstance)
			{
				Mesh->SetOverlayMaterial(nullptr);
			}
			continue;
		}
		if (Current != Wanted && (!Current || Current == OverlayInstance || Current == BaseRimInstance))
		{
			Mesh->SetOverlayMaterial(Wanted);
			OverlayMeshes.AddUnique(Mesh);
		}
	}
}

void UknightStatusFeedbackComponent::ClearOverlay()
{
	for (const TWeakObjectPtr<UMeshComponent>& Mesh : OverlayMeshes)
	{
		const UMaterialInterface* const Current = Mesh.IsValid() ? Mesh->GetOverlayMaterial() : nullptr;
		if (Current && (Current == OverlayInstance || Current == BaseRimInstance))
		{
			Mesh->SetOverlayMaterial(nullptr);
		}
	}
	OverlayMeshes.Reset();
}

void UknightStatusFeedbackComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// 장착이 바뀌어 새 메시가 생기거나, 다른 겹치기가 빠진 메시에 다시 입힌다.
	OverlayRefreshAge += DeltaTime;
	if (!bSuperArmor && OverlayRefreshAge >= OverlayRefreshInterval)
	{
		OverlayRefreshAge = 0.f;
		ApplyOverlay();
	}

	const FknightStatusFeedback* const Status = GetActiveStatus();
	if (!Status)
	{
		if (!BaseRimInstance)
		{
			SetComponentTickEnabled(false);
		}
		return;
	}

	const int32 CurrentStacks = QueryStatusStackCount(Status->StatusTag);
	if (CurrentStacks != ActiveStackCount)
	{
		if (CurrentStacks > ActiveStackCount)
		{
			// 중첩이 1단계 더 오르면 순간 플래시·화면 조임·적용음을 다시 낸다.
			ActiveTime = 0.f;
			ScreenPulseAge = TNumericLimits<float>::Max();
			if (Status->ApplySound && IsLocallyViewed())
			{
				UGameplayStatics::PlaySound2D(this, Status->ApplySound);
			}
		}
		ActiveStackCount = CurrentStacks;
		UpdateStatusParticleScale(*Status);
	}

	ActiveTime += DeltaTime;

	const float StackIndex = static_cast<float>(FMath::Max(0, ActiveStackCount - 1));
	const float BodyScale = 1.f + Status->StackBodyIntensityStep * StackIndex;
	const float PulseSpeed = 1.f + Status->StackPulseSpeedStep * StackIndex;
	const float ScreenScale = 1.f + Status->StackScreenStrengthStep * StackIndex;

	// 몸: 숨 쉬듯 변하는 세기 + 걸리는 순간 잠깐 밝게.
	if (OverlayInstance)
	{
		const float Breath = 1.f + Status->BodyPulseAmount * FMath::Sin(ActiveTime * PulseSpeed * UE_TWO_PI / Status->BodyPulseTime);
		const float Flash = FMath::Lerp(Status->ApplyFlashScale, 1.f, FMath::Clamp(ActiveTime / Status->ApplyFlashTime, 0.f, 1.f));
		OverlayInstance->SetVectorParameterValue(Status->BodyColorParameter, Status->BodyColor);
		OverlayInstance->SetScalarParameterValue(Status->BodyIntensityParameter, Status->BodyIntensity * BodyScale * Breath * Flash);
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
					Camera->HoldStatusEdge(Status->ScreenTint, FMath::Clamp(Status->ScreenStrength * ScreenScale, 0.f, 1.f));
				}
			}
		}
	}
}

int32 UknightStatusFeedbackComponent::QueryStatusStackCount(const FGameplayTag& StatusTag) const
{
	const UAbilitySystemComponent* const ASC = AbilitySystem.Get();
	if (!ASC || !StatusTag.IsValid())
	{
		return 1;
	}
	int32 MaxStacks = 0;
	for (const FActiveGameplayEffect& ActiveGE : &ASC->GetActiveGameplayEffects())
	{
		if (ActiveGE.IsPendingRemove || ActiveGE.bIsInhibited || !ActiveGE.Spec.Def)
		{
			continue;
		}
		bool bMatches = ActiveGE.Spec.Def->GetGrantedTags().HasTag(StatusTag)
			|| ActiveGE.Spec.DynamicGrantedTags.HasTag(StatusTag);
		if (!bMatches)
		{
			for (const FGameplayEffectCue& Cue : ActiveGE.Spec.Def->GameplayCues)
			{
				if (Cue.GameplayCueTags.HasTag(StatusTag))
				{
					bMatches = true;
					break;
				}
			}
		}
		if (bMatches)
		{
			MaxStacks = FMath::Max(MaxStacks, ActiveGE.Spec.GetStackCount());
		}
	}
	return FMath::Max(1, MaxStacks);
}

void UknightStatusFeedbackComponent::StartStatusParticle(const FknightStatusFeedback& Status)
{
	ClearStatusParticle();
	AActor* const Owner = GetOwner();
	if (!Status.LoopParticle || !Owner || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	USkeletalMeshComponent* const SkeletalMesh = Owner->FindComponentByClass<USkeletalMeshComponent>();
	USceneComponent* const AttachTarget = SkeletalMesh ? static_cast<USceneComponent*>(SkeletalMesh) : Owner->GetRootComponent();
	if (!AttachTarget)
	{
		return;
	}
	// 스켈레탈 메시 원점이 발바닥(Z=0)에 있으므로 몸통 높이(95cm)로 올려 상자 방출 범위가 지면 아래로 치우치지 않게 한다.
	const FVector AttachOffset = SkeletalMesh ? FVector(0.f, 0.f, 95.f) : FVector::ZeroVector;
	const EAttachLocation::Type AttachRule = SkeletalMesh ? EAttachLocation::KeepRelativeOffset : EAttachLocation::SnapToTarget;
	StatusParticleComponent = UNiagaraFunctionLibrary::SpawnSystemAttached(Status.LoopParticle, AttachTarget, NAME_None,
		AttachOffset, FRotator::ZeroRotator, AttachRule, false, true, ENCPoolMethod::None);
	UpdateStatusParticleScale(Status);
}

void UknightStatusFeedbackComponent::UpdateStatusParticleScale(const FknightStatusFeedback& Status) const
{
	if (!StatusParticleComponent)
	{
		return;
	}
	const float ParticleScale = 1.f + Status.StackParticleScaleStep * static_cast<float>(FMath::Max(0, ActiveStackCount - 1));
	StatusParticleComponent->SetRelativeScale3D(FVector(ParticleScale));
	StatusParticleComponent->SetVariableFloat(TEXT("User.StackScale"), ParticleScale);
	StatusParticleComponent->SetVariableFloat(TEXT("StackScale"), ParticleScale);
}

void UknightStatusFeedbackComponent::ClearStatusParticle()
{
	if (StatusParticleComponent)
	{
		StatusParticleComponent->Deactivate();
		StatusParticleComponent->DestroyComponent();
		StatusParticleComponent = nullptr;
	}
}
