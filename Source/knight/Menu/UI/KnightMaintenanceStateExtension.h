#pragma once

#include "CoreMinimal.h"
#include "Extensions/UserWidgetExtension.h"
#include "Menu/UI/KnightHoloButtonStyle.h"
#include "KnightMaintenanceStateExtension.generated.h"

class UCommonButtonBase;
class UKnightHoloDecor;
class UImage;
class UOverlay;
class UTextBlock;
class UWidget;

/** Separate defaults keep the lobby and maintenance sounds, text styles and padding independent. */
UCLASS()
class UKnightMaintenanceControlStyle : public UKnightHoloButtonStyle
{
	GENERATED_BODY()
public:
	UKnightMaintenanceControlStyle();
};

/** Crafting's three modes: segments of one switch. Only the picked segment is lit. */
UCLASS()
class UKnightMaintenanceModeStyle : public UKnightMaintenanceControlStyle
{
	GENERATED_BODY()
public:
	UKnightMaintenanceModeStyle();
};

UCLASS()
class UKnightMaintenanceActionStyle : public UKnightHoloButtonStyle
{
	GENERATED_BODY()
public:
	UKnightMaintenanceActionStyle();
};

UCLASS()
class UKnightMaintenanceRowStyle : public UKnightHoloButtonStyle
{
	GENERATED_BODY()
public:
	UKnightMaintenanceRowStyle();
};

/** Visual feedback shared by maintenance controls and rows. */
UCLASS()
class KNIGHT_API UKnightMaintenanceStateExtension : public UUserWidgetExtension
{
	GENERATED_BODY()
public:
	static void Enable(UCommonButtonBase* Button);
	static void SetEquipped(UCommonButtonBase* Button, bool bEquipped);
	/** Use a full selected frame on socket controls without a left-edge marker. */
	static void SetTab(UCommonButtonBase* Button);
	static void SetFrameSelection(UCommonButtonBase* Button, bool bEnabled);
	static void SetCraftLocked(UCommonButtonBase* Button, bool bLocked);
	static void NavigationFocus(UCommonButtonBase* Button);
	static void PulsePress(UCommonButtonBase* Button);
	static void PulseResultFrame(UCommonButtonBase* Button);
	/** Socket artwork is layered over the button by its owning screen. */
	static void SetAdditionalPressContent(UCommonButtonBase* Button, UWidget* Content);
	bool IsEquipped() const { return bEquipped; }
	/** Current brightness of the row's focus frame (0 = off). */
	float GetFrameHighlight() const { return FrameHighlight; }
	virtual void Construct() override;
	virtual bool RequiresTick() const override { return true; }
	virtual void Tick(const FGeometry& Geometry, float DeltaTime) override;

private:
	void EnsureLayers();
	void BeginPress();
	UPROPERTY(Transient) TObjectPtr<UOverlay> PressSurface;
	UPROPERTY(Transient) TWeakObjectPtr<UWidget> AdditionalPressContent;
	UPROPERTY(Transient) TObjectPtr<UImage> SelectionEdge;
	/** Tabs: the selected cell is lit from its bottom edge instead of the rows' side edge. */
	UPROPERTY(Transient) TObjectPtr<UKnightHoloDecor> TabLight;
	UPROPERTY(Transient) TObjectPtr<UKnightHoloDecor> FocusFrame;
	UPROPERTY(Transient) TObjectPtr<UKnightHoloDecor> FocusCorners;
	UPROPERTY(Transient) TObjectPtr<UImage> CraftLockShade;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> EquippedLabel;
	bool bEquipped = false;
	bool bFrameSelection = false;
	bool bTab = false;
	float FrameHighlight = 0.f;
	float ResultTimeLeft = 0.f;
	float PressTimeLeft = 0.f;
	float PressOffset = 0.f;
};
