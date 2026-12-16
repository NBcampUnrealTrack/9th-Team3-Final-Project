#include "Menu/UI/KnightMaintenanceWidget.h"
#include "Menu/UI/KnightMaintenanceProjection.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "Menu/UI/KnightEquipmentPreviewWidget.h"
#include "Menu/UI/KnightMaintenanceStateExtension.h"
#include "Menu/UI/KnightMaintenancePresentation.h"

#include "AbilitySystem/Attributes/knightAttributeSet.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "CommonButtonBase.h"
#include "CommonTextBlock.h"
#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Input/knightInputGlyph.h"
#include "Menu/UI/KnightMaintenanceShortcuts.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Border.h"
#include "Components/EditableTextBox.h"
#include "Components/Image.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/ScaleBox.h"
#include "Components/ScaleBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/PanelWidget.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "GameFlow/KnightStageCatalog.h"
#include "Item/knightEquipmentData.h"
#include "Item/knightItemDefinitions.h"
#include "Item/knightEquipmentStats.h"
#include "Item/knightPartsComponent.h"
#include "knightCharacter.h"
#include "Menu/UI/KnightMaintenanceEntryWidget.h"
#include "Menu/UI/KnightInventoryWidget.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Progression/knightSaveSubsystem.h"
#include "System/knightGameplayTags.h"

#define LOCTEXT_NAMESPACE "KnightMaintenance"

namespace
{
	// 스타일 가이드 색 (sRGB).
	const FLinearColor Ember = KnightMaintenancePresentation::Accent;
	const FLinearColor Frost = KnightMaintenancePresentation::Secondary;
	const FLinearColor Mist = KnightMaintenancePresentation::Secondary;
	const FLinearColor DimColor = KnightMaintenancePresentation::Muted;
	const FLinearColor MaintenancePrimaryColor = KnightMaintenancePresentation::Primary;
	const FLinearColor Increase(FColor(0x4B, 0xE8, 0x80));
	const FLinearColor Alert(FColor(0xE5, 0x48, 0x4D));

	bool IsExcludedCraftingRecipe(const UknightCraftRecipeDefinition* Recipe)
	{
		if (!Recipe) return false;
		// Dev 폴더에 있는 시험 레시피는 카탈로그에 들어 있어도 제작 목록에서 숨긴다(팔·다리 포함, 이후 추가분도 자동).
		return Recipe->GetOutermost()->GetName().StartsWith(TEXT("/Game/Knight/Dev/"));
	}

	enum EInfoTab : int32 { InfoSpec = 0, InfoSet = 1, InfoMaterial = 2 };

	struct FStatRow
	{
		FGameplayAttribute Attribute;
		FText Label;
		/** 배율·확률은 % 표기. */
		bool bPercent = false;
	};

	const TArray<FStatRow>& StatRows()
	{
		static const TArray<FStatRow> Rows = {
			{ UknightCoreAttributeSet::GetMaxHealthAttribute(), LOCTEXT("StatMaxHealth", "최대 체력"), false },
			{ UknightAttributeSet::GetMaxBoostGaugeAttribute(), LOCTEXT("StatMaxBoost", "최대 부스트 게이지"), false },
			{ UknightCoreAttributeSet::GetAttackPowerAttribute(), LOCTEXT("StatAttack", "공격력"), false },
			{ UknightCoreAttributeSet::GetDefenseAttribute(), LOCTEXT("StatDefense", "방어력"), false },
			{ UknightAttributeSet::GetWalkSpeedAttribute(), LOCTEXT("StatWalkSpeed", "걷기 속도"), true },
			{ UknightAttributeSet::GetRunSpeedAttribute(), LOCTEXT("StatRunSpeed", "달리기 속도"), true },
			{ UknightCoreAttributeSet::GetMaxPoiseAttribute(), LOCTEXT("StatPoise", "강인도"), false },
			{ UknightCoreAttributeSet::GetCriticalChanceAttribute(), LOCTEXT("StatCritical", "치명타 확률"), true },
			{ UknightAttributeSet::GetLoadCapacityAttribute(), LOCTEXT("StatLoad", "적재 한도"), false } };
		return Rows;
	}

	/** 스펙 탭에 없는 스탯의 표시 이름. 속성 이름으로 찾는다. */
	struct FExtraStat
	{
		const TCHAR* Name;
		FText Label;
		bool bPercent;
		/** 시간·회복량은 소수 한 자리. */
		bool bDecimal;
	};

	const TArray<FExtraStat>& ExtraStats()
	{
		static const TArray<FExtraStat> Stats = {
			{ TEXT("MaxHeadHealth"), LOCTEXT("StatHeadHealth", "머리 내구도"), false, false },
			{ TEXT("MaxTorsoHealth"), LOCTEXT("StatTorsoHealth", "몸통 내구도"), false, false },
			{ TEXT("MaxArmsHealth"), LOCTEXT("StatArmsHealth", "팔 내구도"), false, false },
			{ TEXT("MaxLegsHealth"), LOCTEXT("StatLegsHealth", "다리 내구도"), false, false },
			{ TEXT("BoostRecoveryRate"), LOCTEXT("StatBoostRecovery", "부스트 게이지 회복"), false, true },
			{ TEXT("BoostRecoveryDelay"), LOCTEXT("StatBoostDelay", "부스트 게이지 회복 지연"), false, true },
			{ TEXT("Weight"), LOCTEXT("StatWeight", "중량"), false, false },
			{ TEXT("ActionSpeed"), LOCTEXT("StatActionSpeed", "행동 속도"), true, false },
			{ TEXT("JumpSpeed"), LOCTEXT("StatJumpSpeed", "점프 속도"), true, false },
			{ TEXT("DodgeSpeed"), LOCTEXT("StatDodgeSpeed", "회피 속도"), true, false },
			{ TEXT("DodgeCooldown"), LOCTEXT("StatDodgeCooldown", "회피 대기 시간"), false, true },
			{ TEXT("PerfectGuardWindow"), LOCTEXT("StatPerfectGuard", "패링 판정 시간"), false, true },
			{ TEXT("RepairEfficiency"), LOCTEXT("StatRepairEfficiency", "수리 효율"), true, false },
			{ TEXT("RepairKitCount"), LOCTEXT("StatRepairKits", "수리 키트"), false, false },
			{ TEXT("PoiseRecoveryRate"), LOCTEXT("StatPoiseRecovery", "강인도 회복"), false, true },
			{ TEXT("StaggerPower"), LOCTEXT("StatStaggerPower", "경직력"), false, false },
			{ TEXT("GuardEfficiency"), LOCTEXT("StatGuardEfficiency", "방어 효율"), true, false },
			{ TEXT("DamageTakenMultiplier"), LOCTEXT("StatDamageTaken", "받는 피해"), true, false },
			{ TEXT("PoiseDamageTakenMultiplier"), LOCTEXT("StatPoiseDamageTaken", "받는 경직 피해"), true, false },
			{ TEXT("CriticalDamageMultiplier"), LOCTEXT("StatCriticalDamage", "치명타 피해"), true, false } };
		return Stats;
	}

	const FStatRow* FindStatRow(const FGameplayAttribute& Attribute)
	{
		return StatRows().FindByPredicate([&Attribute](const FStatRow& Row) { return Row.Attribute == Attribute; });
	}

	const FExtraStat* FindExtraStat(const FGameplayAttribute& Attribute)
	{
		const FString Name = Attribute.GetName();
		return ExtraStats().FindByPredicate([&Name](const FExtraStat& Stat) { return Name == Stat.Name; });
	}

	/** 표시용 정수. % 스탯은 100배 (0.05 -> 5). */
	int32 DisplayNumber(float Value, bool bPercent)
	{
		return FMath::RoundToInt(bPercent ? Value * 100.f : Value);
	}

	FText FormatNumber(int32 Number, bool bPercent, bool bSigned)
	{
		FNumberFormattingOptions Options;
		Options.AlwaysSign = bSigned;
		const FText Text = FText::AsNumber(Number, &Options);
		return bPercent ? FText::Format(LOCTEXT("PercentNumber", "{0}%"), Text) : Text;
	}

	FText StatLabel(const FGameplayAttribute& Attribute)
	{
		if (const FStatRow* Row = FindStatRow(Attribute)) return Row->Label;
		if (const FExtraStat* Extra = FindExtraStat(Attribute)) return Extra->Label;
		return FText::FromString(Attribute.GetName());
	}

	bool IsPercentStat(const FGameplayAttribute& Attribute)
	{
		const FStatRow* Row = FindStatRow(Attribute);
		const FExtraStat* Extra = Row ? nullptr : FindExtraStat(Attribute);
		return (Row && Row->bPercent) || (Extra && Extra->bPercent);
	}

	/** "공격력 +8", "치명타 확률 +5%". 곱연산은 % 변화로. */
	FText ModifierText(const FknightPartStatModifier& Mod)
	{
		const FExtraStat* Extra = FindExtraStat(Mod.Attribute);
		const bool bCompound = Mod.ModifierOp == EGameplayModOp::MultiplyCompound;
		const bool bMultiply = bCompound || Mod.ModifierOp == EGameplayModOp::MultiplyAdditive;
		// Compound는 배수(1.1), Additive는 변화량(0.1).
		const float Value = bCompound ? Mod.Value - 1.f : Mod.Value;
		const bool bPercent = bMultiply || IsPercentStat(Mod.Attribute);
		FText Number;
		if (!bPercent && Extra && Extra->bDecimal)
		{
			FNumberFormattingOptions Options;
			Options.AlwaysSign = true;
			Options.MinimumFractionalDigits = 0;
			Options.MaximumFractionalDigits = 1;
			Number = FText::AsNumber(Value, &Options);
		}
		else Number = FormatNumber(DisplayNumber(Value, bPercent), bPercent, true);
		return FText::Format(LOCTEXT("ModifierLine", "{0} {1}"), StatLabel(Mod.Attribute), Number);
	}

	FText JoinModifiers(const TArray<FknightPartStatModifier>& Mods)
	{
		TArray<FText> Parts;
		for (const FknightPartStatModifier& Mod : Mods) Parts.Add(ModifierText(Mod));
		return FText::Join(LOCTEXT("ModifierSeparator", "   "), Parts);
	}

	FText PartName(const UknightPartItemDefinition* Part)
	{
		return Part->DisplayName.IsEmpty() ? FText::FromString(Part->GetName()) : Part->DisplayName;
	}

	const TArray<FGameplayTag>& MainEquipmentSlotTags()
	{
		static const TArray<FGameplayTag> Tags = { knightGameplayTags::Equipment_Slot_Weapon,
			knightGameplayTags::Equipment_Slot_Head, knightGameplayTags::Equipment_Slot_Torso,
			knightGameplayTags::Equipment_Slot_Arms, knightGameplayTags::Equipment_Slot_Legs };
		return Tags;
	}

	FText MainEquipmentSlotLabel(FGameplayTag Tag)
	{
		if (Tag == knightGameplayTags::Equipment_Slot_Weapon) return LOCTEXT("EquipmentWeapon", "무기");
		if (Tag == knightGameplayTags::Equipment_Slot_Head) return LOCTEXT("EquipmentHead", "머리");
		if (Tag == knightGameplayTags::Equipment_Slot_Torso) return LOCTEXT("EquipmentTorso", "몸");
		if (Tag == knightGameplayTags::Equipment_Slot_Arms) return LOCTEXT("EquipmentArms", "팔");
		if (Tag == knightGameplayTags::Equipment_Slot_Legs) return LOCTEXT("EquipmentLegs", "다리");
		return FText::FromString(Tag.ToString());
	}

	FText SetName(const UknightEquipmentSetDefinition* Set)
	{
		const FText Name = Set->DisplayName.IsEmpty() ? FText::FromString(Set->SetTag.ToString()) : Set->DisplayName;
		// Some set definitions already carry the translated suffix. Derive it from the active format.
		const FText Pattern = LOCTEXT("SetNameSuffix", "{0} 세트");
		const FString Suffix = FText::Format(Pattern, FText::GetEmpty()).ToString().TrimStartAndEnd();
		return Name.ToString().EndsWith(Suffix) ? Name : FText::Format(Pattern, Name);
	}

	/** 설명에 수치가 다 있으면 설명만, 아니면 수치를 덧붙인다. */
	FText TierEffectText(const FknightSetTier& Tier)
	{
		const FText Numbers = JoinModifiers(Tier.StatModifiers);
		if (Tier.Description.IsEmpty()) return Numbers;
		bool bDescribed = true;
		for (const FknightPartStatModifier& Mod : Tier.StatModifiers)
		{
			bDescribed &= Tier.Description.ToString().Contains(FString::FromInt(FMath::Abs(DisplayNumber(Mod.Value, IsPercentStat(Mod.Attribute)))));
		}
		return bDescribed || Numbers.IsEmpty() ? Tier.Description : FText::Format(LOCTEXT("TierWithNumbers", "{0} ({1})"), Tier.Description, Numbers);
	}

	const UknightEquipmentSetDefinition* FindSet(const UknightMaintenanceCatalog* Catalog, const FGameplayTag& Tag)
	{
		if (!Catalog || !Tag.IsValid()) return nullptr;
		for (const UknightEquipmentSetDefinition* Set : Catalog->Sets)
			if (Set && Set->SetTag == Tag) return Set;
		return nullptr;
	}

	/**
	 * One line per set the loadout touches: pieces worn over the full set, then the strongest tier in effect,
	 * or the next tier and what it gives while none is active yet.
	 */
	FText ActiveSetsText(const UknightMaintenanceCatalog* Catalog, const FknightEquipmentStats& Current)
	{
		if (!Catalog) return FText::GetEmpty();
		TArray<FText> Lines;
		for (const UknightEquipmentSetDefinition* Set : Catalog->Sets)
		{
			const int32 Worn = Set ? Current.SetCounts.FindRef(Set->SetTag) : 0;
			if (Worn <= 0) continue;
			const FknightSetTier* Active = nullptr;
			const FknightSetTier* Next = nullptr;
			int32 Full = 0;
			for (const FknightSetTier* Tier : { &Set->TwoPiece, &Set->FourPiece })
			{
				if (Tier->StatModifiers.IsEmpty() && Tier->Description.IsEmpty()) continue;
				Full = FMath::Max(Full, Tier->RequiredCount);
				if (Worn >= Tier->RequiredCount) Active = Tier;
				else if (!Next) Next = Tier;
			}
			if (Full <= 0) continue;
			Lines.Add(Active
				? FText::Format(LOCTEXT("SetProgressLine", "{0} {1}/{2} · {3}"), SetName(Set), Worn, Full, TierEffectText(*Active))
				: FText::Format(LOCTEXT("SetPendingLine", "{0} {1}/{2} · {3}세트 {4}"), SetName(Set), Worn, Full,
					Next->RequiredCount, TierEffectText(*Next)));
		}
		if (Lines.IsEmpty()) return LOCTEXT("NoActiveSets", "활성 세트 없음");
		return FText::Join(FText::FromString(TEXT("\n")), Lines);
	}

	FText SetInfoText(const UknightPartItemDefinition* Part, const UknightMaintenanceCatalog* Catalog,
		const FknightEquipmentStats& Current, const FknightEquipmentStats* Predicted)
	{
		if (!Part) return FText::GetEmpty();
		if (!Part->SetTag.IsValid()) return LOCTEXT("NoSet", "세트 없음");
		const UknightEquipmentSetDefinition* Set = FindSet(Catalog, Part->SetTag);
		if (!Set) return LOCTEXT("SetMissing", "세트 정보를 찾을 수 없습니다.");
		const int32 CurrentCount = Current.SetCounts.FindRef(Set->SetTag);
		const int32 PredictedCount = Predicted ? Predicted->SetCounts.FindRef(Set->SetTag) : CurrentCount;
		TArray<FText> Lines;
		Lines.Add(CurrentCount == PredictedCount
			? FText::Format(LOCTEXT("SetHeader", "{0} · 장착 {1}개"), SetName(Set), CurrentCount)
			: FText::Format(LOCTEXT("SetHeaderChange", "{0} · 장착 {1}개 → {2}개"), SetName(Set), CurrentCount, PredictedCount));
		for (const FknightSetTier* Tier : { &Set->TwoPiece, &Set->FourPiece })
		{
			if (Tier->StatModifiers.IsEmpty() && Tier->Description.IsEmpty()) continue;
			const bool bNow = CurrentCount >= Tier->RequiredCount;
			const bool bAfter = PredictedCount >= Tier->RequiredCount;
			const FText State = bNow == bAfter
				? (bNow ? LOCTEXT("TierActive", "활성") : LOCTEXT("TierInactive", "미활성"))
				: (bAfter ? LOCTEXT("TierWillActivate", "장착 시 활성") : LOCTEXT("TierWillDeactivate", "장착 시 해제"));
			Lines.Add(FText::Format(LOCTEXT("SetTierLine", "{0}세트 · {1}  [{2}]"), Tier->RequiredCount, TierEffectText(*Tier), State));
		}
		return FText::Join(FText::FromString(TEXT("\n")), Lines);
	}

	/** SetIsSelected(false)는 토글 버튼만 해제됨 -> ClearSelection 사용. */
	void SetSelected(UCommonButtonBase* Button, bool bSelected)
	{
		if (!Button || Button->GetSelected() == bSelected) return;
		if (bSelected) Button->SetIsSelected(true, false);
		else Button->ClearSelection();
	}

	/** 잠금: 나이트 버튼은 흐림 + 흔들림 + 이유 표시(knightUI). */
	void SetButtonLocked(UCommonButtonBase* Button, bool bLocked, const FText& Reason)
	{
		if (!Button) return;
		if (UFunction* const Function = Button->FindFunction(TEXT("SetLockedWithReason")))
		{
			struct { bool bInLocked; FText InReason; } Params{ bLocked, Reason };
			Button->ProcessEvent(Function, &Params);
		}
		else Button->SetIsLocked(bLocked);
	}

	/** 버튼 글자 변경. SetButtonText가 knightUI에 있어 이름으로 호출. */
	void SetButtonLabel(UCommonButtonBase* Button, const FText& Label)
	{
		// Action chips draw their own label beside the keycap (KnightMaintenanceCrafting.cpp).
		if (const UUserWidget* const Chip = Cast<UUserWidget>(Button))
			if (UTextBlock* const ChipLabel = Cast<UTextBlock>(Chip->GetWidgetFromName(TEXT("ActionChipLabel")))) ChipLabel->SetText(Label);
		UFunction* const Function = Button ? Button->FindFunction(TEXT("SetButtonText")) : nullptr;
		if (!Function) return;
		struct { FText InText; } Params{ Label };
		Button->ProcessEvent(Function, &Params);
	}

	UCommonTextBlock* NewRowText(UWidgetTree* Tree, TSubclassOf<UCommonTextStyle> Style, ETextJustify::Type Justify)
	{
		UCommonTextBlock* const Text = Tree->ConstructWidget<UCommonTextBlock>();
		if (Style) Text->SetStyle(Style);
		Text->SetStyle(nullptr);
		Text->SetFont(FKnightHoloSurface::MakeFont(TEXT("Regular"), 16));
		Text->SetColorAndOpacity(FSlateColor(KnightMaintenancePresentation::Secondary));
		Text->SetJustification(Justify);
		return Text;
	}

	void AddFixed(UHorizontalBox* Row, UWidgetTree* Tree, UWidget* Content, float Width)
	{
		USizeBox* const Box = Tree->ConstructWidget<USizeBox>();
		Box->SetWidthOverride(Width);
		Box->AddChild(Content);
		Row->AddChildToHorizontalBox(Box)->SetVerticalAlignment(VAlign_Center);
	}

	TSubclassOf<UCommonTextStyle> BodyStyle()
	{
		return LoadClass<UCommonTextStyle>(nullptr, TEXT("/Game/Knight/UI/Menu/Maintenance/Hologram/TS_Holo_Body.TS_Holo_Body_C"));
	}
}

namespace
{
	// Keep the button and its focus indicators in place. Only its caption is laid out in columns.
	void SetEquipmentRowColumns(UCommonButtonBase* Button, const UknightPartItemDefinition* Item,
		const FText& Part, const FText& Detail, bool bSlotPrefix)
	{
		SetButtonLabel(Button, Part);
		Button->SetStyle(UKnightMaintenanceRowStyle::StaticClass());
		auto* Name = Cast<UTextBlock>(Button->GetWidgetFromName(TEXT("Txt_Label")));
		auto* Caption = Name ? Cast<UScaleBox>(Name->GetParent()) : nullptr;
		auto* Overlay = Caption ? Cast<UOverlay>(Caption->GetParent()) : nullptr;
		if (!Overlay) return;
		Caption->RemoveFromParent();
		Name->RemoveFromParent();
		Name->SetFont(FKnightHoloSurface::MakeFont(TEXT("Regular"), 16));
		auto* Row = Button->WidgetTree->ConstructWidget<UHorizontalBox>();
		auto* RowCell = Overlay->AddChildToOverlay(Row);
		RowCell->SetHorizontalAlignment(HAlign_Fill);
		RowCell->SetVerticalAlignment(VAlign_Center);
		RowCell->SetPadding(FMargin(12.f, 0.f));
		Row->SetVisibility(ESlateVisibility::HitTestInvisible);
		UImage* Icon = Button->WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Img_Icon"));
		if (UTexture2D* Texture = Item ? Item->Icon.LoadSynchronous() : nullptr)
			Icon->SetBrushFromTexture(Texture, true);
		else Icon->SetVisibility(ESlateVisibility::Hidden);
		auto* Fit = Button->WidgetTree->ConstructWidget<UScaleBox>();
		Fit->SetStretch(EStretch::ScaleToFit);
		Fit->SetContent(Icon);
		auto* IconBox = Button->WidgetTree->ConstructWidget<USizeBox>();
		IconBox->SetWidthOverride(56.f);
		IconBox->SetHeightOverride(56.f);
		IconBox->SetContent(Fit);
		auto* IconCell = Row->AddChildToHorizontalBox(IconBox);
		IconCell->SetVerticalAlignment(VAlign_Center);
		IconCell->SetPadding(FMargin(0.f, 0.f, KnightMaintenancePresentation::ControlGap, 0.f));
		auto* DetailLabel = NewRowText(Button->WidgetTree, BodyStyle(), bSlotPrefix ? ETextJustify::Left : ETextJustify::Right);
		DetailLabel->SetText(Detail);
		if (bSlotPrefix)
		{
			auto* SlotFit = Button->WidgetTree->ConstructWidget<UScaleBox>();
			SlotFit->SetStretch(EStretch::ScaleToFit);
			SlotFit->SetStretchDirection(EStretchDirection::DownOnly);
			SlotFit->SetContent(DetailLabel);
			DetailLabel->SetFont(FKnightHoloSurface::MakeFont(TEXT("Regular"), 14));
			AddFixed(Row, Button->WidgetTree, SlotFit, 80.f);
		}
		Name->SetAutoWrapText(true);
		Name->SetJustification(ETextJustify::Left);
		auto* NameCell = Row->AddChildToHorizontalBox(Name);
		NameCell->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		if (bSlotPrefix) NameCell->SetPadding(FMargin(16.f, 0.f, 0.f, 0.f));
		NameCell->SetHorizontalAlignment(HAlign_Fill);
		NameCell->SetVerticalAlignment(VAlign_Center);
		if (!bSlotPrefix)
		{
			auto* CountCell = Row->AddChildToHorizontalBox(DetailLabel);
			CountCell->SetPadding(FMargin(KnightMaintenancePresentation::ControlGap, 0.f, 0.f, 0.f));
			CountCell->SetVerticalAlignment(VAlign_Center);
		}
	}

	FText SocketEffectName(EKnightSocketEffect Effect)
	{
		switch (Effect)
		{
		case EKnightSocketEffect::RepairKitCapacity: return LOCTEXT("SocketEffectKit", "수리 키트 최대량");
		case EKnightSocketEffect::AttackStaminaCost: return LOCTEXT("SocketEffectAttack", "공격 시 부스트 게이지 소모량");
		case EKnightSocketEffect::SocketGaugeCharge: return LOCTEXT("SocketEffectCharge", "키트 충전에 필요한 패링");
		case EKnightSocketEffect::LoadCapacity: return LOCTEXT("SocketEffectLoad", "장비 중량 한계");
		case EKnightSocketEffect::StaminaRecovery: return LOCTEXT("SocketEffectRecovery", "부스트 게이지 회복량");
		case EKnightSocketEffect::FullHealthAttack: return LOCTEXT("SocketEffectFullHealth", "최대 체력일 때 공격력");
		case EKnightSocketEffect::MaxPoise: return LOCTEXT("SocketEffectMaxPoise", "최대 강인도");
		default: return LOCTEXT("SocketEffectUnknown", "효과 확인 불가");
		}
	}

	FText SocketItemEffectText(const UknightSocketItemDefinition* Item)
	{
		if (!Item) return FText::GetEmpty();
		if (Item->Effect == EKnightSocketEffect::SocketGaugeCharge)
			return LOCTEXT("SocketGuardOneLess", "키트 충전에 필요한 패링 -1회");
		if (!FMath::IsFinite(Item->EffectValue) || Item->EffectValue < 0.f)
			return LOCTEXT("SocketInvalidEffectValue", "효과 수치 확인 불가");
		if (Item->Effect == EKnightSocketEffect::RepairKitCapacity)
			return FText::Format(LOCTEXT("SocketFlatEffect", "{0} +{1}"), SocketEffectName(Item->Effect),
				FText::AsNumber(FMath::RoundToInt(Item->EffectValue)));
		return FText::Format(Item->Effect == EKnightSocketEffect::AttackStaminaCost
			? LOCTEXT("SocketReducedEffect", "{0} -{1}") : LOCTEXT("SocketIncreasedEffect", "{0} +{1}"),
			SocketEffectName(Item->Effect), FText::AsPercent(Item->EffectValue));
	}
}

TSubclassOf<UKnightMaintenanceWidget> UKnightMaintenanceWidget::GetSharedWidgetClass()
{
	return LoadClass<UKnightMaintenanceWidget>(nullptr,
		TEXT("/Game/Knight/UI/Menu/Maintenance/WBP_KnightMaintenance.WBP_KnightMaintenance_C"));
}

void UKnightMaintenanceWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	// Actions do not select. Tabs below explicitly opt into owner-managed selection.
	if (WidgetTree) WidgetTree->ForEachWidget([](UWidget* Widget)
	{
		KnightMaintenancePresentation::ConfigureButton(Cast<UCommonButtonBase>(Widget), false);
	});
	// 선택된 탭도 포커스 가능하게 (키보드 이동).
	for (UCommonButtonBase* Button : { Btn_Craft.Get(), Btn_Weapon.Get(), Btn_Armor.Get(), Btn_Head.Get(), Btn_Torso.Get(), Btn_Legs.Get(),
		Btn_Arms.Get(), Btn_SlotWeapon.Get(), Btn_InfoSpec.Get(), Btn_InfoSet.Get(), Btn_InfoMaterial.Get() })
	{
		if (!Button) continue;
		// The modes sit in the flat header as compact text tabs, like the part tabs below them (ApplyCraftingPresentation).
		KnightMaintenancePresentation::ConfigureButton(Button, true, false);
	}
	KnightMaintenancePresentation::AlignItemList(List_Items);
	for (const FName RowName : { FName("Row_Categories"), FName("Row_Slots") })
	{
		if (UHorizontalBox* Row = Cast<UHorizontalBox>(GetWidgetFromName(RowName)))
			for (int32 Index = 0; Index < Row->GetChildrenCount(); ++Index)
			{
				UWidget* Child = Row->GetChildAt(Index);
				auto* Cell = CastChecked<UHorizontalBoxSlot>(Child->Slot);
				Cell->SetVerticalAlignment(VAlign_Fill);
				Cell->SetPadding(FMargin(Index ? KnightMaintenancePresentation::ControlGap : 0.f, 0.f, 0.f, 0.f));
			}
	}
	if (Btn_Craft) Btn_Craft->OnClicked().AddWeakLambda(this, [this]() { SetCategory(0, true); });
	if (Btn_Weapon) Btn_Weapon->OnClicked().AddWeakLambda(this, [this]() { SetCategory(2, true); });
	if (Btn_Armor) Btn_Armor->OnClicked().AddWeakLambda(this, [this]() { SetCategory(4, true); });
	// The WBP owns the three existing tab buttons. Their labels and routes now belong to Crafting.
	SetButtonLabel(Btn_Weapon, LOCTEXT("EquipmentTab", "장비"));
	SetButtonLabel(Btn_Armor, LOCTEXT("MaterialsTab", "소재"));
	if (UCanvasPanel* const Root = WidgetTree ? Cast<UCanvasPanel>(WidgetTree->RootWidget) : nullptr)
	{
		UBorder* const Background = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("MaintenanceBackdrop"));
		Background->SetBrushColor(FLinearColor(0.003f, 0.008f, 0.016f, 0.55f));
		Background->SetVisibility(ESlateVisibility::HitTestInvisible);
		UCanvasPanelSlot* const BackgroundSlot = Root->AddChildToCanvas(Background);
		BackgroundSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		BackgroundSlot->SetOffsets(FMargin(24.f));
		BackgroundSlot->SetZOrder(-10);
		MaintenanceBackdrop = Background;
		ArmoryLight = WidgetTree->ConstructWidget<UKnightMaintenanceProjection>(
			UKnightMaintenanceProjection::StaticClass(), TEXT("ArmoryLight"));
		UCanvasPanelSlot* LightSlot = Root->AddChildToCanvas(ArmoryLight);
		LightSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		LightSlot->SetOffsets(FMargin(0.f));
		LightSlot->SetZOrder(-7);
		// A single pair of glass panels follows the destination's original content anchors.
		for (bool bRight : { false, true })
		{
			UKnightHoloGlass* Glass = nullptr;
			UCanvasPanel* Surface = KnightMaintenancePresentation::MakeSidePanel(WidgetTree,
				bRight ? TEXT("CraftingSurfaceRight") : TEXT("CraftingSurfaceLeft"), bRight, Glass);
			if (bRight) RightGlass = Glass;
			else LeftGlass = Glass;
			UCanvasPanelSlot* SurfaceSlot = Root->AddChildToCanvas(Surface);
			SurfaceSlot->SetOffsets(FMargin(0.f));
			SurfaceSlot->SetZOrder(-6);
		}
		CurrencyText = NewRowText(WidgetTree, BodyStyle(), ETextJustify::Right);
		UCanvasPanelSlot* const CurrencySlot = Root->AddChildToCanvas(CurrencyText);
		CurrencySlot->SetAnchors(FAnchors(1.f, 0.f));
		CurrencySlot->SetAlignment(FVector2D(1.f, 0.f));
		CurrencySlot->SetPosition(FVector2D(-48.f, 48.f));
		CurrencySlot->SetAutoSize(true);
		RefreshCurrency();
		if (UWidget* const Confirm = WidgetTree->FindWidget(TEXT("Panel_Confirm")))
			if (UCanvasPanelSlot* const ConfirmSlot = Cast<UCanvasPanelSlot>(Confirm->Slot)) ConfirmSlot->SetZOrder(100);
	}
	if (Btn_Head) Btn_Head->OnClicked().AddWeakLambda(this, [this]() { SetSlot(knightGameplayTags::Equipment_Slot_Head, true); });
	if (Btn_Torso) Btn_Torso->OnClicked().AddWeakLambda(this, [this]() { SetSlot(knightGameplayTags::Equipment_Slot_Torso, true); });
	if (Btn_Legs) Btn_Legs->OnClicked().AddWeakLambda(this, [this]() { SetSlot(knightGameplayTags::Equipment_Slot_Legs, true); });
	if (Btn_Arms) Btn_Arms->OnClicked().AddWeakLambda(this, [this]() { SetSlot(knightGameplayTags::Equipment_Slot_Arms, true); });
	if (Btn_SlotWeapon) Btn_SlotWeapon->OnClicked().AddWeakLambda(this, [this]() { SetSlot(knightGameplayTags::Equipment_Slot_Weapon, true); });
	if (Btn_InfoSpec) Btn_InfoSpec->OnClicked().AddWeakLambda(this, [this]() { SetInfoTab(InfoSpec); });
	if (Btn_InfoSet) Btn_InfoSet->OnClicked().AddWeakLambda(this, [this]() { SetInfoTab(InfoSet); });
	if (Btn_InfoMaterial) Btn_InfoMaterial->OnClicked().AddWeakLambda(this, [this]() { SetInfoTab(InfoMaterial); });
	// Keep the WBP's existing pages/buttons. Reorder their runtime row and add two
	// CommonUI arrows; the original Q/E hints are still handled by the menu controller.
	if (UHorizontalBox* const InfoRow = WidgetTree ? Cast<UHorizontalBox>(WidgetTree->FindWidget(TEXT("Row_InfoTabs"))) : nullptr)
	{
		const TSubclassOf<UCommonButtonBase> ButtonClass = LoadClass<UCommonButtonBase>(nullptr,
			TEXT("/Game/Knight/UI/Common/WBP_KnightButton.WBP_KnightButton_C"));
		if (ButtonClass && GetOwningPlayer() && Btn_InfoMaterial && Btn_InfoSpec && Btn_InfoSet)
		{
			InfoPreviousButton = CreateWidget<UCommonButtonBase>(GetOwningPlayer(), ButtonClass);
			InfoNextButton = CreateWidget<UCommonButtonBase>(GetOwningPlayer(), ButtonClass);
			if (InfoPreviousButton && InfoNextButton)
			{
				InfoRow->ClearChildren();
				for (UCommonButtonBase* Action : { InfoPreviousButton.Get(), InfoNextButton.Get() })
				{
					const bool bPrevious = Action == InfoPreviousButton.Get();
					const auto& Shortcut = bPrevious ? KnightMaintenanceShortcuts::PreviousInfo : KnightMaintenanceShortcuts::NextInfo;
					if (auto* Layers = Cast<UOverlay>(Action->GetWidgetFromName(TEXT("Overlay_Root"))))
					{
						if (UWidget* Label = Action->GetWidgetFromName(TEXT("Txt_Label")))
							Label->SetVisibility(ESlateVisibility::Collapsed);
						auto* Glyph = CreateWidget<UknightInputGlyph>(GetOwningPlayer(), UknightInputGlyph::StaticClass(),
							bPrevious ? TEXT("MaintenancePreviousInfoGlyph") : TEXT("MaintenanceNextInfoGlyph"));
						Glyph->SetHoloLook(true);
						Glyph->SetShortcut(Shortcut.Keyboard, Shortcut.Gamepad);
						auto* GlyphSlot = Layers->AddChildToOverlay(Glyph);
						GlyphSlot->SetHorizontalAlignment(HAlign_Center);
						GlyphSlot->SetVerticalAlignment(VAlign_Center);
					}
					else
					{
						SetButtonLabel(Action, Shortcut.Keyboard.GetDisplayName(false));
					}
					KnightMaintenancePresentation::ConfigureButton(Action, false);
				}
				InfoPreviousButton->OnClicked().AddWeakLambda(this, [this]() { CycleInfoTab(-1); });
				InfoNextButton->OnClicked().AddWeakLambda(this, [this]() { CycleInfoTab(1); });
				auto AddPageKey = [this, InfoRow](UCommonButtonBase* Button)
				{
					USizeBox* const Frame = WidgetTree->ConstructWidget<USizeBox>();
					Frame->SetWidthOverride(56.f);
					Frame->AddChild(Button);
					auto* Cell = InfoRow->AddChildToHorizontalBox(Frame);
					Cell->SetVerticalAlignment(VAlign_Fill);
					Cell->SetPadding(FMargin(Button == InfoNextButton ? KnightMaintenancePresentation::ControlGap : 0.f, 0.f, 0.f, 0.f));
				};
				AddPageKey(InfoPreviousButton);
				for (UCommonButtonBase* Button : { Btn_InfoMaterial.Get(), Btn_InfoSpec.Get(), Btn_InfoSet.Get() })
				{
					UHorizontalBoxSlot* const ButtonSlot = InfoRow->AddChildToHorizontalBox(Button);
					ButtonSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
					ButtonSlot->SetVerticalAlignment(VAlign_Fill);
					ButtonSlot->SetPadding(FMargin(KnightMaintenancePresentation::ControlGap, 0.f, 0.f, 0.f));
				}
				AddPageKey(InfoNextButton);
			}
		}
	}
	// The existing WBP owns the Crafting pages. Materials gets its own page so
	// recipe Materials/Specs controls and their contents are never repurposed.
	if (Switcher_Info && WidgetTree && GetOwningPlayer())
	{
		MaterialSalePage = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("Phase6_MaterialSalePage"));
		UVerticalBox* const Body = WidgetTree->ConstructWidget<UVerticalBox>();
		MaterialSalePage->AddChild(Body);
		Switcher_Info->AddChild(MaterialSalePage);
		const TSubclassOf<UCommonTextStyle> TextStyle = BodyStyle();
		MaterialOwnedText = NewRowText(WidgetTree, TextStyle, ETextJustify::Left);
		Body->AddChildToVerticalBox(MaterialOwnedText)->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));
		MaterialUnitPriceText = NewRowText(WidgetTree, TextStyle, ETextJustify::Left);
		Body->AddChildToVerticalBox(MaterialUnitPriceText)->SetPadding(FMargin(0.f, 0.f, 0.f, 14.f));
		UHorizontalBox* const QuantityRow = WidgetTree->ConstructWidget<UHorizontalBox>();
		Body->AddChildToVerticalBox(QuantityRow)->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));
		UCommonTextBlock* const QuantityLabel = NewRowText(WidgetTree, TextStyle, ETextJustify::Left);
		QuantityLabel->SetText(LOCTEXT("MaterialSaleQuantity", "판매 수량"));
		UHorizontalBoxSlot* const QuantityLabelSlot = QuantityRow->AddChildToHorizontalBox(QuantityLabel);
		QuantityLabelSlot->SetVerticalAlignment(VAlign_Center);
		QuantityLabelSlot->SetPadding(FMargin(0.f));
		const TSubclassOf<UCommonButtonBase> ButtonClass = LoadClass<UCommonButtonBase>(nullptr,
			TEXT("/Game/Knight/UI/Common/WBP_KnightButton.WBP_KnightButton_C"));
		// Quantity reads as one large figure between the two arrow keys; the field stays typeable by mouse.
		QuantityLabelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		auto MakeQuantityButton = [this, ButtonClass](const FText& Label, TFunction<void()> Action) -> UCommonButtonBase*
		{
			UCommonButtonBase* const Button = ButtonClass ? CreateWidget<UCommonButtonBase>(GetOwningPlayer(), ButtonClass) : nullptr;
			if (!Button) return nullptr;
			SetButtonLabel(Button, Label);
			KnightMaintenancePresentation::ConfigureButton(Button, false);
			Button->OnClicked().AddWeakLambda(this, [Action = MoveTemp(Action)]() { Action(); });
			return Button;
		};
		auto AddArrow = [this, QuantityRow, &MakeQuantityButton](const FText& Label, const KnightMenuHints::FShortcut& Key, int32 Delta)
		{
			UCommonButtonBase* const Button = MakeQuantityButton(Label, [this, Delta]() { ChangeMaterialSaleQuantity(Delta); });
			if (!Button) return;
			KnightMaintenancePresentation::MakeActionChip(Button, &Key);
			// The keycap is the whole chip: the arrow says what the button does.
			if (UWidget* const ChipLabel = Button->GetWidgetFromName(TEXT("ActionChipLabel"))) ChipLabel->SetVisibility(ESlateVisibility::Collapsed);
			if (UWidget* const Keycap = Button->GetWidgetFromName(TEXT("ActionChipKeycap")))
				if (UHorizontalBoxSlot* const KeycapSlot = Cast<UHorizontalBoxSlot>(Keycap->Slot)) KeycapSlot->SetPadding(FMargin(0.f));
			if (UWidget* const Content = Button->GetWidgetFromName(TEXT("ActionChipContent")))
				if (UOverlaySlot* const ContentSlot = Cast<UOverlaySlot>(Content->Slot)) ContentSlot->SetPadding(FMargin(12.f, 9.f));
			if (UHorizontalBoxSlot* const ArrowSlot = QuantityRow->AddChildToHorizontalBox(Button))
			{
				ArrowSlot->SetVerticalAlignment(VAlign_Center);
				ArrowSlot->SetPadding(FMargin(KnightMaintenancePresentation::ControlGap, 0.f, 0.f, 0.f));
			}
		};
		AddArrow(LOCTEXT("MaterialSaleMinus", "−"), KnightMenuHints::Left, -1);
		MaterialQuantityInput = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("Phase6_MaterialQuantityInput"));
		MaterialQuantityInput->SetHintText(LOCTEXT("MaterialQuantityHint", "수량"));
		FEditableTextBoxStyle QuantityStyle = MaterialQuantityInput->GetWidgetStyle();
		// No box: a rounded outline ignores the panel's fade and reads as a form field. Focus shows as the caret.
		FSlateBrush QuantityBackground;
		QuantityBackground.DrawAs = ESlateBrushDrawType::NoDrawType;
		QuantityStyle.BackgroundImageNormal = QuantityStyle.BackgroundImageReadOnly = QuantityBackground;
		QuantityStyle.BackgroundImageHovered = QuantityStyle.BackgroundImageFocused = QuantityBackground;
		QuantityStyle.ForegroundColor = FSlateColor(MaintenancePrimaryColor);
		QuantityStyle.FocusedForegroundColor = FSlateColor(MaintenancePrimaryColor);
		QuantityStyle.ReadOnlyForegroundColor = FSlateColor(Frost);
		QuantityStyle.SetFont(FKnightHoloSurface::MakeFont(TEXT("Bold"), 28));
		MaterialQuantityInput->SetWidgetStyle(QuantityStyle);
		MaterialQuantityInput->OnTextCommitted.AddUniqueDynamic(this, &ThisClass::HandleMaterialQuantityCommitted);
		MaterialQuantityInput->SetJustification(ETextJustify::Center);
		USizeBox* const InputWidth = WidgetTree->ConstructWidget<USizeBox>();
		InputWidth->SetWidthOverride(96.f);
		InputWidth->AddChild(MaterialQuantityInput);
		auto* InputCell = QuantityRow->AddChildToHorizontalBox(InputWidth);
		InputCell->SetVerticalAlignment(VAlign_Center);
		InputCell->SetPadding(FMargin(KnightMaintenancePresentation::ControlGap, 0.f, 0.f, 0.f));
		AddArrow(LOCTEXT("MaterialSalePlus", "+"), KnightMenuHints::Right, 1);
		// "Max" joins the Sell chip in the action row (ApplyCraftingPresentation).
		MaterialMaxButton = MakeQuantityButton(LOCTEXT("MaterialSaleMax", "최대"), [this]() { SetMaterialSaleQuantityToMax(); });
		MaterialTotalText = NewRowText(WidgetTree, TextStyle, ETextJustify::Left);
		Body->AddChildToVerticalBox(MaterialTotalText)->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));
		MaterialFeedbackText = NewRowText(WidgetTree, TextStyle, ETextJustify::Left);
		MaterialFeedbackText->SetAutoWrapText(true);
		Body->AddChildToVerticalBox(MaterialFeedbackText)->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));

	}
	BuildEnhancementPresentation();
	BuildSocketPresentation();
	if (Btn_Execute) Btn_Execute->OnClicked().AddWeakLambda(this, [this]() { RequestExecute(); });
	if (Btn_Unequip) Btn_Unequip->OnClicked().AddWeakLambda(this, [this]() { UnequipSelection(); });
	if (Btn_Execute) Btn_Execute->OnLockClicked().AddWeakLambda(this, [this]() { if (Txt_Status) Txt_Status->SetText(ExecuteLockReason); });
	if (Btn_Unequip) Btn_Unequip->OnLockClicked().AddWeakLambda(this, [this]() { if (Txt_Status) Txt_Status->SetText(UnequipLockReason); });
	if (UVerticalBox* const ConfirmColumn = WidgetTree ? Cast<UVerticalBox>(WidgetTree->FindWidget(TEXT("VerticalBox_Confirm"))) : nullptr)
	{
		UWidget* const Buttons = WidgetTree->FindWidget(TEXT("Row_ConfirmButtons"));
		if (Buttons) ConfirmColumn->RemoveChild(Buttons);
		UHorizontalBox* const PickerRow = WidgetTree->ConstructWidget<UHorizontalBox>();
		USizeBox* const PickerFrame = WidgetTree->ConstructWidget<USizeBox>();
		PickerFrame->SetHeightOverride(250.f);
		EquipmentPickerList = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("RuntimeEquipmentPickerList"));
		KnightMaintenancePresentation::AlignItemList(EquipmentPickerList);
		PickerFrame->AddChild(EquipmentPickerList);
		PickerRow->AddChildToHorizontalBox(PickerFrame)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		EquipmentPickerPreviewFrame = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("EquipmentPickerPreviewFrame"));
		EquipmentPickerPreviewFrame->SetWidthOverride(250.f);
		EquipmentPickerPreviewFrame->SetHeightOverride(250.f);
		PickerRow->AddChildToHorizontalBox(EquipmentPickerPreviewFrame)->SetPadding(FMargin(KnightMaintenancePresentation::ControlGap, 0.f, 0.f, 0.f));
		EquipmentPickerPreviewFrame->SetVisibility(ESlateVisibility::Collapsed);
		ConfirmColumn->AddChildToVerticalBox(PickerRow)->SetPadding(FMargin(0.f, 16.f, 0.f, 0.f));
		PickerRow->SetVisibility(ESlateVisibility::Collapsed);
		if (Buttons)
		{
			UVerticalBoxSlot* const ButtonsSlot = ConfirmColumn->AddChildToVerticalBox(Buttons);
			ButtonsSlot->SetPadding(FMargin(0.f, 28.f, 0.f, 0.f));
			ButtonsSlot->SetHorizontalAlignment(HAlign_Right);
		}
	}
	if (Btn_ConfirmOk) Btn_ConfirmOk->OnClicked().AddWeakLambda(this, [this]()
	{
		if (bEquipmentPickerOpen) ConfirmEquipmentReplacement();
		else if (bMaterialSaleConfirmOpen) ConfirmMaterialSale();
		else if (Panel_Confirm && Panel_Confirm->IsVisible() && !IsCraftResultOpen()) AcceptActionConfirmation();
	});
	if (Btn_ConfirmCancel) Btn_ConfirmCancel->OnClicked().AddWeakLambda(this, [this]()
	{
		if (bEquipmentPickerOpen) CloseEquipmentPicker(true);
		else if (bMaterialSaleConfirmOpen) CloseMaterialSaleConfirmation(true);
		else ShowConfirm(false);
	});
	ShowConfirm(false);
	ApplyCraftingPresentation();
	BuildCraftResultDialog();
	MountWorkstation();
	if (UknightProgressionSubsystem* Progression = GetProgression())
		Progression->OnProgressionChanged.AddUniqueDynamic(this, &ThisClass::HandleProgressionChanged);
	if (UGameInstance* const GI = GetGameInstance())
		if (UknightSaveSubsystem* const Saves = GI->GetSubsystem<UknightSaveSubsystem>())
		{
			Saves->OnActiveSlotChanged.AddUniqueDynamic(this, &ThisClass::HandleActiveSlotChanged);
			Saves->OnSaveFinished.AddUniqueDynamic(this, &ThisClass::HandleSaveFinished);
		}
}

// Keep the preview, its drag surface and all CommonUI hit targets on the same plane.
// Mounts stay outside the temporary retainer boxes, so the last projected animation
// frame has exactly the same geometry as the first interactive frame.
void UKnightMaintenanceWidget::MountWorkstation()
{
	if (!WidgetTree) return;
	auto Mount = [this](UWidget* Child, bool bRight)
	{
		UCanvasPanel* Parent = Child ? Cast<UCanvasPanel>(Child->GetParent()) : nullptr;
		UCanvasPanelSlot* Slot = Child ? Cast<UCanvasPanelSlot>(Child->Slot) : nullptr;
		if (!Parent || !Slot) return;
		const FAnchorData Layout = Slot->GetLayout();
		const int32 Depth = Slot->GetZOrder();
		const bool bAutoSize = Slot->GetAutoSize();
		auto* Pivot = WidgetTree->ConstructWidget<UCanvasPanel>();
		Pivot->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		auto* Full = Parent->AddChildToCanvas(Pivot);
		Full->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		Full->SetOffsets(FMargin(0.f));
		Full->SetZOrder(Depth);
		Child->RemoveFromParent();
		Slot = Pivot->AddChildToCanvas(Child);
		Slot->SetLayout(Layout);
		Slot->SetAutoSize(bAutoSize);
		Slot->SetZOrder(Depth);
		(bRight ? RightMounts : LeftMounts).Add(Pivot);
	};
	for (const TCHAR* Name : { TEXT("CraftingSurfaceLeft"), TEXT("Frame_Panel_Left"), TEXT("VerticalBox_Header"),
		TEXT("EnhancementOwnedColumn"), TEXT("SocketOwnedColumn") }) Mount(WidgetTree->FindWidget(Name), false);
	for (const TCHAR* Name : { TEXT("CraftingSurfaceRight"), TEXT("Frame_Panel_Right"),
		TEXT("EnhancementPreviewColumn"), TEXT("SocketEffectsColumn") }) Mount(WidgetTree->FindWidget(Name), true);
	Mount(CurrencyText, true);
	PoseWorkstation(1.f);
	if (auto* Root = Cast<UCanvasPanel>(WidgetTree->RootWidget))
	{
		Inspection = WidgetTree->ConstructWidget<UKnightMaintenanceProjection>();
		Inspection->SetVisibility(ESlateVisibility::Collapsed);
		auto* Screen = Root->AddChildToCanvas(Inspection);
		Screen->SetAnchors(FAnchors(0, 0, 1, 1));
		Screen->SetOffsets(FMargin(0.f));
		Screen->SetZOrder(-2);
	}
}

void UKnightMaintenanceWidget::PoseWorkstation(float Open)
{
	for (const bool bRight : { false, true })
	{
		const float Fold = FMath::Square(1.f - FMath::Clamp((Open - (bRight ? .09f : 0.f)) / (bRight ? .91f : 1.f), 0.f, 1.f));
		// Upgrade and Sockets share the hinged glass: same fold, same perspective.
		const bool bSockets = Destination == EKnightMaintenanceDestination::Sockets || Destination == EKnightMaintenanceDestination::Enhancement;
		const float Pivot = bSockets ? .295f - .145f * Fold : .30f;
		FWidgetTransform Pose;
		if (bSockets)
		{
			// The tilt is a real perspective now (ProjectSidePanels); the fold only narrows the panels toward the hinge.
			// Lifted a little so the right glass clears the Back chip and the left one the key row.
			Pose.Scale = FVector2D(.86f - .37f * Fold, .86f - .09f * Fold);
			Pose.Translation = FVector2D(0.f, -14.f);
		}
		else
		{
			// The horizontal wipe provides motion. Keep glyphs and the turntable square at every frame.
			Pose.Scale = FVector2D(.90f);
		}
		for (UCanvasPanel* Mount : (bRight ? RightMounts : LeftMounts))
		{
			Mount->SetRenderTransformPivot(FVector2D(bRight ? 1.f - Pivot : Pivot, .335f));
			Mount->SetRenderTransform(Pose);
		}
	}
}

void UKnightMaintenanceWidget::NativeDestruct()
{
	ClearResultValues();
	if (CraftingPreview) CraftingPreview->ClearPreview();
	ResetDetailTransition();
	ShowConfirm(false, false);
	CancelTransition();
	ResetNearbyEquipmentAction();
	CloseCraftResult(false);
	ResetEnhancementBars();
	if (UknightProgressionSubsystem* Progression = GetProgression())
		Progression->OnProgressionChanged.RemoveDynamic(this, &ThisClass::HandleProgressionChanged);
	if (UGameInstance* const GI = GetGameInstance())
		if (UknightSaveSubsystem* const Saves = GI->GetSubsystem<UknightSaveSubsystem>())
		{
			Saves->OnActiveSlotChanged.RemoveDynamic(this, &ThisClass::HandleActiveSlotChanged);
			Saves->OnSaveFinished.RemoveDynamic(this, &ThisClass::HandleSaveFinished);
		}
	Super::NativeDestruct();
}

void UKnightMaintenanceWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	if (bMaintenanceOpen && !CanUseMaintenance()) { Close(); return; }
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (CraftingPreview) CraftingPreview->SetInteractionAllowed((!HasOpenDialog() || bEquipmentPickerOpen) && !IsTransitionActive());
	TickDetailTransition(InDeltaTime);
	TickInspection(MyGeometry, InDeltaTime);
	TickEnhancementBars(InDeltaTime);
	TickResultValues(InDeltaTime);
	if (!EntranceTransition || EntranceTransition->GetRetainerCount() == 0) UpdateNearbyEquipmentActionLayout();
	if (IsTransitionActive() && !IsTransitionExiting()) EntranceTransition->Tick(InDeltaTime);
	TickCraftingDetail(InDeltaTime);
	// Perspective last, after anything above rebuilt rows this frame.
	ProjectSidePanels(MyGeometry, InDeltaTime);
}

namespace
{
	constexpr float ResultValueDuration = .72f;
	constexpr float ResultValueFade = .44f;
	const FLinearColor ResultValueTint = KnightMaintenancePresentation::Accent;
}

void UKnightMaintenanceWidget::PulseResultValue(UTextBlock* Text)
{
	if (!Text || Text->GetText().IsEmpty()) return;
	FResultValuePulse* Pulse = ResultValuePulses.FindByPredicate(
		[Text](const FResultValuePulse& Entry) { return Entry.Text.Get() == Text; });
	if (!Pulse)
		Pulse = &ResultValuePulses.Add_GetRef({Text, FText::GetEmpty(), Text->GetColorAndOpacity(), 0.f});
	Pulse->Value = Text->GetText();
	Pulse->TimeLeft = ResultValueDuration;
	Text->SetColorAndOpacity(FSlateColor(ResultValueTint));
}

void UKnightMaintenanceWidget::TickResultValues(float DeltaTime)
{
	for (int32 Index = ResultValuePulses.Num() - 1; Index >= 0; --Index)
	{
		FResultValuePulse& Pulse = ResultValuePulses[Index];
		UTextBlock* Text = Pulse.Text.Get();
		Pulse.TimeLeft -= DeltaTime;
		if (Text && Pulse.TimeLeft > 0.f && Text->GetText().EqualTo(Pulse.Value))
		{
			const float Strength = FMath::Clamp(Pulse.TimeLeft / ResultValueFade, 0.f, 1.f);
			Text->SetColorAndOpacity(FSlateColor(FMath::Lerp(Pulse.BaseColor.GetSpecifiedColor(), ResultValueTint, Strength)));
			continue;
		}
		if (Text) Text->SetColorAndOpacity(Pulse.BaseColor);
		ResultValuePulses.RemoveAtSwap(Index);
	}
}

void UKnightMaintenanceWidget::ClearResultValues()
{
	for (const FResultValuePulse& Pulse : ResultValuePulses)
		if (UTextBlock* Text = Pulse.Text.Get()) Text->SetColorAndOpacity(Pulse.BaseColor);
	ResultValuePulses.Reset();
}

void UKnightMaintenanceWidget::BeginEntrance(UWidget* Footer, FSimpleDelegate Finished)
{
	if (!CanUseMaintenance()) return;
	if (!EntranceTransition) EntranceTransition = NewObject<UKnightMaintenanceTransition>(this);
	EntranceTransition->Begin(this, Footer, MoveTemp(Finished));
}

void UKnightMaintenanceWidget::BeginExit(UWidget* Footer, UCanvasPanel* Home, FSimpleDelegate Finished)
{
	if (!EntranceTransition) EntranceTransition = NewObject<UKnightMaintenanceTransition>(this);
	EntranceTransition->BeginExit(this, Footer, Home, MoveTemp(Finished));
}

void UKnightMaintenanceWidget::TickExit(float DeltaTime)
{
	// The parent menu ticks before its root canvas is arranged. Restoring the
	// Home contents here prevents a one-frame hole when the switcher changes.
	if (IsTransitionExiting()) EntranceTransition->Tick(DeltaTime);
}

void UKnightMaintenanceWidget::CancelTransition()
{
	if (EntranceTransition) EntranceTransition->Cancel();
}

FReply UKnightMaintenanceWidget::NativeOnMouseMove(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	if (!MouseEvent.GetCursorDelta().IsNearlyZero()) bNavigationFeedback = false;
	return Super::NativeOnMouseMove(Geometry, MouseEvent);
}

FReply UKnightMaintenanceWidget::NativeOnPreviewMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	bNavigationFeedback = false;
	return Super::NativeOnPreviewMouseButtonDown(Geometry, MouseEvent);
}

UknightProgressionSubsystem* UKnightMaintenanceWidget::GetProgression() const
{
	return GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightProgressionSubsystem>() : nullptr;
}

void UKnightMaintenanceWidget::ApplyDestinationLayout()
{
	const bool bCrafting = Destination == EKnightMaintenanceDestination::Crafting;
	const bool bEnhancement = Destination == EKnightMaintenanceDestination::Enhancement;
	// The detail glass starts dark and takes its height from the first selection (TickCraftingDetail).
	CraftingDetailAlpha = 0.f;
	CraftingDetailBottom = -1.f;
	if (MaintenanceBackdrop)
	{
		MaintenanceBackdrop->SetVisibility(bCrafting ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		MaintenanceBackdrop->SetBrushColor(bEnhancement ? FLinearColor(FColor(6, 15, 26)) : KnightMaintenancePresentation::Chamber);
		if (UCanvasPanelSlot* BackgroundSlot = Cast<UCanvasPanelSlot>(MaintenanceBackdrop->Slot))
			BackgroundSlot->SetOffsets(FMargin(0.f));
	}
	const bool bSockets = Destination == EKnightMaintenanceDestination::Sockets;
	PoseWorkstation(1.f);
	if (ArmoryLight)
	{
		ArmoryLight->SetArmory(bCrafting, CurrencyText, bEnhancement);
		ArmoryLight->SetVisibility(bSockets ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (SocketColumns) SocketColumns->SetVisibility(bSockets ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (SocketArtwork) SocketArtwork->SetVisibility(bSockets ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (EnhancementColumns) EnhancementColumns->SetVisibility(bEnhancement ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (EnhancementArtwork) EnhancementArtwork->SetVisibility(bEnhancement ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	// Detached visuals share the destination's visibility; layout is synchronized on the next tick.
	if (EnhancementPreviewHost) EnhancementPreviewHost->SetVisibility(ESlateVisibility::Hidden);
	if (UWidget* Hints = WidgetTree ? WidgetTree->FindWidget(TEXT("Panel_Hints")) : nullptr)
		Hints->SetVisibility(ESlateVisibility::Collapsed);
	if (!WidgetTree) return;
	for (bool bRight : { false, true })
		if (UWidget* Surface = WidgetTree->FindWidget(bRight ? TEXT("CraftingSurfaceRight") : TEXT("CraftingSurfaceLeft")))
			if (UCanvasPanelSlot* Cell = Cast<UCanvasPanelSlot>(Surface->Slot))
			{
				// Sockets and Upgrade keep the hinged glass. Crafting stands its glass at an angle without the flat backing
				// rectangle.
				if (UPanelWidget* Side = Cast<UPanelWidget>(Surface))
					for (UWidget* Layer : Side->GetAllChildren())
					{
						auto* Glass = Cast<UKnightHoloGlass>(Layer);
						const bool bDecor = Layer->IsA<UKnightHoloDecor>();
						if (bDecor) Layer->SetRenderOpacity(bCrafting ? 0.f : 1.f);   // the tilted page has its own header line
						// Tilted glass draws itself in perspective; the flat backing rectangle would show as a parallelogram.
						else Layer->SetRenderOpacity((bSockets || bCrafting || bEnhancement) && Glass ? 1.f : 0.f);
						if (Glass) Glass->GetSurface().Angle = KnightMaintenancePresentation::CraftingTilt;
						if (!bDecor)
							if (UCanvasPanelSlot* LayerSlot = Cast<UCanvasPanelSlot>(Layer->Slot))
								LayerSlot->SetOffsets(bCrafting ? FMargin(0.f, KnightMaintenancePresentation::CraftingGlassTop,
									0.f, KnightMaintenancePresentation::CraftingGlassBottom) : FMargin(0.f));
					}
				const float Width = bSockets ? .23f : bCrafting ? .29f : bRight ? .30f : .26f;
				Cell->SetAnchors(KnightMaintenancePresentation::ShiftSideAnchors(bRight
					? FAnchors(1.f - Width, 0.f, 1.f, 1.f) : FAnchors(0.f, 0.f, Width, 1.f), bRight));
			}
	if (UWidget* Header = WidgetTree->FindWidget(TEXT("VerticalBox_Header")))
		if (UCanvasPanelSlot* HeaderSlot = Cast<UCanvasPanelSlot>(Header->Slot))
		{
			HeaderSlot->SetAnchors(FAnchors(0.f, 0.f));
			HeaderSlot->SetPosition(bCrafting ? FVector2D(48.f, 44.f) : FVector2D(KnightMaintenancePresentation::PanelInset, 28.f));
		}
	// Crafting: one caption line over a ruler, like OPERATION on the sortie page, numbered as in the hangar menu.
	if (UTextBlock* const Caption = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("Txt_HeaderCaption"))))
	{
		const FText Title = NSLOCTEXT("knightUI", "MaintenanceTitle", "정비");
		const FText Page = bEnhancement ? LOCTEXT("EnhancementDestination", "강화")
			: bSockets ? LOCTEXT("SocketsDestination", "소켓") : LOCTEXT("CraftingDestination", "제작");
		Caption->SetText((bCrafting ? FText::Format(INVTEXT("{0}  ·  {1}  {2}"), Title,
			bEnhancement ? INVTEXT("2-2") : bSockets ? INVTEXT("2-3") : INVTEXT("2-1"), Page) : Title).ToUpper());
		Caption->SetFont(bCrafting ? FKnightHoloSurface::MakeFont(TEXT("Regular"), 14, 700) : FKnightHoloSurface::MakeFont(TEXT("Regular"), 13, 320));
		Caption->SetColorAndOpacity(bCrafting ? FSlateColor(KnightHolo::Col(KnightHolo::Accent, .85f))
			: FSlateColor(KnightMaintenancePresentation::Secondary));
	}
	for (const TCHAR* Name : { TEXT("Txt_Header"), TEXT("Img_HeaderAccent") })
		if (UWidget* const Old = WidgetTree->FindWidget(Name))
			Old->SetVisibility(bCrafting ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (UWidget* const Ruler = WidgetTree->FindWidget(TEXT("CraftingHeaderRuler")))
		Ruler->SetVisibility(bCrafting ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (UWidget* const Modes = WidgetTree->FindWidget(TEXT("Row_Categories")))
		Modes->SetVisibility(bCrafting ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	// The whole switch, frame and room included: with only its row collapsed, the frame stays as a flat line
	// at the width the crafting glass gave it.
	for (const TCHAR* Name : { TEXT("MaintenanceModeSwitchSize"), TEXT("MaintenanceModeSwitchRoom") })
		if (UWidget* const Part = WidgetTree->FindWidget(Name))
			Part->SetVisibility(bCrafting ? (Part->IsA<USpacer>() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::SelfHitTestInvisible) : ESlateVisibility::Collapsed);
	// The bottom-left key row of the sortie page; Back is the shared chip in the bottom-right corner.
	if (UWidget* const Hints = WidgetTree->FindWidget(TEXT("Panel_Hints")))
		Hints->SetVisibility(bCrafting || bEnhancement ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	CraftingHintsShown = -1;
	RefreshCraftingHints();
	if (CurrencyText)
		if (UCanvasPanelSlot* MoneySlot = Cast<UCanvasPanelSlot>(CurrencyText->Slot))
		{
			MoneySlot->SetAnchors(FAnchors(1.f, 0.f));
			MoneySlot->SetPosition(bCrafting ? FVector2D(-48.f, 42.f) : FVector2D(-KnightMaintenancePresentation::PanelInset, 48.f));
		}
	for (bool bRight : { false, true })
	{
		UBorder* Frame = Cast<UBorder>(WidgetTree->FindWidget(bRight ? TEXT("Frame_Panel_Right") : TEXT("Frame_Panel_Left")));
		UCanvasPanelSlot* FrameSlot = Frame ? Cast<UCanvasPanelSlot>(Frame->Slot) : nullptr;
		if (!FrameSlot) continue;
		Frame->SetVisibility(bCrafting ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		// These are content bounds, not additional panel fills. The glass surface
		// continues independently behind the header and footer to all outer edges.
		FrameSlot->SetAnchors(KnightMaintenancePresentation::SideContentAnchors(.29f, bRight));
		FrameSlot->SetAlignment(FVector2D::ZeroVector);
		const float Inset = KnightMaintenancePresentation::PanelInset;
		// The content ends inside the tilted glass, which stops above the hint row.
		const float Bottom = KnightMaintenancePresentation::CraftingGlassBottom + 24.f;
		// The modes moved up into the flat header; the glass and its content start below them.
		const float Top = KnightMaintenancePresentation::CraftingGlassTop + (bRight ? 52.f : 54.f);
		FrameSlot->SetOffsets(FMargin(Inset, Top, Inset, Bottom));
		FSlateBrush Brush; Brush.DrawAs = ESlateBrushDrawType::NoDrawType;
		Frame->SetBrush(Brush);
		Frame->SetPadding(FMargin(0.f));
	}
	struct FVerticalSpacing { const TCHAR* Name; float CraftingTop; float OtherTop; };
	for (const FVerticalSpacing& Spacing : {
		FVerticalSpacing{ TEXT("Img_ListLine"), 10.f, 14.f },
		FVerticalSpacing{ TEXT("List_Items"), 10.f, 12.f },
		FVerticalSpacing{ TEXT("Row_InfoTabs"), 14.f, 20.f },
		FVerticalSpacing{ TEXT("Img_InfoLine"), 8.f, 10.f },
		FVerticalSpacing{ TEXT("Switcher_Info"), 10.f, 12.f },
		FVerticalSpacing{ TEXT("Row_Actions"), 12.f, 16.f } })
	{
		if (UWidget* Widget = WidgetTree->FindWidget(Spacing.Name))
			if (UVerticalBoxSlot* VerticalSlot = Cast<UVerticalBoxSlot>(Widget->Slot))
				VerticalSlot->SetPadding(FMargin(0.f, bCrafting ? Spacing.CraftingTop : Spacing.OtherTop, 0.f, 0.f));
	}
}

bool UKnightMaintenanceWidget::CanUseMaintenance() const
{
	const auto* GI = GetGameInstance();
	const auto* Flow = GI ? GI->GetSubsystem<UKnightGameFlowSubsystem>() : nullptr;
	const auto* Saves = GI ? GI->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	return bMaintenanceOpen && Flow && Flow->CanOpenMaintenance() && Saves
		&& (Destination != EKnightMaintenanceDestination::Sockets || Flow->CanOpenSockets())
		&& MaintenanceProfileId == Saves->GetActiveSlotId();
}

bool UKnightMaintenanceWidget::Open(EKnightMaintenanceDestination InDestination, bool bStartInMaterials)
{
	const auto* GI = GetGameInstance();
	const auto* Flow = GI ? GI->GetSubsystem<UKnightGameFlowSubsystem>() : nullptr;
	if (!Flow || !Flow->CanOpenMaintenance()) { Close(); return false; }
	// Reject before cancelling/rebuilding the currently displayed maintenance screen.
	if (InDestination == EKnightMaintenanceDestination::Sockets && !Flow->CanOpenSockets()) return false;
	ClearResultValues();
	InspectionAge = 2.f;
	bMaintenanceOpen = true;
	MaintenanceProfileId = GI->GetSubsystem<UknightSaveSubsystem>()->GetActiveSlotId();
	CancelTransition();
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	ResetNearbyEquipmentAction();
	CloseCraftResult(false);
	ResetEnhancementBars();
	SelectedSocketSlot = INDEX_NONE;
	SelectedSocketItem = nullptr;
	SelectedSocketCandidateId = FPrimaryAssetId();
	SocketSelectionProfileId.Reset();
	SelectedSocketAssignmentId = FPrimaryAssetId();
	SocketFeedback = FText::GetEmpty();
	SocketSlotButtons.Reset();
	SocketCandidateButtons.Reset();
	SocketCandidateIds.Reset();
	bAwaitingSocketSave = false;
	bSocketSaveFailed = false;
	PendingSocketProfileId.Reset();
	EnhancementTargetId = FPrimaryAssetId();
	EnhancementTargetProfileId.Reset();
	EnhancementQuotedLevel = INDEX_NONE;
	UpgradeResultMessage = FText::GetEmpty();
	UpgradeSaveStatusMessage = FText::GetEmpty();
	PendingUpgradeWeaponId = FPrimaryAssetId();
	PendingUpgradeProfileId.Reset();
	bAwaitingUpgradeSave = false;
	bUpgradeSaveFailed = false;
	CloseMaterialSaleConfirmation(false);
	CloseEquipmentPicker(false);
	ShowConfirm(false, false);
	Destination = InDestination;
	ApplyDestinationLayout();
	InfoTab = InDestination == EKnightMaintenanceDestination::Crafting ? InfoMaterial : InfoSpec;
	if (Txt_Status) Txt_Status->SetText(FText::GetEmpty());
	const bool bCrafting = Destination == EKnightMaintenanceDestination::Crafting;
	for (UCommonButtonBase* const Button : { Btn_Craft.Get(), Btn_Weapon.Get(), Btn_Armor.Get() })
		if (Button) Button->SetVisibility(bCrafting ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (CurrencyText) CurrencyText->SetVisibility(ESlateVisibility::HitTestInvisible);
	RefreshCurrency();
	SetCategory(bCrafting ? (bStartInMaterials ? 4 : 0) : Destination == EKnightMaintenanceDestination::Enhancement ? 1 : 3, false);
	return true;
}

bool UKnightMaintenanceWidget::OpenEnhancementWeapon(FPrimaryAssetId WeaponId)
{
	if (!CanUseMaintenance()) return false;
	if (Destination != EKnightMaintenanceDestination::Enhancement || Category != 1 || !WeaponId.IsValid()) return false;
	SelectEnhancementWeapon(WeaponId); // Existing owned-weapon validation and detail refresh.
	if (EnhancementTargetId == WeaponId && EnhancementTargetButton) EnhancementTargetButton->SetFocus();
	return EnhancementTargetId == WeaponId;
}

void UKnightMaintenanceWidget::RestoreWeaponEquipmentSelection()
{
	if (!CanUseMaintenance()) return;
	if (Destination != EKnightMaintenanceDestination::Crafting) return;
	SetCategory(2, false);
	SelectEquipmentSlot(knightGameplayTags::Equipment_Slot_Weapon);
	if (EquipmentShortcutFocus.Index == INDEX_NONE)
		EquipmentShortcutFocus = RememberFocus(EFocusList::Equipment, MainEquipmentSlotTags().IndexOfByKey(SelectedEquipmentSlot));
	RestoreFocus(EquipmentShortcutFocus);
	EquipmentShortcutFocus = {};
}

bool UKnightMaintenanceWidget::IsEnhancementNavigationBlocked() const
{
	return Destination == EKnightMaintenanceDestination::Enhancement
		&& (bBusy || bAwaitingUpgradeSave);
}

bool UKnightMaintenanceWidget::IsMaterialQuantityInputFocused() const
{
	return IsMaterialsViewOpen() && MaterialQuantityInput
		&& (MaterialQuantityInput->HasAnyUserFocus() || MaterialQuantityInput->HasFocusedDescendants());
}

void UKnightMaintenanceWidget::Close()
{
	ClearResultValues();
	bMaintenanceOpen = false;
	MaintenanceProfileId.Reset();
	EquipmentShortcutFocus = {};
	ResetDetailTransition();
	if (CraftingPreview) CraftingPreview->ClearPreview();
	CancelTransition();
	ResetNearbyEquipmentAction();
	CloseCraftResult(false);
	ResetEnhancementBars();
	SelectedSocketCandidateId = FPrimaryAssetId();
	SocketSelectionProfileId.Reset();
	SelectedSocketAssignmentId = FPrimaryAssetId();
	SocketFeedback = FText::GetEmpty();
	SocketSlotButtons.Reset();
	SocketCandidateButtons.Reset();
	SocketCandidateIds.Reset();
	bAwaitingSocketSave = false;
	bSocketSaveFailed = false;
	PendingSocketProfileId.Reset();
	EnhancementTargetId = FPrimaryAssetId();
	EnhancementTargetProfileId.Reset();
	EnhancementQuotedLevel = INDEX_NONE;
	bAwaitingUpgradeSave = false;
	bUpgradeSaveFailed = false;
	UpgradeSaveStatusMessage = FText::GetEmpty();
	PendingUpgradeWeaponId = FPrimaryAssetId();
	PendingUpgradeProfileId.Reset();
	CloseMaterialSaleConfirmation(false);
	CloseEquipmentPicker(false);
	ShowConfirm(false, false);
	SelectedMaterialId = FPrimaryAssetId();
	MaterialEntries.Reset();
	MaterialSaleQuantity = 0;
	MaterialSaleFeedback = FText::GetEmpty();
	bMaterialSaleSaveFailureShown = false;
	bAwaitingMaterialSaleSave = false;
	SelectedEquipmentSlot = FGameplayTag();
	SelectedPart = nullptr;
	SelectedRecipe = nullptr;
	SelectedSocketItem = nullptr;
	SelectedSocketSlot = INDEX_NONE;
	UpgradeResultMessage = FText::GetEmpty();
	SetVisibility(ESlateVisibility::Collapsed);
}

UWidget* UKnightMaintenanceWidget::GetFocusButton() const
{
	if (IsCraftResultOpen()) return CraftResultBack;
	if (Destination == EKnightMaintenanceDestination::Crafting)
		return Category == 4 ? Btn_Armor.Get() : Category == 2 ? Btn_Weapon.Get() : Btn_Craft.Get();
	if (Category == 3) return SocketListButtons.IsEmpty() ? static_cast<UWidget*>(Btn_Execute.Get()) : SocketListButtons[0].Get();
	if (Category == 1) return EnhancementTargetButton.Get();
	return Entries.IsEmpty() ? static_cast<UWidget*>(Btn_Execute.Get()) : Entries[0].Get();
}

void UKnightMaintenanceWidget::SetCategory(int32 NewCategory, bool bFromPlayer)
{
	if (!CanUseMaintenance()) return;
	if (NewCategory == 3 && (!GetProgression() || !GetProgression()->IsSocketUnlocked())) return;
	if (IsCraftResultOpen()) return;
	if (HasOpenDialog() && bFromPlayer) return;
	if (Destination == EKnightMaintenanceDestination::Crafting && NewCategory != 0 && NewCategory != 2 && NewCategory != 4) return;
	if (Destination == EKnightMaintenanceDestination::Enhancement && NewCategory != 1) return;
	if (Destination == EKnightMaintenanceDestination::Sockets && NewCategory != 3) return;
	if (Category != NewCategory)
	{
		ResetEnhancementBars();
		ClearResultValues();
	}
	CloseMaterialSaleConfirmation(false);
	CloseEquipmentPicker(false);
	if (NewCategory != 4)
	{
		SelectedMaterialId = FPrimaryAssetId();
		MaterialEntries.Reset();
		MaterialSaleQuantity = 0;
		MaterialSaleFeedback = FText::GetEmpty();
	}
	if (NewCategory != 1)
	{
		EnhancementTargetId = FPrimaryAssetId();
		EnhancementTargetProfileId.Reset();
		EnhancementQuotedLevel = INDEX_NONE;
	}
	ResetNearbyEquipmentAction();
	ResetDetailTransition();
	Category = NewCategory;
	if (UTextBlock* const Heading = WidgetTree ? Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("Txt_Header"))) : nullptr)
	{
		Heading->SetText(Category == 1 ? LOCTEXT("EnhancementDestination", "강화")
			: Category == 2 ? LOCTEXT("EquipmentTab", "장비")
			: Category == 3 ? LOCTEXT("SocketsDestination", "소켓")
			: Category == 4 ? LOCTEXT("MaterialsTab", "소재")
			: LOCTEXT("CraftingDestination", "제작"));
	}
	if (CraftingPreview) CraftingPreview->ClearPreview();
	SelectedEquipmentSlot = FGameplayTag();
	EquipmentSlotButtons.Reset();
	// Enhancement is weapon-only. Equipment includes all five slots.
	if (Category == 1) Slot = knightGameplayTags::Equipment_Slot_Weapon;
	else if (!Slot.IsValid()) Slot = knightGameplayTags::Equipment_Slot_Head;
	SelectedPart = nullptr;
	SelectedRecipe = nullptr;
	if (Txt_Status) Txt_Status->SetText(FText::GetEmpty());
	SyncCraftingPreview();
	if (Category != 3)
	{
		SelectedSocketItem = nullptr;
		SelectedSocketCandidateId = FPrimaryAssetId();
		SelectedSocketSlot = INDEX_NONE;
		SocketSlotButtons.Reset();
		SocketCandidateButtons.Reset();
		SocketCandidateIds.Reset();
	}
	UpgradeResultMessage = FText::GetEmpty();
	if (UWidget* const Slots = WidgetTree ? WidgetTree->FindWidget(TEXT("Row_Slots")) : nullptr)
		Slots->SetVisibility(Category == 0 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (Btn_SlotWeapon) Btn_SlotWeapon->SetVisibility(Category == 0 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	for (UCommonButtonBase* Button : { Btn_Head.Get(), Btn_Torso.Get(), Btn_Legs.Get(), Btn_Arms.Get() })
		if (Button) Button->SetVisibility(Category == 0 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (UWidget* const Tabs = WidgetTree ? WidgetTree->FindWidget(TEXT("Row_InfoTabs")) : nullptr)
		Tabs->SetVisibility(Category == 0 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (Switcher_Info) Switcher_Info->SetVisibility(ESlateVisibility::Visible);
	if (Btn_InfoSet) Btn_InfoSet->SetVisibility(Category == 0 || Category == 3 ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	if (Btn_InfoSpec) Btn_InfoSpec->SetVisibility(Category == 3 ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	if (Btn_InfoMaterial) Btn_InfoMaterial->SetVisibility(Category == 0 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (InfoPreviousButton) InfoPreviousButton->SetVisibility(Category == 0 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (InfoNextButton) InfoNextButton->SetVisibility(Category == 0 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	InfoTab = Category == 0 ? InfoMaterial : InfoSpec;
	if (Switcher_Info)
	{
		if (Category == 4 && MaterialSalePage) Switcher_Info->SetActiveWidget(MaterialSalePage);
		else Switcher_Info->SetActiveWidgetIndex(InfoTab);
	}
	RebuildList(false);
	if (bFromPlayer && Category != 3) OnSlotFocused.ExecuteIfBound(Category == 4 || Category == 2 ? FGameplayTag() : Slot);
}

void UKnightMaintenanceWidget::SetSlot(FGameplayTag NewSlot, bool bFromPlayer)
{
	if (HasOpenDialog()) return;
	if (Category != 0) return;
	ResetDetailTransition();
	Slot = NewSlot;
	SelectedPart = nullptr;
	SelectedRecipe = nullptr;
	if (Category == 0) SetInfoTab(InfoMaterial);
	if (Txt_Status) Txt_Status->SetText(FText::GetEmpty());
	UpgradeResultMessage = FText::GetEmpty();
	RebuildList(false);
	if (bFromPlayer) OnSlotFocused.ExecuteIfBound(Slot);
}

void UKnightMaintenanceWidget::SetInfoTab(int32 NewTab)
{
	if (IsCraftResultOpen()) return;
	if (Category == 1) return; // Enhancement owns its separate quote page.
	InfoTab = Category == 0 ? (NewTab == InfoSpec ? InfoSpec : InfoMaterial)
		: Category == 1 && NewTab == InfoSet ? InfoSet : InfoSpec;
	if (Switcher_Info) Switcher_Info->SetActiveWidgetIndex(InfoTab);
	RefreshTabButtons();
	if (Category == 0) SyncCraftingPreview();
}

void UKnightMaintenanceWidget::CycleMode()
{
	if (Destination != EKnightMaintenanceDestination::Crafting || IsTransitionActive() || HasOpenDialog()) return;
	SetCategory(Category == 0 ? 2 : Category == 2 ? 4 : 0, true);
	if (UWidget* const Focus = GetFocusButton()) Focus->SetUserFocus(GetOwningPlayer());
}

void UKnightMaintenanceWidget::CycleInfoTab(int32 Direction)
{
	if (IsTransitionActive()) return;
	if (Direction == 0 || Category != 0 || bEquipmentPickerOpen || (Panel_Confirm && Panel_Confirm->IsVisible())) return;
	SetInfoTab(InfoTab == InfoMaterial ? InfoSpec : InfoMaterial);
}

void UKnightMaintenanceWidget::RefreshCurrency()
{
	if (!CurrencyText) return;
	const UknightSaveSubsystem* const Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	const UknightProgressionSubsystem* const Progression = GetProgression();
	CurrencyText->SetText(Saves && Saves->HasSelectedSlot() && Progression
		? FText::Format(LOCTEXT("CraftingMoney", "보유 돈  {0}"), FText::AsNumber(Progression->GetMoney()))
		: LOCTEXT("CraftingMoneyNoProfile", "보유 돈  —"));
}

void UKnightMaintenanceWidget::RefreshMaterialContainer()
{
	if (!List_Items || !WidgetTree) return;
	List_Items->ClearChildren();
	Entries.Reset();
	SocketListButtons.Reset();
	MaterialEntries.Reset();
	SelectedPart = nullptr;
	SelectedRecipe = nullptr;
	const UknightSaveSubsystem* const Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	const bool bHasProfile = Saves && Saves->HasSelectedSlot();
	TArray<FknightItemStack> Materials;
	const bool bLoaded = GetProgression() && GetProgression()->GetOwnedMaterials(Materials);
	bool bSelectionStillOwned = false;
	for (const FknightItemStack& Stack : Materials)
	{
		const UknightMaterialItemDefinition* const Material = Cast<UknightMaterialItemDefinition>(Stack.Item);
		if (!Material || Stack.Count <= 0) continue;
		const FPrimaryAssetId ItemId = Material->GetPrimaryAssetId();
		UKnightInventoryEntryWidget* const Row = CreateWidget<UKnightInventoryEntryWidget>(
			GetOwningPlayer(), UKnightInventoryEntryWidget::StaticClass());
		if (!Row) continue;
		Row->UseMaintenancePresentation(UKnightMaintenanceRowStyle::StaticClass());
		const FLinearColor NameColor = Material->bHardModeExclusive ? FLinearColor(FColor(255, 154, 122))
			: Material->Rarity > 1 ? FLinearColor(FColor(125, 209, 255)) : MaintenancePrimaryColor;
		Row->Configure(Material, Stack.Count, false, NameColor);
		Row->OnSelected.AddUObject(this, &ThisClass::SelectMaterial);
		Row->SetSelected(ItemId == SelectedMaterialId);
		if (UScrollBoxSlot* const SlotRow = Cast<UScrollBoxSlot>(List_Items->AddChild(Row)))
			SlotRow->SetPadding(KnightMaintenancePresentation::ListRowPadding);
		MaterialEntries.Add(Row);
		if (ItemId == SelectedMaterialId) bSelectionStillOwned = true;
	}
	if (MaterialEntries.IsEmpty())
	{
		UCommonTextBlock* const Empty = NewRowText(WidgetTree, BodyStyle(), ETextJustify::Left);
		Empty->SetText(!bHasProfile ? LOCTEXT("MaterialsNoProfile", "저장 슬롯을 선택해 주세요.")
			: bLoaded ? LOCTEXT("NoOwnedMaterials", "보유 소재가 없습니다.")
			: LOCTEXT("MaterialsUnavailable", "소재 정의를 모두 확인할 수 없습니다."));
		List_Items->AddChild(Empty);
	}
	if (!bSelectionStillOwned)
	{
		SelectedMaterialId = FPrimaryAssetId();
		MaterialSaleQuantity = 0;
	}
	else SetMaterialSaleQuantity(MaterialSaleQuantity);
	if (Txt_Status) Txt_Status->SetText(bHasProfile && !bLoaded
		? LOCTEXT("MaterialQueryIncomplete", "일부 보유 아이템 정의를 확인할 수 없습니다. 미확인 기록은 유지됩니다.") : FText::GetEmpty());
	RefreshTabButtons();
	RefreshMaterialDetails();
}

const UknightMaterialItemDefinition* UKnightMaintenanceWidget::GetSelectedMaterial() const
{
	for (const UKnightInventoryEntryWidget* const Row : MaterialEntries)
		if (Row && Row->GetItem() && Row->GetItem()->GetPrimaryAssetId() == SelectedMaterialId)
			return Cast<UknightMaterialItemDefinition>(Row->GetItem());
	return nullptr;
}

void UKnightMaintenanceWidget::SelectMaterial(const UknightItemDefinition* Item)
{
	if (Category != 4 || bMaterialSaleConfirmOpen || bBusy) return;
	const UknightMaterialItemDefinition* const Material = Cast<UknightMaterialItemDefinition>(Item);
	const FPrimaryAssetId NewId = Material ? Material->GetPrimaryAssetId() : FPrimaryAssetId();
	if (NewId != SelectedMaterialId)
	{
		SelectedMaterialId = NewId;
		MaterialSaleQuantity = NewId.IsValid() ? 1 : 0;
		MaterialSaleFeedback = FText::GetEmpty();
	}
	for (UKnightInventoryEntryWidget* const Row : MaterialEntries)
		if (Row && Row->GetItem()) Row->SetSelected(Row->GetItem()->GetPrimaryAssetId() == SelectedMaterialId);
	RefreshMaterialDetails();
}

void UKnightMaintenanceWidget::SetMaterialSaleQuantity(int32 Quantity)
{
	const UknightMaterialItemDefinition* const Material = GetSelectedMaterial();
	const int32 Owned = Material && GetProgression() ? GetProgression()->GetItemCount(Material) : 0;
	MaterialSaleQuantity = Owned > 0 ? FMath::Clamp(Quantity, 1, Owned) : 0;
	if (MaterialQuantityInput) MaterialQuantityInput->SetText(MaterialSaleQuantity > 0
		? FText::AsNumber(MaterialSaleQuantity) : FText::GetEmpty());
	RefreshMaterialDetails();
}

void UKnightMaintenanceWidget::SetMaterialSaleQuantityToMax()
{
	if (Category != 4 || bMaterialSaleConfirmOpen || bBusy) return;
	const UknightMaterialItemDefinition* const Material = GetSelectedMaterial();
	SetMaterialSaleQuantity(Material && GetProgression() ? GetProgression()->GetItemCount(Material) : 0);
}

bool UKnightMaintenanceWidget::HandleCraftingShortcutKey(const FKey& Key)
{
	// Upgrade: Y runs the upgrade of the picked weapon, as its action chip shows.
	if (Destination == EKnightMaintenanceDestination::Enhancement)
	{
		if (!KnightMaintenanceShortcuts::Enhance.Matches(Key) || HasOpenDialog()) return false;
		if (UpgradeButton && UpgradeButton->GetIsEnabled() && !UpgradeButton->GetLocked()) RequestWeaponUpgrade();
		return true;
	}
	// Sockets: Y equips (or replaces) and X empties the picked slot, as the plate's chips show.
	if (Destination == EKnightMaintenanceDestination::Sockets)
	{
		const bool bEquip = KnightMaintenanceShortcuts::SocketEquip.Matches(Key);
		if ((!bEquip && !KnightMaintenanceShortcuts::SocketUnequip.Matches(Key)) || HasOpenDialog()) return false;
		UCommonButtonBase* const Button = bEquip ? SocketEquipButton.Get() : SocketUnequipButton.Get();
		if (Button && Button->IsVisible() && Button->GetIsEnabled() && !Button->GetLocked())
		{
			if (bEquip) RequestSocketEquip(true); else RequestSocketUnequip(true);
		}
		return true;
	}
	// Equipment: Y enhances the weapon in the picked slot, as its chip shows.
	if (Category == 2 && KnightMaintenanceShortcuts::Enhance.Matches(Key) && !HasOpenDialog())
	{
		if (EquipmentEnhanceButton && EquipmentEnhanceButton->IsVisible()) RequestNearbyWeaponEnhancement();
		return EquipmentEnhanceButton && EquipmentEnhanceButton->IsVisible();
	}
	if (Category != 4 || !SelectedMaterialId.IsValid() || HasOpenDialog() || IsMaterialQuantityInputFocused()) return false;
	// The mode tabs keep Left/Right while one of them has focus.
	for (const UCommonButtonBase* const Mode : { Btn_Craft.Get(), Btn_Weapon.Get(), Btn_Armor.Get() })
		if (Mode && (Mode->HasAnyUserFocus() || Mode->HasFocusedDescendants())) return false;
	using namespace KnightMenuHints;
	if (Left.Matches(Key) || Key == EKeys::A) { ChangeMaterialSaleQuantity(-1); return true; }
	if (Right.Matches(Key) || Key == EKeys::D) { ChangeMaterialSaleQuantity(1); return true; }
	if (KnightMaintenanceShortcuts::SellAll.Matches(Key)) { SetMaterialSaleQuantityToMax(); return true; }
	return false;
}

void UKnightMaintenanceWidget::ChangeMaterialSaleQuantity(int32 Delta)
{
	if (Category == 4 && !bMaterialSaleConfirmOpen && !bBusy)
		SetMaterialSaleQuantity(MaterialSaleQuantity + Delta);
}

void UKnightMaintenanceWidget::HandleMaterialQuantityCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	if (Category != 4 || bMaterialSaleConfirmOpen || bBusy) return;
	const UknightMaterialItemDefinition* const Material = GetSelectedMaterial();
	const int32 Owned = Material && GetProgression() ? GetProgression()->GetItemCount(Material) : 0;
	int32 Parsed = 0;
	if (!LexTryParseString(Parsed, *Text.ToString().TrimStartAndEnd()) || Parsed < 1 || Parsed > Owned)
	{
		MaterialSaleFeedback = LOCTEXT("MaterialInvalidQuantity", "보유 수량 안에서 판매 수량을 입력하세요.");
		SetMaterialSaleQuantity(MaterialSaleQuantity);
		return;
	}
	MaterialSaleFeedback = FText::GetEmpty();
	SetMaterialSaleQuantity(Parsed);
}

void UKnightMaintenanceWidget::RefreshMaterialDetails()
{
	if (Category != 4) return;
	const UknightMaterialItemDefinition* const Material = GetSelectedMaterial();
	UknightProgressionSubsystem* const Progression = GetProgression();
	const int32 Owned = Material && Progression ? Progression->GetItemCount(Material) : 0;
	if (Material && Owned > 0 && (MaterialSaleQuantity < 1 || MaterialSaleQuantity > Owned))
		MaterialSaleQuantity = FMath::Clamp(MaterialSaleQuantity, 1, Owned);
	if (MaterialQuantityInput)
	{
		MaterialQuantityInput->SetIsEnabled(Material && Owned > 0);
		MaterialQuantityInput->SetText(Material && Owned > 0 ? FText::AsNumber(MaterialSaleQuantity) : FText::GetEmpty());
	}
	if (Txt_PartName) Txt_PartName->SetText(!Material ? LOCTEXT("MaterialSelectPrompt", "소재를 선택하세요.")
		: Material->DisplayName.IsEmpty() ? LOCTEXT("MaterialNameMissing", "이름 미설정") : Material->DisplayName);
	if (Txt_PartState)
	{
		Txt_PartState->SetText(Material ? FText::Format(LOCTEXT("MaterialOwned", "보유 {0}개 · 희귀도 {1}"), Owned, Material->Rarity)
			: FText::GetEmpty());
		Txt_PartState->SetVisibility(Material ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (Txt_PartDesc)
	{
		Txt_PartDesc->SetText(Material ? (Material->Description.IsEmpty() ? LOCTEXT("MaterialDescriptionMissing", "설명 미설정")
			: Material->Description) : FText::GetEmpty());
		Txt_PartDesc->SetVisibility(Material ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (Img_Selected)
	{
		UTexture2D* const Icon = Material ? Material->Icon.LoadSynchronous() : nullptr;
		if (Icon) Img_Selected->SetBrushFromTexture(Icon, true);
		Img_Selected->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (UWidget* Thumbnail = WidgetTree ? WidgetTree->FindWidget(TEXT("SelectedImageFrame")) : nullptr)
			Thumbnail->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (UWidget* Summary = GetWidgetFromName(TEXT("CraftingModifiers"))) Summary->SetVisibility(ESlateVisibility::Collapsed);
	if (Txt_Bonus) Txt_Bonus->SetVisibility(ESlateVisibility::Collapsed);
	if (Btn_Unequip) Btn_Unequip->SetVisibility(ESlateVisibility::Collapsed);
	if (MaterialOwnedText) MaterialOwnedText->SetText(Material
		? FText::Format(LOCTEXT("MaterialSaleSelected", "선택 소재 · 보유 {0}개"), Owned)
		: LOCTEXT("MaterialSaleChoose", "왼쪽 목록에서 소재를 선택하세요."));
	if (MaterialUnitPriceText) MaterialUnitPriceText->SetText(Material && Material->bSellable && Material->SellPrice > 0
		? FText::Format(LOCTEXT("MaterialSaleUnitPrice", "개당 판매 가격: {0}"), FText::AsNumber(Material->SellPrice))
		: Material ? LOCTEXT("MaterialNotSellable", "판매 불가") : FText::GetEmpty());
	FKnightMaterialSaleReceipt Quote;
	const bool bCanSell = !bBusy && !bMaterialSaleConfirmOpen && Material && Progression
		&& Progression->GetMaterialSaleQuote(SelectedMaterialId, MaterialSaleQuantity, Quote);
	if (MaterialTotalText) MaterialTotalText->SetText(bCanSell
		? FText::Format(LOCTEXT("MaterialSaleTotal", "총 판매 금액: {0}"), FText::AsNumber(Quote.TotalMoney))
		: Material ? LOCTEXT("MaterialSaleTotalUnknown", "총 판매 금액: —") : FText::GetEmpty());
	if (MaterialFeedbackText) MaterialFeedbackText->SetText(MaterialSaleFeedback);
	if (Btn_Execute)
	{
		SetButtonLabel(Btn_Execute, LOCTEXT("MaterialSaleAction", "판매"));
		Btn_Execute->SetVisibility(ESlateVisibility::Visible);
		ExecuteLockReason = !Material ? LOCTEXT("MaterialPickFirst", "판매할 소재를 선택하세요.")
			: !Material->bSellable || Material->SellPrice <= 0 ? LOCTEXT("MaterialCannotSell", "판매 불가")
			: !bCanSell ? LOCTEXT("MaterialSaleBlocked", "수량 또는 저장 상태를 확인하세요.") : FText::GetEmpty();
		SetButtonLocked(Btn_Execute, !ExecuteLockReason.IsEmpty(), ExecuteLockReason);
	}
}

void UKnightMaintenanceWidget::OpenMaterialSaleConfirmation()
{
	if (!CanUseMaintenance()) return;
	if (Category != 4 || bBusy || bMaterialSaleConfirmOpen || !Panel_Confirm) return;
	const UknightMaterialItemDefinition* const Material = GetSelectedMaterial();
	const UknightSaveSubsystem* const Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	int32 Requested = 0;
	const FString Raw = MaterialQuantityInput ? MaterialQuantityInput->GetText().ToString().TrimStartAndEnd() : FString();
	const int32 Owned = Material && GetProgression() ? GetProgression()->GetItemCount(Material) : 0;
	if (!Material || !Saves || !Saves->CanStartAtomicTransaction()
		|| !LexTryParseString(Requested, *Raw) || Requested < 1 || Requested > Owned)
	{
		MaterialSaleFeedback = LOCTEXT("MaterialSaleInvalidRequest", "소재 보유량, 입력 수량 또는 저장 상태를 확인하세요.");
		RefreshMaterialDetails();
		return;
	}
	FKnightMaterialSaleReceipt Quote;
	if (!GetProgression()->GetMaterialSaleQuote(SelectedMaterialId, Requested, Quote))
	{
		MaterialSaleFeedback = LOCTEXT("MaterialSaleQuoteRejected", "판매 불가: 소재 정의와 수량을 확인하세요.");
		RefreshMaterialDetails();
		return;
	}
	MaterialSaleQuantity = Requested;
	PendingMaterialId = SelectedMaterialId;
	PendingMaterialQuantity = Requested;
	PendingMaterialProfileId = Saves->GetActiveSlotId();
	bMaterialSaleConfirmOpen = true;
	if (Txt_ConfirmTitle) Txt_ConfirmTitle->SetText(LOCTEXT("MaterialSaleConfirmTitle", "소재 판매"));
	if (Txt_ConfirmBody) Txt_ConfirmBody->SetText(FText::Format(
		LOCTEXT("MaterialSaleConfirmBody", "{0} {1}개를 {2}에 판매하시겠습니까?"),
		Material->DisplayName.IsEmpty() ? LOCTEXT("MaterialNameMissingConfirm", "이름 미설정") : Material->DisplayName,
		Requested, FText::AsNumber(Quote.TotalMoney)));
	SetButtonLabel(Btn_ConfirmOk, LOCTEXT("MaterialSaleConfirmButton", "판매"));
	ShowConfirm(true);
}

void UKnightMaintenanceWidget::RestoreMaterialFocus()
{
	if (!GetOwningPlayer()) return;
	for (UKnightInventoryEntryWidget* const Row : MaterialEntries)
		if (Row && Row->GetItem() && Row->GetItem()->GetPrimaryAssetId() == SelectedMaterialId && Row->GetButton())
		{
			Row->GetButton()->SetUserFocus(GetOwningPlayer());
			return;
		}
	if (Btn_Armor) Btn_Armor->SetUserFocus(GetOwningPlayer());
}

void UKnightMaintenanceWidget::CloseMaterialSaleConfirmation(bool bRestoreFocus)
{
	if (!bMaterialSaleConfirmOpen) return;
	bMaterialSaleConfirmOpen = false;
	PendingMaterialId = FPrimaryAssetId();
	PendingMaterialQuantity = 0;
	PendingMaterialProfileId.Reset();
	ShowConfirm(false);
	SetButtonLabel(Btn_ConfirmOk, LOCTEXT("ConfirmCraftLabel", "제작"));
	if (bRestoreFocus) RestoreMaterialFocus();
	RefreshMaterialDetails();
}

void UKnightMaintenanceWidget::ConfirmMaterialSale()
{
	if (!CanUseMaintenance()) return;
	if (!bMaterialSaleConfirmOpen || bBusy || Category != 4) return;
	UknightProgressionSubsystem* const Progression = GetProgression();
	const UknightSaveSubsystem* const Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	const UknightMaterialItemDefinition* const Material = GetSelectedMaterial();
	FKnightMaterialSaleReceipt Quote;
	if (!Progression || !Saves || !Saves->CanStartAtomicTransaction()
		|| Saves->GetActiveSlotId() != PendingMaterialProfileId
		|| !Material || SelectedMaterialId != PendingMaterialId
		|| PendingMaterialQuantity < 1 || Progression->GetItemCount(Material) < PendingMaterialQuantity
		|| !Progression->GetMaterialSaleQuote(PendingMaterialId, PendingMaterialQuantity, Quote))
	{
		CloseMaterialSaleConfirmation(true);
		MaterialSaleFeedback = LOCTEXT("MaterialSaleStale", "보유량이나 저장 슬롯이 바뀌었습니다. 다시 확인하세요.");
		RefreshMaterialContainer();
		return;
	}
	bBusy = true; // CommitChange broadcasts synchronously; rebuild exactly once after SellMaterial returns.
	FKnightMaterialSaleReceipt Receipt;
	const bool bSold = Progression->SellMaterial(PendingMaterialId, PendingMaterialQuantity, Receipt);
	bBusy = false;
	CloseMaterialSaleConfirmation(false);
	if (bSold)
	{
		bAwaitingMaterialSaleSave = true;
		bMaterialSaleSaveFailureShown = false;
		MaterialSaleFeedback = FText::Format(LOCTEXT("MaterialSaleSuccess", "{0}개 판매 완료 · +{1}"),
			Receipt.Count, FText::AsNumber(Receipt.TotalMoney));
	}
	else MaterialSaleFeedback = LOCTEXT("MaterialSaleRejected", "판매하지 못했습니다. 소재·수량·저장 상태를 확인하세요.");
	RefreshCurrency();
	RefreshMaterialContainer();
	RestoreMaterialFocus();
}

void UKnightMaintenanceWidget::RefreshTabButtons()
{
	const auto Select = [](UCommonButtonBase* Button, bool bSelected) { SetSelected(Button, bSelected); };

	Select(Btn_Craft, Category == 0);
	Select(Btn_Weapon, Category == 2);
	Select(Btn_Armor, Category == 4);
	// The lit mode reads first; the other two stay legible as the switch's other positions.
	for (const TPair<UCommonButtonBase*, int32> Mode : { TPair<UCommonButtonBase*, int32>(Btn_Craft.Get(), 0),
		TPair<UCommonButtonBase*, int32>(Btn_Weapon.Get(), 2), TPair<UCommonButtonBase*, int32>(Btn_Armor.Get(), 4) })
		if (UTextBlock* const Label = Mode.Key ? Cast<UTextBlock>(Mode.Key->GetWidgetFromName(TEXT("Txt_Label"))) : nullptr)
			Label->SetColorAndOpacity(FSlateColor(Category == Mode.Value ? KnightMaintenancePresentation::Highlight : Mist));
	Select(Btn_Head, Category == 0 && Slot == knightGameplayTags::Equipment_Slot_Head);
	Select(Btn_Torso, Category == 0 && Slot == knightGameplayTags::Equipment_Slot_Torso);
	Select(Btn_Legs, Category == 0 && Slot == knightGameplayTags::Equipment_Slot_Legs);
	Select(Btn_Arms, Category == 0 && Slot == knightGameplayTags::Equipment_Slot_Arms);
	Select(Btn_SlotWeapon, Category == 0 && Slot == knightGameplayTags::Equipment_Slot_Weapon);
	Select(Btn_InfoSpec, InfoTab == InfoSpec);
	Select(Btn_InfoSet, InfoTab == InfoSet);
	Select(Btn_InfoMaterial, InfoTab == InfoMaterial);
}

void UKnightMaintenanceWidget::RebuildList(bool bRestoreFocus)
{
	if (!List_Items) return;
	if (Category == 2) { RebuildEquipmentSlots(bRestoreFocus); return; }
	if (Category == 1) { RebuildEnhancementTarget(bRestoreFocus); return; }
	if (Category == 3) { RebuildSocketList(); return; }
	if (Category == 4) { RefreshMaterialContainer(); return; }
	const bool bExcludedSelection = Category == 0 && IsExcludedCraftingRecipe(SelectedRecipe.Get());
	if (bExcludedSelection)
	{
		ShowConfirm(false, false);
		SelectedPart = nullptr;
		SelectedRecipe = nullptr;
		SetInfoTab(InfoMaterial);
		if (Txt_Status) Txt_Status->SetText(FText::GetEmpty());
		if (Txt_ConfirmTitle) Txt_ConfirmTitle->SetText(FText::GetEmpty());
		if (Txt_ConfirmBody) Txt_ConfirmBody->SetText(FText::GetEmpty());
	}
	const FFocusReturn Focus = bRestoreFocus ? RememberFocus(EFocusList::Crafting) : FFocusReturn();
	List_Items->ClearChildren();
	Entries.Reset();
	SocketListButtons.Reset();
	const auto* Catalog = UknightEquipmentSettings::LoadCatalog();
	UknightProgressionSubsystem* Progression = GetProgression();
	const knightEquipmentStats::FLoadout EffectiveLoadout = knightEquipmentStats::ReadLoadout(Progression, Catalog);
	const TSubclassOf<UKnightMaintenanceEntryWidget> EntryClass = UKnightMaintenanceEntryWidget::GetSharedWidgetClass();
	if (!EntryClass) { if (Txt_Status) Txt_Status->SetText(LOCTEXT("NoEntryClass", "장비 목록 위젯이 없습니다.")); return; }
	auto AddEntry = [this, EntryClass, Progression, &EffectiveLoadout](const UknightPartItemDefinition* Part, const UknightCraftRecipeDefinition* Recipe)
	{
		if (!Part) return;
		UKnightMaintenanceEntryWidget* Entry = CreateWidget<UKnightMaintenanceEntryWidget>(GetOwningPlayer(), EntryClass);
		if (!Entry) return;
		const int32 Owned = Progression ? Progression->GetItemCount(Part) : 0;
		EKnightMaintenanceEntryState State = EKnightMaintenanceEntryState::Owned;
		if (Recipe) State = !(Progression && Progression->IsCraftRecipeUnlocked(Recipe)) ? EKnightMaintenanceEntryState::Locked
			: Owned > 0 ? EKnightMaintenanceEntryState::Owned
			: Progression && Progression->CanCraftPart(Recipe) ? EKnightMaintenanceEntryState::Craftable : EKnightMaintenanceEntryState::MissingMaterials;
		else if (EffectiveLoadout.FindRef(Part->SlotTag) == Part) State = EKnightMaintenanceEntryState::Equipped;
		Entry->SetEntry(Part, Recipe, State, Owned);
		StyleCraftingEntry(Entry);
		Entry->SetMinDimensions(0, 94);
		Entry->OnClicked().AddUObject(this, &ThisClass::HandleEntryClicked, Entry);
		Entry->OnEntryFocused.BindUObject(this, &ThisClass::HandleEntryFocused);
		// 오른쪽 여백: 스크롤바 자리.
		if (UScrollBoxSlot* EntrySlot = Cast<UScrollBoxSlot>(List_Items->AddChild(Entry))) EntrySlot->SetPadding(KnightMaintenancePresentation::ListRowPadding);
		Entries.Add(Entry);
	};
	if (Category == 0 && Catalog)
	{
		for (const UknightCraftRecipeDefinition* Recipe : Catalog->Recipes)
			if (Recipe && !IsExcludedCraftingRecipe(Recipe) && Recipe->Result && Recipe->Result->SlotTag == Slot)
				AddEntry(Recipe->Result, Recipe);

		// The starting weapon can be inspected alongside the craftable weapons.
		if (Slot == knightGameplayTags::Equipment_Slot_Weapon && Catalog->DefaultLoadout)
		{
			for (const UknightPartItemDefinition* Part : Catalog->DefaultLoadout->Parts)
			{
				if (!Part || Part->SlotTag != Slot) continue;
				const bool bListed = Entries.ContainsByPredicate([Part](const UKnightMaintenanceEntryWidget* Row)
					{ return Row->GetPart() == Part; });
				if (!bListed) AddEntry(Part, nullptr);
			}
		}
	}
	else if (Category != 0 && Progression)
	{
		TSet<const UknightPartItemDefinition*> Seen;
		TArray<FknightItemStack> Owned;
		Progression->GetOwnedItems(Owned);
		// 장착 장비 먼저, 나머지는 보유 순.
		if (const UknightPartItemDefinition* Equipped = EffectiveLoadout.FindRef(Slot))
		{
			Seen.Add(Equipped);
			AddEntry(Equipped, nullptr);
		}
		for (const FknightItemStack& Stack : Owned)
		{
			const UknightPartItemDefinition* Part = Cast<UknightPartItemDefinition>(Stack.Item);
			if (Part && Part->SlotTag == Slot && Stack.Count > 0 && !Seen.Contains(Part))
			{
				Seen.Add(Part);
				AddEntry(Part, nullptr);
			}
		}
	}
	// 다시 만든 뒤에도 선택 유지.
	UKnightMaintenanceEntryWidget* Reselect = nullptr;
	for (UKnightMaintenanceEntryWidget* Entry : Entries)
		if (Entry && SelectedPart && Entry->GetPart() == SelectedPart && Entry->GetRecipe() == SelectedRecipe) Reselect = Entry;
	if (!Reselect)
	{
		SelectedPart = nullptr;
		SelectedRecipe = nullptr;
	}
	for (UKnightMaintenanceEntryWidget* Entry : Entries)
		SetSelected(Entry, Entry == Reselect);
	if (Txt_Status && Entries.IsEmpty()) Txt_Status->SetText(LOCTEXT("EmptyList", "표시할 장비가 없습니다."));
	RefreshTabButtons();
	RefreshDetails();
	RestoreFocus(Focus);
	if (bExcludedSelection && Btn_Craft) Btn_Craft->SetFocus();
}

const UknightWeaponItemDefinition* UKnightMaintenanceWidget::GetEnhancementTarget(bool& bComplete) const
{
	bComplete = false;
	const UknightSaveSubsystem* Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	if (!GetProgression() || !Saves || !Saves->HasSelectedSlot()) return nullptr;
	TArray<FknightItemStack> Owned;
	bComplete = GetProgression()->GetOwnedWeapons(Owned);
	if (EnhancementTargetProfileId != Saves->GetActiveSlotId()) return nullptr;
	for (const FknightItemStack& Stack : Owned)
		if (Stack.Count > 0 && Stack.Item && Stack.Item->GetPrimaryAssetId() == EnhancementTargetId)
			return Cast<UknightWeaponItemDefinition>(Stack.Item);
	return nullptr;
}

void UKnightMaintenanceWidget::RebuildEnhancementTarget(bool bRestoreFocus)
{
	if (!EnhancementOwnedList || !WidgetTree) return;
	const FFocusReturn Focus = bRestoreFocus ? RememberFocus(EFocusList::Enhancement) : FFocusReturn();
	const float Scroll = EnhancementOwnedList->GetScrollOffset();
	EnhancementOwnedList->ClearChildren(); EnhancementWeaponRows.Reset(); EnhancementTargetButton = nullptr;
	bool bComplete = false;
	const UknightWeaponItemDefinition* Weapon = GetEnhancementTarget(bComplete);
	if (bComplete && EnhancementTargetId.IsValid() && !Weapon)
	{
		ResetEnhancementBars();
		ClearResultValues();
		EnhancementTargetId = FPrimaryAssetId(); EnhancementTargetProfileId.Reset(); EnhancementQuotedLevel = INDEX_NONE;
		UpgradeResultMessage = FText::GetEmpty();
	}
	UknightProgressionSubsystem* Progression = GetProgression();
	const UknightSaveSubsystem* Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	const FString Profile = Saves ? Saves->GetActiveSlotId() : FString();
	TArray<FknightItemStack> Owned;
	if (Progression) bComplete = Progression->GetOwnedWeapons(Owned);
	TArray<FKnightMainEquipmentSlot> EquipmentSlots;
	if (Progression) Progression->GetMainEquipmentSlots(EquipmentSlots);
	const FKnightMainEquipmentSlot* WeaponSlot = EquipmentSlots.FindByPredicate([](const FKnightMainEquipmentSlot& Slot)
		{ return Slot.SlotTag == knightGameplayTags::Equipment_Slot_Weapon; });
	const UknightPartItemDefinition* EquippedWeapon = WeaponSlot ? WeaponSlot->Part.Get() : nullptr;
	const auto RowClass = UKnightMaintenanceEntryWidget::GetSharedWidgetClass();
	for (const FknightItemStack& Stack : Owned)
	{
		const UknightWeaponItemDefinition* Item = Cast<UknightWeaponItemDefinition>(Stack.Item);
		if (!Item || Stack.Count <= 0 || !RowClass) continue;
		UKnightMaintenanceEntryWidget* Row = CreateWidget<UKnightMaintenanceEntryWidget>(GetOwningPlayer(), RowClass);
		if (!Row) continue;
		Row->SetEntry(Item, nullptr, EKnightMaintenanceEntryState::Owned, Stack.Count);
		UKnightMaintenanceStateExtension::SetEquipped(Row, EquippedWeapon && EquippedWeapon->GetPrimaryAssetId() == Item->GetPrimaryAssetId());
		const FPrimaryAssetId Id = Item->GetPrimaryAssetId();
		Row->OnClicked().AddWeakLambda(this, [this, Id, Profile]()
		{
			const auto* Current = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
			if (Current && Current->GetActiveSlotId() == Profile) SelectEnhancementWeapon(Id);
		});
		if (UTextBlock* Level = Cast<UTextBlock>(Row->GetWidgetFromName(TEXT("Txt_State"))))
		{
			if (UCommonTextBlock* StyledLevel = Cast<UCommonTextBlock>(Level)) StyledLevel->SetStyle(nullptr);
			FSlateFontInfo Font = Level->GetFont(); Font.Size = 16; Level->SetFont(Font);
			Level->SetText(FText::Format(LOCTEXT("OwnedUpgradeLevel", "+{0}"), Progression->GetUpgradeLevel(Item)));
			Level->SetColorAndOpacity(FSlateColor(KnightMaintenancePresentation::Highlight));
		}
		if (UBorder* Badge = Cast<UBorder>(Row->GetWidgetFromName(TEXT("Border_Badge"))))
		{
			FSlateBrush Brush = Badge->Background; Brush.DrawAs = ESlateBrushDrawType::NoDrawType; Badge->SetBrush(Brush);
		}
		UImage* Icon = Cast<UImage>(Row->GetWidgetFromName(TEXT("Img_Icon")));
		if (USizeBox* IconFrame = Cast<USizeBox>(Row->GetWidgetFromName(TEXT("IconFrame"))))
		{
			IconFrame->SetWidthOverride(76.f); IconFrame->SetHeightOverride(76.f);
			IconFrame->SetVisibility(Item->Icon.IsNull() ? ESlateVisibility::Hidden : ESlateVisibility::SelfHitTestInvisible);
		}
		if (Icon)
			if (UBorder* IconBorder = Cast<UBorder>(Icon->GetParent()))
			{
				Icon->RemoveFromParent();
				UScaleBox* Fit = Row->WidgetTree->ConstructWidget<UScaleBox>(); Fit->SetStretch(EStretch::ScaleToFit);
				IconBorder->SetContent(Fit); Fit->AddChild(Icon);
				if (UTexture2D* Texture = Item->Icon.LoadSynchronous()) Icon->SetBrushFromTexture(Texture, true);
			}
		if (UScrollBoxSlot* Cell = Cast<UScrollBoxSlot>(EnhancementOwnedList->AddChild(Row))) Cell->SetPadding(KnightMaintenancePresentation::ListRowPadding);
		if (UpgradeButton) Row->SetNavigationRuleExplicit(EUINavigation::Right, UpgradeButton);
		EnhancementWeaponRows.Add(Row);
		SetSelected(Row, Id == EnhancementTargetId);
		if (!EnhancementTargetButton || Id == EnhancementTargetId) EnhancementTargetButton = Row;
	}
	EnhancementOwnedList->SetScrollOffset(Scroll);
	if (EnhancementListStatus) EnhancementListStatus->SetText(!bComplete
		? LOCTEXT("EnhancementOwnedIncomplete", "보유 무기 정의를 모두 확인할 수 없습니다. 저장 기록은 유지됩니다.")
		: Owned.IsEmpty() ? LOCTEXT("EnhancementNoWeapons", "보유 무기가 없습니다.")
		: FText::GetEmpty());
	RefreshEnhancementDetails();
	RestoreFocus(Focus);
}

void UKnightMaintenanceWidget::SelectEnhancementWeapon(FPrimaryAssetId WeaponId)
{
	if (Category != 1 || bBusy || (Panel_Confirm && Panel_Confirm->IsVisible())) return;
	const auto* Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	TArray<FknightItemStack> Owned;
	if (!Saves || !Saves->HasSelectedSlot() || !GetProgression() || !GetProgression()->GetOwnedWeapons(Owned)) return;
	const bool bOwned = Owned.ContainsByPredicate([WeaponId](const FknightItemStack& Stack)
		{ return Stack.Count > 0 && Stack.Item && Stack.Item->IsA<UknightWeaponItemDefinition>() && Stack.Item->GetPrimaryAssetId() == WeaponId; });
	if (!bOwned) return;
	if (EnhancementBarPhase != EEnhancementBarPhase::Idle && WeaponId == EnhancementTargetId) return;
	const bool bNewTarget = EnhancementTargetId != WeaponId;
	ResetEnhancementBars();
	if (bNewTarget) ClearResultValues();
	EnhancementTargetId = WeaponId; EnhancementTargetProfileId = Saves->GetActiveSlotId();
	UpgradeResultMessage = FText::GetEmpty(); UpgradeSaveStatusMessage = FText::GetEmpty();
	for (UKnightMaintenanceEntryWidget* Row : EnhancementWeaponRows)
		if (Row && Row->GetPart())
		{
			const bool bSelected = Row->GetPart()->GetPrimaryAssetId() == WeaponId;
			SetSelected(Row, bSelected); if (bSelected) EnhancementTargetButton = Row;
		}
	RefreshEnhancementDetails();
	if (bNewTarget)
	{
		if (EnhancementDetailPage) EnhancementDetailPage->ScrollToStart();
		StartDetailTransition();
	}
}

void UKnightMaintenanceWidget::RebuildEquipmentSlots(bool bRestoreFocus)
{
	if (!List_Items || !WidgetTree) return;
	const bool bActionFocused = bRestoreFocus && EquipmentReplaceButton
		&& (EquipmentReplaceButton->HasAnyUserFocus() || EquipmentReplaceButton->HasFocusedDescendants());
	const FFocusReturn Focus = bRestoreFocus ? RememberFocus(EFocusList::Equipment, bActionFocused
		? MainEquipmentSlotTags().IndexOfByKey(SelectedEquipmentSlot) : INDEX_NONE) : FFocusReturn();
	ResetNearbyEquipmentAction();
	List_Items->ClearChildren();
	EquipmentSlotButtons.Reset();
	Entries.Reset();
	SocketListButtons.Reset();
	TArray<FKnightMainEquipmentSlot> Slots;
	const bool bComplete = GetProgression() && GetProgression()->GetMainEquipmentSlots(Slots);
	const TSubclassOf<UCommonButtonBase> ButtonClass = LoadClass<UCommonButtonBase>(nullptr,
		TEXT("/Game/Knight/UI/Common/WBP_KnightButton.WBP_KnightButton_C"));
	if (!ButtonClass || !GetOwningPlayer())
	{
		if (Txt_Status) Txt_Status->SetText(LOCTEXT("EquipmentButtonMissing", "장비 슬롯 버튼을 불러올 수 없습니다."));
		return;
	}
	if (!EquipmentReplaceButton)
	{
		EquipmentReplaceButton = CreateWidget<UCommonButtonBase>(GetOwningPlayer(), ButtonClass, TEXT("EquipmentNearbyReplace"));
		KnightMaintenancePresentation::ConfigureButton(EquipmentReplaceButton, false);
		KnightMaintenancePresentation::MakeActionChip(EquipmentReplaceButton, nullptr);
		EquipmentReplaceButton->OnClicked().AddUObject(this, &ThisClass::RequestNearbyEquipmentReplacement);
		EquipmentReplaceButton->OnLockClicked().AddWeakLambda(this, [this]()
		{
			if (Category == 2 && EquipmentReplaceTarget == SelectedEquipmentSlot && Txt_Status)
				Txt_Status->SetText(ExecuteLockReason);
		});
		// The slot's actions sit with the slot's details in the right panel's action row, left of Unequip.
		AddEquipmentAction(EquipmentReplaceButton);
	}
	if (!EquipmentEnhanceButton)
	{
		EquipmentEnhanceButton = CreateWidget<UCommonButtonBase>(GetOwningPlayer(), ButtonClass, TEXT("EquipmentNearbyEnhance"));
		KnightMaintenancePresentation::ConfigureButton(EquipmentEnhanceButton, false);
		KnightMaintenancePresentation::MakeActionChip(EquipmentEnhanceButton, &KnightMaintenanceShortcuts::Enhance);
		SetButtonLabel(EquipmentEnhanceButton, LOCTEXT("EquipmentNearbyEnhance", "강화"));
		EquipmentEnhanceButton->OnClicked().AddUObject(this, &ThisClass::RequestNearbyWeaponEnhancement);
		AddEquipmentAction(EquipmentEnhanceButton);
	}
	for (const FGameplayTag Tag : MainEquipmentSlotTags())
	{
		const FKnightMainEquipmentSlot* Entry = Slots.FindByPredicate([Tag](const FKnightMainEquipmentSlot& Item) { return Item.SlotTag == Tag; });
		const FText PartLabel = Entry && Entry->Part ? PartName(Entry->Part)
			: bComplete ? LOCTEXT("EquipmentEmpty", "빈 슬롯") : LOCTEXT("EquipmentUnresolved", "확인 불가");
		UCommonButtonBase* const Button = CreateWidget<UCommonButtonBase>(GetOwningPlayer(), ButtonClass);
		if (!Button) continue;
		KnightMaintenancePresentation::ConfigureButton(Button, true);
		SetEquipmentRowColumns(Button, Entry ? Entry->Part.Get() : nullptr, PartLabel, MainEquipmentSlotLabel(Tag), true);
		Button->OnClicked().AddWeakLambda(this, [this, Tag]() { SelectEquipmentSlot(Tag); });
		SetSelected(Button, SelectedEquipmentSlot == Tag);
		Button->SetMinDimensions(0, KnightMaintenancePresentation::ItemHeight);
		Button->SetClipping(EWidgetClipping::ClipToBounds);
		// Restore the full original row width, including unselected rows.
		if (UScrollBoxSlot* const Row = Cast<UScrollBoxSlot>(List_Items->AddChild(Button)))
		{
			Row->SetHorizontalAlignment(HAlign_Fill);
			Row->SetPadding(KnightMaintenancePresentation::ListRowPadding);
		}
		EquipmentSlotButtons.Add(Button);
	}
	if (Txt_Status && !bComplete) Txt_Status->SetText(LOCTEXT("EquipmentLoadIncomplete", "일부 장비 데이터를 확인할 수 없습니다. 저장 슬롯과 에셋을 확인하세요."));
	RefreshTabButtons();
	RefreshEquipmentDetails();
	if (bEquipmentPickerOpen) RebuildEquipmentPicker();
	if (bActionFocused && EquipmentReplaceTarget.IsValid() && EquipmentReplaceButton->IsVisible())
	{
		List_Items->SetScrollOffset(Focus.Scroll);
		EquipmentReplaceButton->SetFocus();
	}
	else RestoreFocus(Focus);
}

void UKnightMaintenanceWidget::ResetNearbyEquipmentAction()
{
	EquipmentReplaceTarget = FGameplayTag();
	EquipmentReplaceProfile.Reset();
	EquipmentEnhanceWeaponId = FPrimaryAssetId();
	if (EquipmentReplaceButton)
	{
		EquipmentReplaceButton->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (EquipmentEnhanceButton) EquipmentEnhanceButton->SetVisibility(ESlateVisibility::Collapsed);
	for (UCommonButtonBase* Button : EquipmentSlotButtons)
		if (Button)
		{
			Button->SetNavigationRuleBase(EUINavigation::Right, EUINavigationRule::Stop);
			Button->SetNavigationRuleBase(EUINavigation::Next, EUINavigationRule::Escape);
		}
}

void UKnightMaintenanceWidget::RefreshNearbyEquipmentAction(bool bOccupied)
{
	const int32 SelectedIndex = MainEquipmentSlotTags().IndexOfByKey(SelectedEquipmentSlot);
	if (Category != 2 || !EquipmentReplaceButton
		|| !EquipmentSlotButtons.IsValidIndex(SelectedIndex))
	{
		ResetNearbyEquipmentAction();
		return;
	}
	const auto* Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	EquipmentReplaceTarget = SelectedEquipmentSlot;
	EquipmentReplaceProfile = Saves ? Saves->GetActiveSlotId() : FString();
	bool bSlotComplete = false;
	const UknightPartItemDefinition* EquippedPart = GetEquippedInSelectedSlot(bSlotComplete);
	EquipmentEnhanceWeaponId = SelectedEquipmentSlot == knightGameplayTags::Equipment_Slot_Weapon
		&& bOccupied && bSlotComplete && EquippedPart && EquippedPart->IsA<UknightWeaponItemDefinition>()
		? EquippedPart->GetPrimaryAssetId() : FPrimaryAssetId();
	SetButtonLabel(EquipmentReplaceButton, bOccupied ? LOCTEXT("EquipmentNearbyReplace", "교체") : LOCTEXT("EquipmentNearbyEquip", "장착"));
	UpdateNearbyEquipmentActionLayout();
	EquipmentReplaceButton->SetIsEnabled(!bEquipmentPickerOpen);
	SetButtonLocked(EquipmentReplaceButton, bBusy || !ExecuteLockReason.IsEmpty(), ExecuteLockReason);
	for (int32 Index = 0; Index < EquipmentSlotButtons.Num(); ++Index)
	{
		UCommonButtonBase* Button = EquipmentSlotButtons[Index];
		Button->SetNavigationRuleBase(EUINavigation::Right, EUINavigationRule::Stop);
		Button->SetNavigationRuleBase(EUINavigation::Next, EUINavigationRule::Escape);
		if (Index > 0) Button->SetNavigationRuleExplicit(EUINavigation::Up, EquipmentSlotButtons[Index - 1]);
		if (Index + 1 < EquipmentSlotButtons.Num()) Button->SetNavigationRuleExplicit(EUINavigation::Down, EquipmentSlotButtons[Index + 1]);
	}
	UCommonButtonBase* SelectedButton = EquipmentSlotButtons[SelectedIndex];
	SelectedButton->SetNavigationRuleExplicit(EUINavigation::Right, EquipmentReplaceButton);
	SelectedButton->SetNavigationRuleExplicit(EUINavigation::Next, EquipmentReplaceButton);
	EquipmentReplaceButton->SetNavigationRuleExplicit(EUINavigation::Left, SelectedButton);
	EquipmentReplaceButton->SetNavigationRuleExplicit(EUINavigation::Previous, SelectedButton);
	EquipmentReplaceButton->SetNavigationRuleBase(EUINavigation::Right, EUINavigationRule::Stop);
	EquipmentReplaceButton->SetNavigationRuleExplicit(EUINavigation::Up,
		SelectedIndex > 0 ? EquipmentSlotButtons[SelectedIndex - 1].Get() : SelectedButton);
	EquipmentReplaceButton->SetNavigationRuleExplicit(EUINavigation::Down,
		SelectedIndex + 1 < EquipmentSlotButtons.Num() ? EquipmentSlotButtons[SelectedIndex + 1].Get() : SelectedButton);
	if (SelectedIndex + 1 < EquipmentSlotButtons.Num())
		EquipmentReplaceButton->SetNavigationRuleExplicit(EUINavigation::Next, EquipmentSlotButtons[SelectedIndex + 1]);
	else
		EquipmentReplaceButton->SetNavigationRuleBase(EUINavigation::Next, EUINavigationRule::Escape);
	if (EquipmentEnhanceWeaponId.IsValid() && EquipmentEnhanceButton)
	{
		EquipmentReplaceButton->SetNavigationRuleExplicit(EUINavigation::Down, EquipmentEnhanceButton);
		EquipmentReplaceButton->SetNavigationRuleExplicit(EUINavigation::Next, EquipmentEnhanceButton);
		EquipmentEnhanceButton->SetNavigationRuleExplicit(EUINavigation::Up, EquipmentReplaceButton);
		EquipmentEnhanceButton->SetNavigationRuleExplicit(EUINavigation::Previous, EquipmentReplaceButton);
		EquipmentReplaceButton->SetNavigationRuleExplicit(EUINavigation::Right, EquipmentEnhanceButton);
		EquipmentEnhanceButton->SetNavigationRuleExplicit(EUINavigation::Left, EquipmentReplaceButton);
		EquipmentEnhanceButton->SetNavigationRuleBase(EUINavigation::Right, EUINavigationRule::Stop);
		if (SelectedIndex + 1 < EquipmentSlotButtons.Num())
		{
			EquipmentEnhanceButton->SetNavigationRuleExplicit(EUINavigation::Down, EquipmentSlotButtons[SelectedIndex + 1]);
			EquipmentEnhanceButton->SetNavigationRuleExplicit(EUINavigation::Next, EquipmentSlotButtons[SelectedIndex + 1]);
		}
	}
}

void UKnightMaintenanceWidget::AddEquipmentAction(UCommonButtonBase* Action)
{
	Action->SetVisibility(ESlateVisibility::Collapsed);
	UHorizontalBox* const Actions = Cast<UHorizontalBox>(WidgetTree->FindWidget(TEXT("Row_Actions")));
	if (!Actions) return;
	const int32 Before = Btn_Unequip && Btn_Unequip->GetParent() == Actions ? Actions->GetChildIndex(Btn_Unequip) : Actions->GetChildrenCount();
	if (UHorizontalBoxSlot* const ActionSlot = Cast<UHorizontalBoxSlot>(Actions->InsertChildAt(Before, Action)))
	{
		ActionSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		ActionSlot->SetVerticalAlignment(VAlign_Center);
		ActionSlot->SetPadding(FMargin(KnightMaintenancePresentation::ControlGap, 0.f, 0.f, 0.f));
	}
}

void UKnightMaintenanceWidget::UpdateNearbyEquipmentActionLayout()
{
	if (!EquipmentReplaceButton || !WidgetTree) return;
	const int32 SelectedIndex = MainEquipmentSlotTags().IndexOfByKey(SelectedEquipmentSlot);
	const bool bEligible = Destination == EKnightMaintenanceDestination::Crafting && Category == 2
		&& EquipmentReplaceTarget.IsValid() && EquipmentReplaceTarget == SelectedEquipmentSlot
		&& EquipmentSlotButtons.IsValidIndex(SelectedIndex) && !bEquipmentPickerOpen
		&& !(Panel_Confirm && Panel_Confirm->IsVisible()) && !IsCraftResultOpen();
	const auto Show = [](UWidget* Action, bool bShown)
	{
		const ESlateVisibility Wanted = bShown ? ESlateVisibility::Visible : ESlateVisibility::Collapsed;
		if (Action && Action->GetVisibility() != Wanted) Action->SetVisibility(Wanted);
	};
	Show(EquipmentReplaceButton, bEligible);
	Show(EquipmentEnhanceButton, bEligible && EquipmentEnhanceWeaponId.IsValid());
}

void UKnightMaintenanceWidget::RequestNearbyWeaponEnhancement()
{
	if (!CanUseMaintenance()) return;
	const auto* Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	UknightProgressionSubsystem* Progression = GetProgression();
	if (Destination != EKnightMaintenanceDestination::Crafting || Category != 2 || bBusy || bEquipmentPickerOpen
		|| IsCraftResultOpen() || (Panel_Confirm && Panel_Confirm->IsVisible())
		|| SelectedEquipmentSlot != knightGameplayTags::Equipment_Slot_Weapon
		|| EquipmentReplaceTarget != SelectedEquipmentSlot || !EquipmentEnhanceWeaponId.IsValid()
		|| !Saves || !Saves->HasSelectedSlot() || EquipmentReplaceProfile != Saves->GetActiveSlotId() || !Progression) return;
	bool bSlotComplete = false;
	const UknightWeaponItemDefinition* Equipped = Cast<UknightWeaponItemDefinition>(GetEquippedInSelectedSlot(bSlotComplete));
	if (!bSlotComplete || !Equipped || Equipped->GetPrimaryAssetId() != EquipmentEnhanceWeaponId
		|| Progression->GetItemCount(Equipped) <= 0)
	{
		RefreshEquipmentDetails();
		return;
	}
	EquipmentShortcutFocus = RememberFocus(EFocusList::Equipment, MainEquipmentSlotTags().IndexOfByKey(SelectedEquipmentSlot));
	OnEnhancementShortcutRequested.ExecuteIfBound(EquipmentEnhanceWeaponId);
}

void UKnightMaintenanceWidget::RequestNearbyEquipmentReplacement()
{
	if (!CanUseMaintenance()) return;
	const auto* Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	if (Category != 2 || bBusy || bEquipmentPickerOpen || IsCraftResultOpen() || !EquipmentReplaceTarget.IsValid()
		|| EquipmentReplaceTarget != SelectedEquipmentSlot || !Saves || !Saves->HasSelectedSlot()
		|| EquipmentReplaceProfile != Saves->GetActiveSlotId()) return;
	// Re-evaluate the existing eligibility rules at activation, not just at selection time.
	RefreshEquipmentDetails();
	RequestExecute();
}

void UKnightMaintenanceWidget::SelectEquipmentSlot(FGameplayTag SlotTag)
{
	if (Category != 2 || bEquipmentPickerOpen || !MainEquipmentSlotTags().Contains(SlotTag)) return;
	SelectedEquipmentSlot = SelectedEquipmentSlot == SlotTag ? FGameplayTag() : SlotTag;
	for (int32 Index = 0; Index < EquipmentSlotButtons.Num() && Index < MainEquipmentSlotTags().Num(); ++Index)
		SetSelected(EquipmentSlotButtons[Index], SelectedEquipmentSlot == MainEquipmentSlotTags()[Index]);
	if (Txt_Status) Txt_Status->SetText(FText::GetEmpty());
	RefreshEquipmentDetails();
	StartDetailTransition();
	OnSlotFocused.ExecuteIfBound(SelectedEquipmentSlot);
}

const UknightPartItemDefinition* UKnightMaintenanceWidget::GetEquippedInSelectedSlot(bool& bComplete) const
{
	TArray<FKnightMainEquipmentSlot> Slots;
	bComplete = GetProgression() && GetProgression()->GetMainEquipmentSlots(Slots);
	const FKnightMainEquipmentSlot* Entry = Slots.FindByPredicate([this](const FKnightMainEquipmentSlot& Item)
	{
		return Item.SlotTag == SelectedEquipmentSlot;
	});
	return Entry ? Entry->Part.Get() : nullptr;
}

bool UKnightMaintenanceWidget::GetCompatibleOwnedEquipment(FGameplayTag SlotTag,
	TArray<const UknightPartItemDefinition*>& OutParts) const
{
	OutParts.Reset();
	UknightProgressionSubsystem* const Progression = GetProgression();
	if (!Progression || !MainEquipmentSlotTags().Contains(SlotTag)) return false;
	TArray<FknightItemStack> Owned;
	const bool bComplete = SlotTag == knightGameplayTags::Equipment_Slot_Weapon
		? Progression->GetOwnedWeapons(Owned) : Progression->GetOwnedArmorForSlot(SlotTag, Owned);
	for (const FknightItemStack& Stack : Owned)
	{
		const UknightPartItemDefinition* Part = Cast<UknightPartItemDefinition>(Stack.Item);
		if (Stack.Count > 0 && Part && Part->SlotTag == SlotTag) OutParts.Add(Part);
	}
	return bComplete;
}

void UKnightMaintenanceWidget::OpenEquipmentPicker()
{
	if (!CanUseMaintenance()) return;
	if (Category != 2 || !SelectedEquipmentSlot.IsValid() || !Panel_Confirm || !EquipmentPickerList || bBusy) return;
	bEquipmentPickerOpen = true;
	if (EquipmentReplaceButton) EquipmentReplaceButton->SetIsEnabled(false);
	UpdateNearbyEquipmentActionLayout();
	EquipmentPickerCandidate = nullptr;
	EquipmentPickerPreviewFrame->GetParent()->SetVisibility(ESlateVisibility::Visible);
	if (Txt_ConfirmTitle) Txt_ConfirmTitle->SetText(FText::Format(LOCTEXT("EquipmentPickerTitle", "{0} 교체"),
		MainEquipmentSlotLabel(SelectedEquipmentSlot)));
	SetButtonLabel(Btn_ConfirmOk, LOCTEXT("EquipmentPickerEquip", "장착"));
	RebuildEquipmentPicker();
	ShowConfirm(true);
	if (!EquipmentPickerButtons.IsEmpty()) EquipmentPickerButtons[0]->SetFocus();
	else if (Btn_ConfirmCancel) Btn_ConfirmCancel->SetFocus();
}

void UKnightMaintenanceWidget::RebuildEquipmentPicker()
{
	if (!bEquipmentPickerOpen || !EquipmentPickerList || !WidgetTree) return;
	const FFocusReturn Focus = RememberFocus(EFocusList::Picker);
	EquipmentPickerList->ClearChildren();
	EquipmentPickerButtons.Reset();
	EquipmentPickerParts.Reset();
	TArray<const UknightPartItemDefinition*> Owned;
	const bool bComplete = GetCompatibleOwnedEquipment(SelectedEquipmentSlot, Owned);
	if (USizeBox* Frame = Cast<USizeBox>(EquipmentPickerList->GetParent()))
	{
		// Show all four weapons at once, retaining scrolling for longer lists.
		const float Pitch = KnightMaintenancePresentation::ItemHeight + KnightMaintenancePresentation::ControlGap;
		Frame->SetHeightOverride(SelectedEquipmentSlot == knightGameplayTags::Equipment_Slot_Weapon
			? FMath::Max(250.f, Pitch * FMath::Min(Owned.Num(), 4)) : 250.f);
	}
	if (EquipmentPickerCandidate && !Owned.Contains(EquipmentPickerCandidate.Get())) EquipmentPickerCandidate = nullptr;
	const TSubclassOf<UCommonButtonBase> ButtonClass = LoadClass<UCommonButtonBase>(nullptr,
		TEXT("/Game/Knight/UI/Common/WBP_KnightButton.WBP_KnightButton_C"));
	if (ButtonClass && GetOwningPlayer())
		for (const UknightPartItemDefinition* Part : Owned)
		{
			UCommonButtonBase* const Button = CreateWidget<UCommonButtonBase>(GetOwningPlayer(), ButtonClass);
			if (!Button) continue;
			KnightMaintenancePresentation::ConfigureButton(Button, true);
			const int32 Count = GetProgression() ? GetProgression()->GetItemCount(Part) : 0;
			SetEquipmentRowColumns(Button, Part, PartName(Part), FText::Format(LOCTEXT("PickerOwnedCount", "보유 {0}"), Count), false);
			Button->SetMinDimensions(0, KnightMaintenancePresentation::ItemHeight);
			TWeakObjectPtr<const UknightPartItemDefinition> WeakPart(Part);
			Button->OnClicked().AddWeakLambda(this, [this, WeakPart]()
			{
				if (!bEquipmentPickerOpen || !WeakPart.IsValid()) return;
				EquipmentPickerCandidate = WeakPart.Get();
				RefreshEquipmentPickerPreview();
			});
			SetSelected(Button, EquipmentPickerCandidate == Part);
			if (UScrollBoxSlot* const Row = Cast<UScrollBoxSlot>(EquipmentPickerList->AddChild(Button)))
				Row->SetPadding(KnightMaintenancePresentation::ListRowPadding);
			EquipmentPickerButtons.Add(Button);
			EquipmentPickerParts.Add(Part);
		}
	if (!bComplete || Owned.IsEmpty())
	{
		UCommonTextBlock* const Message = NewRowText(WidgetTree, BodyStyle(), ETextJustify::Left);
		Message->SetText(!bComplete ? LOCTEXT("EquipmentPickerUnresolved", "보유 장비 정의를 모두 확인할 수 없습니다. 장착을 잠시 사용할 수 없습니다.")
			: LOCTEXT("EquipmentPickerEmpty", "이 슬롯에 장착할 보유 장비가 없습니다."));
		EquipmentPickerList->AddChild(Message);
	}
	RefreshEquipmentPickerPreview();
	RestoreFocus(Focus);
}

void UKnightMaintenanceWidget::RefreshEquipmentPickerPreview()
{
	if (!bEquipmentPickerOpen) return;
	TArray<const UknightPartItemDefinition*> Owned;
	const bool bComplete = GetCompatibleOwnedEquipment(SelectedEquipmentSlot, Owned);
	if (EquipmentPickerCandidate && !Owned.Contains(EquipmentPickerCandidate.Get())) EquipmentPickerCandidate = nullptr;
	for (int32 Index = 0; Index < EquipmentPickerButtons.Num() && Index < EquipmentPickerParts.Num(); ++Index)
		SetSelected(EquipmentPickerButtons[Index], EquipmentPickerCandidate == EquipmentPickerParts[Index]);
	bool bSlotComplete = false;
	const UknightPartItemDefinition* const Equipped = GetEquippedInSelectedSlot(bSlotComplete);
	for (int32 Index = 0; Index < EquipmentPickerButtons.Num() && Index < EquipmentPickerParts.Num(); ++Index)
		UKnightMaintenanceStateExtension::SetEquipped(EquipmentPickerButtons[Index], bSlotComplete && Equipped
			&& EquipmentPickerParts[Index] && Equipped->GetPrimaryAssetId() == EquipmentPickerParts[Index]->GetPrimaryAssetId());
	const UknightPartItemDefinition* const Candidate = EquipmentPickerCandidate.Get();
	SyncCraftingPreview(Equipped);
	if (Txt_ConfirmBody)
	{
		FText Detail = LOCTEXT("EquipmentPickerPrompt", "보유 장비를 선택한 뒤 장착을 누르세요. 선택만으로 장비와 저장값은 바뀌지 않습니다.");
		if (Candidate)
		{
			const UknightMaintenanceCatalog* const Catalog = UknightEquipmentSettings::LoadCatalog();
			const FknightEquipmentComparison Comparison = knightEquipmentStats::CompareReplacement(
				knightEquipmentStats::ReadLoadout(GetProgression(), Catalog), SelectedEquipmentSlot, Candidate, Catalog, GetProgression());
			TArray<FText> Changes;
			if (Comparison.bExact)
				for (const FStatRow& Row : StatRows())
				{
					const int32 Delta = DisplayNumber(Comparison.Deltas.FindRef(Row.Attribute), Row.bPercent);
					if (Delta != 0) Changes.Add(FText::Format(LOCTEXT("EquipmentPickerDelta", "{0} {1}"),
						Row.Label, FormatNumber(Delta, Row.bPercent, true)));
				}
			Detail = FText::Format(LOCTEXT("EquipmentPickerComparison", "{0}\n교체 후 변화: {1}"), PartName(Candidate),
				Comparison.bExact ? (Changes.IsEmpty() ? LOCTEXT("EquipmentPickerNoChange", "표시 스탯 변화 없음")
					: FText::Join(FText::FromString(TEXT(" · ")), Changes))
					: FText::Format(LOCTEXT("EquipmentPickerUnknown", "정확한 계산 불가: {0}"), Comparison.IncompleteReason));
		}
		Txt_ConfirmBody->SetText(Detail);
	}
	const UknightSaveSubsystem* const Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	SetButtonLocked(Btn_ConfirmOk, !bComplete || !bSlotComplete || !Candidate || Candidate == Equipped
		|| !Saves || !Saves->CanStartAtomicTransaction(),
		LOCTEXT("EquipmentPickerBlocked", "장비 선택·보유 상태·저장 상태를 확인하세요."));
	// Refresh does not move focus off an explicit confirmation/cancel action.
	// Open and rebuild restore focus deliberately; inspection never equips.
}

void UKnightMaintenanceWidget::CloseEquipmentPicker(bool bRestoreFocus)
{
	if (!bEquipmentPickerOpen) return;
	const FFocusReturn Focus = DialogFocus;
	bEquipmentPickerOpen = false;
	EquipmentPickerCandidate = nullptr;
	if (EquipmentPickerList)
	{
		EquipmentPickerList->ClearChildren();
		EquipmentPickerPreviewFrame->GetParent()->SetVisibility(ESlateVisibility::Collapsed);
	}
	EquipmentPickerButtons.Reset();
	EquipmentPickerParts.Reset();
	ShowConfirm(false, false);
	bool bSlotComplete = false;
	SyncCraftingPreview(bMaintenanceOpen ? GetEquippedInSelectedSlot(bSlotComplete) : nullptr);
	SetButtonLabel(Btn_ConfirmOk, LOCTEXT("ConfirmCraftLabel", "제작"));
	if (EquipmentReplaceButton) EquipmentReplaceButton->SetIsEnabled(true);
	UpdateNearbyEquipmentActionLayout();
	if (bRestoreFocus) RestoreFocus(Focus);
}

void UKnightMaintenanceWidget::ConfirmEquipmentReplacement()
{
	if (!CanUseMaintenance()) return;
	if (!bEquipmentPickerOpen || !EquipmentPickerCandidate || bBusy) return;
	TArray<const UknightPartItemDefinition*> Owned;
	bool bSlotComplete = false;
	const UknightPartItemDefinition* const Current = GetEquippedInSelectedSlot(bSlotComplete);
	const UknightSaveSubsystem* const Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	if (!GetCompatibleOwnedEquipment(SelectedEquipmentSlot, Owned) || !bSlotComplete
		|| !Owned.Contains(EquipmentPickerCandidate.Get()) || EquipmentPickerCandidate == Current
		|| !Saves || !Saves->CanStartAtomicTransaction())
	{
		if (Txt_Status) Txt_Status->SetText(LOCTEXT("EquipmentPickerStale", "보유·장착 또는 저장 상태가 변경되었습니다. 다시 선택하세요."));
		RebuildEquipmentPicker();
		return;
	}
	ExecuteSelection();
}

bool UKnightMaintenanceWidget::CanEditSocketProfile() const
{
	const UknightProgressionSubsystem* const Progression = GetProgression();
	if (!CanUseMaintenance() || !Progression || !Progression->IsSocketUnlocked() || Progression->GetUnlockedSharedSocketSlots() > 3) return false;
	TArray<FKnightSocketAssignment> Assignments;
	return Progression->GetSocketAssignments(Assignments);
}

bool UKnightMaintenanceWidget::CanEquipSocketCandidate(int32 SlotIndex, const UknightSocketItemDefinition* Item) const
{
	const UknightProgressionSubsystem* const Progression = GetProgression();
	if (!Item || !Progression || SlotIndex < 0 || SlotIndex >= 3
		|| SlotIndex >= Progression->GetUnlockedSharedSocketSlots()
		|| Progression->GetAvailableSocketItemCount(Item) <= 0) return false;
	TArray<FKnightSocketAssignment> Assignments;
	if (!Progression->GetSocketAssignments(Assignments)) return false;
	const FPrimaryAssetId Id = Item->GetPrimaryAssetId();
	if (Assignments.IsValidIndex(SlotIndex) && Assignments[SlotIndex].ItemId == Id) return false;
	if (!Item->bAllowDuplicateEquip)
		for (const FKnightSocketAssignment& Assignment : Assignments)
			if (Assignment.SlotIndex != SlotIndex && Assignment.ItemId == Id) return false;
	return true;
}

void UKnightMaintenanceWidget::SelectSocketSlot(int32 SlotIndex)
{
	const auto* Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	const UknightProgressionSubsystem* Progression = GetProgression();
	if (Category != 3 || bBusy || (Panel_Confirm && Panel_Confirm->IsVisible()) || !Saves || !Saves->HasSelectedSlot()
		|| !Progression || SlotIndex < 0 || SlotIndex >= 3 || SlotIndex >= Progression->GetUnlockedSharedSocketSlots()) return;
	SocketSelectionProfileId = Saves->GetActiveSlotId();
	SelectedSocketSlot = SelectedSocketSlot == SlotIndex ? INDEX_NONE : SlotIndex;
	SocketFeedback = FText::GetEmpty();
	RebuildSocketList();
	StartDetailTransition();
}

void UKnightMaintenanceWidget::SelectSocketCandidate(const UknightSocketItemDefinition* Item)
{
	const auto* Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	const UknightProgressionSubsystem* Progression = GetProgression();
	if (Category != 3 || bBusy || (Panel_Confirm && Panel_Confirm->IsVisible()) || !Saves || !Saves->HasSelectedSlot() || !Item || !Progression) return;
	TArray<FknightItemStack> Owned;
	if (!Progression->GetOwnedSockets(Owned) || !Owned.ContainsByPredicate([Item](const FknightItemStack& Stack)
	{
		return Stack.Count > 0 && Stack.Item == Item;
	})) return;
	SocketSelectionProfileId = Saves->GetActiveSlotId();
	const bool bNewCandidate = SelectedSocketCandidateId != Item->GetPrimaryAssetId();
	SelectedSocketCandidateId = Item->GetPrimaryAssetId();
	SelectedSocketItem = Item;
	SocketFeedback = FText::GetEmpty();
	RebuildSocketList();
	if (bNewCandidate) StartDetailTransition();
}

void UKnightMaintenanceWidget::RequestSocketEquip(bool bShowConfirmation)
{
	if (!CanUseMaintenance()) return;
	if (bBusy || Category != 3 || (Panel_Confirm && Panel_Confirm->IsVisible()) || SelectedSocketSlot < 0 || SelectedSocketSlot >= 3) return;
	UknightProgressionSubsystem* const Progression = GetProgression();
	UknightSaveSubsystem* const Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	const UknightSocketItemDefinition* const Candidate = SelectedSocketItem.Get();
	TArray<FknightItemStack> Owned;
	const bool bOwnedComplete = Progression && Progression->GetOwnedSockets(Owned);
	const bool bStillOwned = Candidate && Owned.ContainsByPredicate([Candidate](const FknightItemStack& Stack)
	{
		return Stack.Count > 0 && Stack.Item == Candidate;
	});
	TArray<FKnightSocketAssignment> CurrentAssignments;
	const bool bSameAssignment = Progression && Progression->GetSocketAssignments(CurrentAssignments)
		&& CurrentAssignments.IsValidIndex(SelectedSocketSlot)
		&& CurrentAssignments[SelectedSocketSlot].ItemId == SelectedSocketAssignmentId;
	if (!bSameAssignment || !Saves || Saves->GetActiveSlotId() != SocketSelectionProfileId || !Saves->CanStartAtomicTransaction() || !CanEditSocketProfile() || !bOwnedComplete
		|| !bStillOwned || Candidate->GetPrimaryAssetId() != SelectedSocketCandidateId
		|| !CanEquipSocketCandidate(SelectedSocketSlot, Candidate))
	{
		SocketFeedback = LOCTEXT("SocketEquipRejected", "소켓 장착 불가: 슬롯·보유·중복·저장 상태를 확인하세요.");
		RebuildSocketList();
		return;
	}
	if (bShowConfirmation)
	{
		ShowActionConfirmation({EConfirmAction::EquipSocket, SelectedSocketCandidateId, SelectedSocketAssignmentId, SelectedSocketSlot},
			LOCTEXT("SocketEquipConfirm", "소켓 장착"),
			FText::Format(LOCTEXT("SocketEquipConfirmBody", "소켓 {0}에 {1}을(를) 장착하시겠습니까?"),
				SelectedSocketSlot + 1, Candidate->DisplayName), LOCTEXT("SocketEquipConfirmOk", "장착"));
		return;
	}
	bBusy = true;
	const int32 ChangedSlot = SelectedSocketSlot;
	const bool bSuccess = Progression->EquipSocketItem(ChangedSlot, Candidate);
	bBusy = false;
	if (bSuccess)
	{
		PlayMaintenanceSound(SocketEquipSound);
		SelectedSocketItem = nullptr;
		SelectedSocketCandidateId = FPrimaryAssetId();
		bAwaitingSocketSave = true;
		bSocketSaveFailed = false;
		PendingSocketProfileId = Saves->GetActiveSlotId();
	}
	SocketFeedback = bSuccess ? LOCTEXT("SocketEquipped", "소켓을 장착했습니다.")
		: LOCTEXT("SocketEquipRejected", "소켓 장착 불가: 슬롯·보유·중복·저장 상태를 확인하세요.");
	RebuildSocketList();
	if (bSuccess && SocketSlotButtons.IsValidIndex(ChangedSlot))
		UKnightMaintenanceStateExtension::PulseResultFrame(SocketSlotButtons[ChangedSlot]);
}

void UKnightMaintenanceWidget::RequestSocketUnequip(bool bShowConfirmation)
{
	if (!CanUseMaintenance()) return;
	if (bBusy || Category != 3 || (Panel_Confirm && Panel_Confirm->IsVisible()) || SelectedSocketSlot < 0 || SelectedSocketSlot >= 3) return;
	UknightProgressionSubsystem* const Progression = GetProgression();
	UknightSaveSubsystem* const Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	TArray<FKnightSocketAssignment> CurrentAssignments;
	const bool bSameAssignment = Progression && Progression->GetSocketAssignments(CurrentAssignments)
		&& CurrentAssignments.IsValidIndex(SelectedSocketSlot)
		&& CurrentAssignments[SelectedSocketSlot].ItemId == SelectedSocketAssignmentId;
	if (!bSameAssignment || !Saves || Saves->GetActiveSlotId() != SocketSelectionProfileId || !Saves->CanStartAtomicTransaction() || !CanEditSocketProfile() || !Progression
		|| SelectedSocketSlot >= Progression->GetUnlockedSharedSocketSlots()
		|| !Progression->GetEquippedSocketItem(SelectedSocketSlot))
	{
		SocketFeedback = LOCTEXT("SocketUnequipRejected", "소켓 해제 불가: 장착·슬롯·저장 상태를 확인하세요.");
		RebuildSocketList();
		return;
	}
	if (bShowConfirmation)
	{
		ShowActionConfirmation({EConfirmAction::UnequipSocket, {}, SelectedSocketAssignmentId, SelectedSocketSlot},
			LOCTEXT("SocketUnequipConfirm", "소켓 해제"),
			FText::Format(LOCTEXT("SocketUnequipConfirmBody", "소켓 {0}의 장착을 해제하시겠습니까?"),
				SelectedSocketSlot + 1), LOCTEXT("SocketUnequipConfirmOk", "해제"));
		return;
	}
	bBusy = true;
	const int32 ChangedSlot = SelectedSocketSlot;
	const bool bSuccess = Progression->UnequipSocketItem(ChangedSlot);
	bBusy = false;
	if (bSuccess)
	{
		PlayMaintenanceSound(ConfirmSound);
		SelectedSocketItem = nullptr;
		SelectedSocketCandidateId = FPrimaryAssetId();
		bAwaitingSocketSave = true;
		bSocketSaveFailed = false;
		PendingSocketProfileId = Saves->GetActiveSlotId();
	}
	SocketFeedback = bSuccess ? LOCTEXT("SocketUnequipped", "소켓을 해제했습니다.")
		: LOCTEXT("SocketUnequipRejected", "소켓 해제 불가: 장착·슬롯·저장 상태를 확인하세요.");
	RebuildSocketList();
	if (bSuccess && SocketSlotButtons.IsValidIndex(ChangedSlot))
		UKnightMaintenanceStateExtension::PulseResultFrame(SocketSlotButtons[ChangedSlot]);
}

void UKnightMaintenanceWidget::RefreshSocketDetails()
{
	if (Category != 3) return;
	UknightProgressionSubsystem* const Progression = GetProgression();
	const int32 Slots = Progression ? Progression->GetUnlockedSharedSocketSlots() : 0;
	TArray<FKnightSocketAssignment> Assignments;
	const bool bAssignmentsComplete = Progression && Progression->GetSocketAssignments(Assignments);
	const FKnightSocketAssignment* const Assignment = Assignments.IsValidIndex(SelectedSocketSlot)
		? &Assignments[SelectedSocketSlot] : nullptr;
	const UknightSocketItemDefinition* const Equipped = Assignment ? Assignment->Item.Get() : nullptr;
	const bool bUnresolved = Assignment && Assignment->ItemId.IsValid() && !Equipped;
	SelectedSocketAssignmentId = Assignment ? Assignment->ItemId : FPrimaryAssetId();
	if (SocketDetailTitle) SocketDetailTitle->SetText(SelectedSocketSlot == INDEX_NONE
		? LOCTEXT("SocketCombinedTitle", "전체 활성 장착 효과")
		: bUnresolved ? LOCTEXT("SocketUnknownTitle", "장착 소켓 확인 불가")
		: Equipped ? Equipped->DisplayName : LOCTEXT("SocketEmptyTitle", "빈 소켓 칸"));
	int32 AssignedCount = 0;
	for (const FKnightSocketAssignment& Entry : Assignments)
	{
		AssignedCount += Entry.ItemId.IsValid() ? 1 : 0;
	}
	if (SocketAssignmentSummary) SocketAssignmentSummary->SetText(Slots > 3
		? FText::Format(LOCTEXT("SocketOverflowState", "장착 {0} / {1} · 해금 {1}칸\n화면 표시 3칸 · 읽기 전용"), AssignedCount, Slots)
		: FText::Format(LOCTEXT("SocketActualState", "장착 현황  {0} / {1} · 해금 {1}칸"), AssignedCount, Slots));
	const FText DetailDescription = SelectedSocketSlot == INDEX_NONE
		? FText::GetEmpty() : bUnresolved
			? FText::Format(LOCTEXT("SocketUnknownId", "저장된 아이템 ID: {0}"), FText::FromString(Assignment->ItemId.ToString()))
			: Equipped ? (Equipped->Effect == EKnightSocketEffect::SocketGaugeCharge
				? LOCTEXT("SocketGuardDescription", "키트 충전에 필요한 패링 횟수를 줄입니다. 최소 횟수는 1회입니다.") : Equipped->Description)
			: FText::GetEmpty();
	if (SocketDetailDescription)
	{
		SocketDetailDescription->SetText(DetailDescription);
		SocketDetailDescription->SetVisibility(DetailDescription.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		if (UVerticalBoxSlot* DetailSlot = Cast<UVerticalBoxSlot>(SocketDetailDescription->Slot))
			DetailSlot->SetPadding(FMargin(0.f, 0.f, 0.f, DetailDescription.IsEmpty() ? 0.f : 20.f));
	}
	TArray<FText> Lines;
	if (SelectedSocketSlot == INDEX_NONE && Progression)
	{
		TArray<FText> Active;
		if (const int32 Kit = Progression->GetRepairKitCapacityBonus())
			Active.Add(FText::Format(LOCTEXT("SocketActiveKit", "수리 키트 최대 +{0}"), Kit));
		if (const float AttackMultiplier = Progression->GetAttackStaminaCostMultiplier(); AttackMultiplier < 1.f)
			Active.Add(FText::Format(LOCTEXT("SocketActiveAttack", "공격 시 부스트 게이지 소모량 -{0}"),
				FText::AsPercent(1.f - AttackMultiplier)));
		if (const int32 Charge = Progression->GetSocketEffectCount(EKnightSocketEffect::SocketGaugeCharge))
		{
			const AknightCharacter* const Character = Cast<AknightCharacter>(GetOwningPlayerPawn());
			const int32 Base = Character ? Character->GetBaseRepairKitGuardsPerKit() : 0;
			Active.Add(Base > 0
				? FText::Format(LOCTEXT("SocketActiveChargeExact", "키트 충전 패링 {0}회 → {1}회"),
					Base, Progression->GetSocketGaugeGuardsPerKit(Base))
				: FText::Format(LOCTEXT("SocketActiveChargeContext", "충전 보조 {0}개 · 전투 플레이어 기준 횟수 확인 불가"), Charge));
		}
		for (const EKnightSocketEffect Effect : { EKnightSocketEffect::LoadCapacity, EKnightSocketEffect::StaminaRecovery, EKnightSocketEffect::FullHealthAttack, EKnightSocketEffect::MaxPoise })
		{
			if (const float Total = Progression->GetSocketEffectTotal(Effect); Total > 0.f)
				Active.Add(FText::Format(LOCTEXT("SocketActivePercent", "{0} +{1}"),
					SocketEffectName(Effect), FText::AsPercent(Total)));
		}
		Lines.Add(Active.IsEmpty() ? LOCTEXT("SocketActiveNone", "장착된 소켓 효과 없음")
			: FText::Join(FText::FromString(TEXT("\n")), Active));
		if (Slots > 3)
		{
			Lines.Add(FText::Format(LOCTEXT("SocketOverflowCount", "추가 저장 슬롯 {0}개도 위 활성 효과에 포함됩니다. 이 화면은 읽기 전용입니다."), Slots - 3));
			for (int32 Index = 3; Index < Assignments.Num(); ++Index)
				if (Assignments[Index].ItemId.IsValid())
					Lines.Add(FText::Format(LOCTEXT("SocketOverflowItem", "소켓 {0}: {1}"), Index + 1,
						Assignments[Index].Item ? (Assignments[Index].Item->DisplayName.IsEmpty()
							? FText::FromString(Assignments[Index].Item->GetName()) : Assignments[Index].Item->DisplayName)
							: FText::Format(LOCTEXT("SocketOverflowUnknownId", "아이템 확인 불가 ({0})"),
								FText::FromString(Assignments[Index].ItemId.ToString()))));
		}
	}
	else if (bUnresolved)
		Lines.Add(LOCTEXT("SocketUnknownEffect", "저장된 아이템 정의를 확인할 수 없어 이 칸의 효과를 표시할 수 없습니다."));
	else if (Equipped)
	{
		Lines.Add(SocketItemEffectText(Equipped));
		if (Equipped->Effect == EKnightSocketEffect::SocketGaugeCharge && Progression)
		{
			const AknightCharacter* const Character = Cast<AknightCharacter>(GetOwningPlayerPawn());
			const int32 Base = Character ? Character->GetBaseRepairKitGuardsPerKit() : 0;
			Lines.Add(Base > 0
				? FText::Format(LOCTEXT("SocketIndividualChargeExact", "현재 전체 장착 기준: {0}회 → {1}회"),
					Base, Progression->GetSocketGaugeGuardsPerKit(Base))
				: LOCTEXT("SocketIndividualChargeContext", "전투 플레이어의 기준 충전 횟수는 현재 확인할 수 없습니다."));
		}
	}
	else Lines.Add(LOCTEXT("SocketEmptyEffect", "이 칸에는 활성 효과가 없습니다. 보유 아이템을 선택한 뒤 장착하세요."));
	if (!bAssignmentsComplete) Lines.Add(LOCTEXT("SocketIncompleteSummary", "일부 장착 정의가 확인되지 않아 효과 요약이 불완전할 수 있습니다."));
	if (SocketEffectsText)
	{
		SocketEffectsText->SetText(FText::Join(FText::FromString(TEXT("\n")), Lines));
		SocketEffectsText->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	TArray<FknightItemStack> Owned;
	const bool bOwnedComplete = Progression && Progression->GetOwnedSockets(Owned);
	const UknightSocketItemDefinition* const Candidate = SelectedSocketItem.Get();
	const bool bCandidateOwned = Candidate && Owned.ContainsByPredicate([Candidate](const FknightItemStack& Stack)
	{
		return Stack.Count > 0 && Stack.Item == Candidate;
	});
	const UknightSaveSubsystem* const Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	const bool bCanMutate = !bBusy && CanEditSocketProfile() && Saves && Saves->GetActiveSlotId() == SocketSelectionProfileId && Saves->CanStartAtomicTransaction();
	// Only the actions that apply are shown. A chip that leaves hands its focus to the picked slot.
	auto Offer = [this](UCommonButtonBase* Button, bool bOffered)
	{
		if (!Button) return;
		if (!bOffered && (Button->HasAnyUserFocus() || Button->HasFocusedDescendants()))
			if (UCommonButtonBase* const Home = SocketSlotButtons.IsValidIndex(SelectedSocketSlot) ? SocketSlotButtons[SelectedSocketSlot].Get()
				: SocketSlotButtons.IsEmpty() ? nullptr : SocketSlotButtons[0].Get())
				Home->SetFocus();
		Button->SetVisibility(bOffered ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	};
	if (SocketEquipButton)
	{
		SetButtonLabel(SocketEquipButton, Equipped ? LOCTEXT("SocketReplaceAction", "교체") : LOCTEXT("SocketEquipAction", "장착"));
		const bool bCanEquip = bCanMutate && bOwnedComplete && bCandidateOwned && CanEquipSocketCandidate(SelectedSocketSlot, Candidate);
		SetButtonLocked(SocketEquipButton, !bCanEquip, LOCTEXT("SocketEquipUnavailable", "보유 수량과 소켓 칸을 확인하세요."));
		Offer(SocketEquipButton, bCanEquip);
	}
	if (SocketUnequipButton)
	{
		SetButtonLocked(SocketUnequipButton, !bCanMutate || !Equipped,
			LOCTEXT("SocketSlotEmpty", "선택한 칸이 비어 있거나 변경할 수 없습니다."));
		Offer(SocketUnequipButton, bCanMutate && Equipped);
	}
	if (UKnightHoloDecor* const Pips = Cast<UKnightHoloDecor>(WidgetTree->FindWidget(TEXT("SocketCapacityPips"))))
	{
		uint32 Filled = 0;
		for (int32 Index = 0; Index < FMath::Min(Slots, 3) && Index < Assignments.Num(); ++Index)
			if (Assignments[Index].ItemId.IsValid()) Filled |= 1u << Index;
		Pips->SetSockets(3, FMath::Min(Slots, 3), Filled);
	}
	const FText Position = SelectedSocketSlot == INDEX_NONE ? LOCTEXT("SocketChoosePosition", "장착할 소켓 칸을 선택하세요.")
		: FText::Format(LOCTEXT("SocketChosenPosition", "소켓 {0} · {1}"), SelectedSocketSlot + 1,
			Equipped ? Equipped->DisplayName : bUnresolved ? LOCTEXT("SocketUnknownTitle", "장착 소켓 확인 불가") : LOCTEXT("SocketEmptyTitle", "빈 소켓 칸"));
	if (SocketPlateTitle) SocketPlateTitle->SetText(Position);
	if (SocketCandidateText)
	{
		// The plate's title already names the slot; the body says what happens next.
		const FText Body = Candidate
			? FText::TrimPrecedingAndTrailing(FText::Format(LOCTEXT("SocketPendingCandidate", "{0}\n장착 후보: {1}\n{2}"), FText::GetEmpty(), Candidate->DisplayName, SocketItemEffectText(Candidate)))
			: Equipped ? SocketItemEffectText(Equipped)
			: SelectedSocketSlot == INDEX_NONE ? FText::GetEmpty()
			: FText::TrimPrecedingAndTrailing(FText::Format(LOCTEXT("SocketChooseCandidate", "{0}\n\n목록에서 장착할 소켓을 선택하세요."), FText::GetEmpty()));
		SocketCandidateText->SetText(Body);
		SocketCandidateText->SetVisibility(Body.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (SocketPlateIcon)
	{
		const UknightSocketItemDefinition* const Shown = Candidate ? Candidate : Equipped;
		UTexture2D* const Icon = Shown ? Shown->Icon.LoadSynchronous() : nullptr;
		SocketPlateIcon->SetBrushFromTexture(Icon, true);
		if (UWidget* const IconSize = WidgetTree->FindWidget(TEXT("SocketPlateIconSize")))
			IconSize->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	FText Notice = SocketFeedback;
	if (!Saves || !Saves->HasSelectedSlot()) Notice = LOCTEXT("SocketNoProfile", "저장 슬롯을 선택하세요.");
	else if (!bAssignmentsComplete) Notice = LOCTEXT("SocketAssignmentsUnresolved", "장착 소켓 정보를 모두 확인할 수 없습니다. 변경은 보류됩니다.");
	else if (Slots > 3) Notice = LOCTEXT("SocketOverflowReadonly", "저장된 소켓 칸이 3개를 초과합니다. 모든 효과는 유지되며 이 화면에서는 변경할 수 없습니다.");
	else if (!Saves->CanStartAtomicTransaction()) Notice = LOCTEXT("SocketSavePending", "저장 처리 중이거나 저장 복구가 필요합니다. 변경은 잠시 보류됩니다.");
	else if (Notice.IsEmpty() && Candidate && SelectedSocketSlot != INDEX_NONE && !CanEquipSocketCandidate(SelectedSocketSlot, Candidate))
		Notice = LOCTEXT("SocketConstraint", "이미 장착된 항목이거나 사용 가능 수량·중복 장착 조건을 충족하지 않습니다.");
	if (SocketFeedbackText) { SocketFeedbackText->SetText(Notice); SocketFeedbackText->SetVisibility(Notice.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible); }

}

void UKnightMaintenanceWidget::SelectEntry(UKnightMaintenanceEntryWidget* Entry)
{
	if (HasOpenDialog()) return;
	if (Category == 0 && Entry && IsExcludedCraftingRecipe(Entry->GetRecipe())) Entry = nullptr;
	if (SelectedPart != (Entry ? Entry->GetPart() : nullptr)) UpgradeResultMessage = FText::GetEmpty();
	const bool bDifferentRecipe = Category == 0 && SelectedRecipe != (Entry ? Entry->GetRecipe() : nullptr);
	SelectedPart = Entry ? Entry->GetPart() : nullptr;
	SelectedRecipe = Entry ? Entry->GetRecipe() : nullptr;
	if (Category == 0 && SelectedPart && !SelectedRecipe) SetInfoTab(InfoSpec);
	else if (bDifferentRecipe) SetInfoTab(InfoMaterial);
	for (UKnightMaintenanceEntryWidget* Candidate : Entries)
		SetSelected(Candidate, Candidate == Entry);
	if (Txt_Status) Txt_Status->SetText(FText::GetEmpty());
	RefreshDetails();
	if (bDifferentRecipe) StartDetailTransition();
}

void UKnightMaintenanceWidget::HandleEntryClicked(UKnightMaintenanceEntryWidget* Entry)
{
	SelectEntry(Entry);
}

void UKnightMaintenanceWidget::HandleEntryFocused(UKnightMaintenanceEntryWidget* Entry)
{
	if (Entry && (Entry->GetPart() != SelectedPart || Entry->GetRecipe() != SelectedRecipe)) SelectEntry(Entry);
}

bool UKnightMaintenanceWidget::HandleConfirmKey()
{
	bNavigationFeedback = true;
	if (IsTransitionActive()) return true;
	if (IsCraftResultOpen()) return true;
	if (Panel_Confirm && Panel_Confirm->IsVisible()) return false;
	if (Category == 1) return false; // Weapon rows select a target. The Upgrade button submits the attempt.
	if (Category == 2) return false; // Fixed slot selection is never an equip request.
	if (Category == 3) return false; // Slot/candidate clicks select only; explicit action buttons own mutations.
	for (UKnightMaintenanceEntryWidget* Entry : Entries)
	{
		// 포커스는 버튼 내부 위젯(자손)에 있다.
		if (Entry && (Entry->HasAnyUserFocus() || Entry->HasFocusedDescendants()))
		{
			UKnightMaintenanceStateExtension::PulsePress(Entry);
			SelectEntry(Entry);
			RequestExecute();
			return true;
		}
	}
	return false;
}

bool UKnightMaintenanceWidget::HandleBack()
{
	if (IsCraftResultOpen()) { if (!bBusy) CloseCraftResult(true); return true; }
	if (bMaterialSaleConfirmOpen) { CloseMaterialSaleConfirmation(true); return true; }
	if (bEquipmentPickerOpen) { CloseEquipmentPicker(true); return true; }
	if (!Panel_Confirm || !Panel_Confirm->IsVisible()) return false;
	ShowConfirm(false);
	return true;
}

UScrollBox* UKnightMaintenanceWidget::GetFocusRows(EFocusList List, TArray<FFocusRow>& Rows) const
{
	const auto ItemId = [](const UPrimaryDataAsset* Item)
	{
		return Item ? FName(*Item->GetPrimaryAssetId().ToString()) : NAME_None;
	};
	switch (List)
	{
	case EFocusList::Crafting:
		for (UKnightMaintenanceEntryWidget* Row : Entries)
			Rows.Add({Row, Row && Row->GetRecipe() ? ItemId(Row->GetRecipe()) : ItemId(Row ? Row->GetPart() : nullptr)});
		return List_Items;
	case EFocusList::Enhancement:
		for (UKnightMaintenanceEntryWidget* Row : EnhancementWeaponRows)
			Rows.Add({Row, Row ? ItemId(Row->GetPart()) : NAME_None});
		return EnhancementOwnedList;
	case EFocusList::Equipment:
		for (int32 Index = 0; Index < EquipmentSlotButtons.Num() && Index < MainEquipmentSlotTags().Num(); ++Index)
			Rows.Add({EquipmentSlotButtons[Index], MainEquipmentSlotTags()[Index].GetTagName()});
		return List_Items;
	case EFocusList::Picker:
		for (int32 Index = 0; Index < EquipmentPickerButtons.Num(); ++Index)
			Rows.Add({EquipmentPickerButtons[Index], ItemId(EquipmentPickerParts[Index])});
		return EquipmentPickerList;
	case EFocusList::SocketSlots:
		for (int32 Index = 0; Index < SocketSlotButtons.Num(); ++Index)
			Rows.Add({SocketSlotButtons[Index], FName(TEXT("SocketSlot"), Index + 1)});
		return nullptr;
	case EFocusList::SocketItems:
		for (int32 Index = 0; Index < SocketCandidateButtons.Num(); ++Index)
			Rows.Add({SocketCandidateButtons[Index], FName(*SocketCandidateIds[Index].ToString())});
		return SocketOwnedList;
	default:
		return nullptr;
	}
}

UKnightMaintenanceWidget::FFocusReturn UKnightMaintenanceWidget::RememberFocus(EFocusList List, int32 SelectedIndex) const
{
	TArray<FFocusRow> Rows;
	const UScrollBox* Scroll = GetFocusRows(List, Rows);
	const int32 Focused = Rows.IndexOfByPredicate([](const FFocusRow& Row)
	{
		return Row.Button && (Row.Button->HasAnyUserFocus() || Row.Button->HasFocusedDescendants());
	});
	const int32 Index = Focused != INDEX_NONE ? Focused : SelectedIndex;
	return {List, Rows.IsValidIndex(Index) ? Rows[Index].Id : NAME_None, Index, Scroll ? Scroll->GetScrollOffset() : 0.f, {}};
}

UKnightMaintenanceWidget::FFocusReturn UKnightMaintenanceWidget::RememberDialogFocus() const
{
	const auto Focused = [](const UWidget* Widget) { return Widget && (Widget->HasAnyUserFocus() || Widget->HasFocusedDescendants()); };
	for (UCommonButtonBase* Control : {Btn_Craft.Get(), Btn_Weapon.Get(), Btn_Armor.Get(), Btn_Head.Get(), Btn_Torso.Get(),
		Btn_Arms.Get(), Btn_Legs.Get(), Btn_SlotWeapon.Get(), Btn_InfoSpec.Get(), Btn_InfoSet.Get(), Btn_InfoMaterial.Get()})
		if (Focused(Control))
		{
			FFocusReturn Focus;
			Focus.Control = Control;
			return Focus;
		}
	switch (Category)
	{
	case 0:
		return RememberFocus(EFocusList::Crafting, Entries.IndexOfByPredicate([this](const UKnightMaintenanceEntryWidget* Row)
			{ return Row && Row->GetRecipe() == SelectedRecipe; }));
	case 1:
		return RememberFocus(EFocusList::Enhancement, EnhancementWeaponRows.IndexOfByKey(EnhancementTargetButton.Get()));
	case 2:
		return RememberFocus(EFocusList::Equipment, MainEquipmentSlotTags().IndexOfByKey(SelectedEquipmentSlot));
	case 3:
	{
		const FFocusReturn Item = RememberFocus(EFocusList::SocketItems);
		return Item.Index != INDEX_NONE ? Item : RememberFocus(EFocusList::SocketSlots, SelectedSocketSlot);
	}
	default:
		return {};
	}
}

void UKnightMaintenanceWidget::RestoreFocus(const FFocusReturn& Return)
{
	const auto CanFocus = [](const UWidget* Widget)
	{
		if (!Widget || !Widget->IsVisible() || !Widget->GetIsEnabled()) return false;
		const UCommonButtonBase* Button = Cast<UCommonButtonBase>(Widget);
		return !Button || (Button->GetIsFocusable() && Button->IsInteractionEnabled() && !Button->GetLocked());
	};
	if (UWidget* Control = Return.Control.Get(); CanFocus(Control))
	{
		Control->SetUserFocus(GetOwningPlayer());
		return;
	}
	TArray<FFocusRow> Rows;
	UScrollBox* Scroll = GetFocusRows(Return.List, Rows);
	if (Scroll) Scroll->SetScrollOffset(Return.Scroll);
	if (Return.Index == INDEX_NONE || (HasOpenDialog() && Return.List != EFocusList::Picker)) return;

	int32 Best = INDEX_NONE;
	for (int32 Index = 0; Index < Rows.Num(); ++Index)
	{
		if (!CanFocus(Rows[Index].Button)) continue;
		if (!Return.Id.IsNone() && Rows[Index].Id == Return.Id) { Best = Index; break; }
		if (Best == INDEX_NONE || FMath::Abs(Index - Return.Index) < FMath::Abs(Best - Return.Index)) Best = Index;
	}
	if (Rows.IsValidIndex(Best))
	{
		UCommonButtonBase* Button = Rows[Best].Button;
		Button->SetUserFocus(GetOwningPlayer());
		if (Scroll)
		{
			// Preserve the old viewport, moving only enough to reveal an entry that moved outside it.
			Scroll->ScrollWidgetIntoView(Button, false, EDescendantScrollDestination::IntoView);
		}
		return;
	}
	if (Return.List == EFocusList::SocketItems)
	{
		RestoreFocus(RememberFocus(EFocusList::SocketSlots, FMath::Max(0, SelectedSocketSlot)));
		return;
	}
	UWidget* Fallback = Return.List == EFocusList::Picker ? Btn_ConfirmCancel.Get() : GetFocusButton();
	if (CanFocus(Fallback)) Fallback->SetUserFocus(GetOwningPlayer());
	else SetUserFocus(GetOwningPlayer());
}

void UKnightMaintenanceWidget::ShowConfirm(bool bShow, bool bRestoreFocus)
{
	if (!Panel_Confirm) return;
	// The full-screen input shield is separate from the centered orange dialog frame.
	if (UImage* Dim = WidgetTree ? Cast<UImage>(WidgetTree->FindWidget(TEXT("Img_ConfirmDim"))) : nullptr)
		Dim->SetColorAndOpacity(KnightMaintenancePresentation::ModalBackdrop);
	const bool bWasShown = Panel_Confirm->IsVisible();
	if (bShow && !bWasShown)
	{
		DialogFocus = RememberDialogFocus();
		// Slate paints disabled widgets faded and see-through, which let the hangar show through the page.
		// Taking the page out of hit testing blocks the cursor and focus navigation while it still draws normally.
		if (UPanelWidget* Root = Panel_Confirm->GetParent())
			for (UWidget* Child : Root->GetAllChildren())
				if (Child != Panel_Confirm && Child->IsVisible() && Child->GetVisibility() != ESlateVisibility::HitTestInvisible)
				{
					ConfirmBlockedWidgets.Add(Child, Child->GetVisibility());
					Child->SetVisibility(ESlateVisibility::HitTestInvisible);
				}
	}
	Panel_Confirm->SetVisibility(bShow ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (!bShow)
	{
		for (const auto& Entry : ConfirmBlockedWidgets)
			if (UWidget* Widget = Entry.Key.Get(); Widget && Widget->GetVisibility() == ESlateVisibility::HitTestInvisible)
				Widget->SetVisibility(Entry.Value);   // a page that hid the layer meanwhile keeps its choice
		ConfirmBlockedWidgets.Reset();
	}
	OnDialogVisibilityChanged.ExecuteIfBound();
	if (bShow)
	{
		if (Btn_ConfirmOk) Btn_ConfirmOk->SetFocus();
		return;
	}
	if (!bWasShown) return;
	PendingConfirm = {};
	const FFocusReturn Focus = DialogFocus;
	DialogFocus = {};
	if (bRestoreFocus) RestoreFocus(Focus);
}

void UKnightMaintenanceWidget::ShowActionConfirmation(FPendingConfirm Action, const FText& Title, const FText& Body, const FText& Label)
{
	if (!Panel_Confirm || !Btn_ConfirmOk || !Btn_ConfirmCancel) return;
	PendingConfirm = Action;
	if (Txt_ConfirmTitle) Txt_ConfirmTitle->SetText(Title);
	if (Txt_ConfirmBody) Txt_ConfirmBody->SetText(Body);
	SetButtonLabel(Btn_ConfirmOk, Label);
	SetButtonLabel(Btn_ConfirmCancel, LOCTEXT("MaintenanceActionCancel", "취소"));
	SetButtonLocked(Btn_ConfirmOk, false, FText::GetEmpty());
	ShowConfirm(true);
}

void UKnightMaintenanceWidget::AcceptActionConfirmation()
{
	const FPendingConfirm Action = PendingConfirm;
	const FFocusReturn Focus = DialogFocus;
	ShowConfirm(false, false);
	switch (Action.Action)
	{
	case EConfirmAction::Craft:
		if (Category == 0 && SelectedRecipe && SelectedRecipe->GetPrimaryAssetId() == Action.Item) ExecuteSelection();
		break;
	case EConfirmAction::EquipSocket:
		if (SelectedSocketSlot == Action.Index && SelectedSocketAssignmentId == Action.Assignment
			&& SelectedSocketCandidateId == Action.Item) RequestSocketEquip();
		break;
	case EConfirmAction::UnequipSocket:
		if (SelectedSocketSlot == Action.Index && SelectedSocketAssignmentId == Action.Assignment) RequestSocketUnequip();
		break;
	}
	if (IsCraftResultOpen()) CraftResultFocus = Focus;
	else RestoreFocus(Focus);
}

void UKnightMaintenanceWidget::RequestExecute()
{
	if (!CanUseMaintenance()) return;
	if (IsTransitionActive()) return;
	if (IsCraftResultOpen() || (Panel_Confirm && Panel_Confirm->IsVisible())) return;
	if (Category == 4)
	{
		OpenMaterialSaleConfirmation();
		return;
	}
	if (Category == 2)
	{
		if (bEquipmentPickerOpen) return;
		if (!bBusy && SelectedEquipmentSlot.IsValid() && ExecuteLockReason.IsEmpty()) OpenEquipmentPicker();
		else if (Txt_Status) Txt_Status->SetText(ExecuteLockReason);
		return;
	}
	if (Category == 3)
	{
		RequestSocketEquip(true);
		return;
	}
	if (bBusy || !SelectedPart) return;
	if (Category != 0)
	{
		// Enter 실행은 버튼을 거치지 않으므로 잠금 확인.
		if (!ExecuteLockReason.IsEmpty()) { if (Txt_Status) Txt_Status->SetText(ExecuteLockReason); return; }
		ExecuteSelection();
		return;
	}
	UknightProgressionSubsystem* Progression = GetProgression();
	if (!SelectedRecipe || !Progression || !Progression->CanCraftPart(SelectedRecipe))
	{
		if (Txt_Status) Txt_Status->SetText(ExecuteLockReason.IsEmpty() ? LOCTEXT("CannotCraft", "아직 제작할 수 없습니다.") : ExecuteLockReason);
		return;
	}
	SetButtonLabel(Btn_ConfirmOk, LOCTEXT("CraftConfirmExecute", "제작"));
	SetButtonLabel(Btn_ConfirmCancel, LOCTEXT("CraftConfirmCancel", "취소"));
	SetButtonLocked(Btn_ConfirmOk, false, FText::GetEmpty());
	TArray<FText> Costs;
	for (const FknightItemCost& Cost : SelectedRecipe->Costs)
		if (Cost.Item) Costs.Add(FText::Format(LOCTEXT("ConfirmCost", "{0} {1}개"), Cost.Item->DisplayName, Cost.Count));
	if (Txt_ConfirmTitle) Txt_ConfirmTitle->SetText(FText::Format(LOCTEXT("ConfirmTitle", "{0} 제작"), PartName(SelectedPart)));
	if (Txt_ConfirmBody)
	{
		Txt_ConfirmBody->SetText(Costs.IsEmpty()
			? LOCTEXT("ConfirmBodyFree", "재료 없이 제작합니다.")
			: FText::Format(LOCTEXT("ConfirmBody", "재료를 사용해 제작합니다.\n{0}"), FText::Join(LOCTEXT("CostSeparator", ", "), Costs)));
	}
	PendingConfirm = {EConfirmAction::Craft, SelectedRecipe->GetPrimaryAssetId()};
	ShowConfirm(true);
}

void UKnightMaintenanceWidget::EnsureStatRows()
{
	if (!Stats_Rows || !WidgetTree) return;
	const int32 RowCount = StatRows().Num();
	if (StatCurrentTexts.Num() == RowCount && Stats_Rows->GetChildrenCount() == RowCount + 2) return;
	Stats_Rows->ClearChildren();
	StatLabelTexts.Reset();
	StatCurrentTexts.Reset();
	StatArrowTexts.Reset();
	StatAfterTexts.Reset();
	StatDeltaTexts.Reset();
	const TSubclassOf<UCommonTextStyle> TextStyle = BodyStyle();
	// 이름 | 현재 | → | 변경 후 | 변화량. 숫자 열 고정 폭.
	for (const FStatRow& Stat : StatRows())
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		UCommonTextBlock* Label = NewRowText(WidgetTree, TextStyle, ETextJustify::Left);
		Label->SetText(Stat.Label);
		UHorizontalBoxSlot* LabelSlot = Row->AddChildToHorizontalBox(Label);
		LabelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		LabelSlot->SetVerticalAlignment(VAlign_Center);
		UCommonTextBlock* CurrentText = NewRowText(WidgetTree, TextStyle, ETextJustify::Right);
		UCommonTextBlock* ArrowText = NewRowText(WidgetTree, TextStyle, ETextJustify::Center);
		ArrowText->SetText(LOCTEXT("StatArrow", "→"));
		ArrowText->SetColorAndOpacity(FSlateColor(DimColor));
		UCommonTextBlock* AfterText = NewRowText(WidgetTree, TextStyle, ETextJustify::Right);
		UCommonTextBlock* DeltaText = NewRowText(WidgetTree, TextStyle, ETextJustify::Right);
		AddFixed(Row, WidgetTree, CurrentText, 76.f);
		AddFixed(Row, WidgetTree, ArrowText, 32.f);
		AddFixed(Row, WidgetTree, AfterText, 76.f);
		AddFixed(Row, WidgetTree, DeltaText, 68.f);
		Stats_Rows->AddChildToVerticalBox(Row)->SetPadding(FMargin(0.f, 3.f, 12.f, 3.f));
		StatLabelTexts.Add(Label);
		StatCurrentTexts.Add(CurrentText);
		StatArrowTexts.Add(ArrowText);
		StatAfterTexts.Add(AfterText);
		StatDeltaTexts.Add(DeltaText);
	}
	PreviewStatusText = NewRowText(WidgetTree, TextStyle, ETextJustify::Left);
	PreviewStatusText->SetAutoWrapText(true);
	PreviewStatusText->SetColorAndOpacity(FSlateColor(Alert));
	Stats_Rows->AddChildToVerticalBox(PreviewStatusText)->SetPadding(FMargin(0.f, 12.f, 12.f, 0.f));
	SelectedSetFooterText = NewRowText(WidgetTree, TextStyle, ETextJustify::Left);
	SelectedSetFooterText->SetAutoWrapText(true);
	Stats_Rows->AddChildToVerticalBox(SelectedSetFooterText)->SetPadding(FMargin(0.f, 18.f, 12.f, 6.f));
}

void UKnightMaintenanceWidget::RefreshEnhancementDetails()
{
	if (Category != 1) return;
	bool bComplete = false;
	const UknightWeaponItemDefinition* Weapon = GetEnhancementTarget(bComplete);
	if (EnhancementWeaponImage)
	{
		UTexture2D* Icon = Weapon ? Weapon->Icon.LoadSynchronous() : nullptr;
		EnhancementWeaponImage->SetBrushFromTexture(Icon, true);
		EnhancementWeaponImage->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
		if (EnhancementBarPhase == EEnhancementBarPhase::Idle) CaptureEnhancementIdleTransform();
		if (EnhancementBarCanvas)
			EnhancementBarCanvas->SetVisibility(Icon && EnhancementBarPhase != EEnhancementBarPhase::Idle
				? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	TArray<FText> Lines;
	if (Weapon)
	{
		for (const FknightPartStatModifier& Mod : Weapon->StatModifiers)
			if (Mod.Attribute != UknightCoreAttributeSet::GetAttackPowerAttribute() || Mod.ModifierOp != EGameplayModOp::AddBase)
				Lines.Add(ModifierText(Mod));
	}
	if (EnhancementStatsText)
	{
		const FText Stats = FText::Join(FText::FromString(TEXT("\n")), Lines);
		EnhancementStatsText->SetText(Stats);
		EnhancementStatsText->SetVisibility(Stats.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		if (UVerticalBoxSlot* StatsSlot = Cast<UVerticalBoxSlot>(EnhancementStatsText->Slot))
			StatsSlot->SetPadding(FMargin(0.f, 0.f, 0.f, Stats.IsEmpty() ? 0.f : 20.f));
	}
	RefreshCurrency();
	RefreshWeaponUpgradePanel();
}

void UKnightMaintenanceWidget::RefreshWeaponUpgradePanel()
{
	if (!UpgradePanel) return;
	UpgradePanel->SetVisibility(Category == 1 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (Category != 1) return;
	bool bComplete = false;
	const UknightWeaponItemDefinition* const Weapon = GetEnhancementTarget(bComplete);
	UknightProgressionSubsystem* Progression = GetProgression();
	FKnightWeaponUpgradeQuote Quote;
	if (Progression && Weapon) Progression->GetWeaponUpgradeQuote(Weapon, Quote);
	const bool bQuoteKnown = Weapon && Quote.WeaponId.IsValid()
		&& Quote.Availability != EKnightWeaponUpgradeAvailability::InvalidSettings
		&& Quote.Availability != EKnightWeaponUpgradeAvailability::NoSlot
		&& Quote.Availability != EKnightWeaponUpgradeAvailability::NotOwned;
	EnhancementQuotedLevel = bQuoteKnown ? Quote.CurrentLevel : INDEX_NONE;
	const bool bMax = bQuoteKnown && Quote.Availability == EKnightWeaponUpgradeAvailability::MaxLevel;
	const bool bNext = bQuoteKnown && Quote.TargetLevel > 0;
	if (EnhancementDetailPage) EnhancementDetailPage->SetVisibility(bQuoteKnown ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Hidden);
	if (UWidget* Readout = WidgetTree->FindWidget(TEXT("EnhancementReadout")))
		// The console holds the trigger: its own glass ignores the cursor, the button inside does not.
		Readout->SetVisibility(bNext ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Hidden);
	if (UWidget* Required = WidgetTree->FindWidget(TEXT("EnhancementMaterialTitle")))
		Required->SetVisibility(bNext ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (EnhancementProjection) EnhancementProjection->SetChance(bNext ? Quote.EffectiveSuccessChance : -1.f);
	if (UpgradeHeading) UpgradeHeading->SetText(!Weapon ? LOCTEXT("UpgradeChooseTarget", "강화할 무기를 선택하세요.") : PartName(Weapon));
	const FText Levels = !bQuoteKnown ? FText::GetEmpty() : bMax
		? FText::Format(LOCTEXT("EnhancementMaxLevel", "+{0} · 최대 강화"), Quote.CurrentLevel)
		: FText::Format(LOCTEXT("EnhancementLevelTransition", "+{0}  →  +{1}"), Quote.CurrentLevel, Quote.TargetLevel);
	if (EnhancementLevels) EnhancementLevels->SetText(Levels);
	if (UpgradeAttack) UpgradeAttack->SetText(bQuoteKnown ? FText::AsNumber(Quote.CurrentWeaponAttack) : FText::GetEmpty());
	const FText Gain = bNext && Quote.NextWeaponAttackIncrease > 0.f
		? FText::Format(LOCTEXT("UpgradePositiveGain", "+{0}"), FText::AsNumber(Quote.NextWeaponAttackIncrease)) : FText::GetEmpty();
	if (EnhancementIncrease) EnhancementIncrease->SetText(Gain);
	if (UpgradeMoney)
	{
		UpgradeMoney->SetText(bNext ? FText::Format(LOCTEXT("EnhancementCost", "강화 비용  {0}"), FText::AsNumber(Quote.MoneyCost)) : FText::GetEmpty());
		UpgradeMoney->SetColorAndOpacity(FSlateColor(bNext && Progression->GetMoney() < Quote.MoneyCost ? Alert : MaintenancePrimaryColor));
	}
	const bool bHasGate = bNext && Quote.GateMaterial != nullptr;
	if (UpgradeGate)
	{
		UpgradeGate->SetText(bHasGate ? Quote.GateMaterial->DisplayName
			: bNext ? LOCTEXT("EnhancementNoGate", "필요 소재 없음") : FText::GetEmpty());
		UpgradeGateCount->SetVisibility(bHasGate ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		UpgradeGateCount->SetText(bHasGate ? FText::Format(LOCTEXT("EnhancementGateCounts", "{0} / {1}"),
			Quote.GateMaterialOwned, Quote.GateMaterialNeeded) : FText::GetEmpty());
		UpgradeGateCount->SetColorAndOpacity(FSlateColor(bHasGate && Quote.GateMaterialOwned < Quote.GateMaterialNeeded ? Alert : MaintenancePrimaryColor));
	}
	if (EnhancementMaterialImage)
	{
		UTexture2D* Icon = bHasGate ? Quote.GateMaterial->Icon.LoadSynchronous() : nullptr;
		EnhancementMaterialImage->SetBrushFromTexture(Icon, true);
		if (UWidget* Size = EnhancementMaterialImage->GetParent() ? EnhancementMaterialImage->GetParent()->GetParent() : nullptr)
			Size->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	FNumberFormattingOptions Percent;
	Percent.MaximumFractionalDigits = 0;
	Percent.RoundingMode = ERoundingMode::HalfFromZero;
	if (UpgradeChance) UpgradeChance->SetText(bNext ? FText::AsPercent(Quote.EffectiveSuccessChance, &Percent)
		: bMax ? LOCTEXT("UpgradeMax", "최대 강화") : FText::GetEmpty());
	if (EnhancementOwnedMoney)
		EnhancementOwnedMoney->SetText(bNext && Progression
			? FText::Format(LOCTEXT("CraftingMoney", "보유 돈  {0}"), FText::AsNumber(Progression->GetMoney())) : FText::GetEmpty());
	FText Reason;
	switch (Quote.Availability)
	{
	case EKnightWeaponUpgradeAvailability::Ready: break;
	case EKnightWeaponUpgradeAvailability::NoSlot: Reason = LOCTEXT("UpgradeNoSlot", "저장 슬롯을 선택하세요."); break;
	case EKnightWeaponUpgradeAvailability::NotOwned: Reason = LOCTEXT("UpgradeNotOwned", "보유하지 않은 무기입니다."); break;
	case EKnightWeaponUpgradeAvailability::MaxLevel: Reason = LOCTEXT("UpgradeMax", "최대 강화"); break;
	case EKnightWeaponUpgradeAvailability::InsufficientMoney: break;
	case EKnightWeaponUpgradeAvailability::MissingMaterial: Reason = LOCTEXT("UpgradeNoGate", "관문 소재가 부족합니다."); break;
	case EKnightWeaponUpgradeAvailability::SaveBlocked: Reason = LOCTEXT("UpgradeSaveBlocked", "저장 처리 중입니다. 잠시 후 다시 시도하세요."); break;
	default: Reason = !Weapon && !EnhancementTargetId.IsValid()
		? LOCTEXT("UpgradePickFirst", "왼쪽 보유 무기 목록에서 선택하세요.")
		: LOCTEXT("UpgradeInvalid", "무기 정의 또는 강화 설정을 확인할 수 없습니다."); break;
	}
	if (UpgradeResult)
	{
		// At the cap the level already says MAX. Retain the disabled action's explanation.
		const FText Message = UpgradeResultMessage.IsEmpty() ? (UpgradeSaveStatusMessage.IsEmpty() ? (bMax ? FText::GetEmpty() : Reason) : UpgradeSaveStatusMessage)
			: UpgradeSaveStatusMessage.IsEmpty() ? UpgradeResultMessage
			: FText::Format(LOCTEXT("UpgradeOutcomeAndSave", "{0}\n{1}"), UpgradeResultMessage, UpgradeSaveStatusMessage);
		UpgradeResult->SetText(Message);
		UpgradeResult->SetVisibility(Message.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	SetButtonLocked(UpgradeButton, bBusy || !bComplete || Quote.Availability != EKnightWeaponUpgradeAvailability::Ready, Reason);
}

void UKnightMaintenanceWidget::RequestWeaponUpgrade()
{
	if (!CanUseMaintenance()) return;
	if (IsTransitionActive()) return;
	if (bBusy || Category != 1
		|| (Panel_Confirm && Panel_Confirm->IsVisible())) return;
	UknightProgressionSubsystem* Progression = GetProgression();
	const UknightSaveSubsystem* const Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	bool bComplete = false;
	const UknightWeaponItemDefinition* const Weapon = GetEnhancementTarget(bComplete);
	FKnightWeaponUpgradeQuote Quote;
	if (Progression && Weapon) Progression->GetWeaponUpgradeQuote(Weapon, Quote);
	if (!Progression || !Saves || !Saves->CanStartAtomicTransaction() || !bComplete || !Weapon
		|| Weapon->GetPrimaryAssetId() != EnhancementTargetId
		|| Saves->GetActiveSlotId() != EnhancementTargetProfileId || Quote.CurrentLevel != EnhancementQuotedLevel
		|| Quote.Availability != EKnightWeaponUpgradeAvailability::Ready)
	{
		UpgradeResultMessage = LOCTEXT("UpgradePreconditionFailed", "강화 요청 불가: 대상, 보유량 또는 저장 상태를 확인하세요.");
		RefreshEnhancementDetails();
		return;
	}
	const FText PreviousDisplayedChance = UpgradeChance ? UpgradeChance->GetText() : FText::GetEmpty();
	bBusy = true;
	FKnightWeaponUpgradeReceipt Receipt;
	const EKnightWeaponUpgradeOutcome Outcome = Progression->TryUpgradeWeapon(Weapon, Receipt);
	bBusy = false;
	if (Outcome != EKnightWeaponUpgradeOutcome::Rejected)
	{
		ClearResultValues();
		StartEnhancementBars(Outcome);
		bAwaitingUpgradeSave = true;
		bUpgradeSaveFailed = false;
		UpgradeSaveStatusMessage = FText::GetEmpty();
		PendingUpgradeWeaponId = EnhancementTargetId;
		PendingUpgradeProfileId = Saves->GetActiveSlotId();
	}
	UpgradeResultMessage = Outcome == EKnightWeaponUpgradeOutcome::Success
		? FText::Format(LOCTEXT("UpgradeSucceeded", "강화 성공: +{0}"), Receipt.NewLevel)
		: Outcome == EKnightWeaponUpgradeOutcome::ChanceFailed
			? FText::GetEmpty()
			: LOCTEXT("UpgradeRejected", "강화 요청이 거절됐습니다. 조건을 확인하세요.");
	RebuildEnhancementTarget();
	if (Outcome == EKnightWeaponUpgradeOutcome::Rejected) return;

	FKnightWeaponUpgradeQuote UpdatedQuote;
	Progression->GetWeaponUpgradeQuote(Weapon, UpdatedQuote);
	if (Outcome == EKnightWeaponUpgradeOutcome::Success)
	{
		if (UpdatedQuote.CurrentLevel > Quote.CurrentLevel)
		{
			if (EnhancementTargetButton)
				PulseResultValue(Cast<UTextBlock>(EnhancementTargetButton->GetWidgetFromName(TEXT("Txt_State"))));
			PulseResultValue(UpgradeResult);
		}
		if (UpdatedQuote.CurrentWeaponAttack > Quote.CurrentWeaponAttack)
			PulseResultValue(UpgradeAttack);
	}
	else if (UpgradeChance && UpdatedQuote.EffectiveSuccessChance > Quote.EffectiveSuccessChance
		&& !UpgradeChance->GetText().EqualTo(PreviousDisplayedChance))
	{
		PulseResultValue(UpgradeChance);
	}
}

void UKnightMaintenanceWidget::RefreshMaterials(const UknightCraftRecipeDefinition* Recipe, UknightProgressionSubsystem* Progression)
{
	if (!Box_Materials || !WidgetTree) return;
	Box_Materials->ClearChildren();
	const UknightSaveSubsystem* const Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	const bool bCanReadOwned = Progression && Saves && Saves->HasSelectedSlot();
	const TSubclassOf<UCommonTextStyle> TextStyle = BodyStyle();
	auto AddLine = [this, &TextStyle](const FText& Left, const FText& Right, const FLinearColor& RightColor, const UknightItemDefinition* Item = nullptr)
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		if (Item)
		{
			// Reserve the same column even if an item has no illustration yet.
			USizeBox* Tile = WidgetTree->ConstructWidget<USizeBox>();
			Tile->SetWidthOverride(32.f);
			Tile->SetHeightOverride(32.f);
			auto* TileSlot = Row->AddChildToHorizontalBox(Tile);
			TileSlot->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
			TileSlot->SetVerticalAlignment(VAlign_Center);
			if (UTexture2D* Icon = Item->Icon.LoadSynchronous())
			{
				UImage* Picture = WidgetTree->ConstructWidget<UImage>();
				Picture->SetBrushFromTexture(Icon);
				Picture->SetVisibility(ESlateVisibility::HitTestInvisible);
				Tile->SetContent(Picture);
			}
		}
		UCommonTextBlock* Name = NewRowText(WidgetTree, TextStyle, ETextJustify::Left);
		Name->SetText(Left);
		Name->SetAutoWrapText(true);
		UHorizontalBoxSlot* NameSlot = Row->AddChildToHorizontalBox(Name);
		NameSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		NameSlot->SetPadding(FMargin(0.f, 0.f, KnightMaintenancePresentation::ControlGap, 0.f));
		NameSlot->SetVerticalAlignment(VAlign_Center);
		UCommonTextBlock* Count = NewRowText(WidgetTree, TextStyle, ETextJustify::Right);
		Count->SetText(Right);
		Count->SetFont(FKnightHoloSurface::MakeFont(TEXT("Regular"), 15));
		Count->SetAutoWrapText(true);
		auto* CountSlot = Row->AddChildToHorizontalBox(Count);
		FSlateChildSize CountWidth(ESlateSizeRule::Fill);
		CountWidth.Value = .90f;
		CountSlot->SetSize(CountWidth);
		CountSlot->SetVerticalAlignment(VAlign_Center);
		Box_Materials->AddChildToVerticalBox(Row)->SetPadding(FMargin(0.f, 4.f));
		// 추가 후에 색 지정 (위젯 생성 시 텍스트 스타일이 색을 덮어씀).
		Count->SetColorAndOpacity(FSlateColor(RightColor));
	};
	if (Recipe && Recipe->Costs.IsEmpty())
	{
		AddLine(LOCTEXT("NoMaterials", "필요 재료 없음"), FText::GetEmpty(), MaintenancePrimaryColor);
	}
	for (const FknightItemCost& Cost : Recipe ? Recipe->Costs : TArray<FknightItemCost>())
	{
		if (!Cost.Item || !Cost.Item->GetPrimaryAssetId().IsValid() || Cost.Count <= 0)
		{
			AddLine(LOCTEXT("InvalidCost", "재료 정의를 확인할 수 없습니다."),
				LOCTEXT("CostUnavailable", "이용 불가"), Alert);
			continue;
		}
		const FText Name = Cost.Item->DisplayName.IsEmpty() ? FText::FromString(Cost.Item->GetName()) : Cost.Item->DisplayName;
		if (!bCanReadOwned)
		{
			AddLine(Name, FText::Format(LOCTEXT("OwnedUnavailable", "보유 확인 불가 / 필요 {0}"), Cost.Count), Alert);
			continue;
		}
		const int32 Have = Progression->GetItemCount(Cost.Item);
		AddLine(Name, FText::Format(LOCTEXT("MaterialCount", "보유 {0} / 필요 {1}"), Have, Cost.Count),
			Have >= Cost.Count ? KnightMaintenancePresentation::Highlight : Alert, Cost.Item);
	}
	if (Txt_StageReq)
	{
		const bool bHasStage = Recipe && !Recipe->RequiredClearedStageId.IsNone();
		Txt_StageReq->SetVisibility(bHasStage ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bHasStage)
		{
			FText StageName = FText::FromName(Recipe->RequiredClearedStageId);
			FKnightStageDefinition Stage;
			const UKnightGameFlowSubsystem* Flow = GetGameInstance() ? GetGameInstance()->GetSubsystem<UKnightGameFlowSubsystem>() : nullptr;
			if (Flow && Flow->FindStageDefinition(Recipe->RequiredClearedStageId, Stage) && !Stage.DisplayName.IsEmpty()) StageName = Stage.DisplayName;
			const bool bCleared = Progression && Progression->IsStageCleared(Recipe->RequiredClearedStageId);
			Txt_StageReq->SetText(FText::Format(bCleared ? LOCTEXT("StageCleared", "필요 스테이지 · {0} 클리어 (완료)")
				: LOCTEXT("StageNotCleared", "필요 스테이지 · {0} 클리어"), StageName));
			Txt_StageReq->SetColorAndOpacity(FSlateColor(bCleared ? Mist : Alert));
		}
	}
}

void UKnightMaintenanceWidget::RefreshDetails()
{
	if (Category == 2) { RefreshEquipmentDetails(); return; }
	SyncCraftingPreview();
	if (Category == 3) { RefreshSocketDetails(); return; }
	if (Category == 1) { RefreshEnhancementDetails(); return; }
	const bool bCraftingSelectionMissing = Category == 0 && !SelectedPart;
	if (Stats_Rows) Stats_Rows->SetVisibility(bCraftingSelectionMissing ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	if (Txt_SetInfo) Txt_SetInfo->SetVisibility(ESlateVisibility::Visible);
	if (Txt_ActiveSets) Txt_ActiveSets->SetVisibility(ESlateVisibility::Visible);
	UknightProgressionSubsystem* Progression = GetProgression();
	const UknightMaintenanceCatalog* Catalog = UknightEquipmentSettings::LoadCatalog();
	const knightEquipmentStats::FLoadout Loadout = knightEquipmentStats::ReadLoadout(Progression, Catalog);
	const UknightPartItemDefinition* Equipped = Loadout.FindRef(Slot);
	// 제작에는 레시피를 선택하기 전 장착 장비 정보를 섞어 보여주지 않는다.
	const UknightPartItemDefinition* Shown = SelectedPart ? SelectedPart.Get() : Category == 0 ? nullptr : Equipped;
	const bool bShownEquipped = Shown && Shown == Equipped;

	const bool bWantPrediction = SelectedPart && !bShownEquipped;
	const FknightEquipmentComparison Comparison = bWantPrediction
		? knightEquipmentStats::CompareReplacement(Loadout, SelectedPart->SlotTag, SelectedPart, Catalog, Progression)
		: FknightEquipmentComparison();
	const FknightEquipmentStats Current = bWantPrediction ? Comparison.Current
		: knightEquipmentStats::Calculate(Loadout, Catalog, Progression);
	const FknightEquipmentStats& Predicted = Comparison.Replacement;
	const bool bHasPrediction = bWantPrediction && Comparison.bExact;

	if (Txt_PartName) Txt_PartName->SetText(Shown ? PartName(Shown) : Category == 0
		? LOCTEXT("PickCraftRecipe", "제작할 장비를 선택하세요.") : LOCTEXT("NothingEquipped", "장착된 장비 없음"));
	if (Txt_PartState)
	{
		FText State;
		FLinearColor Color = Mist;
		if (Category == 0 && SelectedRecipe && !(Progression && Progression->IsCraftRecipeUnlocked(SelectedRecipe)))
			State = LOCTEXT("StateLocked", "미해금");
		else if (bShownEquipped) { State = LOCTEXT("StateEquipped", "장착 중"); Color = Ember; }
		else if (Shown && SelectedRecipe)
		{
			const bool bCan = Progression && Progression->CanCraftPart(SelectedRecipe);
			const int32 Owned = Progression ? Progression->GetItemCount(Shown) : 0;
			State = Owned > 0 ? FText::Format(LOCTEXT("StateOwned", "보유 {0}"), Owned)
				: bCan ? LOCTEXT("StateCraftable", "제작 가능") : LOCTEXT("StateMissing", "재료 부족");
			Color = bCan ? Frost : DimColor;
		}
		else if (Shown) State = FText::Format(LOCTEXT("StateOwned", "보유 {0}"), Progression ? Progression->GetItemCount(Shown) : 0);
		if (Category == 0 && Shown)
		{
			State = FText::Format(LOCTEXT("StateOwned", "보유 {0}"), Progression ? Progression->GetItemCount(Shown) : 0);
			if (!SelectedRecipe) State = LOCTEXT("StarterWeapon", "기본 지급");
			else if (!(Progression && Progression->IsCraftRecipeUnlocked(SelectedRecipe)))
				State = FText::Format(LOCTEXT("CraftPreviewLockedOwned", "{0} · 미해금"), State);
		}
		Txt_PartState->SetText(State);
		Txt_PartState->SetColorAndOpacity(FSlateColor(Color));
		Txt_PartState->SetVisibility(State.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (Txt_PartDesc)
	{
		Txt_PartDesc->SetText(FText::GetEmpty());
		Txt_PartDesc->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (Txt_Bonus)
	{
		// Keep each localized modifier and its value together, even in the two-column summary.
		UVerticalBox* Summary = Cast<UVerticalBox>(WidgetTree->FindWidget(TEXT("CraftingModifiers")));
		const bool bGrid = Summary && Shown && Category == 0 && !Shown->StatModifiers.IsEmpty();
		if (Summary)
		{
			Summary->ClearChildren();
			Summary->SetVisibility(bGrid ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
		const FText Bonus = Shown && !bGrid ? JoinModifiers(Shown->StatModifiers) : FText::GetEmpty();
		Txt_Bonus->SetText(Bonus);
		Txt_Bonus->SetVisibility(Bonus.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		if (bGrid)
		{
			UHorizontalBox* Line = nullptr;
			for (int32 I = 0; I < Shown->StatModifiers.Num(); ++I)
			{
				if ((I % 2) == 0)
				{
					Line = WidgetTree->ConstructWidget<UHorizontalBox>();
					Summary->AddChildToVerticalBox(Line);
				}
				UCommonTextBlock* Caption = NewRowText(WidgetTree, BodyStyle(), ETextJustify::Left);
				Caption->SetText(ModifierText(Shown->StatModifiers[I]));
				Caption->SetAutoWrapText(false);
				Caption->SetColorAndOpacity(KnightMaintenancePresentation::Highlight);
				UScaleBox* Fit = WidgetTree->ConstructWidget<UScaleBox>();
				Fit->SetStretch(EStretch::ScaleToFit);
				Fit->SetStretchDirection(EStretchDirection::DownOnly);
				Fit->SetContent(Caption);
				CastChecked<UScaleBoxSlot>(Caption->Slot)->SetHorizontalAlignment(HAlign_Left);
				UHorizontalBoxSlot* Cell = Line->AddChildToHorizontalBox(Fit);
				Cell->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				if (I % 2) Cell->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
			}
		}
	}
	if (Img_Selected)
	{
		UTexture2D* Icon = Shown ? Shown->Icon.LoadSynchronous() : nullptr;
		if (Icon) Img_Selected->SetBrushFromTexture(Icon, true);
		Img_Selected->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (UWidget* Thumbnail = WidgetTree ? WidgetTree->FindWidget(TEXT("SelectedImageFrame")) : nullptr)
			Thumbnail->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}

	// 스펙: 현재값, 다른 장비 선택 시 변경 후 값.
	EnsureStatRows();
	if (PreviewStatusText)
	{
		FText Status;
		if (Category == 0 && !bCraftingSelectionMissing && !Current.bComplete)
			Status = FText::Format(LOCTEXT("CurrentCalculationIncomplete", "현재 스탯 계산 불가: {0}"), Current.IncompleteReason);
		else if (Category == 0 && bWantPrediction && !Comparison.bExact)
			Status = FText::Format(LOCTEXT("ReplacementCalculationIncomplete", "교체 예상치 계산 불가: {0}"), Comparison.IncompleteReason);
		PreviewStatusText->SetText(Status);
		PreviewStatusText->SetVisibility(Status.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (SelectedSetFooterText)
	{
		const FText SetDetails = Category == 0 && Shown ? SetInfoText(Shown, Catalog, Current,
			bHasPrediction ? &Predicted : nullptr) : FText::GetEmpty();
		SelectedSetFooterText->SetText(SetDetails.IsEmpty() ? FText::GetEmpty()
			: FText::Format(LOCTEXT("SelectedSetFooter", "선택 장비 세트\n{0}"), SetDetails));
		SelectedSetFooterText->SetVisibility(SetDetails.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	const TArray<FStatRow>& Rows = StatRows();
	for (int32 Index = 0; Index < Rows.Num() && Index < StatCurrentTexts.Num(); ++Index)
	{
		const FStatRow& Stat = Rows[Index];
		if (!Current.bComplete)
		{
			StatCurrentTexts[Index]->SetText(Category == 0 ? LOCTEXT("StatUnknown", "—") : FText::GetEmpty());
			StatArrowTexts[Index]->SetVisibility(ESlateVisibility::Hidden);
			StatAfterTexts[Index]->SetText(FText::GetEmpty());
			StatDeltaTexts[Index]->SetText(Category != 0 && Index == 0 ? FText::Format(LOCTEXT("StatsUnavailable", "계산 불가: {0}"), Current.IncompleteReason) : FText::GetEmpty());
			continue;
		}
		const int32 Now = DisplayNumber(Current.Values.FindRef(Stat.Attribute), Stat.bPercent);
		const int32 After = bHasPrediction ? DisplayNumber(Predicted.Values.FindRef(Stat.Attribute), Stat.bPercent) : Now;
		const int32 Delta = After - Now;
		StatCurrentTexts[Index]->SetText(FormatNumber(Now, Stat.bPercent, false));
		StatLabelTexts[Index]->SetColorAndOpacity(FSlateColor(Delta != 0 ? MaintenancePrimaryColor : Mist));
		StatArrowTexts[Index]->SetVisibility(Delta != 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
		StatAfterTexts[Index]->SetText(Delta != 0 ? FormatNumber(After, Stat.bPercent, false) : FText::GetEmpty());
		StatDeltaTexts[Index]->SetText(Delta != 0 ? FormatNumber(Delta, Stat.bPercent, true) : FText::GetEmpty());
		StatDeltaTexts[Index]->SetColorAndOpacity(FSlateColor(Delta > 0 ? Increase : Alert));
	}
	for (UCommonTextBlock* Text : StatArrowTexts)
		if (Text && Text->GetParent()) Text->GetParent()->SetVisibility(Category == 0 ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	for (UCommonTextBlock* Text : StatAfterTexts)
		if (Text && Text->GetParent()) Text->GetParent()->SetVisibility(Category == 0 ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	for (UCommonTextBlock* Text : StatDeltaTexts)
		if (Text && Text->GetParent()) Text->GetParent()->SetVisibility(ESlateVisibility::Visible);

	if (Txt_SetInfo)
	{
		FText Info = SetInfoText(Shown, Catalog, Current, bHasPrediction ? &Predicted : nullptr);
		if (SelectedPart && !bShownEquipped && !bHasPrediction)
			Info = FText::Format(LOCTEXT("SetPredictionFailed", "{0}\n장착 후 수치를 계산할 수 없습니다."), Info);
		Txt_SetInfo->SetText(Info);
	}
	if (Txt_ActiveSets) Txt_ActiveSets->SetText(ActiveSetsText(Catalog, Current));
	RefreshMaterials(Category == 0 ? SelectedRecipe.Get() : nullptr, Progression);
	RefreshWeaponUpgradePanel();

	// 비활성 대신 잠금: 흐리게 보이고, 누르면 이유 표시.
	if (Btn_Execute)
	{
		ExecuteLockReason = FText::GetEmpty();
		if (!SelectedPart) ExecuteLockReason = LOCTEXT("LockPick", "목록에서 장비를 선택하세요.");
		else if (Category == 0 && !SelectedRecipe) ExecuteLockReason = LOCTEXT("StarterWeapon", "기본 지급");
		else if (Category == 0 && !(Progression && Progression->IsCraftRecipeUnlocked(SelectedRecipe)))
			ExecuteLockReason = LOCTEXT("LockQuest", "미해금");
		else if (Category == 0 && Progression && Progression->GetItemCount(SelectedPart) > 0)
			ExecuteLockReason = LOCTEXT("LockAlreadyOwned", "이미 보유한 장비입니다.");
		else if (Category == 0 && !(SelectedRecipe && Progression && Progression->CanCraftPart(SelectedRecipe)))
			ExecuteLockReason = LOCTEXT("LockMaterials", "재료가 부족합니다.");
		else if (Category != 0 && bShownEquipped) ExecuteLockReason = LOCTEXT("LockEquipped", "이미 장착 중입니다.");
		else if (Category != 0 && !(Progression && Progression->GetItemCount(SelectedPart) > 0)) ExecuteLockReason = LOCTEXT("LockNotOwned", "보유하지 않은 장비입니다.");
		SetButtonLabel(Btn_Execute, Category == 0 ? LOCTEXT("ActionCraft", "제작") : LOCTEXT("ActionEquip", "장착"));
		// A prior rejected click must not leave a stale lock notice after a clear or selection change.
		if (Category == 0 && Txt_Status && Txt_Status->GetText().EqualTo(LOCTEXT("LockQuest", "미해금"))
			&& !ExecuteLockReason.EqualTo(LOCTEXT("LockQuest", "미해금"))) Txt_Status->SetText(FText::GetEmpty());
		Btn_Execute->SetVisibility(Category == 0 && !SelectedRecipe ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
		SetButtonLocked(Btn_Execute, bBusy || !ExecuteLockReason.IsEmpty(), ExecuteLockReason);
	}
	if (Btn_Unequip)
	{
		UnequipLockReason = bShownEquipped ? FText::GetEmpty() : LOCTEXT("LockNotEquipped", "장착 중인 장비가 아닙니다.");
		Btn_Unequip->SetVisibility(Category == 0 ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
		SetButtonLocked(Btn_Unequip, bBusy || !UnequipLockReason.IsEmpty(), UnequipLockReason);
	}
}

void UKnightMaintenanceWidget::RefreshEquipmentDetails()
{
	if (Category != 2) return;
	if (Switcher_Info) Switcher_Info->SetActiveWidgetIndex(InfoSpec);
	if (Stats_Rows) Stats_Rows->SetVisibility(ESlateVisibility::Visible);
	EnsureStatRows();
	UknightProgressionSubsystem* const Progression = GetProgression();
	const UknightSaveSubsystem* const Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	const bool bCanMutate = Saves && Saves->CanStartAtomicTransaction();
	const UknightMaintenanceCatalog* const Catalog = UknightEquipmentSettings::LoadCatalog();
	bool bSlotsComplete = false;
	const UknightPartItemDefinition* const Part = SelectedEquipmentSlot.IsValid()
		? GetEquippedInSelectedSlot(bSlotsComplete) : nullptr;
	SyncCraftingPreview(Part);
	if (!SelectedEquipmentSlot.IsValid())
	{
		TArray<FKnightMainEquipmentSlot> Slots;
		bSlotsComplete = Progression && Progression->GetMainEquipmentSlots(Slots);
	}
	const FknightEquipmentStats Overall = knightEquipmentStats::Calculate(
		knightEquipmentStats::ReadLoadout(Progression, Catalog), Catalog, Progression);
	const FknightItemContribution Individual = Part
		? knightEquipmentStats::CalculateItemContribution(Part, Progression) : FknightItemContribution();
	const bool bIndividual = SelectedEquipmentSlot.IsValid();
	const bool bKnown = bIndividual ? (Part && Individual.bComplete) : (bSlotsComplete && Catalog && Overall.bComplete);
	if (Txt_PartName) Txt_PartName->SetText(!bIndividual ? LOCTEXT("EquipmentOverview", "현재 장비")
		: Part ? PartName(Part) : MainEquipmentSlotLabel(SelectedEquipmentSlot));
	if (Txt_PartState)
	{
		Txt_PartState->SetText(!bIndividual ? LOCTEXT("EquipmentFiveSlots", "무기 · 머리 · 몸 · 팔 · 다리")
			: Part ? LOCTEXT("EquipmentSelectedEquipped", "장착 중")
			: bSlotsComplete ? LOCTEXT("EquipmentSelectedEmpty", "빈 슬롯") : LOCTEXT("EquipmentSelectedUnknown", "장착 정보 확인 불가"));
		Txt_PartState->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (Txt_PartDesc)
	{
		Txt_PartDesc->SetText(!bIndividual ? LOCTEXT("EquipmentOverviewHint", "왼쪽 슬롯을 선택하면 해당 장비의 개별 기여를 볼 수 있습니다.")
			: Part ? LOCTEXT("EquipmentIndividualHint", "개별 장비 기여입니다. 세트 보너스는 포함하지 않습니다.")
			: bSlotsComplete ? LOCTEXT("EquipmentEmptyHint", "장착한 장비가 없습니다. 교체에서 보유 장비를 선택하세요.")
			: LOCTEXT("EquipmentUnknownHint", "저장 슬롯 또는 장비 정의를 확인하세요."));
		Txt_PartDesc->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (Img_Selected)
	{
		UTexture2D* const Icon = Part ? Part->Icon.LoadSynchronous() : nullptr;
		if (Icon) Img_Selected->SetBrushFromTexture(Icon, true);
		Img_Selected->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (UWidget* Thumbnail = WidgetTree ? WidgetTree->FindWidget(TEXT("SelectedImageFrame")) : nullptr)
			Thumbnail->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (Txt_Bonus)
	{
		TArray<FText> Extra;
		if (bIndividual && bKnown)
			for (const TPair<FGameplayAttribute, float>& Entry : Individual.Values)
			{
				if (FindStatRow(Entry.Key) || FMath::IsNearlyZero(Entry.Value)) continue;
				const FExtraStat* const Info = FindExtraStat(Entry.Key);
				FText Number;
				if (Info && Info->bDecimal)
				{
					FNumberFormattingOptions Options;
					Options.AlwaysSign = true;
					Options.MaximumFractionalDigits = 1;
					Number = FText::AsNumber(Entry.Value, &Options);
				}
				else Number = FormatNumber(DisplayNumber(Entry.Value, IsPercentStat(Entry.Key)), IsPercentStat(Entry.Key), true);
				Extra.Add(FText::Format(LOCTEXT("EquipmentExtraStat", "{0} {1}"), StatLabel(Entry.Key), Number));
			}
		Txt_Bonus->SetText(FText::Join(FText::FromString(TEXT(" · ")), Extra));
		Txt_Bonus->SetVisibility(Extra.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (PreviewStatusText)
	{
		FText Warning;
		if (!bSlotsComplete) Warning = LOCTEXT("EquipmentIncompleteLoadout", "장착 정보가 불완전합니다. 일부 정의 또는 세이브 슬롯을 확인하세요.");
		else if (bIndividual && Part && !Individual.bComplete)
			Warning = FText::Format(LOCTEXT("EquipmentIncompleteItem", "개별 효과 계산 불가: {0}"), Individual.IncompleteReason);
		else if (!bIndividual && !Overall.bComplete)
			Warning = FText::Format(LOCTEXT("EquipmentIncompleteOverall", "전체 스탯 계산 불가: {0}"), Overall.IncompleteReason);
		PreviewStatusText->SetText(Warning);
		PreviewStatusText->SetVisibility(Warning.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	for (int32 Index = 0; Index < StatRows().Num() && Index < StatCurrentTexts.Num(); ++Index)
	{
		const FStatRow& Row = StatRows()[Index];
		const float Value = bIndividual ? Individual.Values.FindRef(Row.Attribute) : Overall.Values.FindRef(Row.Attribute);
		const int32 Rounded = DisplayNumber(Value, Row.bPercent);
		StatCurrentTexts[Index]->SetText(!bKnown || (bIndividual && Rounded == 0) ? LOCTEXT("EquipmentStatDash", "—")
			: FormatNumber(Rounded, Row.bPercent, bIndividual));
		StatLabelTexts[Index]->SetColorAndOpacity(FSlateColor(Mist));
		StatArrowTexts[Index]->SetVisibility(ESlateVisibility::Collapsed);
		StatAfterTexts[Index]->SetText(FText::GetEmpty());
		StatDeltaTexts[Index]->SetText(FText::GetEmpty());
	}
	for (UCommonTextBlock* Text : StatArrowTexts) if (Text && Text->GetParent()) Text->GetParent()->SetVisibility(ESlateVisibility::Collapsed);
	for (UCommonTextBlock* Text : StatAfterTexts) if (Text && Text->GetParent()) Text->GetParent()->SetVisibility(ESlateVisibility::Collapsed);
	for (UCommonTextBlock* Text : StatDeltaTexts) if (Text && Text->GetParent()) Text->GetParent()->SetVisibility(ESlateVisibility::Collapsed);
	if (UpgradePanel) UpgradePanel->SetVisibility(ESlateVisibility::Collapsed);
	if (SelectedSetFooterText)
	{
		const FText Sets = bSlotsComplete && Catalog && Overall.bComplete ? ActiveSetsText(Catalog, Overall) : FText::GetEmpty();
		SelectedSetFooterText->SetText(Sets.IsEmpty() ? FText::GetEmpty()
			: FText::Format(LOCTEXT("EquipmentActiveSets", "현재 활성 세트\n{0}"), Sets));
		SelectedSetFooterText->SetVisibility(Sets.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (Txt_ActiveSets) Txt_ActiveSets->SetText(bSlotsComplete && Catalog && Overall.bComplete ? ActiveSetsText(Catalog, Overall) : FText::GetEmpty());
	if (Btn_Execute)
	{
		SetButtonLabel(Btn_Execute, LOCTEXT("EquipmentReplace", "교체"));
		// The nearby row action is the primary equipment control; keep crafting/socket uses intact.
		Btn_Execute->SetVisibility(ESlateVisibility::Collapsed);
		TArray<const UknightPartItemDefinition*> Owned;
		const bool bOwnedComplete = bIndividual && GetCompatibleOwnedEquipment(SelectedEquipmentSlot, Owned);
		ExecuteLockReason = !bSlotsComplete || !bOwnedComplete ? LOCTEXT("EquipmentUnavailable", "장착 또는 보유 장비 정보가 불완전합니다.")
			: !bCanMutate ? LOCTEXT("EquipmentSaveBusy", "저장 처리 중입니다. 잠시 후 다시 시도하세요.")
			: Owned.IsEmpty() ? LOCTEXT("EquipmentNoOwned", "이 슬롯에 장착할 보유 장비가 없습니다.") : FText::GetEmpty();
		SetButtonLocked(Btn_Execute, bBusy || !ExecuteLockReason.IsEmpty(), ExecuteLockReason);
	}
	if (Btn_Unequip)
	{
		Btn_Unequip->SetVisibility(bIndividual ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		UnequipLockReason = !bSlotsComplete ? LOCTEXT("EquipmentUnequipUnknown", "장착 정보를 확인할 수 없습니다.")
			: !bCanMutate ? LOCTEXT("EquipmentUnequipSaveBusy", "저장 처리 중입니다. 잠시 후 다시 시도하세요.")
			: !Part ? LOCTEXT("EquipmentNothingToUnequip", "선택한 슬롯이 비어 있습니다.") : FText::GetEmpty();
		SetButtonLocked(Btn_Unequip, bBusy || !UnequipLockReason.IsEmpty(), UnequipLockReason);
	}
	RefreshNearbyEquipmentAction(Part != nullptr);
}

void UKnightMaintenanceWidget::ExecuteSelection()
{
	if (!CanUseMaintenance()) return;
	if (IsCraftResultOpen()) return;
	if (Category == 3)
	{
		RequestSocketEquip();
		return;
	}
	const UknightPartItemDefinition* const ActionPart = Category == 2 ? EquipmentPickerCandidate.Get() : SelectedPart.Get();
	if (bBusy || !ActionPart || (Category == 2 && (!bEquipmentPickerOpen || ActionPart->SlotTag != SelectedEquipmentSlot))) return;
	UknightProgressionSubsystem* Progression = GetProgression();
	if (!Progression) return;
	TArray<TPair<const UknightItemDefinition*, int32>> BeforeCraft;
	if (Category == 0 && SelectedRecipe)
	{
		BeforeCraft.Emplace(ActionPart, Progression->GetItemCount(ActionPart));
		TSet<FPrimaryAssetId> SeenCosts;
		for (const FknightItemCost& Cost : SelectedRecipe->Costs)
		{
			if (!Cost.Item || Cost.Count <= 0) continue;
			bool bAlreadySeen = false;
			SeenCosts.Add(Cost.Item->GetPrimaryAssetId(), &bAlreadySeen);
			if (!bAlreadySeen) BeforeCraft.Emplace(Cost.Item.Get(), Progression->GetItemCount(Cost.Item));
		}
	}
	const UknightPartItemDefinition* PreviousEquipment = Category == 2 ? Progression->GetEquippedPart(ActionPart->SlotTag) : nullptr;
	bBusy = true;
	bool bSuccess = false;
	if (Category == 0) bSuccess = SelectedRecipe && Progression->CraftPart(SelectedRecipe);
	else if (Progression->GetItemCount(ActionPart) > 0)
	{
		FText FailureReason;
		bSuccess = TryEquipOwnedPart(ActionPart, FailureReason);
	}
	bBusy = false;
	if (Category == 2 && bSuccess) CloseEquipmentPicker(true);
	if (Category == 0)
	{
		RefreshCraftingAfterTransaction();
		if (bSuccess)
		{
			TArray<FCraftQuantityChange> Changes;
			for (const auto& [Item, Before] : BeforeCraft)
			{
				const int32 After = Progression->GetItemCount(Item);
				if (Before == After) continue;
				const FText Label = Item == ActionPart ? LOCTEXT("CraftOwnedResult", "장비 보유량")
					: Item->DisplayName.IsEmpty() ? FText::FromString(Item->GetName()) : Item->DisplayName;
				Changes.Add({Label, Before, After});
			}
			PlayMaintenanceSound(SuccessSound);
			OpenCraftResult(ActionPart, Changes);
		}
	}
	else
	{
		RebuildList();
		const int32 SlotIndex = MainEquipmentSlotTags().IndexOfByKey(ActionPart->SlotTag);
		if (bSuccess && PreviousEquipment != ActionPart && EquipmentSlotButtons.IsValidIndex(SlotIndex))
			UKnightMaintenanceStateExtension::PulseResultFrame(EquipmentSlotButtons[SlotIndex]);
	}
	if (Txt_Status)
	{
		Txt_Status->SetText(!bSuccess ? LOCTEXT("ActionFailed", "요청 실패: 재료·소유 상태·적재 한도를 확인하세요.")
			: Category == 0 ? LOCTEXT("Crafted", "제작했습니다.") : LOCTEXT("Equipped", "장착했습니다."));
	}
}

void UKnightMaintenanceWidget::UnequipSelection()
{
	if (!CanUseMaintenance()) return;
	if (IsCraftResultOpen()) return;
	if (bEquipmentPickerOpen) return;
	if (Category == 3)
	{
		RequestSocketUnequip();
		return;
	}
	UknightProgressionSubsystem* Progression = GetProgression();
	const knightEquipmentStats::FLoadout Loadout = knightEquipmentStats::ReadLoadout(Progression, UknightEquipmentSettings::LoadCatalog());
	bool bSlotComplete = false;
	const UknightPartItemDefinition* Target = Category == 2 ? GetEquippedInSelectedSlot(bSlotComplete)
		: SelectedPart ? SelectedPart.Get() : Loadout.FindRef(Slot);
	const UknightSaveSubsystem* const Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	if (Category == 2 && (!SelectedEquipmentSlot.IsValid() || !bSlotComplete || !Saves || !Saves->CanStartAtomicTransaction())) return;
	if (bBusy || !Target || Category == 0 || !Progression || Loadout.FindRef(Target->SlotTag) != Target) return;
	bBusy = true;
	if (UknightPartsComponent* LiveParts = GetOwningPlayerPawn() ? GetOwningPlayerPawn()->FindComponentByClass<UknightPartsComponent>() : nullptr)
		LiveParts->UnequipSlot(Target->SlotTag);
	Progression->ClearEquippedSlot(Target->SlotTag);
	bBusy = false;
	PlayMaintenanceSound(ConfirmSound);
	RebuildList();
	const int32 SlotIndex = MainEquipmentSlotTags().IndexOfByKey(Target->SlotTag);
	if (!Progression->GetEquippedPart(Target->SlotTag) && EquipmentSlotButtons.IsValidIndex(SlotIndex))
		UKnightMaintenanceStateExtension::PulseResultFrame(EquipmentSlotButtons[SlotIndex]);
	if (Txt_Status) Txt_Status->SetText(LOCTEXT("Unequipped", "장착을 해제했습니다."));
}

void UKnightMaintenanceWidget::HandleProgressionChanged()
{
	if (!CanUseMaintenance()) { Close(); return; }
	RefreshCurrency();
	if (bBusy) return;
	if (Category == 0) RefreshCraftingAfterTransaction();
	else RebuildList();
}

void UKnightMaintenanceWidget::HandleActiveSlotChanged(const FString& SlotId)
{
	// Selection never rebinds a screen or callbacks belonging to the previous profile.
	Close();
}

void UKnightMaintenanceWidget::HandleSaveFinished(bool bSuccess)
{
	if (!CanUseMaintenance()) return;
	if (bAwaitingSocketSave)
	{
		const UknightSaveSubsystem* const Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
		if (Saves && Saves->GetActiveSlotId() == PendingSocketProfileId)
		{
			if (!bSuccess)
			{
				SocketFeedback = LOCTEXT("SocketSaveFailed", "소켓 변경은 메모리에 반영됐지만 저장에 실패했습니다. 같은 상태의 저장을 재시도해야 합니다.");
				bSocketSaveFailed = true;
			}
			else if (bSocketSaveFailed) SocketFeedback = LOCTEXT("SocketSaveRecovered", "소켓 변경 저장 완료");
		}
		if (bSuccess)
		{
			bAwaitingSocketSave = false;
			bSocketSaveFailed = false;
			PendingSocketProfileId.Reset();
		}
	}
	if (bAwaitingUpgradeSave)
	{
		const UknightSaveSubsystem* const Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
		const bool bSameTargetAndProfile = Saves && Saves->GetActiveSlotId() == PendingUpgradeProfileId
			&& EnhancementTargetId == PendingUpgradeWeaponId;
		if (bSameTargetAndProfile)
		{
			if (bSuccess)
			{
				if (bUpgradeSaveFailed) UpgradeSaveStatusMessage = LOCTEXT("UpgradeSaveRecovered", "강화 결과 저장 완료");
				bUpgradeSaveFailed = false;
			}
			else
			{
				UpgradeSaveStatusMessage = LOCTEXT("UpgradeSaveFailed", "강화 결과가 메모리에 반영됐지만 저장에 실패했습니다. 같은 상태의 저장을 재시도해야 합니다.");
				bUpgradeSaveFailed = true;
			}
		}
		if (bSuccess)
		{
			bAwaitingUpgradeSave = false;
			PendingUpgradeWeaponId = FPrimaryAssetId();
			PendingUpgradeProfileId.Reset();
		}
	}
	if (bAwaitingMaterialSaleSave)
	{
		if (bSuccess)
		{
			if (bMaterialSaleSaveFailureShown) MaterialSaleFeedback = LOCTEXT("MaterialSaleSaveRecovered", "판매 저장 완료");
			bMaterialSaleSaveFailureShown = false;
			bAwaitingMaterialSaleSave = false;
		}
		else
		{
			MaterialSaleFeedback = LOCTEXT("MaterialSaleSaveFailed", "판매가 메모리에 반영됐지만 저장에 실패했습니다. 저장 재시도가 필요합니다.");
			bMaterialSaleSaveFailureShown = true;
		}
	}
	if (bBusy) return;
	if (Category == 3) { RefreshSocketDetails(); return; }
	if (Category == 1) { RefreshEnhancementDetails(); return; }
	if (Category == 4) { RefreshMaterialDetails(); return; }
	if (Category == 2)
	{
		RefreshEquipmentDetails();
		if (bEquipmentPickerOpen) RefreshEquipmentPickerPreview();
	}
}

#undef LOCTEXT_NAMESPACE
