#include "Widgets/knightSettingDropdownList.h"

#include "Engine/LocalPlayer.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/KnightMenuHints.h"
#include "Input/knightInputGlyph.h"
#include "Input/knightInputPromptDevice.h"
#include "Menu/UI/KnightHoloSurface.h"
#include "Kismet/GameplayStatics.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/knightSettingRow.h"

#define LOCTEXT_NAMESPACE "knightUI"

namespace
{
	const FLinearColor PanelFill = KnightHolo::Col(KnightHolo::Glass, .99f);
	const FLinearColor PanelStroke(KnightHolo::Line);
	const FLinearColor LineIdle(KnightHolo::Reason);
	const FLinearColor LineActive(KnightHolo::Ink);
	const FLinearColor CursorFill = KnightHolo::Col(KnightHolo::Line, .22f);
	const FLinearColor CheckInk(KnightHolo::Accent);
	const FLinearColor HintInk = KnightHolo::Col(KnightHolo::Reason, .9f);
	constexpr float PadX = 14.f;
	constexpr float PadY = 6.f;
	constexpr float CheckWidth = 26.f;
	constexpr float Gap = 4.f;

	void Box(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FSlateRect& Rect, const FLinearColor& Color)
	{
		FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(FVector2f(Rect.GetSize()), FSlateLayoutTransform(FVector2f(Rect.GetTopLeft()))),
			FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")), ESlateDrawEffect::None, Color);
	}

	void Frame(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FSlateRect& R, const FLinearColor& Color)
	{
		TArray<FVector2f> Points = { FVector2f(R.Left, R.Top), FVector2f(R.Right, R.Top), FVector2f(R.Right, R.Bottom), FVector2f(R.Left, R.Bottom), FVector2f(R.Left, R.Top) };
		FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, Color, true, 1.f);
	}
}

void UknightSettingDropdownList::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);
	SetVisibility(ESlateVisibility::Collapsed);
}

void UknightSettingDropdownList::Open(UknightSettingRow* InRow, const FSlateRect& AnchorAbsolute, const FSlateFontInfo& InFont)
{
	if (!InRow) return;
	const FKnightSettingItem& Item = InRow->GetItem();
	Labels.Reset();
	for (int32 Index = 0; Index < Item.Options.Num(); ++Index)
		Labels.Add(Item.OptionLabels.IsValidIndex(Index) ? Item.OptionLabels[Index] : FText::AsCultureInvariant(Item.Options[Index]));
	if (Labels.Num() == 0) return;
	Row = InRow;
	Anchor = AnchorAbsolute;
	Font = InFont;
	HintFont = InFont;
	HintFont.Size = FMath::Max(12, InFont.Size - 6);
	Current = Item.Options.IndexOfByKey(Item.Value);
	// Opens on the current value, scrolled so it shows.
	Cursor = FMath::Max(0, Current);
	Top = 0;
	ScrollIntoView();
	SetVisibility(ESlateVisibility::Visible);
	SetFocus();
}

void UknightSettingDropdownList::Close(bool bConfirm)
{
	UknightSettingRow* const Target = Row.Get();
	Row.Reset();
	SetVisibility(ESlateVisibility::Collapsed);
	if (!Target) return;
	Target->SetFocus();
	if (bConfirm && Cursor != Current) Target->PickOption(Cursor);
}

void UknightSettingDropdownList::MoveCursor(int32 Delta)
{
	const int32 Next = FMath::Clamp(Cursor + Delta, 0, Labels.Num() - 1);
	if (Next == Cursor) return;
	Cursor = Next;
	ScrollIntoView();
	if (MoveSound) UGameplayStatics::PlaySound2D(this, MoveSound);
}

void UknightSettingDropdownList::ScrollIntoView()
{
	const int32 Lines = FMath::Min(VisibleLines, Labels.Num());
	if (Cursor < Top) Top = Cursor;
	if (Cursor >= Top + Lines) Top = Cursor - Lines + 1;
	Top = FMath::Clamp(Top, 0, FMath::Max(0, Labels.Num() - Lines));
}

FText UknightSettingDropdownList::MakeHint() const
{
	const ULocalPlayer* const Player = GetOwningLocalPlayer();
	const auto* const Device = Player ? Player->GetSubsystem<UknightInputPromptDevice>() : nullptr;
	if (Device && Device->ShouldShowGamepad())
	{
		const FName Pad = Device->GetGamepadName();
		return FText::Format(LOCTEXT("DropdownHintPad", "{0} 선택   {1} 취소   {2}/{3} 페이지"),
			UknightInputGlyph::GetKeyLabel(EKeys::Gamepad_FaceButton_Bottom, Pad), UknightInputGlyph::GetKeyLabel(EKeys::Gamepad_FaceButton_Right, Pad),
			UknightInputGlyph::GetKeyLabel(EKeys::Gamepad_LeftShoulder, Pad), UknightInputGlyph::GetKeyLabel(EKeys::Gamepad_RightShoulder, Pad));
	}
	return LOCTEXT("DropdownHintKey", "Enter 선택   Esc 취소");
}

UknightSettingDropdownList::FLayout UknightSettingDropdownList::ComputeLayout(const FGeometry& Geometry) const
{
	FLayout Layout;
	if (!IsOpen() || !FSlateApplication::IsInitialized()) return Layout;
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	float TextWidth = 0.f;
	for (const FText& Label : Labels) TextWidth = FMath::Max(TextWidth, static_cast<float>(Measure->Measure(Label, Font).X));
	const float HintWidth = static_cast<float>(Measure->Measure(MakeHint(), HintFont).X);
	Layout.LineHeight = static_cast<float>(Measure->GetMaxCharacterHeight(Font)) + 12.f;
	const float HintHeight = static_cast<float>(Measure->GetMaxCharacterHeight(HintFont)) + 10.f;
	const int32 Lines = FMath::Min(VisibleLines, Labels.Num());
	const FVector2D Size = Geometry.GetLocalSize();
	const FVector2D AnchorTopLeft = Geometry.AbsoluteToLocal(Anchor.GetTopLeft());
	const FVector2D AnchorBottomRight = Geometry.AbsoluteToLocal(Anchor.GetBottomRight());
	const float Width = FMath::Min(static_cast<float>(Size.X) - 32.f,
		FMath::Max3(static_cast<float>(AnchorBottomRight.X - AnchorTopLeft.X), TextWidth + CheckWidth + PadX * 2.f, HintWidth + PadX * 2.f));
	const float Height = PadY * 2.f + Lines * Layout.LineHeight + HintHeight;
	// Below the row; above it when the bottom of the screen has no room.
	float PanelTop = static_cast<float>(AnchorBottomRight.Y) + Gap;
	if (PanelTop + Height > Size.Y - 16.f) PanelTop = static_cast<float>(AnchorTopLeft.Y) - Gap - Height;
	PanelTop = FMath::Clamp(PanelTop, 16.f, FMath::Max(16.f, static_cast<float>(Size.Y) - 16.f - Height));
	const float PanelLeft = FMath::Clamp(static_cast<float>(AnchorBottomRight.X) - Width, 16.f, FMath::Max(16.f, static_cast<float>(Size.X) - 16.f - Width));
	Layout.Panel = FSlateRect(PanelLeft, PanelTop, PanelLeft + Width, PanelTop + Height);
	Layout.ListTop = PanelTop + PadY;
	Layout.HintTop = Layout.ListTop + Lines * Layout.LineHeight;
	Layout.bValid = true;
	return Layout;
}

int32 UknightSettingDropdownList::HitLine(const FGeometry& Geometry, const FVector2D& Local) const
{
	const FLayout Layout = ComputeLayout(Geometry);
	if (!Layout.bValid || Local.X < Layout.Panel.Left || Local.X > Layout.Panel.Right || Local.Y < Layout.ListTop || Local.Y >= Layout.HintTop) return INDEX_NONE;
	const int32 Index = Top + FMath::FloorToInt((Local.Y - Layout.ListTop) / Layout.LineHeight);
	return Labels.IsValidIndex(Index) ? Index : INDEX_NONE;
}

int32 UknightSettingDropdownList::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	LayerId = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	const FLayout Layout = ComputeLayout(AllottedGeometry);
	if (!Layout.bValid) return LayerId;
	const float Opacity = InWidgetStyle.GetColorAndOpacityTint().A;
	auto Fade = [Opacity](FLinearColor Color) { Color.A *= Opacity; return Color; };
	const FSlateRect& P = Layout.Panel;
	Box(OutDrawElements, ++LayerId, AllottedGeometry, P, Fade(PanelFill));
	Frame(OutDrawElements, ++LayerId, AllottedGeometry, P, Fade(PanelStroke));

	const int32 Lines = FMath::Min(VisibleLines, Labels.Num());
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	for (int32 Line = 0; Line < Lines; ++Line)
	{
		const int32 Index = Top + Line;
		const float Y = Layout.ListTop + Line * Layout.LineHeight;
		const FSlateRect LineRect(P.Left + 2.f, Y, P.Right - 2.f, Y + Layout.LineHeight);
		if (Index == Cursor)
		{
			Box(OutDrawElements, LayerId + 1, AllottedGeometry, LineRect, Fade(CursorFill));
			Box(OutDrawElements, LayerId + 2, AllottedGeometry, FSlateRect(LineRect.Left, Y, LineRect.Left + 3.f, LineRect.Bottom), Fade(CheckInk));
		}
		if (Index == Current)
		{
			// Check mark for the value the setting has now.
			const float CX = P.Left + PadX + 8.f, CY = Y + Layout.LineHeight * .5f;
			TArray<FVector2f> Check = { FVector2f(CX - 6.f, CY), FVector2f(CX - 2.f, CY + 4.f), FVector2f(CX + 6.f, CY - 5.f) };
			FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 2, AllottedGeometry.ToPaintGeometry(), Check, ESlateDrawEffect::None, Fade(CheckInk), true, 2.f);
		}
		const FVector2D TextSize = Measure->Measure(Labels[Index], Font);
		FSlateDrawElement::MakeText(OutDrawElements, LayerId + 2,
			AllottedGeometry.ToPaintGeometry(FVector2f(TextSize), FSlateLayoutTransform(FVector2f(P.Left + PadX + CheckWidth, Y + (Layout.LineHeight - TextSize.Y) * .5f))),
			Labels[Index], Font, ESlateDrawEffect::None, Fade(Index == Cursor ? LineActive : LineIdle));
	}
	// Scroll bar when there are more options than lines.
	if (Labels.Num() > Lines)
	{
		const float TrackTop = Layout.ListTop + 2.f, TrackHeight = Lines * Layout.LineHeight - 4.f;
		const float ThumbHeight = FMath::Max(18.f, TrackHeight * Lines / Labels.Num());
		const float ThumbTop = TrackTop + (TrackHeight - ThumbHeight) * Top / FMath::Max(1, Labels.Num() - Lines);
		Box(OutDrawElements, LayerId + 1, AllottedGeometry, FSlateRect(P.Right - 5.f, TrackTop, P.Right - 3.f, TrackTop + TrackHeight), Fade(FLinearColor(1, 1, 1, .08f)));
		Box(OutDrawElements, LayerId + 2, AllottedGeometry, FSlateRect(P.Right - 6.f, ThumbTop, P.Right - 2.f, ThumbTop + ThumbHeight), Fade(PanelStroke));
	}
	LayerId += 3;
	const FText Hint = MakeHint();
	const FVector2D HintSize = Measure->Measure(Hint, HintFont);
	TArray<FVector2f> Rule = { FVector2f(P.Left + 8.f, Layout.HintTop + 1.f), FVector2f(P.Right - 8.f, Layout.HintTop + 1.f) };
	FSlateDrawElement::MakeLines(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), Rule, ESlateDrawEffect::None, Fade(FLinearColor(1, 1, 1, .1f)), true, 1.f);
	FSlateDrawElement::MakeText(OutDrawElements, LayerId,
		AllottedGeometry.ToPaintGeometry(FVector2f(HintSize), FSlateLayoutTransform(FVector2f(P.Right - PadX - HintSize.X, Layout.HintTop + 5.f))),
		Hint, HintFont, ESlateDrawEffect::None, Fade(HintInk));
	return LayerId;
}

FReply UknightSettingDropdownList::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (!IsOpen()) return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
	const FKey Key = InKeyEvent.GetKey();
	const int32 Page = FMath::Min(VisibleLines, Labels.Num());
	if (KnightMenuHints::Back.Matches(Key) || Key == KnightMenuHints::Pause.Gamepad)
	{
		if (!InKeyEvent.IsRepeat()) Close(false);
	}
	else if (KnightMenuHints::Confirm.Matches(Key) || Key == EKeys::SpaceBar)
	{
		if (!InKeyEvent.IsRepeat()) Close(true);
	}
	else if (Key == EKeys::PageUp || Key == EKeys::Gamepad_LeftShoulder) MoveCursor(-Page);
	else if (Key == EKeys::PageDown || Key == EKeys::Gamepad_RightShoulder) MoveCursor(Page);
	else if (Key == EKeys::Home) MoveCursor(-Labels.Num());
	else if (Key == EKeys::End) MoveCursor(Labels.Num());
	else if (Key == EKeys::Up || Key == EKeys::Down || Key == EKeys::Gamepad_DPad_Up || Key == EKeys::Gamepad_DPad_Down)
	{
		// Handled here too (with OS key repeat), so the cursor never depends on the navigation config.
		MoveCursor(Key == EKeys::Up || Key == EKeys::Gamepad_DPad_Up ? -1 : 1);
	}
	// Everything else (tab switches, shortcuts, left/right) waits until the list is closed.
	return FReply::Handled();
}

FNavigationReply UknightSettingDropdownList::NativeOnNavigation(const FGeometry& MyGeometry, const FNavigationEvent& InNavigationEvent, const FNavigationReply& InDefaultReply)
{
	if (!IsOpen()) return Super::NativeOnNavigation(MyGeometry, InNavigationEvent, InDefaultReply);
	// The left stick arrives as navigation (with its own repeat); the D-pad and arrows were already used as keys.
	if (InNavigationEvent.GetNavigationGenesis() == ENavigationGenesis::Controller)
	{
		if (InNavigationEvent.GetNavigationType() == EUINavigation::Up) MoveCursor(-1);
		if (InNavigationEvent.GetNavigationType() == EUINavigation::Down) MoveCursor(1);
	}
	return FNavigationReply::Stop();
}

FReply UknightSettingDropdownList::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (!IsOpen()) return FReply::Unhandled();
	const FVector2D Local = InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());
	const int32 Index = HitLine(InGeometry, Local);
	const FLayout Layout = ComputeLayout(InGeometry);
	if (Index != INDEX_NONE && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		Cursor = Index;
		Close(true);
	}
	else if (!Layout.Panel.ContainsPoint(Local)) Close(false);
	return FReply::Handled();
}

FReply UknightSettingDropdownList::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (!IsOpen()) return FReply::Unhandled();
	const int32 Index = HitLine(InGeometry, InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition()));
	if (Index != INDEX_NONE && Index != Cursor)
	{
		Cursor = Index;
		if (MoveSound) UGameplayStatics::PlaySound2D(this, MoveSound);
	}
	return FReply::Handled();
}

FReply UknightSettingDropdownList::NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (!IsOpen()) return FReply::Unhandled();
	const int32 Lines = FMath::Min(VisibleLines, Labels.Num());
	Top = FMath::Clamp(Top - FMath::RoundToInt(FMath::Sign(InMouseEvent.GetWheelDelta())), 0, FMath::Max(0, Labels.Num() - Lines));
	const int32 Index = HitLine(InGeometry, InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition()));
	if (Index != INDEX_NONE) Cursor = Index;
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
