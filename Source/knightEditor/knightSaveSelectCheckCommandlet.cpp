#include "knightSaveSelectCheckCommandlet.h"
#include "Blueprint/WidgetTree.h"
#include "CommonGameViewportClient.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/UserInterfaceSettings.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "ImageUtils.h"
#include "Input/HittestGrid.h"
#include "Interfaces/ISlateRHIRendererModule.h"
#include "Kismet/GameplayStatics.h"
#include "Menu/KnightMenuGameMode.h"
#include "Menu/UI/KnightSaveSlotCard.h"
#include "Menu/UI/KnightTitleMenuWidget.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "AssetCompilingManager.h"
#include "Slate/WidgetRenderer.h"

int32 UknightSaveSelectCheckCommandlet::Main(const FString& Params)
{
	FString Out, UserDir;
	if (!FParse::Value(*Params,TEXT("Out="),Out)
		|| !FParse::Value(FCommandLine::Get(),TEXT("UserDir="),UserDir)
		|| !UserDir.Contains(TEXT("SaveCardsTest")) || !FPaths::ProjectSavedDir().Contains(TEXT("SaveCardsTest"))
		|| !FParse::Param(FCommandLine::Get(),TEXT("AllowCommandletRendering"))) return 1;
	for (const TCHAR* Slot : {TEXT("KnightProgress"),TEXT("KnightProgress_Slot2"),TEXT("KnightProgress_Slot3")})
		if (UGameplayStatics::DoesSaveGameExist(Slot,0)) return 1;
	IFileManager::Get().MakeDirectory(*Out,true);
	if (!FSlateApplication::IsInitialized())
	{
		FSlateApplication::Create();
		FSlateApplication::Get().InitializeRenderer(FModuleManager::LoadModuleChecked<ISlateRHIRendererModule>(TEXT("SlateRHIRenderer")).CreateSlateRHIRenderer());
	}
	int32 Failures=0; FString Report;
	auto Check=[&](bool Pass,const TCHAR* What)
	{
		if(!Pass) ++Failures;
		Report+=FString::Printf(TEXT("%s %s\n"),Pass?TEXT("PASS"):TEXT("FAIL"),What);
		UE_LOG(LogTemp,Display,TEXT("SaveSelectCheck %s %s"),Pass?TEXT("PASS"):TEXT("FAIL"),What);
	};
	auto* GI=NewObject<UGameInstance>(GEngine); GI->AddToRoot(); GI->InitializeStandalone();
	auto* World=GI->GetWorld();
	TGuardValue<TSubclassOf<UGameViewportClient>> ViewportClass(GEngine->GameViewportClientClass,UCommonGameViewportClient::StaticClass());
	auto* Viewport=NewObject<UCommonGameViewportClient>(GEngine); GI->GetWorldContext()->GameViewport=Viewport; Viewport->Init(*GI->GetWorldContext(),GI,false);
	auto* Local=NewObject<ULocalPlayer>(GEngine); GI->AddLocalPlayer(Local,FPlatformUserId::CreateFromInternalId(0));
	auto* Player=World->SpawnActor<APlayerController>(); World->AddController(Player); Player->SetPlayer(Local);
	auto* Mode=World->SpawnActor<AKnightMenuGameMode>(LoadClass<AKnightMenuGameMode>(nullptr,TEXT("/Game/Knight/Blueprints/BP_GM_Title.BP_GM_Title_C")));
	FString Error; Mode->InitGame(TEXT("SaveCardsFixture"),TEXT(""),Error);
	auto* Save=GI->GetSubsystem<UknightSaveSubsystem>(); auto* Flow=GI->GetSubsystem<UKnightGameFlowSubsystem>();
	auto Drain=[&]()
	{
		const double End=FPlatformTime::Seconds()+20;
		while(Save->IsSaveInFlight()&&FPlatformTime::Seconds()<End)
		{ FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread); FTSTicker::GetCoreTicker().Tick(.01f); FPlatformProcess::Sleep(.01f); }
		Check(!Save->IsSaveInFlight(),TEXT("normal asynchronous save finished"));
	};
	auto* Title=CreateWidget<UKnightTitleMenuWidget>(Player,LoadClass<UKnightTitleMenuWidget>(nullptr,TEXT("/Game/Knight/UI/Menu/WBP_KnightTitleMenu.WBP_KnightTitleMenu_C")));
	if(!Title||!Save||!Flow) return 1;
	Title->AddToRoot(); auto Slate=Title->TakeWidget();
	// This is a standalone widget render: skip only the unrelated startup logo presentation.
	Title->EnterIntroPhase(EKnightTitleIntroPhase::Menu); Title->ShowPage(EKnightTitlePage::SaveSelect);
	auto Window=SNew(SVirtualWindow); Window->SetContent(Slate); FSlateApplication::Get().RegisterVirtualWindow(Window);
	auto* Renderer=new FWidgetRenderer(true); FHittestGrid Grid; UTextureRenderTarget2D* Target=nullptr;
	FIntPoint Size; float Scale=1;
	auto Draw=[&]() { Renderer->DrawWindow(Target,Grid,Window,Scale,FVector2D(Size),0.f); FlushRenderingCommands(); };
	auto Card=[&](int32 N) { return CastChecked<UKnightSaveSlotCard>(Title->WidgetTree->FindWidget(*FString::Printf(TEXT("Button_Slot%d"),N))); };
	auto Capture=[&](const TCHAR* Name,int32 Width,int32 Height,int32 Filled)
	{
		if(Target) Target->RemoveFromRoot(); Size={Width,Height}; Scale=GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(Size);
		Window->Resize(FVector2D(Size)); Target=FWidgetRenderer::CreateTargetFor(FVector2D(Size),TF_Bilinear,true); Target->AddToRoot();
		FAssetCompilingManager::Get().FinishAllCompilation(); GShaderCompilingManager->FinishAllCompilation(); Draw(); Draw();
		if(auto* BG=Cast<UImage>(Title->WidgetTree->FindWidget(TEXT("Img_SaveRobot"))))
		{
			const auto& G=BG->GetCachedGeometry();
			UE_LOG(LogTemp,Display,TEXT("SaveSelectCheck background resource=%s size=%s pos=%s opacity=%f brush=%s tint=%s"),*GetPathNameSafe(BG->GetBrush().GetResourceObject()),*G.GetAbsoluteSize().ToString(),*G.GetAbsolutePosition().ToString(),BG->GetRenderOpacity(),*BG->GetBrush().TintColor.GetSpecifiedColor().ToString(),*BG->GetColorAndOpacity().ToString());
		}
		for(int32 N=1;N<=3;++N)
		{
			auto* C=Card(N); const auto& V=C->GetSlotView();
			Check((V.State==EKnightSaveSlotState::Ready)==(N<=Filled),TEXT("card occupancy matches actual save files"));
			const auto& G=C->GetCachedGeometry(); const FVector2D P=G.GetAbsolutePosition(), S=G.GetAbsoluteSize();
			Check(P.X>=0&&P.Y>=0&&P.X+S.X<=Width+1&&P.Y+S.Y<=Height+1,TEXT("card within viewport bounds"));
			Check(FMath::IsNearlyEqual(S.X,480.f*Width/1920.f,2.f)&&FMath::IsNearlyEqual(S.Y,520.f*Height/1080.f,2.f),TEXT("480x520 reference card scales uniformly"));
			Report+=FString::Printf(TEXT("%s slot=%d rect=%.1f,%.1f %.1fx%.1f play=%.1f clears=%d recent=%d selected=%d\n"),Name,N,P.X,P.Y,S.X,S.Y,V.PlayTimeSeconds,V.TotalClears,V.bActive,Title->GetSelectedSlotNumber()==N);
		}
		TArray<FColor> Pixels; FReadSurfaceDataFlags Flags(RCM_UNorm); Flags.SetLinearToGamma(false);
		Check(Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels,Flags),TEXT("real UMG render readback"));
		TArray64<uint8> PNG; FImageUtils::PNGCompressImageArray(Width,Height,Pixels,PNG);
		Check(FFileHelper::SaveArrayToFile(PNG,*(Out/(FString(Name)+TEXT(".png")))),TEXT("PNG capture saved"));
	};
	Capture(TEXT("0slots_1920"),1920,1080,0); Capture(TEXT("0slots_2560"),2560,1440,0);
	if(FParse::Param(*Params,TEXT("EmptyActivation")))
	{
		Card(1)->OnClicked().Broadcast(); Card(1)->OnClicked().Broadcast();
		Check(!Flow->IsTravelPending(),TEXT("new slot waits for first save before travel")); Drain();
		Check(UGameplayStatics::DoesSaveGameExist(TEXT("KnightProgress"),0)&&Flow->IsTravelPending(),TEXT("successful first save requests existing lobby route"));
		Check(Save->GetActiveFixedSlotNumber()==1&&!UGameplayStatics::DoesSaveGameExist(TEXT("KnightProgress_Slot2"),0),TEXT("repeated activation does not select or create another slot"));
	}
	else
	{
		for(int32 N=1;N<=3;++N)
		{
			FPlatformProcess::Sleep(1.1f); // Fixed-slot recency uses filesystem timestamps, which have second precision.
			Check(Save->SelectFixedSlot(N),TEXT("create isolated fixture through existing save API"));
			auto* Data=Save->GetSaveGame(); Data->TotalPlayTime=N*3789.f;
			FknightStageRecord Record; Record.ClearCount=N+2; Data->StageRecords.Add(TEXT("Stage_0001"),Record); Save->RequestSave(); Drain();
			Title->ShowPage(EKnightTitlePage::SaveSelect);
			if(N==1) { Capture(TEXT("1slot_1920"),1920,1080,1); Capture(TEXT("1slot_2560"),2560,1440,1); }
		}
		Check(Title->GetSelectedSlotNumber()==3,TEXT("most recent actual save initially selected"));
		Title->NativeOnPreviewKeyDown(Title->GetCachedGeometry(),FKeyEvent(EKeys::Left,FModifierKeysState(),0,false,0,0));
		Check(Title->GetSelectedSlotNumber()==2&&Card(3)->GetSlotView().bActive&&!Card(2)->GetSlotView().bActive,TEXT("Left input changes selection independently of recent badge"));
		Capture(TEXT("3slots_1920"),1920,1080,3); Capture(TEXT("3slots_2560"),2560,1440,3);
		FSlateApplication::Get().SetKeyboardFocus(Card(1)->TakeWidget(),EFocusCause::Navigation); Draw();
		Capture(TEXT("focus_2560"),2560,1440,3);
		Title->NativeOnPreviewKeyDown(Title->GetCachedGeometry(),FKeyEvent(EKeys::Escape,FModifierKeysState(),0,false,0,0));
		Check(Title->GetCurrentPage()==EKnightTitlePage::Home&&!Flow->IsTravelPending(),TEXT("Esc returns to Home without loading a save"));
		Title->ShowPage(EKnightTitlePage::SaveSelect); Capture(TEXT("reopen_1920"),1920,1080,3);
		auto* Continue=CastChecked<UButton>(Card(2)->WidgetTree->FindWidget(TEXT("Button_Continue")));
		Continue->OnClicked.Broadcast(); Continue->OnClicked.Broadcast();
		Check(Flow->IsTravelPending()&&Save->GetActiveFixedSlotNumber()==2,TEXT("Continue button requests lobby with exact fixed slot; repeated input guarded"));
		Check(FMath::IsNearlyEqual(Save->GetSaveGame()->TotalPlayTime,7578.f),TEXT("existing play time preserved by continue"));
	}
	FFileHelper::SaveStringToFile(Report,*(Out/TEXT("checks.txt")));
	FSlateApplication::Get().UnregisterVirtualWindow(Window); Title->RemoveFromRoot(); BeginCleanup(Renderer); FlushRenderingCommands(); if(Target)Target->RemoveFromRoot();
	GI->Shutdown(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false); GI->RemoveFromRoot();
	UE_LOG(LogTemp,Display,TEXT("SaveSelectCheck COMPLETE failures=%d"),Failures); return Failures?1:0;
}
