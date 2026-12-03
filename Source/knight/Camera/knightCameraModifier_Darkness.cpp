#include "Camera/knightCameraModifier_Darkness.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/PrimitiveComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"

UknightCameraModifier_Darkness::UknightCameraModifier_Darkness()
{
	Material = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Knight/Camera/PostProcess/M_PP_Darkness.M_PP_Darkness")));
}

void UknightCameraModifier_Darkness::StartDarkness(UPrimitiveComponent* Source)
{
	if (DarknessSource.Get() != Source)
	{
		SetCustomDepth(false);
		bSilhouette = false;
		RearApproachTarget = 0.f;
		RearApproachAlpha = 0.f;
	}
	DarknessSource = Source;
	bDarkness = Source != nullptr;
}

void UknightCameraModifier_Darkness::StopDarkness(const UPrimitiveComponent* Source)
{
	if (DarknessSource.Get() == Source)
	{
		bDarkness = false;
		bSilhouette = false;
		RearApproachTarget = 0.f;
		RearApproachAlpha = 0.f;
	}
}

void UknightCameraModifier_Darkness::SetSilhouette(const UPrimitiveComponent* Source, bool bVisible)
{
	if (DarknessSource.Get() == Source)
	{
		bSilhouette = bVisible && bDarkness;
	}
}

void UknightCameraModifier_Darkness::SetWarning(const UPrimitiveComponent* Source, const FVector& Location, float Strength, float RearApproachStrength, bool bAllowEdge)
{
	if (DarknessSource.Get() == Source)
	{
		WarningLocation = Location;
		bAllowEdgeWarning = bAllowEdge;
		WarningTarget = bDarkness ? FMath::Clamp(Strength, 0.f, 1.f) : 0.f;
		RearApproachTarget = bDarkness ? FMath::Clamp(RearApproachStrength, 0.f, 1.f) : 0.f;
	}
}

void UknightCameraModifier_Darkness::SetEcho(const UPrimitiveComponent* Source, const FVector& Origin, float EchoRadiusCm, float Strength,
	const FLinearColor& Tint)
{
	if (DarknessSource.Get() == Source)
	{
		EchoOrigin = Origin;
		EchoRadius = FMath::Max(EchoRadiusCm, 0.f);
		EchoTarget = bDarkness ? FMath::Clamp(Strength, 0.f, 1.f) : 0.f;
		EchoTint = Tint;
	}
}

void UknightCameraModifier_Darkness::Flash(const UPrimitiveComponent* Source, float Strength, float FadeTime)
{
	if (DarknessSource.Get() == Source && bDarkness && Strength >= FlashAlpha)
	{
		FlashAlpha = FMath::Clamp(Strength, 0.f, 1.f);
		FlashFadeTime = FMath::Max(FadeTime, .01f);
	}
}

void UknightCameraModifier_Darkness::SetCustomDepth(bool bOn)
{
	UPrimitiveComponent* const Source = DarknessSource.Get();
	if (bOn == bCustomDepthOn || !Source)
	{
		bCustomDepthOn = bOn && Source;
		return;
	}
	Source->SetRenderCustomDepth(bOn);
	bCustomDepthOn = bOn;
}

bool UknightCameraModifier_Darkness::ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV)
{
	if (bDarkness && !DarknessSource.IsValid())
	{
		bDarkness = false;
		bSilhouette = false;
	}
	if (!bDarkness)
	{
		WarningTarget = 0.f;
		RearApproachTarget = 0.f;
		EchoTarget = 0.f;
	}
	EchoAlpha = FMath::FInterpConstantTo(EchoAlpha, EchoTarget, DeltaTime, 1.f / EchoFadeTime);
	WarningAlpha = FMath::FInterpConstantTo(WarningAlpha, WarningTarget, DeltaTime, 1.f / WarningFadeTime);
	RearApproachAlpha = FMath::FInterpConstantTo(RearApproachAlpha, RearApproachTarget, DeltaTime, 1.f / WarningFadeTime);
	Alpha =FMath::Clamp(Alpha + DeltaTime / (bDarkness ? FadeInTime : -FadeOutTime), 0.f, 1.f);
	FlashAlpha = FMath::Max(FlashAlpha - DeltaTime / FlashFadeTime, 0.f);
	SilhouetteAlpha = FMath::Clamp(SilhouetteAlpha + DeltaTime / (bSilhouette ? SilhouetteFadeTime : -SilhouetteFadeTime), 0.f, 1.f);
	// 윤곽선이 다 사라진 뒤에 커스텀 뎁스를 끈다. 끄는 순간 윤곽선이 툭 끊기지 않게 한다.
	SetCustomDepth(bSilhouette || SilhouetteAlpha > 0.f);

	if (Alpha > 0.f)
	{
		if (!MaterialInstance)
		{
			if (UMaterialInterface* const Base = Material.LoadSynchronous())
			{
				MaterialInstance = UMaterialInstanceDynamic::Create(Base, this);
			}
		}
		if (MaterialInstance)
		{
			// 머티리얼은 화소 위치를 카메라 기준으로 되살린다. 플레이어 위치도 카메라 기준으로 넘겨 큰 월드 좌표의 정밀도 손실을 피한다.
			const APlayerController* const PC = CameraOwner ? CameraOwner->GetOwningPlayerController() : nullptr;
			const APawn* const Pawn = PC ? PC->GetPawn() : nullptr;
			const FVector Center = (Pawn ? Pawn->GetActorLocation() : InOutPOV.Location) - InOutPOV.Location;
			const FVector Forward = InOutPOV.Rotation.Vector();
			// 경고: 빛무리 중심(카메라 기준)과 세기. 색의 w는 빛무리 크기.
			const FVector WarningCenter = WarningLocation - InOutPOV.Location;
			MaterialInstance->SetVectorParameterValue(TEXT("Warning"), FLinearColor(WarningCenter.X, WarningCenter.Y, WarningCenter.Z, WarningAlpha));
			MaterialInstance->SetVectorParameterValue(TEXT("WarningColor"), FLinearColor(WarningColor.R, WarningColor.G, WarningColor.B, WarningRadius));
			MaterialInstance->SetScalarParameterValue(TEXT("RearApproach"), RearApproachAlpha);
			MaterialInstance->SetVectorParameterValue(TEXT("Center"), FLinearColor(Center.X, Center.Y, Center.Z, Radius));
			MaterialInstance->SetVectorParameterValue(TEXT("CameraForward"), FLinearColor(Forward.X, Forward.Y, Forward.Z, Feather));
			// Look.w = 화면 밖 경고(가장자리 빛) 세기.
			// 번쩍임은 어둠의 세기를 낮춘다. 제곱으로 줄여 처음엔 확 드러나고 끝에서 천천히 다시 덮인다.
			const float Lift = FlashAlpha * FlashAlpha;
			MaterialInstance->SetVectorParameterValue(TEXT("Look"), FLinearColor(Alpha * (1.f - Lift), OutsideBrightness, SilhouetteAlpha * SilhouetteStrength, bAllowEdgeWarning ? EdgeWarningStrength : 0.f));
			MaterialInstance->SetVectorParameterValue(TEXT("SilhouetteColor"), SilhouetteColor);
			// 음파: 고리 중심(카메라 기준)과 반경, 그리고 세기·띠 두께·꼬리 길이·꼬리 밝기.
			const FVector EchoCenter = EchoOrigin - InOutPOV.Location;
			MaterialInstance->SetVectorParameterValue(TEXT("Echo"), FLinearColor(EchoCenter.X, EchoCenter.Y, EchoCenter.Z, EchoRadius));
			MaterialInstance->SetVectorParameterValue(TEXT("EchoLook"), FLinearColor(EchoAlpha, EchoWidth, EchoTrail, EchoTrailStrength));
			MaterialInstance->SetVectorParameterValue(TEXT("EchoColor"), EchoTint);
		}
	}
	return Super::ModifyCamera(DeltaTime, InOutPOV);
}

void UknightCameraModifier_Darkness::ModifyPostProcess(float DeltaTime, float& PostProcessBlendWeight, FPostProcessSettings& PostProcessSettings)
{
	if (MaterialInstance && Alpha > 0.f)
	{
		PostProcessSettings.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, MaterialInstance));
		PostProcessBlendWeight = 1.f;
	}
}

void UknightCameraModifier_Darkness::GatherPreloadAssets(TArray<FSoftObjectPath>& OutPaths) const
{
	if (!Material.IsNull())
	{
		OutPaths.AddUnique(Material.ToSoftObjectPath());
	}
}
