#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

class UHorizontalBox;
class UTextBlock;
class UUserWidget;

namespace KnightMenuHints
{
	struct FShortcut
	{
		FKey Keyboard;
		FKey Gamepad;
		bool Matches(FKey Key) const { return Key == Keyboard || Key == Gamepad; }
	};

	inline const FShortcut Confirm{EKeys::Enter, EKeys::Gamepad_FaceButton_Bottom};
	inline const FShortcut Back{EKeys::Escape, EKeys::Gamepad_FaceButton_Right};
	inline const FShortcut Pause{EKeys::Escape, EKeys::Gamepad_Special_Right};
	inline const FShortcut Left{EKeys::Left, EKeys::Gamepad_DPad_Left};
	inline const FShortcut Right{EKeys::Right, EKeys::Gamepad_DPad_Right};
	inline const FShortcut Up{EKeys::Up, EKeys::Gamepad_DPad_Up};
	inline const FShortcut Down{EKeys::Down, EKeys::Gamepad_DPad_Down};
	inline const FShortcut SocketRewardDetails{EKeys::Tab, EKeys::Gamepad_RightShoulder};

	struct FHint
	{
		TArray<FShortcut> Shortcuts;
		FText Caption;
	};

	/** bHolo: line keycaps of the lobby holograms. */
	KNIGHT_API void Fill(UUserWidget& Owner, UHorizontalBox& Row, const TArray<FHint>& Hints, UTextBlock* Style = nullptr, bool bHolo = false);
	/** Keep the designer slot. With an empty caption, keep the original live label too. */
	KNIGHT_API UHorizontalBox* ReplaceLabel(UUserWidget& Owner, FName Name, const TArray<FHint>& Hints);
}
