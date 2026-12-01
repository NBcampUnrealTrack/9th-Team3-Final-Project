#include "Camera/knightCameraModifier_KnightSilhouette.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/MeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "knight.h"

namespace
{
	// 가려진 나이트 실루엣 켜고 끄기(PIE·패키지에서 비교용).
	TAutoConsoleVariable<int32> CVarKnightSilhouette(TEXT("knight.Camera.KnightSilhouette"), 1,
		TEXT("1 = 나이트가 보스 몸·바위에 가려지면 가려진 부분에 윤곽선을 그림, 0 = 끔."),
		ECVF_Cheat);
}

UknightCameraModifier_KnightSilhouette::UknightCameraModifier_KnightSilhouette()
{
	// 어둠 모디파이어(기본 우선순위)보다 뒤에 돌아야 이번 프레임 어둠 후처리가 켜졌는지 볼 수 있다.
	Priority = 200;
	Material = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Knight/Camera/PostProcess/M_PP_KnightOccluded.M_PP_KnightOccluded")));
	SuppressingMaterials.Add(TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Knight/Camera/PostProcess/M_PP_Darkness.M_PP_Darkness"))));
}

void UknightCameraModifier_KnightSilhouette::GatherPreloadAssets(TArray<FSoftObjectPath>& OutPaths) const
{
	if (!Material.IsNull())
	{
		OutPaths.AddUnique(Material.ToSoftObjectPath());
	}
}

bool UknightCameraModifier_KnightSilhouette::IsSuppressedByOtherPostProcess() const
{
	if (SuppressingMaterials.IsEmpty() || !CameraOwner)
	{
		return false;
	}
	const TArray<FPostProcessSettings>* Settings = nullptr;
	const TArray<float>* Weights = nullptr;
	CameraOwner->GetCachedPostProcessBlends(Settings, Weights);
	if (!Settings || !Weights)
	{
		return false;
	}
	for (int32 Index = 0; Index < Settings->Num() && Index < Weights->Num(); ++Index)
	{
		if ((*Weights)[Index] <= 0.f)
		{
			continue;
		}
		for (const FWeightedBlendable& Blendable : (*Settings)[Index].WeightedBlendables.Array)
		{
			UMaterialInterface* const Blended = Cast<UMaterialInterface>(Blendable.Object.Get());
			const UMaterial* const Base = Blended && Blendable.Weight > 0.f ? Blended->GetBaseMaterial() : nullptr;
			if (!Base)
			{
				continue;
			}
			const FSoftObjectPath BasePath(Base);
			for (const TSoftObjectPtr<UMaterialInterface>& Suppressing : SuppressingMaterials)
			{
				if (Suppressing.ToSoftObjectPath() == BasePath)
				{
					return true;
				}
			}
		}
	}
	return false;
}

void UknightCameraModifier_KnightSilhouette::EnableCustomDepth(APawn& Pawn)
{
	TArray<AActor*> Actors;
	Actors.Add(&Pawn);
	Pawn.GetAttachedActors(Actors, false, true);
	for (AActor* const Actor : Actors)
	{
		if (!Actor)
		{
			continue;
		}
		Actor->ForEachComponent<UMeshComponent>(false, [this](UMeshComponent* Mesh)
		{
			// 다른 시스템이 이미 켠 메시는 건드리지 않는다(끌 때도 되돌리지 않는다).
			if (Mesh && !Mesh->bRenderCustomDepth && Mesh->IsVisible())
			{
				Mesh->SetRenderCustomDepth(true);
				EnabledComponents.AddUnique(Mesh);
			}
		});
	}
	CustomDepthPawn = &Pawn;
}

void UknightCameraModifier_KnightSilhouette::RestoreCustomDepth()
{
	for (const TWeakObjectPtr<UPrimitiveComponent>& Component : EnabledComponents)
	{
		if (UPrimitiveComponent* const Primitive = Component.Get())
		{
			Primitive->SetRenderCustomDepth(false);
		}
	}
	EnabledComponents.Reset();
	CustomDepthPawn.Reset();
	NextMeshRefreshTime = 0.0;
}

bool UknightCameraModifier_KnightSilhouette::ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV)
{
	APlayerController* const PC = CameraOwner ? CameraOwner->GetOwningPlayerController() : nullptr;
	APawn* const Pawn = PC ? PC->GetPawn() : nullptr;
	const UWorld* const World = CameraOwner ? CameraOwner->GetWorld() : nullptr;

	const TCHAR* OffReason = nullptr;
	if (CVarKnightSilhouette.GetValueOnGameThread() == 0)
	{
		OffReason = TEXT("knight.Camera.KnightSilhouette 0");
	}
	else if (!Pawn || !World)
	{
		OffReason = TEXT("no knight");
	}
	else if (CameraOwner->GetViewTarget() != Pawn)
	{
		OffReason = TEXT("view target is not the knight");
	}
	else if (IsSuppressedByOtherPostProcess())
	{
		OffReason = TEXT("another screen effect uses custom depth");
	}
	const bool bActive = OffReason == nullptr;
	if (bActive != bWasActive || (!bActive && LastOffReason != OffReason))
	{
		UE_LOG(LogknightCamera, Log, TEXT("knight silhouette: %s (%s)"), bActive ? TEXT("on") : TEXT("off"),
			bActive ? *GetNameSafe(Pawn) : OffReason);
		bWasActive = bActive;
		LastOffReason = bActive ? FString() : FString(OffReason);
	}

	if (bActive)
	{
		// 폰이 바뀌면 이전 폰에서 켠 것을 되돌리고 새 폰에서 다시 켠다.
		if (CustomDepthPawn.Get() != Pawn)
		{
			RestoreCustomDepth();
		}
		const double Now = World->GetRealTimeSeconds();
		if (Now >= NextMeshRefreshTime)
		{
			EnableCustomDepth(*Pawn);
			NextMeshRefreshTime = Now + MeshRefreshInterval;
		}
		Alpha = FMath::FInterpConstantTo(Alpha, 1.f, DeltaTime, 1.f / FadeInTime);

		if (!MaterialInstance)
		{
			if (UMaterialInterface* const Base = Material.LoadSynchronous())
			{
				MaterialInstance = UMaterialInstanceDynamic::Create(Base, this);
			}
		}
		if (MaterialInstance)
		{
			// 머티리얼의 커스텀 뎁스·씬 뎁스는 시선 방향 깊이라서 나이트 깊이도 같은 방식으로 넘긴다.
			const float KnightDepth = FVector::DotProduct(Pawn->GetActorLocation() - InOutPOV.Location, InOutPOV.Rotation.Vector());
			MaterialInstance->SetScalarParameterValue(TEXT("Alpha"), Alpha);
			MaterialInstance->SetScalarParameterValue(TEXT("KnightDepth"), KnightDepth);
			MaterialInstance->SetScalarParameterValue(TEXT("DepthWindow"), DepthWindow);
			MaterialInstance->SetScalarParameterValue(TEXT("DepthBias"), DepthBias);
			MaterialInstance->SetScalarParameterValue(TEXT("FillOpacity"), FillOpacity);
			MaterialInstance->SetScalarParameterValue(TEXT("EdgeOpacity"), EdgeOpacity);
			MaterialInstance->SetScalarParameterValue(TEXT("EdgeThickness"), EdgeThickness);
			MaterialInstance->SetVectorParameterValue(TEXT("Tint"), Tint);
		}
	}
	else
	{
		// 꺼지는 조건은 모두 화면이 바뀌는 순간(컷신·어둠)이라 바로 끈다.
		Alpha = 0.f;
		if (!EnabledComponents.IsEmpty() || CustomDepthPawn.IsValid())
		{
			RestoreCustomDepth();
		}
	}
	return Super::ModifyCamera(DeltaTime, InOutPOV);
}

void UknightCameraModifier_KnightSilhouette::ModifyPostProcess(float DeltaTime, float& PostProcessBlendWeight, FPostProcessSettings& PostProcessSettings)
{
	if (MaterialInstance && Alpha > 0.f)
	{
		PostProcessSettings.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, MaterialInstance));
		PostProcessBlendWeight = 1.f;
	}
}
