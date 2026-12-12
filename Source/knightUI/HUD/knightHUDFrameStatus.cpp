#include "HUD/knightHUDFrameStatus.h"

#include "AbilitySystem/Effects/knightGameplayEffect_DefenseDown.h"

#include "Components/Image.h"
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
	constexpr float PartHitDuration = .36f;
	const FLinearColor PartHitColor(FColor(255, 234, 184));
}

UknightHUDFrameStatus::UknightHUDFrameStatus(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	static ConstructorHelpers::FObjectFinder<UFont> KoreanFont(TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR"));
	DefenseDownFont = KoreanFont.Succeeded()
		? FSlateFontInfo(KoreanFont.Object, 10, TEXT("SemiBold"))
		: FCoreStyle::GetDefaultFontStyle("Mono", 10);
	DefenseDownFont.LetterSpacing = 55;
	DefenseDownFont.OutlineSettings.OutlineSize = 0;
}

void UknightHUDFrameStatus::NativeConstruct()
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
	HitHandle = VM->OnPlayerPartHit.AddUObject(this, &ThisClass::StartPartFlash);

	using FFields = UknightVM_PlayerStatus::FFieldNotificationClassDescriptor;
	const UE::FieldNotification::FFieldId Fields[] = {
		FFields::HeadHealthPercent, FFields::TorsoHealthPercent, FFields::ArmsHealthPercent, FFields::LegsHealthPercent,
		FFields::BrokenParts, FFields::Stagger, FFields::bGroggy, FFields::DefenseDownStacks };
	for (const UE::FieldNotification::FFieldId& Field : Fields)
	{
		VM->AddFieldValueChangedDelegate(Field, INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateUObject(this, &ThisClass::HandleViewModelChanged));
	}
	Refresh();
}

void UknightHUDFrameStatus::NativeDestruct()
{
	if (UknightVM_PlayerStatus* const VM = ViewModel.Get())
	{
		VM->RemoveAllFieldValueChangedDelegates(this);
		VM->OnPlayerPartHit.Remove(HitHandle);
	}
	ViewModel.Reset();
	HitHandle.Reset();
	FTSTicker::RemoveTicker(HitTicker);
	HitTicker.Reset();
	FTSTicker::RemoveTicker(GroggyTicker);
	GroggyTicker.Reset();
	GroggyPawn.Reset();
	GroggyShown = GroggyFrom = GroggyTarget = GroggyAge = 0.f;
	if (DefenseDownTicker.IsValid())
	{
		FTSTicker::RemoveTicker(DefenseDownTicker);
		DefenseDownTicker.Reset();
	}
	HitPawn.Reset();
	DefenseDownPawn.Reset();
	DisplayedDefenseDownStacks = 0;
	DefenseDownShownTime = 0.f;
	DefenseDownFlickerElapsed = 0.f;
	bDefenseDownBootFlicker = false;
	for (float& Time : PartFlashLeft) Time = 0.f;
	Super::NativeDestruct();
}

void UknightHUDFrameStatus::HandleViewModelChanged(UObject* InViewModel, UE::FieldNotification::FFieldId FieldId)
{
	Refresh();
}

void UknightHUDFrameStatus::Refresh()
{
	const UknightVM_PlayerStatus* const VM = ViewModel.Get();
	if (!VM) return;
	RefreshPartColors();
	if (Bar_Groggy)
	{
		// Poise sits at 0 for the whole stun, so the silhouette stays full until the Knight recovers.
		const float NewTarget = FMath::Clamp(VM->IsGroggy() ? 1.f : VM->GetStagger(), 0.f, 1.f);
		// 기체가 바뀌면(처음 나타남·다시 태어남) 차오르는 연출 없이 바로 맞춘다.
		APawn* const Pawn = GetOwningPlayerPawn();
		if (GroggyPawn.Get() != Pawn || IsDesignTime())
		{
			GroggyPawn = Pawn;
			GroggyShown = GroggyFrom = GroggyTarget = NewTarget;
		}
		else if (NewTarget != GroggyTarget)
		{
			// 새 값이 오면 지금 그리는 자리에서 다시 출발해 GroggyRiseTime·GroggyFallTime에 걸쳐 따라간다(오른 양과 상관없이 같은 시간).
			GroggyFrom = GroggyShown;
			GroggyTarget = NewTarget;
			GroggyAge = 0.f;
		}
		Bar_Groggy->SetPercent(GroggyShown);
		Bar_Groggy->SetFillColorAndOpacity(GroggyColor);
		if (GroggyShown != GroggyTarget && !GroggyTicker.IsValid())
		{
			GroggyTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::TickGroggy));
		}
	}
	UpdateDefenseDownState(VM->GetDefenseDownStacks());
}

void UknightHUDFrameStatus::UpdateDefenseDownState(int32 NewStacks)
{
	APawn* const Pawn = GetOwningPlayerPawn();
	const bool bSamePawn = Pawn != nullptr && DefenseDownPawn.Get() == Pawn;
	const int32 ClampedStacks = FMath::Clamp(NewStacks, 0, 3);

	if (ClampedStacks > 0)
	{
		// 중첩이 상승하는 순간(0->1, 1->2, 2->3)에만 BootFlicker를 재생하고, 감소 시에는 수치만 조용히 바꾼다.
		if (bSamePawn && ClampedStacks > DisplayedDefenseDownStacks)
		{
			bDefenseDownBootFlicker = true;
			DefenseDownFlickerElapsed = 0.f;
		}
		else if (!bSamePawn)
		{
			bDefenseDownBootFlicker = false;
			DefenseDownShownTime = 0.f;
		}
		if (DisplayedDefenseDownStacks == 0)
		{
			DefenseDownShownTime = 0.f;
		}
		DisplayedDefenseDownStacks = ClampedStacks;
		DefenseDownPawn = Pawn;
		if (!DefenseDownTicker.IsValid() && !IsDesignTime())
		{
			DefenseDownTicker = FTSTicker::GetCoreTicker().AddTicker(
				FTickerDelegate::CreateWeakLambda(this, [this](float DeltaTime) { return TickDefenseDown(DeltaTime); }));
		}
	}
	else
	{
		DisplayedDefenseDownStacks = 0;
		DefenseDownPawn = Pawn;
		DefenseDownShownTime = 0.f;
		DefenseDownFlickerElapsed = 0.f;
		bDefenseDownBootFlicker = false;
		if (DefenseDownTicker.IsValid())
		{
			FTSTicker::RemoveTicker(DefenseDownTicker);
			DefenseDownTicker.Reset();
		}
	}
	if (const TSharedPtr<SWidget> Widget = GetCachedWidget())
	{
		Widget->Invalidate(EInvalidateWidgetReason::Paint);
	}
}

bool UknightHUDFrameStatus::TickDefenseDown(float DeltaTime)
{
	if (DisplayedDefenseDownStacks <= 0 || !DefenseDownPawn.IsValid() || DefenseDownPawn.Get() != GetOwningPlayerPawn())
	{
		DefenseDownTicker.Reset();
		return false;
	}
	const float ClampedDelta = FMath::Min(DeltaTime, 0.05f);
	DefenseDownShownTime += ClampedDelta;
	if (bDefenseDownBootFlicker)
	{
		DefenseDownFlickerElapsed += ClampedDelta;
		if (DefenseDownFlickerElapsed >= DefenseDownBootFlickerTime)
		{
			bDefenseDownBootFlicker = false;
		}
	}
	if (const TSharedPtr<SWidget> Widget = GetCachedWidget())
	{
		Widget->Invalidate(EInvalidateWidgetReason::Paint);
	}
	return true;
}

int32 UknightHUDFrameStatus::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
	const bool bDrawDefenseDown = DisplayedDefenseDownStacks > 0
		&& DefenseDownPawn.IsValid()
		&& DefenseDownPawn.Get() == GetOwningPlayerPawn();
	const FVector2D LocalSize(Geometry.GetLocalSize());
	const float BootAlpha = bDefenseDownBootFlicker
		? knightHUDDraw::BootFlicker(DefenseDownFlickerElapsed, DefenseDownBootFlickerTime)
		: 1.f;
	const float Opacity = BootAlpha * Style.GetColorAndOpacityTint().A;
	const bool bCanDrawHologram = bDrawDefenseDown && LocalSize.X > 4.f && LocalSize.Y > 4.f && Opacity > KINDA_SMALL_NUMBER;
	if (!bCanDrawHologram)
	{
		return Super::NativePaint(Args, Geometry, CullingRect, Out, LayerId, Style, bParentEnabled);
	}

	const FVector2D BoxOrigin(-4.f, -4.f);
	const FVector2D BoxExtent = LocalSize + FVector2D(8.f, 8.f);
	const float L = static_cast<float>(BoxOrigin.X);
	const float T = static_cast<float>(BoxOrigin.Y);
	const float R = static_cast<float>(BoxOrigin.X + BoxExtent.X);
	const float B = static_cast<float>(BoxOrigin.Y + BoxExtent.Y);
	constexpr float SweepPeriod = 1.25f;
	const float SweepY1 = T + FMath::Frac(DefenseDownShownTime / SweepPeriod) * static_cast<float>(BoxExtent.Y);
	const float SweepY2 = T + FMath::Frac(DefenseDownShownTime / SweepPeriod + 0.5f) * static_cast<float>(BoxExtent.Y);

	// 1. 실루엣 뒷면: 홀로그램 필드 워시 + 수평 주사선 + 이중 흐르는 스캔 웨이브
	const int32 BgLayer = LayerId;
	const int32 ScanLayer = LayerId + 1;
	knightHUDDraw::Box(Out, BgLayer, Geometry, BoxOrigin, BoxExtent,
		knightHUDDraw::WithOpacity(DefenseDownColor, (0.11f + 0.03f * DisplayedDefenseDownStacks) * Opacity));

	const FLinearColor ScanlineCol = knightHUDDraw::WithOpacity(DefenseDownColor, 0.28f * Opacity);
	for (float Y = T + 1.f; Y < B; Y += 3.f)
	{
		knightHUDDraw::Lines(Out, ScanLayer, Geometry, { {L, Y}, {R, Y} }, ScanlineCol, 1.f);
	}

	auto DrawSweepBand = [&](float HeadY, float BandHeight, int32 Steps, float MaxAlpha, float BeamAlpha, float BeamThickness)
	{
		const float StepH = BandHeight / static_cast<float>(Steps);
		for (int32 Index = 0; Index < Steps; ++Index)
		{
			const float TFrac = static_cast<float>(Index) / static_cast<float>(Steps);
			const float RawTop = HeadY - static_cast<float>(Index + 1) * StepH;
			const float ClippedTop = FMath::Max(T, RawTop);
			const float ClippedBot = FMath::Min(B, HeadY - static_cast<float>(Index) * StepH);
			if (ClippedBot > ClippedTop)
			{
				const float StripAlpha = FMath::Lerp(MaxAlpha, 0.05f, TFrac) * Opacity;
				knightHUDDraw::Box(Out, ScanLayer, Geometry,
					FVector2D(L, ClippedTop), FVector2D(BoxExtent.X, ClippedBot - ClippedTop),
					knightHUDDraw::WithOpacity(DefenseDownColor, StripAlpha));
			}
		}
		knightHUDDraw::Lines(Out, ScanLayer, Geometry, { {L, HeadY}, {R, HeadY} },
			FLinearColor(0.875f, 0.784f, 1.f, BeamAlpha * Opacity), BeamThickness);
	};
	DrawSweepBand(SweepY1, 26.f, 6, 0.32f, 0.48f, 1.2f);
	DrawSweepBand(SweepY2, 14.f, 4, 0.16f, 0.28f, 1.0f);

	// 기체 실루엣 및 부위별 상태 색상 위젯을 홀로그램 필드 위에 그린다.
	LayerId = Super::NativePaint(Args, Geometry, CullingRect, Out, LayerId + 2, Style, bParentEnabled);

	// 2. 실루엣 앞면: 부위 색을 가리지 않는 얇은 광택 주사선 + 4모서리 디지털 코너 브래킷
	const int32 FrontLayer = LayerId + 1;
	knightHUDDraw::Lines(Out, FrontLayer, Geometry, { {L, SweepY1}, {R, SweepY1} },
		FLinearColor(0.902f, 0.839f, 1.f, 0.16f * Opacity), 1.f);

	knightHUDDraw::FScreenLook Look;
	Look.GhostColor = DefenseDownGhostColor;
	Look.GhostOffset = 1.0f;

	const FLinearColor BracketCol = knightHUDDraw::WithOpacity(DefenseDownColor, 0.90f * Opacity);
	const float Arm = 13.f;
	knightHUDDraw::ScreenLines(Look, Out, FrontLayer, Geometry, { {L, T + Arm}, {L, T}, {L + Arm, T} }, BracketCol, 1.6f);
	knightHUDDraw::ScreenLines(Look, Out, FrontLayer, Geometry, { {R - Arm, T}, {R, T}, {R, T + Arm} }, BracketCol, 1.6f);
	knightHUDDraw::ScreenLines(Look, Out, FrontLayer, Geometry, { {L, B - Arm}, {L, B}, {L + Arm, B} }, BracketCol, 1.6f);
	knightHUDDraw::ScreenLines(Look, Out, FrontLayer, Geometry, { {R - Arm, B}, {R, B}, {R, B - Arm} }, BracketCol, 1.6f);

	// 3. 다이어그램 우하단 반투명 조종석 텔레메트리 태그(DEF -25%~-75% + 3칸 슬림 게이지)
	const FVector2D PlateSize(84.f, 29.f);
	const FVector2D PlatePos(LocalSize.X + 10.f, FMath::Max(0.f, LocalSize.Y - PlateSize.Y));
	knightHUDDraw::Box(Out, FrontLayer, Geometry, PlatePos, PlateSize,
		knightHUDDraw::WithOpacity(DefenseDownPlateColor, Opacity));

	const float PL = static_cast<float>(PlatePos.X);
	const float PT = static_cast<float>(PlatePos.Y);
	const float PR = static_cast<float>(PlatePos.X + PlateSize.X);
	const float PB = static_cast<float>(PlatePos.Y + PlateSize.Y);
	const FLinearColor PlateScanCol = knightHUDDraw::WithOpacity(DefenseDownColor, 0.07f * Opacity);
	for (float Y = PT + 2.f; Y < PB; Y += 3.f)
	{
		knightHUDDraw::Lines(Out, FrontLayer, Geometry, { {PL + 1.f, Y}, {PR - 1.f, Y} }, PlateScanCol, 1.f);
	}

	const int32 TagLayer = FrontLayer + 1;
	knightHUDDraw::Lines(Out, TagLayer, Geometry, { {PL, PT}, {PR, PT}, {PR, PB}, {PL, PB}, {PL, PT} },
		FLinearColor(0.549f, 0.384f, 0.847f, 0.28f * Opacity), 1.f);
	knightHUDDraw::Box(Out, TagLayer, Geometry, PlatePos, FVector2D(2.f, PlateSize.Y),
		knightHUDDraw::WithOpacity(DefenseDownColor, 0.85f * Opacity));

	// 표시 수치는 효과 클래스 기본값에서 읽어 밸런스 조정과 어긋나지 않게 한다.
	const UknightGameplayEffect_DefenseDown* DefenseDownCDO = GetDefault<UknightGameplayEffect_DefenseDown>();
	const int32 PerStackPct = FMath::RoundToInt(DefenseDownCDO->DefenseReductionPerStack * 100.f);
	const int32 MaxPct = FMath::RoundToInt((1.f - DefenseDownCDO->MinDefenseMultiplier) * 100.f);
	const int32 ReductionPct = FMath::Clamp(DisplayedDefenseDownStacks * PerStackPct, PerStackPct, MaxPct);
	const FText Label = FText::Format(INVTEXT("DEF -{0}%"), FText::AsNumber(ReductionPct));
	const FVector2D LabelPos = PlatePos + FVector2D(8.f, 3.f);
	knightHUDDraw::Text(Out, TagLayer, Geometry, LabelPos + FVector2D(0.8f, 1.0f), Label, DefenseDownFont,
		FLinearColor(0.01f, 0.03f, 0.07f, 0.52f * Opacity));
	knightHUDDraw::Text(Out, TagLayer, Geometry, LabelPos, Label, DefenseDownFont,
		knightHUDDraw::WithOpacity(DefenseDownTextColor, Opacity));

	const FLinearColor LitSeg = knightHUDDraw::WithOpacity(DefenseDownColor, 0.88f * Opacity);
	const FLinearColor EmptySeg(0.38f, 0.52f, 0.68f, 0.26f * Opacity);
	for (int32 Index = 0; Index < 3; ++Index)
	{
		const FVector2D SegPos = PlatePos + FVector2D(8.f + Index * 23.f, 22.f);
		knightHUDDraw::Box(Out, TagLayer, Geometry, SegPos, FVector2D(20.f, 2.5f),
			(Index < DisplayedDefenseDownStacks) ? LitSeg : EmptySeg);
	}
	return TagLayer;
}

void UknightHUDFrameStatus::RefreshPartColors()
{
	const UknightVM_PlayerStatus* const VM = ViewModel.Get();
	if (!VM) return;
	const bool bSamePawn = HitPawn.IsValid() && HitPawn.Get() == GetOwningPlayerPawn();
	const TPair<UImage*, EknightBodyPart> Parts[] = {
		{ Img_PartHead, EknightBodyPart::Head }, { Img_PartTorso, EknightBodyPart::Torso },
		{ Img_PartArms, EknightBodyPart::Arms }, { Img_PartLegs, EknightBodyPart::Legs } };
	for (const TPair<UImage*, EknightBodyPart>& Part : Parts)
	{
		if (Part.Key)
		{
			const FLinearColor Base = VM->IsPartBroken(Part.Value) ? BrokenColor
				: VM->GetPartHealthPercent(Part.Value) <= DamagedThreshold ? DamagedColor : NormalColor;
			const float Strength = bSamePawn ? PartFlashLeft[static_cast<int32>(Part.Value)] / PartHitDuration : 0.f;
			Part.Key->SetColorAndOpacity(FMath::Lerp(Base, PartHitColor, FMath::Min(1.f, Strength * 1.5f)));
		}
	}
}

void UknightHUDFrameStatus::StartPartFlash(EknightBodyPart Part)
{
	APawn* Pawn = GetOwningPlayerPawn();
	if (!Pawn) return;
	if (HitPawn.Get() != Pawn)
	{
		for (float& Time : PartFlashLeft) Time = 0.f;
		HitPawn = Pawn;
	}
	PartFlashLeft[static_cast<int32>(Part)] = PartHitDuration;
	RefreshPartColors();
	if (!HitTicker.IsValid())
		HitTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::TickPartFlash));
}

bool UknightHUDFrameStatus::TickGroggy(float DeltaTime)
{
	GroggyAge += DeltaTime;
	const float Duration = GroggyTarget > GroggyFrom ? GroggyRiseTime : GroggyFallTime;
	const float Alpha = Duration > 0.f ? FMath::Min(GroggyAge / Duration, 1.f) : 1.f;
	// 처음에 빠르고 끝에서 느려진다.
	GroggyShown = FMath::Lerp(GroggyFrom, GroggyTarget, 1.f - FMath::Square(1.f - Alpha));
	if (Bar_Groggy)
	{
		Bar_Groggy->SetPercent(GroggyShown);
	}
	if (Alpha >= 1.f)
	{
		GroggyTicker.Reset();
		return false;
	}
	return true;
}

bool UknightHUDFrameStatus::TickPartFlash(float DeltaTime)
{
	const bool bSamePawn = HitPawn.IsValid() && HitPawn.Get() == GetOwningPlayerPawn();
	bool bActive = false;
	for (float& Time : PartFlashLeft)
	{
		Time = bSamePawn ? FMath::Max(0.f, Time - FMath::Min(DeltaTime, .05f)) : 0.f;
		bActive |= Time > 0.f;
	}
	RefreshPartColors();
	if (!bActive) HitTicker.Reset();
	return bActive;
}
