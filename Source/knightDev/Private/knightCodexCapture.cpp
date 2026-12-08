// Opt-in engine-render capture. No desktop input and no normal profile writes.
#if WITH_EDITOR
#include "Codex/KnightCodexWidget.h"
#include "Codex/KnightCodexReveal.h"
#include "Menu/UI/KnightMainMenuWidget.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Progression/knightSaveSubsystem.h"
#include "Quest/KnightQuestData.h"
#include "Quest/KnightProgressionIds.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/PanelWidget.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "Misc/App.h"
#include "Kismet/KismetInternationalizationLibrary.h"
#include "Internationalization/TextLocalizationManager.h"
#include "UnrealClient.h"

namespace
{
struct FCodexCapture : TSharedFromThis<FCodexCapture>
{
	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UKnightMainMenuWidget> Menu;
	TWeakObjectPtr<UKnightCodexWidget> Codex;
	FString Directory;
	double Next = 0, Deadline = 0;
	int32 Step = 0, Failures = 0;
	int32 MotionFrame = INDEX_NONE;
	TFunction<void()> AfterCapture;
	void Check(bool Passed, const TCHAR* What)
	{
		Failures += Passed ? 0 : 1;
		UE_LOG(LogTemp, Display, TEXT("CodexCapture %s %s"), Passed ? TEXT("PASS") : TEXT("FAIL"), What);
	}
	UWidget* Widget(const TCHAR* Name) const { return Codex.IsValid() ? Codex->GetWidgetFromName(Name) : nullptr; }
	FString Text(const TCHAR* Name) const
	{
		const UTextBlock* Label = Cast<UTextBlock>(Widget(Name));
		return Label ? Label->GetText().ToString() : FString();
	}
	FString DropText(const TCHAR* Name) const
	{
		FString Result;
		const UPanelWidget* Drops = Cast<UPanelWidget>(Widget(TEXT("Box_Drops")));
		if (!Drops) return Result;
		for (UWidget* Child : Drops->GetAllChildren())
		{
			const UUserWidget* Row = Cast<UUserWidget>(Child);
			const UTextBlock* Label = Row ? Cast<UTextBlock>(Row->GetWidgetFromName(Name)) : nullptr;
			if (Label) { Result += Label->GetText().ToString(); Result += TEXT("\n"); }
		}
		return Result;
	}
	bool HasGroupedDifficulties() const
	{
		const UPanelWidget* Drops = Cast<UPanelWidget>(Widget(TEXT("Box_Drops")));
		if (!Drops) return false;
		for (UWidget* Child : Drops->GetAllChildren())
		{
			const UUserWidget* Row = Cast<UUserWidget>(Child);
			const UTextBlock* Normal = Row ? Cast<UTextBlock>(Row->GetWidgetFromName(TEXT("NormalAmount"))) : nullptr;
			const UTextBlock* Hard = Row ? Cast<UTextBlock>(Row->GetWidgetFromName(TEXT("HardAmount"))) : nullptr;
			if (Normal && Hard && Normal->GetText().ToString().Contains(TEXT("%")) && Hard->GetText().ToString().Contains(TEXT("%"))) return true;
		}
		return false;
	}
	void Click(const TCHAR* Name) { if (UButton* Button = Cast<UButton>(Widget(Name))) Button->OnClicked.Broadcast(); }
	void Entry(const TCHAR* ListName, int32 Index)
	{
		UPanelWidget* List = Cast<UPanelWidget>(Widget(ListName));
		UPanelWidget* Row = List ? Cast<UPanelWidget>(List->GetChildAt(Index)) : nullptr;
		UButton* Button = Row ? Cast<UButton>(Row->GetChildAt(0)) : nullptr;
		Check(Button != nullptr, TEXT("record button exists"));
		if (Button) Button->OnClicked.Broadcast();
	}
	void Capture(const TCHAR* Name)
	{
		Check(Menu.IsValid() && Menu->GetCurrentPage() == EKnightMainMenuPage::Codex,
			TEXT("capture is the visible Codex page"));
		if (FParse::Param(FCommandLine::Get(), TEXT("KnightSkipCodexCaptures"))) return;
		FVector2D Pixels; World->GetGameViewport()->GetViewportSize(Pixels);
		UE_LOG(LogTemp, Display, TEXT("CodexCapture IMAGE %s viewport=%.0fx%.0f title=%s"), Name, Pixels.X, Pixels.Y, *Text(TEXT("Text_WorldTitle")));
		FScreenshotRequest::RequestScreenshot(FPaths::Combine(Directory, FString(Name)+TEXT(".png")), true, false);
	}
	bool Tick(float)
	{
		const double Now = FPlatformTime::Seconds();
		if (!World.IsValid() || Now > Deadline)
		{
			UE_LOG(LogTemp, Error, TEXT("CodexCapture TIMEOUT step=%d"), Step);
			FPlatformMisc::RequestExit(false); return false;
		}
		if (MotionFrame >= 0)
		{
			if (FScreenshotRequest::IsScreenshotRequested()) return true;
			// Window painting uses wall-clock DeltaTime even with Slate.UseFixedDeltaTime.
			// Advance the actual menu's Slate tick explicitly for deterministic readback frames.
			const TSharedRef<SWidget> MenuSlate=Menu->TakeWidget();
			MenuSlate->SetCanTick(false);
			MenuSlate->Tick(Menu->GetCachedGeometry(),FPlatformTime::Seconds(),1.f/60.f);
			if (MotionFrame == 45) Check(Menu->ShowPage(EKnightMainMenuPage::Codex), TEXT("motion capture opens through Home"));
			if (MotionFrame == 85) Check(Menu->RequestBack(), TEXT("motion capture closes through existing Back route"));
			if (MotionFrame >= 45 && MotionFrame < 129)
			{
				const FString Name=FString::Printf(TEXT("MotionFrame_%03d.png"),MotionFrame-45);
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(Directory,Name),true,false);
				const auto* Mask=Cast<UKnightCodexReveal>(Widget(TEXT("Reveal_Monster")));
				UE_LOG(LogTemp,Display,TEXT("CodexMotion FRAME %d dt=%.4f page=%d reveal=%.3f opacity=%.3f scan=%.3f active=%d"),
					MotionFrame-45,FApp::GetDeltaTime(),int32(Menu->GetCurrentPage()),Mask?Mask->Progress:-1,Mask?Mask->Alpha:-1,Mask?Mask->Glow:-1,Mask?Mask->bActive:false);
			}
			if (++MotionFrame >= 130)
			{
				MenuSlate->SetCanTick(true);
				Check(Menu->GetCurrentPage()==EKnightMainMenuPage::Home,TEXT("recorded cycle finishes on Home"));
				UE_LOG(LogTemp,Display,TEXT("CodexCapture COMPLETE failures=%d; fixed-step real hangar sequence, no physical input"),Failures);
				FPlatformMisc::RequestExit(false); return false;
			}
			return true;
		}
		if (Now < Next) return true;
		if (AfterCapture)
		{
			if (FScreenshotRequest::IsScreenshotRequested()) return true;
			AfterCapture(); AfterCapture = nullptr; Next = Now + 2.; return true;
		}
		if (Step == 0)
		{
			TArray<UUserWidget*> Widgets;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World.Get(), Widgets, UKnightMainMenuWidget::StaticClass(), false);
			if (Widgets.IsEmpty()) return true;
			Menu = Cast<UKnightMainMenuWidget>(Widgets[0]);
			UknightSaveSubsystem* Save = World->GetGameInstance()->GetSubsystem<UknightSaveSubsystem>();
			if (!Save || !Save->SelectFixedSlot(1)) return true;
			if (!Menu->ShowPage(EKnightMainMenuPage::Codex)) return true;
			Widgets.Reset();
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World.Get(), Widgets, UKnightCodexWidget::StaticClass(), false);
			if (Widgets.IsEmpty()) return true;
			Codex = Cast<UKnightCodexWidget>(Widgets[0]);
			World->GetFirstPlayerController()->ConsoleCommand(TEXT("r.SetRes 1920x1080w"), false);
			Check(Cast<UPanelWidget>(Widget(TEXT("Box_WorldEntries")))->GetChildrenCount() == 12, TEXT("12 reader records; source notes excluded"));
			Check(Cast<UPanelWidget>(Widget(TEXT("Box_MechEntries")))->GetChildrenCount() == 4, TEXT("4 mech records"));
			if (FParse::Param(FCommandLine::Get(),TEXT("KnightCodexMotionOnly")))
			{
				World->GetGameInstance()->GetSubsystem<UknightProgressionSubsystem>()->RecordQuestCompleted(TEXT("Quest_Janyeol_Normal"));
				Codex->SelectCategory(2); Codex->SelectBoss(TEXT("Janyeol"));
				Step=19; Next=Now+6.; return true;
			}
			Next = Now + 6.; ++Step; return true;
		}
		switch (Step)
		{
		case 1: Capture(TEXT("01_world")); AfterCapture = [this] { Entry(TEXT("Box_WorldEntries"), 2); }; break;
		case 2:
			Check(Text(TEXT("Text_WorldTitle")) == TEXT("이상 에너지의 흔적"), TEXT("entry click opens revised article"));
			Capture(TEXT("02_world_record"));
			AfterCapture = [this] {
			Cast<UScrollBox>(Widget(TEXT("Scroll_WorldEntries")))->ScrollToEnd();
			Cast<UScrollBox>(Widget(TEXT("Scroll_World")))->ScrollToEnd(); }; break;
		case 3:
			UE_LOG(LogTemp, Display, TEXT("CodexCapture SCROLL list=%.1f/%.1f body=%.1f/%.1f"),
				Cast<UScrollBox>(Widget(TEXT("Scroll_WorldEntries")))->GetScrollOffset(), Cast<UScrollBox>(Widget(TEXT("Scroll_WorldEntries")))->GetScrollOffsetOfEnd(),
				Cast<UScrollBox>(Widget(TEXT("Scroll_World")))->GetScrollOffset(), Cast<UScrollBox>(Widget(TEXT("Scroll_World")))->GetScrollOffsetOfEnd());
			Check(Cast<UScrollBox>(Widget(TEXT("Scroll_WorldEntries")))->GetScrollOffset() > 0, TEXT("long entry list scrolls"));
			Check(FMath::IsNearlyEqual(Cast<UScrollBox>(Widget(TEXT("Scroll_World")))->GetScrollOffset(),
				Cast<UScrollBox>(Widget(TEXT("Scroll_World")))->GetScrollOffsetOfEnd(), 1.f), TEXT("reader reaches final paragraph"));
			Capture(TEXT("03_world_scroll")); AfterCapture = [this] { Click(TEXT("Button_Mech")); Entry(TEXT("Box_MechEntries"), 3); }; break;
		case 4:
			Check(Cast<UWidgetSwitcher>(Widget(TEXT("Switcher_Content")))->GetActiveWidgetIndex() == 1, TEXT("mech category selected"));
			Capture(TEXT("04_mech")); AfterCapture = [this] { Click(TEXT("Button_Monster")); }; break;
		case 5:
			Check(CastChecked<UPanelWidget>(Widget(TEXT("Box_Bosses")))->GetChildrenCount() == 3
				&& !Codex->SelectBoss(TEXT("Minotaur")), TEXT("only three raid records listed; direct selection rejects archived Cheolsan"));
			Check(!Text(TEXT("Text_BossDescription")).IsEmpty() && Text(TEXT("Text_CombatTips")) == TEXT("토벌시 해금"), TEXT("observations available; combat tips locked"));
			Check(Cast<UPanelWidget>(Widget(TEXT("Box_Drops")))->GetChildrenCount() == 0, TEXT("locked drops concealed"));
			Capture(TEXT("05_monster_locked")); break;
		case 6:
			Check(World->GetGameInstance()->GetSubsystem<UknightProgressionSubsystem>()->RecordQuestCompleted(TEXT("Quest_Janyeol_Normal")), TEXT("isolated quest completion")); break;
		case 7:
			Check(!Text(TEXT("Text_CombatTips")).IsEmpty() && Text(TEXT("Text_CombatTips")) != TEXT("토벌시 해금"), TEXT("open codex refreshes after successful save"));
			Check(Cast<UPanelWidget>(Widget(TEXT("Box_Drops")))->GetChildrenCount() == 8,
				TEXT("Janyeol quest drops display while raid rewards are empty"));
			Check(HasGroupedDifficulties() && DropText(TEXT("Text_Details")).Contains(TEXT("머리 파괴")),
				TEXT("repeated Janyeol items retain difficulty and part sources"));
			Capture(TEXT("06_monster_unlocked"));
			AfterCapture = [this] { Cast<UScrollBox>(Widget(TEXT("Scroll_BossDetail")))->ScrollToEnd(); }; break;
		case 8:
			Capture(TEXT("07_monster_drops"));
			AfterCapture = [this] {
			Codex->SelectBoss(TEXT("Janhyang"));
			Check(Text(TEXT("Text_CombatTips")) == TEXT("토벌시 해금"), TEXT("only completed boss unlocks"));
			Codex->SelectBoss(TEXT("Janyeol"));
			World->GetFirstPlayerController()->ConsoleCommand(TEXT("r.SetRes 1280x720w"), false); }; break;
		case 9: Capture(TEXT("08_monster_720")); AfterCapture = [this] { Click(TEXT("Button_World")); Entry(TEXT("Box_WorldEntries"), 2); }; break;
		case 10: Capture(TEXT("09_world_720")); AfterCapture = [this] { Click(TEXT("Button_Mech")); Entry(TEXT("Box_MechEntries"), 3); }; break;
		case 11:
			Capture(TEXT("10_mech_720"));
			AfterCapture = [this] {
			Check(Menu->RequestBack(), TEXT("shared Back handler accepted"));
			}; break;
		case 12:
			Check(Menu->GetCurrentPage() == EKnightMainMenuPage::Home, TEXT("animated Back restores menu home"));
			Check(Menu->ShowPage(EKnightMainMenuPage::Codex), TEXT("codex reopens"));
			Check(Cast<UWidgetSwitcher>(Widget(TEXT("Switcher_Content")))->GetActiveWidgetIndex() == 1, TEXT("reentry retains mech category"));
			Click(TEXT("Button_Close"));
			break;
		case 13:
		{
			Check(Menu->GetCurrentPage() == EKnightMainMenuPage::Home, TEXT("close button during entry restores home"));
			Check(Menu->SelectQuest(KnightProgressionIds::TutorialQuest), TEXT("profile's available tutorial quest selected on stage page"));
			// Wait for the existing operation-map entrance before opening another page.
			AfterCapture = [this] {
			Check(Menu->ShowPage(EKnightMainMenuPage::Codex), TEXT("Codex returns after quest navigation settles"));
			Codex->SelectCategory(2); Codex->SelectBoss(TEXT("Janyeol"));
			Check(Cast<UPanelWidget>(Widget(TEXT("Box_Drops")))->GetChildrenCount() == 8,
				TEXT("selected tutorial quest does not replace Janyeol drops"));
			Check(World->GetGameInstance()->GetSubsystem<UknightProgressionSubsystem>()->RecordQuestCompleted(TEXT("Quest_Janhyang_Hard")),
				TEXT("record Janhyang hard clear in isolated profile"));
			Codex->SelectBoss(TEXT("Janhyang"));
			};
			break;
		}
		case 14:
			if (World->GetGameInstance()->GetSubsystem<UknightSaveSubsystem>()->IsSaveInFlight()) return true;
			Check(Cast<UPanelWidget>(Widget(TEXT("Box_Drops")))->GetChildrenCount() == 8 && HasGroupedDifficulties()
				&& DropText(TEXT("Text_Details")).Contains(TEXT("가슴 파괴")) && DropText(TEXT("Text_Details")).Contains(TEXT("꼬리 파괴")),
				TEXT("Janhyang hard clear shows its difficulty columns and parts"));
			Capture(TEXT("11_janhyang_quest_drops_720")); break;
		case 15:
			World->GetFirstPlayerController()->ConsoleCommand(TEXT("r.SetRes 2560x1080w"), false);
			Cast<UScrollBox>(Widget(TEXT("Scroll_BossDetail")))->ScrollToStart(); break;
		case 16: Capture(TEXT("12_monster_ultrawide")); AfterCapture = [this] { Click(TEXT("Button_World")); }; break;
		case 17: Capture(TEXT("13_world_ultrawide")); AfterCapture = [this] { Click(TEXT("Button_Mech")); }; break;
		case 18:
			Capture(TEXT("14_mech_ultrawide"));
			AfterCapture=[this] {
				Codex->SelectCategory(2); Codex->SelectBoss(TEXT("Janyeol"));
				World->GetFirstPlayerController()->ConsoleCommand(TEXT("r.SetRes 1920x1080w"),false);
				const FString Korean=Text(TEXT("Text_CombatTips"));
				UKismetInternationalizationLibrary::SetCurrentLanguageAndLocale(TEXT("en"),false);
				FTextLocalizationManager::Get().WaitForAsyncTasks();
				Check(!Korean.IsEmpty() && Text(TEXT("Text_CombatTips"))!=Korean,TEXT("changing game UI language updates open tactics in place"));
				Cast<UScrollBox>(Widget(TEXT("Scroll_BossObservation")))->ScrollToEnd();
			};
			break;
		case 19:
			if (!FParse::Param(FCommandLine::Get(),TEXT("KnightCodexMotionOnly"))) Capture(TEXT("15_janyeol_tactics_en"));
			break;
		case 20:
			UKismetInternationalizationLibrary::SetCurrentLanguageAndLocale(TEXT("ko"),false);
			FTextLocalizationManager::Get().WaitForAsyncTasks();
			if (FParse::Param(FCommandLine::Get(),TEXT("KnightCodexMotionCapture")))
			{
				Check(FApp::UseFixedTimeStep(),TEXT("motion sequence uses deterministic 60 Hz game ticks"));
				World->GetFirstPlayerController()->ConsoleCommand(TEXT("r.SetRes 1920x1080w"),false);
				Codex->SelectCategory(2); Codex->SelectBoss(TEXT("Janyeol")); MotionFrame=0;
				Menu->TakeWidget()->SetCanTick(false);
			}
			Codex->RequestClose(); break;
		default:
			UE_LOG(LogTemp, Display, TEXT("CodexCapture COMPLETE failures=%d; delegate/API checks, not physical input"), Failures);
			FPlatformMisc::RequestExit(false); return false;
		}
		++Step; Next = Now + 2.; return true;
	}
};

void StartCodexCapture(const TArray<FString>& Args, UWorld* World)
{
	FString Namespace;
	if (!World || Args.Num() != 1 || !FParse::Value(FCommandLine::Get(), TEXT("KnightSaveTestNamespace="), Namespace)
		|| !Namespace.StartsWith(TEXT("CodexArchive")))
	{
		UE_LOG(LogTemp, Error, TEXT("CodexCapture requires output directory and an isolated CodexArchive save namespace.")); return;
	}
	TSharedRef<FCodexCapture> Run = MakeShared<FCodexCapture>();
	Run->World = World; Run->Directory = FPaths::ConvertRelativePathToFull(Args[0]);
	Run->Deadline = FPlatformTime::Seconds()+120.;
	IFileManager::Get().MakeDirectory(*Run->Directory, true);
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float Delta) { return Run->Tick(Delta); }));
}
FAutoConsoleCommandWithWorldAndArgs CodexCaptureCommand(TEXT("knight.CodexCapture"),
	TEXT("Engine-only archive captures/checks; requires isolated CodexArchive namespace. No desktop input."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&StartCodexCapture), ECVF_Cheat);
}
#endif
