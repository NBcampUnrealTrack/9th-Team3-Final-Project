#pragma once

#include "CoreMinimal.h"

class AActor;
class ACineCameraActor;
class AknightMonsterCharacterBase;
class UCineCameraComponent;
class UWorld;

/** 컷신 카메라 공통 시네마틱 필름 설정·스크린 블러·컬러 그레이딩·수면/바닥 영역 제한 유틸리티. */
namespace knightCinematicCamera
{
	/** 보스·맵 분위기에 맞춘 컷신 필름 그레이딩 프리셋. */
	enum class EFilmPreset : uint8
	{
		Default,
		Janyeol,
		Janhyang,
		Heukgwan,
		Tutorial
	};

	/** 보스 클래스를 기준으로 알맞은 필름 그레이딩 프리셋을 고른다. */
	EFilmPreset ResolvePresetForBoss(const AknightMonsterCharacterBase* Boss);

	/**
	 * 풀프레임(36x20.25mm) 시네 카메라 렌즈·조리개·수동 포커스 기본값을 설정한다.
	 * 광각 컷(최대 122°)이 잘리지 않도록 최소 초점거리를 4mm까지 연다.
	 */
	void ConfigureCineCamera(ACineCameraActor* CineCamera, float InitialFOV, float Aperture = 3.2f, bool bConstrainAspectRatio = false);

	/**
	 * 원하는 수평 시야각(FOV)에 맞춰 UCineCameraComponent의 CurrentFocalLength와 FieldOfView를 동시에 동기화한다.
	 */
	void SetCinematicFOV(UCineCameraComponent* CineCamera, float HorizontalFOVDegrees);

	/** 카메라와 주시 대상 사이의 거리로 수동 초점 거리를 갱신한다. */
	void UpdateManualFocus(UCineCameraComponent* CineCamera, const FVector& CameraLocation, const FVector& FocusLocation);

	/**
	 * 컷신 카메라에 은은한 스크린 블러(DepthBlur + DOF)와 필름 컬러 그레이딩을 적용한다.
	 * bPreserveExistingColorGain이 켜져 있으면 기존 노출 보정용 ColorGain을 유지한다.
	 */
	void ApplyCutsceneFilmLook(UCineCameraComponent* CineCamera, EFilmPreset Preset, float Aperture = 3.2f,
		float ScreenBlurRadius = 1.25f, bool bPreserveExistingColorGain = false);

	/**
	 * 연출 카메라가 수면 아래나 바닥 밑, 또는 허용된 이동 영역(OptionalBounds) 밖으로 벗어나지 않도록 클램프한다.
	 * 잔향(L_Raid02) 등 콜리전이 없는 수면 아래로 카메라가 침투하는 현상을 막는다.
	 */
	FVector ClampToSafeSpace(const UWorld* World, const FVector& FocusLocation, FVector CameraLocation,
		const TArray<const AActor*>& IgnoredActors, float MinHeightAboveWater = 65.f, float MinHeightAboveGround = 42.f,
		const FBox* OptionalBounds = nullptr);

	/**
	 * 처형·노심 찌르기 히어로 컷 시네 카메라에 붙이는 액터 태그.
	 * UknightFinalUltimateCameraComponent가 붙이고 떼며, UknightCameraModifier_OcclusionMask는 이 태그가 붙은 시네 카메라에서 가림 마스크를 켠 채로 둔다.
	 * 두 cpp가 유니티 빌드로 한 번역 단위에 묶여도 겹치지 않도록 이 한 곳에서만 정의한다.
	 */
	inline FName GetHeroShotCameraTag()
	{
		static const FName Tag(TEXT("KnightHeroShotCamera"));
		return Tag;
	}
}
