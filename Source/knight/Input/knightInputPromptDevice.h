#pragma once

#include "Subsystems/LocalPlayerSubsystem.h"
#include "Settings/knightSharedSettings.h"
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

	/** Input capture and navigation always use the real device, even with pinned prompts. */
	bool IsGamepad() const { return bGamepad; }
	bool ShouldShowGamepad() const;
	FName GetGamepadName() const;
	void SetButtonIconMode(EKnightButtonIconMode Mode);
	FSimpleMulticastDelegate OnChanged;

private:
	friend class FKnightPromptInputProcessor;
	void RecordInput(bool bInGamepad, FInputDeviceId DeviceId);

	TSharedPtr<IInputProcessor> InputProcessor;
	EKnightButtonIconMode ButtonIconMode = EKnightButtonIconMode::Auto;
	FName GamepadName;
	bool bGamepad = false;
};
