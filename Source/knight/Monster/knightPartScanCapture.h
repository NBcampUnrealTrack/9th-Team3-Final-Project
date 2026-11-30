#pragma once

#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "GameFramework/Actor.h"

namespace KnightPartScan
{
	// Match the actual viewport, projection, screen percentage and temporal jitter.
	// The main renderer resizes the target before drawing this show-only pass.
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
		Capture->bRenderInMainRenderer = true;
		Capture->bMainViewCamera = true;
		Capture->bMainViewResolution = true;
		Capture->bCaptureOnMovement = false;
		Capture->ShowFlags.SetAtmosphere(false);
		Capture->ShowFlags.SetFog(false);
		Capture->SetVisibility(false);
		Capture->RegisterComponent();
		return Capture;
	}
}
