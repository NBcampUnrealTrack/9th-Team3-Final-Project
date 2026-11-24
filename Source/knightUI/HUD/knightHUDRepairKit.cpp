#include "HUD/knightHUDRepairKit.h"

#include "CommonTextBlock.h"
#include "Components/ProgressBar.h"
#include "Engine/Font.h"
#include "Engine/LocalPlayer.h"
#include "Foundation/knightUISubsystem.h"
#include "GameFramework/Pawn.h"
#include "HUD/knightHUDScreenDraw.h"
#include "Styling/CoreStyle.h"
#include "UObject/ConstructorHelpers.h"
#include "ViewModels/knightVM_PlayerStatus.h"
#include "Widgets/SWidget.h"

namespace
{
	constexpr float PerfectGuardFlashDuration = .52f;
	constexpr float PerfectGuardFadeDuration = .36f;
	constexpr float GuardFlashDuration = .26f;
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

	const ULocalPlayer* const LocalPlayer = GetOwningLocalPlayer();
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
	if (UknightVM_PlayerStatus* const VM = ViewModel.Get())
	{
		VM->RemoveAllFieldValueChangedDelegates(this);
		VM->OnGuardFeedback.Remove(GuardFeedbackHandle);
	}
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
	// Dim the kit art at zero stock. The perfect guard flash still reads at full strength.
	if (UWidget* Kit = GetRootWidget()) Kit->SetRenderOpacity(Count > 0 ? 1.f : EmptyOpacity);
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
	const FVector2f Size = Geometry.GetLocalSize();
	const float Right = Size.X - 1.f;
	const float Bottom = Size.Y - 1.f;
	knightHUDDraw::Lines(Out, LayerId + 1, Geometry, {{1.f, 1.f}, {Right, 1.f}, {Right, Bottom},
		{1.f, Bottom}, {1.f, 1.f}}, Accent, bPerfectFlash ? 1.8f : 1.f);
	if (!bPerfectFlash) return LayerId + 1;
	const FVector2D Label(Right + 12.f, Size.Y * .5f - 11.f);
	knightHUDDraw::Box(Out, LayerId + 1, Geometry, Label - FVector2D(6.f, 2.f), FVector2D(112.f, 25.f),
		FLinearColor(.012f, .035f, .046f, .84f * Opacity));
	knightHUDDraw::Text(Out, LayerId + 2, Geometry, Label, NSLOCTEXT("knightHUD", "PerfectGuard", "퍼펙트 가드"),
		PerfectGuardFont, Accent);
	return LayerId + 2;
}
