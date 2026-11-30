#pragma once

#include "Containers/Ticker.h"
#include "GameFramework/ForceFeedbackEffect.h"
#include "KnightCombatHaptics.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SCompoundWidget.h"

class SDockTab;

class SKnightCombatHaptics : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKnightCombatHaptics) : _EditingProfile(nullptr) {}
		SLATE_ARGUMENT(UKnightHapticProfile*, EditingProfile)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);
	virtual ~SKnightCombatHaptics() override;
	void AttachTab(const TSharedRef<SDockTab>& Tab);
	void StopPreview();
	bool CanCloseTab();

private:
	friend class FKnightCombatHapticsEditorWorkflow;
	TSharedRef<SWidget> BuildTable();
	TSharedRef<SWidget> BuildCell(EKnightHapticEvent Event);
	TSharedRef<SWidget> BuildInspector();
	TSharedRef<SWidget> NumberField(const TCHAR* Label, float FKnightHapticSettings::* Field, float Minimum, float Maximum, const TCHAR* HoldLabel = nullptr, float SliderMaximum = 2.f);
	void Select(EKnightHapticEvent Event);
	FReply Preview(EKnightHapticEvent Event);
	bool TickPreview(float DeltaSeconds);
	bool Load();
	bool Save();
	bool IsDirty() const;
	const FKnightHapticSettings& Current() const;

	TStrongObjectPtr<UKnightHapticProfile> Profile;
	TWeakObjectPtr<UKnightHapticProfile> EditingProfile;
	TArray<FKnightHapticSettings> Baseline;
	TArray<FKnightHapticSettings> Draft;
	EKnightHapticEvent Selected = EKnightHapticEvent::Light1H1;
	float ChargeAlpha = 1.0f;
	FText SaveStatus;
	FText PreviewStatus;
	TWeakPtr<SDockTab> OwnerTab;
	TStrongObjectPtr<UForceFeedbackEffect> PreviewEffect;
	TUniquePtr<FActiveForceFeedbackEffect> Playback;
	FInputDeviceId PreviewDevice = INPUTDEVICEID_NONE;
	int32 PreviewController = INDEX_NONE;
	double StartedAt = 0.0;
	FTSTicker::FDelegateHandle Ticker;
};
