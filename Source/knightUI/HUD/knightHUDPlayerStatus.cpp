#include "HUD/knightHUDPlayerStatus.h"

#include "CommonTextBlock.h"
#include "Components/ProgressBar.h"
#include "Engine/Font.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Foundation/knightUISettings.h"
#include "Foundation/knightUISubsystem.h"
#include "Engine/World.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "HUD/knightHUDScreenDraw.h"
#include "Kismet/GameplayStatics.h"
#include "Rendering/DrawElements.h"
#include "Sound/SoundBase.h"
#include "Styling/CoreStyle.h"
#include "TextureResource.h"
#include "UObject/ConstructorHelpers.h"
#include "ViewModels/knightVM_PlayerStatus.h"
#include "Widgets/SWidget.h"

namespace
{
	constexpr float DamageDuration = .20f;
	constexpr float RecoveryDuration = .56f;

	float SmoothStep01(float Edge0, float Edge1, float X)
	{
		const float T = FMath::Clamp((X - Edge0) / (Edge1 - Edge0), 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

	float SdSegment(const FVector2f& P, const FVector2f& A, const FVector2f& B)
	{
		const FVector2f PA = P - A;
		const FVector2f BA = B - A;
		const float H = FMath::Clamp(FVector2f::DotProduct(PA, BA) / FMath::Max(FVector2f::DotProduct(BA, BA), 1e-8f), 0.f, 1.f);
		return (PA - BA * H).Length();
	}

	float SdPolygon(const FVector2f& P, const FVector2f* Verts, int32 Count)
	{
		float D2 = FVector2f::DotProduct(P - Verts[0], P - Verts[0]);
		float Sign = 1.f;
		for (int32 I = 0, J = Count - 1; I < Count; J = I, ++I)
		{
			const FVector2f E = Verts[J] - Verts[I];
			const FVector2f W = P - Verts[I];
			const float T = FMath::Clamp(FVector2f::DotProduct(W, E) / FMath::Max(FVector2f::DotProduct(E, E), 1e-8f), 0.f, 1.f);
			const FVector2f B = W - E * T;
			D2 = FMath::Min(D2, FVector2f::DotProduct(B, B));
			const bool C0 = P.Y >= Verts[I].Y;
			const bool C1 = P.Y < Verts[J].Y;
			const bool C2 = E.X * W.Y > E.Y * W.X;
			if ((C0 && C1 && C2) || (!C0 && !C1 && !C2))
			{
				Sign = -Sign;
			}
		}
		return Sign * FMath::Sqrt(D2);
	}
}

UknightHUDPlayerStatus::UknightHUDPlayerStatus(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 가불 경고음 기본값(짧은 거절음). 위젯 블루프린트에서 바꿀 수 있다.
	StaminaDebtSound = FSoftObjectPath(TEXT("/Game/Knight/Character/Knights/Audio/Final/System/SFX_Knight_Energy_Overheat.SFX_Knight_Energy_Overheat"));

	static ConstructorHelpers::FObjectFinder<UFont> KoreanFont(TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR"));
	DefenseDownStackFont = KoreanFont.Succeeded()
		? FSlateFontInfo(KoreanFont.Object, 10, TEXT("SemiBold"))
		: FCoreStyle::GetDefaultFontStyle("Mono", 10);
	DefenseDownStackFont.LetterSpacing = 20;
	DefenseDownStackFont.OutlineSettings.OutlineSize = 0;
}

void UknightHUDPlayerStatus::EnsureDefenseDownIconTexture() const
{
	if (DefenseDownIconTexture)
	{
		return;
	}
	constexpr int32 TexSize = 40;
	UTexture2D* const Tex = UTexture2D::CreateTransient(TexSize, TexSize, PF_B8G8R8A8);
	if (!Tex || !Tex->GetPlatformData() || Tex->GetPlatformData()->Mips.Num() == 0)
	{
		return;
	}
	Tex->SRGB = true;
	Tex->Filter = TF_Bilinear;
	Tex->AddressX = TA_Clamp;
	Tex->AddressY = TA_Clamp;

	// 좌우 대칭 6정점 전술 방패 외곽 정의(정규화 좌표 [-1, 1])
	static const FVector2f ShieldVerts[6] = {
		FVector2f(0.00f, -0.90f),
		FVector2f(0.80f, -0.50f),
		FVector2f(0.74f,  0.22f),
		FVector2f(0.00f,  0.92f),
		FVector2f(-0.74f, 0.22f),
		FVector2f(-0.80f, -0.50f)
	};

	// 알파 블렌딩 시 경계 암색 번짐을 막기 위해 sRGB 색상 채널은 항상 유효 색조를 유지한다.
	const FLinearColor FillCol = FLinearColor(FColor(0x1C, 0x13, 0x36));
	const FLinearColor BorderCol = DefenseDownColor;
	const FLinearColor ArrowCol = FLinearColor(FColor(0xF5, 0xEF, 0xFF));
	constexpr float AA = 0.032f;

	FByteBulkData& BulkData = Tex->GetPlatformData()->Mips[0].BulkData;
	uint8* const Pixels = static_cast<uint8*>(BulkData.Lock(LOCK_READ_WRITE));
	if (!Pixels)
	{
		return;
	}

	constexpr int32 SubSamples = 4;
	constexpr float InvSamples = 1.f / static_cast<float>(SubSamples * SubSamples);
	for (int32 Y = 0; Y < TexSize; ++Y)
	{
		for (int32 X = 0; X < TexSize; ++X)
		{
			FLinearColor PremulAccum(0.f, 0.f, 0.f, 0.f);
			float AlphaAccum = 0.f;

			for (int32 SY = 0; SY < SubSamples; ++SY)
			{
				const float V = (((static_cast<float>(Y) + (static_cast<float>(SY) + 0.5f) / SubSamples) / TexSize) - 0.5f) * 2.f;
				for (int32 SX = 0; SX < SubSamples; ++SX)
				{
					const float U = (((static_cast<float>(X) + (static_cast<float>(SX) + 0.5f) / SubSamples) / TexSize) - 0.5f) * 2.f;
					// abs(U) 대칭 좌표를 사용해 좌우 비대칭 오차가 원천적으로 발생하지 않게 한다.
					const FVector2f P(FMath::Abs(U), V);

					const float DShield = SdPolygon(P, ShieldVerts, 6) - 0.025f;
					const float ShieldMask = 1.f - SmoothStep01(-AA, AA, DShield);
					const float BorderMask = ShieldMask * SmoothStep01(-0.145f - AA, -0.145f + AA, DShield);

					const float DStem = SdSegment(P, FVector2f(0.f, -0.44f), FVector2f(0.f, 0.30f));
					const float DWing = SdSegment(P, FVector2f(0.f, 0.40f), FVector2f(0.38f, 0.02f));
					const float DArrow = FMath::Min(DStem, DWing) - 0.075f;
					const float ArrowMask = 1.f - SmoothStep01(-AA, AA, DArrow);

					FLinearColor BaseRgb = BorderCol;
					float Alpha = 0.f;
					if (ShieldMask > 0.f)
					{
						const float FillAlpha = 0.54f * ShieldMask;
						const float RingAlpha = 0.96f * BorderMask;
						Alpha = FMath::Clamp(RingAlpha + FillAlpha * (1.f - BorderMask), 0.f, 1.f);
						BaseRgb = FMath::Lerp(FillCol, BorderCol, BorderMask);
					}
					if (ArrowMask > 0.f)
					{
						BaseRgb = FMath::Lerp(BaseRgb, ArrowCol, ArrowMask);
						Alpha = FMath::Max(Alpha, ArrowMask);
					}

					PremulAccum += BaseRgb * Alpha;
					AlphaAccum += Alpha;
				}
			}

			const float FinalAlpha = FMath::Clamp(AlphaAccum * InvSamples, 0.f, 1.f);
			const FLinearColor FinalRgb = (AlphaAccum > 1e-4f)
				? (PremulAccum / AlphaAccum)
				: BorderCol;
			const FColor OutByte = FLinearColor(FinalRgb.R, FinalRgb.G, FinalRgb.B, FinalAlpha).ToFColor(true);

			const int32 Offset = (Y * TexSize + X) * 4;
			Pixels[Offset + 0] = OutByte.B;
			Pixels[Offset + 1] = OutByte.G;
			Pixels[Offset + 2] = OutByte.R;
			Pixels[Offset + 3] = OutByte.A;
		}
	}

	BulkData.Unlock();
	Tex->UpdateResource();

	DefenseDownIconTexture = Tex;
	DefenseDownIconBrush = FSlateBrush();
	DefenseDownIconBrush.SetResourceObject(Tex);
	DefenseDownIconBrush.ImageSize = FVector2D(20.f, 20.f);
	DefenseDownIconBrush.DrawAs = ESlateBrushDrawType::Image;
	DefenseDownIconBrush.Tiling = ESlateBrushTileType::NoTile;
}

void UknightHUDPlayerStatus::NativeConstruct()
{
	Super::NativeConstruct();
	EnsureDefenseDownIconTexture();

	if (Txt_Overheat)
	{
		Txt_Overheat->SetVisibility(ESlateVisibility::Collapsed);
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
	const UE::FieldNotification::FFieldId Fields[] = {
		FFields::Health, FFields::MaxHealth, FFields::HealthPercent,
		FFields::BoostPercent, FFields::BoostDebtPercent, FFields::bOverheated, FFields::DefenseDownStacks };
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
	DefenseDownStacks = 0;
	bDefenseDownBootFlicker = false;
	bDefenseDownExpiring = false;
	DefenseDownFlickerElapsed = 0.f;
	DefenseDownExpireBlinkPhase = 0.f;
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
	// 바뀐 양 글자("-35", "+40"). 화면에 보이는 체력 숫자와 같은 올림 기준으로 센다. 같은 쪽으로 이어지면 더한다.
	const int32 HealthChange = FMath::CeilToInt(NewHealth * NewMax) - FMath::CeilToInt(HealthPercent * MaxHealth);
	const auto ShowChange = [this, HealthChange]()
	{
		if (HealthChange == 0 || ChangeReadoutTime <= 0.f) return;
		const bool bSameSide = ChangeReadoutLeft > 0.f && (ChangeReadoutAmount > 0) == (HealthChange > 0);
		ChangeReadoutAmount = bSameSide ? ChangeReadoutAmount + HealthChange : HealthChange;
		ChangeReadoutLeft = ChangeReadoutTime;
	};
	if (bSnapHealth || HealthPawn.Get() != Pawn || NewMax != MaxHealth || NewHealth <= 0.f)
	{
		DisplayedHealth = GhostPercent = NewHealth;
		GhostHoldLeft = RecoveryTimeLeft = 0.f;
		PulseTime = 0.f;
		HitGlowLeft = ChangeReadoutLeft = 0.f;
		ChangeReadoutAmount = 0;
	}
	else if (NewHealth > HealthPercent)
	{
		ShowChange();
		HitGlowLeft = 0.f;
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
		// 깎인 양이 작아도 GhostDrainTime 동안 보이게, 남은 고스트 양으로 빠지는 속도를 다시 잡는다.
		GhostDrainRate = FMath::Max(GhostPercent - NewHealth, .01f) / FMath::Max(.01f, GhostDrainTime);
		DamageStartHealth = DisplayedHealth;
		DamageElapsed = 0.f;
		RecoveryTimeLeft = 0.f;
		ShowChange();
		// 이어지는 지속 피해(화상·브레스·장판)는 처음 한 번만 빛낸다. 화면 테두리와 같은 규칙(UknightUISettings::ShouldFlashDamage).
		const double Now = FPlatformTime::Seconds();
		if (GetDefault<UknightUISettings>()->ShouldFlashDamage(HealthPercent - NewHealth, Now - LastDamageTime))
		{
			HitGlowLeft = HitGlowTime;
		}
		LastDamageTime = Now;
	}
	const bool bSamePawnForDefense = Pawn != nullptr && HealthPawn.Get() == Pawn;
	const int32 NewDefenseDownStacks = FMath::Clamp(VM->GetDefenseDownStacks(), 0, 3);
	if (NewDefenseDownStacks > 0)
	{
		// 중첩 상승 시에만 짧은 BootFlicker를 재생하고, 감소(3->2->1) 시에는 조용히 수치만 내린다.
		if (bSamePawnForDefense && NewDefenseDownStacks > DefenseDownStacks)
		{
			bDefenseDownBootFlicker = true;
			DefenseDownFlickerElapsed = 0.f;
		}
		else if (!bSamePawnForDefense)
		{
			bDefenseDownBootFlicker = false;
		}
	}
	else
	{
		bDefenseDownBootFlicker = false;
		bDefenseDownExpiring = false;
		DefenseDownFlickerElapsed = 0.f;
		DefenseDownExpireBlinkPhase = 0.f;
	}
	DefenseDownStacks = NewDefenseDownStacks;
	if (DefenseDownStacks != 1)
	{
		bDefenseDownExpiring = false;
		DefenseDownExpireBlinkPhase = 0.f;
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
		Bar_HealthGhost->SetFillColorAndOpacity(knightHUDDraw::WithOpacity(GhostColor, GhostOpacity));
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
		// 빚이 있으면 전체 경고 테두리 대신 빚 테두리(NativePaint)만 보인다.
		Img_BoostAlert->SetVisibility(bLowBoost && !bStaminaDebt ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}
	if (Bar_Boost)
	{
		Bar_Boost->SetPercent(FMath::Clamp(VM->GetBoostPercent(), 0.f, 1.f));
		Bar_Boost->SetFillColorAndOpacity(bOverheated ? OverheatColor : BoostColor);
	}
	if (Txt_Boost)
	{
		// 가불이어도 퍼센트 글자는 0%에서 멈춘다. 빚진 양은 바 테두리의 붉은 길이와 과열 글자로 보여 준다.
		Txt_Boost->SetText(FText::AsPercent(FMath::Clamp(VM->GetBoostPercent(), 0.f, 1.f)));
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
		|| HitGlowLeft > 0.f || ChangeReadoutLeft > 0.f || bLowHealth || bOverheated || bLowBoost || bStaminaDebt
		|| (bDefenseDownBootFlicker && DefenseDownFlickerElapsed < DefenseDownBootFlickerTime)
		|| DefenseDownStacks == 1;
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
		GhostPercent = FMath::Max(DisplayedHealth, GhostPercent - DrainTime * GhostDrainRate);
		if (Bar_HealthGhost) Bar_HealthGhost->SetPercent(GhostPercent);
	}

	PulseTime = (bLowHealth || bOverheated || bLowBoost) ? FMath::Fmod(PulseTime + DeltaTime, PulsePeriod) : 0.f;
	// Cosine starts at full opacity so a pulse never begins with a sudden dip.
	const float Pulse = FMath::Lerp(PulseMinOpacity, 1.f, 0.5f + 0.5f * FMath::Cos(PulseTime / PulsePeriod * UE_TWO_PI));
	if (bLowHealth || RecoveryTimeLeft > 0.f || HitGlowLeft > 0.f || ChangeReadoutLeft > 0.f)
	{
		RecoveryTimeLeft = FMath::Max(0.f, RecoveryTimeLeft - DeltaTime);
		HitGlowLeft = FMath::Max(0.f, HitGlowLeft - DeltaTime);
		ChangeReadoutLeft = FMath::Max(0.f, ChangeReadoutLeft - DeltaTime);
		if (const TSharedPtr<SWidget> Widget = GetCachedWidget()) Widget->Invalidate(EInvalidateWidgetReason::Paint);
	}
	if (Txt_Health)
	{
		// 맞은 순간 체력 숫자가 붉게 물들었다가 평소 색으로 돌아온다.
		const FLinearColor Base = bLowHealth ? LowHealthColor : HealthColor;
		const float Hit = HitGlowTime > 0.f ? FMath::Square(HitGlowLeft / HitGlowTime) : 0.f;
		Txt_Health->SetColorAndOpacity(FMath::Lerp(Base, HitGlowColor, Hit));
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
		// 빚 테두리가 깜박임에 맞춰 다시 그려지게.
		if (const TSharedPtr<SWidget> Widget = GetCachedWidget()) Widget->Invalidate(EInvalidateWidgetReason::Paint);
	}
	bool bNeedsRepaintDefense = false;
	if (bDefenseDownBootFlicker)
	{
		DefenseDownFlickerElapsed += DeltaTime;
		if (DefenseDownFlickerElapsed >= DefenseDownBootFlickerTime)
		{
			bDefenseDownBootFlicker = false;
		}
		bNeedsRepaintDefense = true;
	}
	if (DefenseDownStacks == 1)
	{
		const UknightVM_PlayerStatus* const VM = ViewModel.Get();
		const float TimeRemaining = VM ? VM->GetDefenseDownTimeRemaining() : 0.f;
		const bool bExpiringNow = TimeRemaining > 0.f && TimeRemaining <= DefenseDownExpireBlinkThreshold;
		if (bExpiringNow)
		{
			if (!bDefenseDownExpiring)
			{
				bDefenseDownExpiring = true;
				DefenseDownExpireBlinkPhase = 0.f;
			}
			else
			{
				DefenseDownExpireBlinkPhase = FMath::Fmod(DefenseDownExpireBlinkPhase + DeltaTime, FMath::Max(0.1f, DefenseDownExpireBlinkPeriod));
			}
			bNeedsRepaintDefense = true;
		}
		else if (bDefenseDownExpiring)
		{
			bDefenseDownExpiring = false;
			DefenseDownExpireBlinkPhase = 0.f;
			bNeedsRepaintDefense = true;
		}
	}
	if (bNeedsRepaintDefense)
	{
		if (const TSharedPtr<SWidget> Widget = GetCachedWidget()) Widget->Invalidate(EInvalidateWidgetReason::Paint);
	}
}

int32 UknightHUDPlayerStatus::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
	LayerId = Super::NativePaint(Args, Geometry, CullingRect, Out, LayerId, Style, bParentEnabled);
	// 가불: 부스트 바 바깥 테두리를 왼쪽부터 빚진 만큼 붉게 칠한다(깜박임에 맞춰 밝기가 바뀐다).
	// 바 안은 칠하지 않는다. 빚이 늘 때 막대가 길어지면 게이지가 차오르는 것처럼 보인다(#1206).
	// 모양은 왼쪽 세로선 + 위·아래 선이 빚 비율만큼 오른쪽으로 뻗는 '[' 꼴, 빚이 최대면 오른쪽 세로선까지 닫힌다.
	if (bStaminaDebt && StaminaDebtFraction > 0.f && Bar_Boost && DebtPawn.IsValid() && DebtPawn.Get() == GetOwningPlayerPawn())
	{
		const FGeometry& BoostMeter = Bar_Boost->GetPaintSpaceGeometry();
		const FVector2D Origin = Geometry.AbsoluteToLocal(BoostMeter.LocalToAbsolute(FVector2D::ZeroVector));
		const FVector2D Size = Geometry.AbsoluteToLocal(BoostMeter.LocalToAbsolute(FVector2D(BoostMeter.GetLocalSize()))) - Origin;
		if (Size.X > 0.f && Size.Y > 0.f)
		{
			// 선은 경로 가운데에 그려지므로 두께 절반만큼 바깥으로 빼서 바를 가리지 않게 한다.
			const float Thickness = FMath::Max(.5f, StaminaDebtBorderThickness);
			const float Half = Thickness * .5f;
			const float Left = Origin.X - Half;
			const float Top = Origin.Y - Half;
			const float Bottom = Origin.Y + Size.Y + Half;
			const float Right = Left + (Size.X + Thickness) * StaminaDebtFraction;
			TArray<FVector2f> Points = {FVector2f(Right, Top), FVector2f(Left, Top), FVector2f(Left, Bottom), FVector2f(Right, Bottom)};
			if (StaminaDebtFraction >= 1.f)
			{
				Points.Add(FVector2f(Right, Top));
			}
			const float Period = FMath::Max(.1f, StaminaDebtPulsePeriod);
			const float Pulse = .65f + .35f * FMath::Cos(DebtPulseTime / Period * UE_TWO_PI);
			knightHUDDraw::Lines(Out, LayerId + 1, Geometry, Points, knightHUDDraw::WithOpacity(StaminaDebtColor, Pulse * Style.GetColorAndOpacityTint().A), Thickness);
			LayerId += 1;
		}
	}
	if ((bLowHealth || RecoveryTimeLeft > 0.f || HitGlowLeft > 0.f || ChangeReadoutLeft > 0.f) && Bar_Health
		&& HealthPawn.IsValid() && HealthPawn.Get() == GetOwningPlayerPawn())
	{
		const FGeometry& Meter = Bar_Health->GetPaintSpaceGeometry();
		const FVector2D Origin = Geometry.AbsoluteToLocal(Meter.LocalToAbsolute(FVector2D::ZeroVector));
		const FVector2D Size = Geometry.AbsoluteToLocal(Meter.LocalToAbsolute(FVector2D(Meter.GetLocalSize()))) - Origin;
		if (Size.X > 0.f && Size.Y > 0.f)
		{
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
			if (HitGlowLeft > 0.f && HitGlowTime > 0.f)
			{
				// 맞은 순간: 바 둘레로 번지는 붉은 빛(안쪽일수록 진함) + 바 위 흰 번쩍. 둘 다 빠르게 사라진다.
				const float Hit = FMath::Square(HitGlowLeft / HitGlowTime);
				constexpr int32 Rings = 4;
				const float Step = HitGlowWidth / Rings;
				for (int32 Ring = 0; Ring < Rings && Step > 0.f; ++Ring)
				{
					const FVector2f TL(Origin - FVector2D(Step * (Ring + .5f)));
					const FVector2f BR(Origin + Size + FVector2D(Step * (Ring + .5f)));
					const float RingOpacity = .75f * Hit * (1.f - static_cast<float>(Ring) / Rings) * Opacity;
					knightHUDDraw::Lines(Out, LayerId + 1, Geometry, {TL, {BR.X, TL.Y}, BR, {TL.X, BR.Y}, TL},
						knightHUDDraw::WithOpacity(HitGlowColor, RingOpacity), Step);
				}
				if (HitFlashOpacity > 0.f)
					knightHUDDraw::Box(Out, LayerId + 1, Geometry, Origin, Size, FLinearColor(1.f, 1.f, 1.f, HitFlashOpacity * Hit * Opacity));
			}
			if (ChangeReadoutLeft > 0.f && ChangeReadoutAmount != 0 && Txt_Health)
			{
				// 바 오른쪽 끝 바로 위에 오른쪽 맞춤으로 "-35" / "+40". 마지막 0.3초 동안 흐려진다.
				FSlateFontInfo Font = Txt_Health->GetFont();
				Font.Size = FMath::Max(8.f, Font.Size * ChangeReadoutFontScale);
				const FText Label = ChangeReadoutAmount > 0
					? FText::Format(NSLOCTEXT("knightHUD", "HealthGainReadout", "+{0}"), FText::AsNumber(ChangeReadoutAmount))
					: FText::Format(NSLOCTEXT("knightHUD", "HealthLossReadout", "-{0}"), FText::AsNumber(-ChangeReadoutAmount));
				const FVector2D TextSize = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Label, Font);
				const float Fade = FMath::Min(1.f, ChangeReadoutLeft / .3f);
				const FLinearColor Color = ChangeReadoutAmount > 0 ? HealReadoutColor : HitGlowColor;
				knightHUDDraw::Text(Out, LayerId + 1, Geometry, FVector2D(Origin.X + Size.X - TextSize.X, Origin.Y - TextSize.Y - 2.f), Label, Font,
					knightHUDDraw::WithOpacity(Color, Fade * Opacity));
			}
			++LayerId;
		}
	}
	const float Opacity = Style.GetColorAndOpacityTint().A;
	if (DefenseDownStacks > 0 && HealthPawn.IsValid() && HealthPawn.Get() == GetOwningPlayerPawn())
	{
		const UCommonTextBlock* const AnchorText = (Txt_HealthMax && Txt_HealthMax->IsVisible()) ? Txt_HealthMax.Get() : Txt_Health.Get();
		if (AnchorText)
		{
			const FGeometry& AnchorGeo = AnchorText->GetPaintSpaceGeometry();
			const FVector2D AnchorOrigin = Geometry.AbsoluteToLocal(AnchorGeo.LocalToAbsolute(FVector2D::ZeroVector));
			const FVector2D AnchorBoxSize = Geometry.AbsoluteToLocal(AnchorGeo.LocalToAbsolute(FVector2D(AnchorGeo.GetLocalSize()))) - AnchorOrigin;
			if (AnchorBoxSize.X > 0.f && AnchorBoxSize.Y > 0.f)
			{
				float TextWidth = static_cast<float>(AnchorBoxSize.X);
				if (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetRenderer())
				{
					const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
					const float MeasuredWidth = static_cast<float>(Measure->Measure(AnchorText->GetText(), AnchorText->GetFont()).X);
					if (MeasuredWidth > 0.f)
					{
						TextWidth = FMath::Min(TextWidth, MeasuredWidth);
					}
				}

				const float BootAlpha = bDefenseDownBootFlicker
					? knightHUDDraw::BootFlicker(DefenseDownFlickerElapsed, DefenseDownBootFlickerTime)
					: 1.f;
				const float ExpireAlpha = bDefenseDownExpiring
					? FMath::Lerp(0.18f, 0.72f, 0.5f + 0.5f * FMath::Cos(DefenseDownExpireBlinkPhase / FMath::Max(0.1f, DefenseDownExpireBlinkPeriod) * UE_TWO_PI))
					: 1.f;
				const float DebuffOpacity = BootAlpha * ExpireAlpha * Opacity;
				if (DebuffOpacity > KINDA_SMALL_NUMBER)
				{
					EnsureDefenseDownIconTexture();
					const float DividerX = FMath::RoundToFloat(static_cast<float>(AnchorOrigin.X) + TextWidth + 10.f);
					const float CenterY = FMath::RoundToFloat(static_cast<float>(AnchorOrigin.Y + AnchorBoxSize.Y * 0.54f));
					const FLinearColor GlyphCol = knightHUDDraw::WithOpacity(DefenseDownTextColor, DebuffOpacity);
					const FLinearColor DividerCol = knightHUDDraw::WithOpacity(FLinearColor(FColor(0x6E, 0x8E, 0xB0)), 0.36f * DebuffOpacity);

					const int32 IconLayer = LayerId + 2;
					knightHUDDraw::Lines(Out, IconLayer, Geometry, { {DividerX, CenterY - 6.5f}, {DividerX, CenterY + 6.5f} }, DividerCol, 1.f);

					// 대칭 2D SDF 기반 안티앨리어싱 방패+하향 화살표 아이콘을 고스트 오프셋 없이 단일 패스로 그린다.
					const FVector2D IconPos(DividerX + 7.f, CenterY - 10.f);
					const FVector2D IconSize(20.f, 20.f);
					if (DefenseDownIconTexture)
					{
						FSlateDrawElement::MakeBox(
							Out,
							IconLayer + 1,
							Geometry.ToPaintGeometry(FVector2f(IconSize), FSlateLayoutTransform(FVector2f(IconPos))),
							&DefenseDownIconBrush,
							ESlateDrawEffect::None,
							FLinearColor(1.f, 1.f, 1.f, DebuffOpacity));
					}

					const FText StackText = FText::Format(INVTEXT("x{0}"), FText::AsNumber(DefenseDownStacks));
					float StackHeight = 14.f;
					if (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetRenderer())
					{
						const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
						StackHeight = FMath::Max(10.f, static_cast<float>(Measure->Measure(StackText, DefenseDownStackFont).Y));
					}
					const FVector2D StackPos(IconPos.X + IconSize.X + 2.f, FMath::RoundToFloat(CenterY - StackHeight * 0.5f));
					knightHUDDraw::Text(Out, IconLayer + 1, Geometry, StackPos + FVector2D(0.8f, 1.0f), StackText, DefenseDownStackFont,
						FLinearColor(0.01f, 0.03f, 0.07f, 0.50f * DebuffOpacity));
					knightHUDDraw::Text(Out, IconLayer + 1, Geometry, StackPos, StackText, DefenseDownStackFont, GlyphCol);
					return IconLayer + 1;
				}
			}
		}
	}
	return LayerId + 1;
}
