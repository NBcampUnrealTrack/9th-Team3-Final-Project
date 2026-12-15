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
	constexpr float DetailTransitionDuration = .235f;
	constexpr float DetailStartingOpacity = .42f;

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
		const auto* Body = Rig->FocusActor->FindComponentByClass<USkeletalMeshComponent>();
		const auto* Shot = Rig->Shots.FindByPredicate([Target](const FKnightMaintenanceShot& S) { return S.Slot == Target; });
		if (!Body || !Shot) return false;
		const FName Socket = Target == knightGameplayTags::Equipment_Slot_Weapon ? FName(TEXT("weapon_back")) : Shot->Bone;
		if (!Body->DoesSocketExist(Socket)) return false;
		// The head joint pivots at the neck. Lift the open ring toward the visor.
		const float Visor = Target == knightGameplayTags::Equipment_Slot_Head ? 26.f : 0.f;
		const FVector WorldPoint = Body->GetSocketLocation(Socket) + FVector(0.f, 0.f, Shot->HeightOffset + Visor);
		int32 Width, Height;
		PC->GetViewportSize(Width, Height);
		if (!Width || !Height || !PC->ProjectWorldLocationToScreen(WorldPoint, Position, true)) return false;
		Position *= FVector2D(Geometry.GetLocalSize()) / FVector2D(Width, Height);
		return true;
	};
	FVector2D Joint;
	const FGeometry& Panel = RightGlass->GetCachedGeometry();
	const FVector2D Tip = Geometry.AbsoluteToLocal(Panel.LocalToAbsolute(FVector2D(0.f, 201.f)));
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
				Text->SetFont(FKnightHoloSurface::MakeFont(TEXT("Bold"), 20, 30));
				Text->SetColorAndOpacity(FLinearColor(FColor(255, 225, 172)));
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
	if (UBorder* Modal = Cast<UBorder>(WidgetTree->FindWidget(TEXT("Border_Confirm"))))
	{
		Modal->SetBrush(KnightMaintenancePresentation::ReadoutBrush(true));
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
	// Allow room for the extra stats in Equipment; the turntable always fits isotropically.
	CraftingPreviewFrame->SetHeightOverride(Category == 2 ? 318.f : 392.f);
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
