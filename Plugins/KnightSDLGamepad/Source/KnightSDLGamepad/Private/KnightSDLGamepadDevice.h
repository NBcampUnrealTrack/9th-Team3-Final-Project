#pragma once

#include "IInputDevice.h"

class FKnightSDLGamepadDevice final : public IInputDevice
{
public:
	explicit FKnightSDLGamepadDevice(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler);
	virtual ~FKnightSDLGamepadDevice() override;

	virtual void Tick(float DeltaTime) override;
	virtual void SendControllerEvents() override;
	virtual void SetMessageHandler(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler) override;
	virtual bool Exec(UWorld*, const TCHAR*, FOutputDevice&) override { return false; }
	virtual void SetChannelValue(int32 ControllerId, FForceFeedbackChannelType ChannelType, float Value) override;
	virtual void SetChannelValues(int32 ControllerId, const FForceFeedbackValues& Values) override;
	virtual bool SupportsForceFeedback(int32 ControllerId) override;
	virtual bool IsGamepadAttached() const override;

private:
	struct FPad;
	void DiscoverPads();
	void Disconnect(FPad& Pad);
	void DispatchInput(FPad& Pad, bool bReleaseAll);
	FPad* FindRumbleTarget(int32 ControllerId);

	TSharedRef<FGenericApplicationMessageHandler> MessageHandler;
	TArray<TUniquePtr<FPad>> Pads;
	float InitialRepeatDelay = 0.2f;
	float RepeatDelay = 0.1f;
	double NextDiscoveryTime = 0.0;
	bool bInitialized = false;
	bool bOwnsJoystickEvents = false;
};
