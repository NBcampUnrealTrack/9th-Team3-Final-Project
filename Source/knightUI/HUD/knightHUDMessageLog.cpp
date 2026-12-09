#include "HUD/knightHUDMessageLog.h"

#include "CommonTextBlock.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Foundation/knightPilotVoice.h"
#include "Foundation/knightUISettings.h"
#include "GameFramework/Pawn.h"
#include "Tutorial/KnightTutorialGameMode.h"
#include "Tutorial/KnightTutorialLessonPopup.h"
#include "Foundation/knightUISubsystem.h"
#include "knightAudioSubsystem.h"
#include "Misc/PackageName.h"
#include "Monster/knightMonsterCrystalSubsystem.h"
#include "Monster/knightMonsterDefinition.h"
#include "Settings/knightSettingsSubsystem.h"
#include "Sound/SoundBase.h"
#include "ViewModels/knightVM_BossStatus.h"
#include "ViewModels/knightVM_PlayerStatus.h"

void UknightHUDMessageLog::NativeConstruct()
{
	Super::NativeConstruct();
	if (auto* Tutorial = GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>())
	{
		Tutorial->OnWeaponSkillGuide.AddUObject(this, &ThisClass::HandleWeaponSkillGuide);
	}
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
		BindPlayerStatusViewModel(VM);
	}
	if (UknightVM_BossStatus* const Boss = UI ? UI->GetBossStatusViewModel() : nullptr)
	{
		BossViewModel = Boss;
		BossPartHandle = Boss->OnPartBrokenNotice.AddUObject(this, &ThisClass::HandleBossPartBroken);
	}
	if (UknightMonsterCrystalSubsystem* const Crystals = GetWorld() ? GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>() : nullptr)
	{
		CrystalHintHandle = Crystals->OnHint.AddUObject(this, &ThisClass::HandleCrystalHint);
	}
}

void UknightHUDMessageLog::NativeDestruct()
{
	if (auto* Tutorial = GetWorld() ? GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>() : nullptr)
	{
		Tutorial->OnWeaponSkillGuide.RemoveAll(this);
	}
	WeaponSkillPopup.Reset();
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
		VM->RemoveAllFieldValueChangedDelegates(this);
		VM->OnPlayerPartBroken.Remove(PartHandle);
	}
	if (UknightVM_BossStatus* const Boss = BossViewModel.Get())
	{
		Boss->OnPartBrokenNotice.Remove(BossPartHandle);
	}
	BossPartHandle.Reset();
	BossViewModel.Reset();
	if (UknightMonsterCrystalSubsystem* const Crystals = GetWorld() ? GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>() : nullptr)
	{
		Crystals->OnHint.Remove(CrystalHintHandle);
	}
	CrystalHintHandle.Reset();
	VoiceHandle.Reset();
	PartHandle.Reset();
	ViewModel.Reset();
	LastDefenseDownPawn.Reset();
	LastDefenseDownStacks = 0;
	LastDefenseDownAppliedTime = -1000.0;
	LastDefenseDownCriticalTime = -1000.0;
	if (Ticker.IsValid())
	{
		FTSTicker::RemoveTicker(Ticker);
		Ticker.Reset();
	}
	Lines.Reset();
	PendingVoiceLines.Reset();
	Super::NativeDestruct();
}

void UknightHUDMessageLog::HandleCrystalHint(const FText& Line, const TSoftObjectPtr<USoundBase>& Voice)
{
	if (!bFinishOnly)
	{
		PlayVoicedLine(Line, Voice, false);
	}
}

void UknightHUDMessageLog::HandleWeaponSkillGuide(UKnightTutorialLessonPopup* Popup, bool bAnnounce)
{
	const auto& Voice = GetDefault<UknightUISettings>()->TutorialWeaponSkillVoice;
	if (Popup && Messages)
	{
		if (const auto* Subtitle = Messages->VoiceSubtitles.FindByPredicate(
			[&Voice](const FknightVoiceSubtitle& Entry) { return Entry.Voice == Voice; }))
		{
			Popup->SetWeaponSkillDescription(Subtitle->Line);
			WeaponSkillPopup = Popup;
		}
	}
	if (bAnnounce)
	{
		UknightPilotVoice::PlayInWorld(GetWorld(), Voice, true, false);
	}
}

void UknightHUDMessageLog::HandleVoiceStarted(USoundBase* Voice)
{
	ULocalPlayer* const LocalPlayer = GetOwningLocalPlayer();
	UknightSettingsSubsystem* const Settings = LocalPlayer ? LocalPlayer->GetSubsystem<UknightSettingsSubsystem>() : nullptr;
	if (bFinishOnly || !Voice || !Messages || (Settings && !Settings->AreSubtitlesEnabled()))
	{
		return;
	}
	const FName SourcePackage(*FPackageName::GetSourcePackagePath(Voice->GetOutermost()->GetName()));
	const FSoftObjectPath Path(FTopLevelAssetPath(SourcePackage, Voice->GetFName()));
	// The modal's instruction already displays this localized sentence.
	if (const auto* Popup = WeaponSkillPopup.Get(); Popup && Popup->IsActivated()
		&& Popup->GetNotice() == EKnightTutorialNotice::WeaponSkill && Path == GetDefault<UknightUISettings>()->TutorialWeaponSkillVoice.ToSoftObjectPath())
	{
		return;
	}
	FText PendingLine;
	if (PendingVoiceLines.RemoveAndCopyValue(Path, PendingLine))
	{
		AddLineInternal(PendingLine, false);
		return;
	}
	if (const FknightVoiceSubtitle* const Subtitle = Messages->VoiceSubtitles.FindByPredicate(
		[&Path](const FknightVoiceSubtitle& Each) { return Each.Voice.ToSoftObjectPath() == Path; }))
	{
		AddLineInternal(Subtitle->Line, false);
	}
}

void UknightHUDMessageLog::HandlePartBroken(EknightBodyPart Part)
{
	const int32 Index = static_cast<int32>(Part);
	if (!bFinishOnly && Messages && Messages->PartBrokenLines.IsValidIndex(Index))
	{
		AddLine(Messages->PartBrokenLines[Index], true);
		if (Messages->PartBrokenVoices.IsValidIndex(Index))
		{
			UknightPilotVoice::PlayInWorld(GetWorld(), Messages->PartBrokenVoices[Index], false, false);
		}
	}
}

void UknightHUDMessageLog::HandleBossPartBroken(const FText& PartName)
{
	if (Messages && !Messages->BossPartBrokenFormat.IsEmpty() && !PartName.IsEmpty())
	{
		AddLine(FText::Format(Messages->BossPartBrokenFormat, PartName), true);
	}
}

void UknightHUDMessageLog::AddMonsterReadoutLine(EknightMonsterReadout Type, const UknightMonsterDefinition* Definition)
{
	const FknightMonsterReadoutLine* const Entry = Messages ? Messages->MonsterReadoutLines.Find(Type) : nullptr;
	if (bFinishOnly || !Entry)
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
	const bool bUseOverride = Override && !Override->AssistantLine.IsEmpty();
	const FText& Line = bUseOverride ? Override->AssistantLine : Entry->Line;
	if (Line.IsEmpty())
	{
		return;
	}
	ReadoutLineTimes.Add(Type, Now);
	const TSoftObjectPtr<USoundBase>& Voice = bUseOverride ? Override->AssistantVoice : Entry->Voice;
	PlayVoicedLine(Line, Voice, true);
}

void UknightHUDMessageLog::PlayVoicedLine(const FText& Line, const TSoftObjectPtr<USoundBase>& Voice, bool bCanExpire)
{
	if (Voice.IsNull())
	{
		AddLine(Line, false);
		return;
	}
	// StartVoice can run now or after another cue. Show the selected line when its audio actually starts.
	PendingVoiceLines.Add(Voice.ToSoftObjectPath(), Line);
	UknightPilotVoice::PlayInWorld(GetWorld(), Voice, false, bCanExpire);
}

void UknightHUDMessageLog::BeginFinish()
{
	if (bFinishOnly)
	{
		return;
	}
	bFinishOnly = true;
	PendingVoiceLines.Reset();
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

void UknightHUDMessageLog::BindPlayerStatusViewModel(UknightVM_PlayerStatus* VM)
{
	if (!VM)
	{
		return;
	}
	ViewModel = VM;
	PartHandle = VM->OnPlayerPartBroken.AddUObject(this, &ThisClass::HandlePartBroken);
	VM->AddFieldValueChangedDelegate(UknightVM_PlayerStatus::FFieldNotificationClassDescriptor::DefenseDownStacks,
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateUObject(this, &ThisClass::HandleDefenseDownChanged));
	LastDefenseDownPawn = GetOwningPlayerPawn();
	LastDefenseDownStacks = FMath::Clamp(VM->GetDefenseDownStacks(), 0, 3);
}

void UknightHUDMessageLog::HandleDefenseDownChanged(UObject* InViewModel, UE::FieldNotification::FFieldId FieldId)
{
	const UknightVM_PlayerStatus* const VM = ViewModel.Get();
	if (bFinishOnly || !Messages || !VM)
	{
		return;
	}

	APawn* const CurrentPawn = GetOwningPlayerPawn();
	const int32 NewStacks = FMath::Clamp(VM->GetDefenseDownStacks(), 0, 3);
	if (CurrentPawn != LastDefenseDownPawn.Get())
	{
		LastDefenseDownPawn = CurrentPawn;
		LastDefenseDownStacks = NewStacks;
		LastDefenseDownAppliedTime = -1000.0;
		LastDefenseDownCriticalTime = -1000.0;
		return;
	}

	const int32 PrevStacks = LastDefenseDownStacks;
	LastDefenseDownStacks = NewStacks;

	const double Now = FPlatformTime::Seconds();
	const double Cooldown = FMath::Max(0.0, static_cast<double>(Messages->DefenseDownNoticeCooldown));

	if (PrevStacks < 3 && NewStacks == 3)
	{
		if (Now - LastDefenseDownCriticalTime >= Cooldown && !Messages->DefenseDownCriticalLine.IsEmpty())
		{
			LastDefenseDownCriticalTime = Now;
			UpsertDefenseDownLine(Messages->DefenseDownCriticalLine);
		}
	}
	else if (PrevStacks == 0 && NewStacks >= 1)
	{
		if (Now - LastDefenseDownAppliedTime >= Cooldown && !Messages->DefenseDownAppliedLine.IsEmpty())
		{
			LastDefenseDownAppliedTime = Now;
			UpsertDefenseDownLine(Messages->DefenseDownAppliedLine);
		}
	}
}

void UknightHUDMessageLog::UpsertDefenseDownLine(const FText& Text)
{
	if (bFinishOnly || !Box_Lines || Text.IsEmpty())
	{
		return;
	}
	// 화면에 이미 떠 있는 방깎 [SYSTEM] 줄이 있으면 아래에 쌓아 겹치지 않고 제자리에서 최신 문구로 교체한다.
	for (int32 Index = Lines.Num() - 1; Index >= 0; --Index)
	{
		FLine& Existing = Lines[Index];
		if (Existing.bDefenseDownNotice && Existing.FadeLeft < 0.f)
		{
			if (UCommonTextBlock* const Label = Existing.Text.Get())
			{
				const FText Speaker = Messages ? Messages->SystemSpeaker : FText::GetEmpty();
				Label->SetText(Speaker.IsEmpty() ? Text : FText::Format(NSLOCTEXT("knightHUD", "MessageLine", "{0} {1}"), Speaker, Text));
				Label->SetColorAndOpacity(SystemColor);
				SizeLine(Existing);
				Existing.Age = 0.f;
				return;
			}
		}
	}
	AddLineInternal(Text, true, true);
}

void UknightHUDMessageLog::AddLineInternal(const FText& Text, bool bSystem, bool bDefenseDownNotice)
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
	Line.bDefenseDownNotice = bDefenseDownNotice;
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
