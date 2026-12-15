#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "KnightEquipmentPreviewWidget.generated.h"

class FPreviewScene;
struct FStreamableHandle;
class UImage;
class UTextBlock;
class UStaticMeshComponent;
class UStaticMesh;
class USceneCaptureComponent2D;
class UTextureRenderTarget2D;
class UTextureCube;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UknightPartItemDefinition;

/** An on-demand, isolated runtime scene. Never attaches anything to the player's world. */
UCLASS()
class KNIGHT_API UKnightEquipmentPreviewWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	UKnightEquipmentPreviewWidget(const FObjectInitializer& ObjectInitializer);
	virtual ~UKnightEquipmentPreviewWidget() override;
	void SetPart(const UknightPartItemDefinition* Part);
	void SetPreviewActive(bool bActive);
	void SetInteractionAllowed(bool bAllowed);
	void ClearPreview();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeDestruct() override;
	virtual void BeginDestroy() override;
	virtual void NativeTick(const FGeometry& Geometry, float DeltaTime) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply NativeOnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& Event) override;

private:
	friend struct FKnightCraftPreviewCapture;
	void EnsureScene();
	void HandleOwnerWorldTearDown(UWorld* World);
	void ReleaseScene();
	void ApplyMesh(UStaticMesh* Mesh);
	void UpdateModelAndCamera(float Aspect);
	/** Size of an image of this aspect fitted inside the panel. */
	FVector2D FitToPanel(float Aspect) const;
	void EndDrag();
	UPROPERTY() TObjectPtr<UMaterialInterface> DisplayMaterial;
	UPROPERTY() TObjectPtr<UTextureCube> EnvironmentMap;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> DisplayInstance;
	UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> Target;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Model;
	UPROPERTY(Transient) TObjectPtr<USceneCaptureComponent2D> Capture;
	UPROPERTY(Transient) TObjectPtr<UImage> Image;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> EmptyText;
	UPROPERTY(Transient) TObjectPtr<const UknightPartItemDefinition> SelectedPart;
	TUniquePtr<FPreviewScene> Scene;
	TWeakObjectPtr<UWorld> SceneOwnerWorld;
	TSharedPtr<FStreamableHandle> MeshLoad;
	uint64 MeshRequest = 0;
	float Yaw = 0.f;
	UPROPERTY(Transient) TObjectPtr<class UKnightMaintenanceProjection> Turntable;
	float Pitch = 0.f;
	FVector2D LastPointer = FVector2D::ZeroVector;
	bool bActive = false;
	bool bInteractionAllowed = false;
	bool bDragging = false;
	int32 PendingFrames = 0;
	uint64 CaptureCount = 0;
	double WarmupUntil = 0;
	double LastCaptureTime = 0;
};
