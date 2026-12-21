#if WITH_DEV_AUTOMATION_TESTS

#include "KnightSDLGamepadDevice.h"
#include "GameFramework/InputDeviceSubsystem.h"
#include "GenericPlatform/GenericApplicationMessageHandler.h"
#include "GenericPlatform/IInputInterface.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
THIRD_PARTY_INCLUDES_START
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_init.h>
THIRD_PARTY_INCLUDES_END

namespace KnightSDLGamepadTests
{
	class FRecordingHandler final : public FGenericApplicationMessageHandler
	{
	public:
		bool OnControllerButtonPressed(FName Key, FPlatformUserId User, FInputDeviceId Device, bool bRepeat) override
		{
			if (!bRepeat)
			{
				Pressed.Add(Key);
				LastUser = User;
				LastDevice = Device;
			}
			return true;
		}

		bool OnControllerButtonReleased(FName Key, FPlatformUserId, FInputDeviceId, bool) override
		{
			Released.Add(Key);
			return true;
		}

		bool OnControllerAnalog(FName Key, FPlatformUserId, FInputDeviceId, float Value) override
		{
			Axes.Add(Key, Value);
			return true;
		}

		TSet<FName> Pressed;
		TSet<FName> Released;
		TMap<FName, float> Axes;
		FPlatformUserId LastUser = PLATFORMUSERID_NONE;
		FInputDeviceId LastDevice = INPUTDEVICEID_NONE;
	};

	struct FRumbleCapture
	{
		Uint16 Low = 0;
		Uint16 High = 0;

		static bool SDLCALL Receive(void* UserData, Uint16 Low, Uint16 High)
		{
			FRumbleCapture& Capture = *static_cast<FRumbleCapture*>(UserData);
			Capture.Low = Low;
			Capture.High = High;
			return true;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKnightSDLGamepadVirtualRoutingTest, "Knight.Input.SDLGamepad.VirtualRouting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FKnightSDLGamepadVirtualRoutingTest::RunTest(const FString& Parameters)
{
	using namespace KnightSDLGamepadTests;
	if (!FParse::Param(FCommandLine::Get(), TEXT("unattended")) || !UInputDeviceSubsystem::Get())
	{
		AddWarning(TEXT("Skipped virtual gamepad routing. Run in an unattended client or editor with the input device subsystem."));
		return true;
	}
	if (!TestTrue(TEXT("SDL gamepad subsystem initialized"), SDL_InitSubSystem(SDL_INIT_GAMEPAD))) return false;
	ON_SCOPE_EXIT { SDL_QuitSubSystem(SDL_INIT_GAMEPAD); };

	int ExistingCount = 0;
	SDL_JoystickID* Existing = SDL_GetGamepads(&ExistingCount);
	if (!TestNotNull(TEXT("SDL enumerated gamepads"), Existing)) return false;
	SDL_free(Existing);
	if (ExistingCount != 0)
	{
		AddWarning(TEXT("Skipped virtual gamepad routing because another SDL gamepad is connected. Run in an isolated process."));
		return true;
	}

	const TSharedRef<FRecordingHandler> Handler = MakeShared<FRecordingHandler>();
	FKnightSDLGamepadDevice Device(Handler);
	auto Poll = [&Device]()
	{
		Device.Tick(1.f / 60.f);
		Device.SendControllerEvents();
	};
	struct FModel { const char* Name; Uint16 Vendor; Uint16 Product; };
	const FModel Models[] = {
		{"DualShock 4", 0x054c, 0x05c4},
		{"DualShock 4 v2", 0x054c, 0x09cc},
		{"DualSense", 0x054c, 0x0ce6},
		{"Switch Pro", 0x057e, 0x2009}
	};
	for (const FModel& Model : Models)
	{
		AddInfo(FString::Printf(TEXT("Testing SDL virtual %hs (%04x:%04x)"), Model.Name, Model.Vendor, Model.Product));
		FRumbleCapture Capture;
		SDL_VirtualJoystickDesc Desc;
		SDL_INIT_INTERFACE(&Desc);
		Desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
		Desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
		Desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
		Desc.vendor_id = Model.Vendor;
		Desc.product_id = Model.Product;
		Desc.name = Model.Name;
		Desc.userdata = &Capture;
		Desc.Rumble = &FRumbleCapture::Receive;
		const SDL_JoystickID Id = SDL_AttachVirtualJoystick(&Desc);
		if (!TestTrue(TEXT("SDL attached virtual device"), Id != 0)) return false;
		ON_SCOPE_EXIT
		{
			if (SDL_IsJoystickVirtual(Id)) SDL_DetachVirtualJoystick(Id);
			Poll();
		};
		SDL_Joystick* Joystick = SDL_OpenJoystick(Id);
		if (!TestNotNull(TEXT("Virtual joystick opened"), Joystick)) return false;
		ON_SCOPE_EXIT { SDL_CloseJoystick(Joystick); };

		const double Deadline = FPlatformTime::Seconds() + 3.0;
		while (!Device.IsGamepadAttached() && FPlatformTime::Seconds() < Deadline)
		{
			Poll();
			if (!Device.IsGamepadAttached()) FPlatformProcess::SleepNoStats(0.01f);
		}
		if (!TestTrue(TEXT("Plugin discovered virtual pad"), Device.IsGamepadAttached())) return false;
		Handler->Axes.Reset();
		Handler->Pressed.Reset();
		Handler->Released.Reset();
		TestTrue(TEXT("Set physical south button"), SDL_SetJoystickVirtualButton(Joystick, SDL_GAMEPAD_BUTTON_SOUTH, true));
		TestTrue(TEXT("Set left stick up"), SDL_SetJoystickVirtualAxis(Joystick, SDL_GAMEPAD_AXIS_LEFTY, -32768));
		TestTrue(TEXT("Press LT"), SDL_SetJoystickVirtualAxis(Joystick, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 32767));
		Poll();
		if (!TestTrue(TEXT("UE received bottom face button"), Handler->Pressed.Contains(FGamepadKeyNames::FaceButtonBottom))) return false;
		TestTrue(TEXT("UE received LT press"), Handler->Pressed.Contains(FGamepadKeyNames::LeftTriggerThreshold));
		TestTrue(TEXT("Unreal up is positive"), Handler->Axes.FindRef(FGamepadKeyNames::LeftAnalogY) > 0.99f);
		TestTrue(TEXT("LT analog reached full scale"), Handler->Axes.FindRef(FGamepadKeyNames::LeftTriggerAnalog) > 0.99f);

		IPlatformInputDeviceMapper& Mapper = IPlatformInputDeviceMapper::Get();
		int32 Controller = INDEX_NONE;
		if (!TestTrue(TEXT("UE mapped pressed device to its controller"), Mapper.RemapUserAndDeviceToControllerId(Handler->LastUser, Controller, Handler->LastDevice))) return false;
		const FInputDeviceId EditorRoute = UInputDeviceSubsystem::Get()->GetLatestDeviceOfType(Handler->LastUser, EHardwareDevicePrimaryType::Gamepad);
		TestTrue(TEXT("Combat preview resolves same connected pad"), EditorRoute == Handler->LastDevice);
		TestTrue(TEXT("UE device supports force feedback"), Device.SupportsForceFeedback(Controller));

		int CurrentCount = 0;
		SDL_JoystickID* Current = SDL_GetGamepads(&CurrentCount);
		const bool bOnlyTestDevice = Current && CurrentCount == 1 && Current[0] == Id && SDL_IsJoystickVirtual(Id);
		SDL_free(Current);
		if (!TestTrue(TEXT("Isolated virtual rumble target"), bOnlyTestDevice)) return false;
		FForceFeedbackValues Values;
		Values.LeftLarge = 1.f;
		Values.RightSmall = 0.5f;
		Device.SetChannelValues(Controller + 1, Values);
		TestTrue(TEXT("Another player's effect leaves this pad still"), Capture.Low == 0 && Capture.High == 0);
		Device.SetChannelValues(Controller, Values);
		Poll();
		TestEqual(TEXT("SDL low-frequency motor"), static_cast<int32>(Capture.Low), 65535);
		TestTrue(TEXT("SDL high-frequency motor"), Capture.High >= 32767 && Capture.High <= 32768);
		Device.SetChannelValues(Controller, FForceFeedbackValues());
		Poll();
		TestTrue(TEXT("Both motors stop"), Capture.Low == 0 && Capture.High == 0);

		TestTrue(TEXT("Unplug virtual pad while South and LT are held"), SDL_DetachVirtualJoystick(Id));
		Poll();
		TestFalse(TEXT("Unplug removed pad from attached devices"), Device.IsGamepadAttached());
		TestTrue(TEXT("Unplug releases bottom face button"), Handler->Released.Contains(FGamepadKeyNames::FaceButtonBottom));
		TestTrue(TEXT("Unplug releases LT"), Handler->Released.Contains(FGamepadKeyNames::LeftTriggerThreshold));
		TestEqual(TEXT("Unplug returns left stick to neutral"), Handler->Axes.FindRef(FGamepadKeyNames::LeftAnalogY), 0.f);
	}
	return true;
}

#endif
