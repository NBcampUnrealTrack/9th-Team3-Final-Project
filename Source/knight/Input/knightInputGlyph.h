#pragma once

#include "Blueprint/UserWidget.h"
#include "InputCoreTypes.h"
#include "knightInputGlyph.generated.h"

class UOverlay;
class UWidgetTree;

/** A single UI shortcut with a fixed-size box. The drawn key can also be used in a multi-key row. */
UCLASS()
class KNIGHT_API UknightInputGlyph : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetShortcut(FKey InKeyboard, FKey InGamepad, bool bInKeyboardLabelOnly = false, FKey InAlternate = FKey());
	/** Key binding editors must show the device column that is actually being edited. */
	void SetFollowInputDevice(bool bFollow);
	/** Plain label for custom layouts that use the same button positions as the HUD. */
	static FText GetKeyLabel(const FKey& Key, FName Gamepad);
	/** bHolo: line keycap of the lobby holograms instead of the grey HUD keycap. */
	static UWidget* Draw(UWidgetTree& Tree, const FKey& Key, FName Gamepad, FSlateFontInfo Font, bool bKeyboardLabelOnly = false, bool bHolo = false);
	void SetHoloLook(bool bInHolo);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	void Refresh();

	UPROPERTY(Transient) TObjectPtr<UOverlay> Frame;
	FKey KeyboardKey;
	FKey AlternateKeyboardKey;
	FKey GamepadKey;
	bool bKeyboardLabelOnly = false;
	bool bFollowInputDevice = false;
	bool bHolo = false;
};
