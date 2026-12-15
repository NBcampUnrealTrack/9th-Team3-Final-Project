#pragma once

#include "Input/KnightMenuHints.h"

namespace KnightMaintenanceShortcuts
{
	using KnightMenuHints::FShortcut;
	using KnightMenuHints::Back;

	inline const FShortcut PreviousInfo{ EKeys::Q, EKeys::Gamepad_LeftShoulder };
	inline const FShortcut NextInfo{ EKeys::E, EKeys::Gamepad_RightShoulder };
	/** Crafting modes (craft, equipment, materials) in turn. The shoulders already page the info tabs. */
	inline const FShortcut NextMode{ EKeys::Tab, EKeys::Gamepad_RightTrigger };
	/** Materials: sell the whole stack. */
	inline const FShortcut SellAll{ EKeys::X, EKeys::Gamepad_FaceButton_Left };
	/** Equipment: enhance the weapon in the picked slot. */
	inline const FShortcut Enhance{ EKeys::Y, EKeys::Gamepad_FaceButton_Top };
}
