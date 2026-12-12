#include "HUD/knightHUDLowHealth.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Components/AudioComponent.h"
#include "Components/Image.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/LocalPlayer.h"
#include "Foundation/knightUISettings.h"
#include "Foundation/knightUISubsystem.h"
#include "System/knightGameplayTags.h"
#include "ViewModels/knightVM_PlayerStatus.h"

void UknightHUDLowHealth::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::Collapsed);
	if (Img_Vignette)
	{
		VignetteTint = Img_Vignette->GetBrush().TintColor.GetSpecifiedColor();
	}
	bVignetteHealTint = false;
	FlashPawn.Reset();
	FlashPeak = 0.f;

	const ULocalPlayer* const LocalPlayer = GetOwningLocalPlayer();
	const UknightUISubsystem* const UI = LocalPlayer ? LocalPlayer->GetSubsystem<UknightUISubsystem>() : nullptr;
	UknightVM_PlayerStatus* const VM = UI ? UI->GetPlayerStatusViewModel() : nullptr;
	if (!VM)
	{
		return;
	}
	ViewModel = VM;
	const auto Delegate = INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateUObject(this, &ThisClass::HandleViewModelChanged);
	VM->AddFieldValueChangedDelegate(UknightVM_PlayerStatus::FFieldNotificationClassDescriptor::HealthPercent, Delegate);
	VM->AddFieldValueChangedDelegate(UknightVM_PlayerStatus::FFieldNotificationClassDescriptor::MaxHealth, Delegate);
	Refresh();
}

void UknightHUDLowHealth::NativeDestruct()
{
	if (UknightVM_PlayerStatus* const VM = ViewModel.Get())
	{
		VM->RemoveAllFieldValueChangedDelegates(this);
	}
	ViewModel.Reset();
	StopLoopSound(0.f);
	bSoundOn = false;
	if (Ticker.IsValid())
	{
		FTSTicker::RemoveTicker(Ticker);
		Ticker.Reset();
	}
	Super::NativeDestruct();
}

void UknightHUDLowHealth::HandleViewModelChanged(UObject* InViewModel, UE::FieldNotification::FFieldId FieldId)
{
	Refresh();
}

void UknightHUDLowHealth::Refresh()
{
	const UknightVM_PlayerStatus* const VM = ViewModel.Get();
	// Same ratio as the HealthWarning voice, so the voice, the red health bar and the edges all start together.
	const float Threshold = GetDefault<UknightUISettings>()->HealthWarningRatio;
	const float Percent = VM ? VM->GetHealthPercent() : 1.f;
	// Health reads 0 for a moment while the Knight spawns (and stays 0 when dead): no alarm then.
	// 죽은 뒤에도 테두리가 남으면 패배 창·결과 창 블러 아래로 붉게 비치므로(#1138), 소리와 함께 테두리도 FadeOutTime 동안 꺼진다.
	bLow = VM && VM->GetMaxHealth() > 0.f && Threshold > 0.f && Percent > 0.f && Percent <= Threshold;
	const bool bWantSound = bLow && !IsDesignTime();
	if (bWantSound && !bSoundOn)
	{
		bSoundOn = true;
		const double Now = FPlatformTime::Seconds();
		if (EnterSound && Now - LastEnterSoundTime >= EnterSoundCooldown)
		{
			LastEnterSoundTime = Now;
			UGameplayStatics::PlaySound2D(this, EnterSound);
		}
		StartLoopSound();
	}
	else if (!bWantSound && bSoundOn)
	{
		bSoundOn = false;
		StopLoopSound(FadeOutTime);
	}
	if (bLow)
	{
		Severity = FMath::Clamp(1.f - Percent / Threshold, 0.f, 1.f);
	}

	// 맞거나 회복한 순간의 테두리 번쩍. 같은 기체·같은 최대 체력에서 살아 있는 동안 바뀐 것만 센다
	// (기체가 처음 나타날 때 0 → 최대로 차는 것, 죽는 순간은 비추지 않는다).
	APawn* const Pawn = GetOwningPlayerPawn();
	const float Health = VM ? VM->GetHealth() : 0.f;
	const float MaxHealth = VM ? VM->GetMaxHealth() : 0.f;
	if (Pawn && FlashPawn.Get() == Pawn && MaxHealth > 0.f && MaxHealth == LastMaxHealth && LastHealth > 0.f && Health > 0.f)
	{
		const float Delta = Health - LastHealth;
		// 이어지는 지속 피해(화상·브레스·장판)는 처음 한 번만 비춘다(UknightUISettings::ShouldFlashDamage).
		const double Now = FPlatformTime::Seconds();
		const double SinceLastDamage = Now - LastDamageTime;
		if (Delta < 0.f)
		{
			LastDamageTime = Now;
		}
		const UknightUISettings* const Settings = GetDefault<UknightUISettings>();
		// 화상 중에는 주황 상태이상 테두리가 묻히지 않게 큰 타격만 비춘다.
		const UAbilitySystemComponent* const ASC = bOnlyStrongFlashWhileBurning ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn) : nullptr;
		const bool bBurning = ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::GameplayCue_Burn);
		if (-Delta >= MaxHealth * DamageFlashMinFraction && -Delta > 0.f
			&& Settings->ShouldFlashDamage(-Delta / MaxHealth, SinceLastDamage)
			&& (!bBurning || -Delta >= MaxHealth * Settings->DamageFlashStrongFraction))
		{
			const float Strength = FMath::Clamp(-Delta / (MaxHealth * FMath::Max(DamageFlashFullFraction, .01f)), 0.f, 1.f);
			const float Peak = FMath::Lerp(DamageFlashOpacity.X, DamageFlashOpacity.Y, Strength);
			// 이어서 맞으면 지금 남은 번쩍보다 약해지지 않게 한다.
			FlashPeak = bHealFlash ? Peak : FMath::Max(Peak, GetFlashOpacity());
			FlashAge = 0.f;
			bHealFlash = false;
		}
		else if (Delta > 0.f && HealFlashOpacity > 0.f)
		{
			FlashPeak = HealFlashOpacity;
			FlashAge = 0.f;
			bHealFlash = true;
		}
	}
	FlashPawn = Pawn;
	LastHealth = Health;
	LastMaxHealth = MaxHealth;

	if ((bLow || Shown > 0.f || GetFlashOpacity() > 0.f) && !Ticker.IsValid() && !IsDesignTime())
	{
		if (Shown <= 0.f)
		{
			BeatTime = 0.f;
		}
		SetVisibility(ESlateVisibility::HitTestInvisible);
		Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float DeltaTime) { return Tick(DeltaTime); }));
		Tick(0.f);
	}
}

void UknightHUDLowHealth::StartLoopSound()
{
	if (!LoopSound || LoopAudio)
	{
		return;
	}
	LoopAudio = UGameplayStatics::CreateSound2D(this, LoopSound, 1.f, 1.f, 0.f, nullptr, false, false);
	if (LoopAudio)
	{
		LoopAudio->FadeIn(0.3f, LoopVolume);
	}
}

void UknightHUDLowHealth::StopLoopSound(float FadeTime)
{
	if (!LoopAudio)
	{
		return;
	}
	if (FadeTime > 0.f)
	{
		LoopAudio->FadeOut(FadeTime, 0.f);
	}
	else
	{
		LoopAudio->Stop();
	}
	LoopAudio = nullptr;
}

bool UknightHUDLowHealth::Tick(float DeltaTime)
{
	DeltaTime = FMath::Min(DeltaTime, 0.05f);
	Shown = bLow ? 1.f : (FadeOutTime > 0.f ? FMath::Max(0.f, Shown - DeltaTime / FadeOutTime) : 0.f);
	FlashAge += DeltaTime;
	const float Flash = GetFlashOpacity();
	if (Flash <= 0.f)
	{
		FlashPeak = 0.f;
	}
	if (Shown <= 0.f && Flash <= 0.f)
	{
		if (Img_Vignette)
		{
			Img_Vignette->SetRenderScale(FVector2D(1.f));
		}
		SetVisibility(ESlateVisibility::Collapsed);
		Ticker.Reset();
		return false;
	}

	const float Period = FMath::Lerp(SlowBeatPeriod, FastBeatPeriod, Severity);
	BeatTime = FMath::Fmod(BeatTime + DeltaTime, Period);
	// Two quick bumps per period, the second weaker: a heartbeat rather than a smooth blink.
	const float Phase = BeatTime / Period;
	const float Beat = FMath::Exp(-FMath::Square((Phase - 0.08f) / 0.06f)) + 0.6f * FMath::Exp(-FMath::Square((Phase - 0.3f) / 0.06f));
	const float Opacity = Shown * FMath::Min(1.f, FMath::Lerp(BaseOpacity.X, BaseOpacity.Y, Severity) + FMath::Lerp(BeatOpacity.X, BeatOpacity.Y, Severity) * Beat);

	if (Img_Vignette)
	{
		// 회복 번쩍이 박동 테두리보다 진한 동안만 초록으로 바꾼다.
		const bool bHealTint = bHealFlash && Flash > Opacity;
		if (bHealTint != bVignetteHealTint)
		{
			bVignetteHealTint = bHealTint;
			Img_Vignette->SetBrushTintColor(FSlateColor(bHealTint ? HealFlashColor : VignetteTint));
		}
		Img_Vignette->SetRenderOpacity(FMath::Max(Opacity, Flash));
		// 번쩍이 박동보다 진한 동안만 이미지를 키워 테두리 띠를 얇게 한다(박동 테두리는 원래 크기).
		Img_Vignette->SetRenderScale(FVector2D(Flash > Opacity ? FlashEdgeScale : 1.f));
	}
	if (Img_Scanlines)
	{
		Img_Scanlines->SetRenderOpacity(Opacity * ScanlineOpacity);
		ScanOffset = FMath::Fmod(ScanOffset + ScanlineSpeed * DeltaTime, ScanlineTile);
		// The image starts one tile above the screen, so sliding it down within a tile still covers the top edge.
		Img_Scanlines->SetRenderTranslation(FVector2D(0.f, ScanOffset));
	}
	return true;
}

float UknightHUDLowHealth::GetFlashOpacity() const
{
	if (FlashPeak <= 0.f)
	{
		return 0.f;
	}
	if (FlashAge <= FlashHoldTime)
	{
		return FlashPeak;
	}
	const float Fade = FMath::Clamp((FlashAge - FlashHoldTime) / FMath::Max(FlashFadeTime, .05f), 0.f, 1.f);
	return FlashPeak * FMath::Square(1.f - Fade);
}
