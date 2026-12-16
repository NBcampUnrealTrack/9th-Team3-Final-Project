#include "Menu/UI/KnightMaintenanceWidget.h"
#include "Menu/UI/KnightMaintenancePresentation.h"
#include "CommonTextBlock.h"
#include "Menu/UI/KnightMaintenanceEntryWidget.h"
#include "Menu/UI/KnightEquipmentPreviewWidget.h"
#include "Menu/UI/KnightMaintenanceProjection.h"
#include "Menu/KnightMaintenanceCameraRig.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "EngineUtils.h"
#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "Components/Border.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Menu/UI/KnightMaintenanceShortcuts.h"
#include "Menu/UI/KnightMaintenanceStateExtension.h"
#include "Menu/UI/KnightHoloButtonStyle.h"
#include "Input/knightInputGlyph.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/WidgetSwitcher.h"
#include "Blueprint/SlateBlueprintLibrary.h"
#include "Components/ContentWidget.h"
#include "GameFramework/Character.h"
#include "Engine/Texture2D.h"
#include "Item/knightItemDefinitions.h"
#include "System/knightGameplayTags.h"

namespace
{
	constexpr float DetailTransitionDuration = .235f;
	constexpr float DetailStartingOpacity = .42f;

	void RemoveFlatFrame(UBorder* Border)
	{
		if (!Border) return;
		FSlateBrush Brush; Brush.DrawAs = ESlateBrushDrawType::NoDrawType;
		Border->SetBrush(Brush);
	}

}

/**
 * Restyle a maintenance action as the hangar's chip: the back chip's glass and frame, its keycap in front of the
 * label. The bound button keeps its clicks, lock and sounds; SetButtonLabel also writes ActionChipLabel.
 */
void KnightMaintenancePresentation::MakeActionChip(UCommonButtonBase* Button, const KnightMenuHints::FShortcut* Shortcut)
{
	UUserWidget* const Widget = Cast<UUserWidget>(Button);
	UTextBlock* const OldLabel = Widget ? Cast<UTextBlock>(Widget->GetWidgetFromName(TEXT("Txt_Label"))) : nullptr;
	UOverlay* Layers = Widget ? Cast<UOverlay>(Widget->GetWidgetFromName(TEXT("Overlay_Root"))) : nullptr;
	if (!Layers && OldLabel && OldLabel->GetParent()) Layers = Cast<UOverlay>(OldLabel->GetParent()->GetParent());
	if (!Layers || !OldLabel || !Widget->WidgetTree) return;
	// Keep the action's text styles and sounds: the chip style takes them from the first button it styles.
	UKnightHoloActionChipStyle* const ChipStyle = GetMutableDefault<UKnightHoloActionChipStyle>();
	if (const UCommonButtonStyle* const Previous = Button->GetStyleCDO(); Previous && !ChipStyle->PressedSlateSound.GetResourceObject())
	{
		ChipStyle->NormalTextStyle = Previous->NormalTextStyle;
		ChipStyle->NormalHoveredTextStyle = Previous->NormalHoveredTextStyle;
		ChipStyle->SelectedTextStyle = Previous->SelectedTextStyle;
		ChipStyle->SelectedHoveredTextStyle = Previous->SelectedHoveredTextStyle;
		ChipStyle->DisabledTextStyle = Previous->DisabledTextStyle;
		ChipStyle->PressedSlateSound = Previous->PressedSlateSound;
		ChipStyle->ClickedSlateSound = Previous->ClickedSlateSound;
		ChipStyle->HoveredSlateSound = Previous->HoveredSlateSound;
	}
	Button->SetStyle(UKnightHoloActionChipStyle::StaticClass());
	// The chip draws focus and hover itself; only the keyboard corners of the maintenance frame stay.
	UKnightMaintenanceStateExtension::SetTab(Button);
	OldLabel->SetVisibility(ESlateVisibility::Collapsed);

	using namespace KnightHolo;
	UKnightHoloDecor* const Chip = UKnightHoloDecor::Make(Widget->WidgetTree, EKnightHoloDecor::ActionChip, Col(Line, 1.f));
	Chip->Edit().Watch = Button;
	Chip->Edit().Accent = FLinearColor(Accent);
	Chip->Edit().Fill = FLinearColor(Glass);
	if (UOverlaySlot* const ChipSlot = Cast<UOverlaySlot>(Layers->InsertChildAt(0, Chip)))
	{
		ChipSlot->SetHorizontalAlignment(HAlign_Fill);
		ChipSlot->SetVerticalAlignment(VAlign_Fill);
	}
	UHorizontalBox* const Content = Widget->WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ActionChipContent"));
	Content->SetVisibility(ESlateVisibility::HitTestInvisible);
	UOverlaySlot* const ContentSlot = Layers->AddChildToOverlay(Content);
	ContentSlot->SetHorizontalAlignment(HAlign_Center);
	ContentSlot->SetVerticalAlignment(VAlign_Center);
	ContentSlot->SetPadding(FMargin(16.f, 9.f, 18.f, 9.f));
	if (Shortcut)
	{
		UknightInputGlyph* const Keycap = Widget->WidgetTree->ConstructWidget<UknightInputGlyph>(UknightInputGlyph::StaticClass(), TEXT("ActionChipKeycap"));
		Keycap->SetHoloLook(true);
		Keycap->SetShortcut(Shortcut->Keyboard, Shortcut->Gamepad);
		UHorizontalBoxSlot* const KeycapSlot = Content->AddChildToHorizontalBox(Keycap);
		KeycapSlot->SetVerticalAlignment(VAlign_Center);
		KeycapSlot->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
	}
	UTextBlock* const Label = Widget->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ActionChipLabel"));
	// The button's own text, not Txt_Label: before the button's first construct the label still holds the template's.
	FText Text = OldLabel->GetText();
	if (const FTextProperty* const Property = FindFProperty<FTextProperty>(Button->GetClass(), TEXT("ButtonText")))
	{
		const FText& Own = Property->GetPropertyValue_InContainer(Button);
		if (!Own.IsEmpty()) Text = Own;
	}
	Label->SetText(Text);
	Label->SetFont(FKnightHoloSurface::MakeFont(TEXT("Bold"), 17, 60));
	Label->SetColorAndOpacity(FSlateColor(Col(Ink, .92f)));
	Content->AddChildToHorizontalBox(Label)->SetVerticalAlignment(VAlign_Center);
}

void KnightMaintenancePresentation::MakeTriggerChip(UCommonButtonBase* Button, int32 FontSize)
{
	UUserWidget* const Widget = Cast<UUserWidget>(Button);
	if (!Widget) return;
	using namespace KnightHolo;
	if (UTextBlock* const Label = Cast<UTextBlock>(Widget->GetWidgetFromName(TEXT("ActionChipLabel"))))
	{
		Label->SetFont(FKnightHoloSurface::MakeFont(TEXT("Bold"), FontSize, FontSize * 6));
		Label->SetColorAndOpacity(FSlateColor(Col(Ink, 1.f)));
	}
	if (UWidget* const Content = Widget->GetWidgetFromName(TEXT("ActionChipContent")))
		if (UOverlaySlot* const ContentSlot = Cast<UOverlaySlot>(Content->Slot))
			ContentSlot->SetPadding(FMargin(26.f, 0.f, 30.f, 0.f));   // centred in whatever height the caller gives
	// Lit glass: the trigger reads as live even before the cursor or focus reaches it.
	if (Widget->WidgetTree)
		Widget->WidgetTree->ForEachWidget([](UWidget* Child)
		{
			if (UKnightHoloDecor* const Chip = Cast<UKnightHoloDecor>(Child); Chip && Chip->Edit().Mode == EKnightHoloDecor::ActionChip)
				Chip->Edit().Fill = FLinearColor(FColor(20, 74, 108));
		});
}

void UKnightMaintenanceWidget::StartDetailTransition()
{
	if (IsTransitionActive() || HasOpenDialog()) return;
	ResetDetailTransition();
	if (Destination == EKnightMaintenanceDestination::Crafting && (Category == 0 || Category == 2))
		InspectionAge = 0.f;
	const auto Add = [this](UWidget* Widget)
	{
		if (!Widget) return;
		const float Opacity = Widget->GetRenderOpacity();
		DetailTransitionWidgets.Emplace(Widget, Opacity);
		Widget->SetRenderOpacity(Opacity * DetailStartingOpacity);
		if (Widget == CraftingPreviewFrame) Widget->SetRenderScale(FVector2D(.90f));
	};
	switch (Category)
	{
	case 0:
	case 2:
		Add(WidgetTree ? WidgetTree->FindWidget(TEXT("Row_Detail")) : nullptr);
		Add(Txt_Bonus);
		Add(GetWidgetFromName(TEXT("CraftingModifiers")));
		Add(Switcher_Info);
		Add(CraftingPreviewFrame);
		break;
	case 1:
		Add(EnhancementWeaponImage);
		Add(EnhancementLevels);
		Add(UpgradeAttack);
		Add(EnhancementIncrease);
		break;
	case 3:
		Add(SocketDetailTitle);
		Add(SocketDetailDescription);
		Add(SocketEffectsText);
		break;
	}
}

void UKnightMaintenanceWidget::TickDetailTransition(float DeltaTime)
{
	if (DetailTransitionWidgets.IsEmpty()) return;
	DetailTransitionElapsed += DeltaTime;
	if (DetailTransitionElapsed >= DetailTransitionDuration)
	{
		ResetDetailTransition();
		return;
	}
	const float Opacity = FMath::InterpEaseOut(DetailStartingOpacity, 1.f,
		DetailTransitionElapsed / DetailTransitionDuration, 3.f);
	for (const auto& Entry : DetailTransitionWidgets)
		if (UWidget* Widget = Entry.Key.Get())
		{
			Widget->SetRenderOpacity(Entry.Value * Opacity);
			if (Widget == CraftingPreviewFrame) Widget->SetRenderScale(FVector2D(1.f - (1.f - Opacity) * .17f));
		}
}

void UKnightMaintenanceWidget::ResetDetailTransition()
{
	for (const auto& Entry : DetailTransitionWidgets)
		if (UWidget* Widget = Entry.Key.Get())
		{
			Widget->SetRenderOpacity(Entry.Value);
			if (Widget == CraftingPreviewFrame) Widget->SetRenderScale(FVector2D(1.f));
		}
	DetailTransitionWidgets.Reset();
	DetailTransitionElapsed = 0.f;
}

// Project the hangar model only during a part change. Use its actual socket, not
// a fixed screen-space reticle; the camera can still be moving between close-ups.
void UKnightMaintenanceWidget::TickInspection(const FGeometry& Geometry, float DeltaSeconds)
{
	if (!Inspection) return;
	const FGameplayTag Target = Category == 0 && SelectedPart ? SelectedPart->SlotTag
		: Category == 2 ? SelectedEquipmentSlot : FGameplayTag();
	if (IsTransitionActive() || HasOpenDialog() || !Target.IsValid() || !RightGlass)
		InspectionAge = 2.f;
	InspectionAge = FMath::Min(2.f, InspectionAge + DeltaSeconds);
	if (InspectionAge >= 1.55f)
	{
		if (Inspection->IsVisible()) Inspection->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	if (!InspectionRig.IsValid() && GetWorld())
	{
		for (TActorIterator<AKnightMaintenanceCameraRig> It(GetWorld()); It; ++It)
		{
			InspectionRig = *It;
			break;
		}
	}
	auto Project = [this, Target, &Geometry](FVector2D& Position)
	{
		const AKnightMaintenanceCameraRig* Rig = InspectionRig.Get();
		const APlayerController* PC = GetOwningPlayer();
		if (!PC || !Rig || !IsValid(Rig->FocusActor)) return false;
		// The body itself: with parts on, the first skeletal component can be a part mesh in its own pose elsewhere.
		const ACharacter* const Knight = Cast<ACharacter>(Rig->FocusActor);
		const USkeletalMeshComponent* Body = Knight ? Knight->GetMesh() : nullptr;
		if (!Body) Body = Rig->FocusActor->FindComponentByClass<USkeletalMeshComponent>();
		const auto* Shot = Rig->Shots.FindByPredicate([Target](const FKnightMaintenanceShot& S) { return S.Slot == Target; });
		if (!Body || !Shot) return false;
		const FName Socket = Target == knightGameplayTags::Equipment_Slot_Weapon ? FName(TEXT("weapon_back")) : Shot->Bone;
		if (!Body->DoesSocketExist(Socket)) return false;
		// The head joint pivots at the neck. Lift the open ring toward the visor.
		const float Visor = Target == knightGameplayTags::Equipment_Slot_Head ? 26.f : 0.f;
		const FVector WorldPoint = Body->GetSocketLocation(Socket) + FVector(0.f, 0.f, Shot->HeightOffset + Visor);
		FVector2D Pixel, Absolute;
		// Whole-viewport pixels: the hangar camera keeps 16:9, so in a wider window its view sits inset
		// and viewport-relative pixels would land that inset to the left.
		if (!PC->ProjectWorldLocationToScreen(WorldPoint, Pixel, false)) return false;
		USlateBlueprintLibrary::ScreenToWidgetAbsolute(this, Pixel, Absolute, false);
		Position = Geometry.AbsoluteToLocal(Absolute);
		return true;
	};
	FVector2D Joint;
	const FGeometry& Panel = RightGlass->GetCachedGeometry();
	// The inner edge of the tilted glass, where it is drawn rather than where its flat rectangle lies.
	const FVector2D Tip = Geometry.AbsoluteToLocal(Panel.LocalToAbsolute(FVector2D(RightGlass->GetSurface().Project(FVector2f(0.f, 89.f)))));
	if (!Project(Joint) || Joint.X < Geometry.GetLocalSize().X * .32 || Joint.X > Tip.X - 130.f
		|| Joint.Y < 52.f || Joint.Y > Geometry.GetLocalSize().Y - 52.f)
	{
		Inspection->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	const float Opacity = FMath::SmoothStep(0.f, .22f, InspectionAge)
		* (1.f - FMath::SmoothStep(.85f, 1.55f, InspectionAge));
	Inspection->Locate(FVector2f(Joint), FVector2f(Tip), Opacity);
	Inspection->SetRenderOpacity(Opacity);
	Inspection->SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UKnightMaintenanceWidget::ProjectSidePanels(const FGeometry& Geometry, float DeltaSeconds)
{
	// Upgrade carries its columns on the same hinged glass as Sockets.
	const bool bEnhancement = Destination == EKnightMaintenanceDestination::Enhancement;
	const bool bSockets = Destination == EKnightMaintenanceDestination::Sockets || bEnhancement;
	if ((Destination != EKnightMaintenanceDestination::Crafting && !bSockets) || !WidgetTree) return;
	const TSharedPtr<SWidget> Self = GetCachedWidget();
	if (!Self) return;
	const FSlateLayoutTransform& RootLayout = Geometry.GetAccumulatedLayoutTransform();
	const float Scale = FMath::Max(RootLayout.GetScale(), KINDA_SMALL_NUMBER);
	for (const bool bRight : { false, true })
	{
		UKnightHoloGlass* const Glass = bRight ? RightGlass : LeftGlass;
		if (!Glass) continue;
		const FGeometry& Panel = Glass->GetCachedGeometry();
		const FVector2f Extent = Panel.GetLocalSize();
		if (Extent.X <= 0.f || Extent.Y <= 0.f) continue;
		FKnightHoloSurface& Surface = Glass->GetSurface();
		Surface.Tick(DeltaSeconds);
		Surface.Size = Extent;
		// Vanish at the inner edge, as on the hangar panel: the hinge edge stays where the layout put it.
		Surface.VanishX = bRight ? 0.f : Extent.X;
		// The columns are not children of the glass. Project in the screen's own units with the glass as a piece of
		// that plane, so every layout position measured from the root lands where the glass draws it.
		FKnightHoloSurface Plane;
		Plane.Size = Surface.Size;
		Plane.Angle = Surface.Angle;
		Plane.Focal = Surface.Focal;
		Plane.VanishX = Surface.VanishX;
		Plane.bHingeRight = bRight;
		Plane.PlaneOffset = -(FVector2f(Panel.GetAccumulatedLayoutTransform().GetTranslation()) - FVector2f(RootLayout.GetTranslation())) / Scale;
		// Scroll boxes and the info switcher stay flat and their rows are projected one by one. Projected as a whole,
		// a scroll box would clip its own near-edge rows, which are drawn larger than its linearised frame.
		// The projection pulls rows toward the eye line, so below it a list's top row rises past the box's flat
		// top edge: a list that fits clips nothing, and only one that has to scroll keeps its clip.
		TSet<const SWidget*> Rows;
		TFunction<void(UWidget*)> Collect = [&Rows, &Collect](UWidget* Widget)
		{
			if (!Widget) return;
			const UWidget* const Parent = Widget->GetParent();
			if (UScrollBox* const Scroll = Cast<UScrollBox>(Widget))
			{
				const EWidgetClipping Clip = Scroll->GetScrollOffsetOfEnd() > .5f ? EWidgetClipping::ClipToBounds : EWidgetClipping::Inherit;
				if (Scroll->GetClipping() != Clip) Scroll->SetClipping(Clip);
			}
			if (Widget->IsA<UScrollBox>() || Widget->IsA<UWidgetSwitcher>() || (Parent && Parent->IsA<UScrollBox>() && Widget->IsA<UVerticalBox>()))
			{
				for (UWidget* Child : CastChecked<UPanelWidget>(Widget)->GetAllChildren()) Collect(Child);
				return;
			}
			if (const TSharedPtr<SWidget> Slate = Widget->GetCachedWidget()) Rows.Add(Slate.Get());
		};
		// A column's rows: through its borderless frame to the vertical box inside.
		const auto CollectColumn = [&Collect](UWidget* Column)
		{
			while (const UContentWidget* const Frame = Cast<UContentWidget>(Column))
				Column = Frame->GetContent();
			if (UVerticalBox* const Box = Cast<UVerticalBox>(Column))
				for (UWidget* Row : Box->GetAllChildren()) Collect(Row);
			else Collect(Column);
		};
		if (bSockets)
		{
			// The socket glass carries the page header (left) and the funds (right) as well as its column,
			// and the ruler drawn across its top.
			CollectColumn(WidgetTree->FindWidget(bEnhancement
				? (bRight ? TEXT("EnhancementPreviewColumn") : TEXT("EnhancementOwnedColumn"))
				: (bRight ? TEXT("SocketEffectsColumn") : TEXT("SocketOwnedColumn"))));
			if (bRight) Collect(CurrencyText);
			else CollectColumn(WidgetTree->FindWidget(TEXT("VerticalBox_Header")));
			if (const UPanelWidget* const Side = Cast<UPanelWidget>(WidgetTree->FindWidget(bRight ? TEXT("CraftingSurfaceRight") : TEXT("CraftingSurfaceLeft"))))
				for (UWidget* const Layer : Side->GetAllChildren())
					if (Layer->IsA<UKnightHoloDecor>()) Collect(Layer);
		}
		else
		{
			CollectColumn(WidgetTree->FindWidget(bRight ? TEXT("Panel_Right") : TEXT("Panel_Left")));
			// The mode switch stands on the left glass's plane, on top of its upper edge.
			if (!bRight)
			{
				AlignModeSwitch(Panel, Scale);
				Collect(WidgetTree->FindWidget(TEXT("MaintenanceModeSwitch")));
			}
		}
		Plane.ProjectRows(*Self, Geometry, Geometry, Rows);
	}
}

void UKnightMaintenanceWidget::AlignModeSwitch(const FGeometry& Glass, float Scale)
{
	USizeBox* const Size = Cast<USizeBox>(WidgetTree->FindWidget(TEXT("MaintenanceModeSwitchSize")));
	UVerticalBoxSlot* const Cell = Size ? Cast<UVerticalBoxSlot>(Size->Slot) : nullptr;
	if (!Cell || Glass.GetLocalSize().X <= 0.f) return;
	// Measured flat, from layout transforms only: the switch and the glass share the panel's plane and pose, so lined up
	// flat they stay lined up once projected. Clear of the glass's cut corner, its bottom edge on the glass's top edge.
	constexpr float CornerClear = 18.f;
	const FVector2f GlassMin(Glass.GetAccumulatedLayoutTransform().GetTranslation());
	const FGeometry& Own = Size->GetCachedGeometry();
	const FVector2f OwnMin(Own.GetAccumulatedLayoutTransform().GetTranslation());
	if (Own.GetLocalSize().Y <= 0.f) return;
	const FVector2f Move = (GlassMin - OwnMin) / Scale + FVector2f(CornerClear, -Own.GetLocalSize().Y);
	const float Width = Glass.GetLocalSize().X - CornerClear;
	if (FMath::Abs(Size->GetWidthOverride() - Width) > .5f) Size->SetWidthOverride(Width);
	if (FMath::Abs(Move.X) > .5f || FMath::Abs(Move.Y) > .5f)
	{
		FMargin Place = Cell->GetPadding();
		Place.Left += Move.X;
		Place.Top += Move.Y;
		Cell->SetPadding(Place);
	}
}

void UKnightMaintenanceWidget::RefreshCraftingHints()
{
	// A picked material turns ←→ into the sale quantity and Enter into the sale, with X for the whole stack.
	// Upgrade picks a weapon with Enter and runs with Y.
	const int32 Wanted = Destination == EKnightMaintenanceDestination::Enhancement ? 2
		: Category == 4 && SelectedMaterialId.IsValid() ? 1 : 0;
	if (!CraftingHints || Wanted == CraftingHintsShown) return;
	CraftingHintsShown = Wanted;
	using namespace KnightMenuHints;
	TArray<FHint> Hints;
	if (Wanted == 2)
		Hints = {
			{{Up, Down}, NSLOCTEXT("knightUI", "HintMaintenanceList", "목록")},
			{{Confirm}, NSLOCTEXT("knightUI", "PromptSelect", "선택")},
			{{KnightMaintenanceShortcuts::Enhance}, NSLOCTEXT("KnightMaintenance", "EquipmentNearbyEnhance", "강화")} };
	else if (Wanted == 1)
		Hints = {
			{{Left, Right}, NSLOCTEXT("KnightMaintenance", "MaterialQuantityHint", "수량")},
			{{KnightMaintenanceShortcuts::SellAll}, NSLOCTEXT("KnightMaintenance", "MaterialSaleMax", "최대")},
			{{Up, Down}, NSLOCTEXT("knightUI", "HintMaintenanceList", "목록")},
			{{Confirm}, NSLOCTEXT("KnightMaintenance", "MaterialSaleAction", "판매")} };
	else
		Hints = {
			{{Left, Right}, NSLOCTEXT("knightUI", "HintMaintenanceTabs", "탭·부위")},
			{{Up, Down}, NSLOCTEXT("knightUI", "HintMaintenanceList", "목록")},
			{{KnightMaintenanceShortcuts::PreviousInfo, KnightMaintenanceShortcuts::NextInfo}, NSLOCTEXT("knightUI", "HintMaintenanceInfo", "정보")},
			{{Confirm}, NSLOCTEXT("knightUI", "HintMaintenanceRun", "실행")} };
	Fill(*this, *CraftingHints, Hints, CraftingHintStyle, true);
}

void UKnightMaintenanceWidget::TickCraftingDetail(float DeltaSeconds)
{
	if (Destination != EKnightMaintenanceDestination::Crafting || !WidgetTree) return;
	RefreshCraftingHints();
	// Nothing picked, nothing to read: the right glass stays dark until a recipe or material is chosen.
	// Equipment always has the loadout summary.
	const bool bPicked = Category == 2 || (Category == 0 && SelectedPart) || (Category == 4 && SelectedMaterialId.IsValid());
	CraftingDetailAlpha = FMath::FInterpConstantTo(CraftingDetailAlpha, bPicked ? 1.f : 0.f, DeltaSeconds, 6.f);
	const float Shown = FMath::InterpEaseOut(0.f, 1.f, CraftingDetailAlpha, 2.f);
	for (const TCHAR* Name : { TEXT("CraftingSurfaceRight"), TEXT("Frame_Panel_Right") })
		if (UWidget* const Layer = WidgetTree->FindWidget(Name))
			if (Layer->GetRenderOpacity() != Shown) Layer->SetRenderOpacity(Shown);
	if (UWidget* const Frame = WidgetTree->FindWidget(TEXT("Frame_Panel_Right")))
	{
		// Out of reach for the mouse and for focus while it fades out. Once gone it is not painted at all:
		// rounded-box outlines (the quantity field) ignore the inherited opacity.
		const ESlateVisibility Wanted = bPicked ? ESlateVisibility::SelfHitTestInvisible
			: CraftingDetailAlpha > 0.f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden;
		if (Frame->GetVisibility() != Wanted) Frame->SetVisibility(Wanted);
	}
	// The glass ends under its content instead of running to the hint row: a short recipe gets a short panel.
	if (UWidget* const Column = WidgetTree->FindWidget(TEXT("Panel_Right")); Column && bPicked)
	{
		using namespace KnightMaintenancePresentation;
		const float Height = GetCachedGeometry().GetLocalSize().Y;
		const float FrameTop = CraftingGlassTop + 52.f, Lowest = CraftingGlassBottom + 24.f;
		const float Wanted = Height > 0.f ? FMath::Max(Lowest, Height - FrameTop - Column->GetDesiredSize().Y - 6.f) : Lowest;
		// Snap on the first frame it shows, then glide as the content changes.
		CraftingDetailBottom = CraftingDetailBottom < 0.f || CraftingDetailAlpha < .05f ? Wanted
			: FMath::FInterpTo(CraftingDetailBottom, Wanted, DeltaSeconds, 14.f);
		if (UCanvasPanelSlot* const FrameSlot = Cast<UCanvasPanelSlot>(WidgetTree->FindWidget(TEXT("Frame_Panel_Right"))->Slot))
		{
			FMargin Offsets = FrameSlot->GetOffsets();
			if (!FMath::IsNearlyEqual(Offsets.Bottom, CraftingDetailBottom, .25f))
			{
				Offsets.Bottom = CraftingDetailBottom;
				FrameSlot->SetOffsets(Offsets);
				if (const UPanelWidget* const Side = Cast<UPanelWidget>(WidgetTree->FindWidget(TEXT("CraftingSurfaceRight"))))
					for (UWidget* const Layer : Side->GetAllChildren())
						if (UCanvasPanelSlot* const LayerSlot = Cast<UCanvasPanelSlot>(Layer->Slot); LayerSlot && !Layer->IsA<UKnightHoloDecor>())
							LayerSlot->SetOffsets(FMargin(0.f, CraftingGlassTop, 0.f, CraftingDetailBottom - 24.f));
			}
		}
	}
	if (CraftingLegend)
	{
		const ESlateVisibility LegendShown = Category == 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
		if (CraftingLegend->GetVisibility() != LegendShown) CraftingLegend->SetVisibility(LegendShown);
	}
	if (MaterialMaxButton)
	{
		const ESlateVisibility Max = Category == 4 && SelectedMaterialId.IsValid() ? ESlateVisibility::Visible : ESlateVisibility::Collapsed;
		if (MaterialMaxButton->GetVisibility() != Max) MaterialMaxButton->SetVisibility(Max);
	}
	if (CraftingActionReason)
	{
		// The reason a visible action is locked, except "pick something first", which the list already says.
		const bool bLocked = Btn_Execute && Btn_Execute->IsVisible() && Btn_Execute->GetLocked()
			&& !ExecuteLockReason.EqualTo(NSLOCTEXT("KnightMaintenance", "LockPick", "목록에서 장비를 선택하세요."));
		const FText& Reason = bLocked ? ExecuteLockReason : FText::GetEmpty();
		if (!CraftingActionReason->GetText().EqualTo(Reason)) CraftingActionReason->SetText(Reason);
	}
}

void UKnightMaintenanceWidget::ApplyCraftingPresentation()
{
	if (!WidgetTree) return;
	// Use the sortie typography on the authored WBP. Leave gameplay colors to the data handlers.
	WidgetTree->ForEachWidget([this](UWidget* Widget)
	{
		for (UWidget* Parent = Widget->GetParent(); Parent; Parent = Parent->GetParent())
			if (Parent == EnhancementColumns || Parent == SocketColumns) return;
		if (auto* Text = Cast<UTextBlock>(Widget))
		{
			const FName Name = Text->GetFName();
			if (auto* Common = Cast<UCommonTextBlock>(Text)) Common->SetStyle(nullptr);
			if (Name == TEXT("Txt_HeaderCaption"))
			{
				Text->SetText(NSLOCTEXT("knightUI", "MaintenanceTitle", "정비").ToUpper());
				Text->SetFont(FKnightHoloSurface::MakeFont(TEXT("Regular"), 13, 320));
				Text->SetColorAndOpacity(KnightMaintenancePresentation::Secondary);
			}
			else if (Name == TEXT("Txt_Header") || Name == TEXT("Txt_PartName") || Name == TEXT("Txt_ConfirmTitle"))
			{
				Text->SetFont(FKnightHoloSurface::MakeFont(TEXT("Bold"), Name == TEXT("Txt_Header") ? 40 : 25));
				Text->SetColorAndOpacity(KnightMaintenancePresentation::Primary);
			}
			else if (Text == CurrencyText)
			{
				// A plain readout in the hologram ink, mirroring the caption on the left. No coin colour.
				Text->SetFont(FKnightHoloSurface::MakeFont(TEXT("Regular"), 17, 120));
				Text->SetColorAndOpacity(KnightMaintenancePresentation::Primary);
			}
			else
			{
				Text->SetFont(FKnightHoloSurface::MakeFont(TEXT("Regular"), 17));
				Text->SetColorAndOpacity(KnightMaintenancePresentation::Secondary);
			}
		}
		if (auto* Image = Cast<UImage>(Widget))
		{
			if (Image->GetName().Contains(TEXT("Line"))) Image->SetColorAndOpacity(KnightMaintenancePresentation::Divider);
			if (Image->GetFName() == TEXT("Img_HeaderAccent")) Image->SetColorAndOpacity(KnightMaintenancePresentation::Accent);
			if (Image->GetFName() == TEXT("Img_ConfirmDim")) Image->SetColorAndOpacity(KnightMaintenancePresentation::ModalBackdrop);
		}
	});
	// Bottom-left key row with the sortie page's holo keycaps. Q/E move from beside the info tabs into this row.
	if (UHorizontalBox* const Hints = Cast<UHorizontalBox>(WidgetTree->FindWidget(TEXT("Panel_Hints"))))
	{
		using namespace KnightMenuHints;
		UTextBlock* const Style = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("Panel_Hints_Label0")));
		if (Style)
		{
			Style->SetFont(FKnightHoloSurface::MakeFont(TEXT("Regular"), 15));
			Style->SetColorAndOpacity(FSlateColor(KnightHolo::Col(KnightHolo::Ink, .82f)));
		}
		CraftingHints = Hints;
		CraftingHintStyle = Style;
		CraftingHintsShown = -1;
		RefreshCraftingHints();
	}
	for (UCommonButtonBase* const PageKey : { InfoPreviousButton.Get(), InfoNextButton.Get() })
		if (UWidget* const Frame = PageKey ? PageKey->GetParent() : nullptr) Frame->SetVisibility(ESlateVisibility::Collapsed);
	// Header ruler under the Crafting caption (shown by ApplyDestinationLayout).
	if (UWidget* const Accent = WidgetTree->FindWidget(TEXT("Img_HeaderAccent")))
		if (UVerticalBox* const Header = Cast<UVerticalBox>(Accent->GetParent()))
		{
			UKnightHoloDecor* const Ruler = UKnightHoloDecor::Make(WidgetTree, EKnightHoloDecor::Ruler,
				KnightHolo::Col(KnightHolo::Line, .6f), FVector2f(440.f, 8.f));
			Ruler->Rename(TEXT("CraftingHeaderRuler"), nullptr, REN_DontCreateRedirectors | REN_NonTransactional);
			Ruler->SetVisibility(ESlateVisibility::Collapsed);
			if (UVerticalBoxSlot* const RulerSlot = Cast<UVerticalBoxSlot>(Header->InsertChildAt(Header->GetChildIndex(Accent) + 1, Ruler)))
			{
				RulerSlot->SetHorizontalAlignment(HAlign_Left);
				RulerSlot->SetPadding(FMargin(0.f, 12.f, 0.f, 0.f));
			}
		}
	// Dividers as hologram lines: the projection draws them through the exact perspective with smooth edges.
	// A flat 1px image tilted with its row steps into short dashes. The decor takes the image's name and slot.
	for (const TCHAR* Name : { TEXT("Img_ListLine"), TEXT("Img_InfoLine") })
		if (UImage* const Flat = Cast<UImage>(WidgetTree->FindWidget(Name)))
			if (UVerticalBox* const Column = Cast<UVerticalBox>(Flat->GetParent()))
			{
				const UVerticalBoxSlot* const FlatSlot = CastChecked<UVerticalBoxSlot>(Flat->Slot);
				const FMargin FlatPadding = FlatSlot->GetPadding();
				Flat->Rename(*(FString(Name) + TEXT("_Flat")), nullptr, REN_DontCreateRedirectors | REN_NonTransactional);
				Flat->SetVisibility(ESlateVisibility::Collapsed);
				UKnightHoloDecor* const Divider = UKnightHoloDecor::Make(WidgetTree, EKnightHoloDecor::Divider,
					KnightHolo::Col(KnightHolo::Line, .5f), FVector2f(8.f, 3.f));
				Divider->Rename(Name, nullptr, REN_DontCreateRedirectors | REN_NonTransactional);
				Divider->SetVisibility(ESlateVisibility::HitTestInvisible);
				if (UVerticalBoxSlot* const DividerSlot = Cast<UVerticalBoxSlot>(Column->InsertChildAt(Column->GetChildIndex(Flat) + 1, Divider)))
				{
					DividerSlot->SetHorizontalAlignment(HAlign_Fill);
					DividerSlot->SetPadding(FlatPadding);
				}
			}
	// The three modes are page level: flat under the caption with their Tab key. The tilted list keeps the part tabs.
	if (UHorizontalBox* const Modes = Cast<UHorizontalBox>(WidgetTree->FindWidget(TEXT("Row_Categories"))))
		if (UVerticalBox* const Header = Cast<UVerticalBox>(WidgetTree->FindWidget(TEXT("VerticalBox_Header"))))
		{
			Modes->RemoveFromParent();
			// One switch: the three modes sit in a framed glass strip, the picked one lit, its key at the strip's end.
			UKnightMaintenanceModeStyle* const ModeStyle = GetMutableDefault<UKnightMaintenanceModeStyle>();
			for (UCommonButtonBase* const Mode : { Btn_Craft.Get(), Btn_Weapon.Get(), Btn_Armor.Get() })
			{
				if (!Mode) continue;
				const UCommonButtonStyle* const Previous = Mode->GetStyleCDO();
				if (Previous && !ModeStyle->PressedSlateSound.GetResourceObject())
				{
					ModeStyle->NormalTextStyle = Previous->NormalTextStyle;
					ModeStyle->NormalHoveredTextStyle = Previous->NormalHoveredTextStyle;
					ModeStyle->SelectedTextStyle = Previous->SelectedTextStyle;
					ModeStyle->SelectedHoveredTextStyle = Previous->SelectedHoveredTextStyle;
					ModeStyle->DisabledTextStyle = Previous->DisabledTextStyle;
					ModeStyle->PressedSlateSound = Previous->PressedSlateSound;
					ModeStyle->ClickedSlateSound = Previous->ClickedSlateSound;
					ModeStyle->HoveredSlateSound = Previous->HoveredSlateSound;
				}
				Mode->SetStyle(UKnightMaintenanceModeStyle::StaticClass());
				if (UTextBlock* const Label = Cast<UTextBlock>(Mode->GetWidgetFromName(TEXT("Txt_Label"))))
					Label->SetFont(FKnightHoloSurface::MakeFont(TEXT("Bold"), 17, 40));
				if (UHorizontalBoxSlot* const ModeSlot = Cast<UHorizontalBoxSlot>(Mode->Slot))
					ModeSlot->SetPadding(FMargin(0.f));
			}
			UknightInputGlyph* const Keycap = WidgetTree->ConstructWidget<UknightInputGlyph>(UknightInputGlyph::StaticClass(), TEXT("MaintenanceModeGlyph"));
			Keycap->SetHoloLook(true);
			Keycap->SetShortcut(KnightMaintenanceShortcuts::NextMode.Keyboard, KnightMaintenanceShortcuts::NextMode.Gamepad);
			if (UHorizontalBoxSlot* const KeySlot = Modes->AddChildToHorizontalBox(Keycap))
			{
				KeySlot->SetVerticalAlignment(VAlign_Center);
				KeySlot->SetPadding(FMargin(12.f, 0.f, 8.f, 0.f));
			}
			UOverlay* const Switch = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("MaintenanceModeSwitch"));
			UKnightHoloDecor* const Frame = UKnightHoloDecor::Make(WidgetTree, EKnightHoloDecor::Box, KnightHolo::Col(KnightHolo::Line, .62f));
			Frame->SetColors(KnightHolo::Col(KnightHolo::Line, .62f), KnightHolo::Col(KnightHolo::Glass, .72f));
			Frame->SetVisibility(ESlateVisibility::HitTestInvisible);
			if (UOverlaySlot* const FrameSlot = Switch->AddChildToOverlay(Frame))
			{
				FrameSlot->SetHorizontalAlignment(HAlign_Fill);
				FrameSlot->SetVerticalAlignment(VAlign_Fill);
			}
			if (UOverlaySlot* const RowSlot = Switch->AddChildToOverlay(Modes)) RowSlot->SetPadding(FMargin(4.f));
			// The modes share the strip evenly; AlignModeSwitch sizes the strip to the glass's top edge.
			for (UCommonButtonBase* const Mode : { Btn_Craft.Get(), Btn_Weapon.Get(), Btn_Armor.Get() })
				if (UHorizontalBoxSlot* const ModeSlot = Mode ? Cast<UHorizontalBoxSlot>(Mode->Slot) : nullptr)
					ModeSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			USizeBox* const SwitchSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("MaintenanceModeSwitchSize"));
			SwitchSize->AddChild(Switch);
			if (UVerticalBoxSlot* const ModesSlot = Header->AddChildToVerticalBox(SwitchSize))
			{
				ModesSlot->SetHorizontalAlignment(HAlign_Left);
				ModesSlot->SetPadding(FMargin(0.f, 10.f, 0.f, 0.f));
			}
			// Room under the switch inside the header's own bounds. The entrance wipe renders the header to a texture
			// of exactly those bounds, and the projected switch drops below its flat box toward the far end.
			USpacer* const Room = WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass(), TEXT("MaintenanceModeSwitchRoom"));
			Room->SetSize(FVector2D(1.f, 40.f));
			Room->SetVisibility(ESlateVisibility::HitTestInvisible);
			Header->AddChildToVerticalBox(Room);
		}
	// Legend for the row states, under the list: the words on each row keep their own color.
	if (UVerticalBox* const ListColumn = List_Items ? Cast<UVerticalBox>(List_Items->GetParent()) : nullptr)
	{
		UHorizontalBox* const Legend = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("CraftingLegend"));
		Legend->SetVisibility(ESlateVisibility::Collapsed);
		const TPair<FText, FLinearColor> Keys[] = {
			{ NSLOCTEXT("KnightMaintenanceEntry", "Craftable", "제작 가능"), KnightMaintenancePresentation::StateCraftable },
			{ NSLOCTEXT("KnightMaintenanceEntry", "MissingMaterials", "재료 부족"), KnightMaintenancePresentation::StateShort },
			{ NSLOCTEXT("KnightMaintenanceEntry", "Locked", "미해금"), KnightMaintenancePresentation::StateLocked } };
		for (const TPair<FText, FLinearColor>& Key : Keys)
		{
			USizeBox* const Swatch = WidgetTree->ConstructWidget<USizeBox>();
			Swatch->SetWidthOverride(8.f);
			Swatch->SetHeightOverride(8.f);
			UImage* const Fill = WidgetTree->ConstructWidget<UImage>();
			Fill->SetBrush(FSlateColorBrush(Key.Value));
			Swatch->AddChild(Fill);
			if (UHorizontalBoxSlot* const SwatchSlot = Legend->AddChildToHorizontalBox(Swatch))
			{
				SwatchSlot->SetVerticalAlignment(VAlign_Center);
				SwatchSlot->SetPadding(FMargin(Legend->GetChildrenCount() > 1 ? 22.f : 0.f, 0.f, 8.f, 0.f));
			}
			UTextBlock* const Word = WidgetTree->ConstructWidget<UTextBlock>();
			Word->SetFont(FKnightHoloSurface::MakeFont(TEXT("Regular"), 13));
			Word->SetColorAndOpacity(FSlateColor(Key.Value));
			Word->SetText(Key.Key);
			Legend->AddChildToHorizontalBox(Word)->SetVerticalAlignment(VAlign_Center);
		}
		if (UVerticalBoxSlot* const LegendSlot = Cast<UVerticalBoxSlot>(ListColumn->InsertChildAt(ListColumn->GetChildIndex(List_Items) + 1, Legend)))
			LegendSlot->SetPadding(FMargin(6.f, 12.f, 0.f, 0.f));
		CraftingLegend = Legend;
	}
	// Actions as chips at the panel's right edge; a locked action says why on the left of its row.
	KnightMaintenancePresentation::MakeActionChip(Btn_Execute, &KnightMenuHints::Confirm);
	KnightMaintenancePresentation::MakeActionChip(Btn_Unequip, nullptr);
	KnightMaintenancePresentation::MakeActionChip(MaterialMaxButton, &KnightMaintenanceShortcuts::SellAll);
	if (UHorizontalBox* const Actions = Cast<UHorizontalBox>(WidgetTree->FindWidget(TEXT("Row_Actions"))))
	{
		if (MaterialMaxButton)
		{
			MaterialMaxButton->SetVisibility(ESlateVisibility::Collapsed);
			if (UHorizontalBoxSlot* const MaxSlot = Cast<UHorizontalBoxSlot>(Actions->InsertChildAt(Actions->GetChildIndex(Btn_Execute), MaterialMaxButton)))
				MaxSlot->SetPadding(FMargin(0.f, 0.f, KnightMaintenancePresentation::ControlGap, 0.f));
		}
		for (UWidget* const Action : Actions->GetAllChildren())
			if (UHorizontalBoxSlot* const ActionSlot = Cast<UHorizontalBoxSlot>(Action->Slot))
			{
				ActionSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
				ActionSlot->SetVerticalAlignment(VAlign_Center);
			}
		CraftingActionReason = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("CraftingActionReason"));
		CraftingActionReason->SetFont(FKnightHoloSurface::MakeFont(TEXT("Regular"), 14));
		CraftingActionReason->SetColorAndOpacity(FSlateColor(FLinearColor(FColor(0xE5, 0x48, 0x4D))));   // Alert, as on short material counts
		CraftingActionReason->SetAutoWrapText(true);
		CraftingActionReason->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (UHorizontalBoxSlot* const ReasonSlot = Cast<UHorizontalBoxSlot>(Actions->InsertChildAt(0, CraftingActionReason)))
		{
			ReasonSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			ReasonSlot->SetVerticalAlignment(VAlign_Center);
			ReasonSlot->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
		}
	}
	if (UBorder* Modal = Cast<UBorder>(WidgetTree->FindWidget(TEXT("Border_Confirm"))))
	{
		Modal->SetBrush(KnightMaintenancePresentation::ReadoutBrush(true));
		Modal->SetPadding(FMargin(36.f));
	}
	// The part icon stands beside the name in place of the turntable; the name keeps the line.
	if (USizeBox* const Thumbnail = Cast<USizeBox>(WidgetTree->FindWidget(TEXT("SelectedImageFrame"))))
	{
		Thumbnail->SetWidthOverride(56.f);
		Thumbnail->SetHeightOverride(56.f);
	}
	// No nested blue frame under the selected item's real artwork.
	if (UBorder* ImageBorder = Cast<UBorder>(WidgetTree->FindWidget(TEXT("Border_SelectedImage"))))
	{
		RemoveFlatFrame(ImageBorder);
		if (Img_Selected && Img_Selected->GetParent() == ImageBorder)
		{
			Img_Selected->RemoveFromParent();
			UScaleBox* Fit = WidgetTree->ConstructWidget<UScaleBox>();
			Fit->SetStretch(EStretch::ScaleToFit);
			Fit->SetVisibility(ESlateVisibility::HitTestInvisible);
			ImageBorder->SetContent(Fit); Fit->AddChild(Img_Selected);
		}
	}
	if (UVerticalBox* Right = Cast<UVerticalBox>(WidgetTree->FindWidget(TEXT("Panel_Right"))))
	{
		// Rebuild only the child order before Slate construction, preserving each authored slot.
		struct FChild { UWidget* Widget; FMargin Padding; FSlateChildSize Size; EHorizontalAlignment H; EVerticalAlignment V; };
		TArray<FChild> Children;
		for (UWidget* Child : Right->GetAllChildren())
		{
			auto* ChildSlot = CastChecked<UVerticalBoxSlot>(Child->Slot);
			Children.Add({Child, ChildSlot->GetPadding(), ChildSlot->GetSize(), ChildSlot->GetHorizontalAlignment(), ChildSlot->GetVerticalAlignment()});
		}
		Right->ClearChildren();
		for (const FChild& Child : Children)
		{
			auto* ChildSlot = Right->AddChildToVerticalBox(Child.Widget);
			ChildSlot->SetPadding(Child.Padding); ChildSlot->SetSize(Child.Size);
			ChildSlot->SetHorizontalAlignment(Child.H); ChildSlot->SetVerticalAlignment(Child.V);
			if (Child.Widget == Txt_Bonus)
			{
				auto* Modifiers = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("CraftingModifiers"));
				Modifiers->SetVisibility(ESlateVisibility::Collapsed);
				Right->AddChildToVerticalBox(Modifiers)->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
			}
			if (Child.Widget->GetFName() == TEXT("Row_Detail"))
			{
				CraftingPreview = CreateWidget<UKnightEquipmentPreviewWidget>(GetOwningPlayer());
				CraftingPreviewFrame = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("CraftingMeshPreviewFrame"));
				CraftingPreviewFrame->SetHeightOverride(380.f);
				CraftingPreviewFrame->SetContent(CraftingPreview);
				CraftingPreviewFrame->SetVisibility(ESlateVisibility::Collapsed);
				Right->AddChildToVerticalBox(CraftingPreviewFrame)->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
			}
		}
	}
}

void UKnightMaintenanceWidget::SyncCraftingPreview(const UknightPartItemDefinition* Equipped)
{
	if (Category != 0)
		if (auto* Summary = GetWidgetFromName(TEXT("CraftingModifiers"))) Summary->SetVisibility(ESlateVisibility::Collapsed);
	if (!CraftingPreview) return;
	const bool bWeaponSlot = Category == 2 && SelectedEquipmentSlot == knightGameplayTags::Equipment_Slot_Weapon;
	const bool bPicker = bWeaponSlot && bEquipmentPickerOpen && EquipmentPickerPreviewFrame;
	const UknightPartItemDefinition* Part = Category == 0 ? SelectedPart.Get() : nullptr;
	if (bWeaponSlot)
		Part = bPicker && EquipmentPickerCandidate ? EquipmentPickerCandidate.Get() : Equipped;
	// The part's own model on its turntable, under the name. The Specs tab needs the panel's height for its rows.
	const bool bShow = Part && Destination == EKnightMaintenanceDestination::Crafting
		&& (bPicker || Category == 2 || InfoTab == 2);   // 2: the Materials tab (EInfoTab in KnightMaintenanceWidget.cpp)

	// The modal blocks its siblings. Move the same preview inside it so drags stay within the dialog.
	USizeBox* Host = bPicker ? EquipmentPickerPreviewFrame.Get() : CraftingPreviewFrame.Get();
	if (CraftingPreview->GetParent() != Host)
	{
		if (USizeBox* Dialog = Cast<USizeBox>(WidgetTree->FindWidget(TEXT("SizeBox_Confirm"))); Dialog && Dialog->IsWidthOverride())
		{
			const float ExtraWidth = EquipmentPickerPreviewFrame->GetWidthOverride() + KnightMaintenancePresentation::ControlGap;
			Dialog->SetWidthOverride(Dialog->GetWidthOverride() + (bPicker ? ExtraWidth : -ExtraWidth));
		}
		Host->SetContent(CraftingPreview);
	}
	// Allow room for the extra stats in Equipment; the turntable always fits isotropically.
	CraftingPreviewFrame->SetHeightOverride(Category == 2 ? 260.f : 300.f);
	CraftingPreviewFrame->SetVisibility(bShow && !bPicker ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (EquipmentPickerPreviewFrame)
		EquipmentPickerPreviewFrame->SetVisibility(bPicker ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	CraftingPreview->SetPreviewActive(bShow);
	CraftingPreview->SetInteractionAllowed(bShow && (bPicker || !HasOpenDialog()) && !IsTransitionActive());
	CraftingPreview->SetPart(bShow ? Part : nullptr);
	if (UWidget* Details = WidgetTree->FindWidget(TEXT("VerticalBox_DetailText")))
		if (UHorizontalBoxSlot* TextSlot = Cast<UHorizontalBoxSlot>(Details->Slot))
			TextSlot->SetPadding(FMargin(14.f, 0.f, 0.f, 0.f));
}

void UKnightMaintenanceWidget::StyleCraftingEntry(UKnightMaintenanceEntryWidget* Entry)
{
	if (!Entry || !Entry->WidgetTree) return;
	RemoveFlatFrame(Cast<UBorder>(Entry->GetWidgetFromName(TEXT("Border_Badge"))));
	if (UTextBlock* Name = Cast<UTextBlock>(Entry->GetWidgetFromName(TEXT("Txt_Name"))))
	{
		Name->SetFont(FKnightHoloSurface::MakeFont(TEXT("Bold"), 18));
		Name->SetAutoWrapText(true);
	}
	UImage* Icon = Cast<UImage>(Entry->GetWidgetFromName(TEXT("Img_Icon")));
	UTexture2D* Texture = Entry->GetPart() ? Entry->GetPart()->Icon.LoadSynchronous() : nullptr;
	const bool bWeapon = Entry->GetPart() && Entry->GetPart()->SlotTag == knightGameplayTags::Equipment_Slot_Weapon;
	// Keep thin blades readable under the lock tint. The badge still identifies locked recipes.
	if (UWidget* Shade = Entry->GetWidgetFromName(TEXT("CraftLockShade")))
		Shade->SetRenderOpacity(bWeapon ? .5f : 1.f);
	if (USizeBox* Size = Cast<USizeBox>(Entry->GetWidgetFromName(TEXT("IconFrame"))))
	{
		const float Side = bWeapon ? 76.f : 70.f;
		Size->SetWidthOverride(Side); Size->SetHeightOverride(Side);
		Size->SetVisibility(Texture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}
	if (Icon)
		if (UBorder* IconBorder = Cast<UBorder>(Icon->GetParent()))
		{
			RemoveFlatFrame(IconBorder);
			Icon->RemoveFromParent();
			UScaleBox* Fit = Entry->WidgetTree->ConstructWidget<UScaleBox>(); Fit->SetStretch(EStretch::ScaleToFit);
			Fit->SetVisibility(ESlateVisibility::HitTestInvisible);
			IconBorder->SetContent(Fit); Fit->AddChild(Icon);
			if (Texture) Icon->SetBrushFromTexture(Texture, true);
		}
}
