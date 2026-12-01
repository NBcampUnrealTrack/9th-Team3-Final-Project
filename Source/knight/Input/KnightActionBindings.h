#pragma once

#include "InputCoreTypes.h"

class UEnhancedInputLocalPlayerSubsystem;
class UInputAction;

/** First and second slots are kept separate even when Enhanced Input returns the alternate first. */
struct KNIGHT_API FKnightActionBindings
{
	TArray<FKey> Primary;
	TArray<FKey> Secondary;
	TArray<FKey> Gamepad;

	static FKnightActionBindings Resolve(const UEnhancedInputLocalPlayerSubsystem* Input, const UInputAction* Action);
	/** Settings edits a named row even when its gameplay context is inactive in the lobby. */
	static FKnightActionBindings ForSettingsRow(const UEnhancedInputLocalPlayerSubsystem* Input, const UInputAction* Action, FName Row);
	FKey PrimaryKey() const { return Primary.IsEmpty() ? FKey() : Primary[0]; }
	FKey AlternateKey() const { return Secondary.IsEmpty() ? FKey() : Secondary[0]; }
	FKey GamepadKey() const { return Gamepad.IsEmpty() ? FKey() : Gamepad[0]; }
};
