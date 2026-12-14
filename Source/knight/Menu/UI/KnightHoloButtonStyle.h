#pragma once

#include "CoreMinimal.h"
#include "CommonButtonBase.h"
#include "KnightHoloButtonStyle.generated.h"

/**
 * Hologram button look for lobby buttons that are not on a holo panel (the maintenance submenu, the back button):
 * dark glass with a 1px line frame, an ice-cyan frame on hover/focus. Text styles, padding and sounds are taken from
 * the button's previous style the first time Apply() runs, so the label keeps its font and size.
 */
UCLASS()
class KNIGHT_API UKnightHoloButtonStyle : public UCommonButtonStyle
{
	GENERATED_BODY()

public:
	UKnightHoloButtonStyle();

	/** Each style class borrows from the first button it is applied to, so give unrelated buttons their own class. */
	static void Apply(UCommonButtonBase* Button, TSubclassOf<UKnightHoloButtonStyle> StyleClass = nullptr);
};

/** Same look; separate class default so the back button keeps its own caption text style. */
UCLASS()
class KNIGHT_API UKnightHoloBackButtonStyle : public UKnightHoloButtonStyle
{
	GENERATED_BODY()
};
