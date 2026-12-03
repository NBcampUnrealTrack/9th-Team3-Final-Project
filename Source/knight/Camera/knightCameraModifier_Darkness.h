#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraModifier.h"
#include "knightCameraModifier_Darkness.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPrimitiveComponent;

/**
 * 몬스터가 시야를 덮는 어둠(잔향 활강 꼬리 찌르기). 플레이어에서 Radius 안만 보이고 바깥은 거의 검게 된다.
 * 거리는 화면이 아니라 월드 거리라서 카메라를 돌리거나 멀리 빼도 플레이어 둘레의 보이는 범위는 그대로다. 소리와 HUD는 건드리지 않는다.
 *
 * 실루엣을 켜면 그 몬스터 메시를 커스텀 뎁스로 그려 어둠 속에서도 윤곽선만 희미하게 보인다(찌르기 직전 방향을 알려 주는 용도).
 *
 * 여러 몬스터가 동시에 켜면 마지막에 켠 몬스터를 따른다. 어둠을 켠 몬스터가 사라지면 저절로 꺼진다.
 */
UCLASS()
class KNIGHT_API UknightCameraModifier_Darkness : public UCameraModifier
{
	GENERATED_BODY()

public:
	UknightCameraModifier_Darkness();

	/** Source(어둠을 켠 몬스터의 메시)가 어둠을 켠다. 실루엣은 이 메시로 그린다. */
	void StartDarkness(UPrimitiveComponent* Source);

	/** Source가 켠 어둠을 FadeOutTime 동안 끈다. */
	void StopDarkness(const UPrimitiveComponent* Source);

	/** Source의 윤곽선을 어둠 속에 보이거나 숨긴다. */
	void SetSilhouette(const UPrimitiveComponent* Source, bool bVisible);

	/**
	 * 어둠 속 Location에 테두리 없는 검붉은 빛무리를 Strength(0~1)로 띄운다(날아드는 몬스터 경고). 안개 너머의 빛처럼 시선이 Location
	 * 가까이 지날수록 밝고, 모양은 천천히 일렁여 원으로 보이지 않는다. 0이면 끈다.
	 * 세기는 WarningFadeTime에 걸쳐 따라가므로 매 틱 불러도 깜빡이지 않는다.
	 * RearApproachStrength(0~1)는 뒤쪽 접근을 알리는 화면 하단 표시의 별도 세기다.
	 */
	void SetWarning(const UPrimitiveComponent* Source, const FVector& Location, float Strength, float RearApproachStrength, bool bAllowEdge = true);

	/**
	 * 어둠 속을 지나가는 음파(잔향 공명). Origin에서 수평 거리 Radius인 고리 띠만 어둠이 걷히고, 지나간 자리는 EchoTrail에 걸쳐
	 * 다시 어두워진다. Strength(0~1)는 EchoFadeTime에 걸쳐 따라가므로 매 틱 불러도 된다. 0이면 끈다. Tint는 띠 앞선에 더하는 빛.
	 */
	void SetEcho(const UPrimitiveComponent* Source, const FVector& Origin, float EchoRadiusCm, float Strength, const FLinearColor& Tint);

	/** 처음 켤 때 읽는 에셋. 카메라 매니저가 미리 불러 첫 어둠이 끊기지 않게 한다. */
	/**
	 * 어둠을 한순간 걷었다가 FadeTime초에 걸쳐 되돌린다(비명이 맵 전체를 드러내는 순간 등).
	 * Strength 1이면 완전히 걷힌다. 더 센 번쩍임이 약한 것을 덮는다.
	 */
	void Flash(const UPrimitiveComponent* Source, float Strength, float FadeTime);

	void GatherPreloadAssets(TArray<FSoftObjectPath>& OutPaths) const;

	virtual bool ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV) override;
	virtual void ModifyPostProcess(float DeltaTime, float& PostProcessBlendWeight, FPostProcessSettings& PostProcessSettings) override;

protected:
	/** 아래 파라미터를 읽는 후처리 머티리얼(M_PP_Darkness). */
	UPROPERTY(EditDefaultsOnly, Category="Darkness")
	TSoftObjectPtr<UMaterialInterface> Material;

	/** 플레이어에서 이 거리(cm)까지 보인다. */
	UPROPERTY(EditDefaultsOnly, Category="Darkness", meta=(ClampMin=0, Units="cm"))
	float Radius = 600.f;

	/** Radius 안쪽으로 이만큼(cm)에 걸쳐 서서히 어두워진다. */
	UPROPERTY(EditDefaultsOnly, Category="Darkness", meta=(ClampMin=1, Units="cm"))
	float Feather = 250.f;

	/** 바깥의 밝기. 0이면 완전히 검다. */
	UPROPERTY(EditDefaultsOnly, Category="Darkness", meta=(ClampMin=0, ClampMax=1))
	float OutsideBrightness = 0.04f;

	UPROPERTY(EditDefaultsOnly, Category="Darkness", meta=(ClampMin=0.01, Units="s"))
	float FadeInTime = 1.f;

	/** 어둠이 걷히는 시간. 길게 두어 공격이 끝난 뒤에도 천천히 풀린다. */
	UPROPERTY(EditDefaultsOnly, Category="Darkness", meta=(ClampMin=0.01, Units="s"))
	float FadeOutTime = 3.f;

	/** 윤곽선 밝기(0~1). "살짝" 보이는 정도로 둔다. */
	UPROPERTY(EditDefaultsOnly, Category="Darkness|Silhouette", meta=(ClampMin=0, ClampMax=1))
	float SilhouetteStrength = 0.35f;

	UPROPERTY(EditDefaultsOnly, Category="Darkness|Silhouette")
	FLinearColor SilhouetteColor = FLinearColor(0.55f, 0.65f, 0.85f);

	UPROPERTY(EditDefaultsOnly, Category="Darkness|Silhouette", meta=(ClampMin=0.01, Units="s"))
	float SilhouetteFadeTime = 0.1f;

	/** 경고 색(세기 1일 때 더하는 빛). 블룸으로 하얗게 뜨지 않게 어둡게 둔다. */
	UPROPERTY(EditDefaultsOnly, Category="Darkness|Warning")
	FLinearColor WarningColor = FLinearColor(0.25f, 0.02f, 0.01f);

	/** 빛무리 크기. 중심에서 이 거리면 밝기가 약 1/3로 준다(가우스). */
	UPROPERTY(EditDefaultsOnly, Category="Darkness|Warning", meta=(ClampMin=1, Units="cm"))
	float WarningRadius = 250.f;

	UPROPERTY(EditDefaultsOnly, Category="Darkness|Warning", meta=(ClampMin=0.01, Units="s"))
	float WarningFadeTime = 0.1f;

	/**
	 * 날아드는 몬스터가 화면 밖에 있을 때 그쪽 화면 가장자리에 띄우는 붉은 빛의 세기(WarningColor 기준 배율). 0이면 끈다.
	 * 등 뒤에 있을 때는 넓고 옅게, 카메라를 그쪽으로 돌릴수록 가장자리 한 점으로 모이며 진해지고, 화면 안에 들어오면 사라진다.
	 * 화면 밖에서 날아들어 빛무리·윤곽선이 보이지 않는다는 피드백으로 추가. 1은 너무 눈에 띄어 살짝만 보이게 0.4. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Darkness|Warning", meta=(ClampMin=0))
	float EdgeWarningStrength = 0.4f;

	/** 음파 앞선의 밝은 띠 두께(가우스 폭). */
	UPROPERTY(EditDefaultsOnly, Category="Darkness|Echo", meta=(ClampMin=1, Units="cm"))
	float EchoWidth = 220.f;

	/** 앞선이 지나간 뒤 다시 어두워지는 거리. */
	UPROPERTY(EditDefaultsOnly, Category="Darkness|Echo", meta=(ClampMin=1, Units="cm"))
	float EchoTrail = 700.f;

	/** 지나간 자리(꼬리)가 드러나는 정도(0~1). 앞선은 항상 다 드러난다. */
	UPROPERTY(EditDefaultsOnly, Category="Darkness|Echo", meta=(ClampMin=0, ClampMax=1))
	float EchoTrailStrength = 0.55f;

	UPROPERTY(EditDefaultsOnly, Category="Darkness|Echo", meta=(ClampMin=0.01, Units="s"))
	float EchoFadeTime = 0.35f;

private:
	void SetCustomDepth(bool bOn);

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> MaterialInstance;

	TWeakObjectPtr<UPrimitiveComponent> DarknessSource;
	bool bDarkness = false;
	bool bSilhouette = false;
	bool bCustomDepthOn = false;
	/** 0 = 어둠 없음, 1 = 다 어두움. */
	float Alpha = 0.f;
	float SilhouetteAlpha = 0.f;
	FVector WarningLocation = FVector::ZeroVector;
	float WarningTarget = 0.f;
	float WarningAlpha = 0.f;
	bool bAllowEdgeWarning = true;
	float RearApproachTarget = 0.f;
	float RearApproachAlpha = 0.f;
	FVector EchoOrigin = FVector::ZeroVector;
	float EchoRadius = 0.f;
	float EchoTarget = 0.f;
	float EchoAlpha = 0.f;
	float FlashAlpha = 0.f;
	float FlashFadeTime = 1.f;
	FLinearColor EchoTint = FLinearColor::Black;
};
