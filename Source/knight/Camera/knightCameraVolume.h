#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "knightCameraVolume.generated.h"

class UBoxComponent;

/** 카메라 볼륨 안에서 기본 카메라 위에 덮는 값. 1·0이면 기본 카메라 그대로다. */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightCameraVolumeSettings
{
	GENERATED_BODY()

	/** 피벗~카메라 거리 배율(0.7 = 30% 가까이). 좁은 통로에서 카메라가 뒤쪽 벽·천장에 붙지 않게 당긴다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera Volume", meta=(ClampMin=0.3, ClampMax=1.5))
	float ArmLengthScale = 1.f;

	/** 피벗~카메라 거리 상한(0 = 없음). 락온·몬스터 근접 보정이 거리를 늘려도 이 이상 멀어지지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera Volume", meta=(ClampMin=0, Units="cm"))
	float MaxArmLength = 0.f;

	/** 피벗과 카메라를 함께 올리거나(양수) 내린다(음수). 낮은 천장 아래에서 카메라가 천장에 닿지 않게 내린다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera Volume", meta=(Units="cm"))
	float HeightOffset = 0.f;

	/** 더할 시야각(도). 카메라를 당겨서 좁아진 화면을 조금 넓힌다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera Volume", meta=(ClampMin=-20, ClampMax=30, Units="deg"))
	float ExtraFOV = 0.f;

	/**
	 * 벽 판정 반경(cm, 0 = 기본값). 크게 두면 카메라가 벽·천장에서 그만큼 떨어져 멈춰 화면이 바위 표면으로 덮이지 않는다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera Volume", meta=(ClampMin=0, ClampMax=150, Units="cm"))
	float ProbeRadius = 0.f;

	/**
	 * 나이트 몸(가슴·무릎)이 둘 다 지형에 가려 안 보이면 보일 때까지 카메라를 피벗 쪽으로 당긴다.
	 * 피벗~카메라 선은 비어 있는데 몸 앞 바위 턱·처마가 나이트를 가리던 통로용.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera Volume")
	bool bKeepKnightVisible = false;
};

/**
 * 카메라 볼륨: 나이트가 이 상자 안에 있는 동안 카메라 거리·높이·시야각·벽 판정 반경을 바꾼다.
 * 흑관 진입 통로처럼 좁고 천장이 낮은 곳에서 카메라가 암벽에 붙어 화면 대부분이 바위로 채워지던 문제(튜터 피드백 2차 4-2).
 * 흐름: 카메라 컴포넌트가 매 프레임 나이트 위치를 품은 볼륨 중 Priority가 가장 높은 것을 고르고, 들어갈 때 BlendInTime,
 *       나올 때 BlendOutTime에 걸쳐 Settings로 옮겨 간다. 벽 판정 반경과 '나이트가 보이게 당기기'는 벽 판정 핸들러가 받는다.
 * 조절: 레벨에 놓은 볼륨의 상자 크기(Box)와 Settings. 여러 개가 겹치면 Priority가 높은 것을 쓴다.
 * 확인: 콘솔 knight.Camera.Volume 0/1(끄고 켜서 비교), knight.Camera.DebugVolume 1(지금 볼륨과 섞인 정도 표시),
 *       출력 로그 LogknightCamera의 "camera volume" 줄(들어감·나옴).
 */
UCLASS(Blueprintable, HideCategories=(Input, Collision, Physics, Replication, Networking, HLOD, Navigation))
class KNIGHT_API AknightCameraVolume : public AActor
{
	GENERATED_BODY()

public:
	AknightCameraVolume();

	/** 월드 좌표 Point가 상자 안인지. */
	bool ContainsPoint(const FVector& Point) const;

	const FknightCameraVolumeSettings& GetSettings() const { return Settings; }
	int32 GetPriority() const { return Priority; }
	float GetBlendInTime() const { return BlendInTime; }
	float GetBlendOutTime() const { return BlendOutTime; }

protected:
	/** 볼륨 범위. 충돌은 쓰지 않고 모양만 쓴다(크기는 Box Extent와 액터 회전·배율로 맞춘다). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera Volume")
	TObjectPtr<UBoxComponent> Box;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera Volume")
	FknightCameraVolumeSettings Settings;

	/** 겹친 볼륨 중 큰 값을 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera Volume")
	int32 Priority = 0;

	/** 들어갈 때·나올 때 Settings로 옮겨 가는 대략적인 시간(임계 감쇠 스프링). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera Volume", meta=(ClampMin=0.05, Units="s"))
	float BlendInTime = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera Volume", meta=(ClampMin=0.05, Units="s"))
	float BlendOutTime = 0.9f;
};
