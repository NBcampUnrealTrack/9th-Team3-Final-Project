#include "Camera/knightCameraModifier_OcclusionMask.h"

#include "Camera/PlayerCameraManager.h"
#include "Camera/knightCinematicCameraUtils.h"
#include "Camera/knightCameraComponent.h"
#include "Camera/knightCameraFadeHandler.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "knight.h"

namespace
{
	// 보스 가림 부분 투명 켜고 끄기(PIE·패키지에서 비교용).
	TAutoConsoleVariable<int32> CVarOcclusionMask(TEXT("knight.Camera.OcclusionMask"), 1,
		TEXT("1 = 보스 몸 중 카메라~나이트 사이와 카메라 근처 부분만 점무늬로 비움, 0 = 끔(보스가 가리면 보스 전체를 흐리고 가려진 나이트 실루엣을 씀)."),
		ECVF_Cheat);
}

UknightCameraModifier_OcclusionMask::UknightCameraModifier_OcclusionMask()
{
	Collection = TSoftObjectPtr<UMaterialParameterCollection>(FSoftObjectPath(TEXT("/Game/Knight/Camera/Occlusion/MPC_KnightCameraOcclusion.MPC_KnightCameraOcclusion")));
}

bool UknightCameraModifier_OcclusionMask::IsEnabled()
{
	return CVarOcclusionMask.GetValueOnGameThread() != 0;
}

void UknightCameraModifier_OcclusionMask::GatherPreloadAssets(TArray<FSoftObjectPath>& OutPaths) const
{
	if (!Collection.IsNull())
	{
		OutPaths.AddUnique(Collection.ToSoftObjectPath());
	}
}

bool UknightCameraModifier_OcclusionMask::ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV)
{
	APlayerController* const PC = CameraOwner ? CameraOwner->GetOwningPlayerController() : nullptr;
	APawn* const Pawn = PC ? PC->GetPawn() : nullptr;
	UWorld* const World = CameraOwner ? CameraOwner->GetWorld() : nullptr;

	const TCHAR* OffReason = nullptr;
	if (!IsEnabled())
	{
		OffReason = TEXT("knight.Camera.OcclusionMask 0");
	}
	else if (!Pawn || !World)
	{
		OffReason = TEXT("no knight");
	}
	else if (CameraOwner->GetViewTarget() != Pawn)
	{
		// 처형·노심 찌르기 히어로 컷의 시네 카메라(UknightFinalUltimateCameraComponent가 표시)는 나이트를 주인공으로 잡으므로 그대로 켠다.
		// 그 밖의 컷신(등장·처치·궁극기 발동)은 보스가 뚫려 보이지 않게 끈다.
		const AActor* const ViewTarget = CameraOwner->GetViewTarget();
		if (!ViewTarget || !ViewTarget->ActorHasTag(knightCinematicCamera::GetHeroShotCameraTag()))
		{
			OffReason = TEXT("view target is not the knight");
		}
	}
	const bool bActive = OffReason == nullptr;
	if (bActive != bWasActive || (!bActive && LastOffReason != OffReason))
	{
		UE_LOG(LogknightCamera, Log, TEXT("occlusion mask: %s (%s)"), bActive ? TEXT("on") : TEXT("off"), bActive ? *GetNameSafe(Pawn) : OffReason);
		bWasActive = bActive;
		LastOffReason = bActive ? FString() : FString(OffReason);
	}

	// 켤 때만 서서히, 끌 때는 바로(컷신으로 화면이 바뀌는 첫 프레임부터 보스가 뚫려 보이면 안 된다).
	Weight = bActive ? FMath::FInterpConstantTo(Weight, 1.f, DeltaTime, 1.f / FadeInTime) : 0.f;

	// 전부 가림 규칙: 카메라~나이트 원뿔은 나이트가 전부 가려졌을 때만 비운다. 일부만 가리면 가려진 나이트 실루엣이 보여 준다.
	// 판정은 카메라 컴포넌트의 페이드 핸들러가 한다(모디파이어보다 먼저 돈다). 히어로 컷 시네 카메라는 판정 없이 켠다.
	bool bConeWanted = true;
	if (bActive && CameraOwner->GetViewTarget() == Pawn)
	{
		const UknightCameraComponent* const CameraComponent = Pawn->FindComponentByClass<UknightCameraComponent>();
		const UknightCameraFadeHandler* const FadeHandler = CameraComponent ? CameraComponent->GetFadeHandler() : nullptr;
		bConeWanted = !FadeHandler || FadeHandler->WantsOcclusionMask();
	}
	ConeWeight = FMath::FInterpConstantTo(ConeWeight, bConeWanted ? 1.f : 0.f, DeltaTime, 1.f / (bConeWanted ? ConeFadeInTime : ConeFadeOutTime));

	if (World && !LoadedCollection && !Collection.IsNull())
	{
		LoadedCollection = Collection.LoadSynchronous();
	}
	if (World && LoadedCollection)
	{
		if (UMaterialParameterCollectionInstance* const Instance = World->GetParameterCollectionInstance(LoadedCollection))
		{
			if (Pawn)
			{
				const FVector Target = Pawn->GetActorLocation() + FVector::UpVector * TargetHeightOffset;
				Instance->SetVectorParameterValue(TargetParameterName, FLinearColor(Target.X, Target.Y, Target.Z, 0.f));
			}
			Instance->SetScalarParameterValue(WeightParameterName, Weight);
			if (!ConeParameterName.IsNone())
			{
				if (BaseConeStrength < 0.f)
				{
					const FCollectionScalarParameter* const Cone = LoadedCollection->GetScalarParameterByName(ConeParameterName);
					BaseConeStrength = Cone ? Cone->DefaultValue : 0.f;
				}
				Instance->SetScalarParameterValue(ConeParameterName, BaseConeStrength * ConeWeight);
			}
		}
	}
	return Super::ModifyCamera(DeltaTime, InOutPOV);
}
