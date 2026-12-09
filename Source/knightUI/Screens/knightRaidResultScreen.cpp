#include "Screens/knightRaidResultScreen.h"
#include "Input/KnightMenuHints.h"
#include "Tutorial/KnightTutorialGameMode.h"

#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "GameFlow/KnightStageCatalog.h"
#include "HUD/knightHUDFinishBanner.h"
#include "HUD/knightHUDScreenDraw.h"
#include "InputCoreTypes.h"
#include "Item/knightItemDefinitions.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterDefinition.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Quest/KnightProgressionIds.h"
#include "Raid/knightRaidDefinition.h"
#include "Raid/knightRaidGameMode.h"
#include "Raid/knightRaidSubsystem.h"
#include "Widgets/knightButtonBase.h"
#include "knightItemDefinition.h"
#include "knightAudioSubsystem.h"
#include "knightUI.h"

#define LOCTEXT_NAMESPACE "knightUI"

namespace
{
	constexpr float TitleRise = 0.22f;
	constexpr float ReportStart = 0.16f;
	constexpr float TimeStart = 0.27f;
	constexpr float RewardsStart = 0.50f;
	constexpr float RevealEnd = 0.78f;
	constexpr float TraceDuration = 0.22f;
}

UknightRaidResultScreen::UknightRaidResultScreen(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InputMode = EknightWidgetInputMode::Menu;
}

FText UknightRaidResultScreen::FormatRaidTime(float Seconds)
{
	return knightRaidTime::FormatClearTime(Seconds);
}

FText UknightRaidResultScreen::GetFailReasonText(EknightRaidFailReason Reason)
{
	switch (Reason)
	{
	case EknightRaidFailReason::KnightDestroyed: return LOCTEXT("FailKnightDestroyed", "기체 대파");
	case EknightRaidFailReason::TimeUp: return LOCTEXT("FailTimeUp", "제한 시간 초과");
	case EknightRaidFailReason::Abandoned: return LOCTEXT("FailAbandoned", "임무 포기");
	default: return FText::GetEmpty();
	}
}

void UknightRaidResultScreen::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	KnightMenuHints::ReplaceLabel(*Btn_Return, TEXT("Txt_Label"), {{{KnightMenuHints::Confirm}, FText::GetEmpty()}});
	Btn_Return->SetClickMethod(EButtonClickMethod::DownAndUp);
	Btn_Return->SetPressMethod(EButtonPressMethod::DownAndUp);
	Btn_Return->OnPressed().AddUObject(this, &ThisClass::HandleReturnPressed);
	Btn_Return->OnClicked().AddUObject(this, &ThisClass::HandleReturnClicked);
}

void UknightRaidResultScreen::NativeOnActivated()
{
	Super::NativeOnActivated();

	FknightRaidResult Result;
	const UGameInstance* const GameInstance = GetGameInstance();
	const UWorld* const World = GetWorld();
	if (const auto* Flow = GameInstance ? GameInstance->GetSubsystem<UKnightGameFlowSubsystem>() : nullptr;
		(Flow && Flow->IsInTutorial()) || (World && World->GetAuthGameMode<AKnightTutorialGameMode>()))
	{
		// 토벌 완료 결과 창이 열려 있는 동안에도 배경음이 끊기지 않도록 절반 볼륨으로 낮춰 유지한다.
		if (auto* Audio = GameInstance ? GameInstance->GetSubsystem<UknightAudioSubsystem>() : nullptr)
		{
			Audio->SetMusicVolume(0.5f, 0.5f);
		}
	}
	const UknightRaidSubsystem* const RaidSubsystem = GameInstance ? GameInstance->GetSubsystem<UknightRaidSubsystem>() : nullptr;
	if (!RaidSubsystem || !RaidSubsystem->GetLastResult(Result))
	{
		UE_LOG(LogknightUI, Warning, TEXT("%s: no raid result recorded; showing an empty report."), *GetName());
	}
	ShowResult(Result);
	RequestRefreshFocus();
}

void UknightRaidResultScreen::ShowResult(const FknightRaidResult& Result)
{
	bSuccess = Result.bSuccess;
	bRevealFinished = false;
	bRevealSkippedByButtonPress = false;
	bReturnRequested = false;
	RevealTime = 0.f;
	ShownCountdown = -1;

	// 홀로그램 선 색. 시간 숫자도 같은 색으로 강조한다.
	const FLinearColor AccentColor = bSuccess ? SuccessColor : FailureColor;
	if (Img_ReportAccent)
	{
		Img_ReportAccent->SetColorAndOpacity(knightHUDDraw::WithOpacity(AccentColor, 0.45f));
	}

	// Report.
	if (Txt_StageName)
	{
		Txt_StageName->SetText(GetStageName(Result));
	}
	if (Txt_ClearTime)
	{
		Txt_ClearTime->SetText(FormatRaidTime(Result.ElapsedTime));
		Txt_ClearTime->SetColorAndOpacity(AccentColor);
	}
	if (Txt_ClearTimeLabel)
	{
		Txt_ClearTimeLabel->SetText(bSuccess ? LOCTEXT("ClearTimeLabel", "CLEAR TIME") : LOCTEXT("ElapsedTimeLabel", "ELAPSED"));
	}
	// 실패면 실패 사유에 보스 남은 체력을 붙이고, 부위 파괴 수도 함께 보여 이번 시도를 돌아보게 한다 (#758).
	FText Reason = bSuccess ? FText::GetEmpty() : GetFailReasonText(Result.FailReason);
	if (!Reason.IsEmpty() && Result.TargetHealthRatio >= 0.f)
	{
		FNumberFormattingOptions Percent;
		Percent.SetMaximumFractionalDigits(0);
		Percent.SetRoundingMode(ERoundingMode::ToPositiveInfinity); // 1% 미만 남아도 0%로 보이지 않게.
		Reason = FText::Format(LOCTEXT("FailReasonWithBossHealth", "{0}  ·  보스 체력 {1}% 남음"),
			Reason, FText::AsNumber(Result.TargetHealthRatio * 100.f, &Percent));
	}
	if (Row_FailReason)
	{
		Row_FailReason->SetVisibility(Reason.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	}
	if (Txt_FailReason)
	{
		Txt_FailReason->SetText(Reason);
		Txt_FailReason->SetColorAndOpacity(FailureColor);
	}
	if (Row_BrokenParts)
	{
		// 포기는 시도 요약이 의미 없어 숨긴다.
		const bool bShowParts = bSuccess || Result.FailReason != EknightRaidFailReason::Abandoned;
		Row_BrokenParts->SetVisibility(bShowParts ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}

	// Progression has already applied this result (it listens to the raid subsystem), so a best time equal to
	// this run's time means this run set it.
	const UGameInstance* const GameInstance = GetGameInstance();
	const UknightProgressionSubsystem* const Progression = GameInstance ? GameInstance->GetSubsystem<UknightProgressionSubsystem>() : nullptr;
	const float BestTime = Progression
		? Progression->GetBestClearTimeForDifficulty(Result.StageId, Result.QuestContext.Difficulty)
		: 0.f;
	if (Txt_BestTime)
	{
		Txt_BestTime->SetText(BestTime > 0.f ? FormatRaidTime(BestTime) : INVTEXT("--:--.--"));
	}
	if (Txt_NewRecord)
	{
		const bool bNewRecord = bSuccess && BestTime > 0.f && FMath::IsNearlyEqual(BestTime, Result.ElapsedTime, 0.001f);
		Txt_NewRecord->SetVisibility(bNewRecord ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (Txt_BrokenParts)
	{
		Txt_BrokenParts->SetText(FText::Format(LOCTEXT("BrokenPartsCount", "{0}곳"), FText::AsNumber(Result.BrokenParts.Num())));
	}
	FillRewards(Result);

	// The GameMode returns to base after this delay (none when abandoned, which travels at once).
	ReturnDelay = -1.f;
	const UWorld* const World = GetWorld();
	if (const AknightRaidGameMode* const RaidMode = World ? World->GetAuthGameMode<AknightRaidGameMode>() : nullptr;
		RaidMode && !RaidMode->ShouldShowEndingCredits())
	{
		ReturnDelay = bSuccess ? 20.f : 5.f;
		if (const UknightRaidDefinition* const Definition = RaidMode->GetRaidDefinition())
		{
			ReturnDelay = bSuccess ? Definition->SuccessReturnDelay : Definition->FailureReturnDelay;
		}
	}
	StartWorldTime = World ? World->GetTimeSeconds() : 0.0;
	RefreshCountdown();

	Btn_Return->SetIsEnabled(true);
	Btn_Return->SetButtonText(LOCTEXT("ResultShowAll", "확인"));
	if (Report)
	{
		Report->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}
	ApplyReveal(0.f);

	if (USoundBase* const Sound = bSuccess ? SuccessSound.Get() : FailureSound.Get())
	{
		UGameplayStatics::PlaySound2D(this, Sound);
	}

	StopTicker();
	RevealStartTime = FPlatformTime::Seconds();
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::TickMotion));
}

void UknightRaidResultScreen::SetFinishBanner(UknightHUDFinishBanner* Banner)
{
	FinishBanner = Banner;
	if (Banner)
	{
		Banner->BeginRise(TitleRise);
		if (bRevealFinished)
		{
			Banner->FinishRise();
		}
	}
}

void UknightRaidResultScreen::SetReturnStartTime(double WorldSeconds)
{
	StartWorldTime = WorldSeconds;
	ShownCountdown = -1;
	RefreshCountdown();
}

void UknightRaidResultScreen::NativeOnDeactivated()
{
	StopTicker();
	FinishBanner.Reset();
	Super::NativeOnDeactivated();
}

void UknightRaidResultScreen::NativeDestruct()
{
	StopTicker();
	Super::NativeDestruct();
}

UWidget* UknightRaidResultScreen::NativeGetDesiredFocusTarget() const
{
	return Btn_Return.Get();
}

FReply UknightRaidResultScreen::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	// CommonUI's virtual gamepad accept can also reach the button as a mouse click on release.
	// Keyboard accept and any non-pointer pad accept are consumed here, including repeats.
	if (FSlateApplication::Get().GetNavigationActionFromKey(InKeyEvent) == EUINavigationAction::Accept)
	{
		if (!InKeyEvent.IsRepeat())
		{
			ConfirmResult();
		}
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

FReply UknightRaidResultScreen::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	// The raid is over: Esc must not reach the controller, which would try the pause menu or settings.
	if (InKeyEvent.GetKey() == EKeys::Escape)
	{
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

void UknightRaidResultScreen::HandleReturnPressed()
{
	// A pointer press (including CommonUI's simulated pad click) can outlast the reveal.
	// Finish it on press and consume the click generated by that same button release.
	bRevealSkippedByButtonPress = IsActivated() && !bRevealFinished;
	if (bRevealSkippedByButtonPress)
	{
		FinishReveal();
	}
}

void UknightRaidResultScreen::HandleReturnClicked()
{
	if (bRevealSkippedByButtonPress)
	{
		bRevealSkippedByButtonPress = false;
		return;
	}
	ConfirmResult();
}

void UknightRaidResultScreen::ConfirmResult()
{
	if (!IsActivated() || bReturnRequested)
	{
		return;
	}
	if (!bRevealFinished)
	{
		FinishReveal();
		return;
	}
	bReturnRequested = true;
	Btn_Return->SetIsEnabled(false);

	UWorld* const World = GetWorld();
	if (AknightRaidGameMode* const RaidMode = World ? World->GetAuthGameMode<AknightRaidGameMode>() : nullptr)
	{
		RaidMode->RequestReturnToLobby();
	}
	else if (auto* Flow = GetGameInstance()->GetSubsystem<UKnightGameFlowSubsystem>(); Flow && Flow->IsInTutorial())
	{
		if (!Flow->ConfirmTutorialResult())
		{
			bReturnRequested = false;
			Btn_Return->SetIsEnabled(true);
		}
	}
	else
	{
		// Shown outside a raid (console test): nothing to travel from.
		DeactivateWidget();
	}
}

FText UknightRaidResultScreen::GetStageName(const FknightRaidResult& Result) const
{
	const UGameInstance* const GameInstance = GetGameInstance();
	const UKnightGameFlowSubsystem* const Flow = GameInstance ? GameInstance->GetSubsystem<UKnightGameFlowSubsystem>() : nullptr;
	if (const auto* Tutorial = GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>())
	{
		if (const auto* Trainer = Tutorial->GetTrainerDefinition())
			return FText::Format(LOCTEXT("TutorialTarget", "{0} 토벌"), Trainer->DisplayName);
	}
	if (Result.QuestContext.IsValid() && Result.QuestContext.RunId == Result.RunId
		&& Result.QuestContext.Difficulty == EKnightQuestDifficulty::Hard && !Result.QuestContext.DisplayName.IsEmpty())
	{
		return Result.QuestContext.DisplayName;
	}
	FKnightStageDefinition Stage;
	if (Flow && !Result.StageId.IsNone() && Flow->FindStageDefinition(Result.StageId, Stage) && !Stage.DisplayName.IsEmpty())
	{
		return Stage.DisplayName;
	}

	// Played directly in the editor: no stage was launched, so name the target monster instead.
	const UWorld* const World = GetWorld();
	const AknightRaidGameMode* const RaidMode = World ? World->GetAuthGameMode<AknightRaidGameMode>() : nullptr;
	const UknightRaidDefinition* const Definition = RaidMode ? RaidMode->GetRaidDefinition() : nullptr;
	if (Definition && Definition->TargetMonster && !Definition->TargetMonster->DisplayName.IsEmpty())
	{
		return FText::Format(LOCTEXT("StageFallback", "{0} 토벌"), Definition->TargetMonster->DisplayName);
	}
	return World ? FText::FromString(UGameplayStatics::GetCurrentLevelName(World)) : FText::GetEmpty();
}

void UknightRaidResultScreen::FillRewards(const FknightRaidResult& Result)
{
	int32 RowCount = 0;
	if (Box_Rewards)
	{
		Box_Rewards->ClearChildren();
		USizeBox* const RewardHeight = WidgetTree->ConstructWidget<USizeBox>();
		RewardHeight->SetMaxDesiredHeight(280.f);
		UScrollBox* const RewardScroll = WidgetTree->ConstructWidget<UScrollBox>();
		RewardHeight->SetContent(RewardScroll);
		Box_Rewards->AddChild(RewardHeight);
		auto AddRewardRow = [this, RewardScroll, &RowCount](const FText& Text, UTexture2D* Icon)
		{
			UHorizontalBox* const Row = WidgetTree->ConstructWidget<UHorizontalBox>();
			if (Icon)
			{
				UImage* const IconImage = WidgetTree->ConstructWidget<UImage>();
				IconImage->SetBrushFromTexture(Icon);
				IconImage->SetDesiredSizeOverride(FVector2D(32.f, 32.f));
				UHorizontalBoxSlot* const IconSlot = Row->AddChildToHorizontalBox(IconImage);
				IconSlot->SetVerticalAlignment(VAlign_Center);
				IconSlot->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
			}
			UCommonTextBlock* const Label = WidgetTree->ConstructWidget<UCommonTextBlock>();
			if (RewardTextStyle) Label->SetStyle(RewardTextStyle);
			Label->SetText(Text);
			Row->AddChildToHorizontalBox(Label)->SetVerticalAlignment(VAlign_Center);
			UPanelSlot* const RowSlot = RewardScroll->AddChild(Row);
			if (UScrollBoxSlot* const ScrollSlot = Cast<UScrollBoxSlot>(RowSlot); ScrollSlot && RowCount > 0)
			{
				ScrollSlot->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
			}
			++RowCount;
		};
		auto AddItems = [&AddRewardRow](const TArray<FknightItemStack>& Rewards)
		{
			for (const FknightItemStack& Reward : Rewards)
			{
				if (!Reward.Item || Reward.Count <= 0) continue;
				const FText Format = Reward.Item->IsA<UknightSocketItemDefinition>()
					? LOCTEXT("SocketRewardRow", "{0} ×{1}") : LOCTEXT("RewardRow", "{0}  x{1}");
				AddRewardRow(FText::Format(Format, Reward.Item->DisplayName,
					FText::AsNumber(Reward.Count)), Reward.Item->Icon.LoadSynchronous());
			}
		};
		if (Result.MoneyEarned > 0 || Result.StageId == KnightProgressionIds::TutorialStage)
		{
			AddRewardRow(FText::Format(LOCTEXT("ResultGoldReward", "획득 골드  +{0}"),
				FText::AsNumber(Result.MoneyEarned)), nullptr);
		}
		if (!Result.ClearRewardsEarned.IsEmpty() || !Result.PartBreakRewardsEarned.IsEmpty())
		{
			if (!Result.ClearRewardsEarned.IsEmpty())
			{
				AddRewardRow(LOCTEXT("ClearRewardHeading", "클리어 보상"), nullptr);
				AddItems(Result.ClearRewardsEarned);
			}
			if (!Result.PartBreakRewardsEarned.IsEmpty())
			{
				AddRewardRow(LOCTEXT("PartRewardHeading", "부위 파괴 보너스"), nullptr);
				AddItems(Result.PartBreakRewardsEarned);
			}
		}
		else AddItems(Result.Rewards); // Existing development/direct-stage reports.
		if (Result.FirstBossSocketSlotsEarned > 0)
		{
			AddRewardRow(FText::Format(LOCTEXT("FirstBossSocketReward", "공용 소켓 칸  +{0}"),
				FText::AsNumber(Result.FirstBossSocketSlotsEarned)), nullptr);
		}
	}
	if (Txt_NoRewards)
	{
		Txt_NoRewards->SetVisibility(RowCount == 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

bool UknightRaidResultScreen::TickMotion(float)
{
	if (!bRevealFinished)
	{
		const float Elapsed = static_cast<float>(FPlatformTime::Seconds() - RevealStartTime);
		if (Elapsed >= RevealEnd)
		{
			FinishReveal();
		}
		else
		{
			ApplyReveal(Elapsed);
		}
	}
	RefreshCountdown();
	return true;
}

void UknightRaidResultScreen::ApplyReveal(float Elapsed)
{
	RevealTime = Elapsed;
	if (Img_Dim)
	{
		Img_Dim->SetRenderOpacity(knightHUDDraw::EaseOut(Elapsed / TitleRise));
	}
	const auto RevealRows = [this, Elapsed](std::initializer_list<const TCHAR*> Names, float Start, float Duration)
	{
		const float Alpha = knightHUDDraw::EaseOut((Elapsed - Start) / Duration);
		for (const TCHAR* Name : Names)
		{
			if (UWidget* Row = GetWidgetFromName(Name))
			{
				Row->SetRenderOpacity(Alpha);
			}
		}
	};
	if (UBorder* const Frame = Cast<UBorder>(GetWidgetFromName(TEXT("Border_Frame"))))
	{
		Frame->SetBrushColor(FLinearColor(1.f, 1.f, 1.f, knightHUDDraw::EaseOut((Elapsed - ReportStart) / 0.24f)));
	}
	RevealRows({ TEXT("HorizontalBox_Header"), TEXT("Img_ReportAccent") }, ReportStart, 0.16f);
	RevealRows({ TEXT("Row_ClearTime"), TEXT("Row_BestTime"), TEXT("Row_BrokenParts"), TEXT("Row_FailReason") }, TimeStart, 0.20f);
	RevealRows({ TEXT("Img_Divider"), TEXT("Txt_RewardsLabel"), TEXT("Box_Rewards"), TEXT("Txt_NoRewards") }, RewardsStart, RevealEnd - RewardsStart);
}

void UknightRaidResultScreen::FinishReveal()
{
	bRevealFinished = true;
	ApplyReveal(RevealEnd);
	if (UknightHUDFinishBanner* Banner = FinishBanner.Get())
	{
		Banner->FinishRise();
	}
	const UWorld* const World = GetWorld();
	const auto* RaidMode = World ? World->GetAuthGameMode<AknightRaidGameMode>() : nullptr;
	Btn_Return->SetButtonText(RaidMode && RaidMode->ShouldShowEndingCredits()
		? LOCTEXT("ResultReturnToLobby", "로비로 귀환")
		: LOCTEXT("ResultReturn", "지금 귀환"));
}

int32 UknightRaidResultScreen::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	const float ReportTime = RevealTime - ReportStart;
	if (!Report || ReportTime <= 0.f)
	{
		return Layer;
	}

	// 보고 패널의 배치 자리. 바탕판 위에 외곽선과 모서리 브래킷을 그린다.
	// 틱 공간(GetCachedGeometry)은 창 모드에서 데스크톱 좌표라 창 위치만큼 어긋난다. 그리는 공간 기준으로 잡는다.
	const FGeometry& ReportGeometry = Report->GetPaintSpaceGeometry();
	const FVector2D TL = AllottedGeometry.AbsoluteToLocal(ReportGeometry.GetAbsolutePosition());
	const FVector2D FullSize = AllottedGeometry.AbsoluteToLocal(ReportGeometry.GetAbsolutePosition() + ReportGeometry.GetAbsoluteSize()) - TL;
	if (FullSize.X <= 1.f || FullSize.Y <= 1.f)
	{
		return Layer;
	}
	// 외곽선: 왼쪽 위 모서리에서 시계 방향으로 한 바퀴 그려진 뒤 옅게 남는다. 모서리 브래킷은 다 그려지면 나타난다.
	const FLinearColor AccentColor = bSuccess ? SuccessColor : FailureColor;
	const float Trace = knightHUDDraw::EaseOut(ReportTime / TraceDuration);
	const float LineOpacity = FMath::Lerp(0.9f, 0.3f, FMath::Clamp((ReportTime - TraceDuration) / 0.30f, 0.f, 1.f));
	const FVector2D BR = TL + FullSize;
	const FVector2D Corners[] = { TL, FVector2D(BR.X, TL.Y), BR, FVector2D(TL.X, BR.Y), TL };
	const float Perimeter = 2.f * (FullSize.X + FullSize.Y);
	float Remaining = Perimeter * Trace;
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

	const float BracketOpacity = knightHUDDraw::EaseOut((ReportTime - TraceDuration * 0.8f) / 0.2f);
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

void UknightRaidResultScreen::RefreshCountdown()
{
	if (!Txt_Countdown)
	{
		return;
	}
	if (ReturnDelay < 0.f)
	{
		Txt_Countdown->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	const UWorld* const World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : StartWorldTime;
	const int32 Remaining = FMath::Max(0, FMath::CeilToInt(ReturnDelay - static_cast<float>(Now - StartWorldTime)));
	if (Remaining == ShownCountdown)
	{
		return;
	}
	ShownCountdown = Remaining;
	Txt_Countdown->SetVisibility(ESlateVisibility::HitTestInvisible);
	Txt_Countdown->SetText(Remaining > 0
		? FText::Format(LOCTEXT("ReturnCountdown", "RETURN IN {0}s"), FText::AsNumber(Remaining))
		: LOCTEXT("Returning", "RETURNING"));
}

void UknightRaidResultScreen::StopTicker()
{
	if (Ticker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
		Ticker.Reset();
	}
}

#undef LOCTEXT_NAMESPACE
