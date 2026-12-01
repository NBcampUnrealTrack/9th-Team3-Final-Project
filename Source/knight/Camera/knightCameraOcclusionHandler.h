#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "UObject/Object.h"
#include "knightCameraOcclusionHandler.generated.h"

class UknightCameraFadeHandler;

/**
 * Keeps the camera out of walls: sweeps from the pivot to the desired camera location and pulls the
 * camera in to the first blocking hit, easing back out once clear.
 *
 * Lock-on targets (ITargetableInterface actors, i.e. monsters) are ignored. Pulling the camera in front
 * of a giant monster's leg every time it walks past would be worse than seeing through it;
 * UknightCameraFadeHandler fades or hides the monster instead.
 * 바위·지형도 FadeHandler가 반투명하게 할 수 있는 것(IsPassThroughOccluder)이면 당기지 않고 뚫고 지나간다.
 */
UCLASS(EditInlineNew, DefaultToInstanced)
class KNIGHT_API UknightCameraOcclusionHandler : public UObject
{
	GENERATED_BODY()

public:
	/** Returns the camera location after occlusion. FadeHandler가 있으면 그것이 반투명하게 할 메시는 카메라를 막지 않는다. */
	FVector ResolveCameraLocation(const AActor* ViewOwner, const FVector& Pivot, const FVector& DesiredLocation, float DeltaTime,
		const UknightCameraFadeHandler* FadeHandler = nullptr);

	/** 벽에 막혀 카메라가 당겨진 만큼 넓힐 시야각(도). 카메라 컴포넌트가 모드의 시야각에 더한다. */
	float GetCloseUpExtraFOV() const { return CloseUpExtraFOV * SmoothedCloseUp; }

	/** 현재 적용 중인 피벗~카메라 거리 비율(0..1). */
	float GetCurrentFraction() const { return CurrentFraction; }

	/** 현재 부드럽게 보간된 벽 근접 비율(0..1). */
	float GetSmoothedCloseUp() const { return SmoothedCloseUp; }

	/** 기본 벽 판정 반경(볼륨이 덮어쓰기 전 값). */
	float GetDefaultProbeRadius() const { return ProbeRadius; }

	/**
	 * 카메라 볼륨(AknightCameraVolume)이 이번 프레임에 덮어쓰는 값. ResolveCameraLocation 전에 매 프레임 부른다.
	 * InProbeRadius: 벽 판정 반경(0 이하 = 기본값). bInKeepOwnerVisible: 나이트 몸이 지형에 다 가려지면 보일 때까지 당긴다.
	 */
	void SetVolumeOverrides(float InProbeRadius, bool bInKeepOwnerVisible)
	{
		ProbeRadiusOverride = InProbeRadius;
		bKeepOwnerVisible = bInKeepOwnerVisible;
	}

protected:
	UPROPERTY(EditAnywhere, Category="Occlusion", meta=(ClampMin=1, Units="cm"))
	float ProbeRadius = 20.f;

	UPROPERTY(EditAnywhere, Category="Occlusion")
	TEnumAsByte<ECollisionChannel> ProbeChannel = ECC_Camera;

	/** Speed of easing back out after the obstruction clears. Pulling in is always instant. */
	UPROPERTY(EditAnywhere, Category="Occlusion", meta=(ClampMin=0))
	float RecoverySpeed = 6.f;

	/** 벽·기둥에 당겨진 직후 바로 되튀지 않도록 유지하는 안정화 시간(초). 요철 벽 옆 이동 시 덜컥거림을 방지한다. */
	UPROPERTY(EditAnywhere, Category="Occlusion", meta=(ClampMin=0, Units="s"))
	float RecoveryHoldTime = 0.14f;

	UPROPERTY(EditAnywhere, Category="Occlusion")
	bool bIgnoreTargetableActors = true;

	/**
	 * 반투명해지는 바위라도 카메라 자리가 바위 안이거나 표면에서 (ProbeRadius x 이 값) 안이면 바위 앞으로 당긴다.
	 * 카메라가 바위 안에 들어가면 바위가 통째로 안 보이고, 표면에 바짝 붙으면 화면이 바위 속으로 잘려 보인다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Occlusion", meta=(ClampMin=1))
	float PassThroughSurfaceMarginScale = 2.f;

	/**
	 * 게임에서 보이지 않는 충돌(맵 경계 볼륨·투명벽)은 무시한다. 맵 끝에서 보이지도 않는 벽에 카메라가
	 * 걸려 캐릭터 바로 뒤로 당겨지던 문제. 지형·건물처럼 보이는 것은 그대로 막는다.
	 */
	UPROPERTY(EditAnywhere, Category="Occlusion")
	bool bIgnoreInvisibleBlockers = true;

	/**
	 * 보이지 않아도 이 태그(액터·컴포넌트)가 있으면 카메라를 당긴다. 바위 벽을 따라 둘러친 맵 경계 투명벽처럼,
	 * 그 뒤가 바위 속이라 카메라가 지나가면 안 되는 것에 단다. 비우면 보이지 않는 막이는 모두 무시한다.
	 */
	UPROPERTY(EditAnywhere, Category="Occlusion", meta=(EditCondition="bIgnoreInvisibleBlockers"))
	FName InvisibleBlockTag = TEXT("CameraBlock");

	/**
	 * 벽에 막혀 카메라가 당겨지면, 당겨진 비율만큼(다 당겨지면 이 값 전부) 시야각을 넓힌다.
	 * 벽 앞에서 캐릭터가 화면을 꽉 채우던 것을 줄인다. 0이면 끈다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Occlusion|Close Up", meta=(ClampMin=0, ClampMax=40, Units="deg"))
	float CloseUpExtraFOV = 12.f;

	/** 같은 비율로 카메라를 이만큼까지 올린다(위가 막히면 덜). 캐릭터가 화면 아래쪽으로 내려가 앞이 보인다. 0이면 끈다. 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Occlusion|Close Up", meta=(ClampMin=0, Units="cm"))
	float CloseUpRaise = 40.f;

	/** 위 시야각·높이 보정이 당긴 정도를 따라가는 속도. 작을수록 벽 근처에서 덜 흔들리지만 늦게 따라간다. 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Occlusion|Close Up", meta=(ClampMin=0.1))
	float CloseUpBlendSpeed = 4.f;

	/**
	 * (2026-10-20) 카메라가 물(워터 바디) 속으로 들어가지 않게 수면 + MinHeightAboveWater 아래로는 내리지 않는다.
	 * 수면은 충돌이 아니라 워터 바디 질의(UknightWaterRippleSubsystem::FindWaterSurface)로 찾는다.
	 * 예: L_Raid02 물가에서 올려다보거나 깊은 물에 들어갈 때.
	 */
	UPROPERTY(EditAnywhere, Category="Occlusion|Water")
	bool bKeepAboveWater = true;

	UPROPERTY(EditAnywhere, Category="Occlusion|Water", meta=(ClampMin=0, Units="cm", EditCondition="bKeepAboveWater"))
	float MinHeightAboveWater = 25.f;

	/**
	 * (2026-10-20) 벽 판정 스윕에서 워터 바디는 무시한다(이 맵에서 물 충돌이 WorldStatic이라 카메라가 수면에 걸려
	 * 캐릭터 쪽으로 확 당겨질 수 있다). 물은 위의 수면 높이 제한으로 대신한다.
	 */
	UPROPERTY(EditAnywhere, Category="Occlusion|Water")
	bool bIgnoreWaterInSweep = true;

	/**
	 * 나이트가 보이게 당길 때(볼륨의 bKeepKnightVisible) 피벗~카메라 거리를 이 비율 아래로는 줄이지 않는다.
	 * 너무 당기면 나이트 등만 화면을 채운다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Occlusion|Keep Visible", meta=(ClampMin=0.05, ClampMax=1))
	float KeepVisibleMinFraction = 0.35f;

private:
	/** 이번 프레임 벽 판정 반경(볼륨 덮어쓰기 반영). */
	float GetEffectiveProbeRadius() const { return ProbeRadiusOverride > 0.f ? ProbeRadiusOverride : ProbeRadius; }

	float ProbeRadiusOverride = 0.f;
	bool bKeepOwnerVisible = false;

	/** 0..1 fraction of the pivot-to-camera distance currently allowed. */
	float CurrentFraction = 1.f;
	/** 당겨진 직후 바깥 복귀를 잠시 보류해 요철 벽·기둥 근처에서의 펌핑을 막는 잔여 시간(초). */
	float RecoveryHoldRemaining = 0.f;

	/** 부드럽게 따라가는 당긴 정도(0..1, 시야각 보정용)와 지금 올린 높이(cm). */
	float SmoothedCloseUp = 0.f;
	float SmoothedRaise = 0.f;
};
