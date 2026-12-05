#include "Menu/UI/KnightMaintenanceWidget.h"
#include "Menu/UI/KnightMaintenancePresentation.h"
#include "CommonTextBlock.h"
#include "Menu/UI/KnightMaintenanceEntryWidget.h"
#include "Menu/UI/KnightEquipmentPreviewWidget.h"
#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "Components/Border.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/Texture2D.h"
#include "Item/knightItemDefinitions.h"
#include "System/knightGameplayTags.h"

namespace
{
	constexpr float DetailTransitionDuration = .14f;
	constexpr float DetailStartingOpacity = .64f;

	FSlateBrush PaintedSurface(UTexture2D* Texture, FLinearColor Tint)
	{
		FSlateBrush Brush;
		Brush.SetResourceObject(Texture);
		Brush.DrawAs = Texture ? ESlateBrushDrawType::Box : ESlateBrushDrawType::NoDrawType;
		Brush.ImageSize = FVector2D(512.f, 170.f);
		Brush.Margin = KnightMaintenancePresentation::ControlSlice;
		KnightMaintenancePresentation::SetControlUV(Brush);
		Brush.TintColor = FSlateColor(Tint);
		return Brush;
	}

	void RemoveFlatFrame(UBorder* Border)
	{
		if (!Border) return;
		FSlateBrush Brush; Brush.DrawAs = ESlateBrushDrawType::NoDrawType;
		Border->SetBrush(Brush);
	}
}

void UKnightMaintenanceWidget::StartDetailTransition()
{
	if (IsTransitionActive() || HasOpenDialog()) return;
	ResetDetailTransition();
	const auto Add = [this](UWidget* Widget)
	{
		if (!Widget) return;
		const float Opacity = Widget->GetRenderOpacity();
		DetailTransitionWidgets.Emplace(Widget, Opacity);
		Widget->SetRenderOpacity(Opacity * DetailStartingOpacity);
	};
	switch (Category)
	{
	case 0:
	case 2:
		Add(WidgetTree ? WidgetTree->FindWidget(TEXT("Row_Detail")) : nullptr);
		Add(Switcher_Info);
		Add(CraftingPreviewFrame);
		break;
	case 1:
		Add(EnhancementWeaponImage);
		Add(EnhancementPreviewLevels);
		Add(UpgradeAttack);
		Add(EnhancementIncrease);
		Add(EnhancementSuccessSummary);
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
		if (UWidget* Widget = Entry.Key.Get()) Widget->SetRenderOpacity(Entry.Value * Opacity);
}

void UKnightMaintenanceWidget::ResetDetailTransition()
{
	for (const auto& Entry : DetailTransitionWidgets)
		if (UWidget* Widget = Entry.Key.Get()) Widget->SetRenderOpacity(Entry.Value);
	DetailTransitionWidgets.Reset();
	DetailTransitionElapsed = 0.f;
}

void UKnightMaintenanceWidget::ApplyCraftingPresentation()
{
	if (!WidgetTree) return;
	// Neutralize static legacy blue labels/dividers only in this widget tree.
	// Dynamic item-rarity and stat-delta colors are assigned by their existing handlers.
	WidgetTree->ForEachWidget([](UWidget* Widget)
	{
		if (UTextBlock* Text = Cast<UTextBlock>(Widget))
		{
			const FLinearColor Old = Text->GetColorAndOpacity().GetSpecifiedColor();
			if (Old.B > Old.R * 1.08f)
			{
				if (UCommonTextBlock* Common = Cast<UCommonTextBlock>(Text)) Common->SetStyle(nullptr);
				Text->SetColorAndOpacity(FSlateColor(KnightMaintenancePresentation::Secondary));
			}
		}
		if (UImage* Line = Cast<UImage>(Widget))
			if (Line->GetName().Contains(TEXT("Line"))) Line->SetColorAndOpacity(KnightMaintenancePresentation::Divider);
	});
	// Restyle only the Crafting-owned subtree. Enhancement, Socket, footer and shared
	// button CDOs retain their existing presentation and interaction configuration.
	for (const TCHAR* Name : { TEXT("Panel_Left"), TEXT("Panel_Right"), TEXT("VerticalBox_Confirm") })
		if (UWidget* Subtree = WidgetTree->FindWidget(Name))
			UWidgetTree::ForWidgetAndChildren(Subtree, [this](UWidget* Widget)
			{
				if (UCommonButtonBase* Button = Cast<UCommonButtonBase>(Widget))
				{
					const bool bMainTab = Button == Btn_Craft || Button == Btn_Weapon || Button == Btn_Armor;
					const auto Style = bMainTab ? CraftingMainTabStyle : CraftingControlStyle;
					if (Style) Button->SetStyle(Style);
				}
			});
	if (UBorder* Modal = Cast<UBorder>(WidgetTree->FindWidget(TEXT("Border_Confirm"))))
	{
		Modal->SetBrush(PaintedSurface(CraftingButtonTexture, KnightMaintenancePresentation::ReadoutTint));
		Modal->SetPadding(FMargin(36.f));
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
	if (MaterialQuantityInput && CraftingButtonTexture)
	{
		FEditableTextBoxStyle Style = MaterialQuantityInput->GetWidgetStyle();
		Style.BackgroundImageNormal = Style.BackgroundImageReadOnly =
			PaintedSurface(CraftingButtonTexture, FLinearColor(.30f, .30f, .30f, 1.f));
		Style.BackgroundImageHovered = Style.BackgroundImageFocused =
			PaintedSurface(CraftingButtonTexture, FLinearColor(.70f, .70f, .70f, 1.f));
		MaterialQuantityInput->SetWidgetStyle(Style);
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
			if (Child.Widget->GetFName() == TEXT("Row_Detail"))
			{
				CraftingPreview = CreateWidget<UKnightEquipmentPreviewWidget>(GetOwningPlayer());
				CraftingPreviewFrame = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("CraftingMeshPreviewFrame"));
				CraftingPreviewFrame->SetHeightOverride(320.f);
				CraftingPreviewFrame->SetContent(CraftingPreview);
				CraftingPreviewFrame->SetVisibility(ESlateVisibility::Collapsed);
				Right->AddChildToVerticalBox(CraftingPreviewFrame)->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
			}
		}
	}
}

void UKnightMaintenanceWidget::SyncCraftingPreview(const UknightPartItemDefinition* Equipped)
{
	if (!CraftingPreview) return;
	const bool bWeaponSlot = Category == 2 && SelectedEquipmentSlot == knightGameplayTags::Equipment_Slot_Weapon;
	const bool bPicker = bWeaponSlot && bEquipmentPickerOpen && EquipmentPickerPreviewFrame;
	const UknightPartItemDefinition* Part = Category == 0 ? SelectedPart.Get() : nullptr;
	if (bWeaponSlot)
		Part = bPicker && EquipmentPickerCandidate ? EquipmentPickerCandidate.Get() : Equipped;
	const bool bShow = Part && Destination == EKnightMaintenanceDestination::Crafting;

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
	CraftingPreviewFrame->SetVisibility(bShow && !bPicker ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (EquipmentPickerPreviewFrame)
		EquipmentPickerPreviewFrame->SetVisibility(bPicker ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	CraftingPreview->SetPreviewActive(bShow);
	CraftingPreview->SetInteractionAllowed(bShow && (bPicker || !HasOpenDialog()) && !IsTransitionActive());
	CraftingPreview->SetPart(bShow ? Part : nullptr);
	if (Category == 0)
		if (UWidget* Thumbnail = WidgetTree->FindWidget(TEXT("SelectedImageFrame"))) Thumbnail->SetVisibility(ESlateVisibility::Collapsed);
	if (UWidget* Details = WidgetTree->FindWidget(TEXT("VerticalBox_DetailText")))
		if (UHorizontalBoxSlot* TextSlot = Cast<UHorizontalBoxSlot>(Details->Slot))
			TextSlot->SetPadding(Category == 0 ? FMargin(0.f) : FMargin(16.f, 0.f, 0.f, 0.f));
}

void UKnightMaintenanceWidget::StyleCraftingEntry(UKnightMaintenanceEntryWidget* Entry)
{
	if (!Entry || !Entry->WidgetTree) return;
	if (CraftingRowStyle) Entry->SetStyle(CraftingRowStyle);
	RemoveFlatFrame(Cast<UBorder>(Entry->GetWidgetFromName(TEXT("Border_Badge"))));
	if (UTextBlock* Name = Cast<UTextBlock>(Entry->GetWidgetFromName(TEXT("Txt_Name"))))
		Name->SetAutoWrapText(true);
	UImage* Icon = Cast<UImage>(Entry->GetWidgetFromName(TEXT("Img_Icon")));
	UTexture2D* Texture = Entry->GetPart() ? Entry->GetPart()->Icon.LoadSynchronous() : nullptr;
	const bool bWeapon = Entry->GetPart() && Entry->GetPart()->SlotTag == knightGameplayTags::Equipment_Slot_Weapon;
	// Keep thin blades readable under the lock tint. The badge still identifies locked recipes.
	if (UWidget* Shade = Entry->GetWidgetFromName(TEXT("CraftLockShade")))
		Shade->SetRenderOpacity(bWeapon ? .5f : 1.f);
	if (USizeBox* Size = Cast<USizeBox>(Entry->GetWidgetFromName(TEXT("IconFrame"))))
	{
		const float Side = bWeapon ? 64.f : 60.f;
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
