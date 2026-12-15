#include "Menu/UI/KnightHoloButtonStyle.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "CommonTextBlock.h"
#include "Menu/UI/KnightHoloSurface.h"

UKnightHoloButtonStyle::UKnightHoloButtonStyle()
{
	using namespace KnightHolo;
	bSingleMaterial = false;
	NormalBase = FSlateRoundedBoxBrush(Col(Glass, .86f), 0.f, Col(Line, .55f), 1.f);
	NormalHovered = FSlateRoundedBoxBrush(FLinearColor(Col(Glass, .9f)) + Col(Accent, .07f), 0.f, Col(Accent, .95f), 1.f);
	NormalPressed = FSlateRoundedBoxBrush(FLinearColor(Col(Glass, .9f)) + Col(Accent, .14f), 0.f, Col(Accent, 1.f), 1.f);
	SelectedBase = NormalHovered;
	SelectedHovered = NormalHovered;
	SelectedPressed = NormalPressed;
	Disabled = FSlateRoundedBoxBrush(Col(Glass, .7f), 0.f, Col(Line, .22f), 1.f);
}

UKnightHoloBackButtonStyle::UKnightHoloBackButtonStyle()
{
	// The back chip decor inside the button draws every state; the style brushes stay empty.
	const FSlateRoundedBoxBrush None(FLinearColor::Transparent, 0.f, FLinearColor::Transparent, 0.f);
	NormalBase = NormalHovered = NormalPressed = None;
	SelectedBase = SelectedHovered = SelectedPressed = None;
	Disabled = None;
}

void UKnightHoloButtonStyle::Apply(UCommonButtonBase* Button, TSubclassOf<UKnightHoloButtonStyle> StyleClass)
{
	if (!Button) return;
	if (!StyleClass) StyleClass = StaticClass();
	UKnightHoloButtonStyle* const Defaults = StyleClass->GetDefaultObject<UKnightHoloButtonStyle>();
	const UCommonButtonStyle* const Previous = Button->GetStyleCDO();
	// Borrow the text styles and sounds once; every button of this style class shares its class default.
	if (Previous && !Previous->IsA<UKnightHoloButtonStyle>() && !Defaults->NormalTextStyle)
	{
		Defaults->NormalTextStyle = Previous->NormalTextStyle;
		Defaults->NormalHoveredTextStyle = Previous->NormalHoveredTextStyle;
		Defaults->SelectedTextStyle = Previous->SelectedTextStyle;
		Defaults->SelectedHoveredTextStyle = Previous->SelectedHoveredTextStyle;
		Defaults->DisabledTextStyle = Previous->DisabledTextStyle;
		Defaults->ButtonPadding = Previous->ButtonPadding;
		Defaults->CustomPadding = Previous->CustomPadding;
		Defaults->PressedSlateSound = Previous->PressedSlateSound;
		Defaults->ClickedSlateSound = Previous->ClickedSlateSound;
		Defaults->HoveredSlateSound = Previous->HoveredSlateSound;
	}
	Button->SetStyle(StyleClass);
}
