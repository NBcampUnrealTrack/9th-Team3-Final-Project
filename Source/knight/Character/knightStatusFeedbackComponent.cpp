#include "Character/knightStatusFeedbackComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Camera/knightPlayerCameraManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/MeshComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkinnedAsset.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Interfaces/Interface_PostProcessVolume.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "System/knightGameplayTags.h"
#include "UObject/ConstructorHelpers.h"

const FName UknightStatusFeedbackComponent::BaseRimInstanceName(TEXT("KnightBaseRimOverlay"));
const FName UknightStatusFeedbackComponent::SubtleBaseRimInstanceName(TEXT("KnightSubtleBaseRimOverlay"));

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
	const bool bIsBaseRim = Current
		&& (Current->GetFName() == BaseRimInstanceName || Current->GetFName() == SubtleBaseRimInstanceName)
		&& Current->GetOuter()
		&& Current->GetOuter()->IsA<UknightStatusFeedbackComponent>();
	return !Current || bIsBaseRim;
}

void UknightStatusFeedbackComponent::CreateBaseRim()
{
	BaseRimInstance = nullptr;
	SubtleBaseRimInstance = nullptr;
	AppliedAmbientDarkness = -1.f;
	EffectiveBaseRimIntensity = 0.f;
	EffectiveExcludedRimIntensity = 0.f;
	if (!bBaseRim || !BaseRimMaterial || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	// 다른 겹치기 쪽(CanTakeOverlay)이 이름으로 알아보므로 정해진 이름으로 만든다. 색·세기는 상태이상 몸 효과와 같은 파라미터를 쓴다.
	BaseRimInstance = UMaterialInstanceDynamic::Create(BaseRimMaterial, this, BaseRimInstanceName);
	if (bAdaptiveDarkRim && bSubtleRimOnExcludedMeshesInDark)
	{
		SubtleBaseRimInstance = UMaterialInstanceDynamic::Create(BaseRimMaterial, this, SubtleBaseRimInstanceName);
	}
	TargetAmbientDarkness = EvaluateAmbientDarkness();
	CurrentAmbientDarkness = TargetAmbientDarkness;
	UpdateBaseRimParameters(true);
}

void UknightStatusFeedbackComponent::RefreshWorldLightsCache()
{
	CachedDirectionalLights.Reset();
	CachedSkyLights.Reset();
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		if (UDirectionalLightComponent* const Comp = Cast<UDirectionalLightComponent>(It->GetLightComponent()))
		{
			CachedDirectionalLights.Add(Comp);
		}
	}
	for (TActorIterator<ASkyLight> It(World); It; ++It)
	{
		if (USkyLightComponent* const Comp = It->GetLightComponent())
		{
			CachedSkyLights.Add(Comp);
		}
	}
	bWorldLightsCached = true;
}

float UknightStatusFeedbackComponent::EvaluateAmbientDarkness()
{
	if (!bAdaptiveDarkRim)
	{
		return 0.f;
	}
	if (const UAbilitySystemComponent* const ASC = AbilitySystem.Get())
	{
		// 보스 암전 패턴(잔향 어둠 강습·공명) 중에는 배경이 어둡게 닫히므로 플레이어 실루엣 림을 최대로 확보한다.
		if (ASC->HasMatchingGameplayTag(knightGameplayTags::State_LockOn_Blocked))
		{
			return 1.f;
		}
	}

	const AActor* const Owner = GetOwner();
	UWorld* const World = GetWorld();
	if (!Owner || !World)
	{
		return 0.f;
	}

	// 월드 라이트 캐시가 비어 있거나 캐시된 라이트가 해제된 경우에만 액터 순회를 다시 수행한다.
	bool bNeedLightsRefresh = !bWorldLightsCached || (CachedDirectionalLights.IsEmpty() && CachedSkyLights.IsEmpty());
	if (!bNeedLightsRefresh)
	{
		for (const TWeakObjectPtr<UDirectionalLightComponent>& LightPtr : CachedDirectionalLights)
		{
			if (!LightPtr.IsValid())
			{
				bNeedLightsRefresh = true;
				break;
			}
		}
	}
	if (!bNeedLightsRefresh)
	{
		for (const TWeakObjectPtr<USkyLightComponent>& SkyPtr : CachedSkyLights)
		{
			if (!SkyPtr.IsValid())
			{
				bNeedLightsRefresh = true;
				break;
			}
		}
	}
	if (bNeedLightsRefresh)
	{
		RefreshWorldLightsCache();
	}

	const FVector ProbeStart = Owner->GetActorLocation() + FVector(0.f, 0.f, 100.f);
	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(KnightAdaptiveRim), false, Owner);
	FHitResult RoofHit;
	const bool bUnderRoof = World->LineTraceSingleByChannel(
		RoofHit, ProbeStart, ProbeStart + FVector(0.f, 0.f, 5000.f), ECC_Visibility, TraceParams);

	float DirIllum = 0.f;
	for (const TWeakObjectPtr<UDirectionalLightComponent>& LightPtr : CachedDirectionalLights)
	{
		const UDirectionalLightComponent* const Light = LightPtr.Get();
		if (!Light || !Light->IsVisible() || !Light->bAffectsWorld)
		{
			continue;
		}
		const float Lum = FMath::Max(Light->Intensity, 0.f) * FMath::Clamp(Light->GetLightColor().GetLuminance(), 0.25f, 1.5f);
		if (Lum <= KINDA_SMALL_NUMBER)
		{
			continue;
		}
		const FVector ToLight = -Light->GetDirection().GetSafeNormal();
		FHitResult SunHit;
		const bool bBlocked = ToLight.Z <= 0.05f
			|| World->LineTraceSingleByChannel(SunHit, ProbeStart, ProbeStart + ToLight * 2500.f, ECC_Visibility, TraceParams);
		DirIllum = FMath::Max(DirIllum, bBlocked ? Lum * 0.08f : Lum);
	}

	float SkyIllum = 0.f;
	for (const TWeakObjectPtr<USkyLightComponent>& SkyPtr : CachedSkyLights)
	{
		const USkyLightComponent* const Sky = SkyPtr.Get();
		if (!Sky || !Sky->IsVisible() || !Sky->bAffectsWorld)
		{
			continue;
		}
		const float Lum = FMath::Max(Sky->Intensity, 0.f) * FMath::Clamp(Sky->GetLightColor().GetLuminance(), 0.25f, 1.5f);
		SkyIllum = FMath::Max(SkyIllum, Lum);
	}
	if (bUnderRoof)
	{
		SkyIllum *= 0.30f;
	}

	float PostProcessDarkBias = 0.f;
	bool bFoundExposureBias = false;
	float ActiveExposureBias = 0.f;
	for (IInterface_PostProcessVolume& Volume : World->GetPostProcessVolumeIterator())
	{
		const FPostProcessVolumeProperties Props = Volume.GetProperties();
		if (!Props.bIsEnabled || !Props.Settings || Props.BlendWeight <= 0.f || !Props.Settings->bOverride_AutoExposureBias)
		{
			continue;
		}
		if (!Props.bIsUnbound && !Volume.EncompassesPoint(ProbeStart, 0.f, nullptr))
		{
			continue;
		}
		// GetPostProcessVolumeIterator는 우선순위 오름차순 반환이므로 마지막 유효 값이 최우선 볼륨이다.
		ActiveExposureBias = Props.Settings->AutoExposureBias;
		bFoundExposureBias = true;
	}
	if (bFoundExposureBias && ActiveExposureBias < -0.35f)
	{
		PostProcessDarkBias = FMath::Clamp((-ActiveExposureBias - 0.35f) / 1.8f, 0.f, 0.45f);
	}

	const float EffectiveIllum = DirIllum + SkyIllum * 1.6f;
	const float BaseDarkness = 1.f - FMath::SmoothStep(0.4f, 5.5f, EffectiveIllum);
	float FinalDarkness = FMath::Clamp(BaseDarkness + PostProcessDarkBias, 0.f, 1.f);
	// 개방된 하늘 아래(달밤 호수·야외)는 배경 안개·수면 대비로 실루엣이 이미 읽히므로 과도한 림 상승을 제한한다.
	if (!bUnderRoof)
	{
		FinalDarkness = FMath::Min(FinalDarkness, 0.35f);
	}
	return FinalDarkness;
}

void UknightStatusFeedbackComponent::UpdateBaseRimParameters(const bool bForce)
{
	if (!BaseRimInstance)
	{
		return;
	}
	if (!bForce && FMath::IsNearlyEqual(CurrentAmbientDarkness, AppliedAmbientDarkness, 0.005f))
	{
		return;
	}
	AppliedAmbientDarkness = CurrentAmbientDarkness;

	const float DarkAlpha = bAdaptiveDarkRim ? FMath::Clamp(CurrentAmbientDarkness, 0.f, 1.f) : 0.f;
	const FLinearColor EffectiveColor = FMath::Lerp(BaseRimColor, DarkBaseRimColor, DarkAlpha);
	EffectiveBaseRimIntensity = FMath::Lerp(BaseRimIntensity, DarkBaseRimIntensity, DarkAlpha);
	const float EffectivePower = FMath::Lerp(BaseRimPower, DarkBaseRimPower, DarkAlpha);
	const float EffectiveFill = FMath::Lerp(0.f, DarkBaseRimFill, DarkAlpha);

	BaseRimInstance->SetVectorParameterValue(TEXT("Color"), EffectiveColor);
	BaseRimInstance->SetScalarParameterValue(TEXT("Intensity"), EffectiveBaseRimIntensity);
	BaseRimInstance->SetScalarParameterValue(BaseRimPowerParameter, EffectivePower);
	BaseRimInstance->SetScalarParameterValue(TEXT("Fill"), EffectiveFill);
	BaseRimInstance->SetScalarParameterValue(TEXT("ExposureCompensation"), BaseRimExposureCompensation);

	if (SubtleBaseRimInstance)
	{
		// 천장이 덮인 어두운 실내·암전(DarkAlpha > 0.55)에서만 예외 망토에 무광 미세 리프트를 켠다(야외·호수에서는 완전 OFF).
		const float CloakAlpha = FMath::Clamp((DarkAlpha - 0.55f) / 0.45f, 0.f, 1.f);
		EffectiveExcludedRimIntensity = DarkExcludedRimIntensity * CloakAlpha;
		SubtleBaseRimInstance->SetVectorParameterValue(TEXT("Color"), EffectiveColor);
		SubtleBaseRimInstance->SetScalarParameterValue(TEXT("Intensity"), EffectiveExcludedRimIntensity);
		SubtleBaseRimInstance->SetScalarParameterValue(BaseRimPowerParameter, DarkExcludedRimPower);
		SubtleBaseRimInstance->SetScalarParameterValue(TEXT("Fill"), 1.f);
		SubtleBaseRimInstance->SetScalarParameterValue(TEXT("ExposureCompensation"), BaseRimExposureCompensation);
	}
	else
	{
		EffectiveExcludedRimIntensity = 0.f;
	}
}

void UknightStatusFeedbackComponent::BeginPlay()
{
	Super::BeginPlay();

	AbilitySystem = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	CreateBaseRim();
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
	CachedDirectionalLights.Reset();
	CachedSkyLights.Reset();
	bWorldLightsCached = false;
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
		const bool bOwnedOrEmpty = !Current || Current == OverlayInstance || Current == BaseRimInstance || Current == SubtleBaseRimInstance;
		// 흑관 망토 등 예외 메시: 밝은 공간에서는 비우고, 어두운 공간에서는 최외곽 얇은 보조 림만 적용한다.
		if (Wanted == BaseRimInstance && IsBaseRimExcluded(Mesh))
		{
			UMaterialInstanceDynamic* const ExcludedWanted = SubtleBaseRimInstance && EffectiveExcludedRimIntensity > KINDA_SMALL_NUMBER
				? SubtleBaseRimInstance.Get() : nullptr;
			if (ExcludedWanted)
			{
				if (Current != ExcludedWanted && bOwnedOrEmpty)
				{
					Mesh->SetOverlayMaterial(ExcludedWanted);
					OverlayMeshes.AddUnique(Mesh);
				}
			}
			else if (Current == BaseRimInstance || Current == SubtleBaseRimInstance)
			{
				Mesh->SetOverlayMaterial(nullptr);
			}
			continue;
		}
		if (Current != Wanted && bOwnedOrEmpty)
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
		if (Current && (Current == OverlayInstance || Current == BaseRimInstance || Current == SubtleBaseRimInstance))
		{
			Mesh->SetOverlayMaterial(nullptr);
		}
	}
	OverlayMeshes.Reset();
}

void UknightStatusFeedbackComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// 장착이 바뀌어 새 메시가 생기거나, 주변 조명·차폐가 바뀐 경우 주기적으로 림과 겹치기를 갱신한다.
	OverlayRefreshAge += DeltaTime;
	const bool bRefreshDue = OverlayRefreshAge >= OverlayRefreshInterval;
	if (bRefreshDue)
	{
		OverlayRefreshAge = 0.f;
		if (BaseRimInstance && bAdaptiveDarkRim)
		{
			TargetAmbientDarkness = EvaluateAmbientDarkness();
		}
	}

	if (BaseRimInstance && bAdaptiveDarkRim)
	{
		CurrentAmbientDarkness = FMath::FInterpTo(CurrentAmbientDarkness, TargetAmbientDarkness, DeltaTime, DarkRimInterpSpeed);
		UpdateBaseRimParameters();
	}

	if (bRefreshDue && !bSuperArmor)
	{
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
