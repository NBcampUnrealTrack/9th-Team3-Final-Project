#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraModifier.h"
#include "knightCameraModifier_OcclusionMask.generated.h"

class UMaterialParameterCollection;

/**
 * 보스 가림 부분 투명(카메라 가림 마스크)
 *
 * 거대 보스 몸 중 카메라와 나이트 사이를 가리는 부분과 카메라에 바짝 붙은 부분(잔향 꼬리 등)만 점무늬로 비운다.
 * 예전에는 보스가 나이트를 가리면 보스 전체를 흐려서 공격 동작까지 같이 안 보였다(튜터 피드백 2차 4-1).
 * 흐름:
 *   1. 매 프레임 머티리얼 파라미터 컬렉션(MPC_KnightCameraOcclusion)에 나이트 몸 가운데(KnightTarget)와 켜짐 정도(OcclusionWeight)를 쓴다.
 *   2. 보스 마스터 머티리얼(잔열·잔향·흑관·흑관 분노 블렌드)의 MF_KnightCameraOcclusionMask가 화소마다 카메라~나이트 원뿔 안인지,
 *      카메라에서 가까운지 보고 기존 카메라 페이드 디더 문턱을 낮춘다. 그림자는 그대로 둔다.
 *   2-1. 전부 가림 규칙(UknightCameraFadeHandler::bFadeOnlyWhenFullyCovered): 카메라~나이트 원뿔은 보스가 나이트 몸 표본을 모두 가렸을
 *      때만 비운다(ConeParameterName 세기를 0 ↔ 에셋 기본값으로 바꾼다). 일부만 가리면 원뿔을 비우지 않고 가려진 나이트 실루엣이 위치를
 *      보여 준다(보스 몸이 덜 뚫려 공격 동작이 더 잘 보인다). 카메라에 바짝 붙은 부분을 비우는 몫(Near)은 늘 그대로 켠다(거대한 날개가
 *      거의 늘 카메라 근처라, 이것까지 묶으면 일부 가림에서도 늘 켜졌다). 실루엣을 쓸 수 없을 때(실루엣 콘솔 0, 잔향 어둠)는 원뿔도 늘 켠다.
 *   3. 카메라가 나이트를 보고 있지 않으면(등장·처치·궁극기 발동 컷신) OcclusionWeight를 바로 0으로 내린다(시네 카메라에서 보스가 뚫리지 않게).
 *      단, 처형·노심 찌르기 히어로 컷의 시네 카메라(UknightFinalUltimateCameraComponent가 붙이는 "KnightHeroShotCamera" 태그)는
 *      나이트가 주인공이므로 켠 채로 둔다(피직스 바디가 없는 흑관 날개 막이 렌즈 앞을 덮는 경우 대비).
 * 조절: 원뿔 반경·앞쪽 여유·근접 거리·비우는 정도는 MPC_KnightCameraOcclusion의 파라미터 기본값(에셋에서 바로 바뀐다).
 *       여기서는 켜고 끄는 시간과 원뿔 끝(나이트 몸) 높이. 값을 바꾸려면 이 클래스를 상속한 블루프린트를 카메라 매니저의 OcclusionMaskClass에 지정한다.
 * 확인: 콘솔 knight.Camera.OcclusionMask 0/1(0이면 예전처럼 보스 전체 흐리기와 가려진 나이트 실루엣을 쓴다),
 *       출력 로그 LogknightCamera의 "occlusion mask" 줄(켜짐·꺼짐과 이유).
 */
UCLASS(Blueprintable)
class KNIGHT_API UknightCameraModifier_OcclusionMask : public UCameraModifier
{
	GENERATED_BODY()

public:
	UknightCameraModifier_OcclusionMask();

	/** knight.Camera.OcclusionMask가 켜져 있는지. 페이드 핸들러(보스 전체 흐리기)와 나이트 실루엣이 읽는다. */
	static bool IsEnabled();

	/** 처음 켤 때 읽는 에셋. 카메라 매니저가 미리 불러 첫 프레임이 끊기지 않게 한다. */
	void GatherPreloadAssets(TArray<FSoftObjectPath>& OutPaths) const;

	virtual bool ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV) override;

protected:
	/** 보스 머티리얼이 읽는 컬렉션(MPC_KnightCameraOcclusion). */
	UPROPERTY(EditDefaultsOnly, Category="Occlusion Mask")
	TSoftObjectPtr<UMaterialParameterCollection> Collection;

	UPROPERTY(EditDefaultsOnly, Category="Occlusion Mask")
	FName TargetParameterName = TEXT("KnightTarget");

	UPROPERTY(EditDefaultsOnly, Category="Occlusion Mask")
	FName WeightParameterName = TEXT("OcclusionWeight");

	/** 나이트 액터 위치(캡슐 가운데)에서 원뿔 끝을 올리는 높이. 가슴 높이를 겨눈다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Occlusion Mask", meta=(Units="cm"))
	float TargetHeightOffset = 20.f;

	/** 컷신이 끝나 나이트를 다시 볼 때 켜지는 시간. 꺼질 때(컷신 시작)는 바로 끈다. */
	UPROPERTY(EditDefaultsOnly, Category="Occlusion Mask", meta=(ClampMin=0.01, Units="s"))
	float FadeInTime = 0.2f;

	/** 원뿔 비우기 세기 파라미터. 전부 가림 규칙에 따라 0 ↔ 컬렉션 에셋의 기본값으로 바꾼다. */
	UPROPERTY(EditDefaultsOnly, Category="Occlusion Mask")
	FName ConeParameterName = TEXT("ConeStrength");

	/** 나이트가 전부 가려져 원뿔을 켤 때 걸리는 시간(전부 가림 규칙, UknightCameraFadeHandler::bFadeOnlyWhenFullyCovered). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Occlusion Mask", meta=(ClampMin=0.01, Units="s"))
	float ConeFadeInTime = 0.2f;

	/** 전부 가림이 풀려 원뿔을 끌 때 걸리는 시간. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Occlusion Mask", meta=(ClampMin=0.01, Units="s"))
	float ConeFadeOutTime = 0.25f;

private:
	UPROPERTY(Transient)
	TObjectPtr<UMaterialParameterCollection> LoadedCollection;

	/** 0 = 꺼짐, 1 = 켜짐. */
	float Weight = 0.f;
	/** 원뿔 비우기 정도(0 = 안 비움, 1 = 에셋 기본 세기). */
	float ConeWeight = 1.f;
	/** 컬렉션 에셋의 원뿔 세기 기본값(처음 읽을 때 기억한다). */
	float BaseConeStrength = -1.f;
	bool bWasActive = false;
	FString LastOffReason;
};
