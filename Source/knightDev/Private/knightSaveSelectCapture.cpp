// Opt-in real-render save-page check. All fixture writes require a fresh isolated UserDir.
#if WITH_EDITOR
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Menu/UI/KnightSaveSlotCard.h"
#include "Menu/UI/KnightTitleMenuWidget.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "UnrealClient.h"

namespace KnightSaveSelectCapture
{
struct FRun : TSharedFromThis<FRun>
{
	TWeakObjectPtr<UGameInstance> Instance;
	FString Out, Report;
	int32 Step=0;
	double Next=0, Deadline=0;
	bool Check(bool Pass,const TCHAR* What)
	{
		Report+=FString::Printf(TEXT("%s %s\n"),Pass?TEXT("PASS"):TEXT("FAIL"),What);
		UE_LOG(LogTemp,Display,TEXT("SaveCardsCheck %s %s"),Pass?TEXT("PASS"):TEXT("FAIL"),What);
		if(!Pass) { FFileHelper::SaveStringToFile(Report,*(Out/TEXT("FAILED.txt"))); FPlatformMisc::RequestExit(false); }
		return Pass;
	}
	UKnightTitleMenuWidget* Title(UWorld* World)
	{
		TArray<UUserWidget*> Widgets; UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World,Widgets,UKnightTitleMenuWidget::StaticClass(),false);
		for(auto* W:Widgets) if(W->IsInViewport()) return Cast<UKnightTitleMenuWidget>(W); return nullptr;
	}
	void Key(FKey K)
	{
		FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(K,FModifierKeysState(),0,false,0,0));
		FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(K,FModifierKeysState(),0,false,0,0));
	}
	UKnightSaveSlotCard* Card(UKnightTitleMenuWidget* T,int32 Number)
	{
		return T?Cast<UKnightSaveSlotCard>(T->WidgetTree->FindWidget(*FString::Printf(TEXT("Button_Slot%d"),Number))):nullptr;
	}
	void Capture(UKnightTitleMenuWidget* T,const TCHAR* Name,int32 Filled)
	{
		for(int32 I=1;I<=3;++I)
		{
			auto* C=Card(T,I); if(!Check(C!=nullptr,TEXT("bound existing slot card"))) return;
			const auto& V=C->GetSlotView();
			Check((V.State==EKnightSaveSlotState::Ready)==(I<=Filled),TEXT("card occupancy matches actual isolated saves"));
			const FVector2D P=C->GetCachedGeometry().GetAbsolutePosition(), S=C->GetCachedGeometry().GetAbsoluteSize();
			Report+=FString::Printf(TEXT("%s slot=%d pos=%.1f,%.1f size=%.1f,%.1f play=%.1f stages=%d clears=%d recent=%d selected=%d\n"),Name,I,P.X,P.Y,S.X,S.Y,V.PlayTimeSeconds,V.ClearedStages,V.TotalClears,V.bActive,T->GetSelectedSlotNumber()==I);
		}
		FScreenshotRequest::RequestScreenshot(Out/Name,true,false);
	}
	void Fixture(UknightSaveSubsystem* Save,int32 Number)
	{
		Save->SelectFixedSlot(Number);
		auto* Data=Save->GetSaveGame(); Data->TotalPlayTime=Number*3789.f;
		FknightStageRecord Record; Record.ClearCount=Number+2; Data->StageRecords.Add(TEXT("Stage_0001"),Record);
		Save->RequestSave();
	}
	void Mouse(UWidget* W,int32 Action)
	{
		const FVector2D P=W->GetCachedGeometry().GetAbsolutePosition()+W->GetCachedGeometry().GetAbsoluteSize()*.5;
		TSet<FKey> Down; if(Action==1) Down.Add(EKeys::LeftMouseButton);
		FPointerEvent Event(0,P,P,Down,Action?EKeys::LeftMouseButton:EKeys::Invalid,0,FModifierKeysState());
		// A click includes pointer movement onto the target. Updating only the down/up
		// coordinates leaves SButton's hover path on the previously inspected card.
		FSlateApplication::Get().ProcessMouseMoveEvent(Event);
		if(Action==1) FSlateApplication::Get().ProcessMouseButtonDownEvent(nullptr,Event);
		else if(Action==2) FSlateApplication::Get().ProcessMouseButtonUpEvent(Event);
	}
	bool Tick(float)
	{
		const double Now=FPlatformTime::Seconds();
		if(!CheckAlive(Now)) return false;
		if(Now<Next||FScreenshotRequest::IsScreenshotRequested()) return true;
		auto* W=Instance->GetWorld(); if(!W) return true;
		auto* Flow=Instance->GetSubsystem<UKnightGameFlowSubsystem>();
		auto* Save=Instance->GetSubsystem<UknightSaveSubsystem>();
		if(!Flow||!Save||Flow->IsTravelPending()||Save->IsSaveInFlight()) return true;
		auto* T=Title(W);
		switch(Step)
		{
		case 0: if(!T)return true; Key(EKeys::Enter); break;
		case 1: Key(EKeys::Enter); break;
		case 2: if(!T||!T->ShowPage(EKnightTitlePage::SaveSelect))return true; break;
		case 3: Capture(T,TEXT("0slots_1920.png"),0); break;
		case 4: W->GetFirstPlayerController()->ConsoleCommand(TEXT("r.SetRes 2560x1440w"),false); break;
		case 5: Capture(T,TEXT("0slots_2560.png"),0); break;
		case 6: W->GetFirstPlayerController()->ConsoleCommand(TEXT("r.SetRes 1920x1080w"),false); break;
		case 7: Key(EKeys::Enter); break; // Actual keyboard activation of empty slot.
		case 8:
			if(Flow->GetCurrentFlowState()!=EKnightFlowState::MainMenu) return true;
			if(!Check(Save->GetActiveFixedSlotNumber()==1&&UGameplayStatics::DoesSaveGameExist(TEXT("KnightProgress"),0),TEXT("empty slot saved successfully before lobby arrival")))return false;
			if(!Flow->RequestOpenTitle())return false; break;
		case 9: if(!T)return true; Key(EKeys::Enter); break;
		case 10: if(!T||!T->ShowPage(EKnightTitlePage::SaveSelect))return true; break;
		case 11: Capture(T,TEXT("1slot_1920.png"),1); break;
		case 12: W->GetFirstPlayerController()->ConsoleCommand(TEXT("r.SetRes 2560x1440w"),false); break;
		case 13: Capture(T,TEXT("1slot_2560.png"),1); break;
		case 14: W->GetFirstPlayerController()->ConsoleCommand(TEXT("r.SetRes 1920x1080w"),false); Fixture(Save,2); break;
		case 15: Fixture(Save,3); break;
		case 16:
			T->ShowPage(EKnightTitlePage::SaveSelect);
			if(!Check(T->GetSelectedSlotNumber()==3,TEXT("latest actual save initially selected")))return false;
			break; // Let Slate commit the new page/focus path before sending navigation.
		case 17:
			Key(EKeys::Left);
			UE_LOG(LogTemp,Display,TEXT("SaveCardsCheck after Left selected=%d recent2=%d recent3=%d"),T->GetSelectedSlotNumber(),Card(T,2)->GetSlotView().bActive,Card(T,3)->GetSlotView().bActive);
			if(!Check(T->GetSelectedSlotNumber()==2&&Card(T,3)->GetSlotView().bActive&&!Card(T,2)->GetSlotView().bActive,TEXT("arrow selection is independent of most-recent badge")))return false;
			Capture(T,TEXT("3slots_1920.png"),3); break;
		case 18: W->GetFirstPlayerController()->ConsoleCommand(TEXT("r.SetRes 2560x1440w"),false); break;
		case 19: Capture(T,TEXT("3slots_2560.png"),3); break;
		case 20:
			Key(EKeys::Escape);
			if(!Check(T->GetCurrentPage()==EKnightTitlePage::Home,TEXT("Esc returns to title without loading a slot")))return false;
			T->ShowPage(EKnightTitlePage::SaveSelect); break;
		case 21: Key(EKeys::Left); Mouse(Card(T,1),0); break;
		case 22: Capture(T,TEXT("hover_other_2560.png"),3); break;
		case 23: Mouse(Card(T,2)->WidgetTree->FindWidget(TEXT("Button_Continue")),1); break;
		case 24: Capture(T,TEXT("pressed_continue_2560.png"),3); break;
		case 25: Mouse(Card(T,2)->WidgetTree->FindWidget(TEXT("Button_Continue")),2); break;
		case 26:
			if(Flow->GetCurrentFlowState()!=EKnightFlowState::MainMenu)return true;
			if(!Check(Save->GetActiveFixedSlotNumber()==2&&Save->GetSaveGame()->TotalPlayTime>=7578.f,TEXT("real Slate mouse continue loads correct saved slot and play time")))return false;
			FFileHelper::SaveStringToFile(Report,*(Out/TEXT("PASSED.txt"))); FPlatformMisc::RequestExit(false); return false;
		}
		++Step; Next=Now+2.5; return true;
	}
	bool CheckAlive(double Now)
	{
		return (Instance.IsValid()&&Now<Deadline)||Check(false,*FString::Printf(TEXT("timeout/lost instance step=%d"),Step));
	}
};
static FAutoConsoleCommandWithWorldAndArgs SaveSelectCaptureCommand(TEXT("knight.UI.CaptureSaveCards"),TEXT("Fresh isolated SaveCardsTest UserDir and output required."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args,UWorld* W)
	{
		FString Dir;
		UE_LOG(LogTemp,Display,TEXT("SaveCardsCheck begin world=%s args=%d saved=%s"),*GetNameSafe(W),Args.Num(),*FPaths::ProjectSavedDir());
		if(!W||Args.Num()!=1||!FParse::Value(FCommandLine::Get(),TEXT("UserDir="),Dir)||!Dir.Contains(TEXT("SaveCardsTest"))||!FPaths::ProjectSavedDir().Contains(TEXT("SaveCardsTest")))return;
		for(const TCHAR* Slot:{TEXT("KnightProgress"),TEXT("KnightProgress_Slot2"),TEXT("KnightProgress_Slot3")}) if(UGameplayStatics::DoesSaveGameExist(Slot,0)) {UE_LOG(LogTemp,Error,TEXT("SaveCardsCheck requires empty isolated saves"));return;}
		auto Run=MakeShared<FRun>(); Run->Instance=W->GetGameInstance(); Run->Out=Args[0]; Run->Deadline=FPlatformTime::Seconds()+240; Run->Next=FPlatformTime::Seconds()+6;
		IFileManager::Get().MakeDirectory(*Run->Out,true);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float Dt){return Run->Tick(Dt);}));
	}));
}
#endif
