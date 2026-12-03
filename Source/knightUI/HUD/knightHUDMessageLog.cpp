#include "HUD/knightHUDMessageLog.h"

#include "CommonTextBlock.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Foundation/knightUISettings.h"
#include "Foundation/knightUISubsystem.h"
#include "knightAudioSubsystem.h"
#include "Monster/knightMonsterCrystalSubsystem.h"
#include "Monster/knightMonsterDefinition.h"
#include "Settings/knightSettingsSubsystem.h"
#include "Sound/SoundBase.h"
#include "ViewModels/knightVM_PlayerStatus.h"

void UknightHUDMessageLog::NativeConstruct()
{
	Super::NativeConstruct();
	if (auto* CanvasSlot = Cast<UCanvasPanelSlot>(Slot)) CanvasSlot->SetAutoSize(true);
	if (auto* Settings = ULocalPlayer::GetSubsystem<UknightSettingsSubsystem>(GetOwningLocalPlayer()))
	{
		Settings->OnCombatGuideSizeChanged.AddUObject(this, &ThisClass::RefreshGuideSize);
	}
	if (Box_Lines)
	{
		Box_Lines->ClearChildren();
	}
	if (UknightAudioSubsystem* const Audio = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightAudioSubsystem>() : nullptr)
	{
		VoiceHandle = Audio->OnVoiceStarted.AddUObject(this, &ThisClass::HandleVoiceStarted);
	}
	const ULocalPlayer* const LocalPlayer = GetOwningLocalPlayer();
	const UknightUISubsystem* const UI = LocalPlayer ? LocalPlayer->GetSubsystem<UknightUISubsystem>() : nullptr;
	if (UknightVM_PlayerStatus* const VM = UI ? UI->GetPlayerStatusViewModel() : nullptr)
	{
		ViewModel = VM;
		PartHandle = VM->OnPlayerPartBroken.AddUObject(this, &ThisClass::HandlePartBroken);
	}
	if (UknightMonsterCrystalSubsystem* const Crystals = GetWorld() ? GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>() : nullptr)
	{
		CrystalHintHandle = Crystals->OnHint.AddUObject(this, &ThisClass::HandleCrystalHint);
	}
}

void UknightHUDMessageLog::NativeDestruct()
{
	if (auto* Settings = ULocalPlayer::GetSubsystem<UknightSettingsSubsystem>(GetOwningLocalPlayer()))
	{
		Settings->OnCombatGuideSizeChanged.RemoveAll(this);
	}
	if (UknightAudioSubsystem* const Audio = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightAudioSubsystem>() : nullptr)
	{
		Audio->OnVoiceStarted.Remove(VoiceHandle);
	}
	if (UknightVM_PlayerStatus* const VM = ViewModel.Get())
	{
		VM->OnPlayerPartBroken.Remove(PartHandle);
	}
	if (UknightMonsterCrystalSubsystem* const Crystals = GetWorld() ? GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>() : nullptr)
	{
		Crystals->OnHint.Remove(CrystalHintHandle);
	}
	CrystalHintHandle.Reset();
	VoiceHandle.Reset();
	PartHandle.Reset();
	ViewModel.Reset();
	if (Ticker.IsValid())
	{
		FTSTicker::RemoveTicker(Ticker);
		Ticker.Reset();
	}
	Lines.Reset();
	Super::NativeDestruct();
}

void UknightHUDMessageLog::HandleCrystalHint(const FText& Line)
{
	AddLine(Line, false);
}

void UknightHUDMessageLog::HandleVoiceStarted(USoundBase* Voice)
{
	ULocalPlayer* const LocalPlayer = GetOwningLocalPlayer();
	UknightSettingsSubsystem* const Settings = LocalPlayer ? LocalPlayer->GetSubsystem<UknightSettingsSubsystem>() : nullptr;
	if (!Voice || !Messages || (Settings && !Settings->AreSubtitlesEnabled()))
	{
		return;
	}
	// 전투가 끝난 뒤에는 토벌 성공 음성의 자막만 띄운다(끝나기 전에 줄 서 있던 음성은 오디오 쪽에서도 비운다).
	const bool bFinishVoice = GetDefault<UknightUISettings>()->RaidSuccessVoice.ToSoftObjectPath() == FSoftObjectPath(Voice);
	if (bFinishOnly && !bFinishVoice)
	{
		return;
	}
	const FSoftObjectPath Path(Voice);
	if (const FknightVoiceSubtitle* const Subtitle = Messages->VoiceSubtitles.FindByPredicate(
		[&Path](const FknightVoiceSubtitle& Each) { return Each.Voice.ToSoftObjectPath() == Path; }))
	{
		AddLineInternal(Subtitle->Line, false);
	}
}

void UknightHUDMessageLog::HandlePartBroken(EknightBodyPart Part)
{
	const int32 Index = static_cast<int32>(Part);
	if (Messages && Messages->PartBrokenLines.IsValidIndex(Index))
	{
		AddLine(Messages->PartBrokenLines[Index], true);
	}
}

void UknightHUDMessageLog::AddMonsterReadoutLine(EknightMonsterReadout Type, const UknightMonsterDefinition* Definition)
{
	const FknightMonsterReadoutLine* const Entry = Messages ? Messages->MonsterReadoutLines.Find(Type) : nullptr;
	if (!Entry)
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	if (const double* const Last = ReadoutLineTimes.Find(Type); Last && Now - *Last < Entry->Cooldown)
	{
		return;
	}
	const FknightMonsterReadoutText* const Override = Definition ? Definition->ReadoutTexts.Find(Type) : nullptr;
	if (Override && Override->bSuppressAssistantLine)
	{
		return;
	}
	const FText& Line = Override && !Override->AssistantLine.IsEmpty() ? Override->AssistantLine : Entry->Line;
	if (Line.IsEmpty())
	{
		return;
	}
	ReadoutLineTimes.Add(Type, Now);
	AddLine(Line, false);
}

void UknightHUDMessageLog::BeginFinish()
{
	if (bFinishOnly)
	{
		return;
	}
	bFinishOnly = true;
	ClearLines();
}

void UknightHUDMessageLog::ClearLines()
{
	if (Box_Lines)
	{
		Box_Lines->ClearChildren();
	}
	Lines.Reset();
	SlideOffset = 0.f;
	SlideSpeed = 0.f;
	if (Ticker.IsValid())
	{
		FTSTicker::RemoveTicker(Ticker);
		Ticker.Reset();
	}
}

void UknightHUDMessageLog::AddFinishLine(const FText& Text, bool bSystem)
{
	AddLineInternal(Text, bSystem);
}

void UknightHUDMessageLog::AddLine(const FText& Text, bool bSystem)
{
	// 판독·기믹·부위 알림 등 전투 중 대사는 전투가 끝나면 받지 않는다.
	if (!bFinishOnly)
	{
		AddLineInternal(Text, bSystem);
	}
}

void UknightHUDMessageLog::SizeLine(FLine& Line)
{
	if (auto* Label = Line.Text.Get())
	{
		FSlateFontInfo Font = Line.BaseFont;
		Font.Size = FMath::RoundToInt(Font.Size * UknightSettingsSubsystem::GetCombatGuideScale(GetOwningLocalPlayer()));
		if (Font.OutlineSettings.OutlineSize == 0)
		{
			Font.OutlineSettings.OutlineSize = 1;
			Font.OutlineSettings.OutlineColor = FLinearColor(.008f, .014f, .02f, .85f);
		}
		Label->SetFont(Font);
		const float Width = UWidgetLayoutLibrary::GetViewportSize(this).X / FMath::Max(.01f, UWidgetLayoutLibrary::GetViewportScale(this));
		Label->SetWrapTextAt(Width > 0.f ? FMath::Min(760.f, .44f * Width) : 640.f);
	}
}

void UknightHUDMessageLog::RefreshGuideSize()
{
	for (FLine& Line : Lines) SizeLine(Line);
}

void UknightHUDMessageLog::AddLineInternal(const FText& Text, bool bSystem)
{
	if (!Box_Lines || Text.IsEmpty())
	{
		return;
	}
	const FText Speaker = Messages ? (bSystem ? Messages->SystemSpeaker : Messages->VoiceSpeaker) : FText::GetEmpty();
	UCommonTextBlock* const Label = WidgetTree->ConstructWidget<UCommonTextBlock>();
	if (LineStyle)
	{
		Label->SetStyle(LineStyle);
	}
	Label->SetText(Speaker.IsEmpty() ? Text : FText::Format(NSLOCTEXT("knightHUD", "MessageLine", "{0} {1}"), Speaker, Text));
	Label->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (UVerticalBoxSlot* const LineSlot = Box_Lines->AddChildToVerticalBox(Label))
	{
		LineSlot->SetHorizontalAlignment(HAlign_Center);
	}
	// After adding: the text block applies its style color again when its Slate widget is built.
	Label->SetColorAndOpacity(bSystem ? SystemColor : VoiceColor);

	// The box is bottom aligned, so the new line pushes the others up by its height at once. Start everything that much
	// lower and slide it back up, which reads as the feed scrolling.
	FLine& Line = Lines.AddDefaulted_GetRef();
	Line.Text = Label;
	Line.BaseFont = Label->GetFont();
	Label->SetJustification(ETextJustify::Center);
	Label->SetWrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
	SizeLine(Line);
	Label->ForceLayoutPrepass();
	const float Height = FMath::Max(Label->GetDesiredSize().Y, 1.f);
	SlideOffset += Height;
	SlideSpeed = SlideOffset / SlideTime;

	int32 Showing = 0;
	for (int32 Index = Lines.Num() - 1; Index >= 0; --Index)
	{
		if (Lines[Index].FadeLeft < 0.f && ++Showing > MaxLines)
		{
			StartFade(Lines[Index]);
		}
	}
	if (!Ticker.IsValid())
	{
		Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float DeltaTime) { return Tick(DeltaTime); }));
	}
	Tick(0.f);
}

void UknightHUDMessageLog::StartFade(FLine& Line)
{
	if (Line.FadeLeft < 0.f)
	{
		Line.FadeLeft = FadeTime;
	}
}

bool UknightHUDMessageLog::Tick(float DeltaTime)
{
	DeltaTime = FMath::Min(DeltaTime, 0.05f);
	SlideOffset = FMath::Max(0.f, SlideOffset - SlideSpeed * DeltaTime);
	for (int32 Index = Lines.Num() - 1; Index >= 0; --Index)
	{
		FLine& Line = Lines[Index];
		UCommonTextBlock* const Label = Line.Text.Get();
		if (!Label)
		{
			Lines.RemoveAt(Index);
			continue;
		}
		Line.Age += DeltaTime;
		if (Line.Age >= LineTime)
		{
			StartFade(Line);
		}
		float Opacity = FMath::Clamp(Line.Age / SlideTime, 0.f, 1.f);
		if (Line.FadeLeft >= 0.f)
		{
			Line.FadeLeft -= DeltaTime;
			if (Line.FadeLeft <= 0.f)
			{
				Label->RemoveFromParent();
				Lines.RemoveAt(Index);
				continue;
			}
			Opacity = FMath::Min(Opacity, Line.FadeLeft / FadeTime);
		}
		Label->SetRenderOpacity(Opacity);
		Label->SetRenderTranslation(FVector2D(0.f, SlideOffset));
	}
	if (Lines.IsEmpty())
	{
		SlideOffset = 0.f;
		Ticker.Reset();
		return false;
	}
	return true;
}
