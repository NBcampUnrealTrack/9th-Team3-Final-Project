// Opt-in Editor game validation. Requires an isolated user directory AND save namespace.
#if WITH_EDITOR
#include "AbilitySystemComponent.h"
#include "AIController.h"
#include "BrainComponent.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Combat/knightTargetLockComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "LoadingScreenManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Progression/knightSaveSubsystem.h"
#include "Raid/knightRaidGameMode.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include "Screens/knightPauseMenu.h"
#include "Screens/knightSettingsScreen.h"
#include "Settings/knightGameUserSettings.h"
#include "UnrealClient.h"

namespace KnightMotionBlurCheck
{
class FObserver final : public FSceneViewExtensionBase
{
public:
	FObserver(const FAutoRegister& Auto, int32 Order, UGameInstance* Instance) : FSceneViewExtensionBase(Auto), Priority(Order), GI(Instance) {}
	int32 Priority, Frames=0, TargetFPS=0;
	float Amount=0, Max=0;
	bool Show=false, Camera=false, Realtime=false;
	TWeakObjectPtr<UGameInstance> GI;
	virtual int32 GetPriority() const override { return Priority; }
	virtual void SetupView(FSceneViewFamily& Family,FSceneView& View) override
	{
		if(!GI.IsValid()||!GI->GetGameViewportClient()||Family.RenderTarget!=GI->GetGameViewportClient()->Viewport)return;
		Amount=View.FinalPostProcessSettings.MotionBlurAmount;Max=View.FinalPostProcessSettings.MotionBlurMax;
		TargetFPS=View.FinalPostProcessSettings.MotionBlurTargetFPS;Show=Family.EngineShowFlags.MotionBlur;
		Camera=View.bCameraMotionBlur.Get(true);Realtime=Family.bRealtimeUpdate;++Frames;
	}
};
struct FRun
{
	TWeakObjectPtr<UGameInstance> GI;
	TWeakObjectPtr<UKnightSettingsWidget> Settings;
	TWeakObjectPtr<UknightPauseMenu> Pause;
	TWeakObjectPtr<UknightTargetLockComponent> Lock;
	TWeakObjectPtr<AknightMonsterCharacterBase> Boss;
	TSharedPtr<FObserver,ESPMode::ThreadSafe> Before,After;
	struct FStep {FString Name;TFunction<bool()> Fn;float Delay;};
	TArray<FStep> Steps;
	FString Out,Mode,Report,MotionName;
	int32 Step=0,Checks=0,Failures=0,MotionFrame=-1,MotionKind=0;
	double Next=0,Deadline=0;
	FVector Start;
	FRotator StartRotation;
	bool Expected=true;
	UWorld* World() const {return GI.IsValid()?GI->GetWorld():nullptr;}
	APlayerController* PC() const {return GI->GetFirstLocalPlayerController();}
	static UknightGameUserSettings* Graphics(){return UknightGameUserSettings::Get();}
	void Check(bool Good,const FString& Label)
	{
		++Checks;Failures+=!Good;Report+=FString::Printf(TEXT("%s %s\n"),Good?TEXT("PASS"):TEXT("FAIL"),*Label);
		UE_LOG(LogTemp,Display,TEXT("MotionBlurCheck %s %s"),Good?TEXT("PASS"):TEXT("FAIL"),*Label);
	}
	void Do(const FString& Name,TFunction<void()> Fn,float Delay=.6f){Steps.Add({Name,[Fn=MoveTemp(Fn)](){Fn();return true;},Delay});}
	void Wait(const FString& Name,TFunction<bool()> Fn){Steps.Add({Name,MoveTemp(Fn),.1f});}
	template<class T>T* Viewport(){TArray<UUserWidget*> W;UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World(),W,T::StaticClass(),false);for(auto* V:W)if(V->IsInViewport())return Cast<T>(V);return nullptr;}
	void Key(FKey K){FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(K,FModifierKeysState(),0,false,0,0));FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(K,FModifierKeysState(),0,false,0,0));}
	void Click(UWidget* W)
	{
		if(!W){Check(false,TEXT("button exists"));return;}
		const auto& G=W->GetCachedGeometry();const FVector2D P=G.LocalToAbsolute(G.GetLocalSize()*.5);
		TSet<FKey> Held;Held.Add(EKeys::LeftMouseButton);FPointerEvent E(0,P,P,Held,EKeys::LeftMouseButton,0,FModifierKeysState());
		FSlateApplication::Get().ProcessMouseMoveEvent(E);FSlateApplication::Get().ProcessMouseButtonDownEvent(nullptr,E);
		FSlateApplication::Get().ProcessMouseButtonUpEvent(FPointerEvent(0,P,P,TSet<FKey>(),EKeys::LeftMouseButton,0,FModifierKeysState()));
	}
	FString Value() const
	{
		TArray<FKnightSettingSection> S;Settings->GetTabSections(0,S);for(const auto& Section:S)for(const auto& I:Section.Items)if(I.Id==TEXT("MotionBlur"))return I.Value;return TEXT("missing");
	}
	void OpenHiddenSettings()
	{
		Settings=CreateWidget<UKnightSettingsWidget>(PC(),UKnightSettingsWidget::GetSharedWidgetClass());
		Settings->AddToViewport(100);Settings->Open();Settings->SetVisibility(ESlateVisibility::Hidden);
	}
	void Apply(bool Enabled)
	{
		auto C=Graphics()->GetActiveGraphics();C.bMotionBlur=Enabled;FText Why;const bool Valid=Graphics()->ValidateGraphics(C,Why);
		UE_LOG(LogTemp,Display,TEXT("MotionBlurCheck APPLY valid=%d why=%s mode=%d resolution=%s fps=%d"),Valid,*Why.ToString(),int32(C.WindowMode),*C.Resolution.ToString(),C.FrameRateLimit);
		Expected=Enabled;Settings->OptionEdited(TEXT("MotionBlur"),Enabled?UKnightSettingsWidget::OnText:UKnightSettingsWidget::OffText);Settings->Apply();
		Check(!Settings->IsDirty()&&Graphics()->IsMotionBlurEnabled()==Enabled,TEXT("UI Apply reaches saved graphics choice"));
	}
	void State(const FString& Label,bool Validate=true)
	{
		FString Detail=FString::Printf(TEXT("%s map=%s selected=%d quality=%d rawAmount=%.4f finalAmount=%.4f max=%.4f targetFPS=%d show=%d camera=%d realtime=%d frames=%d"),*Label,*World()->GetName(),Graphics()->IsMotionBlurEnabled(),IConsoleManager::Get().FindConsoleVariable(TEXT("r.MotionBlurQuality"))->GetInt(),Before->Amount,After->Amount,After->Max,After->TargetFPS,After->Show,After->Camera,After->Realtime,After->Frames);
		Report+=Detail+TEXT("\n");UE_LOG(LogTemp,Display,TEXT("MotionBlurCheck STATE %s"),*Detail);
		for(const TCHAR* Name:{TEXT("r.DefaultFeature.MotionBlur"),TEXT("r.MotionBlurQuality"),TEXT("r.MotionBlur.Amount"),TEXT("r.MotionBlur.Max"),TEXT("r.MotionBlur.Scale"),TEXT("r.MotionBlur.TargetFPS"),TEXT("sg.PostProcessQuality"),TEXT("r.AntiAliasingMethod")})
			if(auto* C=IConsoleManager::Get().FindConsoleVariable(Name))UE_LOG(LogTemp,Display,TEXT("MotionBlurCheck CVAR %s=%s flags=%x"),Name,*C->GetString(),C->GetFlags());
		if(Validate&&Mode!=TEXT("Baseline"))
		{
			Check(Graphics()->IsMotionBlurEnabled()==Expected,Label+TEXT(" stored state"));
			Check(After->Frames>0&&(Expected?(After->Amount>=.3f&&After->Max>0&&After->Show&&After->Camera):(After->Amount==0)),Label+TEXT(" final render state"));
			Check(IConsoleManager::Get().FindConsoleVariable(TEXT("r.MotionBlurQuality"))->GetInt()==(Expected?4:0),Label+TEXT(" renderer quality"));
		}
	}
	void Motion(const FString& Name,int32 Kind,bool On)
	{
		Do(Name+TEXT(" prepare"),[this,Kind,On](){Apply(On);MotionKind=Kind;Lock->ClearLockOn();PC()->GetPawn()->SetActorLocation(Start,false,nullptr,ETeleportType::TeleportPhysics);PC()->SetControlRotation(StartRotation);},2.f);
		Do(Name+TEXT(" lock"),[this,Kind](){if(Kind==2)Check(Lock->TryLockOn(),TEXT("existing lock-on selection succeeds"));},2.f);
		Do(Name+TEXT(" motion"),[this,Name](){MotionName=Name;FApp::SetFixedDeltaTime(1./60.);FApp::SetUseFixedTimeStep(true);MotionFrame=0;},0);
		Wait(Name+TEXT(" frames"),[this](){return MotionFrame<0;});
		Do(Name+TEXT(" render state"),[this,Name](){State(Name);});
	}
	void Build()
	{
		Do(TEXT("observers"),[this](){Before=FSceneViewExtensions::NewExtension<FObserver>(100,GI.Get());After=FSceneViewExtensions::NewExtension<FObserver>(-100,GI.Get());Expected=Mode!=TEXT("RestoreOff");});
		Do(TEXT("startup"),[this](){State(TEXT("startup"),Mode.StartsWith(TEXT("Restore")));});
		Do(TEXT("valid isolated display"),[this](){
			// A forced 1080p window exceeds a 1080p monitor's work area, so it is not a selectable UI resolution.
			// Use a native game window and the real desktop mode. RenderOffscreen has no monitors,
			// so the production settings validation correctly rejects Apply in that mode.
			auto C=Graphics()->GetActiveGraphics();C.WindowMode=EWindowMode::WindowedFullscreen;
			FKnightDisplayInfo D;UknightGameUserSettings::ResolveDisplay(C.DisplayID,C.DisplayIndex,D);
			C.Resolution=D.DesktopResolution;C.FrameRateLimit=60;FText Why;
			const bool Applied=Graphics()->ApplyGraphicsNow(C,nullptr,Why);
			Check(Applied,TEXT("valid test display: ")+Why.ToString());
		});
		Do(TEXT("isolated slot"),[this](){Check(GI->GetSubsystem<UknightSaveSubsystem>()->SelectFixedSlot(1),TEXT("isolated fixed slot"));});
		Wait(TEXT("slot ready"),[this](){return !GI->GetSubsystem<UknightSaveSubsystem>()->IsSaveInFlight();});
		Do(TEXT("main menu"),[this](){Check(GI->GetSubsystem<UKnightGameFlowSubsystem>()->RequestOpenMainMenu(),TEXT("existing lobby flow"));});
		Wait(TEXT("main menu ready"),[this](){return World()->GetName().Contains(TEXT("L_MainMenu"))&&!GI->GetSubsystem<ULoadingScreenManager>()->GetLoadingScreenDisplayStatus();});
		Do(TEXT("lobby state"),[this](){State(TEXT("lobby"),Mode.StartsWith(TEXT("Restore")));});
		Do(TEXT("raid"),[this](){FText Why;Check(GI->GetSubsystem<UKnightGameFlowSubsystem>()->RequestStartQuest(TEXT("Quest_0001"),Why),TEXT("existing raid route ")+Why.ToString());});
		Wait(TEXT("raid ready"),[this](){auto* G=World()->GetAuthGameMode<AknightRaidGameMode>();return G&&!G->GetTargetMonsters().IsEmpty()&&PC()&&PC()->GetPawn()&&!GI->GetSubsystem<ULoadingScreenManager>()->GetLoadingScreenDisplayStatus();});
		Do(TEXT("prepare actual scene"),[this](){
			Boss=World()->GetAuthGameMode<AknightRaidGameMode>()->GetTargetMonsters()[0];
			if(auto* AI=Cast<AAIController>(Boss->GetController()))if(AI->GetBrainComponent())AI->GetBrainComponent()->StopLogic(TEXT("motion blur isolated render check"));
			Boss->GetAbilitySystemComponent()->CancelAllAbilities();Boss->GetCharacterMovement()->DisableMovement();Boss->GetMesh()->bPauseAnims=true;
			CastChecked<ACharacter>(PC()->GetPawn())->GetCharacterMovement()->DisableMovement();PC()->GetPawn()->SetCanBeDamaged(false);PC()->GetPawn()->SetActorEnableCollision(false);
			Lock=PC()->GetPawn()->FindComponentByClass<UknightTargetLockComponent>();
			Start=Boss->GetActorLocation()+Boss->GetActorForwardVector()*2200;Start.Z=PC()->GetPawn()->GetActorLocation().Z;
			StartRotation=(Boss->GetActorLocation()-Start).Rotation();StartRotation.Pitch=-8;
			PC()->GetPawn()->SetActorLocation(Start);PC()->SetControlRotation(StartRotation);OpenHiddenSettings();
			for(TActorIterator<APostProcessVolume> V(World());V;++V)UE_LOG(LogTemp,Display,TEXT("MotionBlurCheck VOLUME %s weight=%.2f overrideAmount=%d amount=%.3f overrideMax=%d max=%.3f"),*V->GetName(),V->BlendWeight,V->Settings.bOverride_MotionBlurAmount,V->Settings.MotionBlurAmount,V->Settings.bOverride_MotionBlurMax,V->Settings.MotionBlurMax);
			if(auto* C=PC()->GetPawn()->FindComponentByClass<UCameraComponent>())UE_LOG(LogTemp,Display,TEXT("MotionBlurCheck CAMERA %s weight=%.2f overrideAmount=%d amount=%.3f max=%.3f"),*C->GetName(),C->PostProcessBlendWeight,C->PostProcessSettings.bOverride_MotionBlurAmount,C->PostProcessSettings.MotionBlurAmount,C->PostProcessSettings.MotionBlurMax);
		},2.f);
		Do(TEXT("raid loaded state"),[this](){State(TEXT("raid initial"),Mode.StartsWith(TEXT("Restore")));});
		if(Mode==TEXT("RestoreOn")){return;}
		if(Mode==TEXT("RestoreOff")){Do(TEXT("save on for next process"),[this](){Apply(true);});Do(TEXT("on saved"),[this](){State(TEXT("restore off then save on"));});return;}
		Motion(TEXT("FreeRotate_OFF"),0,false);Motion(TEXT("FreeRotate_ON"),0,true);Motion(TEXT("FreeRotate_OFF_Repeat"),0,false);
		Motion(TEXT("FreeMove_OFF"),1,false);Motion(TEXT("FreeMove_ON"),1,true);
		Motion(TEXT("LockOrbit_OFF"),2,false);Motion(TEXT("LockOrbit_ON"),2,true);
		if(Mode==TEXT("Baseline"))return;
		for(bool On:{false,true})for(int32 Quality:{0,1,3})
		{
			Do(TEXT("quality apply"),[this,On,Quality](){Apply(On);auto Choice=Graphics()->GetActiveGraphics();Choice.PostProcess=Quality;FText Why;Check(Graphics()->ApplyGraphicsNow(Choice,nullptr,Why),TEXT("post-process quality applies"));},.8f);
			Do(TEXT("quality final"),[this](){State(TEXT("after graphics quality change"));});
		}
		Do(TEXT("prepare pause"),[this](){Lock->ClearLockOn();Settings->RemoveFromParent();Settings.Reset();FSlateApplication::Get().SetAllUserFocusToGameViewport();Key(EKeys::Escape);});
		Wait(TEXT("pause mounted"),[this](){
			// CommonUI mounts the pause menu inside a layer, not directly in the viewport.
			TArray<UUserWidget*> Widgets;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World(),Widgets,UknightPauseMenu::StaticClass(),false);
			for(auto* W:Widgets)if(Cast<UknightPauseMenu>(W)->IsActivated())Pause=Cast<UknightPauseMenu>(W);
			return Pause.IsValid()&&Pause->IsVisible()&&World()->IsPaused();
		});
		Do(TEXT("pause settings"),[this](){Click(Pause->GetWidgetFromName(TEXT("Btn_Settings")));});
		Wait(TEXT("settings mounted"),[this](){Settings=Viewport<UknightSettingsScreen>();return Settings.IsValid();});
		Do(TEXT("pause off apply"),[this](){Apply(false);Check(World()->IsPaused(),TEXT("Apply keeps game paused"));});
		Do(TEXT("paused render"),[this](){State(TEXT("paused off"));Settings->OptionEdited(TEXT("MotionBlur"),UKnightSettingsWidget::OnText);Check(Settings->IsDirty()&&!Graphics()->IsMotionBlurEnabled(),TEXT("unapplied draft does not change render choice"));Settings->Revert();Check(Value()==UKnightSettingsWidget::OffText&&!Settings->IsDirty(),TEXT("Revert restores applied Off"));});
		Do(TEXT("defaults draft"),[this](){Settings->RestoreDefaults();Check(Value()==UKnightSettingsWidget::OnText&&!Graphics()->IsMotionBlurEnabled(),TEXT("defaults stages On without applying"));Settings->Revert();Apply(true);});
		Do(TEXT("pause on render"),[this](){State(TEXT("paused on"));FScreenshotRequest::RequestScreenshot(Out/TEXT("Settings_ON.png"),true,false);});
		Do(TEXT("settings back"),[this](){Settings->RequestClose();});
		Wait(TEXT("pause restored"),[this](){return !Viewport<UknightSettingsScreen>();});
		Do(TEXT("resume"),[this](){Check(World()->IsPaused(),TEXT("settings return keeps pause"));Click(Pause->GetWidgetFromName(TEXT("Btn_Resume")));});
		Do(TEXT("resumed state"),[this](){Check(!World()->IsPaused(),TEXT("resume gameplay"));State(TEXT("resumed on"));OpenHiddenSettings();Apply(false);});
		Do(TEXT("travel off"),[this](){Settings->RemoveFromParent();Settings.Reset();UGameplayStatics::OpenLevel(World(),TEXT("/Game/Knight/Maps/L_Raid02"));});
		Wait(TEXT("second map ready"),[this](){return World()->GetName().Contains(TEXT("L_Raid02"))&&PC()&&PC()->GetPawn()&&!GI->GetSubsystem<ULoadingScreenManager>()->GetLoadingScreenDisplayStatus();});
		Do(TEXT("new pawn off"),[this](){State(TEXT("map travel/new pawn off"));OpenHiddenSettings();Apply(true);},2.f);
		Do(TEXT("new map on"),[this](){State(TEXT("map travel/new pawn on"));Apply(false);});
		Do(TEXT("persist off"),[this](){State(TEXT("end saved off"));});
	}
	bool Tick(float)
	{
		const double Now=FPlatformTime::Seconds();if(!World()||Now>Deadline){Check(false,TEXT("runtime timeout"));Finish();return false;}
		if(MotionFrame>=0)
		{
			++MotionFrame;const float Angle=MotionFrame*1.5f;
			if(MotionKind==0)PC()->SetControlRotation(StartRotation+FRotator(0,Angle,0));
			else if(MotionKind==1)PC()->GetPawn()->SetActorLocation(Start+StartRotation.RotateVector(FVector(0,MotionFrame*(800.f/60),0)));
			else {FVector P=Boss->GetActorLocation()+(Start-Boss->GetActorLocation()).RotateAngleAxis(Angle,FVector::UpVector);P.Z=Start.Z;PC()->GetPawn()->SetActorLocation(P);}
			if(MotionFrame==24)FScreenshotRequest::RequestScreenshot(Out/(MotionName+TEXT(".png")),true,false);
			if(MotionFrame>=32){FApp::SetUseFixedTimeStep(false);MotionFrame=-1;}
			return true;
		}
		if(Now<Next||FScreenshotRequest::IsScreenshotRequested())return true;
		if(Step>=Steps.Num()){Finish();return false;}
		if(Steps[Step].Fn()){UE_LOG(LogTemp,Display,TEXT("MotionBlurCheck STEP %d %s"),Step,*Steps[Step].Name);Next=FPlatformTime::Seconds()+Steps[Step].Delay;Deadline=Next+240;++Step;}
		return true;
	}
	void Finish()
	{
		FApp::SetUseFixedTimeStep(false);Report+=FString::Printf(TEXT("TOTAL mode=%s checks=%d failures=%d step=%d/%d\n"),*Mode,Checks,Failures,Step,Steps.Num());
		FFileHelper::SaveStringToFile(Report,*(Out/TEXT("Results.txt")));UE_LOG(LogTemp,Display,TEXT("MotionBlurCheck COMPLETE mode=%s checks=%d failures=%d"),*Mode,Checks,Failures);
		Before.Reset();After.Reset();FPlatformMisc::RequestExit(false);
	}
};
static FAutoConsoleCommandWithWorldAndArgs Command(TEXT("knight.Rendering.CheckMotionBlur"),TEXT("Isolated MotionBlurTest: Baseline, Full, RestoreOff, RestoreOn; output folder."),FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args,UWorld* World){
	FString Dir,NS;if(!World||Args.Num()!=2||!FParse::Value(FCommandLine::Get(),TEXT("UserDir="),Dir)||!Dir.Contains(TEXT("MotionBlurTest"))||!FParse::Value(FCommandLine::Get(),TEXT("KnightSaveTestNamespace="),NS)||!NS.StartsWith(TEXT("MotionBlurTest")))return;
	auto R=MakeShared<FRun>();R->GI=World->GetGameInstance();R->Mode=Args[0];R->Out=Args[1];R->Next=FPlatformTime::Seconds()+5;R->Deadline=R->Next+240;R->Build();FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([R](float D){return R->Tick(D);}));
}));
}
#endif
