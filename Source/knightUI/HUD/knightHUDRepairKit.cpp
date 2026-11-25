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
	GuardFeedbackHandle = VM->OnGuardFeedback.AddUObject(this, &ThisClass::StartGuardFlash);

	using FFields = UknightVM_PlayerStatus::FFieldNotificationClassDescriptor;
	const UE::FieldNotification::FFieldId Fields[] = { FFields::RepairKitCount, FFields::MaxRepairKitCount, FFields::RepairKitGaugePercent };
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
	DisplayedSeconds = INDEX_NONE;
	ViewModel.Reset();
	GuardFeedbackHandle.Reset();
	FTSTicker::RemoveTicker(FlashTicker);
	FlashTicker.Reset();
	FlashTimeLeft = 0.f;
	bPerfectFlash = false;
	FlashPawn.Reset();
	Super::NativeDestruct();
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
		FKey GamepadKey;
		if (Input && Config)
		{
			const auto* Action = Config->FindAbilityInputActionForTag(Tag, false);
			for (const FKey& Key : Input->QueryKeysMappedToAction(Action))
			{
				FKey& DeviceKey = Key.IsGamepadKey() ? GamepadKey : KeyboardKey;
				if (!DeviceKey.IsValid()) DeviceKey = Key;
			}
		}
		Glyph->SetShortcut(KeyboardKey, GamepadKey, true);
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
	if (Bar_RepairGauge)
	{
		// 키트 개수와 상관없이 늘 수리 키트 게이지(0~100)만큼 찬다. 다 차면 키트 +1과 함께 게이지가 0으로 돌아간다.
		// 전에는 키트가 하나라도 있으면 꽉 찬 채로 그려서 게이지가 차는 게 키트 0개일 때만 보였다.
		Bar_RepairGauge->SetPercent(VM->GetRepairKitGaugePercent());
		Bar_RepairGauge->SetFillColorAndOpacity(GaugeColor);
	}
	if (Txt_RepairKitCount)
	{
		Txt_RepairKitCount->SetText(FText::AsNumber(Count));
	}
	SetSlotAvailable(Img_RepairFrame, Img_RepairCase, Count > 0, EmptyOpacity);
}

void UknightHUDRepairKit::RefreshSkill()
{
	if (!Img_SkillBlade || !Txt_SkillCooldown) return;
	APawn* const Pawn = GetOwningPlayerPawn();
	const auto* Parts = Pawn ? Pawn->FindComponentByClass<UknightPartsComponent>() : nullptr;
	const auto* Weapon = Parts ? Parts->GetEquippedPart(knightGameplayTags::Equipment_Slot_Weapon) : nullptr;
	UTexture2D* Icon = Weapon ? WeaponSkillIcons.FindRef(Weapon->GetPrimaryAssetId()).Get() : nullptr;
	if (!Icon) Icon = DefaultSkillIcon;
	if (Img_SkillBlade->GetBrush().GetResourceObject() != Icon)
		Img_SkillBlade->SetBrushFromTexture(Icon, false);

	UAbilitySystemComponent* const ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Pawn);
	UknightGameplayAbility_WeaponSkill* const Skill = UknightGameplayAbility_WeaponSkill::GetCurrentSkill(ASC);
	const FGameplayAbilityActorInfo* const Info = ASC ? ASC->AbilityActorInfo.Get() : nullptr;
	const int32 Seconds = Skill ? FMath::CeilToInt(Skill->GetCooldownRemainingSeconds()) : 0;
	const bool bReady = Skill && Info && Seconds == 0 && !Skill->IsActive()
		&& Skill->CanActivateAbility(Skill->GetCurrentAbilitySpecHandle(), Info);
	SetSlotAvailable(Img_SkillFrame, Img_SkillBlade, bReady, EmptyOpacity);
	if (Seconds != DisplayedSeconds)
	{
		DisplayedSeconds = Seconds;
		Txt_SkillCooldown->SetVisibility(Seconds > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (Seconds > 0)
			Txt_SkillCooldown->SetText(FText::Format(NSLOCTEXT("knightHUD", "SkillCooldownSeconds", "{0}초"), FText::AsNumber(Seconds)));
	}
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
	const FVector2D Label(-120.f, Size.Y * .5f - 11.f);
	knightHUDDraw::Box(Out, LayerId + 1, Geometry, Label - FVector2D(6.f, 2.f), FVector2D(112.f, 25.f),
		FLinearColor(.012f, .035f, .046f, .84f * Opacity));
	knightHUDDraw::Text(Out, LayerId + 2, Geometry, Label, NSLOCTEXT("knightHUD", "PerfectGuard", "퍼펙트 가드"),
		PerfectGuardFont, Accent);
	return LayerId + 2;
}
