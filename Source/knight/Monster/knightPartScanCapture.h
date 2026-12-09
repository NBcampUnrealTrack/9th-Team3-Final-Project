#pragma once

#include "Camera/PlayerCameraManager.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"

namespace KnightPartScan
{
	/**
	 * 화면과 같은 시점·크기로 찍는 show-only 캡처. 머티리얼은 화면 UV에 텍스처 크기를 곱해 픽셀을 읽는다.
	 *
	 * 엔진의 메인 뷰 따라가기(bMainViewCamera/bMainViewResolution)는 쓰지 않는다. 에디터 PIE에서는 메인 뷰 패밀리와 함께
	 * 갱신되지 않아 텍스처가 초기 크기(16x16) 빈 채로 남았다. 대신 SyncToPlayerView로 매 틱 플레이어 카메라와 뷰포트 크기를 맞춘다.
	 */
	inline USceneCaptureComponent2D* CreateCapture(AActor* Owner, ESceneCaptureSource Source, ETextureRenderTargetFormat Format)
	{
		auto* Capture = NewObject<USceneCaptureComponent2D>(Owner, NAME_None, RF_Transient);
		auto* Target = NewObject<UTextureRenderTarget2D>(Capture, NAME_None, RF_Transient);
		Target->RenderTargetFormat = Format;
		Target->ClearColor = FLinearColor::Black;
		Target->Filter = TF_Nearest;
		Target->InitAutoFormat(16, 16);
		Capture->TextureTarget = Target;
		Capture->CaptureSource = Source;
		Capture->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
		Capture->bCaptureEveryFrame = true;
		Capture->bCaptureOnMovement = false;
		Capture->bAlwaysPersistRenderingState = false;
		Capture->ShowFlags.SetAtmosphere(false);
		Capture->ShowFlags.SetFog(false);
		Capture->SetVisibility(false);
		Capture->RegisterComponent();
		return Capture;
	}

	/** 캡처를 첫 번째 플레이어 카메라 위치·방향·시야각과 뷰포트 크기에 맞춘다. 캡처가 보이는 동안 매 틱 부른다. */
	inline void SyncToPlayerView(USceneCaptureComponent2D* Capture)
	{
		UWorld* const World = Capture ? Capture->GetWorld() : nullptr;
		APlayerController* const PC = World ? World->GetFirstPlayerController() : nullptr;
		if (!PC || !PC->PlayerCameraManager || !Capture->TextureTarget)
		{
			return;
		}
		const FMinimalViewInfo& POV = PC->PlayerCameraManager->GetCameraCacheView();
		Capture->SetWorldLocationAndRotation(POV.Location, POV.Rotation);
		Capture->FOVAngle = POV.FOV;

		int32 SizeX = 0;
		int32 SizeY = 0;
		PC->GetViewportSize(SizeX, SizeY);
		UTextureRenderTarget2D* const Target = Capture->TextureTarget;
		if (SizeX > 0 && SizeY > 0 && (Target->SizeX != SizeX || Target->SizeY != SizeY))
		{
			Target->ResizeTarget(SizeX, SizeY);
		}
	}
}
