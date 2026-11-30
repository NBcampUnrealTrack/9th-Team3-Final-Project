#include "HUD/knightHUDRepairKit.h"

#include "AbilitySystem/Abilities/knightGameplayAbility_WeaponSkill.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "CommonTextBlock.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/ProgressBar.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/World.h"
#include "Engine/Texture2D.h"
#include "TimerManager.h"
#include "Engine/Font.h"
#include "Engine/LocalPlayer.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Settings/knightSettingsSubsystem.h"
#include "Foundation/knightUISubsystem.h"
#include "GameFramework/Pawn.h"
#include "HUD/knightHUDScreenDraw.h"
#include "Input/knightInputConfig.h"
#include "Input/knightInputGlyph.h"
#include "Item/knightItemDefinitions.h"
#include "Item/knightPartsComponent.h"
#include "System/knightGameplayTags.h"
#include "Styling/CoreStyle.h"
#include "UObject/ConstructorHelpers.h"
#include "ViewModels/knightVM_PlayerStatus.h"
#include "Widgets/SWidget.h"
#include "knightCharacter.h"

namespace
{
	constexpr float PerfectGuardFlashDuration = .52f;
	constexpr float PerfectGuardFadeDuration = .36f;
	constexpr float GuardFlashDuration = .26f;
	constexpr float RepairChargeInterpSpeed = 16.f;

	void SetSlotAvailable(UImage* Frame, UImage* Icon, bool bAvailable, float InactiveOpacity)
	{
		// Tint the frame without reducing its backing opacity against a bright arena.
		const float Brightness = bAvailable ? 1.f : .42f;
		if (Frame) Frame->SetColorAndOpacity(FLinearColor(Brightness, Brightness, Brightness, 1.f));
		if (Icon) Icon->SetRenderOpacity(bAvailable ? 1.f : InactiveOpacity);
	}
}

UknightHUDRepairKit::UknightHUDRepairKit(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	static ConstructorHelpers::FObjectFinder<UFont> Font(TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR"));
	PerfectGuardFont = Font.Succeeded() ? FSlateFontInfo(Font.Object, 16, TEXT("SemiBold"))
		: FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 16);
}

void UknightHUDRepairKit::NativeConstruct()
{
	Super::NativeConstruct();

	if (!DefaultSkillIcon && Img_SkillBlade)
		DefaultSkillIcon = Cast<UTexture2D>(Img_SkillBlade->GetBrush().GetResourceObject());
	RefreshSkill();
	GetWorld()->GetTimerManager().SetTimer(SkillTimer, this, &ThisClass::RefreshSkill, .08f, true);
	const ULocalPlayer* const LocalPlayer = GetOwningLocalPlayer();
	if (auto* Input = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr)
		Input->ControlMappingsRebuiltDelegate.AddUniqueDynamic(this, &ThisClass::RefreshInputPrompts);
	RefreshInputPrompts();

	const UknightUISubsystem* const UI = LocalPlayer ? LocalPlayer->GetSubsystem<UknightUISubsystem>() : nullptr;
	UknightVM_PlayerStatus* const VM = UI ? UI->GetPlayerStatusViewModel() : nullptr;
	if (!VM)
	{
		return;
	}
	ViewModel = VM;
	if (Bar_RepairGauge)
		Bar_RepairGauge->SetPercent(VM->GetRepairKitGaugePercent());
	GuardFeedbackHandle = VM->OnGuardFeedback.AddUObject(this, &ThisClass::StartGuardFlash);

	using FFields = UknightVM_PlayerStatus::FFieldNotificationClassDescriptor;
	const UE::FieldNotification::FFieldId Fields[] = { FFields::RepairKitCount };
	for (const UE::FieldNotification::FFieldId& Field : Fields)
	{
		VM->AddFieldValueChangedDelegate(Field, INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateUObject(this, &ThisClass::HandleViewModelChanged));
	}
	Refresh();
}

void UknightHUDRepairKit::NativeDestruct()
{
	const ULocalPlayer* const LocalPlayer = GetOwningLocalPlayer();
	if (auto* Input = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr)
		Input->ControlMappingsRebuiltDelegate.RemoveDynamic(this, &ThisClass::RefreshInputPrompts);

	if (UknightVM_PlayerStatus* const VM = ViewModel.Get())
	{
		VM->RemoveAllFieldValueChangedDelegates(this);
		VM->OnGuardFeedback.Remove(GuardFeedbackHandle);
	}
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(SkillTimer);
	DisplayedSkill.Reset();
	ViewModel.Reset();
	GuardFeedbackHandle.Reset();
	FTSTicker::RemoveTicker(FlashTicker);
	FlashTicker.Reset();
	FlashTimeLeft = 0.f;
	bPerfectFlash = false;
	FlashPawn.Reset();
	Super::NativeDestruct();
}

void UknightHUDRepairKit::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (const UknightVM_PlayerStatus* VM = ViewModel.Get(); VM && Bar_RepairGauge)
	{
		const float Target = VM->GetRepairKitGaugePercent();
		const float Current = Bar_RepairGauge->GetPercent();
		Bar_RepairGauge->SetPercent(FMath::IsNearlyEqual(Current, Target, .001f) ? Target
			: FMath::FInterpTo(Current, Target, InDeltaTime, RepairChargeInterpSpeed));
	}

	if (Bar_SkillCooldown)
	{
		const bool bWasCoolingDown = Bar_SkillCooldown->IsVisible();
		const bool bCoolingDown = UpdateSkillFill() > 0.f;
		if (bCoolingDown != bWasCoolingDown) RefreshSkill();
	}
}

void UknightHUDRepairKit::HandleViewModelChanged(UObject* InViewModel, UE::FieldNotification::FFieldId FieldId)
{
	Refresh();
}

void UknightHUDRepairKit::RefreshInputPrompts()
{
	const ULocalPlayer* const Player = GetOwningLocalPlayer();
	const auto* Input = Player ? Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	const auto* Character = Cast<AknightCharacter>(GetOwningPlayerPawn());
	const auto* Config = Character ? Character->GetKnightInputConfig() : nullptr;
	const auto Update = [Input, Config](UknightInputGlyph* Glyph, FGameplayTag Tag)
	{
		if (!Glyph) return;

		FKey KeyboardKey;
		FKey Alternate;
		FKey GamepadKey;
		if (Input && Config)
		{
			const auto* Action = Config->FindAbilityInputActionForTag(Tag, false);
			for (const FKey& Key : Input->QueryKeysMappedToAction(Action))
			{
				if (Key.IsGamepadKey()) { if (!GamepadKey.IsValid()) GamepadKey = Key; }
				else if (!KeyboardKey.IsValid()) KeyboardKey = Key;
				else if (Key.IsValid() && Key != KeyboardKey) Alternate = Key;
			}
		}
		Glyph->SetShortcut(KeyboardKey, GamepadKey, true, Alternate);
	};
	Update(Glyph_RepairKit, knightGameplayTags::InputTag_Item_Use);
	Update(Glyph_WeaponSkill, knightWeaponSkill::InputTag_Skill);
}

void UknightHUDRepairKit::Refresh()
{
	const UknightVM_PlayerStatus* const VM = ViewModel.Get();
	if (!VM)
	{
		return;
	}
	const int32 Count = VM->GetRepairKitCount();
	if (Txt_RepairKitCount)
	{
		Txt_RepairKitCount->SetText(FText::AsNumber(Count));
	}
	SetSlotAvailable(Img_RepairFrame, Img_RepairCase, Count > 0, EmptyOpacity);
}

void UknightHUDRepairKit::RefreshSkill()
{
	if (!Img_SkillBlade) return;
	APawn* const Pawn = GetOwningPlayerPawn();
	const auto* Parts = Pawn ? Pawn->FindComponentByClass<UknightPartsComponent>() : nullptr;
	const auto* Weapon = Parts ? Parts->GetEquippedPart(knightGameplayTags::Equipment_Slot_Weapon) : nullptr;
	UTexture2D* Icon = Weapon ? WeaponSkillIcons.FindRef(Weapon->GetPrimaryAssetId()).Get() : nullptr;
	if (!Icon) Icon = DefaultSkillIcon;
	if (Img_SkillBlade->GetBrush().GetResourceObject() != Icon)
		Img_SkillBlade->SetBrushFromTexture(Icon, false);

	UAbilitySystemComponent* const ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Pawn);
	UknightGameplayAbility_WeaponSkill* const Skill = UknightGameplayAbility_WeaponSkill::GetCurrentSkill(ASC);
	DisplayedSkill = Skill;
	const FGameplayAbilityActorInfo* const Info = ASC ? ASC->AbilityActorInfo.Get() : nullptr;
	const bool bCoolingDown = UpdateSkillFill() > 0.f;
	const bool bReady = Skill && Info && !bCoolingDown && !Skill->IsActive()
		&& Skill->CanActivateAbility(Skill->GetCurrentAbilitySpecHandle(), Info);
	SetSlotAvailable(Img_SkillFrame, Img_SkillBlade, bReady, bCoolingDown ? 1.f : EmptyOpacity);
}

float UknightHUDRepairKit::UpdateSkillFill()
{
	float Remaining = 0.f;
	float Duration = 0.f;
	if (const UknightGameplayAbility_WeaponSkill* Skill = DisplayedSkill.Get())
	{
		Skill->GetCooldownTimeRemainingAndDuration(Skill->GetCurrentAbilitySpecHandle(), Skill->GetCurrentActorInfo(), Remaining, Duration);
	}
	if (Bar_SkillCooldown)
	{
		const bool bCoolingDown = Remaining > 0.f && Duration > 0.f;
		Bar_SkillCooldown->SetPercent(bCoolingDown ? FMath::Clamp(1.f - Remaining / Duration, 0.f, 1.f) : 0.f);
		Bar_SkillCooldown->SetVisibility(bCoolingDown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	return Remaining;
}

void UknightHUDRepairKit::StartGuardFlash(bool bPerfect)
{
	// Guard chips during the success pulse should not replace stronger feedback.
	if (!bPerfect && bPerfectFlash && FlashTimeLeft > 0.f && FlashPawn.Get() == GetOwningPlayerPawn()) return;
	FlashPawn = GetOwningPlayerPawn();
	if (!FlashPawn.IsValid()) return;
	bPerfectFlash = bPerfect;
	FlashTimeLeft = bPerfect ? PerfectGuardFlashDuration : GuardFlashDuration;
	if (const TSharedPtr<SWidget> Widget = GetCachedWidget()) Widget->Invalidate(EInvalidateWidgetReason::Paint);
	if (!FlashTicker.IsValid())
		FlashTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::TickGuardFlash));
}

bool UknightHUDRepairKit::TickGuardFlash(float DeltaTime)
{
	// Keep the flash visible on the first rendered frames even after a long render hitch.
	FlashTimeLeft = FlashPawn.IsValid() && FlashPawn.Get() == GetOwningPlayerPawn()
		? FMath::Max(0.f, FlashTimeLeft - FMath::Min(DeltaTime, .05f)) : 0.f;
	if (const TSharedPtr<SWidget> Widget = GetCachedWidget()) Widget->Invalidate(EInvalidateWidgetReason::Paint);
	if (FlashTimeLeft > 0.f) return true;
	bPerfectFlash = false;
	FlashPawn.Reset();
	FlashTicker.Reset();
	return false;
}

int32 UknightHUDRepairKit::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
	LayerId = Super::NativePaint(Args, Geometry, CullingRect, Out, LayerId, Style, bParentEnabled);
	if (FlashTimeLeft <= 0.f || !FlashPawn.IsValid() || FlashPawn.Get() != GetOwningPlayerPawn()) return LayerId;

	const float Opacity = FMath::Min(1.f, FlashTimeLeft / (bPerfectFlash ? PerfectGuardFadeDuration : GuardFlashDuration))
		* Style.GetColorAndOpacityTint().A;
	const FLinearColor Accent = bPerfectFlash ? FLinearColor(.49f, .91f, 1.f, Opacity) : FLinearColor(.42f, .67f, .9f, Opacity * .65f);
	const FVector2f Size = Img_RepairCase && Img_RepairCase->GetParent()
		? Img_RepairCase->GetParent()->GetCachedGeometry().GetLocalSize() : Geometry.GetLocalSize();
	const float Right = Size.X - 1.f;
	const float Bottom = Size.Y - 1.f;
	knightHUDDraw::Lines(Out, LayerId + 1, Geometry, {{1.f, 1.f}, {Right, 1.f}, {Right, Bottom},
		{1.f, Bottom}, {1.f, 1.f}}, Accent, bPerfectFlash ? 1.8f : 1.f);
	if (!bPerfectFlash) return LayerId + 1;
	FSlateFontInfo Font = PerfectGuardFont;
	Font.Size = FMath::RoundToInt(Font.Size * UknightSettingsSubsystem::GetCombatGuideScale(GetOwningLocalPlayer()));
	const FText Text = NSLOCTEXT("knightHUD", "PerfectGuard", "퍼펙트 가드");
	const FVector2D TextSize = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font);
	const FVector2D Label(-14.f - TextSize.X, (Size.Y - TextSize.Y) * .5);
	knightHUDDraw::Box(Out, LayerId + 1, Geometry, Label - FVector2D(6.f, 2.f), TextSize + FVector2D(12.f, 4.f),
		FLinearColor(.012f, .035f, .046f, .84f * Opacity));
	knightHUDDraw::Text(Out, LayerId + 2, Geometry, Label, Text, Font, Accent);
	return LayerId + 2;
}
