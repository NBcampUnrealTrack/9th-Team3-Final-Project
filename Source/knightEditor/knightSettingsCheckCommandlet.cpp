#include "knightSettingsCheckCommandlet.h"
#include "Blueprint/WidgetTree.h"
#include "Components/TextBlock.h"
#include "GameFramework/ForceFeedbackEffect.h"
#include "GenericPlatform/InputDeviceRegistry.h"
#include "Input/knightInputGlyph.h"
#include "Input/knightInputPromptDevice.h"
#include "Settings/KnightSettingsExitTransition.h"
#include "Components/WidgetSwitcher.h"
#include "Components/CanvasPanel.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/WorldSettings.h"
#include "Screens/knightSettingsScreen.h"
#include "Widgets/knightSettingRow.h"
#include "Widgets/knightSettingDropdownList.h"
#include "Settings/knightSettingsSubsystem.h"
#include "Settings/knightSharedSettings.h"
#include "CommonTextBlock.h"
#include "CommonGameViewportClient.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/PanelWidget.h"
#include "Components/ScrollBox.h"
#include "Components/Slider.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/UserInterfaceSettings.h"
#include "GameFramework/PlayerController.h"
#include "Framework/Application/SlateApplication.h"
#include "Interfaces/ISlateRHIRendererModule.h"
#include "Widgets/SVirtualWindow.h"
#include "Slate/WidgetRenderer.h"
#include "Input/HittestGrid.h"
#include "ImageUtils.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "RenderingThread.h"

int32 UknightSettingsCheckCommandlet::Main(const FString& Params)
{
    FString UserDir, Out;
    if (!FParse::Value(FCommandLine::Get(),TEXT("UserDir="),UserDir) || !UserDir.Contains(TEXT("SettingsStatic"))
        || !FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()).Contains(TEXT("SettingsStatic"))
        || !FParse::Value(*Params,TEXT("Out="),Out) || !FParse::Param(FCommandLine::Get(),TEXT("AllowCommandletRendering"))) return 1;
    IFileManager::Get().MakeDirectory(*Out,true);
    int32 Checks=0, Failures=0;
    auto Check=[&](bool Pass,const TCHAR* What) { ++Checks; Failures+=!Pass; UE_LOG(LogTemp,Display,TEXT("SettingsStatic %s %s"),Pass?TEXT("PASS"):TEXT("FAIL"),What); };
    if (!FSlateApplication::IsInitialized())
    {
        FSlateApplication::Create();
        FSlateApplication::Get().InitializeRenderer(FModuleManager::LoadModuleChecked<ISlateRHIRendererModule>(TEXT("SlateRHIRenderer")).CreateSlateRHIRenderer());
    }
    auto* GI=NewObject<UGameInstance>(GEngine); GI->AddToRoot(); GI->InitializeStandalone();
    UWorld* World=GI->GetWorld();
    // Actor RPCs such as ClientPlayForceFeedback are ignored before actor initialization.
    World->InitializeActorsForPlay(FURL());
    TGuardValue<TSubclassOf<UGameViewportClient>> ViewportClass(GEngine->GameViewportClientClass,UCommonGameViewportClient::StaticClass());
    auto* UI=GetMutableDefault<UUserInterfaceSettings>();
    TGuardValue<decltype(UI->HardwareCursors)> Cursors(UI->HardwareCursors,{});
    auto* Viewport=NewObject<UCommonGameViewportClient>(GEngine); GI->GetWorldContext()->GameViewport=Viewport;
    Viewport->Init(*GI->GetWorldContext(),GI,false);
    auto* Local=NewObject<ULocalPlayer>(GEngine); GI->AddLocalPlayer(Local,FPlatformUserId::CreateFromInternalId(0));
    auto* Player=World->SpawnActor<APlayerController>(); World->AddController(Player); Player->SetPlayer(Local);
    auto* Store=Local->GetSubsystem<UknightSettingsSubsystem>();
    auto* Personal=Store?Store->GetSharedSettings():nullptr;
    Check(UknightGameUserSettings::Get()!=nullptr && Personal,TEXT("configured game settings and local settings store exist"));
    if (!Personal) return 1;
    const FString PreviousPreview = Store->GetPreviewLanguage();
    const FString PreviousDubbing = Personal->DubbingCulture;
    Store->SetPreviewLanguage(TEXT("ko-KR"));
    Personal->DubbingCulture = TEXT("ko");
    Store->ApplyAudioSettings();
    Check(Store->GetPreviewLanguage() == TEXT("en") && Personal->DubbingCulture == TEXT("en"),
        TEXT("legacy Korean display and voice settings fall back to English"));
    Store->SetPreviewLanguage(PreviousPreview);
    Personal->DubbingCulture = PreviousDubbing;
    Store->ApplyAudioSettings();
    auto* Screen=CreateWidget<UknightSettingsScreen>(Player,UKnightSettingsWidget::GetSharedWidgetClass());
    if (!Screen)return 1; Screen->AddToRoot();
    TSharedRef<SVirtualWindow> Window=SNew(SVirtualWindow); Window->SetContent(Screen->TakeWidget()); FSlateApplication::Get().RegisterVirtualWindow(Window);
    auto* Renderer=new FWidgetRenderer(true); FHittestGrid Grid; UTextureRenderTarget2D* Target=nullptr; FIntPoint Extent; float Scale=1;
    auto Draw=[&]() { ++GFrameCounter; Renderer->DrawWindow(Target,Grid,Window,Scale,FVector2D(Extent),0); FlushRenderingCommands(); };
    auto Resize=[&](FIntPoint Size)
    {
        if(Target)Target->RemoveFromRoot(); Extent=Size; Scale=UI->GetDPIScaleBasedOnSize(Size); Window->Resize(FVector2D(Size));
        Target=NewObject<UTextureRenderTarget2D>(); Target->AddToRoot(); Target->TargetGamma=1;
        Target->InitCustomFormat(Size.X,Size.Y,PF_FloatRGBA,true); Target->UpdateResourceImmediate(true); Draw(); Draw();
    };
    auto Capture=[&](const FString& Name)
    {
        Draw(); Draw(); TArray<FLinearColor> Linear; TArray<FColor> Pixels;
        Check(Target->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(Linear,FReadSurfaceDataFlags(RCM_MinMax)),TEXT("real Slate RHI readback"));
        for(const auto& P:Linear)Pixels.Add(P.ToFColor(false)); TArray64<uint8> PNG;
        if(Name.EndsWith(TEXT("_299")))
            Check(!Pixels.ContainsByPredicate([](const FColor& P){return P.R||P.G||P.B;}),TEXT("final real rendered frame contains no residual cores, outlines or text"));
        FImageUtils::PNGCompressImageArray(Extent.X,Extent.Y,Pixels,PNG);
        Check(FFileHelper::SaveArrayToFile(PNG,*(Out/(Name+TEXT(".png")))),TEXT("render saved"));
    };
    auto Row=[&](FName Id)->UknightSettingRow* { for(UknightSettingRow* R:Screen->Rows)if(R->GetItem().Id==Id)return R;return nullptr; };
    auto Press=[&](FKey Key) { return Screen->NativeOnPreviewKeyDown(Screen->GetCachedGeometry(),FKeyEvent(Key,FModifierKeysState(),0,false,0,0)); };
    Resize({1920,1080}); Screen->Open(); Draw();
    Check(!Screen->IsDirty()&&!Screen->Btn_Apply->GetIsEnabled()&&!Screen->Btn_Revert->GetIsEnabled(),TEXT("open is read-only; Apply and Revert reflect a clean draft"));
    const auto CheckLanguages = [&](FName Id, const TArray<FString>& Expected)
    {
        const auto* Selector = Row(Id);
        Check(Selector && Selector->GetItem().Options == Expected && Expected.Contains(Selector->GetItem().Value),
            Id == TEXT("Language") ? TEXT("display offers English, Japanese and both Chinese scripts")
                                   : TEXT("voice offers English, Japanese and Chinese"));
        Screen->OptionEdited(Id, TEXT("ko"));
        Check(!Screen->IsDirty(), TEXT("a stale Korean option cannot be applied"));
    };
    CheckLanguages(TEXT("Language"), {TEXT("en"), TEXT("ja"), TEXT("zh-Hans"), TEXT("zh-Hant")});
    Screen->SetTab(2);
    CheckLanguages(TEXT("Dubbing"), {TEXT("en"), TEXT("ja"), TEXT("zh-Hans")});
    Screen->SetTab(0);
    Check(Screen->GetWidgetFromName(TEXT("Row_TopTabs")) && !Screen->GetWidgetFromName(TEXT("VerticalBox_Tabs")),TEXT("only the horizontal tab navigation exists"));
    Screen->FocusLevel(false); Draw();
    Check(Screen->GetTabButton(0)->HasFocusedDescendants(),TEXT("initial category accepts Slate keyboard focus"));
    Press(EKeys::Gamepad_DPad_Right); Draw();
    Check(Screen->GetCurrentTab()==1,TEXT("controller right navigates horizontal tabs"));
    Screen->GetTabButton(1)->OnTabEntered.ExecuteIfBound(); Draw();
    Check(Screen->Rows.Num()>0&&Screen->Rows[0]->HasFocusedDescendants(),TEXT("Down delegate enters first available setting"));
    if(Screen->Rows.Num()>1)
    {
        const int32 DirtyBefore=Screen->GetDirtyCount();
        Screen->Rows[1]->NativeOnHovered();
        Check(Screen->DetailRow.Get()==Screen->Rows[1],TEXT("mouse hover updates the active description"));
        Screen->Rows[0]->NativeOnPreviewKeyDown(Screen->Rows[0]->GetCachedGeometry(),FKeyEvent(EKeys::LeftShift,FModifierKeysState(),0,false,0,0));
        Check(Screen->DetailRow.Get()==Screen->Rows[0]&&Screen->GetDirtyCount()==DirtyBefore,TEXT("keyboard retakes description without changing a value"));
    }
    Screen->FocusFooter(); Draw(); Check(Screen->Btn_Defaults->HasFocusedDescendants(),TEXT("fixed footer is keyboard reachable"));
    Press(EKeys::Gamepad_DPad_Up); Draw(); Check(Screen->GetTabButton(1)->HasFocusedDescendants(),TEXT("controller up returns from footer to category"));
    auto* Prompts = Local->GetSubsystem<UknightInputPromptDevice>();
    auto* Strength = Row(TEXT("VibrationScale"));
    auto* Icons = Row(TEXT("ButtonIcons"));
    Check(Prompts && Row(TEXT("VibrationEnabled")) && Strength && Strength->Slider_Value
        && Icons && Icons->GetItem().Options.Num() == 5, TEXT("controls offer vibration, intensity and five icon choices"));
    const bool Reload=FParse::Param(*Params,TEXT("Reload"));
    if(Reload)
    {
        Check(FMath::IsNearlyEqual(Personal->MasterVolume,.37f)&&FMath::IsNearlyEqual(Personal->Brightness,1.09f)&&FMath::IsNearlyEqual(Personal->Gamma,.94f),TEXT("normal save pipeline persists across a fresh process"));
        Check(Personal->bVibrationEnabled && FMath::IsNearlyEqual(Personal->VibrationScale, .42f)
            && Player->bForceFeedbackEnabled && FMath::IsNearlyEqual(Player->ForceFeedbackScale, .42f)
            && Personal->ButtonIcons == EKnightButtonIconMode::SwitchPro && Prompts && Prompts->ShouldShowGamepad()
            && Prompts->GetGamepadName() == TEXT("SwitchPro"), TEXT("saved vibration and icon mode reach a new player controller on launch"));
    }
    else
    {
        if (Prompts && Strength && Strength->Slider_Value && Icons)
        {
            const FInputDeviceId DeviceId = IPlatformInputDeviceMapper::Get().GetPrimaryInputDeviceForUser(Local->GetPlatformUserId());
            auto SimulateInput = [DeviceId, Local](FName Hardware)
            {
                const FKey Key = Hardware.IsNone() ? EKeys::LeftShift : EKeys::Gamepad_RightThumbstick;
                FInputDeviceDescriptor Descriptor;
                Descriptor.HardwareDeviceHandle = DeviceId;
                Descriptor.HardwareDeviceIdentifier = Hardware;
                FInputDeviceRegistry::SetSimulatedDescriptor(DeviceId, Descriptor);
                const FKeyEvent Event(Key, FModifierKeysState(), DeviceId, false, 0, 0, Local->GetControllerId());
                FSlateApplication::Get().ProcessKeyDownEvent(Event);
                FSlateApplication::Get().ProcessKeyUpEvent(Event);
                FInputDeviceRegistry::ClearSimulatedDescriptor(DeviceId);
            };
            SimulateInput(TEXT("SwitchPro"));
            Check(Prompts->IsGamepad() && Prompts->ShouldShowGamepad() && Prompts->GetGamepadName() == TEXT("SwitchPro"),
                TEXT("Auto recognizes Switch Pro on the first pad event"));
            SimulateInput(TEXT("DualSense"));
            Check(Prompts->GetGamepadName() == TEXT("PS5"), TEXT("Auto follows a swap to DualSense"));
            SimulateInput(TEXT("XInputController"));
            Check(Prompts->GetGamepadName() == TEXT("Xbox"), TEXT("Auto follows a swap to XInput"));
            SimulateInput(NAME_None);
            Check(!Prompts->IsGamepad() && !Prompts->ShouldShowGamepad(), TEXT("Auto returns to keyboard prompts"));
            const bool bWasUsingPad = Prompts->IsGamepad();
            Check(Personal->bVibrationEnabled && FMath::IsNearlyEqual(Personal->VibrationScale, 1.f)
                && Personal->ButtonIcons == EKnightButtonIconMode::Auto && Prompts->ShouldShowGamepad() == bWasUsingPad,
                TEXT("gamepad settings default to full strength and automatic input prompts"));
            const auto CheckIconText = [&](const TCHAR* Mode)
            {
                const auto* Selector = Row(TEXT("ButtonIcons"));
                if (!Selector) { Check(false, TEXT("button icon selector present")); return; }
                const auto& Item = Selector->GetItem();
                const int32 Index = Item.Options.IndexOfByKey(Mode);
                Check(Item.Value == Mode && Item.OptionLabels.IsValidIndex(Index) && Selector->Txt_Value
                    && Selector->Txt_Value->IsVisible() && !Selector->Txt_Value->GetText().IsEmpty()
                    && Selector->Txt_Value->GetText().EqualTo(Item.OptionLabels[Index]),
                    TEXT("Auto and Keyboard keep their localized text in the icon selector"));
            };
            CheckIconText(TEXT("Auto"));
            Screen->HandleRowFocused(Strength, true);
            Screen->Scroll_Rows->ScrollWidgetIntoView(Strength, false, EDescendantScrollDestination::Center);
            Capture(TEXT("Gamepad_Default_1920x1080"));
            const auto* Shake = Row(TEXT("CameraShake"));
            Check(Shake && Shake->Txt_Value && Strength->Txt_Value
                && Strength->Txt_Value->GetText().EqualTo(FText::AsNumber(100))
                && Strength->Txt_Value->GetText().EqualTo(Shake->Txt_Value->GetText()),
                TEXT("vibration and camera shake show the same plain number at full strength"));
            Strength->Slider_Value->OnValueChanged.Broadcast(42.f);
            Screen->OptionEdited(TEXT("VibrationEnabled"), UKnightSettingsWidget::OffText);
            Screen->OptionEdited(TEXT("ButtonIcons"), TEXT("SwitchPro"));
            Check(!Strength->GetIsEnabled() && FMath::IsNearlyEqual(Screen->DraftPersonal->VibrationScale, .42f)
                && Screen->GetDirtyCount() == 3 && Screen->IsCurrentTabDirty() && Screen->Btn_Apply->GetIsEnabled(),
                TEXT("vibration off disables the slider and keeps its draft strength"));
            Check(Personal->bVibrationEnabled && Personal->ButtonIcons == EKnightButtonIconMode::Auto
                && Player->bForceFeedbackEnabled && Prompts->ShouldShowGamepad() == bWasUsingPad,
                TEXT("gamepad edits stay in the draft until Apply"));
            Player->ClientPlayForceFeedback(NewObject<UForceFeedbackEffect>(Player));
            Check(!Player->ActiveForceFeedbackEffects.IsEmpty(), TEXT("feedback active before disabling vibration"));
            Screen->Apply();
            Check(!Screen->IsDirty() && !Personal->bVibrationEnabled && !Player->bForceFeedbackEnabled
                && Player->ActiveForceFeedbackEffects.IsEmpty(), TEXT("applying vibration off stops active feedback"));
            Check(Prompts->IsGamepad() == bWasUsingPad && Prompts->ShouldShowGamepad()
                && Prompts->GetGamepadName() == TEXT("SwitchPro"), TEXT("forced Switch prompts leave physical input unchanged"));

            auto* GlyphTree = NewObject<UWidgetTree>(Screen);
            const auto GlyphLabel = [GlyphTree, Prompts](FKey Key)
            {
                UWidget* Glyph = UknightInputGlyph::Draw(*GlyphTree, Key, Prompts->GetGamepadName(), FSlateFontInfo());
                FString Label;
                UWidgetTree::ForWidgetAndChildren(Glyph, [&Label](UWidget* Child)
                {
                    if (const auto* Text = Cast<UTextBlock>(Child)) Label = Text->GetText().ToString();
                });
                return Label;
            };
            Check(GlyphLabel(EKeys::Gamepad_FaceButton_Bottom) == TEXT("B") && GlyphLabel(EKeys::Gamepad_FaceButton_Right) == TEXT("A")
                && GlyphLabel(EKeys::Gamepad_FaceButton_Left) == TEXT("Y") && GlyphLabel(EKeys::Gamepad_FaceButton_Top) == TEXT("X")
                && GlyphLabel(EKeys::Gamepad_LeftTrigger) == TEXT("ZL") && GlyphLabel(EKeys::Gamepad_RightTrigger) == TEXT("ZR"),
                TEXT("Switch prompts match the physical face buttons and triggers"));
            Screen->RestoreDefaults();
            Check(Screen->DraftPersonal->bVibrationEnabled && FMath::IsNearlyEqual(Screen->DraftPersonal->VibrationScale, 1.f)
                && Screen->DraftPersonal->ButtonIcons == EKnightButtonIconMode::Auto && !Player->bForceFeedbackEnabled,
                TEXT("gamepad Defaults are staged without changing live settings"));
            Screen->Revert();
            Check(!Screen->IsDirty() && !Screen->DraftPersonal->bVibrationEnabled
                && Screen->DraftPersonal->ButtonIcons == EKnightButtonIconMode::SwitchPro,
                TEXT("Revert restores the last applied gamepad settings"));
            Screen->OptionEdited(TEXT("VibrationEnabled"), UKnightSettingsWidget::OnText);
            Screen->Apply();
            Check(Row(TEXT("VibrationScale")) && Row(TEXT("VibrationScale"))->GetIsEnabled() && Player->bForceFeedbackEnabled
                && FMath::IsNearlyEqual(Player->ForceFeedbackScale, .42f), TEXT("re-enabling vibration restores saved strength"));
            const auto ApplyIcons = [Screen](const TCHAR* Mode)
            {
                Screen->OptionEdited(TEXT("ButtonIcons"), Mode);
                Screen->Apply();
            };
            const auto CheckFaceButtons = [&](const TCHAR* Mode, const TCHAR* Top, const TCHAR* Left, const TCHAR* Right, const TCHAR* Bottom)
            {
                auto* Selector = Row(TEXT("ButtonIcons"));
                if (!Selector) { Check(false, TEXT("button icon selector present")); return; }
                Screen->HandleRowFocused(Selector, true);
                Screen->Scroll_Rows->ScrollWidgetIntoView(Selector, false, EDescendantScrollDestination::Center);
                Capture(FString::Printf(TEXT("Gamepad_%s_1920x1080"), Mode));
                Check(Selector->GetItem().Value == Mode && Selector->Txt_Value && Selector->Txt_Value->GetText().IsEmpty()
                    && Selector->Txt_Value->GetVisibility() == ESlateVisibility::Collapsed, TEXT("face buttons replace the controller name"));
                const TCHAR* Names[] = {TEXT("PadFaceTop"), TEXT("PadFaceLeft"), TEXT("PadFaceRight"), TEXT("PadFaceBottom")};
                const TCHAR* Expected[] = {Top, Left, Right, Bottom};
                FVector2D Centers[4];
                for (int32 i = 0; i < 4; ++i)
                {
                    const auto* Face = Cast<UTextBlock>(Selector->GetWidgetFromName(Names[i]));
                    if (!Face) { Check(false, TEXT("all four face buttons exist")); return; }
                    const auto& Geometry = Face->GetCachedGeometry();
                    Check(Face->IsVisible() && !Geometry.GetLocalSize().IsNearlyZero() && Face->GetText().ToString() == Expected[i],
                        *FString::Printf(TEXT("%s %s shows %s"), Mode, Names[i], Expected[i]));
                    Centers[i] = Geometry.LocalToAbsolute(Geometry.GetLocalSize() * .5f);
                }
                Check(Centers[0].Y < Centers[1].Y && Centers[1].Y < Centers[3].Y
                    && Centers[1].X < Centers[0].X && Centers[0].X < Centers[2].X
                    && FMath::Abs(Centers[0].X - Centers[3].X) < 2 && FMath::Abs(Centers[1].Y - Centers[2].Y) < 2,
                    TEXT("face button labels form a cross with aligned opposite pairs"));
            };
            Screen->OptionEdited(TEXT("VibrationScale"), TEXT("0"));
            ApplyIcons(TEXT("Keyboard"));
            CheckIconText(TEXT("Keyboard"));
            SimulateInput(TEXT("SwitchPro"));
            Check(Prompts->IsGamepad() && !Prompts->ShouldShowGamepad(), TEXT("pinned keyboard prompts survive gamepad input"));
            SimulateInput(NAME_None);
            Check(!Prompts->ShouldShowGamepad() && Prompts->IsGamepad() == bWasUsingPad
                && Player->bForceFeedbackEnabled && Player->ForceFeedbackScale == 0.f,
                TEXT("keyboard prompts leave input unchanged and zero strength remains distinct from Off"));
            Screen->OptionEdited(TEXT("VibrationScale"), TEXT("42"));
            ApplyIcons(TEXT("PlayStation"));
            CheckFaceButtons(TEXT("PlayStation"), TEXT("△"), TEXT("□"), TEXT("○"), TEXT("×"));
            Check(Prompts->ShouldShowGamepad() && Prompts->GetGamepadName() == TEXT("PS5"), TEXT("PlayStation prompts apply"));
            ApplyIcons(TEXT("Xbox"));
            CheckFaceButtons(TEXT("Xbox"), TEXT("Y"), TEXT("X"), TEXT("B"), TEXT("A"));
            Check(Prompts->ShouldShowGamepad() && Prompts->GetGamepadName() == TEXT("Xbox"), TEXT("Xbox prompts apply"));
            ApplyIcons(TEXT("SwitchPro"));
            CheckFaceButtons(TEXT("SwitchPro"), TEXT("X"), TEXT("Y"), TEXT("A"), TEXT("B"));
        }
        const float SavedMaster=Personal->MasterVolume, SavedBrightness=Personal->Brightness;
        Screen->SetTab(2); auto* Master=Row(TEXT("Master")); Check(Master&&Master->Slider_Value,TEXT("real audio slider present"));
        if(Master)Master->Slider_Value->OnValueChanged.Broadcast(37.f);
        // 창 전환 시 음소거(#763): 기본 켬, 끄면 바로 미리 적용되고 되돌리면 원래대로.
        Check(Row(TEXT("MuteUnfocused"))&&Personal->bMuteWhenUnfocused,TEXT("mute-when-unfocused row exists and defaults on"));
        Screen->OptionEdited(TEXT("MuteUnfocused"),UKnightSettingsWidget::OffText);
        Check(FApp::GetUnfocusedVolumeMultiplier()==1.f&&Personal->bMuteWhenUnfocused,TEXT("mute-when-unfocused off previews without saving"));
        Screen->OptionEdited(TEXT("MuteUnfocused"),UKnightSettingsWidget::OnText);
        Check(FApp::GetUnfocusedVolumeMultiplier()==0.f,TEXT("mute-when-unfocused on restores the engine default"));
        Screen->SetTab(3); Screen->OptionEdited(TEXT("Brightness"),TEXT("109")); Screen->OptionEdited(TEXT("Gamma"),TEXT("94"));
        float FOV,Brightness,Gamma; Store->GetEffectiveDisplaySettings(FOV,Brightness,Gamma);
        Check(FMath::IsNearlyEqual(Brightness,1.09f)&&FMath::IsNearlyEqual(Gamma,.94f),TEXT("calibration drafts reach existing preview API independently"));
        Screen->SetTab(0); Screen->SetTab(2);
        Check(Row(TEXT("Master"))&&FCString::Atof(*Row(TEXT("Master"))->GetItem().Value)==37&&Screen->GetDirtyCount()>=3,TEXT("drafts survive category switches"));
        Check(Personal->MasterVolume==SavedMaster&&Personal->Brightness==SavedBrightness,TEXT("editing and navigation do not mutate saved settings"));
        Screen->Btn_Back->OnClicked().Broadcast();
        Check(Screen->bPromptVisible&&!Screen->Panel_Editor->GetIsEnabled(),TEXT("Back opens unsaved prompt and blocks underlying editor")); Capture(TEXT("UnsavedPrompt"));
        Press(EKeys::Escape); Check(!Screen->bPromptVisible&&Screen->IsDirty(),TEXT("Esc on prompt resumes editing without saving"));
        Screen->Btn_Revert->OnClicked().Broadcast(); Store->GetEffectiveDisplaySettings(FOV,Brightness,Gamma);
        Check(Screen->IsDirty()&&!Screen->IsCurrentTabDirty()&&FMath::IsNearlyEqual(Brightness,1.09f),TEXT("audio Revert keeps the calibration draft and preview"));
        Screen->RestoreDefaults();
        Check(Personal->MasterVolume==SavedMaster&&Personal->Brightness==SavedBrightness&&FMath::IsNearlyEqual(Screen->DraftPersonal->Brightness,1.09f),
            TEXT("audio Defaults preserves drafts in other categories without saving"));
        Screen->Revert();
        Screen->SetTab(3); Screen->Revert(); Store->GetEffectiveDisplaySettings(FOV,Brightness,Gamma);
        Check(!Screen->IsDirty()&&FMath::IsNearlyEqual(Brightness,SavedBrightness),TEXT("calibration Revert restores saved display values"));
        // 그래픽 탭 기본값은 품질만 되돌리고 디스플레이 칸은 그대로 둔다 (#1040).
        Screen->SetTab(0);
        Screen->DraftGraphics.WindowMode=EWindowMode::Windowed; Screen->DraftGraphics.Resolution=FIntPoint(1280,720);
        Screen->DraftGraphics.FrameRateLimit=144; Screen->DraftGraphics.bVSync=true; Screen->DraftGraphics.Shadows=0;
        const FKnightGraphicsChoice Staged=Screen->DraftGraphics; Screen->RestoreDefaults();
        Check(Screen->DraftGraphics.WindowMode==Staged.WindowMode&&Screen->DraftGraphics.Resolution==Staged.Resolution
            &&Screen->DraftGraphics.DisplayID==Staged.DisplayID&&Screen->DraftGraphics.FrameRateLimit==144&&Screen->DraftGraphics.bVSync
            &&Screen->DraftGraphics.Shadows==FKnightGraphicsChoice().Shadows,TEXT("graphics Defaults resets quality but keeps display choices"));
        Screen->Revert();
        // 전체 품질 프리셋은 행이 없는 GI·반사·셰이딩·폴리지·지형(SceneQuality)까지 바꿔 저장한다(낮음인데 Lumen이 매우 높음으로 남던 문제).
        // 이 커맨드렛 환경에서는 품질 적용 뒤 sg.* 값이 바뀌지 않으므로(기존 그림자 칸도 같음) 저장된 선택값만 본다.
        {
            const int32 SavedScene=Screen->SavedGraphics.SceneQuality;
            Screen->ApplyPreset(0);
            Check(Screen->DraftGraphics.SceneQuality==0,TEXT("Low preset also sets GI, reflections, shading, foliage and landscape"));
            Screen->Apply();
            Check(Screen->SavedGraphics.SceneQuality==0&&!Screen->IsDirty(),TEXT("Low preset hidden quality is applied and saved"));
            Screen->ApplyPreset(SavedScene); Screen->Apply();
            Check(Screen->SavedGraphics.SceneQuality==SavedScene,TEXT("preset restores hidden quality groups"));
        }
        // #1206 드롭다운: 선택지 3개 이상은 목록, On/Off는 그대로. 목록 안 이동은 값을 바꾸지 않고, 확정할 때만 바뀐다.
        {
            Screen->SetTab(0);
            auto FindRow=[&](const TCHAR* Id){ for(UknightSettingRow* R:Screen->Rows) if(R&&R->GetItem().Id==Id) return R; return (UknightSettingRow*)nullptr; };
            UknightSettingRow* Fps=FindRow(TEXT("FPS")); UknightSettingRow* VSync=FindRow(TEXT("VSync"));
            Check(Fps&&Fps->GetItem().Type==EKnightSettingControl::Dropdown,TEXT("FPS limit row is a dropdown"));
            Check(VSync&&VSync->GetItem().Type==EKnightSettingControl::Rotator,TEXT("on/off switch stays a rotator"));
            Check(Screen->DropdownList!=nullptr,TEXT("option list lives on the screen overlay"));
            if(Fps&&Screen->DropdownList)
            {
                const FString Before=Fps->GetItem().Value; const int32 Index=Fps->GetItem().Options.IndexOfByKey(Before);
                Fps->OnClicked().Broadcast();
                Check(Screen->IsDropdownOpen()&&Screen->DropdownList->GetCursor()==FMath::Max(0,Index),TEXT("confirm opens the list on the current value"));
                Screen->DropdownList->MoveCursor(Index>0?-1:1);
                Check(Fps->GetItem().Value==Before&&!Screen->IsDirty(),TEXT("moving in the list changes nothing (no preview)"));
                Screen->DropdownList->MoveCursor(-100); Check(Screen->DropdownList->GetCursor()==0,TEXT("list stops at the top instead of wrapping"));
                Check(!Press(EKeys::Escape).IsEventHandled(),TEXT("screen passes Esc to the open list"));
                Screen->DropdownList->Close(false);
                Check(!Screen->IsDropdownOpen()&&Fps->GetItem().Value==Before&&!Screen->bPromptVisible&&!Screen->IsClosing(),TEXT("cancel closes only the list, value kept"));
                Fps->OnClicked().Broadcast(); Screen->DropdownList->MoveCursor(Index>0?-1:1); const int32 Picked=Screen->DropdownList->GetCursor();
                Screen->DropdownList->Close(true);
                Check(!Screen->IsDropdownOpen()&&Fps->GetItem().Value==Fps->GetItem().Options[Picked]&&Screen->IsDirty(),TEXT("confirm stages the picked option"));
                Screen->Revert();
                Fps=FindRow(TEXT("FPS")); Check(Fps&&Fps->GetItem().Value==Before,TEXT("revert restores the dropdown value"));
            }
        }
        // 숨은 품질(SceneQuality)만 바뀌면 변경 1개, 보이는 품질 행과 같이 바뀌면 더 세지 않는다 (#1230 B-6).
        {
            const auto VisibleQualityDirty=[&Screen](){ int32 N=0; for(const TCHAR* Id:{TEXT("AA"),TEXT("Shadows"),TEXT("Textures"),TEXT("Effects"),TEXT("PostProcess"),TEXT("ViewDistance")}) N+=Screen->IsItemDirty(Id)?1:0; return N; };
            Screen->DraftGraphics.SceneQuality=Screen->SavedGraphics.SceneQuality==0?1:0;
            Check(Screen->IsDirty()&&Screen->GetDirtyCount()==1,TEXT("hidden quality change alone counts as one change"));
            Screen->Revert();
            Screen->ApplyPreset(Screen->SavedGraphics.AntiAliasing==0?1:0);
            Check(VisibleQualityDirty()>0&&Screen->GetDirtyCount()==VisibleQualityDirty(),TEXT("preset counts only its visible quality rows"));
            Screen->Revert();
        }
        // 조작 탭 기본값은 키뿐 아니라 감도·가속·반전·흔들림도 되돌린다 (#1230 B-1).
        {
            const UknightSharedSettings* Def=GetDefault<UknightSharedSettings>();
            Screen->SetTab(1);
            Screen->DraftPersonal->MouseSensitivity=Def->MouseSensitivity*2.f; Screen->DraftPersonal->bMouseAcceleration=!Def->bMouseAcceleration;
            Screen->DraftPersonal->GamepadSensitivity=Def->GamepadSensitivity*2.f; Screen->DraftPersonal->bInvertLookY=!Def->bInvertLookY;
            Screen->DraftPersonal->CameraShakeScale=Def->CameraShakeScale*.5f+.1f;
            Screen->RestoreDefaults();
            const UknightSharedSettings* D=Screen->DraftPersonal;
            Check(D->MouseSensitivity==Def->MouseSensitivity&&D->bMouseAcceleration==Def->bMouseAcceleration&&D->GamepadSensitivity==Def->GamepadSensitivity
                &&D->bInvertLookY==Def->bInvertLookY&&D->CameraShakeScale==Def->CameraShakeScale,TEXT("controls Defaults resets sensitivity, acceleration, invert and shake"));
            Screen->Revert();
            // 화면 보정 탭 기본값은 시야각도 80도로 되돌린다 (#1230 B-2).
            Screen->SetTab(3);
            Screen->DraftPersonal->FieldOfViewOffset=Def->FieldOfViewOffset+10.f;
            Screen->RestoreDefaults();
            Check(Screen->DraftPersonal->FieldOfViewOffset==Def->FieldOfViewOffset,TEXT("calibration Defaults resets field of view"));
            Screen->Revert();
        }
        Screen->SetTab(1);
        TArray<UknightSettingRow*> Keys; for(UknightSettingRow* R:Screen->Rows)if(R->GetItem().Type==EKnightSettingControl::Key)Keys.Add(R);
        Check(Keys.Num()>1,TEXT("actual registered Enhanced Input mappings populate controls"));
        if(Keys.Num()>1)
        {
            auto* K=Keys[0]; const FString Before=K->GetItem().Value;
            K->OnClicked().Broadcast(); Check(Screen->IsCapturingKey(),TEXT("key action starts capture"));
            Check(!Press(EKeys::Escape).IsEventHandled(),TEXT("screen passes Esc to key capture"));
            K->NativeOnPreviewKeyDown(K->GetCachedGeometry(),FKeyEvent(EKeys::Escape,FModifierKeysState(),0,false,0,0));
            Check(!Screen->IsCapturingKey()&&K->GetItem().Value==Before&&!Screen->bPromptVisible,TEXT("Esc cancels rebinding without closing settings"));
            // Tap and hold can share a key. Use a distinct binding to test an actual conflict.
            const auto* Conflict = Keys.FindByPredicate([&Before](const UknightSettingRow* Candidate)
            {
                return !Candidate->GetItem().bFixedBinding && Candidate->GetItem().Value != Before;
            });
            Check(Conflict != nullptr, TEXT("a distinct keyboard binding exists while controller icons are pinned"));
            if (Conflict) Screen->OptionEdited(K->GetItem().Id, (*Conflict)->GetItem().Value);
            Check(Conflict && K->GetItem().Value == Before && Screen->Txt_Status->GetText().ToString().Contains(
                Screen->KeyLabels.FindRef((*Conflict)->GetItem().Id).ToString()), TEXT("duplicate mapping reports the conflicting action in the current language"));
            Screen->OptionEdited(K->GetItem().Id,TEXT("F9")); Check(K->GetItem().Value==TEXT("F9"),TEXT("valid key can be staged")); Screen->Revert();
        }
        Screen->SetTab(2); Screen->OptionEdited(TEXT("Master"),TEXT("37")); Screen->OptionEdited(TEXT("Brightness"),TEXT("109")); Screen->OptionEdited(TEXT("Gamma"),TEXT("94"));
        Screen->Btn_Apply->OnClicked().Broadcast();
        Check(!Screen->IsDirty()&&FMath::IsNearlyEqual(Personal->MasterVolume,.37f)&&FMath::IsNearlyEqual(Personal->Gamma,.94f),TEXT("Apply saves through original settings API"));
        Screen->Open(); Check(FMath::IsNearlyEqual(Screen->DraftPersonal->Brightness,1.09f),TEXT("reopening reads applied values"));
        // Commandlets have no monitor list and may start with a 0x0 size. A valid window-size
        // fixture exercises the actual rollback route without a physical display switch.
        FKnightGraphicsChoice RollbackFixture=Screen->SavedGraphics; RollbackFixture.Resolution=FIntPoint(1920,1080);
        Screen->StartDisplayConfirm(RollbackFixture);
        Check(Screen->DisplaySecondsShown==15&&Screen->IsDisplayConfirmShown()&&!Screen->Panel_Editor->GetIsEnabled(),TEXT("15-second display confirmation locks editing")); Capture(TEXT("DisplayConfirm"));
        Screen->DisplayConfirmDeadline=FPlatformTime::Seconds()-.01;
        Check(!Screen->TickDisplayConfirm(0)&&!Screen->IsDisplayConfirmShown()&&Screen->Panel_Editor->GetIsEnabled(),TEXT("expired countdown invokes normal rollback and unlocks editor"));
    }
    for(const auto Size:{FIntPoint(1920,1080),FIntPoint(1280,720),FIntPoint(2560,1080)})
    {
        Resize(Size);
        for(int32 Tab=0;Tab<4;++Tab)
        {
            Screen->SetTab(Tab); Screen->HandleStatusChanged(FText::GetEmpty()); Draw(); Draw();
            TArray<FKnightSettingSection> Sections; Screen->GetTabSections(Tab,Sections); int32 Count=0;
            for(const auto& Section:Sections)for(const auto& Item:Section.Items)
            {
                ++Count; auto* R=Row(Item.Id); Check(R&&R->GetItem().Value==Item.Value&&R->GetIsEnabled()==Item.bEnabled,TEXT("rendered row matches live model value and availability"));
                if(R&&R->Slider_Value)Check(R->Slider_Value->GetMinValue()==Item.Min&&R->Slider_Value->GetMaxValue()==Item.Max,TEXT("slider limits preserved"));
            }
            Check(Count==Screen->Rows.Num(),TEXT("all category options retained"));
            if(Tab==0&&Row(TEXT("Effects")))Screen->HandleRowFocused(Row(TEXT("Effects")),false);
            else if(Screen->Rows.Num()>1)Screen->HandleRowFocused(Screen->Rows[1],false);
            Check(Screen->DetailRow.IsValid()&&!Screen->Txt_DetailTitle->GetText().IsEmpty()&&!Screen->Txt_DetailBody->GetText().IsEmpty(),TEXT("active row supplies current category description"));
            Capture(FString::Printf(TEXT("Tab%d_%dx%d"),Tab,Size.X,Size.Y));
            for(const TCHAR* Name:{TEXT("Row_Header"),TEXT("Panel_Footer"),TEXT("Size_Detail")})
            {
                const auto& G=Screen->GetWidgetFromName(Name)->GetCachedGeometry(); const auto A=G.LocalToAbsolute(FVector2D::ZeroVector), B=G.LocalToAbsolute(G.GetLocalSize());
                Check(A.X>=-.5&&A.Y>=-.5&&B.X<=Size.X+.5&&B.Y<=Size.Y+.5,TEXT("header, footer and description remain in viewport"));
            }
            for(UknightSettingRow* R:Screen->Rows)
            {
                auto* Label=R->GetWidgetFromName(TEXT("Txt_Label")); auto* Control=R->GetWidgetFromName(TEXT("SizeBox_Control"));
                const auto& L=Label->GetCachedGeometry(); const auto& C=Control->GetCachedGeometry();
                Check(L.LocalToAbsolute(L.GetLocalSize()).X<=C.LocalToAbsolute(FVector2D::ZeroVector).X+.5,TEXT("label and value columns never overlap"));
            }
            if (Tab == 1 && Row(TEXT("ButtonIcons")))
            {
                Screen->HandleRowFocused(Row(TEXT("ButtonIcons")), true);
                Screen->Scroll_Rows->ScrollWidgetIntoView(Row(TEXT("VibrationScale")), false, EDescendantScrollDestination::Center);
                Capture(FString::Printf(TEXT("Gamepad_%dx%d"), Size.X, Size.Y));
                const auto RightEdge = [](const UWidget* Widget)
                {
                    const FGeometry& Geometry = Widget->GetCachedGeometry();
                    return Geometry.LocalToAbsolute(Geometry.GetLocalSize()).X;
                };
                const auto* Shake = Row(TEXT("CameraShake"));
                const auto* Vibration = Row(TEXT("VibrationScale"));
                Check(Shake && Vibration && Shake->Txt_Value && Vibration->Txt_Value && Shake->Slider_Value && Vibration->Slider_Value
                    && FMath::Abs(RightEdge(Shake->Txt_Value) - RightEdge(Vibration->Txt_Value)) < .5
                    && FMath::Abs(RightEdge(Shake->Slider_Value) - RightEdge(Vibration->Slider_Value)) < .5,
                    TEXT("vibration and camera shake slider ends and value columns align"));
            }
            if(Tab<=1) { Screen->Scroll_Rows->ScrollToEnd(); Capture(FString::Printf(TEXT("Tab%d_Bottom_%dx%d"),Tab,Size.X,Size.Y)); }
        }
    }
    Screen->SetTab(0); Resize({1280,720});
    if(auto* Monitor=Row(TEXT("Display")))
    {
        auto Item=Monitor->GetItem(); Item.Label=FText::FromString(TEXT("매우 긴 현지화된 표시 모니터 항목 이름")); Item.Value=TEXT("fixture");
        Item.Options={Item.Value}; Item.OptionLabels={FText::FromString(TEXT("모니터 2 · 매우 긴 제조사와 모델 이름 ABC12345678901234567890"))};
        Monitor->Setup(Item); Screen->HandleRowFocused(Monitor,false); Capture(TEXT("LongText_720_Fixture"));
        Check(Monitor->Txt_Value->GetToolTipText().EqualTo(Item.OptionLabels[0]),TEXT("ellipsis retains full live value in tooltip"));
    }
    Screen->Revert();
    Screen->OnClosed.AddDynamic(this,&ThisClass::CountSettingsClose);
    for(const auto Size:{FIntPoint(1920,1080),FIntPoint(1280,720),FIntPoint(2560,1080)})
    {
        Resize(Size);
        for(int32 Tab=0;Tab<4;++Tab)
        {
            Screen->Open(); Screen->SetTab(Tab); Screen->FocusLevel(false); Draw();
            Screen->Scroll_Rows->SetScrollOffset(40.f); Draw();
            const float Scroll=Screen->Scroll_Rows->GetScrollOffset();
            const FWidgetTransform Before=Screen->Scroll_Rows->GetRenderTransform();
            const int32 CountBefore=CloseCount;
            if(Tab==0) Screen->Btn_Back->OnClicked().Broadcast();
            else Press(Tab==1?EKeys::Gamepad_FaceButton_Right:EKeys::Escape);
            Check(Screen->IsClosing()&&CloseCount==CountBefore,TEXT("Back/Esc/controller accepted close defers OnClosed"));
            const auto Motion=Screen->ExitTransition;
            Screen->RequestClose(); Screen->Apply(); Screen->RestoreDefaults(); Screen->SetTab((Tab+1)%4);
            Screen->OptionEdited(TEXT("Master"),TEXT("11"));
            Check(Screen->GetCurrentTab()==Tab&&!Screen->IsDirty()&&Screen->ExitTransition==Motion,TEXT("repeated close, category and value edits blocked during exit"));
            Check(FMath::IsNearlyEqual(Screen->Scroll_Rows->GetScrollOffset(),Scroll),TEXT("exit preserves current scroll without rebuilding rows"));
            float Prev=0.f;
            for(float Time:{0.f,.075f,.15f,.21f,.27f,.299f})
            {
                Motion->Advance(Time-Prev); Prev=Time;
                Capture(FString::Printf(TEXT("Exit_Tab%d_%dx%d_%03d"),Tab,Size.X,Size.Y,FMath::RoundToInt(Time*1000)));
                Check(Screen->GetVisibility()!=ESlateVisibility::Collapsed&&CloseCount==CountBefore,TEXT("outgoing screen lives until its final transparent frame"));
            }
            Check(Screen->Scroll_Rows->GetRenderOpacity()==0.f&&Screen->GetWidgetFromName(TEXT("Row_Header"))->GetRenderOpacity()==0.f,TEXT("content and chrome fully transparent before removal"));
            auto* FooterBorder=Cast<UBorder>(Screen->Btn_Defaults->GetWidgetFromName(TEXT("Border_State")));
            Check(FooterBorder&&FooterBorder->Background.OutlineSettings.Color.GetSpecifiedColor().A==0.f,TEXT("Slate independent outline reaches zero before cleanup"));
            Motion->Advance(.002f); Screen->RequestClose(); Motion->Advance(1.f);
            Check(CloseCount==CountBefore+1&&Screen->GetVisibility()==ESlateVisibility::Collapsed,TEXT("completion navigates once and hides outgoing input targets"));
            Check(Screen->Scroll_Rows->GetRenderTransform()==Before,TEXT("authored transform restored while hidden"));
            Screen->Open(); Draw();
            Check(!Screen->IsClosing()&&Screen->IsVisible()&&Screen->Scroll_Rows->GetRenderOpacity()==1.f,TEXT("reopen restores opacity and availability"));
        }
    }
    // Real-time CoreTicker must finish even when World time is paused.
    auto* PauseState=World->SpawnActor<APlayerState>(); World->GetWorldSettings()->SetPauserPlayerState(PauseState);
    Screen->RequestClose(); const int32 PausedBefore=CloseCount;
    Check(World->IsPaused(),TEXT("paused-world fixture active"));
    FTSTicker::GetCoreTicker().Tick(.31f);
    Check(CloseCount==PausedBefore+1&&World->IsPaused(),TEXT("core ticker completes exit while preserving game pause"));
    World->GetWorldSettings()->SetPauserPlayerState(nullptr);
    Screen->Open(); Screen->SetTab(2); Screen->OptionEdited(TEXT("Master"),TEXT("19")); Screen->RequestClose();
    Check(Screen->bPromptVisible&&!Screen->IsClosing(),TEXT("dirty close waits for original prompt"));
    Screen->ConfirmContinue(); Check(!Screen->IsClosing()&&Screen->IsDirty(),TEXT("prompt cancel leaves screen usable and draft intact"));
    Screen->RequestClose(); auto* RowBeforeDiscard=Screen->Rows[0].Get(); Screen->ConfirmDiscard();
    Check(Screen->IsClosing()&&!Screen->IsDirty()&&Screen->Rows[0]==RowBeforeDiscard,TEXT("discard accepted without rebuilding the departing list"));
    const auto Obsolete=Screen->ExitTransition; Obsolete->Advance(.09f); const int32 InterruptedBefore=CloseCount;
    Screen->Open(); Obsolete->Advance(1.f);
    Check(!Screen->IsClosing()&&CloseCount==InterruptedBefore,TEXT("reopen cancels old callback and restores presentation"));
    Screen->RequestClose(); const auto Removed=Screen->ExitTransition; Screen->NativeDestruct(); Removed->Advance(1.f);
    Check(CloseCount==InterruptedBefore,TEXT("removal cancels outstanding transition callback")); Screen->Open();
    FKnightGraphicsChoice Display=Screen->SavedGraphics; Display.Resolution=FIntPoint(1920,1080); Screen->StartDisplayConfirm(Display);
    Screen->RequestClose(); Check(Screen->IsDisplayConfirmShown()&&!Screen->IsClosing(),TEXT("display confirmation owns close"));
    Press(EKeys::Escape); Check(!Screen->IsDisplayConfirmShown()&&!Screen->IsClosing(),TEXT("Esc rolls display back instead of exiting"));
    // Caller page presentation is temporary; original navigation owns final destination.
    auto* Pages=NewObject<UWidgetSwitcher>(Screen); auto* Home=NewObject<UCanvasPanel>(Screen); auto* Empty=NewObject<UCanvasPanel>(Screen);
    Pages->AddChild(Home); Pages->AddChild(Empty); Pages->SetActiveWidget(Empty); Screen->SetReturnMenu(Home);
    Screen->RequestClose(); Check(Pages->GetActiveWidget()==Home&&Home->GetRenderOpacity()==0.f,TEXT("actual caller prepared invisible before first transition frame"));
    Screen->ExitTransition->Advance(.20f);
    Check(Home->GetRenderOpacity()>0.f&&Home->GetRenderOpacity()<1.f&&Home->GetVisibility()==ESlateVisibility::HitTestInvisible,TEXT("caller overlaps late fade but cannot accept clicks"));
    Screen->ExitTransition->Advance(.11f);
    Check(Pages->GetActiveWidget()==Empty&&Home->GetRenderOpacity()==1.f,TEXT("caller presentation reset for existing final navigation"));
    Screen->SetReturnMenu(nullptr); Screen->OnClosed.RemoveDynamic(this,&ThisClass::CountSettingsClose); Screen->NativeDestruct();
    Screen->RemoveFromRoot(); Window->SetContent(SNullWidget::NullWidget); FSlateApplication::Get().UnregisterVirtualWindow(Window); Target->RemoveFromRoot(); BeginCleanup(Renderer); FlushRenderingCommands();
    GI->Shutdown(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false); GI->RemoveFromRoot();
    UE_LOG(LogTemp,Display,TEXT("SettingsStatic COMPLETE checks=%d failures=%d; Slate/delegate checks, not physical mouse/controller or monitor-mode testing"),Checks,Failures);
    return Failures?1:0;
}
