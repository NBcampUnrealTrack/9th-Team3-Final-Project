#include "HUD/knightHUDPlayerStatus.h"

#include "CommonTextBlock.h"
#include "Components/ProgressBar.h"
#include "Engine/LocalPlayer.h"
#include "Foundation/knightUISubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "HUD/knightHUDScreenDraw.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "ViewModels/knightVM_PlayerStatus.h"
#include "Widgets/SWidget.h"

namespace
{
	constexpr float DamageDuration = .20f;
	constexpr float RecoveryDuration = .56f;
}

UknightHUDPlayerStatus::UknightHUDPlayerStatus(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 가불 경고음 기본값(짧은 거절음). 위젯 블루프린트에서 바꿀 수 있다.
	StaminaDebtSound = FSoftObjectPath(TEXT("/Game/Knight/UI/Sounds/S_UI_Error.S_UI_Error"));
}

void UknightHUDPlayerStatus::NativeConstruct()
{
	Super::NativeConstruct();

	if (Txt_Overheat)
	{
		Txt_Overheat->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (Txt_Boost && !bBoostTextColorSaved)
	{
		BoostTextColor = Txt_Boost->GetColorAndOpacity();
		bBoostTextColorSaved = true;
	}

	const ULocalPlayer* const LocalPlayer = GetOwningLocalPlayer();
	const UknightUISubsystem* const UI = LocalPlayer ? LocalPlayer->GetSubsystem<UknightUISubsystem>() : nullptr;
	UknightVM_PlayerStatus* const VM = UI ? UI->GetPlayerStatusViewModel() : nullptr;
	if (!VM)
	{
		return;
	}
	ViewModel = VM;

	using FFields = UknightVM_PlayerStatus::FFieldNotificationClassDescriptor;
	const UE::FieldNotification::FFieldId Fields[] = { FFields::Health, FFields::MaxHealth, FFields::HealthPercent, FFields::BoostPercent, FFields::BoostDebtPercent, FFields::bOverheated };
	for (const UE::FieldNotification::FFieldId& Field : Fields)
	{
		VM->AddFieldValueChangedDelegate(Field, INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateUObject(this, &ThisClass::HandleViewModelChanged));
	}
	Refresh(true);
}

void UknightHUDPlayerStatus::NativeDestruct()
{
	if (UknightVM_PlayerStatus* const VM = ViewModel.Get())
	{
		VM->RemoveAllFieldValueChangedDelegates(this);
	}
	ViewModel.Reset();
	HealthPawn.Reset();
	if (AnimTicker.IsValid())
	{
		FTSTicker::RemoveTicker(AnimTicker);
		AnimTicker.Reset();
	}
	Super::NativeDestruct();
}

void UknightHUDPlayerStatus::HandleViewModelChanged(UObject* InViewModel, UE::FieldNotification::FFieldId FieldId)
{
	Refresh(false);
}

void UknightHUDPlayerStatus::Refresh(bool bSnapHealth)
{
	const UknightVM_PlayerStatus* const VM = ViewModel.Get();
	if (!VM)
	{
		return;
	}

	APawn* Pawn = GetOwningPlayerPawn();
	const float NewMax = VM->GetMaxHealth();
	// Health and MaxHealth notify before HealthPercent is recomputed. Read the actual pair in either callback.
	const float NewHealth = NewMax > 0.f ? FMath::Clamp(VM->GetHealth() / NewMax, 0.f, 1.f) : 0.f;
	if (bSnapHealth || HealthPawn.Get() != Pawn || NewMax != MaxHealth || NewHealth <= 0.f)
	{
		DisplayedHealth = GhostPercent = NewHealth;
		GhostHoldLeft = RecoveryTimeLeft = 0.f;
		PulseTime = 0.f;
	}
	else if (NewHealth > HealthPercent)
	{
		RecoveryStartHealth = HealthPercent;
		RecoveryTimeLeft = RecoveryDuration;
		// Clear both pending damage layers even when the heal ends below the old damage trail.
		DisplayedHealth = GhostPercent = NewHealth;
		GhostHoldLeft = 0.f;
	}
	else if (NewHealth < HealthPercent)
	{
		if (DisplayedHealth <= HealthPercent && GhostPercent <= HealthPercent)
			GhostHoldLeft = GhostHoldTime;
		GhostPercent = FMath::Max(GhostPercent, DisplayedHealth);
		DamageStartHealth = DisplayedHealth;
		DamageElapsed = 0.f;
		RecoveryTimeLeft = 0.f;
	}
	HealthPawn = Pawn;
	MaxHealth = NewMax;
	HealthPercent = NewHealth;
	bLowHealth = NewMax > 0.f && HealthPercent > 0.f && HealthPercent <= LowHealthThreshold;
	bOverheated = VM->IsOverheated();
	bLowBoost = VM->GetMaxBoostGauge() > 0.f && VM->GetBoostPercent() <= LowBoostThreshold;

	// 가불: 0 이하면 행동을 못 쓴다. 빚 비율은 최대치 대비(바 길이에 그대로 그린다).
	const bool bWasDebt = bStaminaDebt && DebtPawn.Get() == Pawn;
	bStaminaDebt = VM->GetMaxBoostGauge() > 0.f && VM->GetBoostPercent() <= 0.f;
	StaminaDebtFraction = bStaminaDebt ? FMath::Clamp(VM->GetBoostDebtPercent(), 0.f, 1.f) : 0.f;
	if (bStaminaDebt && !bWasDebt)
	{
		// 같은 기체가 가불에 새로 들어설 때만 울린다(기체가 바뀐 직후 값이 들어오는 경우는 빼고).
		DebtPulseTime = 0.f;
		const UWorld* const World = GetWorld();
		const double Now = World ? World->GetRealTimeSeconds() : 0.0;
		if (DebtPawn.Get() == Pawn && Now - LastDebtSoundTime >= StaminaDebtSoundCooldown)
		{
			if (USoundBase* const Sound = StaminaDebtSound.LoadSynchronous())
			{
				UGameplayStatics::PlaySound2D(this, Sound, StaminaDebtVolume);
			}
			LastDebtSoundTime = Now;
		}
	}
	DebtPawn = Pawn;

	if (Bar_Health)
	{
		Bar_Health->SetPercent(DisplayedHealth);
		Bar_Health->SetFillColorAndOpacity(bLowHealth ? LowHealthColor : HealthColor);
	}
	if (Bar_HealthGhost)
	{
		Bar_HealthGhost->SetPercent(GhostPercent);
		Bar_HealthGhost->SetFillColorAndOpacity(knightHUDDraw::WithOpacity(GhostColor, .55f));
	}
	if (Txt_Health)
	{
		// Rounded up so a sliver of health never reads as 0.
		Txt_Health->SetText(FText::AsNumber(FMath::CeilToInt(VM->GetHealth())));
		Txt_Health->SetColorAndOpacity(bLowHealth ? LowHealthColor : HealthColor);
	}
	if (Txt_HealthMax)
	{
		Txt_HealthMax->SetText(FText::Format(NSLOCTEXT("knightHUD", "HealthMaxReadout", "/{0}"), FText::AsNumber(FMath::RoundToInt(VM->GetMaxHealth()))));
	}
	if (Img_BoostAlert)
	{
		Img_BoostAlert->SetVisibility(bLowBoost ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}
	if (Bar_Boost)
	{
		Bar_Boost->SetPercent(FMath::Clamp(VM->GetBoostPercent(), 0.f, 1.f));
		Bar_Boost->SetFillColorAndOpacity(bOverheated ? OverheatColor : BoostColor);
	}
	if (Txt_Boost)
	{
		// 가불이면 음수 그대로(-12%) 붉게. 0%는 "-0%"가 되지 않게 0으로 보인다.
		Txt_Boost->SetText(FText::AsPercent(StaminaDebtFraction > 0.f ? -StaminaDebtFraction : FMath::Clamp(VM->GetBoostPercent(), 0.f, 1.f)));
		if (bBoostTextColorSaved)
		{
			Txt_Boost->SetColorAndOpacity(bStaminaDebt ? FSlateColor(StaminaDebtColor) : BoostTextColor);
		}
	}
	if (Txt_Overheat)
	{
		Txt_Overheat->SetVisibility(bOverheated || bStaminaDebt ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (const TSharedPtr<SWidget> Widget = GetCachedWidget()) Widget->Invalidate(EInvalidateWidgetReason::Paint);

	if (NeedsTick())
	{
		UpdateTicker();
	}
	else
	{
		// Nothing left to animate: stop ticking and restore full opacity.
		if (AnimTicker.IsValid())
		{
			FTSTicker::RemoveTicker(AnimTicker);
			AnimTicker.Reset();
		}
		PulseTime = 0.f;
		ApplyAnimation(0.f);
	}
}

bool UknightHUDPlayerStatus::NeedsTick() const
{
	return DisplayedHealth > HealthPercent || GhostPercent > HealthPercent || RecoveryTimeLeft > 0.f
		|| bLowHealth || bOverheated || bLowBoost || bStaminaDebt;
}

void UknightHUDPlayerStatus::UpdateTicker()
{
	if (!AnimTicker.IsValid() && !IsDesignTime())
	{
		AnimTicker = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateWeakLambda(this, [this](float DeltaTime) { return TickAnimation(DeltaTime); }));
	}
}

bool UknightHUDPlayerStatus::TickAnimation(float DeltaTime)
{
	if (!HealthPawn.IsValid() || HealthPawn.Get() != GetOwningPlayerPawn())
	{
		// The view model will supply the new pawn's values. Do not animate stale values onto it.
		AnimTicker.Reset();
		return false;
	}
	ApplyAnimation(FMath::Min(DeltaTime, 0.05f));
	if (!NeedsTick())
	{
		AnimTicker.Reset();
		return false;
	}
	return true;
}

void UknightHUDPlayerStatus::ApplyAnimation(float DeltaTime)
{
	if (DisplayedHealth > HealthPercent)
	{
		DamageElapsed += DeltaTime;
		DisplayedHealth = DamageElapsed >= DamageDuration ? HealthPercent :
			FMath::Lerp(DamageStartHealth, HealthPercent, knightHUDDraw::EaseOut(DamageElapsed / DamageDuration));
		if (Bar_Health) Bar_Health->SetPercent(DisplayedHealth);
	}
	if (GhostPercent > HealthPercent)
	{
		const float DrainTime = FMath::Max(0.f, DeltaTime - GhostHoldLeft);
		GhostHoldLeft = FMath::Max(0.f, GhostHoldLeft - DeltaTime);
		GhostPercent = FMath::Max(DisplayedHealth, GhostPercent - DrainTime / FMath::Max(.01f, GhostDrainTime));
		if (Bar_HealthGhost) Bar_HealthGhost->SetPercent(GhostPercent);
	}

	PulseTime = (bLowHealth || bOverheated || bLowBoost) ? FMath::Fmod(PulseTime + DeltaTime, PulsePeriod) : 0.f;
	// Cosine starts at full opacity so a pulse never begins with a sudden dip.
	const float Pulse = FMath::Lerp(PulseMinOpacity, 1.f, 0.5f + 0.5f * FMath::Cos(PulseTime / PulsePeriod * UE_TWO_PI));
	if (bLowHealth || RecoveryTimeLeft > 0.f)
	{
		RecoveryTimeLeft = FMath::Max(0.f, RecoveryTimeLeft - DeltaTime);
		if (const TSharedPtr<SWidget> Widget = GetCachedWidget()) Widget->Invalidate(EInvalidateWidgetReason::Paint);
	}
	if (Bar_Boost)
	{
		Bar_Boost->SetRenderOpacity(bOverheated ? Pulse : 1.f);
	}
	// 가불은 평소 깜박임보다 빠르게(StaminaDebtPulsePeriod).
	DebtPulseTime = bStaminaDebt ? FMath::Fmod(DebtPulseTime + DeltaTime, FMath::Max(.1f, StaminaDebtPulsePeriod)) : 0.f;
	const float DebtPulse = FMath::Lerp(PulseMinOpacity, 1.f, 0.5f + 0.5f * FMath::Cos(DebtPulseTime / FMath::Max(.1f, StaminaDebtPulsePeriod) * UE_TWO_PI));
	const float AlertPulse = bStaminaDebt ? DebtPulse : Pulse;
	if (Txt_Overheat)
	{
		Txt_Overheat->SetRenderOpacity(bStaminaDebt ? DebtPulse : (bOverheated ? Pulse : 1.f));
	}
	if (Img_BoostAlert)
	{
		// Blinks fully out rather than dimming, so the warning reads even in the corner of the eye.
		Img_BoostAlert->SetRenderOpacity(bLowBoost ? (AlertPulse - PulseMinOpacity) / FMath::Max(1.f - PulseMinOpacity, KINDA_SMALL_NUMBER) : 1.f);
	}
	if (bStaminaDebt)
	{
		// 빚 막대가 깜박임에 맞춰 다시 그려지게.
		if (const TSharedPtr<SWidget> Widget = GetCachedWidget()) Widget->Invalidate(EInvalidateWidgetReason::Paint);
	}
}

int32 UknightHUDPlayerStatus::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
	LayerId = Super::NativePaint(Args, Geometry, CullingRect, Out, LayerId, Style, bParentEnabled);
	// 가불: 부스트 바 채움 영역 왼쪽부터 빚진 만큼 붉은 막대(깜박임에 맞춰 밝기가 바뀐다).
	if (bStaminaDebt && StaminaDebtFraction > 0.f && Bar_Boost && DebtPawn.IsValid() && DebtPawn.Get() == GetOwningPlayerPawn())
	{
		const FGeometry& BoostMeter = Bar_Boost->GetPaintSpaceGeometry();
		const FVector2D Insets = Bar_Boost->GetBorderPadding();
		const FVector2D FillOrigin = Geometry.AbsoluteToLocal(BoostMeter.LocalToAbsolute(Insets));
		const FVector2D FillSize = Geometry.AbsoluteToLocal(BoostMeter.LocalToAbsolute(FVector2D(BoostMeter.GetLocalSize()) - Insets)) - FillOrigin;
		if (FillSize.X > 0.f && FillSize.Y > 0.f)
		{
			const float Period = FMath::Max(.1f, StaminaDebtPulsePeriod);
			const float Pulse = .65f + .35f * FMath::Cos(DebtPulseTime / Period * UE_TWO_PI);
			knightHUDDraw::Box(Out, LayerId + 1, Geometry, FillOrigin, FVector2D(FillSize.X * StaminaDebtFraction, FillSize.Y),
				knightHUDDraw::WithOpacity(StaminaDebtColor, Pulse * Style.GetColorAndOpacityTint().A));
			LayerId += 1;
		}
	}
	if ((!bLowHealth && RecoveryTimeLeft <= 0.f) || !Bar_Health
		|| !HealthPawn.IsValid() || HealthPawn.Get() != GetOwningPlayerPawn()) return LayerId;
	const FGeometry& Meter = Bar_Health->GetPaintSpaceGeometry();
	const FVector2D Origin = Geometry.AbsoluteToLocal(Meter.LocalToAbsolute(FVector2D::ZeroVector));
	const FVector2D Size = Geometry.AbsoluteToLocal(Meter.LocalToAbsolute(FVector2D(Meter.GetLocalSize()))) - Origin;
	if (Size.X <= 0.f || Size.Y <= 0.f) return LayerId;

	const float Opacity = Style.GetColorAndOpacityTint().A;
	if (bLowHealth)
	{
		const float Pulse = .70f + .30f * FMath::Cos(PulseTime / FMath::Max(.1f, PulsePeriod) * UE_TWO_PI);
		const FVector2f TL(Origin - FVector2D(3.f));
		const FVector2f BR(Origin + Size + FVector2D(3.f));
		knightHUDDraw::Lines(Out, LayerId + 1, Geometry, {TL, {BR.X, TL.Y}, BR, {TL.X, BR.Y}, TL},
			knightHUDDraw::WithOpacity(LowHealthColor, Pulse * Opacity), 1.5f);
	}
	if (RecoveryTimeLeft > 0.f)
	{
		const float Strength = FMath::Min(1.f, RecoveryTimeLeft / .4f);
		const FVector2D MeterInsets = Bar_Health->GetBorderPadding();
		const FVector2D FillOrigin = Geometry.AbsoluteToLocal(Meter.LocalToAbsolute(MeterInsets));
		const FVector2D FillSize = Geometry.AbsoluteToLocal(Meter.LocalToAbsolute(FVector2D(Meter.GetLocalSize()) - MeterInsets)) - FillOrigin;
		if (FillSize.X > 0.f && FillSize.Y > 0.f)
			knightHUDDraw::Box(Out, LayerId + 1, Geometry, FillOrigin + FVector2D(FillSize.X * RecoveryStartHealth, 0.f),
				FVector2D(FillSize.X * (DisplayedHealth - RecoveryStartHealth), FillSize.Y),
				FLinearColor(.22f, .91f, .57f, .92f * Strength * Opacity));
	}
	return LayerId + 1;
}
