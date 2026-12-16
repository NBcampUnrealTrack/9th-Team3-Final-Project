#include "Menu/UI/KnightMaintenanceEntryWidget.h"
#include "Menu/UI/KnightMaintenancePresentation.h"
#include "Menu/UI/KnightMaintenanceStateExtension.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "Item/knightEquipmentData.h"

#define LOCTEXT_NAMESPACE "KnightMaintenanceEntry"

TSubclassOf<UKnightMaintenanceEntryWidget> UKnightMaintenanceEntryWidget::GetSharedWidgetClass()
{
	return LoadClass<UKnightMaintenanceEntryWidget>(nullptr,
		TEXT("/Game/Knight/UI/Menu/Maintenance/WBP_KnightMaintenanceEntry.WBP_KnightMaintenanceEntry_C"));
}

void UKnightMaintenanceEntryWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	UKnightMaintenanceStateExtension::Enable(this);
	SetIsSelectable(true);
	SetIsInteractableWhenSelected(true);
	bTriggerClickedAfterSelection = true;
	SetShouldSelectUponReceivingFocus(false);
	SetStyle(UKnightMaintenanceRowStyle::StaticClass());
	if (Txt_Name)
	{
		if (auto* Styled = Cast<UCommonTextBlock>(Txt_Name)) Styled->SetStyle(nullptr);
		Txt_Name->SetFont(FKnightHoloSurface::MakeFont(TEXT("Bold"), 17));
		Txt_Name->SetAutoWrapText(true);
	}
}

void UKnightMaintenanceEntryWidget::NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnAddedToFocusPath(InFocusEvent);
	if (InFocusEvent.GetCause() == EFocusCause::Navigation) UKnightMaintenanceStateExtension::NavigationFocus(this);
	OnEntryFocused.ExecuteIfBound(this);
}

void UKnightMaintenanceEntryWidget::SetEntry(const UknightPartItemDefinition* InPart,
	const UknightCraftRecipeDefinition* InRecipe, EKnightMaintenanceEntryState State, int32 OwnedCount)
{
	Part = InPart;
	Recipe = InRecipe;
	UKnightMaintenanceStateExtension::SetCraftLocked(this, State == EKnightMaintenanceEntryState::Locked);
	if (!Part) return;
	if (Txt_Name) Txt_Name->SetText(Part->DisplayName.IsEmpty() ? FText::FromString(Part->GetName()) : Part->DisplayName);

	// 장착 중·제작 가능은 강조색, 재료 부족·미해금은 흐린 색. 제작 목록 아래 범례와 같은 색이다.
	FText Label;
	FLinearColor Color;
	switch (State)
	{
	case EKnightMaintenanceEntryState::Locked:
		Label = LOCTEXT("Locked", "미해금");
		Color = KnightMaintenancePresentation::StateLocked;
		break;
	case EKnightMaintenanceEntryState::Equipped:
		Label = LOCTEXT("Equipped", "장착 중");
		Color = KnightMaintenancePresentation::Accent;
		break;
	case EKnightMaintenanceEntryState::Craftable:
		Label = LOCTEXT("Craftable", "제작 가능");
		Color = KnightMaintenancePresentation::StateCraftable;
		break;
	case EKnightMaintenanceEntryState::MissingMaterials:
		Label = LOCTEXT("MissingMaterials", "재료 부족");
		Color = KnightMaintenancePresentation::StateShort;
		break;
	default:
		Label = FText::Format(LOCTEXT("Owned", "보유 {0}"), FText::AsNumber(OwnedCount));
		Color = KnightMaintenancePresentation::Secondary;
		break;
	}
	if (Txt_State)
	{
		// Preserve the font but prevent the legacy blue caption style from
		// overriding the maintenance palette during SynchronizeProperties.
		if (UCommonTextBlock* Styled = Cast<UCommonTextBlock>(Txt_State)) Styled->SetStyle(nullptr);
		Txt_State->SetFont(FKnightHoloSurface::MakeFont(TEXT("Regular"), 14));
		Txt_State->SetText(Label);
		Txt_State->SetColorAndOpacity(FSlateColor(Color));
	}
	if (Border_Badge)
	{
		// 배지 색 1px 테두리, 채우기 없음.
		FSlateBrush Brush;
		Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
		Brush.TintColor = FSlateColor(FLinearColor::Transparent);
		Brush.OutlineSettings = FSlateBrushOutlineSettings(FVector4(0.f, 0.f, 0.f, 0.f), FSlateColor(Color), 1.f);
		Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
		Border_Badge->SetBrush(Brush);
	}
	if (Img_Icon)
	{
		if (UTexture2D* Icon = Part->Icon.LoadSynchronous())
		{
			Img_Icon->SetBrushFromTexture(Icon);
			Img_Icon->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else Img_Icon->SetVisibility(ESlateVisibility::Hidden);
	}
}

#undef LOCTEXT_NAMESPACE
