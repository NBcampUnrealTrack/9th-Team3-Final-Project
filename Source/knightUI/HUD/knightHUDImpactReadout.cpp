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

	/** 7세그먼트 비트(a 위, b 오른쪽 위, c 오른쪽 아래, d 아래, e 왼쪽 아래, f 왼쪽 위, g 가운데). */
	constexpr uint8 SegmentMasks[10] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };
	constexpr uint8 AllSegments = 0x7F;
	/** 치명타 흔들림 3단계의 가로 방향(GlitchOffset 배수). */
	constexpr float GlitchPattern[3] = { 1.f, -0.7f, 0.4f };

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
	LabelFont = Font ? FSlateFontInfo(Font, 9, TEXT("SemiBold")) : FCoreStyle::GetDefaultFontStyle(TEXT("Mono"), 9);
	LabelFont.LetterSpacing = 150;
	CaptionFont = Font ? FSlateFontInfo(Font, 8, TEXT("SemiBold")) : FCoreStyle::GetDefaultFontStyle(TEXT("Mono"), 8);
	CaptionFont.LetterSpacing = 250;
	// 하늘·몸 위에서도 읽히게 어두운 테두리를 두른다.
	CaptionFont.OutlineSettings.OutlineSize = 1;
	CaptionFont.OutlineSettings.OutlineColor = FLinearColor(0.f, 0.f, 0.f, 0.6f);
	CaptionLabel = LOCTEXT("Caption", "DAMAGE");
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

void UknightHUDImpactReadout::DrawSegments(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& Origin, uint8 Mask,
	const FLinearColor& Color, float Grow) const
{
	if (Color.A <= 0.f)
	{
		return;
	}
	const float Height = DigitCell.Y - DigitInset.Y * 2.f;
	const float Width = DigitCell.X - DigitInset.X * 2.f - SegmentSkew * Height;
	const float Mid = Height * 0.5f;
	const float Gap = SegmentGap;
	const float Half = SegmentThickness * 0.5f + Grow;
	// 기울임: 위로 갈수록 오른쪽으로 민다. 면을 곧게 만든 뒤 꼭짓점마다 적용한다.
	const auto At = [&](const FVector2f& P) { return Origin + FVector2f(P.X + (Height - P.Y) * SegmentSkew, P.Y); };
	const FSlateRenderTransform& Transform = Geometry.GetAccumulatedRenderTransform();
	const FColor Fill = Color.ToFColor(true);

	TArray<FSlateVertex> Vertices;
	TArray<SlateIndex> Indices;
	for (int32 Segment = 0; Segment < 7; ++Segment)
	{
		if (!(Mask & (1 << Segment)))
		{
			continue;
		}
		FVector2f A, B;
		switch (Segment)
		{
		case 0: A = FVector2f(Gap, 0.f); B = FVector2f(Width - Gap, 0.f); break;
		case 1: A = FVector2f(Width, Gap); B = FVector2f(Width, Mid - Gap); break;
		case 2: A = FVector2f(Width, Mid + Gap); B = FVector2f(Width, Height - Gap); break;
		case 3: A = FVector2f(Gap, Height); B = FVector2f(Width - Gap, Height); break;
		case 4: A = FVector2f(0.f, Mid + Gap); B = FVector2f(0.f, Height - Gap); break;
		case 5: A = FVector2f(0.f, Gap); B = FVector2f(0.f, Mid - Gap); break;
		default: A = FVector2f(Gap, Mid); B = FVector2f(Width - Gap, Mid); break;
		}
		// 양 끝이 뾰족한 육각형: 끝점 A·B가 꼭짓점이고, 옆면은 굵기 절반만큼 안쪽에서 시작한다.
		const FVector2f Dir = (B - A).GetSafeNormal();
		const FVector2f Normal(-Dir.Y, Dir.X);
		const FVector2f Tip0 = A - Dir * Grow;
		const FVector2f Tip1 = B + Dir * Grow;
		const FVector2f Points[6] = {
			Tip0, A + Dir * Half + Normal * Half, B - Dir * Half + Normal * Half,
			Tip1, B - Dir * Half - Normal * Half, A + Dir * Half - Normal * Half };
		const SlateIndex Base = static_cast<SlateIndex>(Vertices.Num());
		for (const FVector2f& Point : Points)
		{
			Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, At(Point), FVector2f::ZeroVector, Fill));
		}
		for (SlateIndex Corner = 1; Corner < 5; ++Corner)
		{
			Indices.Add(Base);
			Indices.Add(Base + Corner);
			Indices.Add(Base + Corner + 1);
		}
	}
	if (!Indices.IsEmpty())
	{
		FSlateDrawElement::MakeCustomVerts(Out, Layer, FSlateResourceHandle(), Vertices, Indices, nullptr, 0, 0);
	}
}

float UknightHUDImpactReadout::GetCaptionHeight() const
{
	if (CaptionLabel.IsEmpty())
	{
		return 0.f;
	}
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	return CaptionGap + Measure->GetMaxCharacterHeight(CaptionFont);
}

float UknightHUDImpactReadout::GetPlateClearance(const AActor* Target) const
{
	if (!Target || Target != ShownTarget.Get() || Presence <= 0.f || !UknightSettingsSubsystem::IsDamageReadoutEnabled(GetOwningLocalPlayer()))
	{
		return 0.f;
	}
	return Presence * (PlateGap.Y + GetCounterSize().Y + GetCaptionHeight() + ClearanceGap);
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
		FMath::Min(PlateCorner.Y + PlateGap.Y, ViewHeight - BottomMargin - Size.Y - GetCaptionHeight()));

	Box(OutDrawElements, LayerId + 1, AllottedGeometry, Position, Size, WithOpacity(PlateColor, PlateColor.A * Opacity));
	Box(OutDrawElements, LayerId + 1, AllottedGeometry, FVector2D(Position.X + 1.f, Position.Y + CounterPadding.Y), FVector2D(Size.X - 2.f, DigitCell.Y),
		WithOpacity(DigitBackColor, DigitBackColor.A * Opacity));

	const FGeometry CounterGeometry = AllottedGeometry.MakeChild(FVector2f(Size), FSlateLayoutTransform(FVector2f(Position)));
	OutDrawElements.PushClip(FSlateClippingZone(CounterGeometry));

	// 홀로그램 가로선: 촘촘한 옅은 줄 + 판을 천천히 내려가는 밝은 띠.
	{
		const FLinearColor Row = WithOpacity(ScanlineColor, ScanlineOpacity * Opacity);
		for (float Y = Position.Y + 1.f; Y < Position.Y + Size.Y; Y += FMath::Max(ScanlineSpacing, 1.f))
		{
			Lines(OutDrawElements, LayerId + 2, AllottedGeometry, { FVector2f(Position.X, Y), FVector2f(Position.X + Size.X, Y) }, Row, 1.f);
		}
		const float BandHeight = 4.f;
		const float BandY = Position.Y - BandHeight + FMath::Frac(Now / FMath::Max(SweepPeriod, 0.1f)) * (Size.Y + BandHeight);
		Box(OutDrawElements, LayerId + 2, AllottedGeometry, FVector2D(Position.X, BandY), FVector2D(Size.X, BandHeight),
			WithOpacity(ScanlineColor, SweepOpacity * Opacity));
	}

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

	// 새 값 등장 연출의 경과 시간. 치명타 유지에 막힌 타격은 RollStart를 건드리지 않아 연출이 다시 돌지 않는다.
	const float SinceEntrance = bHasValue ? Now - RollStart : 100.f;
	const bool bCritValue = bHasValue && Kind == EKind::Crit;

	// 숫자: 7세그먼트. 꺼진 세그먼트(8)는 자리마다 제자리에 깔리고, 켜진 자리만 굴러서 멈춘다.
	{
		const float Shown = GetShownValue();
		const bool bRolling = RollDuration > 0.f && Now - RollStart < RollDuration;
		const FLinearColor ValueColor = bRolling ? NormalColor : GetValueColor();
		// 점화: 새 값이 들어온 순간 밝게 번쩍였다가 빠르게 가라앉는다.
		const float IgnitionLinear = IgnitionTime > 0.f ? 1.f - FMath::Clamp(SinceEntrance / IgnitionTime, 0.f, 1.f) : 0.f;
		const float Ignition = IgnitionLinear * IgnitionLinear;
		// 치명타 흔들림: 짧은 시간을 3단계로 나눠 옆으로 튀고, 반대쪽에 잔상이 남는다.
		float GlitchX = 0.f;
		if (bCritValue && GlitchTime > 0.f && SinceEntrance >= 0.f && SinceEntrance < GlitchTime)
		{
			GlitchX = GlitchOffset * GlitchPattern[FMath::Clamp(FMath::FloorToInt(SinceEntrance / GlitchTime * 3.f), 0, 2)];
		}
		// 치명타 유지 동안 세그먼트 둘레에 빛을 두르고, 끝나면 짧게 걷는다.
		const float CritGlow = bCritValue && CritGlowSize > 0.f
			? 1.f - FMath::Clamp((Now - CritHoldUntil) / CritOutlineFadeTime, 0.f, 1.f) : 0.f;
		const FLinearColor Unlit = WithOpacity(UnlitSegmentColor, FMath::Min(1.f, UnlitSegmentColor.A * (1.f + Ignition * 1.5f)) * Opacity);
		const FLinearColor Lit = WithOpacity(FMath::Lerp(ValueColor, FLinearColor::White, Ignition * IgnitionBoost), Opacity);
		// 굴러가는 글자는 숫자 줄 안에서만 보인다. 칸 전체로 자르면 다음 글자 윗줄이 칸 아래 여백에 비친다.
		const FVector2D DigitBand(Position.X, Position.Y + CounterPadding.Y);
		OutDrawElements.PushClip(FSlateClippingZone(AllottedGeometry.MakeChild(
			FVector2f(Size.X, DigitCell.Y), FSlateLayoutTransform(FVector2f(DigitBand)))));

		for (int32 Index = 0; Index < DigitCount; ++Index)
		{
			const FVector2f Cell(Position.X + CounterPadding.X + Index * DigitCell.X + DigitInset.X, Position.Y + CounterPadding.Y + DigitInset.Y);
			DrawSegments(OutDrawElements, LayerId + 4, AllottedGeometry, Cell, AllSegments, Unlit);
			if (!bHasValue)
			{
				continue;
			}
			const int32 Power = DigitCount - 1 - Index;
			const double Place = FMath::Pow(10.0, Power);
			// 아직 쓰지 않는 앞자리는 꺼진 채로 둔다.
			if (Power > 0 && Shown < Place)
			{
				continue;
			}
			// 기계식 계기처럼 맨 아래 자리만 계속 구르고, 윗자리는 아래 자리가 모두 9일 때(다음 수로 넘어가는 중)만 구른다.
			// 그래서 굴림이 끝나 Shown이 정수가 되면 모든 자리가 칸에 정확히 맞춰 멈춘다.
			const int64 Whole = FMath::FloorToInt64(Shown);
			const int64 PlaceInt = static_cast<int64>(Place);
			const int32 Digit = static_cast<int32>((Whole / PlaceInt) % 10);
			const bool bCarrying = Power == 0 || Whole % PlaceInt == PlaceInt - 1;
			const float Roll = bCarrying ? Shown - static_cast<float>(Whole) : 0.f;
			for (int32 Step = 0; Step < (Roll > 0.f ? 2 : 1); ++Step)
			{
				const uint8 Mask = SegmentMasks[(Digit + Step) % 10];
				const FVector2f Origin(Cell.X + GlitchX, Cell.Y + (Step - Roll) * DigitCell.Y);
				// 밝은 불꽃·몸 위에서도 읽히도록 어두운 테두리를 두른다. 치명타 빛이 도는 동안에는 빛이 대신한다.
				if (CritGlow > 0.f)
				{
					DrawSegments(OutDrawElements, LayerId + 5, AllottedGeometry, Origin, Mask,
						WithOpacity(CritColor, 0.28f * CritGlow * Opacity), CritGlowSize);
				}
				else if (DigitShadowSize > 0.f)
				{
					DrawSegments(OutDrawElements, LayerId + 5, AllottedGeometry, Origin, Mask,
						WithOpacity(DigitShadowColor, DigitShadowColor.A * Opacity), DigitShadowSize);
				}
				if (Ignition > 0.f)
				{
					DrawSegments(OutDrawElements, LayerId + 5, AllottedGeometry, Origin, Mask,
						WithOpacity(ValueColor, 0.45f * Ignition * Opacity), 1.5f);
				}
				if (GlitchX != 0.f)
				{
					DrawSegments(OutDrawElements, LayerId + 5, AllottedGeometry, Origin - FVector2f(GlitchX * 2.f, 0.f), Mask,
						WithOpacity(GhostColor, FMath::Min(1.f, GhostColor.A * 2.f) * Opacity));
				}
				DrawSegments(OutDrawElements, LayerId + 6, AllottedGeometry, Origin, Mask, Lit);
			}
		}
		OutDrawElements.PopClip();
	}

	// 약점·치명타 스캔선: 밝은 선이 칸을 위에서 아래로 한 번 훑는다.
	if (bHasValue && Kind != EKind::Normal && ScanRefreshTime > 0.f && SinceEntrance >= 0.f && SinceEntrance < ScanRefreshTime)
	{
		const float Alpha = SinceEntrance / ScanRefreshTime;
		const float ScanY = Position.Y + Alpha * Size.Y;
		const FLinearColor ScanColor = bCritValue ? CritColor : WeakColor;
		Box(OutDrawElements, LayerId + 6, AllottedGeometry, FVector2D(Position.X, ScanY - 6.f), FVector2D(Size.X, 6.f),
			WithOpacity(ScanColor, 0.18f * (1.f - Alpha) * Opacity));
		Lines(OutDrawElements, LayerId + 6, AllottedGeometry, { FVector2f(Position.X, ScanY), FVector2f(Position.X + Size.X, ScanY) },
			WithOpacity(ScanColor, 0.9f * (1.f - Alpha * 0.5f) * Opacity), 1.5f);
	}
	OutDrawElements.PopClip();

	// 틀(네 모서리 괄호). 치명타가 들어오면 바깥에서 조여 들며 잠깐 치명타 색으로 밝아진다.
	const float L = Position.X, T = Position.Y, R = Position.X + Size.X, B = Position.Y + Size.Y;
	{
		const float SnapAlpha = bCritValue && BracketSnapTime > 0.f && SinceEntrance >= 0.f && SinceEntrance < BracketSnapTime
			? SinceEntrance / BracketSnapTime : 1.f;
		const float Snap = BracketSnapDistance * (1.f - EaseOut(SnapAlpha));
		const float Arm = 6.f;
		const FLinearColor Frame = WithOpacity(FMath::Lerp(FrameColor, CritColor, 1.f - SnapAlpha), 0.8f * Opacity);
		const float BL = L - Snap, BT = T - Snap, BR = R + Snap, BB = B + Snap;
		ScreenLines(Look, OutDrawElements, LayerId + 7, AllottedGeometry, { FVector2f(BL, BT + Arm), FVector2f(BL, BT), FVector2f(BL + Arm, BT) }, Frame, 1.f);
		ScreenLines(Look, OutDrawElements, LayerId + 7, AllottedGeometry, { FVector2f(BR - Arm, BT), FVector2f(BR, BT), FVector2f(BR, BT + Arm) }, Frame, 1.f);
		ScreenLines(Look, OutDrawElements, LayerId + 7, AllottedGeometry, { FVector2f(BL, BB - Arm), FVector2f(BL, BB), FVector2f(BL + Arm, BB) }, Frame, 1.f);
		ScreenLines(Look, OutDrawElements, LayerId + 7, AllottedGeometry, { FVector2f(BR - Arm, BB), FVector2f(BR, BB), FVector2f(BR, BB - Arm) }, Frame, 1.f);
	}

	// 무적에 흘려진 타격: 칸이 잠깐 어두워졌다 돌아온다.
	if (NullifiedDimTime > 0.f && Now - NullifiedTime < NullifiedDimTime)
	{
		const float Dim = 1.f - (Now - NullifiedTime) / NullifiedDimTime;
		Box(OutDrawElements, LayerId + 8, AllottedGeometry, Position, Size, WithOpacity(NullifiedColor, NullifiedColor.A * Dim * Opacity));
	}

	// 칸 아래 DAMAGE 라벨. 칸과 같은 쪽 가장자리(이름판 쪽)에 맞춘다.
	if (!CaptionLabel.IsEmpty())
	{
		const TSharedRef<FSlateFontMeasure> CaptionMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		const float CaptionWidth = CaptionMeasure->Measure(CaptionLabel, CaptionFont).X;
		const FVector2D CaptionPosition(Side > 0.f ? L + 1.f : R - 1.f - CaptionWidth, B + CaptionGap);
		ScreenText(Look, OutDrawElements, LayerId + 7, AllottedGeometry, CaptionPosition, CaptionLabel, CaptionFont, WithOpacity(CaptionColor, CaptionColor.A * Opacity));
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
		ScreenLines(Look, OutDrawElements, LayerId + 7, AllottedGeometry,
			{ FVector2f(TL, TT), FVector2f(TR, TT), FVector2f(TR, TB), FVector2f(TL, TB), FVector2f(TL, TT) }, TagColor, 1.f);
		ScreenText(Look, OutDrawElements, LayerId + 7, AllottedGeometry, TagPosition + FVector2D(4.f, 1.f), Tag, LabelFont, TagColor);
	}
	return LayerId + 9;
}

#undef LOCTEXT_NAMESPACE
