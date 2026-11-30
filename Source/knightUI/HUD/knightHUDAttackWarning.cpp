#include "HUD/knightHUDAttackWarning.h"
#include "knightUI.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Camera/PlayerCameraManager.h"
#include "Combat/knightAttackWarningSubsystem.h"
#include "Engine/Font.h"
#include "Engine/World.h"
#include "Fonts/FontMeasure.h"
#include "Settings/knightSettingsSubsystem.h"
#include "HUD/knightHUDScreenDraw.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Components/AudioComponent.h"
#include "Styling/CoreStyle.h"
#include "UObject/ConstructorHelpers.h"

#define LOCTEXT_NAMESPACE "knightHUDAttackWarning"

UknightHUDAttackWarning::UknightHUDAttackWarning(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 일본어·중국어에서도 두부 문자(□)가 나오지 않도록 Sub-Font가 연결된 프로젝트 폰트를 쓴다.
	static ConstructorHelpers::FObjectFinder<UFont> PlexFont(TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR"));
	const auto MakeFont = [](UFont* Font, const FName Typeface, int32 Size, int32 LetterSpacing)
	{
		FSlateFontInfo Info = Font
			? FSlateFontInfo(Font, Size, Typeface)
			: FCoreStyle::GetDefaultFontStyle(Typeface, Size);
		Info.LetterSpacing = LetterSpacing;
		return Info;
	};
	UFont* const ResolvedFont = PlexFont.Succeeded() ? PlexFont.Object : nullptr;
	LabelFont = MakeFont(ResolvedFont, TEXT("SemiBold"), 11, 200);
	SubLabelFont = MakeFont(ResolvedFont, TEXT("Regular"), 9, 150);
	WarningLabel = LOCTEXT("Warning", "! WARNING");
	SubLabel = LOCTEXT("NoParry", "NO PARRY");
}

void UknightHUDAttackWarning::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UknightHUDAttackWarning::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	const UWorld* const World = GetWorld();
	const UknightAttackWarningSubsystem* const Warnings = World ? World->GetSubsystem<UknightAttackWarningSubsystem>() : nullptr;
	if (!Warnings)
	{
		return;
	}
	TSet<int32> Active;
	for (const FknightActiveAttackWarning& Warning : Warnings->GetWarnings())
	{
		Active.Add(Warning.Id);
		if (SeenWarnings.Contains(Warning.Id))
		{
			continue;
		}
		if (Warning.bRollOnly && (RollWarningSound3 || RollWarningSound4))
		{
			StartRollCue(Warning);
		}
		else if (WarningSound)
		{
			UGameplayStatics::PlaySound2D(this, WarningSound);
		}
	}
	TickRollCues(InDeltaTime, Active);
	SeenWarnings = MoveTemp(Active);
}

void UknightHUDAttackWarning::StartRollCue(const FknightActiveAttackWarning& Warning)
{
	// 마지막 삑이 판정 RollCueLead초 전에 울리게 한다. 4번을 다 셀 시간이 있으면 4번, 아니면 3번.
	const float CueTime = Warning.GetRemaining() - RollCueLead;
	const bool bUseFour = RollWarningSound4 && (!RollWarningSound3 || CueTime >= RollLastBeepTime4);
	FRollCue Cue;
	Cue.WarningId = Warning.Id;
	Cue.Sound = bUseFour ? RollWarningSound4 : RollWarningSound3;
	const float LastBeep = bUseFour ? RollLastBeepTime4 : RollLastBeepTime3;
	// 시간이 모자라면 앞 삑을 건너뛰고 재생한다(마지막 삑보다 뒤로는 건너뛰지 않는다).
	Cue.Delay = FMath::Max(CueTime - LastBeep, 0.f);
	Cue.StartTime = FMath::Clamp(LastBeep - CueTime, 0.f, LastBeep);
	Cue.TimeToHit = Warning.GetRemaining();
	// 같은 프레임의 TickRollCues가 바로 이어서 대기 시간을 세고, 기다릴 필요가 없으면 곧바로 재생한다.
	RollCues.Add(Cue);
}

void UknightHUDAttackWarning::TickRollCues(float DeltaTime, const TSet<int32>& Active)
{
	for (int32 Index = RollCues.Num() - 1; Index >= 0; --Index)
	{
		FRollCue& Cue = RollCues[Index];
		Cue.TimeToHit -= DeltaTime;
		if (!Active.Contains(Cue.WarningId))
		{
			// 판정보다 일찍 예고가 사라졌으면 공격이 끊긴 것이다. 남은 삑을 멈춘다. 판정 시각에 끝났으면 마지막 삑 꼬리를 그대로 둔다.
			UAudioComponent* const Audio = Cue.Audio.Get();
			if (Audio && Cue.TimeToHit > 0.1f)
			{
				Audio->Stop();
			}
			RollCues.RemoveAtSwap(Index);
			continue;
		}
		Cue.Delay -= DeltaTime;
		if (Cue.Delay <= 0.f && Cue.Sound)
		{
			Cue.Audio = UGameplayStatics::SpawnSound2D(this, Cue.Sound, 1.f, 1.f, Cue.StartTime);
			UE_LOG(LogknightUI, Verbose, TEXT("Roll warning %d: %s from %.2fs, %.2fs before the hit."), Cue.WarningId, *GetNameSafe(Cue.Sound), Cue.StartTime,
				Cue.TimeToHit);
			Cue.Sound = nullptr;
		}
	}
}

void UknightHUDAttackWarning::CollectMarkers(const FVector2D& Size, TArray<FMarker>& OutMarkers) const
{
	APlayerController* const PC = GetOwningPlayer();
	const UWorld* const World = GetWorld();
	const UknightAttackWarningSubsystem* const Warnings = World ? World->GetSubsystem<UknightAttackWarningSubsystem>() : nullptr;
	if (!PC || !PC->PlayerCameraManager || !Warnings)
	{
		return;
	}
	const FVector CameraLocation = PC->PlayerCameraManager->GetCameraLocation();
	const FRotator CameraRotation = PC->PlayerCameraManager->GetCameraRotation();
	// 픽셀을 슬레이트 단위로 바꿔 1080p 기준 값이 어느 해상도에서나 같게 보이게 한다.
	const float Scale = FMath::Max(UWidgetLayoutLibrary::GetViewportScale(this), KINDA_SMALL_NUMBER);
	for (const FknightActiveAttackWarning& Warning : Warnings->GetWarnings())
	{
		FMarker& Marker = OutMarkers.AddDefaulted_GetRef();
		Marker.bParryable = Warning.bParryable;
		Marker.Elapsed = Warning.Elapsed;
		Marker.Remaining = Warning.GetRemaining();

		const FVector World3D = Warning.GetLocation();
		const FVector Local = CameraRotation.UnrotateVector(World3D - CameraLocation);
		FVector2D Pixels;
		if (Local.X > 0.f && UGameplayStatics::ProjectWorldToScreen(PC, World3D, Pixels, true))
		{
			Marker.Position = Pixels / Scale;
			Marker.bOnScreen = Marker.Position.X >= 0.f && Marker.Position.Y >= 0.f && Marker.Position.X <= Size.X && Marker.Position.Y <= Size.Y;
		}
		if (!Marker.bOnScreen)
		{
			// 카메라 기준 오른쪽(Y)과 위(Z)로 방향을 잡는다. 뒤에 있어도 옆으로 돌아야 할 쪽을 가리킨다.
			FVector2D Direction(Local.Y, -Local.Z);
			if (!Direction.Normalize())
			{
				Direction = FVector2D(0.f, 1.f);
			}
			Marker.OffscreenDirection = Direction;
		}
	}
}

knightHUDDraw::FScreenLook UknightHUDAttackWarning::GetScreenLook() const
{
	knightHUDDraw::FScreenLook Look;
	Look.GhostColor = GhostColor;
	Look.GhostOffset = GhostOffset;
	Look.ScanlineSpacing = ScanlineSpacing;
	Look.ScanlineOpacity = ScanlineOpacity;
	Look.SweepPeriod = SweepPeriod;
	return Look;
}

float UknightHUDAttackWarning::GetOpacity(const FMarker& Marker) const
{
	const float Intro = knightHUDDraw::EaseOut(Marker.Elapsed / BoxInTime) * BaseOpacity;
	if (Marker.Elapsed < BootFlickerTime)
	{
		// 신호가 잡히듯 프레임 단위로 들쭉날쭉 켜진다.
		return Intro * knightHUDDraw::BootFlicker(Marker.Elapsed, BootFlickerTime);
	}
	if (Marker.Remaining <= FinalPhaseTime)
	{
		const bool bBright = FMath::Frac(Marker.Elapsed * FinalBlinkRate) < 0.5f;
		return Intro * (bBright ? 1.f : FinalBlinkMinOpacity);
	}
	return Intro * (0.85f + 0.15f * FMath::Sin(Marker.Elapsed * 8.f));
}

void UknightHUDAttackWarning::ScreenLines(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const TArray<FVector2f>& Points,
	const FLinearColor& Color, float Thickness) const
{
	knightHUDDraw::ScreenLines(GetScreenLook(), Out, Layer, Geometry, Points, Color, Thickness);
}

void UknightHUDAttackWarning::ScreenText(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2D& Position, const FText& Label,
	const FSlateFontInfo& Font, const FLinearColor& Color) const
{
	knightHUDDraw::ScreenText(GetScreenLook(), Out, Layer, Geometry, Position, Label, Font, Color);
}

void UknightHUDAttackWarning::PaintScanlines(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2D& Position, const FVector2D& Extent,
	float Opacity, float Time) const
{
	knightHUDDraw::Scanlines(GetScreenLook(), Out, Layer, Geometry, Position, Extent, WarningColor, Opacity, Time);
}

int32 UknightHUDAttackWarning::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	LayerId = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	const FVector2D Size = FVector2D(AllottedGeometry.GetLocalSize());
	TArray<FMarker> Markers;
	CollectMarkers(Size, Markers);
	const float Tint = InWidgetStyle.GetColorAndOpacityTint().A;
	for (const FMarker& Marker : Markers)
	{
		const float Opacity = GetOpacity(Marker) * Tint;
		if (Marker.bOnScreen)
		{
			PaintBracket(Marker, AllottedGeometry, OutDrawElements, LayerId + 1, Opacity, Size);
		}
		else
		{
			PaintEdge(Marker, AllottedGeometry, OutDrawElements, LayerId + 1, Opacity, Size);
		}
	}
	return LayerId + 2;
}

void UknightHUDAttackWarning::PaintBracket(const FMarker& Marker, const FGeometry& Geometry, FSlateWindowElementList& Out, int32 Layer, float Opacity,
	const FVector2D& Size) const
{
	const FLinearColor Color = knightHUDDraw::WithOpacity(WarningColor, Opacity);
	const float Intro = knightHUDDraw::EaseOut(Marker.Elapsed / BoxInTime);
	const bool bFinal = Marker.Remaining <= FinalPhaseTime;
	const float Half = BoxSize * 0.5f * FMath::Lerp(BoxStartScale, 1.f, Intro) * (bFinal ? FinalBoxScale : 1.f);
	const FVector2f C(Marker.Position);
	const float Corner = FMath::Min(CornerLength, Half);

	// 모서리 브래킷 네 개.
	for (const FVector2f Sign : { FVector2f(-1.f, -1.f), FVector2f(1.f, -1.f), FVector2f(-1.f, 1.f), FVector2f(1.f, 1.f) })
	{
		const FVector2f Tip = C + Sign * Half;
		ScreenLines(Out, Layer, Geometry, { Tip - FVector2f(0.f, Sign.Y * Corner), Tip, Tip - FVector2f(Sign.X * Corner, 0.f) }, Color, LineThickness);
	}
	// 가운데 점.
	knightHUDDraw::Box(Out, Layer, Geometry, FVector2D(C) - FVector2D(1.5f), FVector2D(3.f), Color);

	// 태그는 브래킷이 다 좁혀진 뒤에 뻗어 나온다.
	const float TagAlpha = knightHUDDraw::EaseOut((Marker.Elapsed - BoxInTime * 0.6f) / BoxInTime);
	if (TagAlpha <= 0.f)
	{
		return;
	}
	const float Side = C.X > Size.X * FlipScreenFraction ? -1.f : 1.f;
	const FVector2f Start = C + FVector2f(Side * Half, -Half);
	const FVector2f Elbow = Start + FVector2f(Side * LeaderLength.X, -LeaderLength.X) * TagAlpha;
	const FVector2f End = Elbow + FVector2f(Side * LeaderLength.Y, 0.f) * TagAlpha;
	const FLinearColor TagColor = knightHUDDraw::WithOpacity(WarningColor, Opacity * TagAlpha);
	ScreenLines(Out, Layer, Geometry, { Start, Elbow, End }, TagColor, 1.f);

	const float Scale = UknightSettingsSubsystem::GetCombatGuideScale(GetOwningLocalPlayer());
	FSlateFontInfo Title = LabelFont;
	FSlateFontInfo Body = SubLabelFont;
	Title.Size = FMath::RoundToInt(Title.Size * Scale);
	Body.Size = FMath::RoundToInt(Body.Size * Scale);
	const auto Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const FVector2D TextSize = Measure->Measure(WarningLabel, Title);
	const FVector2D PlateSize = TagSize.ComponentMax(TextSize + FVector2D(16., 4.));
	const FText Caption = Marker.bParryable ? LOCTEXT("Parry", "PARRY") : SubLabel;
	const FVector2D CaptionSize = Measure->Measure(Caption, Body);
	const FVector2D TagPosition(
		FMath::Clamp(double(Side > 0.f ? End.X : End.X - PlateSize.X), 8., FMath::Max(8., Size.X - FMath::Max(PlateSize.X, CaptionSize.X) - 8.)),
		FMath::Clamp(double(End.Y - PlateSize.Y * .5), 8., FMath::Max(8., Size.Y - PlateSize.Y - CaptionSize.Y - 20.)));
	knightHUDDraw::Box(Out, Layer, Geometry, TagPosition, PlateSize, knightHUDDraw::WithOpacity(PlateColor, Opacity * TagAlpha));
	PaintScanlines(Out, Layer, Geometry, TagPosition, PlateSize, Opacity * TagAlpha, Marker.Elapsed);
	const FVector2f TL(TagPosition);
	const FVector2f BR = TL + FVector2f(PlateSize);
	ScreenLines(Out, Layer, Geometry, { TL, FVector2f(BR.X, TL.Y), BR, FVector2f(TL.X, BR.Y), TL }, TagColor, 1.f);
	// 테두리는 비쳐도 글자는 밝은 배경에서도 읽혀야 하므로 BaseOpacity를 빼고 그린다.
	const float TextOpacity = FMath::Min(1.f, Opacity / FMath::Max(BaseOpacity, KINDA_SMALL_NUMBER)) * TagAlpha;
	ScreenText(Out, Layer + 1, Geometry, TagPosition + FVector2D(8.f, 2.f), WarningLabel, Title, knightHUDDraw::WithOpacity(WarningColor, TextOpacity));

	// 경고 줄무늬와 패링 가능 여부.
	const float StripeY = BR.Y + 4.f;
	for (float X = TL.X; X + 6.f <= BR.X; X += 10.f)
	{
		ScreenLines(Out, Layer, Geometry, { FVector2f(X, StripeY + 5.f), FVector2f(X + 5.f, StripeY) }, TagColor, 1.5f);
	}
	ScreenText(Out, Layer + 1, Geometry, FVector2D(TL.X, StripeY + 8.f), Caption, Body, knightHUDDraw::WithOpacity(SubLabelColor, TextOpacity));
}

void UknightHUDAttackWarning::PaintEdge(const FMarker& Marker, const FGeometry& Geometry, FSlateWindowElementList& Out, int32 Layer, float Opacity,
	const FVector2D& Size) const
{
	const FLinearColor Color = knightHUDDraw::WithOpacity(WarningColor, Opacity);
	const FVector2D Center = Size * 0.5f;
	const FVector2D Reach = (Center - EdgeMargin).ComponentMax(FVector2D(1.f));
	const FVector2D D = Marker.OffscreenDirection;
	// 안쪽 사각형의 가장자리와 만나는 점.
	const float T = FMath::Min(FMath::Abs(D.X) > KINDA_SMALL_NUMBER ? Reach.X / FMath::Abs(D.X) : UE_BIG_NUMBER,
		FMath::Abs(D.Y) > KINDA_SMALL_NUMBER ? Reach.Y / FMath::Abs(D.Y) : UE_BIG_NUMBER);
	const FVector2f P(Center + D * T);
	const FVector2f Forward(D);
	const FVector2f Right(-Forward.Y, Forward.X);

	// 바깥을 가리키는 겹화살표.
	const float Arrow = 14.f;
	for (const float Back : { 0.f, Arrow })
	{
		const FVector2f Tip = P + Forward * (Arrow - Back);
		ScreenLines(Out, Layer, Geometry, { Tip - Forward * Arrow + Right * Arrow, Tip, Tip - Forward * Arrow - Right * Arrow }, Color, 2.f);
	}
	// 글자는 화살표 안쪽(화면 중심 쪽)에 화살표와 겹치지 않게 둔다.
	const FText Label = LOCTEXT("EdgeWarning", "WARNING");
	FSlateFontInfo Font = SubLabelFont;
	Font.Size = FMath::RoundToInt(Font.Size * UknightSettingsSubsystem::GetCombatGuideScale(GetOwningLocalPlayer()));
	const FVector2D TextSize = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Label, Font);
	const FVector2D TextCenter = FVector2D(P) - D * (Arrow * 2.f + 8.f + FMath::Abs(D.X) * TextSize.X * 0.5f + FMath::Abs(D.Y) * TextSize.Y * 0.5f);
	ScreenText(Out, Layer + 1, Geometry, TextCenter - TextSize * 0.5f, Label, Font, Color);

	// 그쪽 화면 가장자리에 옅은 띠.
	const FLinearColor Band = knightHUDDraw::WithOpacity(WarningColor, Opacity * 0.35f);
	const float Thickness = 8.f;
	if (FMath::Abs(D.X) * Reach.Y >= FMath::Abs(D.Y) * Reach.X)
	{
		knightHUDDraw::Box(Out, Layer, Geometry, FVector2D(D.X > 0.f ? Size.X - Thickness : 0.f, 0.f), FVector2D(Thickness, Size.Y), Band);
	}
	else
	{
		knightHUDDraw::Box(Out, Layer, Geometry, FVector2D(0.f, D.Y > 0.f ? Size.Y - Thickness : 0.f), FVector2D(Size.X, Thickness), Band);
	}
}

#undef LOCTEXT_NAMESPACE
