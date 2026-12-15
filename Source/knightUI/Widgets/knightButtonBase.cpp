#include "Widgets/knightButtonBase.h"
#include "Menu/UI/KnightMaintenancePresentation.h"
#include "Menu/UI/KnightButtonFillExtension.h"

#include "CommonButtonBase.h"
#include "CommonTextBlock.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Image.h"
#include "Components/Border.h"
#include "Components/OverlaySlot.h"
#include "Components/HorizontalBoxSlot.h"
#include "Widgets/knightSettingsPresentation.h"
#include "Framework/Application/SlateApplication.h"
#include "Engine/LocalPlayer.h"
#include "Input/knightInputPromptDevice.h"
#include "Rendering/DrawElements.h"

void UknightButtonBase::ConfigureDisabledLabelColor(FLinearColor Color)
{
	DisabledLabelColor = Color;
	// The explicit ink already communicates disability; avoid double-dimming it.
	bApplyAlphaOnDisable = false;
	ApplyLabelStyle();
}

void UknightButtonBase::ConfigureSettingsButton(uint8 Kind)
{
	bSettingsPresentation=true; SettingsKind=Kind; bApplyAlphaOnDisable=false;
	HoverScale=PressedScale=1.f; bFocusOnHover=false; FocusedTextStyle=nullptr;
	SetIsSelectable(false); SetShouldSelectUponReceivingFocus(false);
	SetStyle(UknightSettingsButtonStyle::StaticClass()); SetMinDimensions(0,0); RefreshTargets();
}

void UknightButtonBase::SetSettingsSelected(bool bInSelected)
{
	bSettingsSelected=bInSelected; RefreshSettingsVisual();
}

void UknightButtonBase::SetSettingsOutlineOpacity(float Alpha)
{
	SettingsOutlineOpacity=FMath::Clamp(Alpha,0.f,1.f); RefreshSettingsVisual();
}

void UknightButtonBase::RefreshSettingsVisual()
{
	if (!bSettingsPresentation || !WidgetTree) return;
	const bool Hot=GetIsEnabled() && (IsHovered() || bFocusedVisual);
	const FLinearColor Ink(GetIsEnabled() ? (Hot || bSettingsSelected ? FColor(242,248,252) : FColor(189,208,220)) : FColor(220,231,239));
	for (const FName Name : {FName("Txt_Label"),FName("Txt_Value")})
		if (auto* Label=Cast<UCommonTextBlock>(WidgetTree->FindWidget(Name)))
		{
			Label->SetStyle(nullptr);
			Label->SetColorAndOpacity(SettingsKind==1 && bSettingsSelected ? FLinearColor(FColor(81,210,241)) : Ink);
		}
	if (auto* State=Cast<UBorder>(WidgetTree->FindWidget(TEXT("Border_State"))))
	{
		FSlateBrush Brush; Brush.DrawAs=ESlateBrushDrawType::RoundedBox;
		Brush.TintColor=FLinearColor(FColor(29,61,81)).CopyWithNewOpacity(SettingsKind==0 ? (bSettingsSelected?.64f:Hot?.2f:0.f) : 0.f);
		const FLinearColor Edge(FColor(Hot ? 104 : 73,Hot ? 202 : 125,Hot ? 234 : 153));
		Brush.OutlineSettings=FSlateBrushOutlineSettings(FVector4(0),FSlateColor(Edge.CopyWithNewOpacity(SettingsKind==2 ? (GetIsEnabled()?1.f:.48f)*SettingsOutlineOpacity : 0.f)),SettingsKind==2?1.f:0.f);
		Brush.OutlineSettings.RoundingType=ESlateBrushRoundingType::FixedRadius;
		State->SetBrush(Brush);
		State->SetBrushColor(FLinearColor::White);
	}
	if (UWidget* Accent=WidgetTree->FindWidget(TEXT("Img_Accent")))
		Accent->SetVisibility(bSettingsSelected ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
}

void UknightButtonBase::ConfigureOperationMapButton(bool bInSelectable)
{
	bOperationMapPresentation = true;
	bTriggerClickedAfterSelection = true;
	SetShouldSelectUponReceivingFocus(false);
	SetIsSelectable(bInSelectable);
	SetIsToggleable(false);
	SetIsInteractableWhenSelected(true);
	bFocusOnHover = false;
	HoverScale = PressedScale = 1.f;
	FocusedTextStyle = nullptr;
	if (const auto StyleClass = LoadClass<UCommonButtonStyle>(nullptr,
		TEXT("/Game/Knight/UI/Style/BS_Knight_OperationMap.BS_Knight_OperationMap_C"))) SetStyle(StyleClass);
	const auto Tint = [](UWidget* Widget)
	{
		if (auto* Image = Cast<UImage>(Widget)) Image->SetColorAndOpacity(FLinearColor(FColor(119, 197, 255)));
	};
	for (UWidget* Bracket : { Bracket_L.Get(), Bracket_R.Get() })
	{
		Tint(Bracket);
		if (auto* Nested = Cast<UUserWidget>(Bracket)) if (Nested->WidgetTree) Nested->WidgetTree->ForEachWidget(Tint);
	}
	RefreshTargets();
}

void UknightButtonBase::ConfigureHoloMenuItem()
{
	bHoloPresentation = true;
	HoverScale = PressedScale = 1.f;
	FocusedTextStyle = nullptr;
	for (UWidget* Bracket : { Bracket_L.Get(), Bracket_R.Get() })
		if (Bracket) Bracket->SetVisibility(ESlateVisibility::Collapsed);
	// The focus bar is gone, so drop the gap it left in front of the label.
	if (Txt_Label)
		if (auto* LabelSlot = Cast<UHorizontalBoxSlot>(Txt_Label->Slot)) LabelSlot->SetPadding(FMargin(0.f));
	SetRenderTransform(FWidgetTransform());
	RefreshTargets();
}

void UknightButtonBase::ConfigureMaintenanceButton(bool bInSelectable, bool bMainTab)
{
	bMaintenancePresentation = true;
	if (Txt_Label)
		if (auto* LabelSlot = Cast<UOverlaySlot>(Txt_Label->Slot))
		{
			// Short key buttons share this blueprint with wide actions.
			LabelSlot->SetPadding(FMargin(6.f, 0.f));
			LabelSlot->SetVerticalAlignment(VAlign_Center);
		}
	// CommonUI otherwise auto-selects AFTER the owner has cleared/toggled its selection.
	// Dispatch selection first, then let the screen be the final authority.
	bTriggerClickedAfterSelection = true;
	SetShouldSelectUponReceivingFocus(false);
	SetIsSelectable(bInSelectable);
	SetIsInteractableWhenSelected(true);
	FocusedTextStyle = nullptr;
	HoverScale = 1.f;
	PressedScale = 1.f;
	const TCHAR* Path = bMainTab
		? TEXT("/Game/Knight/UI/Style/BS_Knight_CraftingMainTab.BS_Knight_CraftingMainTab_C")
		: TEXT("/Game/Knight/UI/Style/BS_Knight_CraftingControl.BS_Knight_CraftingControl_C");
	if (const TSubclassOf<UCommonButtonStyle> StyleClass = LoadClass<UCommonButtonStyle>(nullptr, Path)) SetStyle(StyleClass);
	const auto TintFocusImage = [](UWidget* Widget)
	{
		if (UImage* Image = Cast<UImage>(Widget)) Image->SetColorAndOpacity(KnightMaintenancePresentation::Focus);
	};
	for (UWidget* Bracket : { Bracket_L.Get(), Bracket_R.Get() })
	{
		TintFocusImage(Bracket);
		// The shipped bracket is a nested WBP with three Images, not an Image itself.
		if (UUserWidget* Nested = Cast<UUserWidget>(Bracket))
			if (Nested->WidgetTree) Nested->WidgetTree->ForEachWidget(TintFocusImage);
	}
	RefreshTargets();
	ApplyLabelStyle();
}

void UknightButtonBase::SetButtonText(const FText& InText)
{
	ButtonText = InText;
	if (Txt_Label)
	{
		Txt_Label->SetText(ButtonText);
	}
}

void UknightButtonBase::SetLockedWithReason(bool bInLocked, const FText& InReason)
{
	LockReason = InReason;
	SetIsLocked(bInLocked);
	RefreshLockVisual();
	RefreshTargets();
}

void UknightButtonBase::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	OnLockClicked().AddUObject(this, &UknightButtonBase::HandleLockClicked);
}

void UknightButtonBase::NativePreConstruct()
{
	Super::NativePreConstruct();

	SetButtonText(ButtonText);
	CurrentScale = TargetScale = 1.f;
	BracketAlpha = TargetBracketAlpha = 0.f;
	ShakeTimeLeft = 0.f;
	bPressedVisual = bFocusedVisual = false;
	ApplyMotion();
	RefreshLockVisual();
	if (bSettingsPresentation) RefreshSettingsVisual();
}

void UknightButtonBase::NativeConstruct()
{
	Super::NativeConstruct();
	if (auto* Device = ULocalPlayer::GetSubsystem<UknightInputPromptDevice>(GetOwningLocalPlayer()))
		Device->OnChanged.AddWeakLambda(this, [this]()
		{
			if (HasAnyUserFocus() || HasFocusedDescendants()) InvalidateLayoutAndVolatility();
		});
}

int32 UknightButtonBase::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull,
	FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& PaintStyle, bool bEnabled) const
{
	Layer = Super::NativePaint(Args, Geometry, Cull, Out, Layer, PaintStyle, bEnabled);
	if (bHoloPresentation || !bEnabled || (!HasAnyUserFocus() && !HasFocusedDescendants())) return Layer;
	const auto* Device = ULocalPlayer::GetSubsystem<UknightInputPromptDevice>(GetOwningLocalPlayer());
	if (!Device || !Device->IsGamepad()) return Layer;

	const FVector2f Size = Geometry.GetLocalSize();
	const float X = Size.X - 2.f, Y = Size.Y - 2.f;
	if (X < 8.f || Y < 8.f) return Layer;
	const float Cut = FMath::Min(8.f, Y * .25f);
	// Match the clipped corners of the maintenance frames and leave the selected indicator visible inside.
	const TArray<FVector2f> Edge{{2.f, Cut+2.f}, {Cut+2.f, 2.f}, {X-Cut, 2.f}, {X, Cut+2.f},
		{X, Y-Cut}, {X-Cut, Y}, {Cut+2.f, Y}, {2.f, Y-Cut}, {2.f, Cut+2.f}};
	const FLinearColor Ink = bMaintenancePresentation ? FLinearColor(1.f,.67f,.25f) : FLinearColor(.53f,.89f,1.f);
	FSlateDrawElement::MakeLines(Out, ++Layer, Geometry.ToPaintGeometry(), Edge, ESlateDrawEffect::None,
		Ink * PaintStyle.GetColorAndOpacityTint(), true, 2.f);
	return Layer;
}

void UknightButtonBase::NativeDestruct()
{
	if (auto* Device = ULocalPlayer::GetSubsystem<UknightInputPromptDevice>(GetOwningLocalPlayer()))
		Device->OnChanged.RemoveAll(this);
	StopAnimating();
	Super::NativeDestruct();
}

void UknightButtonBase::NativeOnHovered()
{
	Super::NativeOnHovered();
	// Focus sits on the inner Slate button, so check descendants too.
	if (bFocusOnHover && GetIsEnabled() && !HasAnyUserFocus() && !HasFocusedDescendants())
	{
		SetFocus();
	}
	RefreshTargets();
}

void UknightButtonBase::NativeOnUnhovered()
{
	Super::NativeOnUnhovered();
	bPressedVisual = false;
	RefreshTargets();
}

void UknightButtonBase::NativeOnPressed()
{
	Super::NativeOnPressed();
	bPressedVisual = true;
	RefreshTargets();
}

void UknightButtonBase::NativeOnReleased()
{
	Super::NativeOnReleased();
	bPressedVisual = false;
	RefreshTargets();
}

void UknightButtonBase::NativeOnClicked()
{
	// CommonUI selects before routing the locked-click notification too. A locked slot is not a selected slot.
	if (bMaintenancePresentation && GetLocked()) ClearSelection();
	Super::NativeOnClicked();
}

void UknightButtonBase::NativeOnEnabled()
{
	Super::NativeOnEnabled();
	RefreshTargets();
}

void UknightButtonBase::NativeOnDisabled()
{
	Super::NativeOnDisabled();
	bPressedVisual = false;
	RefreshTargets();
}

void UknightButtonBase::NativeOnCurrentTextStyleChanged()
{
	Super::NativeOnCurrentTextStyleChanged();
	ApplyLabelStyle();
}

void UknightButtonBase::HandleFocusReceived()
{
	Super::HandleFocusReceived();
	bFocusedVisual = true;
	RefreshTargets();
	ApplyLabelStyle();
}

void UknightButtonBase::NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnAddedToFocusPath(InFocusEvent);
	if (bMaintenancePresentation && InFocusEvent.GetCause() == EFocusCause::Navigation)
		UKnightMaintenanceStateExtension::NavigationFocus(this);

	// The style plays the hover sound for the mouse only. Keyboard navigation gets the same sound here; focus set
	// by code (a screen opening) or by a click stays silent, so nothing plays twice.
	if (InFocusEvent.GetCause() != EFocusCause::Navigation || IsHovered())
	{
		return;
	}
	if (const UCommonButtonStyle* const ButtonStyle = GetStyleCDO())
	{
		const FSlateSound& Sound = GetLocked() && ButtonStyle->LockedHoveredSlateSound ? ButtonStyle->LockedHoveredSlateSound.Sound : ButtonStyle->HoveredSlateSound;
		FSlateApplication::Get().PlaySound(Sound);
	}
}

void UknightButtonBase::HandleFocusLost()
{
	Super::HandleFocusLost();
	bFocusedVisual = false;
	bPressedVisual = false;
	RefreshTargets();
	ApplyLabelStyle();
}

void UknightButtonBase::HandleLockClicked()
{
	if (bMaintenancePresentation || bHoloPresentation) return;
	ShakeTimeLeft = ShakeDuration;
	StartAnimating();
}

void UknightButtonBase::RefreshTargets()
{
	if (bSettingsPresentation)
	{
		StopAnimating(); CurrentScale=TargetScale=1.f;
		BracketAlpha=TargetBracketAlpha=ShakeTimeLeft=0.f;
		ApplyMotion(); RefreshSettingsVisual(); return;
	}
	if (bOperationMapPresentation)
	{
		StopAnimating();
		CurrentScale = TargetScale = 1.f;
		ShakeTimeLeft = 0.f;
		BracketAlpha = TargetBracketAlpha = GetIsEnabled() && !GetLocked() && (IsHovered() || bFocusedVisual) ? 1.f : 0.f;
		ApplyMotion();
		return;
	}
	if (bMaintenancePresentation || bHoloPresentation)
	{
		StopAnimating();
		CurrentScale = TargetScale = 1.f;
		BracketAlpha = TargetBracketAlpha = ShakeTimeLeft = 0.f;
		ApplyMotion();
		return; // Static outline/edge and label feedback are owned by the maintenance extension.
	}
	// Locked buttons still react to hover (cursor, tooltip) but never grow or open their brackets.
	const bool bInteractive = GetIsEnabled() && !GetLocked();
	const bool bHot = bInteractive && (IsHovered() || bFocusedVisual);

	const UKnightButtonFillExtension* Fill = GetExtension<UKnightButtonFillExtension>();
	const bool bFixedMenuLayout = Fill && Fill->IsEnabled();
	TargetScale = !bInteractive || bFixedMenuLayout ? 1.f : (bPressedVisual ? PressedScale : (bHot ? HoverScale : 1.f));
	TargetBracketAlpha = (bMaintenancePresentation ? bInteractive && bFocusedVisual : bHot) ? 1.f : 0.f;

	if (IsDesignTime())
	{
		CurrentScale = TargetScale;
		BracketAlpha = TargetBracketAlpha;
		ApplyMotion();
		return;
	}
	StartAnimating();
}

void UknightButtonBase::RefreshLockVisual()
{
	const bool bLockedNow = GetLocked();
	SetRenderOpacity(bLockedNow && !bMaintenancePresentation ? LockedOpacity : 1.f);
	SetCursor(bLockedNow ? EMouseCursor::SlashedCircle : EMouseCursor::Hand);
	SetToolTipText(bLockedNow ? LockReason : FText::GetEmpty());
	ApplyLabelStyle();
}

void UknightButtonBase::ApplyLabelStyle()
{
	if (bSettingsPresentation) { RefreshSettingsVisual(); return; }
	if (bHoloPresentation) return; // The lobby holo panel styles the label every frame.
	if (!Txt_Label)
	{
		return;
	}
	if (!GetIsEnabled() && DisabledLabelColor.IsSet())
	{
		Txt_Label->SetStyle(nullptr);
		Txt_Label->SetColorAndOpacity(FSlateColor(DisabledLabelColor.GetValue()));
	}
	else if (bMaintenancePresentation && GetLocked())
	{
		if (const TSubclassOf<UCommonTextStyle> StyleClass = GetCurrentTextStyleClass()) Txt_Label->SetStyle(StyleClass);
		Txt_Label->SetStyle(nullptr); // Keep this font, not a legacy blue locked-text style.
		Txt_Label->SetColorAndOpacity(FSlateColor(KnightMaintenancePresentation::Muted));
	}
	else if (GetLocked() && LockedTextStyle)
	{
		Txt_Label->SetStyle(LockedTextStyle);
	}
	else if (bFocusedVisual && FocusedTextStyle && GetIsEnabled())
	{
		Txt_Label->SetStyle(FocusedTextStyle);
	}
	else if (const TSubclassOf<UCommonTextStyle> StyleClass = GetCurrentTextStyleClass())
	{
		Txt_Label->SetStyle(StyleClass);
	}
}

void UknightButtonBase::StartAnimating()
{
	// Runs only while something is moving, so idle buttons cost nothing per frame. Core ticker keeps running while
	// the game is paused, which is when most menus are open.
	if (!MotionTicker.IsValid())
	{
		MotionTicker = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateWeakLambda(this, [this](float DeltaTime) { return TickMotion(DeltaTime); }));
	}
}

void UknightButtonBase::StopAnimating()
{
	if (MotionTicker.IsValid())
	{
		FTSTicker::RemoveTicker(MotionTicker);
		MotionTicker.Reset();
	}
}

bool UknightButtonBase::TickMotion(float DeltaTime)
{
	DeltaTime = FMath::Min(DeltaTime, 0.05f);

	CurrentScale = FMath::FInterpTo(CurrentScale, TargetScale, DeltaTime, ScaleInterpSpeed);
	BracketAlpha = FMath::FInterpTo(BracketAlpha, TargetBracketAlpha, DeltaTime, BracketInterpSpeed);
	ShakeTimeLeft = FMath::Max(0.f, ShakeTimeLeft - DeltaTime);

	const bool bSettled = FMath::IsNearlyEqual(CurrentScale, TargetScale, 0.001f)
		&& FMath::IsNearlyEqual(BracketAlpha, TargetBracketAlpha, 0.01f)
		&& ShakeTimeLeft <= 0.f;
	if (bSettled)
	{
		CurrentScale = TargetScale;
		BracketAlpha = TargetBracketAlpha;
	}

	ApplyMotion();

	if (bSettled)
	{
		MotionTicker.Reset();
		return false;
	}
	return true;
}

void UknightButtonBase::ApplyMotion()
{
	float ShakeOffset = 0.f;
	if (ShakeTimeLeft > 0.f && ShakeDuration > 0.f)
	{
		const float Progress = 1.f - ShakeTimeLeft / ShakeDuration;
		// Two full swings that fade out.
		ShakeOffset = FMath::Sin(Progress * UE_TWO_PI * 2.f) * ShakeAmplitude * (1.f - Progress);
	}

	if (!bHoloPresentation) // The holo panel writes the perspective transform straight to the Slate widget.
	{
		FWidgetTransform Transform;
		Transform.Scale = FVector2D(CurrentScale);
		Transform.Translation = FVector2D(ShakeOffset, 0.f);
		SetRenderTransform(Transform);
	}

	const float BracketScaleY = FMath::Lerp(BracketClosedScale, 1.f, BracketAlpha);
	if (Bracket_L)
	{
		Bracket_L->SetRenderOpacity(BracketAlpha);
		Bracket_L->SetRenderScale(FVector2D(1.f, BracketScaleY));
	}
	if (Bracket_R)
	{
		// The right bracket is the left one mirrored.
		Bracket_R->SetRenderOpacity(BracketAlpha);
		Bracket_R->SetRenderScale(FVector2D(-1.f, BracketScaleY));
	}
}
