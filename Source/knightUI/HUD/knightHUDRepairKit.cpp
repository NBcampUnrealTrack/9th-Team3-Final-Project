#include "HUD/knightHUDRepairKit.h"

#include "AbilitySystem/Abilities/knightGameplayAbility_WeaponSkill.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "CommonTextBlock.h"
#include "Components/Image.h"
#include "Components/OverlaySlot.h"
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
#include "Foundation/knightPilotVoice.h"
#include "Foundation/knightUISubsystem.h"
#include "GameFramework/Pawn.h"
#include "HUD/knightHUDScreenDraw.h"
#include "Input/knightInputConfig.h"
#include "Input/knightInputGlyph.h"
#include "Item/knightItemDefinitions.h"
#include "Item/knightPartsComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "System/knightGameplayTags.h"
#include "Tutorial/KnightTutorialGameMode.h"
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
	// 수리 키트 획득 연출: 전체 길이, 칸이 커졌다 돌아오는 시간, "+1"이 떠오르는 높이(px), 기체가 바뀐 뒤 무시하는 시간(출격·부활 때 채우기).
	constexpr float KitGainDuration = .9f;
	constexpr float KitGainPulseTime = .4f;
	constexpr float KitGainRise = 26.f;
	constexpr double KitGainIgnoreAfterPawnChange = 1.5;
	// 무기 스킬 준비 완료 연출: 전체 길이, 칸이 커졌다 돌아오는 시간.
	constexpr float SkillReadyDuration = .7f;
	constexpr float SkillReadyPulseTime = .35f;

	void SetSlotAvailable(UImage* Frame, UImage* Icon, bool bAvailable, float InactiveOpacity)
	{
		// Tint the frame without reducing its backing opacity against a bright arena.
		const float Brightness = bAvailable ? 1.f : .42f;
		if (Frame) Frame->SetColorAndOpacity(FLinearColor(Brightness, Brightness, Brightness, 1.f));
		if (Icon) Icon->SetRenderOpacity(bAvailable ? 1.f : InactiveOpacity);
	}

	// 위젯이 HUD(Owner) 안에서 차지하는 칸(위치·크기, HUD 로컬 좌표). 아직 그려지지 않았으면 false.
	// 둘 다 저장된(cached) 지오메트리끼리 비교한다. 그리기 때 받는 지오메트리는 창 기준이라 바탕화면 기준인 저장 값과 섞으면 창 위치만큼 어긋난다.
	bool GetLocalRect(const UWidget* Widget, const UWidget* Owner, FVector2f& OutPos, FVector2f& OutSize)
	{
		if (!Widget || !Owner) return false;
		const FGeometry& WidgetGeometry = Widget->GetCachedGeometry();
		const FGeometry& OwnerGeometry = Owner->GetCachedGeometry();
		const FVector2f Size = WidgetGeometry.GetLocalSize();
		if (Size.X <= 0.f || Size.Y <= 0.f || OwnerGeometry.Scale <= 0.f) return false;
		OutPos = FVector2f(OwnerGeometry.AbsoluteToLocal(WidgetGeometry.GetAbsolutePosition()));
		OutSize = Size * (WidgetGeometry.Scale / OwnerGeometry.Scale);
		return true;
	}

	TArray<FVector2f> SkillPulseEdge(const FVector2f& Min, const FVector2f& Max, const UWidget* Glyph, const UWidget* Owner)
	{
		// NativePaint runs above the input prompt. Leave its corner open even
		// when the ready pulse expands past the normal slot bounds.
		FVector2f Pos, Size;
		if (Glyph && Glyph->IsVisible() && GetLocalRect(Glyph, Owner, Pos, Size)
			&& Pos.X < Max.X && Pos.Y < Max.Y)
		{
			return {{FMath::Max(Min.X, Pos.X - 2.f), Max.Y}, {Min.X, Max.Y}, Min,
				{Max.X, Min.Y}, {Max.X, FMath::Max(Min.Y, Pos.Y - 2.f)}};
		}
		return {{Min.X, Min.Y}, {Max.X, Min.Y}, {Max.X, Max.Y}, {Min.X, Max.Y}, {Min.X, Min.Y}};
	}
}

UknightHUDRepairKit::UknightHUDRepairKit(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	static ConstructorHelpers::FObjectFinder<UFont> Font(TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR"));
	PerfectGuardFont = Font.Succeeded() ? FSlateFontInfo(Font.Object, 16, TEXT("SemiBold"))
		: FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 16);
	// 임시 소리. 전용 소리가 생기면 블루프린트에서 바꾼다.
	SkillReadySound = FSoftObjectPath(TEXT("/Game/Knight/Character/Knights/Audio/Final/System/SFX_Knight_WeaponSkill_Ready.SFX_Knight_WeaponSkill_Ready"));
}

void UknightHUDRepairKit::ApplyGaugeStyle(UProgressBar* Bar) const
{
	if (!Bar) return;
	Bar->SetFillColorAndOpacity(GaugeFillColor);
	// 칸 테두리 안쪽으로 띄운다(차오른 색이 테두리를 덮지 않게).
	if (UOverlaySlot* const OverlaySlot = Cast<UOverlaySlot>(Bar->Slot))
		OverlaySlot->SetPadding(FMargin(GaugeInset));
}

void UknightHUDRepairKit::NativeConstruct()
{
	Super::NativeConstruct();

	ApplyGaugeStyle(Bar_RepairGauge);
	ApplyGaugeStyle(Bar_SkillCooldown);
	if (Img_SkillBlade) SkillIconBaseColor = Img_SkillBlade->GetColorAndOpacity();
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
	FTSTicker::RemoveTicker(KitGainTicker);
	KitGainTicker.Reset();
	KitGainAge = -1.f;
	LastKitCount = INDEX_NONE;
	LastKitPawn.Reset();
	FTSTicker::RemoveTicker(SkillReadyTicker);
	SkillReadyTicker.Reset();
	SkillReadyAge = -1.f;
	bSkillWasCooling = false;
	bShowFinisherSweep = false;
	FinisherSweepPhase = 0.f;
	SkillPawn.Reset();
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

	// 게이지 윗선은 이 위젯이 직접 그리므로, 차오른 높이가 바뀌면 다시 그리게 한다(안 하면 처음 그림이 그대로 남는다).
	const float RepairPercent = Bar_RepairGauge ? Bar_RepairGauge->GetPercent() : 0.f;
	const float SkillPercent = Bar_SkillCooldown ? Bar_SkillCooldown->GetPercent() : 0.f;
	if (bShowFinisherSweep)
		FinisherSweepPhase = FMath::Fmod(FinisherSweepPhase + InDeltaTime / 2.f, 1.f);
	if (bShowFinisherSweep || !FMath::IsNearlyEqual(RepairPercent, PaintedRepairPercent, 1.e-5f) || !FMath::IsNearlyEqual(SkillPercent, PaintedSkillPercent, 1.e-5f))
	{
		PaintedRepairPercent = RepairPercent;
		PaintedSkillPercent = SkillPercent;
		if (const TSharedPtr<SWidget> Widget = GetCachedWidget()) Widget->Invalidate(EInvalidateWidgetReason::Paint);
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
	// 개수가 늘면 획득 연출. 기체가 바뀐 직후(출격·부활 때 가득 채우기)는 연출하지 않는다.
	APawn* const Pawn = GetOwningPlayerPawn();
	const UWorld* const World = GetWorld();
	const double Now = World ? World->GetRealTimeSeconds() : 0.0;
	if (Pawn != LastKitPawn.Get())
	{
		LastKitPawn = Pawn;
		LastKitPawnTime = Now;
	}
	else if (LastKitCount != INDEX_NONE && Count > LastKitCount && Now - LastKitPawnTime >= KitGainIgnoreAfterPawnChange)
	{
		StartKitGain(Count - LastKitCount);
	}
	LastKitCount = Count;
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
	// Use the same artwork as the equipment screens. The HUD's hard references
	// keep the four shipped icons resident and cover older items without an icon.
	UTexture2D* Icon = Weapon ? Weapon->Icon.Get() : nullptr;
	if (!Icon && Weapon)
		Icon = WeaponSkillIcons.FindRef(Weapon->GetPrimaryAssetId()).Get();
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
	const auto* Tutorial = GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>();
	const bool bHighlight = bReady && Tutorial && Tutorial->IsAwaitingWeaponFinisher();
	if (bShowFinisherSweep != bHighlight)
	{
		bShowFinisherSweep = bHighlight;
		FinisherSweepPhase = 0.f;
		InvalidateLayoutAndVolatility();
	}
	// 세 상태를 확실히 나눈다: 쓸 수 있음(밝음) / 차는 중(조금 어둡게 + 아이콘 반투명 회색 + 게이지) / 못 씀(어둡게).
	SetSlotAvailable(Img_SkillFrame, Img_SkillBlade, bReady, bCoolingDown ? SkillCoolingIconOpacity : EmptyOpacity);
	if (bCoolingDown && Img_SkillFrame)
		Img_SkillFrame->SetColorAndOpacity(FLinearColor(SkillCoolingFrameBrightness, SkillCoolingFrameBrightness, SkillCoolingFrameBrightness, 1.f));
	Img_SkillBlade->SetColorAndOpacity(bCoolingDown ? SkillIconBaseColor * SkillCoolingIconTint : SkillIconBaseColor);

	// 쿨타임을 거쳐 쓸 수 있게 되면 준비 완료 연출. 기체가 바뀌면(출격·부활) 처음부터 다시 센다.
	if (Pawn != SkillPawn.Get())
	{
		SkillPawn = Pawn;
		bSkillWasCooling = false;
	}
	if (bCoolingDown)
	{
		bSkillWasCooling = true;
	}
	else if (bReady && bSkillWasCooling)
	{
		bSkillWasCooling = false;
		StartSkillReady();
	}
}

void UknightHUDRepairKit::StartSkillReady()
{
	SkillReadyAge = 0.f;
	const auto* UI = ULocalPlayer::GetSubsystem<UknightUISubsystem>(GetOwningLocalPlayer());
	if (UI && UI->GetPilotVoice())
	{
		UI->GetPilotVoice()->NotifyWeaponSkillReady();
	}
	if (USoundBase* const Sound = SkillReadySound.LoadSynchronous())
	{
		UGameplayStatics::PlaySound2D(this, Sound, SkillReadyVolume);
	}
	if (const TSharedPtr<SWidget> Widget = GetCachedWidget()) Widget->Invalidate(EInvalidateWidgetReason::Paint);
	if (!SkillReadyTicker.IsValid())
		SkillReadyTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::TickSkillReady));
}

bool UknightHUDRepairKit::TickSkillReady(float DeltaTime)
{
	SkillReadyAge += FMath::Min(DeltaTime, .05f);
	// 스킬 칸(테두리·게이지·아이콘을 담은 부모)이 사인 곡선으로 커졌다가 돌아온다.
	const float Pulse = SkillReadyAge < SkillReadyPulseTime ? FMath::Sin(PI * SkillReadyAge / SkillReadyPulseTime) : 0.f;
	if (UWidget* const SkillSlot = Img_SkillBlade ? Cast<UWidget>(Img_SkillBlade->GetParent()) : nullptr)
	{
		SkillSlot->SetRenderScale(FVector2D(FMath::Lerp(1.f, SkillReadyPulseScale, Pulse)));
	}
	if (const TSharedPtr<SWidget> Widget = GetCachedWidget()) Widget->Invalidate(EInvalidateWidgetReason::Paint);
	if (SkillReadyAge < SkillReadyDuration) return true;
	SkillReadyAge = -1.f;
	SkillReadyTicker.Reset();
	return false;
}

void UknightHUDRepairKit::PaintGaugeTopLine(const UProgressBar* Bar, const FGeometry& Geometry, FSlateWindowElementList& Out, int32 Layer, float Tint) const
{
	// 차오른 높이에 밝은 선(아래→위로 차는 게이지). 비었거나 가득 찼으면 긋지 않는다.
	if (!Bar || !Bar->IsVisible() || GaugeTopLineThickness <= 0.f) return;
	const float Percent = Bar->GetPercent();
	if (Percent <= .01f || Percent >= .995f) return;
	FVector2f Pos, Size;
	if (!GetLocalRect(Bar, this, Pos, Size)) return;
	const float Y = Pos.Y + Size.Y * (1.f - Percent);
	// 선 모양 틀: 게이지 색 그림(FillImage, 깎인 모서리가 있는 모양)을 게이지 영역보다 양옆·위아래로 GaugeTopLineOverhang만큼 크게 놓은 것.
	// 그 그림의 Y 높이 한 줄만 잘라 그리므로, 그림이 있는 곳에만 선이 나오고 깎인 모서리 바깥(테두리 쪽)은 그려지지 않는다.
	FSlateBrush Brush = Bar->GetWidgetStyle().FillImage;
	if (!Brush.GetResourceObject()) return;
	Brush.DrawAs = ESlateBrushDrawType::Image;
	Brush.Margin = FMargin(0.f);
	Brush.Tiling = ESlateBrushTileType::NoTile;
	const FVector2f BoxPos = Pos - FVector2f(GaugeTopLineOverhang);
	const FVector2f BoxSize = Size + FVector2f(GaugeTopLineOverhang * 2.f);
	// 화면 픽셀에 맞춘다: 선이 픽셀 사이에 걸치면 위아래 가장자리가 흐려졌다 또렷해졌다 하며 차오를 때마다 번쩍인다.
	// 높이와 굵기를 정수 픽셀로 맞춰, 늘 같은 굵기로 한 픽셀씩 올라가게 한다.
	const float PixelScale = FMath::Max(Geometry.Scale, .01f);
	// 선 아래 끝은 색 윗면이 걸친 픽셀 줄의 아래 경계. 선은 거기서 위로 쌓여 색 윗면(반쯤 칠해진 줄)을 덮는다.
	const float EdgeRow = FMath::FloorToFloat(Geometry.LocalToAbsolute(FVector2f(0.f, Y)).Y);
	const float LineBottom = Geometry.AbsoluteToLocal(FVector2f(0.f, EdgeRow + 1.f)).Y;
	const auto DrawBand = [&](int32 BandLayer, float Thickness, const FLinearColor& Color)
	{
		const float Pixels = FMath::Max(1.f, FMath::RoundToFloat(Thickness * PixelScale));
		// 빛 번짐(굵은 띠)은 선 위아래로 고르게 퍼지게 한다.
		const float Below = FMath::FloorToFloat((Pixels - FMath::Max(1.f, FMath::RoundToFloat(GaugeTopLineThickness * PixelScale))) * .5f);
		const float Top = FMath::Max(LineBottom - (Pixels - Below) / PixelScale, BoxPos.Y);
		const float Bottom = FMath::Min(LineBottom + Below / PixelScale, BoxPos.Y + BoxSize.Y);
		if (Bottom <= Top) return;
		Brush.SetUVRegion(FBox2f(FVector2f(0.f, (Top - BoxPos.Y) / BoxSize.Y), FVector2f(1.f, (Bottom - BoxPos.Y) / BoxSize.Y)));
		FSlateDrawElement::MakeBox(Out, BandLayer, Geometry.ToPaintGeometry(FVector2f(BoxSize.X, Bottom - Top),
			FSlateLayoutTransform(FVector2f(BoxPos.X, Top))), &Brush, ESlateDrawEffect::None, Color);
	};
	FLinearColor Glow = GaugeTopLineColor;
	Glow.A *= .3f * Tint;
	DrawBand(Layer, GaugeTopLineThickness * 3.f, Glow);
	FLinearColor Line = GaugeTopLineColor;
	Line.A *= Tint;
	DrawBand(Layer + 1, GaugeTopLineThickness, Line);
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

void UknightHUDRepairKit::StartKitGain(int32 Amount)
{
	KitGainAge = 0.f;
	KitGainAmount = FMath::Max(Amount, 1);
	if (USoundBase* const Sound = KitGainSound.LoadSynchronous())
	{
		UGameplayStatics::PlaySound2D(this, Sound, KitGainVolume);
	}
	if (const TSharedPtr<SWidget> Widget = GetCachedWidget()) Widget->Invalidate(EInvalidateWidgetReason::Paint);
	if (!KitGainTicker.IsValid())
		KitGainTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::TickKitGain));
}

bool UknightHUDRepairKit::TickKitGain(float DeltaTime)
{
	KitGainAge += FMath::Min(DeltaTime, .05f);
	// 칸(케이스·테두리를 담은 부모)과 숫자가 사인 곡선으로 커졌다가 돌아온다.
	const float Pulse = KitGainAge < KitGainPulseTime ? FMath::Sin(PI * KitGainAge / KitGainPulseTime) : 0.f;
	if (UWidget* const KitSlot = Img_RepairCase ? Cast<UWidget>(Img_RepairCase->GetParent()) : nullptr)
	{
		KitSlot->SetRenderScale(FVector2D(FMath::Lerp(1.f, KitGainPulseScale, Pulse)));
	}
	if (Txt_RepairKitCount)
	{
		Txt_RepairKitCount->SetRenderScale(FVector2D(FMath::Lerp(1.f, KitGainPulseScale * 1.2f, Pulse)));
	}
	if (const TSharedPtr<SWidget> Widget = GetCachedWidget()) Widget->Invalidate(EInvalidateWidgetReason::Paint);
	if (KitGainAge < KitGainDuration) return true;
	KitGainAge = -1.f;
	KitGainTicker.Reset();
	return false;
}

int32 UknightHUDRepairKit::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
	LayerId = Super::NativePaint(Args, Geometry, CullingRect, Out, LayerId, Style, bParentEnabled);
	const float PaintTint = Style.GetColorAndOpacityTint().A;
	PaintGaugeTopLine(Bar_RepairGauge, Geometry, Out, LayerId + 1, PaintTint);
	PaintGaugeTopLine(Bar_SkillCooldown, Geometry, Out, LayerId + 1, PaintTint);
	LayerId += 2;
	FVector2f SkillPos, SkillSize;
	if (bShowFinisherSweep && GetLocalRect(Img_SkillFrame, this, SkillPos, SkillSize))
	{
		const auto Path = SkillPulseEdge(SkillPos + FVector2f(2.f), SkillPos + SkillSize - FVector2f(2.f), Glyph_WeaponSkill, this);
		knightHUDDraw::Lines(Out, ++LayerId, Geometry, Path, FLinearColor(1.f, .53f, .13f, .68f * PaintTint), 1.8f);
		float Length = 0.f;
		for (int32 I = 1; I < Path.Num(); ++I) Length += FVector2f::Distance(Path[I-1], Path[I]);
		// Clip the moving light to each edge, including the gap reserved for the bound input.
		const float Head = Length * FinisherSweepPhase;
		float Start = 0.f;
		for (int32 I = 1; I < Path.Num(); ++I)
		{
			const float EdgeLength = FVector2f::Distance(Path[I-1], Path[I]);
			for (float End : {Head, Head + Length})
			{
				const float A = FMath::Max(Start, End - Length * .19f);
				const float B = FMath::Min(Start + EdgeLength, End);
				if (B <= A) continue;
				const FVector2f Direction = (Path[I] - Path[I-1]) / EdgeLength;
				knightHUDDraw::Lines(Out, LayerId + 1, Geometry,
					{Path[I-1] + Direction * (A - Start), Path[I-1] + Direction * (B - Start)},
					FLinearColor(1.f, .89f, .55f, PaintTint), 3.f);
			}
			Start += EdgeLength;
		}
		++LayerId;
	}
	if (SkillReadyAge >= 0.f && GetLocalRect(Img_SkillBlade ? Img_SkillBlade->GetParent() : nullptr, this, SkillPos, SkillSize))
	{
		// 무기 스킬 준비 완료: 칸 안이 하얗게 번쩍였다 빠지고, 흰 테두리가 칸과 함께 커졌다 옅어진다.
		const float Edge = FMath::Clamp(1.f - SkillReadyAge / (SkillReadyDuration * .8f), 0.f, 1.f) * PaintTint;
		const float Fill = FMath::Clamp(1.f - SkillReadyAge / (SkillReadyDuration * .4f), 0.f, 1.f) * PaintTint;
		const float Grow = SkillReadyAge < SkillReadyPulseTime
			? FMath::Sin(PI * SkillReadyAge / SkillReadyPulseTime) * (SkillReadyPulseScale - 1.f) * .5f : 0.f;
		const FVector2f Pad = SkillSize * Grow;
		knightHUDDraw::Box(Out, LayerId + 1, Geometry, FVector2D(SkillPos + FVector2f(GaugeInset) - Pad),
			FVector2D(SkillSize - FVector2f(GaugeInset * 2.f) + Pad * 2.f), FLinearColor(1.f, 1.f, 1.f, .28f * Fill));
		knightHUDDraw::Lines(Out, LayerId + 2, Geometry,
			SkillPulseEdge(SkillPos + FVector2f(1.f) - Pad, SkillPos + SkillSize - FVector2f(1.f) + Pad, Glyph_WeaponSkill, this),
			FLinearColor(.95f, .97f, 1.f, Edge), 2.f);
		LayerId += 2;
	}
	if (KitGainAge >= 0.f)
	{
		// 수리 키트 획득: 금색 테두리가 번쩍였다 옅어지고, 칸 위로 "+N"이 떠올랐다 사라진다.
		const FVector2f SlotSize = Img_RepairCase && Img_RepairCase->GetParent()
			? Img_RepairCase->GetParent()->GetCachedGeometry().GetLocalSize() : Geometry.GetLocalSize();
		const float Tint = Style.GetColorAndOpacityTint().A;
		const float Alpha = KitGainAge / KitGainDuration;
		const float Edge = FMath::Clamp(1.f - KitGainAge / (KitGainDuration * .7f), 0.f, 1.f) * Tint;
		const float Grow = KitGainAge < KitGainPulseTime ? FMath::Sin(PI * KitGainAge / KitGainPulseTime) * (KitGainPulseScale - 1.f) * .5f : 0.f;
		const FVector2f Pad = SlotSize * Grow;
		const FVector2f Min(1.f - Pad.X, 1.f - Pad.Y);
		const FVector2f Max(SlotSize.X - 1.f + Pad.X, SlotSize.Y - 1.f + Pad.Y);
		knightHUDDraw::Lines(Out, LayerId + 1, Geometry, {{Min.X, Min.Y}, {Max.X, Min.Y}, {Max.X, Max.Y}, {Min.X, Max.Y}, {Min.X, Min.Y}},
			FLinearColor(1.f, .84f, .42f, Edge), 2.f);
		FSlateFontInfo Font = PerfectGuardFont;
		Font.Size = FMath::RoundToInt(Font.Size * 1.2f * UknightSettingsSubsystem::GetCombatGuideScale(GetOwningLocalPlayer()));
		const FText Text = FText::Format(NSLOCTEXT("knightHUD", "RepairKitGain", "+{0}"), FText::AsNumber(KitGainAmount));
		const FVector2D TextSize = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font);
		const float Rise = FMath::InterpEaseOut(0.f, KitGainRise, FMath::Clamp(Alpha * 1.4f, 0.f, 1.f), 2.f);
		const float TextAlpha = FMath::Clamp((1.f - Alpha) / .45f, 0.f, 1.f) * FMath::Clamp(KitGainAge / .08f, 0.f, 1.f) * Tint;
		const FVector2D Label((SlotSize.X - TextSize.X) * .5, -TextSize.Y - 4.0 - Rise);
		knightHUDDraw::Text(Out, LayerId + 2, Geometry, Label, Text, Font, FLinearColor(1.f, .86f, .5f, TextAlpha));
		LayerId += 2;
	}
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
	const FText Text = NSLOCTEXT("knightHUD", "PerfectGuard", "패링");
	const FVector2D TextSize = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font);
	const FVector2D Label(-14.f - TextSize.X, (Size.Y - TextSize.Y) * .5);
	knightHUDDraw::Box(Out, LayerId + 1, Geometry, Label - FVector2D(6.f, 2.f), TextSize + FVector2D(12.f, 4.f),
		FLinearColor(.012f, .035f, .046f, .84f * Opacity));
	knightHUDDraw::Text(Out, LayerId + 2, Geometry, Label, Text, Font, Accent);
	return LayerId + 2;
}
