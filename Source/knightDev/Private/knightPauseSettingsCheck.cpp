// Opt-in rendered regression check. All settings/profile writes require an isolated UserDir/namespace.
#if WITH_EDITOR
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "Components/Image.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "LoadingScreenManager.h"
#include "Menu/UI/KnightMainMenuWidget.h"
#include "Menu/UI/KnightTitleMenuWidget.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Progression/knightSaveSubsystem.h"
#include "Raid/knightRaidGameState.h"
#include "Screens/knightPauseMenu.h"
#include "Screens/knightSettingsScreen.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "knightPlayerController.h"

namespace KnightPauseSettingsCheck
{
struct FRun
{
	TWeakObjectPtr<UGameInstance> GI;
	TWeakObjectPtr<UknightPauseMenu> Pause;
	TWeakObjectPtr<UknightSettingsScreen> Settings;
	TWeakObjectPtr<UknightSettingsScreen> FirstSettings;
	struct FStep { FString Name; TFunction<bool()> Fn; };
	TArray<FStep> Steps;
	FString Out, Mode, Report, OriginalVolume;
	int32 Step=0, Checks=0, Failures=0, TimerTicks=0, PausedTimerTicks=0;
	double PausedTime=0;
	float RaidTime=0;
	double Next=0, StepDeadline=0, MenuReadySince=0;
	bool bOverlapReported=false;
	FTimerHandle Timer;
	UWorld* World() const { return GI.IsValid()?GI->GetWorld():nullptr; }
	AknightPlayerController* PC() const { return Cast<AknightPlayerController>(GI->GetFirstLocalPlayerController()); }
	template<class T> T* Viewport() const
	{
		TArray<UUserWidget*> Widgets; UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World(),Widgets,T::StaticClass(),false);
		for(auto* W:Widgets) if(W->IsInViewport()) return Cast<T>(W);
		return nullptr;
	}
	void Check(bool Good,const TCHAR* What)
	{
		++Checks; Failures+=!Good;
		Report+=FString::Printf(TEXT("%s %s\n"),Good?TEXT("PASS"):TEXT("FAIL"),What);
		UE_LOG(LogTemp,Display,TEXT("PauseSettingsCheck [%s:%d] %s %s"),*Mode,Step,Good?TEXT("PASS"):TEXT("FAIL"),What);
	}
	void Wait(const TCHAR* Name,TFunction<bool()> Fn) { Steps.Add({Name,MoveTemp(Fn)}); }
	void Do(const TCHAR* Name,TFunction<void()> Fn) { Wait(Name,[Fn=MoveTemp(Fn)](){Fn();return true;}); }
	void Down(FKey Key,bool Repeat=false) { FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(Key,FModifierKeysState(),0,Repeat,0,0)); }
	void Up(FKey Key) { FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(Key,FModifierKeysState(),0,false,0,0)); }
	void Key(FKey K) { Down(K); Up(K); }
	void Click(UWidget* W)
	{
		if(!W){Check(false,TEXT("pointer target exists"));return;}
		const auto& G=W->GetCachedGeometry(); const FVector2D Pos=G.LocalToAbsolute(G.GetLocalSize()*.5);
		TSet<FKey> Held; Held.Add(EKeys::LeftMouseButton);
		FPointerEvent E(0,Pos,Pos,Held,EKeys::LeftMouseButton,0,FModifierKeysState());
		FSlateApplication::Get().ProcessMouseMoveEvent(E);
		FSlateApplication::Get().ProcessMouseButtonDownEvent(nullptr,E);
		FSlateApplication::Get().ProcessMouseButtonUpEvent(FPointerEvent(0,Pos,Pos,TSet<FKey>(),EKeys::LeftMouseButton,0,FModifierKeysState()));
	}
	void Shot(const TCHAR* Name) { Do(TEXT("capture"),[this,Name](){FScreenshotRequest::RequestScreenshot(Out/(FString(Name)+TEXT(".png")),true,false);}); }
	UWidget* PauseButton(const TCHAR* Name) const { return Pause.IsValid()?Pause->GetWidgetFromName(Name):nullptr; }
	UWidget* SettingButton(const TCHAR* Name) const { return Settings.IsValid()?Settings->GetWidgetFromName(Name):nullptr; }
	bool Focused(UWidget* W) const { return W&&(W->HasUserFocus(PC())||W->HasFocusedDescendants()); }
	FString Volume() const
	{
		TArray<FKnightSettingSection> Sections; Settings->GetTabSections(2,Sections);
		for(const auto& S:Sections)for(const auto& Item:S.Items)if(Item.Id==TEXT("Master"))return Item.Value;
		return TEXT("Missing");
	}
	FKnightSettingItem FindSetting(int32 Tab, FName Id) const
	{
		TArray<FKnightSettingSection> Sections;
		Settings->GetTabSections(Tab, Sections);
		for (const auto& Section : Sections)
			for (const auto& Item : Section.Items)
				if (Item.Id == Id) return Item;
		return {};
	}
	int32 SettingNumber(int32 Tab, FName Id) const { return FCString::Atoi(*FindSetting(Tab, Id).Value); }
	void CheckTabSettings()
	{
		for (int32 Tab = 0; Tab < 4; ++Tab)
		{
			Do(TEXT("switch category and inspect background"), [this, Tab]()
			{
				Settings->SetTab(Tab);
				const auto* Backdrop = Cast<UImage>(SettingButton(TEXT("Img_Backdrop")));
				const float Alpha = Backdrop ? Backdrop->GetColorAndOpacity().A : -1.f;
				Check(Tab == 3 ? Alpha > 0.f && Alpha < 1.f : Alpha == 1.f, TEXT("category background opacity matches scene preview policy"));
				if (Pause.IsValid())
					Check(World()->IsPaused() && Pause->WidgetTree->RootWidget->GetVisibility() == ESlateVisibility::Collapsed,
						TEXT("pause menu remains hidden and gameplay stopped"));
			});
			Do(TEXT("capture category"), [this, Tab]()
			{
				FScreenshotRequest::RequestScreenshot(Out / FString::Printf(TEXT("Settings_Tab%d.png"), Tab), true, false);
			});
		}
		Do(TEXT("stage edits across all categories"), [this]()
		{
			Settings->OptionEdited(TEXT("FPS"), TEXT("30"));
			Settings->EditKeyBinding(TEXT("AttackPrimary"), EKeys::K, false);
			Settings->EditKeyBinding(TEXT("AttackPrimary"), EKeys::F9, true);
			Settings->OptionEdited(TEXT("MouseSensitivity"), TEXT("135"));
			Settings->OptionEdited(TEXT("Master"), TEXT("37"));
			Settings->OptionEdited(TEXT("Brightness"), TEXT("115"));
			Settings->OptionEdited(TEXT("Gamma"), TEXT("90"));
			Settings->OptionEdited(TEXT("FOV"), TEXT("95"));
		});
		Do(TEXT("graphics default button"), [this]() { Settings->SetTab(0); Click(SettingButton(TEXT("Btn_Defaults"))); });
		Do(TEXT("graphics reset preserves other drafts"), [this]()
		{
			Check(FindSetting(0, TEXT("FPS")).Value != TEXT("30") && FindSetting(1, TEXT("AttackPrimary")).Value == TEXT("K")
				&& FindSetting(1, TEXT("AttackPrimary")).SecondaryKey == EKeys::F9 && SettingNumber(2, TEXT("Master")) == 37
				&& SettingNumber(3, TEXT("Brightness")) == 115 && SettingNumber(3, TEXT("Gamma")) == 90,
				TEXT("graphics Defaults changes graphics and keeps keyboard, audio and calibration drafts"));
			Settings->OptionEdited(TEXT("FPS"), TEXT("30"));
			Settings->SetTab(1);
		});
		Do(TEXT("controls default button"), [this]() { Click(SettingButton(TEXT("Btn_Defaults"))); });
		Do(TEXT("controls reset preserves other drafts"), [this]()
		{
			Check(FindSetting(1, TEXT("AttackPrimary")).Value == EKeys::LeftMouseButton.ToString()
				&& !FindSetting(1, TEXT("AttackPrimary")).SecondaryKey.IsValid()
				&& SettingNumber(1, TEXT("MouseSensitivity")) == 135 && SettingNumber(0, TEXT("FPS")) == 30
				&& SettingNumber(3, TEXT("Brightness")) == 115 && SettingNumber(2, TEXT("Master")) == 37,
				TEXT("controls Defaults restores both key columns and keeps sensitivity and other tabs"));
			Settings->SetTab(3);
		});
		Do(TEXT("calibration default button"), [this]() { Click(SettingButton(TEXT("Btn_Defaults"))); });
		Do(TEXT("calibration reset and one-tab Revert"), [this]()
		{
			Check(SettingNumber(3, TEXT("Brightness")) == 100 && SettingNumber(3, TEXT("Gamma")) == 100
				&& SettingNumber(3, TEXT("FOV")) == 95 && SettingNumber(0, TEXT("FPS")) == 30 && SettingNumber(2, TEXT("Master")) == 37,
				TEXT("calibration Defaults restores brightness and gamma while retaining FOV and other drafts"));
			Settings->SetTab(0);
			Settings->Revert();
			Check(!Settings->IsCurrentTabDirty() && Settings->IsDirty() && !SettingButton(TEXT("Btn_Revert"))->GetIsEnabled()
				&& SettingNumber(2, TEXT("Master")) == 37 && SettingNumber(1, TEXT("MouseSensitivity")) == 135,
				TEXT("Revert restores only the active tab and disables that tab's Revert button"));
			for (int32 Tab = 1; Tab < 4; ++Tab) { Settings->SetTab(Tab); Settings->Revert(); }
			Check(!Settings->IsDirty(), TEXT("reverting remaining categories clears all drafts"));
		});
	}
	void CheckStopped()
	{
		Check(World()->IsPaused()&&Pause.IsValid()&&Pause->IsActivated(),TEXT("pause owner stays active and world paused"));
		Check(FMath::IsNearlyEqual(World()->GetTimeSeconds(),PausedTime,1.e-6)&&TimerTicks==PausedTimerTicks,TEXT("world clock and ordinary gameplay timer stay stopped"));
		UE_LOG(LogTemp,Display,TEXT("PauseSettingsCheck CLOCK current=%.9f baseline=%.9f timer=%d baselineTimer=%d"),World()->GetTimeSeconds(),PausedTime,TimerTicks,PausedTimerTicks);
		if(auto* State=World()->GetGameState<AknightRaidGameState>())
			Check(FMath::IsNearlyEqual(State->GetElapsedRaidTime(),RaidTime),TEXT("raid elapsed timer stays stopped"));
	}
	void CheckReturned()
	{
		CheckStopped();
		Check(!Viewport<UknightSettingsScreen>()&&Pause->IsVisible()&&Pause->GetIsEnabled(),TEXT("settings removed and full pause menu restored"));
		Check(PC()->bShowMouseCursor&&Focused(PauseButton(TEXT("Btn_Settings"))),TEXT("cursor and focus return to pause Settings action"));
	}
	void OpenPause()
	{
		Do(TEXT("gameplay Escape"),[this](){FSlateApplication::Get().SetAllUserFocusToGameViewport();Key(EKeys::Escape);});
		Wait(TEXT("pause active"),[this](){
			TArray<UUserWidget*> W;UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World(),W,UknightPauseMenu::StaticClass(),false);
			for(auto* P:W)if(Cast<UknightPauseMenu>(P)->IsActivated())Pause=Cast<UknightPauseMenu>(P);
			return Pause.IsValid()&&Pause->IsVisible()&&World()->IsPaused();
		});
		Do(TEXT("freeze baseline"),[this](){PausedTime=World()->GetTimeSeconds();PausedTimerTicks=TimerTicks;
			if(auto* S=World()->GetGameState<AknightRaidGameState>())RaidTime=S->GetElapsedRaidTime();
		});
	}
	void OpenSettings()
	{
		Do(TEXT("pause Settings pointer click"),[this](){Click(PauseButton(TEXT("Btn_Settings")));});
		Wait(TEXT("settings mounted"),[this](){Settings=Viewport<UknightSettingsScreen>();return Settings.IsValid();});
		Do(TEXT("settings isolation"),[this](){
			CheckStopped();
			Check(Pause->WidgetTree->RootWidget->GetVisibility()==ESlateVisibility::Collapsed&&Pause->GetRenderOpacity()==0.f
				&&Pause->GetVisibility()==ESlateVisibility::SelfHitTestInvisible,TEXT("entire pause content collapsed, transparent and non-hit-testable"));
			Check(PC()->bShowMouseCursor&&Settings->HasFocusedDescendants(),TEXT("visible settings owns cursor and focus"));
			if(!FirstSettings.IsValid())FirstSettings=Settings;
			Check(Settings==FirstSettings,TEXT("same settings instance reused"));
			Pause->Resume();PC()->PauseMenuRequestHandler.ExecuteIfBound();
			CheckStopped(); // stale direct/controller resume cannot bypass the hidden menu
		});
	}
	void BuildPause()
	{
		Wait(TEXT("raid gameplay ready"),[this](){const auto* Raid=World()->GetGameState<AknightRaidGameState>();
			return PC()&&PC()->GetPawn()&&PC()->PauseMenuRequestHandler.IsBound()&&!World()->IsPaused()
				&&Raid&&Raid->GetRaidPhase()==EknightRaidPhase::Combat
				&&!GI->GetSubsystem<ULoadingScreenManager>()->GetLoadingScreenDisplayStatus();});
		Do(TEXT("start ordinary gameplay timer"),[this](){World()->GetTimerManager().SetTimer(Timer,FTimerDelegate::CreateLambda([this](){++TimerTicks;}),.1f,true);});
		OpenPause();Shot(TEXT("01_Pause"));OpenSettings();Shot(TEXT("02_Settings_GameOnlyBehind"));
		CheckTabSettings();
		Do(TEXT("edit draft volume"),[this](){Settings->SetTab(2);OriginalVolume=Volume();Settings->OptionEdited(TEXT("Master"),TEXT("37"));Check(Settings->IsDirty(),TEXT("volume edit creates unapplied draft"));});
		Do(TEXT("Apply pointer click"),[this](){Click(SettingButton(TEXT("Btn_Apply")));});
		Do(TEXT("Apply result and second draft"),[this](){Check(!Settings->IsDirty()&&FCString::Atof(*Volume())==37.f,TEXT("Apply stores volume once and clears dirty state"));Settings->OptionEdited(TEXT("Master"),TEXT("12"));});
		Do(TEXT("Revert pointer click"),[this](){Click(SettingButton(TEXT("Btn_Revert")));});
		Do(TEXT("Revert result"),[this](){Check(!Settings->IsDirty()&&FCString::Atof(*Volume())==37.f,TEXT("Revert restores applied value without closing/unpausing"));CheckStopped();});
		Shot(TEXT("03_Settings_AppliedReverted"));
		Do(TEXT("Back pointer click"),[this](){Click(SettingButton(TEXT("Btn_Back")));});
		Wait(TEXT("Back finishes exit"),[this](){return !Viewport<UknightSettingsScreen>();});
		Do(TEXT("Back restored pause"),[this](){CheckReturned();});Shot(TEXT("04_Pause_Restored"));
		OpenSettings();
		Do(TEXT("stored volume and restore original"),[this](){Check(FCString::Atof(*Volume())==37.f,TEXT("applied volume persists across settings reopening"));Settings->OptionEdited(TEXT("Master"),OriginalVolume);Settings->Apply();Settings->FocusSettings();});
		Do(TEXT("row keyboard focus"),[this](){Key(EKeys::Down);});
		Do(TEXT("Escape down and repeated closing requests"),[this](){Down(EKeys::Escape);Check(Settings->IsClosing(),TEXT("one Escape from a settings row starts closing"));Down(EKeys::Escape,true);Settings->RequestClose();});
		Wait(TEXT("Escape finishes exit"),[this](){return !Viewport<UknightSettingsScreen>();});
		Do(TEXT("Escape held after exit"),[this](){Down(EKeys::Escape,true);CheckReturned();Up(EKeys::Escape);});
		Do(TEXT("Escape release remains paused"),[this](){CheckReturned();});
		Shot(TEXT("05_Pause_AfterHeldEscape"));
		Do(TEXT("fresh Escape resumes"),[this](){Key(EKeys::Escape);});
		Do(TEXT("game resumed"),[this](){Check(!World()->IsPaused()&&!Pause->IsActivated()&&TimerTicks>PausedTimerTicks,TEXT("separate fresh Escape resumes gameplay and timer"));Check(!PC()->bShowMouseCursor,TEXT("resume restores gameplay cursor policy"));});
		OpenPause();OpenSettings();
		Do(TEXT("gamepad Back down"),[this](){Down(EKeys::Gamepad_FaceButton_Right);Down(EKeys::Gamepad_FaceButton_Right,true);});
		Wait(TEXT("gamepad closes settings"),[this](){return !Viewport<UknightSettingsScreen>();});
		Do(TEXT("gamepad Back held"),[this](){Down(EKeys::Gamepad_FaceButton_Right,true);CheckReturned();Up(EKeys::Gamepad_FaceButton_Right);});
		Do(TEXT("Resume pointer click"),[this](){Click(PauseButton(TEXT("Btn_Resume")));});
		Do(TEXT("pointer Resume works"),[this](){Check(!World()->IsPaused()&&!Pause->IsActivated()&&TimerTicks>PausedTimerTicks,TEXT("Resume click restarts gameplay after repeated settings entry"));});
		Shot(TEXT("06_Resumed_Gameplay"));
	}
	void BuildMenu()
	{
		Wait(TEXT("title ready"),[this](){auto* T=Viewport<UKnightTitleMenuWidget>();if(!T)return false;
			if(auto* Intro=T->GetWidgetFromName(TEXT("Panel_Intro"));Intro&&Intro->IsVisible()){Key(EKeys::Enter);return false;}return true;});
		if(Mode==TEXT("Lobby"))
		{
			Do(TEXT("isolated lobby profile"),[this](){Check(GI->GetSubsystem<UknightSaveSubsystem>()->SelectFixedSlot(1),TEXT("select isolated fixed slot"));});
			Wait(TEXT("new profile saved"),[this](){return !GI->GetSubsystem<UknightSaveSubsystem>()->IsSaveInFlight();});
			Do(TEXT("lobby travel"),[this](){Check(GI->GetSubsystem<UKnightGameFlowSubsystem>()->RequestOpenMainMenu(),TEXT("existing main-menu route accepted"));});
			Wait(TEXT("lobby ready"),[this](){
				if(!Viewport<UKnightMainMenuWidget>()||GI->GetSubsystem<ULoadingScreenManager>()->GetLoadingScreenDisplayStatus())
				{MenuReadySince=0;return false;}
				if(MenuReadySince==0)MenuReadySince=FPlatformTime::Seconds();
				return FPlatformTime::Seconds()-MenuReadySince>2.5;
			});
		}
		Do(TEXT("menu settings pointer click"),[this](){UUserWidget* Menu=Mode==TEXT("Title")?static_cast<UUserWidget*>(Viewport<UKnightTitleMenuWidget>()):Viewport<UKnightMainMenuWidget>();Click(Menu?Menu->GetWidgetFromName(TEXT("Button_Settings")):nullptr);});
		Wait(TEXT("menu settings ready"),[this](){Settings=Viewport<UknightSettingsScreen>();return Settings.IsValid();});
		Shot(TEXT("01_Menu_Settings"));
		if (Mode == TEXT("Lobby")) CheckTabSettings();
		Do(TEXT("menu Escape"),[this](){Settings->FocusSettings();Down(EKeys::Escape);});
		Wait(TEXT("menu return"),[this](){return !Viewport<UknightSettingsScreen>();});
		Do(TEXT("correct menu restored"),[this](){
			UUserWidget* Menu=nullptr;bool Home=false;
			if(Mode==TEXT("Title")){auto* T=Viewport<UKnightTitleMenuWidget>();Menu=T;Home=T&&T->GetCurrentPage()==EKnightTitlePage::Home;}
			else{auto* M=Viewport<UKnightMainMenuWidget>();Menu=M;Home=M&&M->GetCurrentPage()==EKnightMainMenuPage::Home;}
			Check(Home&&!World()->IsPaused()&&Menu&&Focused(Menu->GetWidgetFromName(TEXT("Button_Settings"))),TEXT("original menu/focus restored with no pause menu"));Up(EKeys::Escape);
		});Shot(TEXT("02_Menu_Restored"));
	}
	bool Tick(float)
	{
		const double Now=FPlatformTime::Seconds();
		if(!World()||Now>StepDeadline){Check(false,TEXT("runtime step timeout"));Finish();return false;}
		if(Mode==TEXT("Pause")&&Settings.IsValid()&&Settings->IsInViewport()&&Pause.IsValid()
			&&((Pause->IsVisible()&&Pause->GetRenderOpacity()>0.f)||!World()->IsPaused())&&!bOverlapReported)
		{bOverlapReported=true;Check(false,TEXT("no paused-menu overlap or unpaused frame while settings mounted"));}
		if(Now<Next||FScreenshotRequest::IsScreenshotRequested())return true;
		if(Step>=Steps.Num()){Finish();return false;}
		if(Steps[Step].Fn())
		{UE_LOG(LogTemp,Display,TEXT("PauseSettingsCheck STEP %d %s"),Step,*Steps[Step].Name);++Step;Next=Now+.7;StepDeadline=Now+180;}
		return true;
	}
	void Finish()
	{
		if(World())World()->GetTimerManager().ClearTimer(Timer);
		Report+=FString::Printf(TEXT("TOTAL checks=%d failures=%d step=%d/%d\n"),Checks,Failures,Step,Steps.Num());
		FFileHelper::SaveStringToFile(Report,*(Out/TEXT("Results.txt")));
		UE_LOG(LogTemp,Display,TEXT("PauseSettingsCheck COMPLETE mode=%s checks=%d failures=%d step=%d/%d"),*Mode,Checks,Failures,Step,Steps.Num());
		FPlatformMisc::RequestExit(false);
	}
};

static FAutoConsoleCommandWithWorldAndArgs Command(TEXT("knight.UI.CheckPauseSettings"),TEXT("Isolated PauseSettingsTest only: output-folder Pause|Title|Lobby"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args,UWorld* World)
	{
		FString UserDir,Namespace;
		if(!World||Args.Num()!=2||!FParse::Value(FCommandLine::Get(),TEXT("UserDir="),UserDir)||!UserDir.Contains(TEXT("PauseSettingsTest"))
			||!FParse::Value(FCommandLine::Get(),TEXT("KnightSaveTestNamespace="),Namespace)||!Namespace.StartsWith(TEXT("PauseSettingsTest")))return;
		if(Args[1]!=TEXT("Pause")&&Args[1]!=TEXT("Title")&&Args[1]!=TEXT("Lobby"))return;
		auto Run=MakeShared<FRun>();Run->GI=World->GetGameInstance();Run->Out=Args[0];Run->Mode=Args[1];Run->StepDeadline=FPlatformTime::Seconds()+240;
		IFileManager::Get().MakeDirectory(*Run->Out,true);
		if(Run->Mode==TEXT("Pause"))Run->BuildPause();else Run->BuildMenu();
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float Delta){return Run->Tick(Delta);}));
	}));
}
#endif
