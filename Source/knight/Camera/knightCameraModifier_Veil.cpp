#include "Camera/knightCameraModifier_Veil.h"

#include "Materials/MaterialInstanceDynamic.h"

UknightCameraModifier_Veil::UknightCameraModifier_Veil()
{
	Material = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Knight/Camera/PostProcess/M_PP_Veil.M_PP_Veil")));
}

void UknightCameraModifier_Veil::Hold(const FLinearColor& InTint, float InStrength)
{
	if (InStrength <= 0.f)
	{
		return;
	}
	Tint = InTint;
	Strength = FMath::Clamp(InStrength, 0.f, 1.f);
	HoldAge = 0.f;
	PulseAge = 0.f;
}

bool UknightCameraModifier_Veil::ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV)
{
	HoldAge += DeltaTime;
	PulseAge += DeltaTime;
	const bool bHeld = HoldAge <= HoldTime;
	Level = FMath::FInterpConstantTo(Level, bHeld ? 1.f : 0.f, DeltaTime, 1.f / (bHeld ? FadeInTime : FadeOutTime));
	if (Level > 0.f)
	{
		PatternTime += DeltaTime;
		if (UMaterialInstanceDynamic* const Instance = GetMaterialInstance())
		{
			const float Pulse = FMath::Square(FMath::Max(0.f, 1.f - PulseAge / PulseTime));
			Instance->SetVectorParameterValue(TEXT("Veil"), FLinearColor(Level * Strength, Pulse, PatternTime, 0.f));
			Instance->SetVectorParameterValue(TEXT("Tint"), Tint);
		}
	}
	return Super::ModifyCamera(DeltaTime, InOutPOV);
}

void UknightCameraModifier_Veil::ModifyPostProcess(float DeltaTime, float& PostProcessBlendWeight, FPostProcessSettings& PostProcessSettings)
{
	if (MaterialInstance && Level > 0.f)
	{
		PostProcessSettings.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, MaterialInstance));
		PostProcessBlendWeight = 1.f;
	}
}

UMaterialInstanceDynamic* UknightCameraModifier_Veil::GetMaterialInstance()
{
	if (!MaterialInstance)
	{
		if (UMaterialInterface* const Base = Material.LoadSynchronous())
		{
			MaterialInstance = UMaterialInstanceDynamic::Create(Base, this);
		}
	}
	return MaterialInstance;
}

void UknightCameraModifier_Veil::GatherPreloadAssets(TArray<FSoftObjectPath>& OutPaths) const
{
	if (!Material.IsNull())
	{
		OutPaths.AddUnique(Material.ToSoftObjectPath());
	}
}
