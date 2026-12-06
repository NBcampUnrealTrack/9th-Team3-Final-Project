#include "Camera/knightCinematicCameraUtils.h"

#include "CineCameraActor.h"
#include "CineCameraComponent.h"
#include "Engine/World.h"
#include "Environment/knightWaterRippleSubsystem.h"
#include "Interfaces/Interface_PostProcessVolume.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Settings/knightGameUserSettings.h"

namespace knightCinematicCamera
{
	namespace
	{
		/**
		 * 현재 레벨 활성 PostProcessVolume의 물리 카메라 FStop·ShutterSpeed를 읽어,
		 * 시네 카메라 조리개(TargetAperture)로 바꿀 때 노출(EV100)이 0.00스톱도 변하지 않도록 셔터 스피드를 자동 보정한다.
		 * 공식: TargetAperture^2 * CompensatedShutter == RefFStop^2 * RefShutter
		 */
		void SyncExposureNeutralShutter(const UWorld* World, UCineCameraComponent* Comp, float TargetAperture)
		{
			if (!Comp)
			{
				return;
			}
			float RefFStop = 4.0f;
			float RefShutter = 60.0f;
			if (World)
			{
				const FVector CamLoc = Comp->GetComponentLocation();
				for (IInterface_PostProcessVolume& Volume : World->GetPostProcessVolumeIterator())
				{
					const FPostProcessVolumeProperties Props = Volume.GetProperties();
					if (!Props.bIsEnabled || !Props.Settings || Props.BlendWeight <= 0.f)
					{
						continue;
					}
					if (!Props.bIsUnbound && !Volume.EncompassesPoint(CamLoc, 0.f, nullptr))
					{
						continue;
					}
					if (Props.Settings->bOverride_DepthOfFieldFstop)
					{
						RefFStop = Props.Settings->DepthOfFieldFstop;
					}
					if (Props.Settings->bOverride_CameraShutterSpeed)
					{
						RefShutter = Props.Settings->CameraShutterSpeed;
					}
				}
			}
			const float SafeAperture = FMath::Max(TargetAperture, 1.2f);
			const float Ratio = RefFStop / SafeAperture;
			const float CompensatedShutter = FMath::Clamp(RefShutter * Ratio * Ratio, 1.f, 8000.f);
			Comp->PostProcessSettings.bOverride_CameraShutterSpeed = true;
			Comp->PostProcessSettings.CameraShutterSpeed = CompensatedShutter;
		}
	}
	EFilmPreset ResolvePresetForBoss(const AknightMonsterCharacterBase* Boss)
	{
		if (!Boss)
		{
			return EFilmPreset::Default;
		}
		const FString ClassName = Boss->GetClass()->GetName();
		if (ClassName.Contains(TEXT("Janyeol")))
		{
			return EFilmPreset::Janyeol;
		}
		if (ClassName.Contains(TEXT("Janhyang")))
		{
			return EFilmPreset::Janhyang;
		}
		if (ClassName.Contains(TEXT("Heukgwan")))
		{
			return EFilmPreset::Heukgwan;
		}
		return EFilmPreset::Default;
	}

	void ConfigureCineCamera(ACineCameraActor* CineCamera, float InitialFOV, float Aperture, bool bConstrainAspectRatio)
	{
		UCineCameraComponent* const Comp = CineCamera ? CineCamera->GetCineCameraComponent() : nullptr;
		if (!Comp)
		{
			return;
		}
		// 풀프레임 16:9 필름백으로 시네마틱 원근감과 부드러운 아웃포커싱을 만든다.
		Comp->Filmback.SensorWidth = 36.f;
		Comp->Filmback.SensorHeight = 20.25f;
		Comp->LensSettings.MinFocalLength = 4.f;
		Comp->LensSettings.MaxFocalLength = 1000.f;
		Comp->LensSettings.MinFStop = 1.2f;
		Comp->LensSettings.MaxFStop = 22.f;
		Comp->LensSettings.DiaphragmBladeCount = 7;

		Comp->FocusSettings.FocusMethod = ECameraFocusMethod::Manual;
		Comp->FocusSettings.bSmoothFocusChanges = true;
		Comp->FocusSettings.FocusSmoothingInterpSpeed = 8.f;
		Comp->CurrentAperture = FMath::Clamp(Aperture, Comp->LensSettings.MinFStop, Comp->LensSettings.MaxFStop);
		Comp->bConstrainAspectRatio = bConstrainAspectRatio;

		// 수동/물리 노출 맵(L_Raid02 등)에서도 조리개 변경으로 밝기가 절대 튀지 않도록 셔터 스피드를 동일 EV100으로 자동 보정한다.
		SyncExposureNeutralShutter(CineCamera->GetWorld(), Comp, Comp->CurrentAperture);

		SetCinematicFOV(Comp, InitialFOV);
	}

	void SetCinematicFOV(UCineCameraComponent* CineCamera, float HorizontalFOVDegrees)
	{
		if (!CineCamera)
		{
			return;
		}
		const float ClampedFOV = FMath::Clamp(HorizontalFOVDegrees, 15.f, 130.f);
		CineCamera->SetFieldOfView(ClampedFOV);
		const float SensorWidth = FMath::Max(1.f, CineCamera->Filmback.SensorWidth);
		const float HalfRad = FMath::DegreesToRadians(ClampedFOV * 0.5f);
		const float FocalLength = SensorWidth / FMath::Max(0.001f, 2.f * FMath::Tan(HalfRad));
		CineCamera->SetCurrentFocalLength(FMath::Clamp(FocalLength, CineCamera->LensSettings.MinFocalLength, CineCamera->LensSettings.MaxFocalLength));
	}

	void UpdateManualFocus(UCineCameraComponent* CineCamera, const FVector& CameraLocation, const FVector& FocusLocation)
	{
		if (!CineCamera)
		{
			return;
		}
		const float FocusDistance = FMath::Max(30.f, static_cast<float>(FVector::Distance(CameraLocation, FocusLocation)));
		CineCamera->FocusSettings.ManualFocusDistance = FocusDistance;
		CineCamera->PostProcessSettings.bOverride_DepthOfFieldFocalDistance = true;
		CineCamera->PostProcessSettings.DepthOfFieldFocalDistance = FocusDistance;
	}

	void ApplyCutsceneFilmLook(UCineCameraComponent* CineCamera, EFilmPreset Preset, float Aperture, float ScreenBlurRadius,
		bool bPreserveExistingColorGain)
	{
		if (!CineCamera)
		{
			return;
		}
		CineCamera->CurrentAperture = FMath::Clamp(Aperture, CineCamera->LensSettings.MinFStop, CineCamera->LensSettings.MaxFStop);
		SyncExposureNeutralShutter(CineCamera->GetWorld(), CineCamera, CineCamera->CurrentAperture);

		FPostProcessSettings& PP = CineCamera->PostProcessSettings;
		// 맵의 PostProcessVolume에 이미 잡힌 노출·SceneColorTint·ColorContrast·ColorGamma는 건드리지 않고,
		// 컷신 전용 시네 아웃포커싱(DOF)·은은한 스크린 블러·비네트·색수차만 덧입혀 영화적 룩을 만든다.
		const UknightGameUserSettings* const Graphics = UknightGameUserSettings::Get();
		const bool bAllowMotionBlur = !Graphics || Graphics->IsMotionBlurEnabled();
		PP.bOverride_MotionBlurAmount = true;
		PP.MotionBlurAmount = bAllowMotionBlur ? 0.08f : 0.f;
		PP.bOverride_DepthOfFieldFstop = true;
		PP.DepthOfFieldFstop = CineCamera->CurrentAperture;
		if (ScreenBlurRadius > 0.f)
		{
			PP.bOverride_DepthOfFieldDepthBlurAmount = true;
			PP.DepthOfFieldDepthBlurAmount = 0.22f;
			PP.bOverride_DepthOfFieldDepthBlurRadius = true;
			PP.DepthOfFieldDepthBlurRadius = FMath::Clamp(ScreenBlurRadius, 0.f, 4.f);
		}

		float Vignette = 0.44f;
		float Fringe = 0.35f;
		switch (Preset)
		{
		case EFilmPreset::Janyeol:
			Vignette = 0.45f;
			Fringe = 0.40f;
			break;
		case EFilmPreset::Janhyang:
			Vignette = 0.48f;
			Fringe = 0.35f;
			break;
		case EFilmPreset::Heukgwan:
			Vignette = 0.48f;
			Fringe = 0.40f;
			break;
		case EFilmPreset::Tutorial:
			Vignette = 0.36f;
			Fringe = 0.28f;
			if (!bPreserveExistingColorGain)
			{
				PP.bOverride_ColorGain = true;
				PP.ColorGain = FVector4(1.06f, 1.05f, 1.03f, 1.f);
			}
			break;
		default:
			break;
		}

		// 맵 PostProcessVolume이 이미 더 강한 비네트·색수차(예: L_Raid02의 Vignette 0.50, Fringe 1.0)를 지정했다면 낮추지 않고 보존한다.
		bool bLevelHasVignette = false;
		bool bLevelHasFringe = false;
		float LevelVignette = 0.f;
		float LevelFringe = 0.f;
		if (const UWorld* const World = CineCamera->GetWorld())
		{
			const FVector CamLoc = CineCamera->GetComponentLocation();
			for (IInterface_PostProcessVolume& Volume : World->GetPostProcessVolumeIterator())
			{
				const FPostProcessVolumeProperties Props = Volume.GetProperties();
				if (!Props.bIsEnabled || !Props.Settings || Props.BlendWeight <= 0.f)
				{
					continue;
				}
				if (!Props.bIsUnbound && !Volume.EncompassesPoint(CamLoc, 0.f, nullptr))
				{
					continue;
				}
				if (Props.Settings->bOverride_VignetteIntensity)
				{
					bLevelHasVignette = true;
					LevelVignette = Props.Settings->VignetteIntensity;
				}
				if (Props.Settings->bOverride_SceneFringeIntensity)
				{
					bLevelHasFringe = true;
					LevelFringe = Props.Settings->SceneFringeIntensity;
				}
			}
		}

		if (!bLevelHasVignette || Vignette > LevelVignette)
		{
			PP.bOverride_VignetteIntensity = true;
			PP.VignetteIntensity = Vignette;
		}
		if (!bLevelHasFringe || Fringe > LevelFringe)
		{
			PP.bOverride_SceneFringeIntensity = true;
			PP.SceneFringeIntensity = Fringe;
		}
		CineCamera->PostProcessBlendWeight = 1.f;
	}

	FVector ClampToSafeSpace(const UWorld* World, const FVector& FocusLocation, FVector CameraLocation,
		const TArray<const AActor*>& IgnoredActors, float MinHeightAboveWater, float MinHeightAboveGround,
		const FBox* OptionalBounds)
	{
		if (OptionalBounds && OptionalBounds->IsValid)
		{
			CameraLocation = OptionalBounds->GetClosestPointTo(CameraLocation);
		}

		if (!World)
		{
			return CameraLocation;
		}

		// 수면 높이를 카메라 위치와 주시 대상 위치 양쪽에서 확인해 물속 침투를 원천 차단한다.
		float WaterZ = 0.f;
		bool bHasWater = UknightWaterRippleSubsystem::FindWaterSurface(World, CameraLocation, WaterZ);
		float FocusWaterZ = 0.f;
		if (UknightWaterRippleSubsystem::FindWaterSurface(World, FocusLocation, FocusWaterZ))
		{
			WaterZ = bHasWater ? FMath::Max(WaterZ, FocusWaterZ) : FocusWaterZ;
			bHasWater = true;
		}
		if (bHasWater)
		{
			CameraLocation.Z = FMath::Max(CameraLocation.Z, static_cast<double>(WaterZ + MinHeightAboveWater));
		}

		// 지형·바닥 정적 충돌체 아래로 카메라가 파고들지 않도록 수직 하한을 지킨다.
		FCollisionQueryParams GroundQuery(SCENE_QUERY_STAT(KnightCinematicCameraFloor), false);
		for (const AActor* const Ignored : IgnoredActors)
		{
			if (Ignored)
			{
				GroundQuery.AddIgnoredActor(Ignored);
			}
		}
		const double TraceTopZ = FMath::Max(CameraLocation.Z, FocusLocation.Z) + 450.0;
		const double TraceBottomZ = FMath::Min(CameraLocation.Z, FocusLocation.Z) - 2500.0;
		FHitResult GroundHit;
		if (World->LineTraceSingleByObjectType(GroundHit,
			FVector(CameraLocation.X, CameraLocation.Y, TraceTopZ),
			FVector(CameraLocation.X, CameraLocation.Y, TraceBottomZ),
			FCollisionObjectQueryParams(ECC_WorldStatic), GroundQuery)
			&& !GroundHit.bStartPenetrating)
		{
			CameraLocation.Z = FMath::Max(CameraLocation.Z, GroundHit.ImpactPoint.Z + static_cast<double>(MinHeightAboveGround));
		}

		if (OptionalBounds && OptionalBounds->IsValid)
		{
			CameraLocation.Z = FMath::Clamp(CameraLocation.Z, OptionalBounds->Min.Z, OptionalBounds->Max.Z);
		}
		return CameraLocation;
	}
}
