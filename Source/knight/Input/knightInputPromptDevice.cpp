#include "Input/knightInputPromptDevice.h"

#include "CommonInputSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/InputDeviceSubsystem.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "HAL/PlatformTime.h"
#include "Input/Events.h"

class FKnightPromptInputProcessor final : public IInputProcessor
{
public:
	explicit FKnightPromptInputProcessor(UknightInputPromptDevice& InDevice) : Device(InDevice) {}
	virtual void Tick(float, FSlateApplication&, TSharedRef<ICursor>) override {}

	virtual bool HandleKeyDownEvent(FSlateApplication& Slate, const FKeyEvent& Event) override
	{
		const FKey Key = Event.GetKey();
		// Slate navigation also emits synthetic digital keys for stick direction.
		const FName Name = Key.GetFName();
		const bool bStickDirection = Name.ToString().StartsWith(TEXT("Gamepad_LeftStick_"))
			|| Name.ToString().StartsWith(TEXT("Gamepad_RightStick_"));
		if (!Event.IsRepeat() && !bStickDirection && IsLocalInput(Slate, Event))
		{
			MouseTravel = FVector2D::ZeroVector;
			Device.RecordInput(Key.IsGamepadKey());
		}
		return false;
	}

	virtual bool HandleAnalogInputEvent(FSlateApplication& Slate, const FAnalogInputEvent& Event) override
	{
		const FKey Key = Event.GetKey();
		if (!Key.IsGamepadKey() || !IsLocalInput(Slate, Event)) return false;
		const float Magnitude = FMath::Abs(Event.GetAnalogValue());
		if (Magnitude < .35f)
		{
			ActiveAxes.Remove(Key);
		}
		else if (Magnitude >= .55f && !ActiveAxes.Contains(Key))
		{
			ActiveAxes.Add(Key);
			MouseTravel = FVector2D::ZeroVector;
			Device.RecordInput(true);
		}
		return false;
	}

	virtual bool HandleMouseButtonDownEvent(FSlateApplication& Slate, const FPointerEvent& Event) override
	{
		RecordPointer(Slate, Event);
		return false;
	}

	virtual bool HandleMouseWheelOrGestureEvent(FSlateApplication& Slate, const FPointerEvent& Event, const FPointerEvent*) override
	{
		if (!FMath::IsNearlyZero(Event.GetWheelDelta())) RecordPointer(Slate, Event);
		return false;
	}

	virtual bool HandleMouseMoveEvent(FSlateApplication& Slate, const FPointerEvent& Event) override
	{
		if (!IsMouseInput(Slate, Event) || !Device.IsGamepad()) return false;
		const double Now = FPlatformTime::Seconds();
		if (Now - MouseWindowStart > .12)
		{
			MouseWindowStart = Now;
			MouseTravel = FVector2D::ZeroVector;
		}
		MouseTravel += Event.GetCursorDelta();
		if (MouseTravel.SizeSquared() >= FMath::Square(10.f)) RecordPointer(Slate, Event);
		return false;
	}

private:
	bool IsLocalInput(FSlateApplication& Slate, const FInputEvent& Event) const
	{
		const ULocalPlayer* Player = Device.GetLocalPlayer();
		if (!Player || !Player->ViewportClient) return false;
		int32 ControllerId = Player->GetControllerId();
#if WITH_EDITOR
		if (Player->ViewportClient->GetWorld() && Player->ViewportClient->GetWorld()->IsPlayInEditor())
		{
			GEngine->RemapGamepadControllerIdForPIE(Player->ViewportClient, ControllerId);
			const TSharedPtr<FSlateUser> User = Slate.GetUser(ControllerId);
			if (!User || !User->IsWidgetInFocusPath(Player->ViewportClient->GetGameViewportWidget())) return false;
		}
#endif
		return ControllerId == Event.GetUserIndex();
	}

	bool IsMouseInput(FSlateApplication& Slate, const FPointerEvent& Event) const
	{
		const auto* Common = UCommonInputSubsystem::Get(Device.GetLocalPlayer());
		return !Event.IsTouchEvent() && (!Common || !Common->GetIsGamepadSimulatedClick()) && IsLocalInput(Slate, Event);
	}

	void RecordPointer(FSlateApplication& Slate, const FPointerEvent& Event)
	{
		if (!IsMouseInput(Slate, Event)) return;
		MouseTravel = FVector2D::ZeroVector;
		Device.RecordInput(false);
	}

	UknightInputPromptDevice& Device;
	TSet<FKey> ActiveAxes;
	FVector2D MouseTravel = FVector2D::ZeroVector;
	double MouseWindowStart = 0.;
};

void UknightInputPromptDevice::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (FSlateApplication::IsInitialized())
	{
		InputProcessor = MakeShared<FKnightPromptInputProcessor>(*this);
		FSlateApplication::Get().RegisterInputPreProcessor(InputProcessor, FInputPreprocessorRegistrationKey{EInputPreProcessorType::PreGame, 0});
	}
}

void UknightInputPromptDevice::Deinitialize()
{
	if (InputProcessor && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(InputProcessor);
	}
	InputProcessor.Reset();
	Super::Deinitialize();
}

void UknightInputPromptDevice::RecordInput(bool bInGamepad)
{
	FName NewGamepadName = GamepadName;
	if (bInGamepad)
	{
		const auto* Common = UCommonInputSubsystem::Get(GetLocalPlayer());
		NewGamepadName = Common ? Common->GetCurrentGamepadName() : NAME_None;
		if (const auto* Devices = UInputDeviceSubsystem::Get())
		{
			const auto Hardware = Devices->GetMostRecentlyUsedHardwareDevice(GetLocalPlayer()->GetPlatformUserId());
			const FString Identifier = Hardware.HardwareDeviceIdentifier.ToString();
			if (Identifier.Contains(TEXT("DualSense")) || Identifier.Contains(TEXT("DualShock")))
			{
				NewGamepadName = Identifier.Contains(TEXT("DualSense")) ? FName(TEXT("PS5")) : FName(TEXT("PS4"));
			}
		}
	}
	if (bGamepad == bInGamepad && GamepadName == NewGamepadName) return;
	bGamepad = bInGamepad;
	GamepadName = NewGamepadName;
	OnChanged.Broadcast();
}
