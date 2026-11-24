#pragma once

#include "CoreMinimal.h"
#include "Extensions/UserWidgetExtension.h"
#include "KnightMaintenanceStateExtension.generated.h"

class UCommonButtonBase;
class UImage;
class UOverlay;
class UTextBlock;
class UWidget;

/** Visual feedback shared by maintenance controls and rows. */
UCLASS()
class KNIGHT_API UKnightMaintenanceStateExtension : public UUserWidgetExtension
{
	GENERATED_BODY()
public:
	static void Enable(UCommonButtonBase* Button);
	static void SetEquipped(UCommonButtonBase* Button, bool bEquipped);
	static void SetCraftLocked(UCommonButtonBase* Button, bool bLocked);
	static void NavigationFocus(UCommonButtonBase* Button);
	static void PulsePress(UCommonButtonBase* Button);
	static void PulseResultFrame(UCommonButtonBase* Button);
	/** Socket artwork is layered over the button by its owning screen. */
	static void SetAdditionalPressContent(UCommonButtonBase* Button, UWidget* Content);
	bool IsEquipped() const { return bEquipped; }
	virtual void Construct() override;
	virtual bool RequiresTick() const override { return true; }
	virtual void Tick(const FGeometry& Geometry, float DeltaTime) override;

private:
	void EnsureLayers();
	void BeginPress();
	UPROPERTY(Transient) TObjectPtr<UOverlay> PressSurface;
	UPROPERTY(Transient) TWeakObjectPtr<UWidget> AdditionalPressContent;
	UPROPERTY(Transient) TObjectPtr<UImage> SelectionEdge;
	UPROPERTY(Transient) TObjectPtr<UImage> CraftLockShade;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> EquippedLabel;
	bool bEquipped = false;
	float FrameHighlight = 0.f;
	float ResultTimeLeft = 0.f;
	float PressTimeLeft = 0.f;
	float PressOffset = 0.f;
};
