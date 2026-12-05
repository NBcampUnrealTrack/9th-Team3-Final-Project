#include "Screens/knightTutorialDefeatScreen.h"

#include "Components/BackgroundBlur.h"
#include "Engine/World.h"
#include "HUD/knightHUDScreenDraw.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Tutorial/KnightTutorialGameMode.h"
#include "Widgets/knightButtonBase.h"
#include "knightUI.h"

namespace
{
	/** 보고 패널이 그려지기 시작하는 시각과 외곽선이 한 바퀴 도는 시간(초). 레이드 결과창과 같은 박자. */
	constexpr float DefeatReportStart = 0.16f;
	constexpr float DefeatTraceDuration = 0.22f;
}

UknightTutorialDefeatScreen::UknightTutorialDefeatScreen(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InputMode = EknightWidgetInputMode::Menu;
}

void UknightTutorialDefeatScreen::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	Btn_Restart->OnClicked().AddUObject(this, &ThisClass::ChooseRestart);
	Btn_Lobby->OnClicked().AddUObject(this, &ThisClass::ChooseLobby);
}

void UknightTutorialDefeatScreen::NativeOnActivated()
{
	Super::NativeOnActivated();
	bChosen = false;
	Elapsed = 0.f;
	OpenedAt = FPlatformTime::Seconds();
	ApplyMotion();
	if (OpenSound) UGameplayStatics::PlaySound2D(this, OpenSound);
	StopTicker();
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::TickMotion));
	RequestRefreshFocus();
}

void UknightTutorialDefeatScreen::NativeOnDeactivated()
{
	StopTicker();
	Super::NativeOnDeactivated();
}

void UknightTutorialDefeatScreen::NativeDestruct()
{
	StopTicker();
	Super::NativeDestruct();
}

UWidget* UknightTutorialDefeatScreen::NativeGetDesiredFocusTarget() const
{
	return Btn_Restart.Get();
}

FReply UknightTutorialDefeatScreen::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	// 멈춘 게임 위의 창이다. Esc가 컨트롤러까지 가면 일시정지 메뉴가 열리려 한다.
	if (InKeyEvent.GetKey() == EKeys::Escape) return FReply::Handled();
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

void UknightTutorialDefeatScreen::ChooseRestart()
{
	if (bChosen) return;
	auto* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>() : nullptr;
	if (!Mode || !Mode->IsDefeatPending()) return;
	bChosen = true;
	Mode->RestartAfterDefeat();
}

void UknightTutorialDefeatScreen::ChooseLobby()
{
	if (bChosen) return;
	auto* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>() : nullptr;
	UE_LOG(LogknightUI, Log, TEXT("%s: lobby chosen (mode=%d, pending=%d)."), *GetName(), Mode != nullptr, Mode && Mode->IsDefeatPending());
	if (!Mode || !Mode->IsDefeatPending()) return;
	bChosen = true;
	// 이동이 거절되면(저장 중 등) 창을 그대로 두고 다시 고를 수 있게 한다.
	if (!Mode->ReturnToLobbyAfterDefeat()) bChosen = false;
}

bool UknightTutorialDefeatScreen::TickMotion(float)
{
	Elapsed = static_cast<float>(FPlatformTime::Seconds() - OpenedAt);
	ApplyMotion();
	Invalidate(EInvalidateWidgetReason::Paint);
	if (Elapsed >= FMath::Max(FadeDuration, DefeatReportStart + DefeatTraceDuration + 0.4f))
	{
		Ticker.Reset();
		return false;
	}
	return true;
}

void UknightTutorialDefeatScreen::ApplyMotion()
{
	const float Fade = knightHUDDraw::EaseOut(Elapsed / FadeDuration);
	if (Img_Dim) Img_Dim->SetRenderOpacity(Fade);
	if (Blur_Background) Blur_Background->SetBlurStrength(BlurStrength * Fade);
	if (Report) Report->SetRenderOpacity(knightHUDDraw::EaseOut((Elapsed - DefeatReportStart) / 0.25f));
}

int32 UknightTutorialDefeatScreen::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	const float ReportTime = Elapsed - DefeatReportStart;
	if (!Report || ReportTime <= 0.f) return Layer;

	// 레이드 결과창과 같은 외곽선 연출: 왼쪽 위에서 시계 방향으로 한 바퀴 그린 뒤 옅게 남고, 모서리 브래킷이 나타난다.
	const FGeometry& ReportGeometry = Report->GetPaintSpaceGeometry();
	const FVector2D TL = AllottedGeometry.AbsoluteToLocal(ReportGeometry.GetAbsolutePosition());
	const FVector2D FullSize = AllottedGeometry.AbsoluteToLocal(ReportGeometry.GetAbsolutePosition() + ReportGeometry.GetAbsoluteSize()) - TL;
	if (FullSize.X <= 1.f || FullSize.Y <= 1.f) return Layer;
	const float Trace = knightHUDDraw::EaseOut(ReportTime / DefeatTraceDuration);
	const float LineOpacity = FMath::Lerp(0.9f, 0.3f, FMath::Clamp((ReportTime - DefeatTraceDuration) / 0.30f, 0.f, 1.f));
	const FVector2D BR = TL + FullSize;
	const FVector2D Corners[] = { TL, FVector2D(BR.X, TL.Y), BR, FVector2D(TL.X, BR.Y), TL };
	float Remaining = 2.f * (FullSize.X + FullSize.Y) * Trace;
	TArray<FVector2f> Outline = { FVector2f(TL) };
	for (int32 Edge = 0; Edge < 4 && Remaining > 0.f; ++Edge)
	{
		const FVector2D From = Corners[Edge];
		const FVector2D To = Corners[Edge + 1];
		const float Length = (To - From).Size();
		const float Step = FMath::Min(Remaining, Length);
		Outline.Add(FVector2f(From + (To - From) * (Step / Length)));
		Remaining -= Step;
	}
	knightHUDDraw::Lines(OutDrawElements, Layer + 1, AllottedGeometry, Outline, knightHUDDraw::WithOpacity(AccentColor, LineOpacity), 1.f);

	const float BracketOpacity = knightHUDDraw::EaseOut((ReportTime - DefeatTraceDuration * 0.8f) / 0.2f);
	if (BracketOpacity > 0.f)
	{
		const FLinearColor Accent = knightHUDDraw::WithOpacity(AccentColor, BracketOpacity);
		const float Arm = 24.f;
		const FVector2D Mid = TL + FullSize * 0.5;
		for (const FVector2D& Corner : { TL, FVector2D(BR.X, TL.Y), BR, FVector2D(TL.X, BR.Y) })
		{
			const float SX = Corner.X < Mid.X ? 1.f : -1.f;
			const float SY = Corner.Y < Mid.Y ? 1.f : -1.f;
			knightHUDDraw::Lines(OutDrawElements, Layer + 2, AllottedGeometry,
				{ FVector2f(Corner.X + SX * Arm, Corner.Y), FVector2f(Corner.X, Corner.Y), FVector2f(Corner.X, Corner.Y + SY * Arm) }, Accent, 2.f);
		}
	}
	return Layer + 3;
}

void UknightTutorialDefeatScreen::StopTicker()
{
	if (Ticker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
		Ticker.Reset();
	}
}
