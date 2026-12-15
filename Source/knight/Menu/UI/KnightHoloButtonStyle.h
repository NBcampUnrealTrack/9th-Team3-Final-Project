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

/**
 * The lobby back button: empty brushes, because its EKnightHoloDecor::BackChip child draws the frame and the states.
 * Its own class default also keeps the back button's text style and sounds.
 */
UCLASS()
class KNIGHT_API UKnightHoloBackButtonStyle : public UKnightHoloButtonStyle
{
	GENERATED_BODY()

public:
	UKnightHoloBackButtonStyle();
};

/** Maintenance action chips (Execute, Unequip): the back chip's empty brushes, with the action button's own text style. */
UCLASS()
class KNIGHT_API UKnightHoloActionChipStyle : public UKnightHoloBackButtonStyle
{
	GENERATED_BODY()
};
