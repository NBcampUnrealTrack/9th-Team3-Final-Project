#pragma once

#include "InputCoreTypes.h"

namespace KnightMaintenanceShortcuts
{
	struct FShortcut
	{
		FKey Keyboard;
		FKey Gamepad;

		bool Matches(const FKey& Key) const { return Key == Keyboard || Key == Gamepad; }
	};

	inline const FShortcut PreviousInfo{ EKeys::Q, EKeys::Gamepad_LeftShoulder };
	inline const FShortcut NextInfo{ EKeys::E, EKeys::Gamepad_RightShoulder };
	inline const FShortcut Back{ EKeys::Escape, EKeys::Gamepad_FaceButton_Right };
}
