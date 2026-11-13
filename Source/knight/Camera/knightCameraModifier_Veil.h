#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraModifier.h"
#include "knightCameraModifier_Veil.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;

/**
 * 지속 피해 범위 안에 있는 동안 화면 가장자리에 끼는 얼룩(흑관 가루 오라). 가운데는 비워 전투를 가리지 않는다.
 *
 * Hold를 부르는 동안과 그 뒤 HoldTime 동안 유지하고, 부를 때마다 가장자리가 잠깐 조여 온다(피해가 들어가는 박자).
 * 범위를 확인하는 쪽이 일정 간격으로 Hold를 부르면 되고, 따로 끄지 않아도 HoldTime 뒤에 스스로 걷힌다.
 */
UCLASS()
class KNIGHT_API UknightCameraModifier_Veil : public UCameraModifier
{
	GENERATED_BODY()

public:
	UknightCameraModifier_Veil();

	/** Tint 색 얼룩을 Strength(0..1) 세기로 유지한다. 부를 때마다 한 번 조여 온다. */
	void Hold(const FLinearColor& InTint, float InStrength);

	/** 처음 켤 때 읽는 머티리얼. 카메라 매니저가 미리 불러 첫 표시가 끊기지 않게 한다. */
	void GatherPreloadAssets(TArray<FSoftObjectPath>& OutPaths) const;

	virtual bool ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV) override;
	virtual void ModifyPostProcess(float DeltaTime, float& PostProcessBlendWeight, FPostProcessSettings& PostProcessSettings) override;

protected:
	/** Veil(x: 세기, y: 조임, z: 무늬 시간)과 Tint를 읽는 후처리 머티리얼(M_PP_Veil). */
	UPROPERTY(EditDefaultsOnly, Category="Veil")
	TSoftObjectPtr<UMaterialInterface> Material;

	/** 마지막 Hold 뒤 얼룩이 남아 있는 시간. 지속 효과가 범위를 나간 뒤 남는 시간과 맞춘다. */
	UPROPERTY(EditDefaultsOnly, Category="Veil", meta=(ClampMin=0, Units="s"))
	float HoldTime = 1.f;

	UPROPERTY(EditDefaultsOnly, Category="Veil", meta=(ClampMin=0.01, Units="s"))
	float FadeInTime = 0.4f;

	UPROPERTY(EditDefaultsOnly, Category="Veil", meta=(ClampMin=0.01, Units="s"))
	float FadeOutTime = 0.8f;

	/** Hold마다 조여 왔다가 풀리는 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Veil", meta=(ClampMin=0.01, Units="s"))
	float PulseTime = 0.45f;

private:
	UMaterialInstanceDynamic* GetMaterialInstance();

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> MaterialInstance;

	FLinearColor Tint = FLinearColor::Black;
	float Strength = 0.f;
	/** 0 = 걷힘, 1 = 다 끼었음. */
	float Level = 0.f;
	float HoldAge = TNumericLimits<float>::Max();
	float PulseAge = TNumericLimits<float>::Max();
	float PatternTime = 0.f;
};
