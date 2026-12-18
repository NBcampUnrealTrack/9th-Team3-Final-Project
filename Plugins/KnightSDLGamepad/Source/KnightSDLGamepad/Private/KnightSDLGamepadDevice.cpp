#include "KnightSDLGamepadDevice.h"

#include "GameFramework/InputDeviceSubsystem.h"
#include "GenericPlatform/IInputInterface.h"
#include "GenericPlatform/InputDeviceRegistry.h"
#include "HAL/PlatformTime.h"
#include "Misc/ConfigCacheIni.h"

THIRD_PARTY_INCLUDES_START
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
THIRD_PARTY_INCLUDES_END

DEFINE_LOG_CATEGORY_STATIC(LogKnightSDLGamepad, Log, All);

namespace
{
	struct FButtonBinding
	{
		SDL_GamepadButton Button;
		const FName& Key;
	};

	const FButtonBinding Buttons[] = {
		{SDL_GAMEPAD_BUTTON_SOUTH, FGamepadKeyNames::FaceButtonBottom},
		{SDL_GAMEPAD_BUTTON_EAST, FGamepadKeyNames::FaceButtonRight},
		{SDL_GAMEPAD_BUTTON_WEST, FGamepadKeyNames::FaceButtonLeft},
		{SDL_GAMEPAD_BUTTON_NORTH, FGamepadKeyNames::FaceButtonTop},
		{SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, FGamepadKeyNames::LeftShoulder},
		{SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, FGamepadKeyNames::RightShoulder},
		{SDL_GAMEPAD_BUTTON_BACK, FGamepadKeyNames::SpecialLeft},
		{SDL_GAMEPAD_BUTTON_START, FGamepadKeyNames::SpecialRight},
		{SDL_GAMEPAD_BUTTON_LEFT_STICK, FGamepadKeyNames::LeftThumb},
		{SDL_GAMEPAD_BUTTON_RIGHT_STICK, FGamepadKeyNames::RightThumb},
		{SDL_GAMEPAD_BUTTON_DPAD_UP, FGamepadKeyNames::DPadUp},
		{SDL_GAMEPAD_BUTTON_DPAD_DOWN, FGamepadKeyNames::DPadDown},
		{SDL_GAMEPAD_BUTTON_DPAD_LEFT, FGamepadKeyNames::DPadLeft},
		{SDL_GAMEPAD_BUTTON_DPAD_RIGHT, FGamepadKeyNames::DPadRight},
	};

	// UE's Windows backend uses these thresholds for repeat and digital stick/trigger keys.
	constexpr float LeftStickThreshold = 7849.f / 32767.f;
	constexpr float RightStickThreshold = 8689.f / 32767.f;
	constexpr float TriggerThreshold = 30.f / 255.f;
	struct FAxisBinding
	{
		SDL_GamepadAxis Axis;
		const FName& AnalogKey;
		float Sign;
		float Threshold;
		const FName* NegativeKey;
		const FName& PositiveKey;
	};

	const FAxisBinding Axes[] = {
		{SDL_GAMEPAD_AXIS_LEFTX, FGamepadKeyNames::LeftAnalogX, 1.f, LeftStickThreshold, &FGamepadKeyNames::LeftStickLeft, FGamepadKeyNames::LeftStickRight},
		{SDL_GAMEPAD_AXIS_LEFTY, FGamepadKeyNames::LeftAnalogY, -1.f, LeftStickThreshold, &FGamepadKeyNames::LeftStickDown, FGamepadKeyNames::LeftStickUp},
		{SDL_GAMEPAD_AXIS_RIGHTX, FGamepadKeyNames::RightAnalogX, 1.f, RightStickThreshold, &FGamepadKeyNames::RightStickLeft, FGamepadKeyNames::RightStickRight},
		{SDL_GAMEPAD_AXIS_RIGHTY, FGamepadKeyNames::RightAnalogY, -1.f, RightStickThreshold, &FGamepadKeyNames::RightStickDown, FGamepadKeyNames::RightStickUp},
		{SDL_GAMEPAD_AXIS_LEFT_TRIGGER, FGamepadKeyNames::LeftTriggerAnalog, 1.f, TriggerThreshold, nullptr, FGamepadKeyNames::LeftTriggerThreshold},
		{SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, FGamepadKeyNames::RightTriggerAnalog, 1.f, TriggerThreshold, nullptr, FGamepadKeyNames::RightTriggerThreshold},
	};

	FName GetHardwareIdentifier(SDL_JoystickID Instance)
	{
		const uint16 Vendor = SDL_GetGamepadVendorForID(Instance);
		const uint16 Product = SDL_GetGamepadProductForID(Instance);
		if (Vendor == 0x054c && (Product == 0x05c4 || Product == 0x09cc))
		{
			return TEXT("DualShock4");
		}
		if (Vendor == 0x054c && (Product == 0x0ce6 || Product == 0x0df2))
		{
			return TEXT("DualSense");
		}
		if (Vendor == 0x057e && Product == 0x2009)
		{
			return TEXT("SwitchPro");
		}
		return NAME_None;
	}
}

struct FKnightSDLGamepadDevice::FPad
{
	SDL_Gamepad* Handle = nullptr;
	SDL_JoystickID Instance = 0;
	FPlatformUserId User = PLATFORMUSERID_NONE;
	FInputDeviceId Device = INPUTDEVICEID_NONE;
	float AxisValues[UE_ARRAY_COUNT(Axes)]{};
	struct FButtonState
	{
		bool bDown = false;
		double NextRepeat = 0.0;
	};
	FButtonState ButtonStates[UE_ARRAY_COUNT(Buttons) + 2 * UE_ARRAY_COUNT(Axes)]{};
	bool bCanRumble = false;
	bool bRumbleErrorLogged = false;
	FForceFeedbackValues Feedback;
	uint16 SentLow = 0;
	uint16 SentHigh = 0;
	double NextRumbleRefresh = 0.0;

	void SetRumble(const FForceFeedbackValues& Values)
	{
		Feedback = Values;
		if (!bCanRumble) return;

		const auto ToMotorValue = [](float A, float B)
		{
			return static_cast<uint16>(FMath::RoundToInt(FMath::Clamp(FMath::Max(A, B), 0.f, 1.f) * 65535.f));
		};
		const uint16 Low = ToMotorValue(Values.LeftLarge, Values.RightLarge);
		const uint16 High = ToMotorValue(Values.LeftSmall, Values.RightSmall);
		const bool bPlaying = Low != 0 || High != 0;
		const double Now = FPlatformTime::Seconds();
		if (Low == SentLow && High == SentHigh && (!bPlaying || Now < NextRumbleRefresh)) return;

		// UE refreshes its force feedback while playing. Bound the final command if those updates stop.
		if (SDL_RumbleGamepad(Handle, Low, High, bPlaying ? 250 : 0))
		{
			if (Low != SentLow || High != SentHigh)
			{
				UE_LOG(LogKnightSDLGamepad, VeryVerbose, TEXT("Device %d rumble low=%u high=%u"), Device.GetId(), Low, High);
			}
			SentLow = Low;
			SentHigh = High;
			NextRumbleRefresh = Now + 0.1;
			bRumbleErrorLogged = false;
		}
		else if (!bRumbleErrorLogged)
		{
			UE_LOG(LogKnightSDLGamepad, Warning, TEXT("Rumble failed on device %d: %s"), Device.GetId(), UTF8_TO_TCHAR(SDL_GetError()));
			bRumbleErrorLogged = true;
		}
	}
};

FKnightSDLGamepadDevice::FKnightSDLGamepadDevice(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler)
	: MessageHandler(InMessageHandler)
{
	bOwnsJoystickEvents = SDL_WasInit(SDL_INIT_JOYSTICK) == 0;
	if (bOwnsJoystickEvents)
	{
		// Unreal owns the Windows message loop and already provides its own XInput driver.
		SDL_SetHint(SDL_HINT_JOYSTICK_RAWINPUT, "0");
		SDL_SetHint(SDL_HINT_XINPUT_ENABLED, "0");
		SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_XBOX, "0");
		SDL_SetHint(SDL_HINT_JOYSTICK_ENHANCED_REPORTS, "auto");
	}
	bInitialized = SDL_InitSubSystem(SDL_INIT_GAMEPAD);
	if (!bInitialized)
	{
		UE_LOG(LogKnightSDLGamepad, Error, TEXT("SDL gamepad initialization failed: %s"), UTF8_TO_TCHAR(SDL_GetError()));
		return;
	}
	UE_LOG(LogKnightSDLGamepad, Log, TEXT("SDL gamepad input initialized."));
	GConfig->GetFloat(TEXT("/Script/Engine.InputSettings"), TEXT("InitialButtonRepeatDelay"), InitialRepeatDelay, GInputIni);
	GConfig->GetFloat(TEXT("/Script/Engine.InputSettings"), TEXT("ButtonRepeatDelay"), RepeatDelay, GInputIni);
}

FKnightSDLGamepadDevice::~FKnightSDLGamepadDevice()
{
	for (const auto& Pad : Pads)
	{
		if (Pad->Handle) Disconnect(*Pad);
		FInputDeviceRegistry::RemoveDevice(Pad->Device);
	}
	if (bInitialized) SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
}

void FKnightSDLGamepadDevice::Tick(float DeltaTime)
{
	if (!bInitialized) return;
	SDL_UpdateGamepads();
	for (const auto& Pad : Pads)
	{
		if (Pad->Handle && !SDL_GamepadConnected(Pad->Handle))
		{
			Disconnect(*Pad);
		}
	}

	const double Now = FPlatformTime::Seconds();
	if (Now >= NextDiscoveryTime || (bOwnsJoystickEvents && SDL_HasEvent(SDL_EVENT_GAMEPAD_ADDED)))
	{
		DiscoverPads();
		NextDiscoveryTime = Now + 0.5;
	}
	if (bOwnsJoystickEvents)
	{
		// We poll SDL state directly. Leave events from other SDL subsystems untouched.
		SDL_FlushEvents(SDL_EVENT_JOYSTICK_AXIS_MOTION, SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED);
	}
}

void FKnightSDLGamepadDevice::DiscoverPads()
{
	int Count = 0;
	SDL_JoystickID* Instances = SDL_GetGamepads(&Count);
	if (!Instances) return;
	auto& Mapper = IPlatformInputDeviceMapper::Get();
	for (int Index = 0; Index < Count; ++Index)
	{
		const SDL_JoystickID Instance = Instances[Index];
		if (Pads.ContainsByPredicate([Instance](const auto& Pad) { return Pad->Instance == Instance; })) continue;
		const FName Identifier = GetHardwareIdentifier(Instance);
		if (Identifier.IsNone()) continue;
		SDL_Gamepad* Handle = SDL_OpenGamepad(Instance);
		if (!Handle) continue;
		if (SDL_GetGamepadSteamHandle(Handle) != 0)
		{
			SDL_CloseGamepad(Handle);
			continue;
		}

		const FPlatformUserId User = Mapper.GetPlatformUserForNewlyConnectedDevice();
		// Keep the same logical UE device when the player reconnects or swaps SDL pads.
		auto* Available = Pads.FindByPredicate([User](const auto& Pad) { return !Pad->Handle && Pad->User == User; });
		FPad& Pad = Available ? **Available : *Pads.Add_GetRef(MakeUnique<FPad>());
		if (!Pad.Device.IsValid()) Pad.Device = Mapper.AllocateNewInputDeviceId();
		Pad.User = User;
		Pad.Handle = Handle;
		Pad.Instance = Instance;
		Pad.bCanRumble = SDL_GetBooleanProperty(SDL_GetGamepadProperties(Handle), SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false);

		Mapper.Internal_MapInputDeviceToUser(Pad.Device, User, EInputDeviceConnectionState::Connected);
		FInputDeviceDescriptor Descriptor;
		Descriptor.HardwareDeviceHandle = Pad.Device;
		Descriptor.InputDeviceName = TEXT("KnightSDLGamepad");
		Descriptor.HardwareDeviceIdentifier = Identifier;
		FInputDeviceRegistry::RegisterDevice(Descriptor);
		UE_LOG(LogKnightSDLGamepad, Log, TEXT("Connected %s (%04x:%04x), user %d, device %d, rumble %s"),
			*Identifier.ToString(), SDL_GetGamepadVendor(Handle), SDL_GetGamepadProduct(Handle), User.GetInternalId(),
			Pad.Device.GetId(), Pad.bCanRumble ? TEXT("supported") : TEXT("unavailable"));
	}
	SDL_free(Instances);
}

void FKnightSDLGamepadDevice::Disconnect(FPad& Pad)
{
	if (Pad.User.IsValid() && !IsEngineExitRequested()) DispatchInput(Pad, true);
	if (SDL_GamepadConnected(Pad.Handle)) Pad.SetRumble(FForceFeedbackValues());
	SDL_CloseGamepad(Pad.Handle);
	auto& Mapper = IPlatformInputDeviceMapper::Get();
	Mapper.Internal_MapInputDeviceToUser(Pad.Device, Mapper.GetUserForUnpairedInputDevices(), EInputDeviceConnectionState::Disconnected);
	UE_LOG(LogKnightSDLGamepad, Log, TEXT("Disconnected device %d"), Pad.Device.GetId());
	const FInputDeviceId Device = Pad.Device;
	const FPlatformUserId User = Pad.User;
	Pad = FPad();
	Pad.Device = Device;
	Pad.User = User;
}

void FKnightSDLGamepadDevice::SendControllerEvents()
{
	for (const auto& Pad : Pads)
	{
		if (!Pad->Handle) continue;
		const FPlatformUserId User = IPlatformInputDeviceMapper::Get().GetUserForInputDevice(Pad->Device);
		if (Pad->User != User)
		{
			if (Pad->User.IsValid()) DispatchInput(*Pad, true);
			Pad->SetRumble(FForceFeedbackValues());
			Pad->User = User;
		}
		if (Pad->User.IsValid()) DispatchInput(*Pad, false);
	}
}

void FKnightSDLGamepadDevice::DispatchInput(FPad& Pad, bool bReleaseAll)
{
	const double Now = FPlatformTime::Seconds();
	int32 ButtonIndex = 0;
	const auto SendButton = [&](const FName& Key, bool bDown)
	{
		auto& State = Pad.ButtonStates[ButtonIndex++];
		if (bDown != State.bDown)
		{
			State.bDown = bDown;
			UE_LOG(LogKnightSDLGamepad, VeryVerbose, TEXT("Device %d %s %s"), Pad.Device.GetId(), *Key.ToString(),
				bDown ? TEXT("pressed") : TEXT("released"));
			if (bDown)
			{
				MessageHandler->OnControllerButtonPressed(Key, Pad.User, Pad.Device, false);
				State.NextRepeat = Now + InitialRepeatDelay;
			}
			else
			{
				MessageHandler->OnControllerButtonReleased(Key, Pad.User, Pad.Device, false);
			}
		}
		else if (bDown && Now >= State.NextRepeat)
		{
			MessageHandler->OnControllerButtonPressed(Key, Pad.User, Pad.Device, true);
			State.NextRepeat = Now + RepeatDelay;
		}
	};

	for (const FButtonBinding& Binding : Buttons)
	{
		SendButton(Binding.Key, !bReleaseAll && SDL_GetGamepadButton(Pad.Handle, Binding.Button));
	}
	for (int32 AxisIndex = 0; AxisIndex < UE_ARRAY_COUNT(Axes); ++AxisIndex)
	{
		const FAxisBinding& Binding = Axes[AxisIndex];
		const int16 Raw = bReleaseAll ? 0 : SDL_GetGamepadAxis(Pad.Handle, Binding.Axis);
		const float Value = Binding.Sign * Raw / (Raw < 0 ? 32768.f : 32767.f);
		if (Value != Pad.AxisValues[AxisIndex] || FMath::Abs(Value) > Binding.Threshold)
		{
			MessageHandler->OnControllerAnalog(Binding.AnalogKey, Pad.User, Pad.Device, Value);
			Pad.AxisValues[AxisIndex] = Value;
		}
		if (Binding.NegativeKey) SendButton(*Binding.NegativeKey, Value < -Binding.Threshold);
		SendButton(Binding.PositiveKey, Value > Binding.Threshold);
	}
}

void FKnightSDLGamepadDevice::SetMessageHandler(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler)
{
	MessageHandler = InMessageHandler;
}

FKnightSDLGamepadDevice::FPad* FKnightSDLGamepadDevice::FindRumbleTarget(int32 ControllerId)
{
	if (ControllerId < 0 || Pads.IsEmpty()) return nullptr;
	auto& Mapper = IPlatformInputDeviceMapper::Get();
	const FPlatformUserId User = Mapper.GetPlatformUserForUserIndex(ControllerId);
	const auto* Subsystem = UInputDeviceSubsystem::Get();
	const FInputDeviceId Latest = Subsystem ? Subsystem->GetLatestDeviceOfType(User, EHardwareDevicePrimaryType::Gamepad) : INPUTDEVICEID_NONE;
	const bool bHasLatest = Latest.IsValid() && Mapper.GetUserForInputDevice(Latest) == User &&
		Mapper.GetInputDeviceConnectionState(Latest) == EInputDeviceConnectionState::Connected;
	for (const auto& Pad : Pads)
	{
		if (Pad->Handle && Mapper.GetUserForInputDevice(Pad->Device) == User && (!bHasLatest || Latest == Pad->Device)) return Pad.Get();
	}
	return nullptr;
}

void FKnightSDLGamepadDevice::SetChannelValue(int32 ControllerId, FForceFeedbackChannelType ChannelType, float Value)
{
	FPad* Target = FindRumbleTarget(ControllerId);
	if (!Target) return;
	FForceFeedbackValues Values = Target->Feedback;
	switch (ChannelType)
	{
	case FForceFeedbackChannelType::LEFT_LARGE: Values.LeftLarge = Value; break;
	case FForceFeedbackChannelType::RIGHT_LARGE: Values.RightLarge = Value; break;
	case FForceFeedbackChannelType::LEFT_SMALL: Values.LeftSmall = Value; break;
	case FForceFeedbackChannelType::RIGHT_SMALL: Values.RightSmall = Value; break;
	}
	SetChannelValues(ControllerId, Values);
}

void FKnightSDLGamepadDevice::SetChannelValues(int32 ControllerId, const FForceFeedbackValues& Values)
{
	if (ControllerId < 0 || Pads.IsEmpty()) return;
	FPad* Target = FindRumbleTarget(ControllerId);
	auto& Mapper = IPlatformInputDeviceMapper::Get();
	const FPlatformUserId User = Mapper.GetPlatformUserForUserIndex(ControllerId);
	for (const auto& Pad : Pads)
	{
		if (Pad->Handle && Mapper.GetUserForInputDevice(Pad->Device) == User)
		{
			Pad->SetRumble(Pad.Get() == Target ? Values : FForceFeedbackValues());
		}
	}
}

bool FKnightSDLGamepadDevice::SupportsForceFeedback(int32 ControllerId)
{
	const FPad* Pad = FindRumbleTarget(ControllerId);
	return Pad && Pad->bCanRumble;
}

bool FKnightSDLGamepadDevice::IsGamepadAttached() const
{
	return Pads.ContainsByPredicate([](const auto& Pad) { return Pad->Handle != nullptr; });
}
