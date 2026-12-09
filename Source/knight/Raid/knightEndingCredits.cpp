#include "Raid/knightEndingCredits.h"

#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Font.h"
#include "Engine/World.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "InputCoreTypes.h"
#include "LoadingScreenManager.h"
#include "Sound/SoundBase.h"
#include "Styling/CoreStyle.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "knight.h"
#include "knightAudioSubsystem.h"

namespace
{
#include "Raid/knightEndingCreditsText.inl"

constexpr float ScreenHeight = 1080.f;
constexpr float ContentWidth = 1130.f;
constexpr float ScrollSpeed = 68.f;
constexpr float SceneFadeTime = .50f;
constexpr float TitleTime = 2.8f;
constexpr float EndTextTime = 3.0f;
constexpr float EndFadeTime = .75f;
const FLinearColor Secondary(.69f, .72f, .75f);

FSlateFontInfo CreditFont(const UObject* Font, int32 Size, bool bBold)
{
	const FName Face = bBold ? FName(TEXT("Bold")) : FName(TEXT("Regular"));
	return Font ? FSlateFontInfo(Font, Size, Face) : FCoreStyle::GetDefaultFontStyle(Face, Size);
}

TSharedRef<STextBlock> CreditText(const FString& Text, const UObject* Font, int32 Size,
	bool bBold, FLinearColor Color)
{
	return SNew(STextBlock)
		.Text(FText::FromString(Text))
		.Font(CreditFont(Font, Size, bBold))
		.ColorAndOpacity(FSlateColor(Color))
		.Justification(ETextJustify::Center)
		.WrapTextAt(ContentWidth);
}

TSharedRef<SVerticalBox> BuildCreditRoll(const UObject* Font)
{
	struct FBlock
	{
		TSharedRef<SVerticalBox> Lines{SNew(SVerticalBox)};
		float GapBefore = 0.f;
		bool bHasBody = false;
	};
	TArray<FBlock> Blocks;
	auto AddLine = [&](const FString& Text, int32 Size, bool bBold, FLinearColor Color, float Bottom)
	{
		Blocks.Last().Lines->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, Bottom)
			[CreditText(Text, Font, Size, bBold, Color)];
	};
	TArray<FString> Lines;
	FString Subheading;
	FString(EnglishCredits).ParseIntoArrayLines(Lines);
	for (FString& Line : Lines)
	{
		Line.TrimStartAndEndInline();
		if (Line.IsEmpty() || Line == TEXT("---") || Line.StartsWith(TEXT("# "))
			|| Line == TEXT("## PROJECT KNIGHT") || Line == TEXT("**Thank you for playing!**"))
		{
			continue;
		}
		if (Line.StartsWith(TEXT("## ")))
		{
			Blocks.AddDefaulted_GetRef().GapBefore = 135.f;
			AddLine(Line.Mid(3), 43, true, FLinearColor::White, 26.f);
			continue;
		}
		if (Blocks.IsEmpty()) Blocks.AddDefaulted();
		if (Line.StartsWith(TEXT("### ")))
		{
			if (Blocks.Last().bHasBody) Blocks.AddDefaulted_GetRef().GapBefore = 68.f;
			Subheading = Line.Mid(4);
			Blocks.Last().bHasBody = true;
			continue;
		}
		FString Name, Role;
		if (Line.StartsWith(TEXT("**")) && Line.Mid(2).Split(TEXT("** — "), &Name, &Role))
		{
			AddLine(Name, 38, true, FLinearColor::White, 5.f);
			AddLine(Role, 26, false, Secondary, Subheading.IsEmpty() ? 19.f : 6.f);
			if (!Subheading.IsEmpty()) AddLine(Subheading, 22, true, Secondary, 19.f);
		}
		else
		{
			if (!Subheading.IsEmpty()) AddLine(Subheading, 25, true, Secondary, 13.f);
			const bool bLabel = Line.StartsWith(TEXT("**")) && Line.EndsWith(TEXT("**"));
			Line.ReplaceInline(TEXT("**"), TEXT(""));
			if (Line.RemoveFromStart(TEXT("- "))) Line = TEXT("•  ") + Line;
			if (Line.StartsWith(TEXT("©"))) Blocks.AddDefaulted_GetRef().GapBefore = 135.f;
			AddLine(Line, bLabel ? 28 : 24, bLabel, bLabel ? FLinearColor::White : Secondary, bLabel ? 11.f : 8.f);
		}
		Subheading.Reset();
		Blocks.Last().bHasBody = true;
	}
	TSharedRef<SVerticalBox> Roll = SNew(SVerticalBox);
	for (const FBlock& Block : Blocks)
	{
		Roll->AddSlot().AutoHeight().Padding(0.f, Block.GapBefore, 0.f, 0.f)[Block.Lines];
	}
	return Roll;
}

enum class ECreditsPhase : uint8
{
	FadeToBlack,
	Title,
	Scroll,
	ThankYou,
	Closing,
	Travelling,
	ReleaseInput
};

class FKnightCreditsPlayback final : public IInputProcessor
{
public:
	FKnightCreditsPlayback(UGameInstance& Instance, UGameViewportClient& InViewport, TFunction<void()> InReturn)
		: GameInstance(&Instance), SourceWorld(Instance.GetWorld()), Viewport(&InViewport), Return(MoveTemp(InReturn))
	{
		Font.Reset(LoadObject<UFont>(nullptr, TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR")));
		Roll = BuildCreditRoll(Font.Get());
		Title = CreditText(TEXT("PROJECT KNIGHT"), Font.Get(), 86, true, FLinearColor::White);
		Thanks = CreditText(TEXT("Thank you for playing!"), Font.Get(), 54, true, FLinearColor::White);
		Overlay = SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SAssignNew(Backdrop, SColorBlock).Color(FLinearColor::Black).ColorIsHSV(false)
			]
			+ SOverlay::Slot()
			[
				SNew(SScaleBox).Stretch(EStretch::ScaleToFit)
				[
					SNew(SBox).WidthOverride(1920.f).HeightOverride(ScreenHeight)
					.Clipping(EWidgetClipping::ClipToBoundsAlways)
					[
						SNew(SOverlay)
						+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top)
						[
							SNew(SBox).WidthOverride(ContentWidth)[Roll.ToSharedRef()]
						]
						+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)[Title.ToSharedRef()]
						+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)[Thanks.ToSharedRef()]
					]
				]
			];
		Backdrop->SetRenderOpacity(0.f);
		Title->SetVisibility(EVisibility::Hidden);
		Roll->SetVisibility(EVisibility::Hidden);
		Thanks->SetVisibility(EVisibility::Hidden);
		InViewport.AddViewportWidgetContent(Overlay.ToSharedRef(), MAX_int32);
		if (auto* Audio = GetAudio())
		{
			Audio->StopVoices();
			Audio->StopMusic(SceneFadeTime);
		}
		UE_LOG(Logknight, Log, TEXT("Ending credits began"));
	}

	bool Advance(float DeltaSeconds)
	{
		auto* Instance = GameInstance.Get();
		if (!Instance || !Viewport.IsValid() || !FSlateApplication::IsInitialized())
		{
			RemoveOverlay();
			return false;
		}
		const auto* Flow = Instance->GetSubsystem<UKnightGameFlowSubsystem>();
		const auto* Loading = Instance->GetSubsystem<ULoadingScreenManager>();
		if (Phase == ECreditsPhase::Travelling
			&& ((Flow && Flow->IsTravelPending()) || (Loading && Loading->GetLoadingScreenDisplayStatus()))) return true;
		if (Phase != ECreditsPhase::ReleaseInput
			&& (Phase == ECreditsPhase::Travelling || SourceWorld.Get() != Instance->GetWorld()))
		{
			RemoveOverlay();
			Phase = ECreditsPhase::ReleaseInput;
			UE_LOG(Logknight, Log, TEXT("Ending credits released viewport"));
		}
		if (Phase == ECreditsPhase::ReleaseInput) return bEscapeDown;

		const float Delta = FMath::Max(0.f, DeltaSeconds);
		Elapsed += Delta * (Phase == ECreditsPhase::FadeToBlack || Phase == ECreditsPhase::Closing ? 1.f : Rate);
		switch (Phase)
		{
		case ECreditsPhase::FadeToBlack:
			Backdrop->SetRenderOpacity(FMath::Clamp(Elapsed / SceneFadeTime, 0.f, 1.f));
			if (Elapsed >= SceneFadeTime)
			{
				if (auto* Audio = GetAudio())
				{
					USoundBase* Music = LoadObject<USoundBase>(nullptr,
						TEXT("/Game/Knight/Audio/Music/Boss/Heukgwan/MUS_Boss_Heukgwan_Enrage.MUS_Boss_Heukgwan_Enrage"));
					Audio->PlayMusic(Music, .45f);
				}
				Title->SetVisibility(EVisibility::HitTestInvisible);
				Title->SetRenderOpacity(0.f);
				SetPhase(ECreditsPhase::Title);
			}
			break;
		case ECreditsPhase::Title:
			Title->SetRenderOpacity(FMath::Clamp(FMath::Min(Elapsed, TitleTime - Elapsed) / .45f, 0.f, 1.f));
			if (Elapsed >= TitleTime)
			{
				Title->SetVisibility(EVisibility::Hidden);
				Roll->SlatePrepass(1.f);
				RollHeight = Roll->GetDesiredSize().Y;
				PlaceRoll(ScreenHeight);
				Roll->SetVisibility(EVisibility::HitTestInvisible);
				SetPhase(ECreditsPhase::Scroll);
			}
			break;
		case ECreditsPhase::Scroll:
			PlaceRoll(ScreenHeight - Elapsed * ScrollSpeed);
			if (Elapsed * ScrollSpeed >= ScreenHeight + RollHeight)
			{
				Roll->SetVisibility(EVisibility::Hidden);
				Thanks->SetVisibility(EVisibility::HitTestInvisible);
				Thanks->SetRenderOpacity(0.f);
				SetPhase(ECreditsPhase::ThankYou);
			}
			break;
		case ECreditsPhase::ThankYou:
			Thanks->SetRenderOpacity(FMath::Clamp(Elapsed / .35f, 0.f, 1.f));
			if (Elapsed >= EndTextTime)
			{
				if (auto* Audio = GetAudio()) Audio->StopMusic(EndFadeTime);
				SetPhase(ECreditsPhase::Closing);
			}
			break;
		case ECreditsPhase::Closing:
			Thanks->SetRenderOpacity(1.f - FMath::Clamp(Elapsed / EndFadeTime, 0.f, 1.f));
			if (Elapsed >= EndFadeTime)
			{
				SetPhase(ECreditsPhase::Travelling);
				UE_LOG(Logknight, Log, TEXT("Ending credits completed (scroll speed %.0fx)"), Rate);
				Return();
			}
			break;
		default:
			break;
		}
		return true;
	}

	virtual void Tick(const float, FSlateApplication&, TSharedRef<ICursor>) override {}
	virtual bool HandleKeyDownEvent(FSlateApplication&, const FKeyEvent& Event) override
	{
		if (Event.GetKey() == EKeys::Escape)
		{
			if (Phase == ECreditsPhase::ReleaseInput)
			{
				// A fresh lobby press is normal input even if focus loss dropped the previous key-up.
				if (!Event.IsRepeat()) bEscapeDown = false;
				return bEscapeDown;
			}
			bEscapeDown = true;
			if (!Event.IsRepeat() && Phase != ECreditsPhase::Travelling && Rate == 1.f)
			{
				Rate = 4.f;
				UE_LOG(Logknight, Log, TEXT("Ending credits accelerated to 4x"));
			}
		}
		return IsBlocking();
	}

	virtual bool HandleKeyUpEvent(FSlateApplication&, const FKeyEvent& Event) override
	{
		if (Event.GetKey() == EKeys::Escape)
		{
			const bool bConsume = bEscapeDown || IsBlocking();
			bEscapeDown = false;
			return bConsume;
		}
		return IsBlocking();
	}
	virtual bool HandleAnalogInputEvent(FSlateApplication&, const FAnalogInputEvent&) override { return IsBlocking(); }
	virtual bool HandleMouseButtonDownEvent(FSlateApplication&, const FPointerEvent&) override { return IsBlocking(); }
	virtual bool HandleMouseButtonUpEvent(FSlateApplication&, const FPointerEvent&) override { return IsBlocking(); }
	virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication&, const FPointerEvent&) override { return IsBlocking(); }
	virtual bool HandleMouseWheelOrGestureEvent(FSlateApplication&, const FPointerEvent&, const FPointerEvent*) override { return IsBlocking(); }

private:
	bool IsBlocking() const { return Phase != ECreditsPhase::ReleaseInput; }
	void SetPhase(ECreditsPhase NewPhase) { Phase = NewPhase; Elapsed = 0.f; }
	void PlaceRoll(float Y) { Roll->SetRenderTransform(FSlateRenderTransform(FVector2D(0.f, Y))); }
	UknightAudioSubsystem* GetAudio() const { return GameInstance.IsValid() ? GameInstance->GetSubsystem<UknightAudioSubsystem>() : nullptr; }
	void RemoveOverlay()
	{
		if (Viewport.IsValid() && Overlay) Viewport->RemoveViewportWidgetContent(Overlay.ToSharedRef());
		Overlay.Reset();
	}

	TWeakObjectPtr<UGameInstance> GameInstance;
	TWeakObjectPtr<UWorld> SourceWorld;
	TWeakObjectPtr<UGameViewportClient> Viewport;
	TFunction<void()> Return;
	TStrongObjectPtr<UFont> Font;
	TSharedPtr<SOverlay> Overlay;
	TSharedPtr<SColorBlock> Backdrop;
	TSharedPtr<STextBlock> Title;
	TSharedPtr<STextBlock> Thanks;
	TSharedPtr<SVerticalBox> Roll;
	ECreditsPhase Phase = ECreditsPhase::FadeToBlack;
	float Elapsed = 0.f;
	float RollHeight = 0.f;
	float Rate = 1.f;
	bool bEscapeDown = false;
};
}

bool KnightEndingCredits::Play(UGameInstance& GameInstance, TFunction<void()> OnFinished)
{
	UGameViewportClient* Viewport = GameInstance.GetGameViewportClient();
	if (!Viewport || !FSlateApplication::IsInitialized()) return false;

	const auto Credits = MakeShared<FKnightCreditsPlayback>(GameInstance, *Viewport, MoveTemp(OnFinished));
	FSlateApplication::Get().RegisterInputPreProcessor(Credits, 0);
	// The viewport and input guard outlive the outgoing raid world.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Credits](float DeltaSeconds)
	{
		if (Credits->Advance(DeltaSeconds)) return true;
		if (FSlateApplication::IsInitialized()) FSlateApplication::Get().UnregisterInputPreProcessor(Credits);
		return false;
	}));
	return true;
}
