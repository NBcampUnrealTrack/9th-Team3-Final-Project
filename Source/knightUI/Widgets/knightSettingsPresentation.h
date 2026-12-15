#pragma once
#include "CoreMinimal.h"
#include "CommonButtonBase.h"
#include "Components/Widget.h"
#include "knightSettingsPresentation.generated.h"

/** Settings owns its static state layer. CommonUI retains focus, input and sounds. */
UCLASS()
class KNIGHTUI_API UknightSettingsButtonStyle : public UCommonButtonStyle
{
	GENERATED_BODY()
public:
	UknightSettingsButtonStyle();
};

/** Non-interactive vector layers for the settings console. All dimensions are logical Slate units. */
UCLASS()
class KNIGHTUI_API UknightSettingsArt : public UWidget
{
	GENERATED_BODY()

public:
	enum class ELayer : uint8 { Field, Icon, Instrument, Selection, ScrollEdge };
	static constexpr float ScrollFadeHeight = 36.f;
	struct FDisplay
	{
		ELayer Layer = ELayer::Field;
		int32 Category = 0;
		bool bSelected = false;
		bool bLanguage = false;
		float Level = .5f;
		float Reveal = 1.f;
		float Seconds = 0.f;
	};
	static UknightSettingsArt* Make(UObject* Outer, ELayer Layer, int32 Category = 0);
	void SetSelected(bool bSelected);
	void Show(int32 Category, bool bLanguage, float Level, float Reveal, float Seconds);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	TSharedPtr<FDisplay> Display = MakeShared<FDisplay>();
};
