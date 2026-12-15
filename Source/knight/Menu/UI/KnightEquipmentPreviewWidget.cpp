#include "Menu/UI/KnightEquipmentPreviewWidget.h"
#include "Menu/UI/KnightMaintenanceProjection.h"

#include "Blueprint/WidgetTree.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextBlock.h"
#include "Engine/AssetManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/TextureCube.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Item/knightItemDefinitions.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PreviewScene.h"
#include "UObject/ConstructorHelpers.h"

UKnightEquipmentPreviewWidget::UKnightEquipmentPreviewWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// Hard references are collected for cooking even though the widget is built in C++.
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Material(TEXT("/Game/Knight/UI/Menu/Maintenance/Preview/M_UI_EquipmentPreview"));
	static ConstructorHelpers::FObjectFinder<UTextureCube> Environment(TEXT("/Engine/MapTemplates/Sky/DaylightAmbientCubemap"));
	DisplayMaterial = Material.Object;
	EnvironmentMap = Environment.Object;
}

UKnightEquipmentPreviewWidget::~UKnightEquipmentPreviewWidget() = default;

void UKnightEquipmentPreviewWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>();
	Root->SetVisibility(ESlateVisibility::Visible);
	SetVisibility(ESlateVisibility::Visible);
	WidgetTree->RootWidget = Root;
	Turntable = WidgetTree->ConstructWidget<UKnightMaintenanceProjection>();
	Turntable->SetTurntable(0.f);
	auto* Instrument = Root->AddChildToOverlay(Turntable);
	Instrument->SetHorizontalAlignment(HAlign_Fill);
	Instrument->SetVerticalAlignment(VAlign_Fill);
	Image = WidgetTree->ConstructWidget<UImage>();
	Image->SetVisibility(ESlateVisibility::HitTestInvisible);
	auto* Fit = WidgetTree->ConstructWidget<UScaleBox>();
	// The image is laid out at its fitted size (NativeTick), never scaled up from a unit size:
	// a large layout scale under the side panel's perspective transform threw it outside the clip.
	Fit->SetStretch(EStretch::None);
	Fit->SetVisibility(ESlateVisibility::HitTestInvisible);
	Fit->SetContent(Image);
	UOverlaySlot* ImageSlot = Root->AddChildToOverlay(Fit);
	ImageSlot->SetHorizontalAlignment(HAlign_Fill); ImageSlot->SetVerticalAlignment(VAlign_Fill);
	EmptyText = WidgetTree->ConstructWidget<UTextBlock>();
	EmptyText->SetText(NSLOCTEXT("KnightEquipmentPreview", "Missing", "미리보기 없음"));
	EmptyText->SetColorAndOpacity(FSlateColor(FLinearColor(.55f, .53f, .50f)));
	FSlateFontInfo Font = EmptyText->GetFont(); Font.Size = 18; EmptyText->SetFont(Font);
	EmptyText->SetVisibility(ESlateVisibility::HitTestInvisible);
	UOverlaySlot* EmptySlot = Root->AddChildToOverlay(EmptyText);
	EmptySlot->SetHorizontalAlignment(HAlign_Center); EmptySlot->SetVerticalAlignment(VAlign_Center);
	SetClipping(EWidgetClipping::ClipToBounds);
}

void UKnightEquipmentPreviewWidget::EnsureScene()
{
	if (Scene) return;
	SceneOwnerWorld = GetWorld();
	FWorldDelegates::OnWorldBeginTearDown.AddUObject(this, &ThisClass::HandleOwnerWorldTearDown);
	Scene = MakeUnique<FPreviewScene>(FPreviewScene::ConstructionValues().SetEditor(false)
		.SetCreatePhysicsScene(false).ShouldSimulatePhysics(false).AllowAudioPlayback(false)
		.SetTransactional(false).SetForceMipsResident(false));
	Scene->DirectionalLight->SetIntensity(4.f);
	Scene->SetLightDirection(FRotator(-30.f, -35.f, 0.f));
	Scene->SkyLight->SetCubemap(EnvironmentMap);
	Scene->SkyLight->SetIntensity(1.2f);
	Scene->SkyLight->SetLightColor(FLinearColor(1.f, .97f, .93f));
	UDirectionalLightComponent* Fill = NewObject<UDirectionalLightComponent>(this);
	Fill->SetIntensity(1.8f); Fill->SetLightColor(FLinearColor(.8f, .88f, 1.f));
	Scene->AddComponent(Fill, FTransform(FRotator(-15.f, 145.f, 0.f)));
	Model = NewObject<UStaticMeshComponent>(this);
	Model->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Model->SetGenerateOverlapEvents(false);
	Scene->AddComponent(Model, FTransform::Identity);
	Target = NewObject<UTextureRenderTarget2D>(this);
	Target->ClearColor = FLinearColor(0.f, 0.f, 0.f, 1.f);
	Target->RenderTargetFormat = RTF_RGBA16f;
	Target->InitAutoFormat(768, 768);
	Target->UpdateResourceImmediate(true);
	Capture = NewObject<USceneCaptureComponent2D>(this);
	Capture->TextureTarget = Target;
	Capture->CaptureSource = SCS_SceneColorHDR;
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->bAlwaysPersistRenderingState = true;
	// A narrower perspective keeps close faces and long weapons closer to their authored proportions.
	Capture->FOVAngle = 20.f;
	Capture->ShowFlags.SetMotionBlur(false);
	Capture->ShowFlags.SetTemporalAA(false);
	Capture->ShowFlags.SetScreenSpaceReflections(false);
	Capture->ShowFlags.SetAtmosphere(false);
	Capture->ShowFlags.SetFog(false);
	Capture->ShowFlags.SetDynamicShadows(false);
	Capture->PostProcessSettings.bOverride_AutoExposureMethod = true;
	Capture->PostProcessSettings.AutoExposureMethod = AEM_Manual;
	Capture->PostProcessSettings.bOverride_AutoExposureBias = true;
	Capture->PostProcessSettings.AutoExposureBias = 0.f;
	Scene->AddComponent(Capture, FTransform::Identity);
	DisplayInstance = UMaterialInstanceDynamic::Create(DisplayMaterial, this);
	DisplayInstance->SetTextureParameterValue(TEXT("PreviewTexture"), Target);
	Image->SetBrushFromMaterial(DisplayInstance);
	Image->SetDesiredSizeOverride(FVector2D(1.f, 1.f));
	Scene->UpdateCaptureContents();
}

FVector2D UKnightEquipmentPreviewWidget::FitToPanel(float Aspect) const
{
	FVector2D Size = GetCachedGeometry().GetLocalSize();
	if (Size.X < 1.f || Size.Y < 1.f) Size = FVector2D(600.f, 300.f);
	return Aspect * Size.Y <= Size.X ? FVector2D(Aspect * Size.Y, Size.Y) : FVector2D(Size.X, Size.X / FMath::Max(Aspect, .01f));
}

void UKnightEquipmentPreviewWidget::SetPart(const UknightPartItemDefinition* Part)
{
	if (SelectedPart == Part) return;
	EndDrag(); SelectedPart = Part; Yaw = Pitch = 0.f;
	if (Turntable) Turntable->SetTurntable(0.f);
	const uint64 Request = ++MeshRequest;
	if (MeshLoad)
	{
		MeshLoad->CancelHandle();
		MeshLoad.Reset();
	}
	const TSoftObjectPtr<UStaticMesh> PreviewMesh = Part ? Part->GetCraftPreviewMesh() : TSoftObjectPtr<UStaticMesh>();
	if (DisplayMaterial && !PreviewMesh.IsNull() && !PreviewMesh.Get())
	{
		ApplyMesh(nullptr);
		EmptyText->SetVisibility(ESlateVisibility::Collapsed);
		// The row has already loaded this icon. Never block a quick selection on a mesh.
		if (UTexture2D* Icon = Part->Icon.Get())
		{
			Image->SetBrushFromTexture(Icon);
			Image->SetDesiredSizeOverride(FitToPanel(float(Icon->GetSizeX()) / FMath::Max(1, Icon->GetSizeY())));
			Image->SetRenderScale(FVector2D(.46f, .46f));
			Image->SetRenderOpacity(.55f);
			Image->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		MeshLoad = UAssetManager::GetStreamableManager().RequestAsyncLoad(PreviewMesh.ToSoftObjectPath(),
			FStreamableDelegate::CreateWeakLambda(this, [this, Request, PreviewMesh]()
			{
				if (MeshRequest == Request) ApplyMesh(PreviewMesh.Get());
			}));
		if (!MeshLoad) ApplyMesh(nullptr);
		return;
	}
	ApplyMesh(PreviewMesh.Get());
}

void UKnightEquipmentPreviewWidget::ApplyMesh(UStaticMesh* Mesh)
{
	if (Mesh && DisplayMaterial)
	{
		EnsureScene();
		Image->SetBrushFromMaterial(DisplayInstance);
		Image->SetDesiredSizeOverride(FitToPanel(float(Target->SizeX) / Target->SizeY));
		Image->SetRenderScale(FVector2D(1.f, 1.f));
		Image->SetRenderOpacity(1.f);
		Model->SetStaticMesh(Mesh);
		// Fitted preview snapshots already store their mounting proportions in the vertices.
		Model->SetWorldScale3D(FVector::OneVector);
		Model->SetVisibility(true);
		Model->PrestreamTextures(2.f, true);
		WarmupUntil = FPlatformTime::Seconds() + 2.;
		PendingFrames = 8;
		// The reused target still contains the previous mesh until this frame's capture.
		Image->SetVisibility(ESlateVisibility::Hidden);
		EmptyText->SetVisibility(ESlateVisibility::Collapsed);
	}
	else
	{
		if (Model) { Model->SetStaticMesh(nullptr); Model->SetVisibility(false); }
		PendingFrames = 0;
		WarmupUntil = 0;
		if (Image) Image->SetVisibility(ESlateVisibility::Collapsed);
		if (EmptyText) EmptyText->SetVisibility(SelectedPart ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UKnightEquipmentPreviewWidget::SetPreviewActive(bool bInActive)
{
	if (bActive == bInActive) return;
	bActive = bInActive;
	if (!bActive) EndDrag();
	else if (Model && Model->GetStaticMesh()) PendingFrames = 3;
}

void UKnightEquipmentPreviewWidget::SetInteractionAllowed(bool bAllowed)
{
	bInteractionAllowed = bAllowed;
	if (!bAllowed) EndDrag();
}

void UKnightEquipmentPreviewWidget::ClearPreview()
{
	SetPreviewActive(false); SetInteractionAllowed(false); SetPart(nullptr);
}

void UKnightEquipmentPreviewWidget::UpdateModelAndCamera(float Aspect)
{
	// Capture looks along +X: screen right is +Y. Apply the screen-up tilt after
	// yaw so its axis cannot turn with the model and reverse on the back side.
	const FQuat ScreenTilt(FVector::YAxisVector, FMath::DegreesToRadians(Pitch));
	const FBoxSphereBounds Bounds = Model->GetStaticMesh()->GetBounds();
	// The long swords are authored upright but do not share a broadside axis.
	// Frame the wider face on the dial, keeping yaw and pitch relative to the
	// screen so the same mouse motion works for both armor and weapons.
	const bool bWeapon = SelectedPart && SelectedPart->IsA<UknightWeaponItemDefinition>();
	const float BaseYaw = bWeapon ? (Bounds.BoxExtent.X > Bounds.BoxExtent.Y ? 100.f : 10.f) : 115.f;
	const FQuat Cant = bWeapon ? FQuat(FVector::XAxisVector, FMath::DegreesToRadians(-19.f)) : FQuat::Identity;
	const FQuat Rotation = ScreenTilt * FRotator(0.f, Yaw, 0.f).Quaternion() * Cant * FRotator(0.f, BaseYaw, 0.f).Quaternion();
	Model->SetWorldRotation(Rotation);
	Model->SetWorldLocation(-Rotation.RotateVector(Bounds.Origin));
	// A sphere fits at every drag angle, including long blades and off-center imports.
	const float Radius = FMath::Max(1.f, Bounds.SphereRadius);
	const float HalfFov = FMath::DegreesToRadians(Capture->FOVAngle * .5f);
	const float LimitingAngle = FMath::Atan(FMath::Tan(HalfFov) / FMath::Max(1.f, Aspect));
	const float Distance = Radius * 1.10f / FMath::Sin(LimitingAngle);
	Capture->SetWorldLocation(FVector(-Distance, 0.f, 0.f));
	Capture->SetWorldRotation(FRotator::ZeroRotator);
}

void UKnightEquipmentPreviewWidget::NativeTick(const FGeometry& Geometry, float DeltaTime)
{
	Super::NativeTick(Geometry, DeltaTime);
	if (!bActive || !Model || !Model->GetStaticMesh() || !IsVisible()) return;
	const FVector2D Size = Geometry.GetLocalSize();
	if (Size.X < 1.f || Size.Y < 1.f) return;
	const float Aspect = Size.X / Size.Y;
	constexpr float CaptureEdge = 896.f;
	const int32 Width = FMath::Max(1, FMath::RoundToInt(CaptureEdge * FMath::Min(Aspect, 1.f)));
	const int32 Height = FMath::Max(1, FMath::RoundToInt(CaptureEdge / FMath::Max(Aspect, 1.f)));
	if (Target->SizeX != Width || Target->SizeY != Height)
	{
		Target->ResizeTarget(Width, Height);
		PendingFrames = 3;
	}
	const float Fitted = FMath::Min(Size.X / Width, Size.Y / Height);
	const FVector2D Shown(Width * Fitted, Height * Fitted);
	if (!Image->GetDesiredSize().Equals(Shown, .5)) Image->SetDesiredSizeOverride(Shown);
	const double Now = FPlatformTime::Seconds();
	if (PendingFrames <= 0 && !(Now < WarmupUntil && Now - LastCaptureTime > .05)) return;
	UpdateModelAndCamera(float(Width) / Height);
	Scene->GetWorld()->SendAllEndOfFrameUpdates();
	Capture->CaptureScene(); ++CaptureCount; PendingFrames = FMath::Max(0, PendingFrames - 1); LastCaptureTime = Now;
	if (!Image->IsVisible()) Image->SetVisibility(ESlateVisibility::HitTestInvisible);
}

FReply UKnightEquipmentPreviewWidget::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!bActive || !bInteractionAllowed) return FReply::Unhandled();
	if (Event.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		if (Model && Model->GetStaticMesh())
		{
			bDragging = true; LastPointer = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
			return FReply::Handled().CaptureMouse(TakeWidget());
		}
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

FReply UKnightEquipmentPreviewWidget::NativeOnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!bDragging) return Super::NativeOnMouseMove(Geometry, Event);
	if (!Event.IsMouseButtonDown(EKeys::LeftMouseButton) || !bActive || !bInteractionAllowed)
	{
		bDragging = false; return FReply::Handled().ReleaseMouseCapture();
	}
	const FVector2D Position = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	const FVector2D Delta = Position - LastPointer; LastPointer = Position;
	// A negative yaw carries the camera-facing surface toward screen right (+Y).
	Yaw = FMath::UnwindDegrees(Yaw - Delta.X * .45f);
	if (Turntable) Turntable->SetTurntable(Yaw);
	Pitch = FMath::Clamp(Pitch - Delta.Y * .35f, -65.f, 65.f);
	PendingFrames = 1;
	return FReply::Handled();
}

FReply UKnightEquipmentPreviewWidget::NativeOnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (bDragging && Event.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		bDragging = false; return FReply::Handled().ReleaseMouseCapture();
	}
	return Super::NativeOnMouseButtonUp(Geometry, Event);
}

void UKnightEquipmentPreviewWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& Event)
{
	bDragging = false; Super::NativeOnMouseCaptureLost(Event);
}

void UKnightEquipmentPreviewWidget::EndDrag()
{
	if (bDragging && FSlateApplication::IsInitialized() && HasMouseCapture())
		FSlateApplication::Get().ReleaseAllPointerCapture();
	bDragging = false;
}

void UKnightEquipmentPreviewWidget::NativeDestruct()
{
	ClearPreview(); Super::NativeDestruct();
}

void UKnightEquipmentPreviewWidget::HandleOwnerWorldTearDown(UWorld* World)
{
	if (World != SceneOwnerWorld.Get()) return;
	// Release the preview world while its components are still registered and valid.
	ClearPreview();
	ReleaseScene();
}

void UKnightEquipmentPreviewWidget::ReleaseScene()
{
	FWorldDelegates::OnWorldBeginTearDown.RemoveAll(this);
	SceneOwnerWorld.Reset();
	Scene.Reset();
	Model = nullptr;
	Capture = nullptr;
	Target = nullptr;
	DisplayInstance = nullptr;
}

void UKnightEquipmentPreviewWidget::BeginDestroy()
{
	if (MeshLoad) MeshLoad->CancelHandle();
	ReleaseScene(); Super::BeginDestroy();
}
