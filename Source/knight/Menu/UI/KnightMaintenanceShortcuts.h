#pragma once

#include "Input/KnightMenuHints.h"

namespace KnightMaintenanceShortcuts
{
	using KnightMenuHints::FShortcut;
	using KnightMenuHints::Back;

	inline const FShortcut PreviousInfo{ EKeys::Q, EKeys::Gamepad_LeftShoulder };
	inline const FShortcut NextInfo{ EKeys::E, EKeys::Gamepad_RightShoulder };
}
