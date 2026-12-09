#include "HUD/knightHUDAuraContamination.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "HUD/knightHUDFrameStatus.h"
#include "knightCharacter.h"

void UknightHUDAuraContamination::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::Collapsed);
	if (IsDesignTime())
	{
		return;
	}
	// 게이지는 0.5초마다 바뀌지만 깜빡임·옅어짐은 프레임마다 그린다. 실제 시간으로 돈다(분노 시간 배율·슬로 모션과 무관).
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float DeltaTime) { return Tick(DeltaTime); }));
}

void UknightHUDAuraContamination::NativeDestruct()
{
	if (Ticker.IsValid())
	{
		FTSTicker::RemoveTicker(Ticker);
		Ticker.Reset();
	}
	Super::NativeDestruct();
}

bool UknightHUDAuraContamination::Tick(float DeltaTime)
{
	DeltaTime = FMath::Min(DeltaTime, 0.05f);
	const AknightCharacter* const Knight = Cast<AknightCharacter>(GetOwningPlayerPawn());
	Ratio = Knight ? Knight->GetAuraContamination() : 0.f;
	bInside = Knight && Knight->IsInsideContaminatingAura();
	bDamaging = Knight && Knight->IsAuraContaminationDamaging();

	const bool bWanted = Ratio > 0.f || bInside;
	if (bWanted)
	{
		if (!bShown)
		{
			bShown = true;
			ShownTime = 0.f;
			SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		Fade = 1.f;
	}
	else if (bShown)
	{
		Fade = FadeOutTime > 0.f ? FMath::Max(0.f, Fade - DeltaTime / FadeOutTime) : 0.f;
		if (Fade <= 0.f)
		{
			bShown = false;
			SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	if (bShown)
	{
		ShownTime += DeltaTime;
	}
	return true;
}

knightHUDDraw::FScreenLook UknightHUDAuraContamination::GetScreenLook() const
{
	knightHUDDraw::FScreenLook Look;
	Look.GhostColor = GhostColor;
	Look.GhostOffset = GhostOffset;
	return Look;
}

UknightHUDFrameStatus* UknightHUDAuraContamination::FindFrameStatus() const
{
	if (FrameStatus.IsValid())
	{
		return FrameStatus.Get();
	}
	// 같은 HUD 레이아웃 안에서 찾는다. 다른 HUD 위젯 안에 들어 있어도 찾도록 한 단계씩 내려간다.
	TArray<const UUserWidget*> Pending;
	if (const UUserWidget* const Layout = GetTypedOuter<UUserWidget>())
	{
		Pending.Add(Layout);
	}
	for (int32 Index = 0; Index < Pending.Num() && !FrameStatus.IsValid(); ++Index)
	{
		if (!Pending[Index]->WidgetTree)
		{
			continue;
		}
		Pending[Index]->WidgetTree->ForEachWidget([this, &Pending](UWidget* Widget)
		{
			if (UknightHUDFrameStatus* const Found = Cast<UknightHUDFrameStatus>(Widget))
			{
				FrameStatus = Found;
			}
			else if (const UUserWidget* const Child = Cast<UUserWidget>(Widget); Child && Child != this)
			{
				Pending.Add(Child);
			}
		});
	}
	return FrameStatus.Get();
}

FVector2f UknightHUDAuraContamination::GetRingCenter(const FGeometry& AllottedGeometry) const
{
	if (const UknightHUDFrameStatus* const Frame = FindFrameStatus(); Frame && Frame->IsVisible())
	{
		// 패널 괄호는 패널 영역보다 4px 바깥에 그려진다(UknightHUDFrameStatus::NativePaint의 BoxOrigin).
		// 캐시된 지오메트리는 데스크톱 좌표, 그리는 중의 AllottedGeometry는 창 좌표라 섞으면 창 위치만큼 어긋난다. 둘 다 캐시된 것으로 바꾼다.
		const FGeometry& FrameGeometry = Frame->GetCachedGeometry();
		const FGeometry& MyGeometry = GetCachedGeometry();
		const FVector2D FrameSize = FrameGeometry.GetLocalSize();
		if (FrameSize.X > 1.0 && FrameSize.Y > 1.0 && MyGeometry.GetLocalSize().X > 1.0)
		{
			const FVector2D Corner = MyGeometry.AbsoluteToLocal(FrameGeometry.LocalToAbsolute(FVector2D(FrameSize.X + 4.0, -4.0)));
			return FVector2f(Corner + FrameCornerOffset);
		}
	}
	return FVector2f(FVector2D(AllottedGeometry.GetLocalSize()) * 0.5 + PanelOffset);
}

int32 UknightHUDAuraContamination::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	LayerId = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	const float Envelope = knightHUDDraw::BootFlicker(ShownTime, BootFlickerTime) * Fade * InWidgetStyle.GetColorAndOpacityTint().A;
	if (!bShown || Envelope <= 0.f)
	{
		return LayerId;
	}
	using namespace knightHUDDraw;
	const FScreenLook Look = GetScreenLook();
	const int32 Back = LayerId + 1;
	const int32 Front = LayerId + 2;
	const float Opacity = BaseOpacity * Envelope;

	// 가득 찬 동안 검보라로 깜빡이고, 밖에서 빠지는 동안은 식은 색이다.
	const bool bBlinkDim = bDamaging && FMath::Frac(ShownTime * BlinkRate) >= 0.5f;
	const FLinearColor StateColor = bDamaging ? DamagingColor : (bInside ? FillingColor : DrainingColor);
	const FLinearColor Lit = WithOpacity(StateColor, Opacity * (bBlinkDim ? 0.45f : 1.f));

	const FVector2f RingCenter = GetRingCenter(AllottedGeometry);
	const auto MakeArc = [&RingCenter](float Radius, float Start, float End, int32 Steps)
	{
		TArray<FVector2f> Points;
		for (int32 Step = 0; Step <= Steps; ++Step)
		{
			const float Angle = FMath::Lerp(Start, End, static_cast<float>(Step) / Steps);
			Points.Add(RingCenter + FVector2f(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius);
		}
		return Points;
	};

	// 바탕: 판 없이 링 뒤에만 옅은 원형 그림자(밝은 바닥에서 링이 묻히지 않게). 굵은 선으로 채우면 이음매가 바퀴살처럼 보여
	// 모서리 반지름이 한 변의 절반인 둥근 상자(원)로 그린다.
	const float ShadeRadius = RingRadius * ShadeRadiusScale;
	const FSlateRoundedBoxBrush ShadeBrush(FLinearColor::White, ShadeRadius);
	FSlateDrawElement::MakeBox(OutDrawElements, Back, AllottedGeometry.ToPaintGeometry(FVector2f(2.f * ShadeRadius),
		FSlateLayoutTransform(RingCenter - FVector2f(ShadeRadius))), &ShadeBrush, ESlateDrawEffect::None, WithOpacity(ShadeColor, ShadeColor.A * Envelope));

	// 위아래 원호 괄호(락온 표시와 같은 선 말투)와 위쪽 짧은 경고 점선 호.
	const FLinearColor Frame = WithOpacity(FrameColor, FrameColor.A * Envelope);
	const float BracketRadius = RingRadius * BracketRadiusScale;
	ScreenLines(Look, OutDrawElements, Front, AllottedGeometry, MakeArc(BracketRadius, -0.78f * PI, -0.22f * PI, 12), Frame, 1.3f);
	ScreenLines(Look, OutDrawElements, Front, AllottedGeometry, MakeArc(BracketRadius, 0.22f * PI, 0.78f * PI, 12), Frame, 1.3f);
	const FLinearColor Hazard = WithOpacity(HazardColor, HazardColor.A * Envelope);
	constexpr int32 HazardDashes = 5;
	const float HazardStart = -0.62f * PI;
	const float HazardStep = 0.24f * PI / (2 * HazardDashes - 1);
	for (int32 Dash = 0; Dash < HazardDashes; ++Dash)
	{
		const float Start = HazardStart + 2 * Dash * HazardStep;
		Lines(OutDrawElements, Front, AllottedGeometry, MakeArc(BracketRadius + 3.5f, Start, Start + HazardStep, 2), Hazard, 2.f);
	}

	// 세그먼트 링: 12시부터 시계 방향으로 한 칸씩 찬다(한 칸 = 오라 판정 한 번).
	const int32 Count = FMath::Max(Segments, 1);
	const int32 LitCount = FMath::Clamp(FMath::FloorToInt(Ratio * Count + 0.001f), 0, Count);
	const FLinearColor Empty = WithOpacity(EmptySegmentColor, EmptySegmentColor.A * Envelope);
	const float Slice = 2.f * PI / Count;
	const float Gap = Slice * 0.16f;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const float Start = -0.5f * PI + Index * Slice + Gap;
		const TArray<FVector2f> Arc = MakeArc(RingRadius, Start, Start + Slice - 2.f * Gap, 5);
		if (Index < LitCount)
		{
			ScreenLines(Look, OutDrawElements, Front, AllottedGeometry, Arc, Lit, RingThickness);
		}
		else
		{
			Lines(OutDrawElements, Front, AllottedGeometry, Arc, Empty, RingThickness);
		}
	}

	// 가운데 경고 삼각형과 느낌표.
	const float Icon = RingRadius * 0.48f;
	const FVector2f Top(RingCenter.X, RingCenter.Y - Icon);
	const FVector2f Left(RingCenter.X - Icon * 0.95f, RingCenter.Y + Icon * 0.7f);
	const FVector2f Right(RingCenter.X + Icon * 0.95f, RingCenter.Y + Icon * 0.7f);
	ScreenLines(Look, OutDrawElements, Front, AllottedGeometry, { Top, Right, Left, Top }, Lit, 1.5f);
	Lines(OutDrawElements, Front, AllottedGeometry, { FVector2f(RingCenter.X, RingCenter.Y - Icon * 0.45f), FVector2f(RingCenter.X, RingCenter.Y + Icon * 0.2f) }, Lit, 1.5f);
	Lines(OutDrawElements, Front, AllottedGeometry, { FVector2f(RingCenter.X, RingCenter.Y + Icon * 0.38f), FVector2f(RingCenter.X, RingCenter.Y + Icon * 0.5f) }, Lit, 1.5f);
	return Front;
}
