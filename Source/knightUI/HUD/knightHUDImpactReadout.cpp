#include "HUD/knightHUDImpactReadout.h"

#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Blueprint/WidgetTree.h"
#include "Engine/Font.h"
#include "Engine/LocalPlayer.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "HUD/knightHUDLockOnMarker.h"
#include "Rendering/DrawElements.h"
#include "Settings/knightSettingsSubsystem.h"
#include "Styling/CoreStyle.h"
#include "UObject/ConstructorHelpers.h"

#define LOCTEXT_NAMESPACE "knightHUDImpactReadout"

namespace
{
	/** 스파이크를 이만큼만 기억한다. 오래된 것부터 버린다. */
	constexpr int32 MaxSpikes = 48;
	/** 치명타 유지가 끝난 뒤 테두리 강조가 사라지는 시간. */
	constexpr float CritOutlineFadeTime = 0.2f;

	float EaseOutCubic(float Alpha)
	{
		const float Inverse = 1.f - FMath::Clamp(Alpha, 0.f, 1.f);
		return 1.f - Inverse * Inverse * Inverse;
	}
}

UknightHUDImpactReadout::UknightHUDImpactReadout(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 판독 태그와 같은 프로젝트 폰트(Sub-Font 연결).
	static ConstructorHelpers::FObjectFinder<UFont> ProjectFont(TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR"));
	UFont* const Font = ProjectFont.Succeeded() ? ProjectFont.Object : nullptr;
	DigitFont = Font ? FSlateFontInfo(Font, 15, TEXT("SemiBold")) : FCoreStyle::GetDefaultFontStyle(TEXT("Mono"), 15);
	LabelFont = Font ? FSlateFontInfo(Font, 9, TEXT("SemiBold")) : FCoreStyle::GetDefaultFontStyle(TEXT("Mono"), 9);
	LabelFont.LetterSpacing = 150;
	CritLabel = LOCTEXT("Crit", "CRIT");
	WeakLabel = LOCTEXT("Weak", "WEAK");
}

void UknightHUDImpactReadout::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::HitTestInvisible);
	BindPlayer();
}

void UknightHUDImpactReadout::NativeDestruct()
{
	if (UknightAbilitySystemComponent* const ASC = BoundASC.Get())
	{
		ASC->OnHitDealt.Remove(HitHandle);
	}
	HitHandle.Reset();
	BoundASC.Reset();
	Super::NativeDestruct();
}

void UknightHUDImpactReadout::BindPlayer()
{
	// 리스폰 등으로 폰이 바뀌면 새 ASC에 다시 붙는다.
	UknightAbilitySystemComponent* const ASC = Cast<UknightAbilitySystemComponent>(
		UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwningPlayerPawn()));
	if (ASC == BoundASC.Get())
	{
		return;
	}
	if (UknightAbilitySystemComponent* const Old = BoundASC.Get())
	{
		Old->OnHitDealt.Remove(HitHandle);
	}
	HitHandle.Reset();
	BoundASC = ASC;
	if (ASC)
	{
		HitHandle = ASC->OnHitDealt.AddUObject(this, &ThisClass::HandleHitDealt);
	}
}

void UknightHUDImpactReadout::ResetValue()
{
	Value = 0.f;
	RollDuration = 0.f;
	bHasValue = false;
	bGuarded = false;
	Kind = EKind::Normal;
	CritHoldUntil = -100.f;
	bLastFrameShown = false;
}

void UknightHUDImpactReadout::Clear()
{
	ResetValue();
	ShownTarget.Reset();
	NullifiedTime = -100.f;
	Presence = 0.f;
	Spikes.Reset();
}

void UknightHUDImpactReadout::HandleHitDealt(const FknightDealtHit& Hit)
{
	// 락온한 대상에게 준 피해만 보인다.
	UknightHUDLockOnMarker* const Marker = FindLockOnMarker();
	const AActor* LockedTarget = nullptr;
	FVector2D PlateCorner;
	bool bFlipped = false;
	if (!Marker || !Marker->GetPlateAnchor(LockedTarget, PlateCorner, bFlipped) || Hit.Target.Get() != LockedTarget)
	{
		return;
	}
	if (ShownTarget.Get() != LockedTarget)
	{
		Clear();
		ShownTarget = LockedTarget;
	}
	if (Hit.bNullified)
	{
		NullifiedTime = Now;
		return;
	}

	const EKind NewKind = Hit.bCritical ? EKind::Crit : Hit.bWeakpoint ? EKind::Weak : EKind::Normal;
	LastHitTime = Now;
	Marker->PlayHitPulse();

	// 같은 프레임에 같은 대상에게 들어온 피해(한 공격의 여러 판정)는 한 번으로 합친다.
	const bool bSameFrame = LastHitFrame == GFrameCounter && !Spikes.IsEmpty();
	if (bSameFrame)
	{
		FSpike& Last = Spikes.Last();
		Last.Damage += Hit.Damage;
		Last.Kind = FMath::Max(Last.Kind, NewKind);
		Last.bGuarded = Last.bGuarded && Hit.bGuarded;
		if (bLastFrameShown)
		{
			Value = FMath::RoundToFloat(Value + Hit.Damage);
			bGuarded = Last.bGuarded;
			if (NewKind > Kind)
			{
				Kind = NewKind;
				RollDuration = Kind == EKind::Crit ? CritRollTime : WeakRollTime;
			}
			if (NewKind == EKind::Crit)
			{
				CritHoldUntil = Now + CritHoldTime;
			}
		}
		return;
	}

	FSpike& Spike = Spikes.AddDefaulted_GetRef();
	Spike.Time = Now;
	Spike.Damage = Hit.Damage;
	Spike.Kind = NewKind;
	Spike.bGuarded = Hit.bGuarded;
	if (Spikes.Num() > MaxSpikes)
	{
		Spikes.RemoveAt(0, Spikes.Num() - MaxSpikes);
	}

	LastHitFrame = GFrameCounter;
	// 치명타 값은 유지 시간 동안 새 치명타만 덮는다. 덮지 못한 타격은 파형에만 남는다.
	bLastFrameShown = !(Now < CritHoldUntil && NewKind != EKind::Crit);
	if (!bLastFrameShown)
	{
		return;
	}
	// 계기는 정수만 보인다. 소수가 남으면 굴림이 끝나도 자리가 칸 사이에 걸쳐 멈춘다.
	Value = FMath::RoundToFloat(Hit.Damage);
	Kind = NewKind;
	bGuarded = Hit.bGuarded;
	bHasValue = true;
	RollStart = Now;
	RollDuration = Kind == EKind::Crit ? CritRollTime : Kind == EKind::Weak ? WeakRollTime : RollTime;
	if (Kind == EKind::Crit)
	{
		CritHoldUntil = Now + CritHoldTime;
	}
}

void UknightHUDImpactReadout::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	// 슬레이트 틱 시간은 실제 시간이다. 히트스톱·슬로 중에도 숫자가 같은 속도로 굴러간다.
	Now += FMath::Min(InDeltaTime, 0.1f);
	BindPlayer();

	// 락온이 다른 몬스터로 넘어가면 이전 대상의 값을 지운다. 잠시 풀렸다 같은 대상으로 돌아오면 남긴다.
	const UknightHUDLockOnMarker* const Marker = FindLockOnMarker();
	const AActor* LockedTarget = nullptr;
	FVector2D PlateCorner;
	bool bFlipped = false;
	const bool bLocked = Marker && Marker->GetPlateAnchor(LockedTarget, PlateCorner, bFlipped);
	if (bLocked && LockedTarget != ShownTarget.Get())
	{
		Clear();
		ShownTarget = LockedTarget;
	}
	else if (!ShownTarget.IsValid() && (bHasValue || !Spikes.IsEmpty()))
	{
		Clear();
	}
	// 피해가 들어오면 빠르게 나타나고, 한동안 더 때리지 않으면 빠르게 사라진 뒤 값(태그 포함)을 비운다.
	const bool bWantShown = bHasValue && Now - LastHitTime <= ResetDelay;
	if (bWantShown)
	{
		Presence = FadeInTime > 0.f ? FMath::Min(1.f, Presence + InDeltaTime / FadeInTime) : 1.f;
	}
	else
	{
		Presence = FadeOutTime > 0.f ? FMath::Max(0.f, Presence - InDeltaTime / FadeOutTime) : 0.f;
		if (Presence <= 0.f && bHasValue)
		{
			ResetValue();
		}
	}
	Spikes.RemoveAll([this](const FSpike& Spike) { return Now - Spike.Time > WaveLifetime; });
}

float UknightHUDImpactReadout::GetShownValue() const
{
	const float Alpha = RollDuration > 0.f ? (Now - RollStart) / RollDuration : 1.f;
	return Alpha >= 1.f ? Value : Value * EaseOutCubic(Alpha);
}

FLinearColor UknightHUDImpactReadout::GetValueColor() const
{
	if (bGuarded)
	{
		return GuardedColor;
	}
	switch (Kind)
	{
	case EKind::Crit: return CritColor;
	case EKind::Weak: return WeakColor;
	default: return NormalColor;
	}
}

knightHUDDraw::FScreenLook UknightHUDImpactReadout::GetScreenLook() const
{
	knightHUDDraw::FScreenLook Look;
	Look.GhostColor = GhostColor;
	Look.GhostOffset = GhostOffset;
	Look.ScanlineSpacing = ScanlineSpacing;
	Look.ScanlineOpacity = ScanlineOpacity;
	Look.SweepPeriod = SweepPeriod;
	return Look;
}

UknightHUDLockOnMarker* UknightHUDImpactReadout::FindLockOnMarker() const
{
	if (!LockOnMarker.IsValid())
	{
		// 같은 HUD 레이아웃 안의 락온 마커.
		const UUserWidget* const Layout = GetTypedOuter<UUserWidget>();
		if (Layout && Layout->WidgetTree)
		{
			Layout->WidgetTree->ForEachWidget([this](UWidget* Widget)
			{
				if (!LockOnMarker.IsValid())
				{
					LockOnMarker = Cast<UknightHUDLockOnMarker>(Widget);
				}
			});
		}
	}
	return LockOnMarker.Get();
}

FVector2D UknightHUDImpactReadout::GetCounterSize() const
{
	return FVector2D(DigitCount * DigitCell.X + CounterPadding.X * 2.f, DigitCell.Y + CounterPadding.Y * 2.f);
}

float UknightHUDImpactReadout::GetPlateClearance(const AActor* Target) const
{
	if (!Target || Target != ShownTarget.Get() || Presence <= 0.f || !UknightSettingsSubsystem::IsDamageReadoutEnabled(GetOwningLocalPlayer()))
	{
		return 0.f;
	}
	return Presence * (PlateGap.Y + GetCounterSize().Y + ClearanceGap);
}

int32 UknightHUDImpactReadout::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	LayerId = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	if (!UknightSettingsSubsystem::IsDamageReadoutEnabled(GetOwningLocalPlayer()))
	{
		return LayerId;
	}
	const UknightHUDLockOnMarker* const Marker = FindLockOnMarker();
	const AActor* LockedTarget = nullptr;
	FVector2D PlateCorner;
	bool bFlipped = false;
	if (!Marker || !Marker->GetPlateAnchor(LockedTarget, PlateCorner, bFlipped) || LockedTarget != ShownTarget.Get())
	{
		return LayerId;
	}

	const float Opacity = InWidgetStyle.GetColorAndOpacityTint().A * Presence;
	if (Opacity <= 0.f)
	{
		return LayerId;
	}
	using namespace knightHUDDraw;
	const FScreenLook Look = GetScreenLook();

	// 이름판 아래 모서리(사선이 꺾이는 쪽)에 맞춘다. 뒤집히면(이름판이 왼쪽으로 뻗음) 오른쪽 가장자리를 맞추고 왼쪽으로 뻗는다.
	// Side는 칸이 뻗는 방향이고, CRIT·WEAK 표시도 그쪽(바깥) 옆에 붙는다.
	const float Side = bFlipped ? -1.f : 1.f;
	const FVector2D Size = GetCounterSize();
	const float ViewHeight = AllottedGeometry.GetLocalSize().Y;
	const FVector2D Position(
		bFlipped ? PlateCorner.X - PlateGap.X - Size.X : PlateCorner.X + PlateGap.X,
		FMath::Min(PlateCorner.Y + PlateGap.Y, ViewHeight - BottomMargin - Size.Y));

	Box(OutDrawElements, LayerId + 1, AllottedGeometry, Position, Size, WithOpacity(PlateColor, PlateColor.A * Opacity));
	Scanlines(Look, OutDrawElements, LayerId + 2, AllottedGeometry, Position, Size, FrameColor, Look.ScanlineOpacity * Opacity, Now);

	const FGeometry CounterGeometry = AllottedGeometry.MakeChild(FVector2f(Size), FSlateLayoutTransform(FVector2f(Position)));
	OutDrawElements.PushClip(FSlateClippingZone(CounterGeometry));

	// 파형: 이름판 쪽 가장자리에서 새 스파이크가 생기고 칸이 뻗는 쪽으로 흘러간다.
	const float Base = Position.Y + Size.Y - 2.f;
	const float MaxHeight = Size.Y - 4.f;
	const float HeadX = Side < 0.f ? Position.X + Size.X - 2.f : Position.X + 2.f;
	for (const FSpike& Spike : Spikes)
	{
		const float Age = Now - Spike.Time;
		const float X = HeadX + Side * Age * WaveSpeed;
		if (X < Position.X - 4.f || X > Position.X + Size.X + 4.f)
		{
			continue;
		}
		const float Peak = Base - FMath::Min(Spike.Damage / WaveFullDamage, 1.f) * MaxHeight;
		const FLinearColor SpikeColor = Spike.bGuarded ? GuardedColor
			: Spike.Kind == EKind::Crit ? CritColor : Spike.Kind == EKind::Weak ? WeakColor : NormalColor;
		const float Fade = FMath::Max(0.35f, 1.f - Age / WaveLifetime);
		const TArray<FVector2f> Points = { FVector2f(X - 4.f, Base), FVector2f(X, Peak), FVector2f(X + 3.f, Base) };
		Lines(OutDrawElements, LayerId + 3, AllottedGeometry, Points, WithOpacity(SpikeColor, WaveOpacity * Fade * Opacity),
			Spike.Kind == EKind::Crit ? 2.f : 1.3f);
	}

	// 숫자: 자릿수가 굴러서 멈춘다. 아직 쓰지 않는 앞자리(값이 없으면 전부)는 어둡게 남긴다.
	{
		const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		const float Shown = GetShownValue();
		const bool bRolling = RollDuration > 0.f && Now - RollStart < RollDuration;
		const FLinearColor ValueColor = !bHasValue ? IdleDigitColor : bRolling ? NormalColor : GetValueColor();
		FSlateFontInfo Font = DigitFont;
		// 밝은 불꽃·몸 위에서도 읽히도록 어두운 테두리를 두른다.
		if (DigitShadowSize > 0)
		{
			Font.OutlineSettings.OutlineSize = DigitShadowSize;
			Font.OutlineSettings.OutlineColor = WithOpacity(DigitShadowColor, DigitShadowColor.A * Opacity);
		}
		if (bHasValue && Kind == EKind::Crit && CritOutlineSize > 0)
		{
			// 치명타 유지 동안 숫자 테두리를 강조하고, 끝나면 짧게 걷는다.
			const float OutlineAlpha = 1.f - FMath::Clamp((Now - CritHoldUntil) / CritOutlineFadeTime, 0.f, 1.f);
			if (OutlineAlpha > 0.f)
			{
				Font.OutlineSettings.OutlineSize = CritOutlineSize;
				Font.OutlineSettings.OutlineColor = WithOpacity(CritColor, 0.85f * OutlineAlpha * Opacity);
			}
		}
		const float TextHeight = Measure->GetMaxCharacterHeight(Font);
		for (int32 Index = 0; Index < DigitCount; ++Index)
		{
			const int32 Power = DigitCount - 1 - Index;
			const double Place = FMath::Pow(10.0, Power);
			const bool bLeading = Power > 0 && Shown < Place;
			// 기계식 계기처럼 맨 아래 자리만 계속 구르고, 윗자리는 아래 자리가 모두 9일 때(다음 수로 넘어가는 중)만 구른다.
			// 그래서 굴림이 끝나 Shown이 정수가 되면 모든 자리가 칸에 정확히 맞춰 멈춘다.
			const int64 Whole = FMath::FloorToInt64(Shown);
			const int64 PlaceInt = static_cast<int64>(Place);
			const int32 Digit = static_cast<int32>((Whole / PlaceInt) % 10);
			const bool bCarrying = Power == 0 || Whole % PlaceInt == PlaceInt - 1;
			const float Roll = bLeading || !bCarrying ? 0.f : Shown - static_cast<float>(Whole);
			const FLinearColor Color = WithOpacity(bLeading ? IdleDigitColor : ValueColor, Opacity);
			const float CellX = Position.X + CounterPadding.X + Index * DigitCell.X;
			const float CellY = Position.Y + CounterPadding.Y + (DigitCell.Y - TextHeight) * 0.5f;
			for (int32 Step = 0; Step < 2; ++Step)
			{
				const FText Label = FText::AsNumber((Digit + Step) % 10);
				const float Width = Measure->Measure(Label, Font).X;
				const FVector2D At(CellX + (DigitCell.X - Width) * 0.5f, CellY + (Step - Roll) * DigitCell.Y);
				ScreenText(Look, OutDrawElements, LayerId + 4, AllottedGeometry, At, Label, Font, Color);
			}
		}
	}
	OutDrawElements.PopClip();

	// 틀(네 모서리 괄호).
	const float Arm = 6.f;
	const FLinearColor Frame = WithOpacity(FrameColor, 0.8f * Opacity);
	const float L = Position.X, T = Position.Y, R = Position.X + Size.X, B = Position.Y + Size.Y;
	ScreenLines(Look, OutDrawElements, LayerId + 5, AllottedGeometry, { FVector2f(L, T + Arm), FVector2f(L, T), FVector2f(L + Arm, T) }, Frame, 1.f);
	ScreenLines(Look, OutDrawElements, LayerId + 5, AllottedGeometry, { FVector2f(R - Arm, T), FVector2f(R, T), FVector2f(R, T + Arm) }, Frame, 1.f);
	ScreenLines(Look, OutDrawElements, LayerId + 5, AllottedGeometry, { FVector2f(L, B - Arm), FVector2f(L, B), FVector2f(L + Arm, B) }, Frame, 1.f);
	ScreenLines(Look, OutDrawElements, LayerId + 5, AllottedGeometry, { FVector2f(R - Arm, B), FVector2f(R, B), FVector2f(R, B - Arm) }, Frame, 1.f);

	// 무적에 흘려진 타격: 칸이 잠깐 어두워졌다 돌아온다.
	if (NullifiedDimTime > 0.f && Now - NullifiedTime < NullifiedDimTime)
	{
		const float Dim = 1.f - (Now - NullifiedTime) / NullifiedDimTime;
		Box(OutDrawElements, LayerId + 6, AllottedGeometry, Position, Size, WithOpacity(NullifiedColor, NullifiedColor.A * Dim * Opacity));
	}

	// 치명타·약점 표시(칸 바깥쪽 옆, 세로 가운데).
	if (bHasValue && Kind != EKind::Normal)
	{
		const TSharedRef<FSlateFontMeasure> LabelMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		const FText& Tag = Kind == EKind::Crit ? CritLabel : WeakLabel;
		const FLinearColor TagColor = WithOpacity(Kind == EKind::Crit ? CritColor : WeakColor, Opacity);
		const FVector2D TagSize = LabelMeasure->Measure(Tag, LabelFont) + FVector2D(8.f, 2.f);
		const FVector2D TagPosition(Side > 0.f ? R + TagGap : L - TagGap - TagSize.X, T + (Size.Y - TagSize.Y) * 0.5f);
		const float TL = TagPosition.X, TT = TagPosition.Y, TR = TagPosition.X + TagSize.X, TB = TagPosition.Y + TagSize.Y;
		ScreenLines(Look, OutDrawElements, LayerId + 5, AllottedGeometry,
			{ FVector2f(TL, TT), FVector2f(TR, TT), FVector2f(TR, TB), FVector2f(TL, TB), FVector2f(TL, TT) }, TagColor, 1.f);
		ScreenText(Look, OutDrawElements, LayerId + 5, AllottedGeometry, TagPosition + FVector2D(4.f, 1.f), Tag, LabelFont, TagColor);
	}
	return LayerId + 7;
}

#undef LOCTEXT_NAMESPACE
