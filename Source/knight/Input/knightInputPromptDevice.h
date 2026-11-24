#pragma once

#include "Subsystems/LocalPlayerSubsystem.h"
#include "knightInputPromptDevice.generated.h"

class IInputProcessor;

/** Tracks deliberate input for prompts without altering CommonUI navigation or consuming events. */
UCLASS()
class KNIGHT_API UknightInputPromptDevice : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	bool IsGamepad() const { return bGamepad; }
	FName GetGamepadName() const { return GamepadName; }
	FSimpleMulticastDelegate OnChanged;

private:
	friend class FKnightPromptInputProcessor;
	void RecordInput(bool bInGamepad);

	TSharedPtr<IInputProcessor> InputProcessor;
	FName GamepadName;
	bool bGamepad = false;
};
