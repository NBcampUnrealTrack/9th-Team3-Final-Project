#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "knightAnimNotifyState_FireLight.generated.h"

class UCurveFloat;
class UPointLightComponent;

/**
 * 구간 동안 불빛(포인트 라이트)을 소켓에 붙여 주변 바닥과 캐릭터를 비춘다. 브레스처럼 불을 뿜는 동작용 연출이다.
 *
 * 라이트는 소켓 기준 LocationOffset/RotationOffset(Timed Niagara Effect와 같은 값)에서 그 방향 앞으로 Distance(월드 cm)만큼
 * 떨어진 곳에 둔다. 처음 FadeIn초 동안 커브에 따라 켜지고 마지막 FadeOut초 동안 꺼지며, 그 사이 Flicker 비율만큼 흔들린다.
 * 비용 때문에 그림자는 기본으로 끈다.
 */
UCLASS(meta=(DisplayName="Knight Fire Light"))
class KNIGHT_API UknightAnimNotifyState_FireLight : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	UknightAnimNotifyState_FireLight();

	virtual void PostLoad() override;
	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

protected:
	UPROPERTY(EditAnywhere, Category="Fire Light")
	FName SocketName;

	UPROPERTY(EditAnywhere, Category="Fire Light")
	FVector LocationOffset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, Category="Fire Light")
	FRotator RotationOffset = FRotator::ZeroRotator;

	/** 소켓 방향(RotationOffset 적용 후 +X)으로 라이트를 내보내는 거리. 메시 스케일과 관계없이 월드 cm다. */
	UPROPERTY(EditAnywhere, Category="Fire Light", meta=(Units="cm"))
	float Distance = 0.f;

	UPROPERTY(EditAnywhere, Category="Fire Light")
	FLinearColor Color = FLinearColor(1.f, 0.42f, 0.12f);

	/** bUseEnragedColor면 몬스터가 분노(State.Monster.Enraged) 중일 때 Color 대신 쓴다(흑관 보라 불). */
	UPROPERTY(EditAnywhere, Category="Fire Light")
	bool bUseEnragedColor = false;

	UPROPERTY(EditAnywhere, Category="Fire Light", meta=(EditCondition="bUseEnragedColor"))
	FLinearColor EnragedColor = FLinearColor(0.4f, 0.12f, 1.f);

	UPROPERTY(EditAnywhere, Category="Fire Light", meta=(ClampMin=0, Units="cd"))
	float Intensity = 12000.f;

	UPROPERTY(EditAnywhere, Category="Fire Light", meta=(ClampMin=0, Units="cm"))
	float AttenuationRadius = 1500.f;

	/** 깜빡임 세기(0이면 일정, 0.18이면 82~100%). */
	UPROPERTY(EditAnywhere, Category="Fire Light", meta=(ClampMin=0, ClampMax=1))
	float Flicker = 0.18f;

	UPROPERTY(EditAnywhere, Category="Fire Light", meta=(ClampMin=0))
	float FlickerSpeed = 12.f;

	UPROPERTY(EditAnywhere, Category="Fire Light", meta=(ClampMin=0, Units="s"))
	float FadeIn = 0.45f;

	UPROPERTY(EditAnywhere, Category="Fire Light", meta=(ClampMin=0, Units="s"))
	float FadeOut = 0.4f;

	/** 지정하면 FadeIn/FadeOut 대신 전체 노티파이 진행 비율(0~1)에 따른 커브 배율로 밝기를 제어한다. */
	UPROPERTY(EditAnywhere, Category="Fire Light")
	TObjectPtr<UCurveFloat> IntensityCurve;

	/** IntensityCurve가 없을 때 FadeIn 가속 곡선 지수. 클수록 처음에는 약하게 켜지다가 천천히 밝아진다. */
	UPROPERTY(EditAnywhere, Category="Fire Light", meta=(ClampMin=0.5, ClampMax=5.0))
	float FadeCurveExponent = 2.2f;

	UPROPERTY(EditAnywhere, Category="Fire Light")
	bool bCastShadows = false;

	/** 이펙트 품질(sg.EffectsQuality 0..3)이 이 값보다 낮으면 라이트를 생성하지 않는다. */
	UPROPERTY(EditAnywhere, Category="Scalability", meta=(ClampMin="0", ClampMax="3"))
	int32 MinEffectsQuality = 0;

	/** 낮음(Q0)에서 세기·반경 배율. 1이면 원본과 같다. */
	UPROPERTY(EditAnywhere, Category="Scalability", meta=(ClampMin="0.0", ClampMax="1.0"))
	float LowIntensityScale = 1.f;

	UPROPERTY(EditAnywhere, Category="Scalability", meta=(ClampMin="0.0", ClampMax="1.0"))
	float LowRadiusScale = 1.f;

	/** 중간(Q1)에서 세기·반경 배율. 1이면 원본과 같다. */
	UPROPERTY(EditAnywhere, Category="Scalability", meta=(ClampMin="0.0", ClampMax="1.0"))
	float MediumIntensityScale = 1.f;

	UPROPERTY(EditAnywhere, Category="Scalability", meta=(ClampMin="0.0", ClampMax="1.0"))
	float MediumRadiusScale = 1.f;

	/** 높음(Q2)에서 세기·반경 배율. 1이면 원본과 같다. */
	UPROPERTY(EditAnywhere, Category="Scalability", meta=(ClampMin="0.0", ClampMax="1.0"))
	float HighIntensityScale = 1.f;

	UPROPERTY(EditAnywhere, Category="Scalability", meta=(ClampMin="0.0", ClampMax="1.0"))
	float HighRadiusScale = 1.f;

private:
	struct FActiveLight
	{
		TWeakObjectPtr<UPointLightComponent> Light;
		float Elapsed = 0.f;
		float Duration = 0.f;
		float IntensityScale = 1.f;
	};

	/** 노티파이 객체는 같은 몽타주를 재생하는 모든 메시가 함께 쓰므로 메시마다 라이트를 따로 둔다. */
	TMap<TWeakObjectPtr<USkeletalMeshComponent>, FActiveLight> ActiveLights;

	void UpdateLight(const FActiveLight& Active) const;
	void RemoveLight(USkeletalMeshComponent* MeshComp);
};
