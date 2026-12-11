#include "Settings/KnightSettingsWidget.h"
#include "Input/KnightMenuHints.h"
#include "Settings/KnightSettingsExitTransition.h"

#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputSubsystems.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "Input/knightInputConfig.h"
#include "System/knightGameplayTags.h"
#include "knightCharacter.h"
#include "Input/knightInputPromptDevice.h"
#include "knight.h"
#include "knightAudioSubsystem.h"
#include "Settings/knightSettingsSubsystem.h"
#include "Settings/knightSharedSettings.h"
#include "Internationalization/Culture.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Kismet/KismetInternationalizationLibrary.h"
#include "UserSettings/EnhancedInputUserSettings.h"

#define LOCTEXT_NAMESPACE "KnightSettingsScreen"

// 선택지 값은 언어와 상관없는 키다. 화면에 보이는 이름은 OptionLabel()에서 번역된 글자로 바꾼다.
const FString UKnightSettingsWidget::OnText(TEXT("On"));
const FString UKnightSettingsWidget::OffText(TEXT("Off"));

namespace
{
	const TCHAR* const SettingsWidgetPath = TEXT("/Game/Knight/UI/Screens/Settings/WBP_KnightSettings.WBP_KnightSettings_C");

	/** 언어 항목에 보여 줄 언어. 이름은 그 언어로 쓴 이름이라 번역하지 않는다.
	 *  Config/Localization/Game_*.ini 의 언어 목록과 같아야 한다. */
	const TPair<const TCHAR*, const TCHAR*> GameCultures[] = {
		{TEXT("ko"), TEXT("한국어")}, {TEXT("en"), TEXT("English")}, {TEXT("ja"), TEXT("日本語")},
		{TEXT("zh-Hans"), TEXT("简体中文")}, {TEXT("zh-Hant"), TEXT("繁體中文")}};

	const TPair<EKnightButtonIconMode, const TCHAR*> ButtonIconOptions[] = {
		{EKnightButtonIconMode::Auto, TEXT("Auto")},
		{EKnightButtonIconMode::Xbox, TEXT("Xbox")},
		{EKnightButtonIconMode::PlayStation, TEXT("PlayStation")},
		{EKnightButtonIconMode::SwitchPro, TEXT("SwitchPro")},
		{EKnightButtonIconMode::Keyboard, TEXT("Keyboard")}};

	FString OnOff(bool bValue) { return bValue ? UKnightSettingsWidget::OnText : UKnightSettingsWidget::OffText; }
	FString Number(float Value) { return FString::SanitizeFloat(FMath::RoundToFloat(Value)); }

	const TCHAR* const QualityKeys[] = {TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Epic")};
	const TCHAR* const CustomQualityKey = TEXT("Custom");

	int32 QualityFromText(const FString& Text)
	{
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(QualityKeys); ++Index)
		{
			if (Text == QualityKeys[Index]) return Index;
		}
		return 4;
	}
	FString QualityText(int32 Quality)
	{
		return Quality >= 0 && Quality < UE_ARRAY_COUNT(QualityKeys) ? QualityKeys[Quality] : CustomQualityKey;
	}
	TArray<FString> QualityOptions(bool bPreset = false)
	{
		TArray<FString> Values;
		for (const TCHAR* const Key : QualityKeys) Values.Add(Key);
		if (bPreset) Values.Add(CustomQualityKey);
		return Values;
	}
	FString WindowModeText(EWindowMode::Type Mode)
	{
		return Mode == EWindowMode::Fullscreen ? TEXT("Fullscreen") : Mode == EWindowMode::Windowed ? TEXT("Windowed") : TEXT("Borderless");
	}
	FString DLSSModeText(EknightDLSSMode Mode)
	{
		switch (Mode)
		{
		case EknightDLSSMode::Quality: return TEXT("Quality");
		case EknightDLSSMode::Balanced: return TEXT("Balanced");
		case EknightDLSSMode::Performance: return TEXT("Performance");
		default: return TEXT("Off");
		}
	}
	EknightDLSSMode DLSSModeFromText(const FString& Text)
	{
		if (Text == TEXT("Quality")) return EknightDLSSMode::Quality;
		if (Text == TEXT("Balanced")) return EknightDLSSMode::Balanced;
		if (Text == TEXT("Performance")) return EknightDLSSMode::Performance;
		return EknightDLSSMode::Off;
	}

	/** 선택지 키 → 화면에 보이는 이름. 모르는 키(해상도·FPS 숫자, 언어 이름)는 그대로 보여 준다. */
	FText OptionLabel(FName Setting, const FString& Key)
	{
		if (Setting == TEXT("ButtonIcons"))
		{
			if (Key == TEXT("Auto")) return LOCTEXT("ButtonIconsAuto", "자동");
			if (Key == TEXT("Keyboard")) return LOCTEXT("ButtonIconsKeyboard", "키보드");
			return FText::GetEmpty(); // The row draws the four face buttons for a pinned pad.
		}
		if (Setting == TEXT("Dubbing"))
		{
			if (Key == TEXT("ko")) return LOCTEXT("DubbingKorean", "한국어");
			if (Key == TEXT("en")) return LOCTEXT("DubbingEnglish", "영어");
			if (Key == TEXT("ja")) return LOCTEXT("DubbingJapanese", "일본어");
			if (Key == TEXT("zh-Hans")) return LOCTEXT("DubbingChinese", "중국어");
		}
		if (Key == UKnightSettingsWidget::OnText) return LOCTEXT("OptionOn", "켜기");
		if (Key == UKnightSettingsWidget::OffText) return LOCTEXT("OptionOff", "끄기");
		if (Key == TEXT("GuideNormal")) return LOCTEXT("GuideNormal", "보통");
		if (Key == TEXT("GuideLarge")) return LOCTEXT("GuideLarge", "크게");
		if (Key == TEXT("GuideExtraLarge")) return LOCTEXT("GuideExtraLarge", "아주 크게");
		if (Key == TEXT("Low")) return LOCTEXT("QualityLow", "낮음");
		if (Key == TEXT("Medium")) return LOCTEXT("QualityMedium", "중간");
		if (Key == TEXT("High")) return LOCTEXT("QualityHigh", "높음");
		if (Key == TEXT("Epic")) return LOCTEXT("QualityEpic", "매우 높음");
		if (Key == CustomQualityKey) return LOCTEXT("QualityCustom", "사용자 지정");
		if (Key == TEXT("Fullscreen")) return LOCTEXT("WindowFullscreen", "전체 화면");
		if (Key == TEXT("Windowed")) return LOCTEXT("WindowWindowed", "창 모드");
		if (Key == TEXT("Borderless")) return LOCTEXT("WindowBorderless", "테두리 없는 창");
		if (Key == TEXT("Quality")) return LOCTEXT("DLSSQuality", "품질");
		if (Key == TEXT("Balanced")) return LOCTEXT("DLSSBalanced", "균형");
		if (Key == TEXT("Performance")) return LOCTEXT("DLSSPerformance", "성능");
		if (Key == TEXT("AutoScale")) return LOCTEXT("AutoScale", "자동");
		for (const TPair<const TCHAR*, const TCHAR*>& Culture : GameCultures)
		{
			if (Key == Culture.Key) return FText::AsCultureInvariant(Culture.Value);
		}
		return FText::AsCultureInvariant(Key);
	}

	/** 에디터(PIE)에서 언어 항목으로 고른 미리보기 언어. 에디터 화면 언어와 따로 기억한다. */
	FString EditorPreviewCulture;

	/** 지금 게임 언어 중 GameCultures에 있는 것. 없으면(예: 시스템 언어가 프랑스어) 원문 언어인 한국어. */
	FString CurrentGameCulture()
	{
		FString Name = FInternationalization::Get().GetCurrentLanguage()->GetName();
		#if WITH_EDITOR
		if (GIsEditor)
		{
			// 에디터에서 게임 글자는 미리보기를 켰을 때만 번역된다. 끄면 원문(한국어)
			FTextLocalizationManager& Loc = FTextLocalizationManager::Get();
			Name = !Loc.IsGameLocalizationPreviewEnabled() ? FString(GameCultures[0].Key)
				: !EditorPreviewCulture.IsEmpty() ? EditorPreviewCulture : Loc.GetConfiguredGameLocalizationPreviewLanguage();
		}
		#endif
		const TArray<FString> Prioritized = FInternationalization::Get().GetPrioritizedCultureNames(Name);
		for (const FString& Candidate : Prioritized)
		{
			for (const TPair<const TCHAR*, const TCHAR*>& Culture : GameCultures)
			{
				if (Candidate == Culture.Key) return Candidate;
			}
		}
		return GameCultures[0].Key;
	}
	bool IsUniformQuality(const FKnightGraphicsChoice& Graphics)
	{
		const int32 Q = Graphics.AntiAliasing;
		return Graphics.Shadows == Q && Graphics.Textures == Q && Graphics.Effects == Q && Graphics.PostProcess == Q && Graphics.ViewDistance == Q
			&& Graphics.SceneQuality == Q;
	}

	FKnightSettingItem Rotator(FName Id, const FText& Label, const FText& Description, const TArray<FString>& Options)
	{
		FKnightSettingItem Item;
		Item.Id = Id;
		Item.Label = Label;
		Item.Description = Description;
		Item.Type = EKnightSettingControl::Rotator;
		Item.Options = Options;
		for (const FString& Option : Options) Item.OptionLabels.Add(OptionLabel(Id, Option));
		return Item;
	}
	/** Options with three or more choices: a list instead of stepping one at a time. On / off stays a Rotator. */
	FKnightSettingItem Dropdown(FName Id, const FText& Label, const FText& Description, const TArray<FString>& Options)
	{
		FKnightSettingItem Item = Rotator(Id, Label, Description, Options);
		Item.Type = EKnightSettingControl::Dropdown;
		return Item;
	}
	FKnightSettingItem Toggle(FName Id, const FText& Label, const FText& Description)
	{
		return Rotator(Id, Label, Description, {UKnightSettingsWidget::OffText, UKnightSettingsWidget::OnText});
	}
	FKnightSettingItem Slider(FName Id, const FText& Label, const FText& Description, float Min, float Max)
	{
		FKnightSettingItem Item;
		Item.Id = Id;
		Item.Label = Label;
		Item.Description = Description;
		Item.Type = EKnightSettingControl::Slider;
		Item.Min = Min;
		Item.Max = Max;
		return Item;
	}
}

TSubclassOf<UKnightSettingsWidget> UKnightSettingsWidget::GetSharedWidgetClass()
{
	return LoadClass<UKnightSettingsWidget>(nullptr, SettingsWidgetPath);
}

FText UKnightSettingsWidget::GetTabLabel(int32 Index)
{
	switch (Index)
	{
	case 0: return LOCTEXT("TabGraphics", "그래픽");
	case 1: return LOCTEXT("TabControls", "조작");
	case 2: return LOCTEXT("TabAudio", "소리");
	default: return LOCTEXT("TabCalibration", "화면 보정");
	}
}

FText UKnightSettingsWidget::GetTabCaption(int32 Index)
{
	switch (Index)
	{
	case 0: return INVTEXT("GRAPHICS");
	case 1: return INVTEXT("CONTROLS");
	case 2: return INVTEXT("AUDIO");
	default: return INVTEXT("CALIBRATION");
	}
}

void UKnightSettingsWidget::Open()
{
	if (ExitTransition) ExitTransition->Cancel();
	ExitTransition = MakeShared<FKnightSettingsExitTransition>(this);
	bClosing = false; bCloseBroadcast = false;
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	UknightGameUserSettings* const Graphics = UknightGameUserSettings::Get();
	ULocalPlayer* const Player = GetOwningLocalPlayer();
	UknightSettingsSubsystem* const Settings = Player ? Player->GetSubsystem<UknightSettingsSubsystem>() : nullptr;
	UknightSharedSettings* const Stored = Settings ? Settings->GetSharedSettings() : nullptr;
	if (!Graphics || !Stored)
	{
		SetStatus(LOCTEXT("Unavailable", "설정을 불러오지 못했습니다."));
		return;
	}
	Settings->EndDisplayPreview();
	HandleOpened();
	SavedGraphics = Graphics->GetActiveGraphics();
	DraftGraphics = SavedGraphics;
	SavedPersonal = NewObject<UknightSharedSettings>(this);
	DraftPersonal = NewObject<UknightSharedSettings>(this);
	CopyPersonal(SavedPersonal, Stored);
	CopyPersonal(DraftPersonal, Stored);
	SavedKeys.Reset();
	DraftKeys.Reset();
	SavedSecondaryKeys.Reset();
	DraftSecondaryKeys.Reset();
	TapAttackBinding = HoldAttackBinding = NAME_None;
	DefaultKeys.Reset();
	KeyLabels.Reset();
	GamepadKeys.Reset();
	LookKeyboard = LookGamepad = EKeys::Invalid;
	if (UEnhancedInputLocalPlayerSubsystem* const Input = Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
	{
		if (UEnhancedInputUserSettings* const UserSettings = Input->GetUserSettings())
		{
			// Lobby contexts are registered for editing but only installed during gameplay.
			TMap<const UInputAction*, FKey> DefaultPad;
			const auto* Character = Cast<AknightCharacter>(GetOwningPlayerPawn());
			const auto* Config = Character ? Character->GetKnightInputConfig() : nullptr;
			if (!Config) Config = LoadObject<UknightInputConfig>(nullptr, TEXT("/Game/Knight/Input/DA_Knight_InputConfig.DA_Knight_InputConfig"));
			const auto* MouseLook = Config ? Config->FindNativeInputActionForTag(knightGameplayTags::InputTag_Look_Mouse, false) : nullptr;
			const auto* PadLook = Config ? Config->FindNativeInputActionForTag(knightGameplayTags::InputTag_Look, false) : nullptr;
			for (const auto& Context : UserSettings->GetRegisteredInputMappingContexts())
			{
				for (const auto& Map : Context->GetMappings())
				{
					if (Map.Key.IsGamepadKey()) DefaultPad.FindOrAdd(Map.Action) = Map.Key;
					if (MouseLook && Map.Action == MouseLook && !Map.Key.IsGamepadKey()) LookKeyboard = Map.Key;
					if (PadLook && Map.Action == PadLook && Map.Key.IsGamepadKey()) LookGamepad = Map.Key;
				}
			}
			if (const UEnhancedPlayerMappableKeyProfile* const Profile = UserSettings->GetActiveKeyProfile())
			{
				for (const TPair<FName, FKeyMappingRow>& Entry : Profile->GetPlayerMappingRows())
				{
					for (const FPlayerKeyMapping& Mapping : Entry.Value.Mappings)
					{
						const FKey Key = Mapping.GetCurrentKey();
						if (!Key.IsValid() || Key.IsGamepadKey() || Key.IsTouch() || !Key.IsDigital()) continue;
						if (Mapping.GetSlot() == EPlayerMappableKeySlot::Second)
						{
							SavedSecondaryKeys.Add(Entry.Key, Key);
							continue;
						}
						if (Mapping.GetSlot() == EPlayerMappableKeySlot::First)
						{
							const UInputAction* const Action = Mapping.GetAssociatedInputAction();
							FKey Pad = DefaultPad.FindRef(Action);
							for (const FKey& Bound : Input->QueryKeysMappedToAction(Action))
								if (Bound.IsGamepadKey()) { Pad = Bound; break; }
							GamepadKeys.Add(Entry.Key, Pad);
							SavedKeys.Add(Entry.Key, Key);
							DefaultKeys.Add(Entry.Key, Mapping.GetDefaultKey());
							KeyLabels.Add(Entry.Key, Mapping.GetDisplayName().IsEmpty() ? FText::FromName(Entry.Key) : Mapping.GetDisplayName());
							if (Action && Action->GetFName() == TEXT("IA_Attack_Primary")) TapAttackBinding = Entry.Key;
							if (Action && Action->GetFName() == TEXT("IA_Attack_Secondary")) HoldAttackBinding = Entry.Key;
						}
					}
				}
			}
		}
	}
	DraftKeys = SavedKeys;
	DraftSecondaryKeys = SavedSecondaryKeys;
	SavedCulture = CurrentGameCulture();
	DraftCulture = SavedCulture;
	CurrentTab = 0;
	HandleTabChanged();
	SetStatus(FText::GetEmpty());
	ShowUnsavedPrompt(false);
}

void UKnightSettingsWidget::CopyPersonal(UknightSharedSettings* To, const UknightSharedSettings* From) const
{
	if (!To || !From) return;
	To->MouseSensitivity = From->MouseSensitivity;
	To->bMouseAcceleration = From->bMouseAcceleration;
	To->FieldOfViewOffset = From->FieldOfViewOffset;
	To->Brightness = From->Brightness;
	To->Gamma = From->Gamma;
	To->GamepadSensitivity = From->GamepadSensitivity;
	To->bInvertLookY = From->bInvertLookY;
	To->CameraShakeScale = From->CameraShakeScale;
	To->bVibrationEnabled = From->bVibrationEnabled;
	To->VibrationScale = From->VibrationScale;
	To->ButtonIcons = From->ButtonIcons;
	To->bSubtitlesEnabled = From->bSubtitlesEnabled;
	To->bDamageReadoutEnabled = From->bDamageReadoutEnabled;
	To->CombatGuideTextSize = From->CombatGuideTextSize;
	To->MasterVolume = From->MasterVolume;
	To->MusicVolume = From->MusicVolume;
	To->SFXVolume = From->SFXVolume;
	To->VoiceVolume = From->VoiceVolume;
	To->bMuteWhenUnfocused = From->bMuteWhenUnfocused;
	To->DubbingCulture = From->DubbingCulture;
}

FString UKnightSettingsWidget::GetValue(FName Id, bool bSaved) const
{
	const FKnightGraphicsChoice& G = bSaved ? SavedGraphics : DraftGraphics;
	const UknightSharedSettings* const P = bSaved ? SavedPersonal.Get() : DraftPersonal.Get();
	if (Id == TEXT("WindowMode")) return WindowModeText(G.WindowMode);
	if (Id == TEXT("Display"))
	{
		// 모니터 선택지 값은 모니터 번호(Index)다. 이름은 OptionLabels에 있다.
		FKnightDisplayInfo Display;
		return UknightGameUserSettings::ResolveDisplay(G.DisplayID, G.DisplayIndex, Display) ? FString::FromInt(Display.Index) : FString();
	}
	if (Id == TEXT("Language")) return bSaved ? SavedCulture : DraftCulture;
	if (Id == TEXT("Resolution")) return FString::Printf(TEXT("%dx%d"), G.Resolution.X, G.Resolution.Y);
	if (Id == TEXT("FPS")) return FString::FromInt(G.FrameRateLimit);
	if (Id == TEXT("VSync")) return OnOff(G.bVSync);
	if (Id == TEXT("DLSS")) return UknightGameUserSettings::IsDLSSModeSupported(G.DLSSMode, G.Resolution)
		? DLSSModeText(G.DLSSMode) : DLSSModeText(EknightDLSSMode::Off);
	if (Id == TEXT("Preset")) return IsUniformQuality(G) ? QualityText(G.AntiAliasing) : QualityText(4);
	if (Id == TEXT("AA")) return QualityText(G.AntiAliasing);
	if (Id == TEXT("RenderScale")) return G.RenderScale > 0.f ? FString::SanitizeFloat(G.RenderScale, 0) + TEXT("%") : TEXT("AutoScale");
	if (Id == TEXT("Shadows")) return QualityText(G.Shadows);
	if (Id == TEXT("Textures")) return QualityText(G.Textures);
	if (Id == TEXT("Effects")) return QualityText(G.Effects);
	if (Id == TEXT("PostProcess")) return QualityText(G.PostProcess);
	if (Id == TEXT("ViewDistance")) return QualityText(G.ViewDistance);
	if (Id == TEXT("CameraLook")) return LookKeyboard.GetFName().ToString();
	if (Id == TEXT("PauseMenu")) return KnightMenuHints::Pause.Keyboard.GetFName().ToString();
	if (Id == TEXT("MotionBlur")) return OnOff(G.bMotionBlur);
	if (const TMap<FName, FKey>& Keys = bSaved ? SavedKeys : DraftKeys; Keys.Contains(Id)) return Keys.FindRef(Id).GetFName().ToString();
	if (!P) return FString();
	if (Id == TEXT("MouseSensitivity")) return Number(P->MouseSensitivity * 100.f);
	if (Id == TEXT("MouseAcceleration")) return OnOff(P->bMouseAcceleration);
	if (Id == TEXT("GamepadSensitivity")) return Number(P->GamepadSensitivity * 100.f);
	if (Id == TEXT("InvertLookY")) return OnOff(P->bInvertLookY);
	if (Id == TEXT("CameraShake")) return Number(P->CameraShakeScale * 100.f);
	if (Id == TEXT("VibrationEnabled")) return OnOff(P->bVibrationEnabled);
	if (Id == TEXT("VibrationScale")) return Number(P->VibrationScale * 100.f);
	if (Id == TEXT("ButtonIcons"))
	{
		for (const auto& Option : ButtonIconOptions)
			if (Option.Key == P->ButtonIcons) return Option.Value;
		return TEXT("Auto");
	}
	if (Id == TEXT("Master")) return Number(P->MasterVolume * 100.f);
	if (Id == TEXT("Music")) return Number(P->MusicVolume * 100.f);
	if (Id == TEXT("SFX")) return Number(P->SFXVolume * 100.f);
	if (Id == TEXT("Voice")) return Number(P->VoiceVolume * 100.f);
	if (Id == TEXT("MuteUnfocused")) return OnOff(P->bMuteWhenUnfocused);
	if (Id == TEXT("Dubbing")) return P->DubbingCulture;
	if (Id == TEXT("CombatGuideTextSize"))
	{
		switch (P->CombatGuideTextSize)
		{
		case EKnightCombatGuideSize::Large: return TEXT("GuideLarge");
		case EKnightCombatGuideSize::ExtraLarge: return TEXT("GuideExtraLarge");
		default: return TEXT("GuideNormal");
		}
	}
	if (Id == TEXT("Subtitles")) return OnOff(P->bSubtitlesEnabled);
	if (Id == TEXT("DamageReadout")) return OnOff(P->bDamageReadoutEnabled);
	if (Id == TEXT("FOV")) return Number(80.f + P->FieldOfViewOffset);
	if (Id == TEXT("Gamma")) return Number(P->Gamma * 100.f);
	if (Id == TEXT("Brightness")) return Number(P->Brightness * 100.f);
	return FString();
}

bool UKnightSettingsWidget::IsItemDirty(FName Id) const
{
	return Id == TEXT("DLSS") ? DraftGraphics.DLSSMode != SavedGraphics.DLSSMode
		: GetValue(Id, false) != GetValue(Id, true);
}

void UKnightSettingsWidget::GetTabSections(int32 Tab, TArray<FKnightSettingSection>& OutSections) const
{
	OutSections.Reset();
	if (!DraftPersonal) return;

	const auto AddSection = [&OutSections](const FText& Caption) -> FKnightSettingSection& {
		FKnightSettingSection& Section = OutSections.AddDefaulted_GetRef();
		Section.Caption = Caption;
		return Section;
	};

	if (Tab == 0)
	{
		FKnightSettingSection& Display = AddSection(LOCTEXT("SectionDISPLAY", "디스플레이"));
		Display.Items.Add(Dropdown(TEXT("WindowMode"), LOCTEXT("WindowMode", "화면 모드"),
			LOCTEXT("WindowModeDesc", "전체 화면, 창 모드 또는 테두리 없는 창을 선택합니다. 테두리 없는 창에서는 모니터의 데스크톱 해상도를 사용합니다."),
			{WindowModeText(EWindowMode::Fullscreen), WindowModeText(EWindowMode::Windowed), WindowModeText(EWindowMode::WindowedFullscreen)}));
		TArray<FKnightDisplayInfo> Displays;
		UknightGameUserSettings::GetConnectedDisplays(Displays);
		TArray<FString> DisplayOptions;
		for (const FKnightDisplayInfo& Monitor : Displays) DisplayOptions.Add(FString::FromInt(Monitor.Index));
		FKnightSettingItem& MonitorRow = Display.Items.Add_GetRef(Dropdown(TEXT("Display"), LOCTEXT("Display", "표시 모니터"),
			LOCTEXT("DisplayDesc", "게임 창을 표시할 모니터입니다. 적용 후 화면이 보이지 않으면 자동으로 이전 모니터로 돌아갑니다."), DisplayOptions));
		MonitorRow.OptionLabels.Reset();
		for (const FKnightDisplayInfo& Monitor : Displays) MonitorRow.OptionLabels.Add(Monitor.Label);
		MonitorRow.bEnabled = Displays.Num() > 1;
		TArray<FIntPoint> Resolutions;
		UknightGameUserSettings::GetSupportedResolutions(DraftGraphics, Resolutions);
		TArray<FString> ResolutionOptions;
		for (const FIntPoint& Size : Resolutions) ResolutionOptions.Add(FString::Printf(TEXT("%dx%d"), Size.X, Size.Y));
		FKnightSettingItem& Resolution = Display.Items.Add_GetRef(Dropdown(TEXT("Resolution"), LOCTEXT("Resolution", "해상도"),
			LOCTEXT("ResolutionDesc", "화면을 그리는 해상도입니다. 테두리 없는 창에서는 데스크톱 해상도를 씁니다."), ResolutionOptions));
		Resolution.bEnabled = DraftGraphics.WindowMode != EWindowMode::WindowedFullscreen;
		Display.Items.Add(Dropdown(TEXT("FPS"), LOCTEXT("FPS", "FPS 제한"), LOCTEXT("FPSDesc", "초당 프레임 상한입니다. 모니터 주사율에 맞추면 안정적입니다."),
			{TEXT("30"), TEXT("60"), TEXT("90"), TEXT("120"), TEXT("144"), TEXT("165"), TEXT("240")}));
		Display.Items.Add(Toggle(TEXT("VSync"), LOCTEXT("VSync", "수직 동기화"), LOCTEXT("VSyncDesc", "화면 찢어짐을 막습니다. 입력 지연이 조금 늘어납니다.")));
		TArray<FString> CultureOptions;
		for (const TPair<const TCHAR*, const TCHAR*>& Culture : GameCultures) CultureOptions.Add(Culture.Key);
		Display.Items.Add(Dropdown(TEXT("Language"), LOCTEXT("DisplayLanguage", "출력 언어"), LOCTEXT("LanguageDesc", "화면에 보이는 글자의 언어입니다. 적용하면 바로 바뀝니다."), CultureOptions));

		Display.Note = FText::Format(LOCTEXT("DisplayNote", "화면 모드·표시 모니터·해상도는 적용 후 {0}초 안에 유지를 고르지 않으면 이전 값으로 돌아갑니다."),
			FText::AsNumber(FMath::RoundToInt(DisplayConfirmSeconds)));
		FKnightSettingSection& Quality = AddSection(LOCTEXT("SectionQUALITY", "그래픽 품질"));
		Quality.Items.Add(Dropdown(TEXT("Preset"), LOCTEXT("Preset", "전체 품질"), LOCTEXT("PresetDesc", "아래 품질 항목을 한 번에 바꿉니다."), QualityOptions(true)));
		TArray<FString> DLSSOptions = {DLSSModeText(EknightDLSSMode::Off)};
		for (const EknightDLSSMode Mode : {EknightDLSSMode::Quality, EknightDLSSMode::Balanced, EknightDLSSMode::Performance})
		{
			if (UknightGameUserSettings::IsDLSSModeSupported(Mode, DraftGraphics.Resolution))
			{
				DLSSOptions.Add(DLSSModeText(Mode));
			}
		}
		FKnightSettingItem& DLSS = Quality.Items.Add_GetRef(Dropdown(TEXT("DLSS"), INVTEXT("NVIDIA DLSS"),
			DLSSOptions.Num() > 1 ? LOCTEXT("DLSSDesc", "Super Resolution입니다. 적용하면 렌더 해상도와 동적 해상도를 DLSS가 제어합니다. 끄면 이전 설정으로 돌아갑니다.")
				: LOCTEXT("DLSSUnavailable", "현재 환경에서 지원하지 않습니다."), DLSSOptions));
		DLSS.bEnabled = DLSSOptions.Num() > 1;
		FKnightSettingItem& AA = Quality.Items.Add_GetRef(Dropdown(TEXT("AA"), LOCTEXT("AA", "안티앨리어싱"),
			DraftGraphics.DLSSMode != EknightDLSSMode::Off && UknightGameUserSettings::IsDLSSModeSupported(DraftGraphics.DLSSMode, DraftGraphics.Resolution)
				? LOCTEXT("AADLSSDesc", "DLSS 사용 중에는 DLSS가 화면의 계단 현상을 처리합니다. 끄면 이전 품질 설정이 복원됩니다.")
				: LOCTEXT("AADesc", "물체 가장자리의 계단 현상을 줄입니다."), QualityOptions()));
		AA.bEnabled = DraftGraphics.DLSSMode == EknightDLSSMode::Off
			|| !UknightGameUserSettings::IsDLSSModeSupported(DraftGraphics.DLSSMode, DraftGraphics.Resolution);
		const bool bCanSetNativeScale = AA.bEnabled;
		TArray<FString> Scales = {TEXT("AutoScale"), TEXT("50%"), TEXT("60%"), TEXT("71%"), TEXT("80%"), TEXT("87%"), TEXT("100%")};
		Scales.AddUnique(GetValue(TEXT("RenderScale"), false));
		Quality.Items.Add_GetRef(Dropdown(TEXT("RenderScale"), LOCTEXT("RenderScale", "렌더 스케일"),
			LOCTEXT("RenderScaleDesc", "출력 해상도에 대한 내부 렌더 해상도입니다. DLSS를 사용하면 DLSS가 제어합니다."), Scales)).bEnabled = bCanSetNativeScale;
		Quality.Items.Add(Dropdown(TEXT("Shadows"), LOCTEXT("Shadows", "그림자"), LOCTEXT("ShadowsDesc", "그림자의 선명도와 거리입니다. 성능 영향이 큽니다."), QualityOptions()));
		Quality.Items.Add(Dropdown(TEXT("Textures"), LOCTEXT("Textures", "텍스처"), LOCTEXT("TexturesDesc", "표면 이미지의 해상도입니다. 그래픽 메모리를 씁니다."), QualityOptions()));
		Quality.Items.Add(Dropdown(TEXT("Effects"), LOCTEXT("Effects", "이펙트"), LOCTEXT("EffectsExplanation", "이펙트 품질 단계를 설정합니다."), QualityOptions()));
		Quality.Items.Add(Dropdown(TEXT("PostProcess"), LOCTEXT("Post", "후처리"), LOCTEXT("PostDesc", "블룸, 피사계 심도 같은 화면 효과의 품질입니다."), QualityOptions()));
		Quality.Items.Add(Dropdown(TEXT("ViewDistance"), LOCTEXT("View", "시야 거리"), LOCTEXT("ViewExplanation", "물체를 표시하는 거리의 품질 단계를 설정합니다."), QualityOptions()));
		Quality.Items.Add(Toggle(TEXT("MotionBlur"), LOCTEXT("Motion", "모션 블러"), LOCTEXT("MotionDesc", "빠르게 움직일 때 화면을 흐리게 합니다.")));

	}
	else if (Tab == 1)
	{
		FKnightSettingSection& Mouse = AddSection(LOCTEXT("SectionMOUSE", "마우스"));
		Mouse.Items.Add(Slider(TEXT("MouseSensitivity"), LOCTEXT("Sensitivity", "마우스 감도"), LOCTEXT("SensitivityDesc", "시점이 도는 속도입니다. 100이 기본값입니다."), 10.f, 500.f));
		Mouse.Items.Add(Toggle(TEXT("MouseAcceleration"), LOCTEXT("Acceleration", "마우스 가속"), LOCTEXT("AccelerationDesc", "마우스를 빠르게 움직일수록 시점이 더 많이 돕니다.")));

		// 저장 값과 적용 코드(knightCharacter 시점 입력, knightPlayerCameraManager 흔들림)는 이미 있고 화면 행만 없던 항목 (#763).
		FKnightSettingSection& Camera = AddSection(LOCTEXT("SectionCAMERA", "카메라"));
		Camera.Items.Add(Slider(TEXT("GamepadSensitivity"), LOCTEXT("PadSensitivity", "패드 감도"), LOCTEXT("PadSensitivityDesc", "패드 오른쪽 스틱으로 시점이 도는 속도입니다. 100이 기본값입니다."), 10.f, 500.f));
		Camera.Items.Add(Toggle(TEXT("InvertLookY"), LOCTEXT("InvertLookY", "상하 반전"), LOCTEXT("InvertLookYDesc", "시점을 위아래로 움직이는 방향을 뒤집습니다. 마우스와 패드에 모두 적용됩니다.")));
		Camera.Items.Add(Slider(TEXT("CameraShake"), LOCTEXT("CameraShake", "화면 흔들림"), LOCTEXT("CameraShakeDesc", "타격·피격·보스 공격의 화면 흔들림 세기입니다. 0이면 흔들리지 않습니다."), 0.f, 100.f));

		FKnightSettingSection& Gamepad = AddSection(LOCTEXT("SectionGAMEPAD", "게임패드"));
		Gamepad.Items.Add(Toggle(TEXT("VibrationEnabled"), LOCTEXT("VibrationEnabled", "패드 진동"),
			LOCTEXT("VibrationEnabledDesc", "게임패드 진동을 켜거나 끕니다. 진동을 꺼도 설정한 강도는 유지됩니다.")));
		Gamepad.Items.Add_GetRef(Slider(TEXT("VibrationScale"), LOCTEXT("VibrationScale", "진동 강도"),
			LOCTEXT("VibrationScaleDesc", "모든 게임패드 진동의 세기를 조절합니다. 100%가 기본 강도입니다."), 0.f, 100.f)).bEnabled = DraftPersonal->bVibrationEnabled;
		TArray<FString> IconKeys;
		for (const auto& Option : ButtonIconOptions) IconKeys.Add(Option.Value);
		Gamepad.Items.Add(Dropdown(TEXT("ButtonIcons"), LOCTEXT("ButtonIcons", "버튼 표시 유형"),
			LOCTEXT("ButtonIconsDesc", "화면에 표시되는 버튼 안내 유형을 선택합니다. 자동으로 설정하면 마지막으로 사용한 입력 장치에 따라 전환됩니다."), IconKeys));

		FKnightSettingSection& Keys = AddSection(LOCTEXT("SectionKEYBINDINGS", "키 설정"));
		Keys.bShowBindingColumns = true;
		TArray<FName> Names;
		DraftKeys.GetKeys(Names);
		Names.Sort(FNameLexicalLess());
		const auto* Device = GetOwningLocalPlayer()->GetSubsystem<UknightInputPromptDevice>();
		const bool bPad = Device && Device->IsGamepad();
		for (const FName& Name : Names)
		{
			FKnightSettingItem Item;
			Item.Id = Name;
			Item.Label = KeyLabels.FindRef(Name);
			Item.GamepadKey = GamepadKeys.FindRef(Name);
			Item.SecondaryKey = DraftSecondaryKeys.FindRef(Name);
			Item.Description = bPad ? LOCTEXT("PadBinding", "현재 연결된 패드 버튼입니다.")
				: LOCTEXT("KeyDesc", "키 칸을 선택한 뒤 새 키를 누르세요. Esc로 취소하고, 보조 키는 Delete 또는 우클릭으로 지웁니다.");
			if (Name == HoldAttackBinding)
				Item.Label = FText::Format(LOCTEXT("HoldBindingLabel", "{0} · 길게 누르기"), Item.Label);
			Item.Type = EKnightSettingControl::Key;
			Keys.Items.Add(Item);
		}
		FKnightSettingItem& Look = Keys.Items.AddDefaulted_GetRef();
		Look.Id = TEXT("CameraLook");
		Look.Type = EKnightSettingControl::Key;
		Look.Label = LOCTEXT("CameraLookBinding", "시점 이동");
		Look.Description = LOCTEXT("CameraLookBindingDescription", "마우스나 오른쪽 스틱으로 카메라를 돌립니다. 이 키는 바꿀 수 없습니다.");
		Look.GamepadKey = LookGamepad;
		Look.bFixedBinding = true;

		FKnightSettingItem& Pause = Keys.Items.AddDefaulted_GetRef();
		Pause.Id = TEXT("PauseMenu");
		Pause.Type = EKnightSettingControl::Key;
		Pause.Label = LOCTEXT("PauseBinding", "일시정지");
		Pause.Description = LOCTEXT("PauseBindingDescription", "전투 중 일시정지 메뉴를 열거나 닫습니다.");
		Pause.GamepadKey = KnightMenuHints::Pause.Gamepad;
		Pause.bFixedBinding = true;
	}
	else if (Tab == 2)
	{
		FKnightSettingSection& Volume = AddSection(LOCTEXT("SectionVOLUME", "음량"));
		Volume.Items.Add(Slider(TEXT("Master"), LOCTEXT("Master", "마스터"), LOCTEXT("MasterExplanation", "전체 소리의 크기를 조절합니다. 조절 중 미리 듣고, 적용하면 저장합니다."), 0.f, 100.f));
		Volume.Items.Add(Slider(TEXT("Music"), LOCTEXT("Music", "배경 음악"), LOCTEXT("MusicExplanation", "음악의 크기를 조절합니다."), 0.f, 100.f));
		Volume.Items.Add(Slider(TEXT("SFX"), LOCTEXT("SFX", "효과음"), LOCTEXT("SFXExplanation", "효과음의 크기를 조절합니다."), 0.f, 100.f));
		Volume.Items.Add(Slider(TEXT("Voice"), LOCTEXT("DubbingVolume", "더빙 음량"), LOCTEXT("DubbingVolumeDesc", "더빙 음량을 조절합니다."), 0.f, 100.f));
		Volume.Items.Add(Toggle(TEXT("MuteUnfocused"), LOCTEXT("MuteUnfocused", "창 전환 시 음소거"),
			LOCTEXT("MuteUnfocusedDesc", "다른 창으로 전환하면 게임 소리를 끕니다. 끄면 다른 창을 보는 동안에도 계속 들립니다.")));
		Volume.Note = LOCTEXT("VolumeNote", "조절하는 동안 바로 들립니다. 적용을 눌러야 저장됩니다.");

		FKnightSettingSection& Subtitle = AddSection(LOCTEXT("SectionSUBTITLE", "자막"));
		Subtitle.Items.Add(Dropdown(TEXT("CombatGuideTextSize"), LOCTEXT("CombatGuideTextSize", "전투 안내 글자 크기"),
			LOCTEXT("CombatGuideTextSizeDesc", "전투 상태 알림, 튜토리얼 조작 안내와 상호작용 문구의 크기를 조절합니다."),
			{ TEXT("GuideNormal"), TEXT("GuideLarge"), TEXT("GuideExtraLarge") }));
		Subtitle.Items.Add(Toggle(TEXT("Subtitles"), LOCTEXT("Subtitles", "자막"), LOCTEXT("SubtitlesDesc", "AI 음성 대사를 화면 아래 대화창에 글자로 표시합니다. 부위 파손 알림은 항상 표시됩니다.")));

		FKnightSettingSection& Language = AddSection(LOCTEXT("SectionLANGUAGE", "언어"));
		Language.Items.Add(Dropdown(TEXT("Dubbing"), LOCTEXT("AudioLanguage", "오디오 언어"),
			LOCTEXT("AssistantDubbingDesc", "AI 비서의 음성 언어입니다. 적용하면 다음 대사부터 바뀝니다."), UknightAudioSubsystem::GetDubbingCultures()));
	}
	else
	{
		FKnightSettingSection& View = AddSection(LOCTEXT("SectionVIEW", "시야"));
		View.Items.Add(Slider(TEXT("FOV"), LOCTEXT("FOV", "시야각"), LOCTEXT("FOVDesc", "카메라가 보여 주는 범위입니다. 넓을수록 주변이 잘 보이지만 멀미가 날 수 있습니다."), 60.f, 110.f));

		FKnightSettingSection& Light = AddSection(LOCTEXT("SectionBRIGHTNESS", "밝기 보정"));
		Light.Items.Add(Slider(TEXT("Gamma"), LOCTEXT("Gamma", "감마"), LOCTEXT("GammaDesc", "게임 장면의 중간 밝기를 조절합니다. 100이 기본값입니다."), 80.f, 120.f));
		Light.Items.Add(Slider(TEXT("Brightness"), LOCTEXT("Brightness", "밝기"), LOCTEXT("BrightnessDesc", "기존 장면에 밝기 보정을 적용합니다. 조명과 자동 노출 설정은 유지됩니다."), 80.f, 120.f));
		Light.Note = LOCTEXT("CalibrationNote", "장면에 즉시 미리 적용됩니다. 적용하면 저장하고, 되돌리면 이전 값으로 복원합니다. UI와 타이틀 영상은 보정 대상이 아닙니다.");

		FKnightSettingSection& Combat = AddSection(LOCTEXT("SectionCOMBATDISPLAY", "전투 표시"));
		Combat.Items.Add(Toggle(TEXT("DamageReadout"), LOCTEXT("DamageReadout", "데미지 표시"),
			LOCTEXT("DamageReadoutDesc", "락온한 대상에게 준 피해를 락온 표시 옆 계기에 숫자로 보여 줍니다.")));
	}

	for (FKnightSettingSection& Section : OutSections)
	{
		for (FKnightSettingItem& Item : Section.Items)
		{
			Item.Value = GetValue(Item.Id, false);
			Item.bDirty = IsItemDirty(Item.Id) || DraftSecondaryKeys.FindRef(Item.Id) != SavedSecondaryKeys.FindRef(Item.Id);
		}
	}
}

int32 UKnightSettingsWidget::GetDirtyCount() const
{
	// Every id GetValue knows except the preset, which only mirrors the quality rows. Listed rather than built from
	// GetTabSections, which queries the display modes and runs on every slider step.
	static const FName Ids[] = {
		TEXT("MuteUnfocused"), TEXT("WindowMode"), TEXT("Display"), TEXT("Resolution"), TEXT("FPS"), TEXT("VSync"), TEXT("DLSS"), TEXT("AA"), TEXT("Shadows"), TEXT("Textures"),
		TEXT("Effects"), TEXT("PostProcess"), TEXT("ViewDistance"), TEXT("RenderScale"), TEXT("MotionBlur"), TEXT("MouseSensitivity"),
		TEXT("MouseAcceleration"), TEXT("GamepadSensitivity"), TEXT("InvertLookY"), TEXT("CameraShake"), TEXT("Master"), TEXT("Music"), TEXT("SFX"), TEXT("Voice"), TEXT("Subtitles"), TEXT("CombatGuideTextSize"),
		TEXT("VibrationEnabled"), TEXT("VibrationScale"), TEXT("ButtonIcons"),
		TEXT("FOV"), TEXT("DamageReadout"), TEXT("Gamma"), TEXT("Brightness"), TEXT("Language"), TEXT("Dubbing") };
	int32 Count = 0;
	for (const FName Id : Ids)
	{
		Count += IsItemDirty(Id) ? 1 : 0;
	}
	// 숨은 품질 그룹(GI·반사 등 SceneQuality)은 행이 없어 '전체 품질' 행 하나로 센다. 보이는 품질 행이 함께 바뀌었으면
	// 이미 센 것이라 더하지 않는다. 기존 저장값에서 프리셋만 다시 골라 숨은 그룹만 바뀌면 적용 버튼은 켜지는데 0개로 보였다(#1230 B-6).
	if (DraftGraphics.SceneQuality != SavedGraphics.SceneQuality)
	{
		bool bVisibleQualityDirty = false;
		for (const FName Id : {FName(TEXT("AA")), FName(TEXT("Shadows")), FName(TEXT("Textures")), FName(TEXT("Effects")), FName(TEXT("PostProcess")), FName(TEXT("ViewDistance"))})
		{
			bVisibleQualityDirty |= IsItemDirty(Id);
		}
		Count += bVisibleQualityDirty ? 0 : 1;
	}
	for (const TPair<FName, FKey>& Entry : DraftKeys)
	{
		Count += SavedKeys.FindRef(Entry.Key) != Entry.Value || DraftSecondaryKeys.FindRef(Entry.Key) != SavedSecondaryKeys.FindRef(Entry.Key) ? 1 : 0;
	}
	return Count;
}

bool UKnightSettingsWidget::IsPersonalDirty() const
{
	if (!SavedPersonal || !DraftPersonal) return false;
	const UknightSharedSettings& A = *SavedPersonal;
	const UknightSharedSettings& B = *DraftPersonal;
	return A.MouseSensitivity != B.MouseSensitivity || A.bMouseAcceleration != B.bMouseAcceleration
		|| A.GamepadSensitivity != B.GamepadSensitivity || A.bInvertLookY != B.bInvertLookY || A.CameraShakeScale != B.CameraShakeScale
		|| A.bVibrationEnabled != B.bVibrationEnabled || A.VibrationScale != B.VibrationScale || A.ButtonIcons != B.ButtonIcons
		|| A.FieldOfViewOffset != B.FieldOfViewOffset || A.Brightness != B.Brightness || A.Gamma != B.Gamma
		|| A.CombatGuideTextSize != B.CombatGuideTextSize || A.bSubtitlesEnabled != B.bSubtitlesEnabled || A.MasterVolume != B.MasterVolume
		|| A.MusicVolume != B.MusicVolume || A.SFXVolume != B.SFXVolume || A.VoiceVolume != B.VoiceVolume || A.bMuteWhenUnfocused != B.bMuteWhenUnfocused
		|| A.DubbingCulture != B.DubbingCulture || A.bDamageReadoutEnabled != B.bDamageReadoutEnabled;
}

bool UKnightSettingsWidget::IsKeyDirty() const
{
	for (const TPair<FName, FKey>& Entry : DraftKeys)
		if (SavedKeys.FindRef(Entry.Key) != Entry.Value) return true;
	return !DraftSecondaryKeys.OrderIndependentCompareEqual(SavedSecondaryKeys);
}

bool UKnightSettingsWidget::IsDirty() const { return DraftGraphics != SavedGraphics || IsPersonalDirty() || IsKeyDirty() || DraftCulture != SavedCulture; }

bool UKnightSettingsWidget::IsCurrentTabDirty() const
{
	if (CurrentTab == 0) return DraftGraphics != SavedGraphics || DraftCulture != SavedCulture;
	if (!SavedPersonal || !DraftPersonal) return false;
	const UknightSharedSettings& Saved = *SavedPersonal;
	const UknightSharedSettings& Draft = *DraftPersonal;
	switch (CurrentTab)
	{
	case 1:
		return IsKeyDirty() || Draft.MouseSensitivity != Saved.MouseSensitivity || Draft.bMouseAcceleration != Saved.bMouseAcceleration
			|| Draft.GamepadSensitivity != Saved.GamepadSensitivity || Draft.bInvertLookY != Saved.bInvertLookY
			|| Draft.CameraShakeScale != Saved.CameraShakeScale || Draft.bVibrationEnabled != Saved.bVibrationEnabled
			|| Draft.VibrationScale != Saved.VibrationScale || Draft.ButtonIcons != Saved.ButtonIcons;
	case 2:
		return Draft.MasterVolume != Saved.MasterVolume || Draft.MusicVolume != Saved.MusicVolume || Draft.SFXVolume != Saved.SFXVolume
			|| Draft.CombatGuideTextSize != Saved.CombatGuideTextSize || Draft.VoiceVolume != Saved.VoiceVolume || Draft.bMuteWhenUnfocused != Saved.bMuteWhenUnfocused
			|| Draft.DubbingCulture != Saved.DubbingCulture || Draft.bSubtitlesEnabled != Saved.bSubtitlesEnabled;
	case 3:
		return Draft.FieldOfViewOffset != Saved.FieldOfViewOffset || Draft.Brightness != Saved.Brightness || Draft.Gamma != Saved.Gamma
			|| Draft.bDamageReadoutEnabled != Saved.bDamageReadoutEnabled;
	default:
		return false;
	}
}

void UKnightSettingsWidget::SetStatus(const FText& Text) { HandleStatusChanged(Text); }
void UKnightSettingsWidget::FocusSettings() { HandleFocusRequested(); }

void UKnightSettingsWidget::SetTab(int32 Index)
{
	if (bClosing) return;
	const int32 NewTab = (Index % TabCount + TabCount) % TabCount;
	if (NewTab == CurrentTab) return;
	CurrentTab = NewTab;
	HandleTabChanged();
}

void UKnightSettingsWidget::ApplyPreset(int32 Quality)
{
	DraftGraphics.AntiAliasing = Quality;
	DraftGraphics.Shadows = Quality;
	DraftGraphics.Textures = Quality;
	DraftGraphics.Effects = Quality;
	DraftGraphics.PostProcess = Quality;
	DraftGraphics.ViewDistance = Quality;
	// 행이 없는 GI·반사·셰이딩·폴리지·지형도 함께 바꾼다.
	DraftGraphics.SceneQuality = Quality;
}

void UKnightSettingsWidget::PreviewAudio(const UknightSharedSettings* Settings) const
{
	const UGameInstance* const GameInstance = GetGameInstance();
	UknightAudioSubsystem* const Audio = GameInstance ? GameInstance->GetSubsystem<UknightAudioSubsystem>() : nullptr;
	if (!Audio || !Settings) return;
	Audio->SetCategoryVolume(TEXT("Master"), Settings->MasterVolume);
	Audio->SetCategoryVolume(TEXT("Music"), Settings->MusicVolume);
	Audio->SetCategoryVolume(TEXT("SFX"), Settings->SFXVolume);
	Audio->SetCategoryVolume(TEXT("Voice"), Settings->VoiceVolume);
	FApp::SetUnfocusedVolumeMultiplier(Settings->bMuteWhenUnfocused ? 0.f : 1.f);
}

void UKnightSettingsWidget::PreviewDisplay(const UknightSharedSettings* Settings) const
{
	const ULocalPlayer* const Player = GetOwningLocalPlayer();
	UknightSettingsSubsystem* const Subsystem = Player ? Player->GetSubsystem<UknightSettingsSubsystem>() : nullptr;
	if (Subsystem && Settings)
	{
		Subsystem->PreviewDisplaySettings(Settings->FieldOfViewOffset, Settings->Brightness, Settings->Gamma);
	}
}

void UKnightSettingsWidget::EndDisplayPreview() const
{
	const ULocalPlayer* const Player = GetOwningLocalPlayer();
	if (UknightSettingsSubsystem* const Subsystem = Player ? Player->GetSubsystem<UknightSettingsSubsystem>() : nullptr)
	{
		Subsystem->EndDisplayPreview();
	}
}

void UKnightSettingsWidget::OptionEdited(FName Id, const FString& Value)
{
	if (bClosing) return;
	if (!DraftPersonal) return;
	if (bDisplayConfirmShown) { HandleValuesChanged(); return; }
	const bool bOn = Value == OnText;
	if (Id == TEXT("WindowMode"))
	{
		DraftGraphics.WindowMode = Value == WindowModeText(EWindowMode::Fullscreen) ? EWindowMode::Fullscreen
			: Value == WindowModeText(EWindowMode::Windowed) ? EWindowMode::Windowed : EWindowMode::WindowedFullscreen;
	}
	else if (Id == TEXT("Display"))
	{
		TArray<FKnightDisplayInfo> Displays;
		UknightGameUserSettings::GetConnectedDisplays(Displays);
		const int32 Index = FCString::Atoi(*Value);
		if (const FKnightDisplayInfo* Selected = Displays.FindByPredicate([Index](const FKnightDisplayInfo& Display) { return Display.Index == Index; }))
		{
			DraftGraphics.DisplayID = Selected->ID;
			DraftGraphics.DisplayIndex = Selected->Index;
		}
	}
	if (Id == TEXT("WindowMode") || Id == TEXT("Display"))
	{
		FKnightDisplayInfo Display;
		if (UknightGameUserSettings::ResolveDisplay(DraftGraphics.DisplayID, DraftGraphics.DisplayIndex, Display))
		{
			if (DraftGraphics.WindowMode == EWindowMode::WindowedFullscreen) DraftGraphics.Resolution = Display.DesktopResolution;
			else
			{
				TArray<FIntPoint> Sizes;
				UknightGameUserSettings::GetSupportedResolutions(DraftGraphics, Sizes);
				if (!Sizes.Contains(DraftGraphics.Resolution) && !Sizes.IsEmpty())
					DraftGraphics.Resolution = Sizes.Contains(Display.DesktopResolution) ? Display.DesktopResolution : Sizes.Last();
			}
		}
	}
	else if (Id == TEXT("Resolution"))
	{
		TArray<FString> Parts;
		Value.ParseIntoArray(Parts, TEXT("x"));
		if (Parts.Num() == 2) DraftGraphics.Resolution = FIntPoint(FCString::Atoi(*Parts[0]), FCString::Atoi(*Parts[1]));
	}
	else if (Id == TEXT("FPS")) DraftGraphics.FrameRateLimit = FCString::Atoi(*Value);
	else if (Id == TEXT("VSync")) DraftGraphics.bVSync = bOn;
	else if (Id == TEXT("DLSS")) DraftGraphics.DLSSMode = DLSSModeFromText(Value);
	else if (Id == TEXT("Preset")) { const int32 Q = QualityFromText(Value); if (Q < 4) ApplyPreset(Q); }
	else if (Id == TEXT("AA")) DraftGraphics.AntiAliasing = QualityFromText(Value);
	else if (Id == TEXT("RenderScale")) DraftGraphics.RenderScale = Value == TEXT("AutoScale") ? 0.f : FCString::Atof(*Value);
	else if (Id == TEXT("Shadows")) DraftGraphics.Shadows = QualityFromText(Value);
	else if (Id == TEXT("Textures")) DraftGraphics.Textures = QualityFromText(Value);
	else if (Id == TEXT("Effects")) DraftGraphics.Effects = QualityFromText(Value);
	else if (Id == TEXT("PostProcess")) DraftGraphics.PostProcess = QualityFromText(Value);
	else if (Id == TEXT("ViewDistance")) DraftGraphics.ViewDistance = QualityFromText(Value);
	else if (Id == TEXT("MotionBlur")) DraftGraphics.bMotionBlur = bOn;
	else if (Id == TEXT("MouseSensitivity")) DraftPersonal->MouseSensitivity = FMath::Clamp(FCString::Atof(*Value) / 100.f, 0.1f, 5.f);
	else if (Id == TEXT("MouseAcceleration")) DraftPersonal->bMouseAcceleration = bOn;
	else if (Id == TEXT("GamepadSensitivity")) DraftPersonal->GamepadSensitivity = FMath::Clamp(FCString::Atof(*Value) / 100.f, 0.1f, 5.f);
	else if (Id == TEXT("InvertLookY")) DraftPersonal->bInvertLookY = bOn;
	else if (Id == TEXT("CameraShake")) DraftPersonal->CameraShakeScale = FMath::Clamp(FCString::Atof(*Value) / 100.f, 0.f, 1.f);
	else if (Id == TEXT("VibrationEnabled")) DraftPersonal->bVibrationEnabled = bOn;
	else if (Id == TEXT("VibrationScale") && DraftPersonal->bVibrationEnabled)
	{
		DraftPersonal->VibrationScale = FMath::Clamp(FCString::Atof(*Value) / 100.f, 0.f, 1.f);
	}
	else if (Id == TEXT("ButtonIcons"))
	{
		for (const auto& Option : ButtonIconOptions)
		{
			if (Value == Option.Value)
			{
				DraftPersonal->ButtonIcons = Option.Key;
				break;
			}
		}
	}
	else if (Id == TEXT("Master")) DraftPersonal->MasterVolume = FMath::Clamp(FCString::Atof(*Value) / 100.f, 0.f, 1.f);
	else if (Id == TEXT("Music")) DraftPersonal->MusicVolume = FMath::Clamp(FCString::Atof(*Value) / 100.f, 0.f, 1.f);
	else if (Id == TEXT("SFX")) DraftPersonal->SFXVolume = FMath::Clamp(FCString::Atof(*Value) / 100.f, 0.f, 1.f);
	else if (Id == TEXT("Voice")) DraftPersonal->VoiceVolume = FMath::Clamp(FCString::Atof(*Value) / 100.f, 0.f, 1.f);
	else if (Id == TEXT("MuteUnfocused")) DraftPersonal->bMuteWhenUnfocused = bOn;
	else if (Id == TEXT("Dubbing") && UknightAudioSubsystem::GetDubbingCultures().Contains(Value)) DraftPersonal->DubbingCulture = Value;
	else if (Id == TEXT("CombatGuideTextSize"))
	{
		if (Value == TEXT("GuideNormal")) DraftPersonal->CombatGuideTextSize = EKnightCombatGuideSize::Normal;
		else if (Value == TEXT("GuideLarge")) DraftPersonal->CombatGuideTextSize = EKnightCombatGuideSize::Large;
		else if (Value == TEXT("GuideExtraLarge")) DraftPersonal->CombatGuideTextSize = EKnightCombatGuideSize::ExtraLarge;
	}
	else if (Id == TEXT("Subtitles")) DraftPersonal->bSubtitlesEnabled = bOn;
	else if (Id == TEXT("DamageReadout")) DraftPersonal->bDamageReadoutEnabled = bOn;
	else if (Id == TEXT("FOV")) DraftPersonal->FieldOfViewOffset = FMath::Clamp(FCString::Atof(*Value) - 80.f, -20.f, 30.f);
	else if (Id == TEXT("Gamma")) DraftPersonal->Gamma = FMath::Clamp(FCString::Atof(*Value) / 100.f, 0.8f, 1.2f);
	else if (Id == TEXT("Brightness")) DraftPersonal->Brightness = FMath::Clamp(FCString::Atof(*Value) / 100.f, 0.8f, 1.2f);
	else if (Id == TEXT("Language")) DraftCulture = Value;
	else if (DraftKeys.Contains(Id))
	{
		EditKeyBinding(Id, FKey(*Value), false);
		return;
	}
	if (Id == TEXT("Master") || Id == TEXT("Music") || Id == TEXT("SFX") || Id == TEXT("Voice") || Id == TEXT("MuteUnfocused"))
	{
		PreviewAudio(DraftPersonal);
	}
	if (Id == TEXT("FOV") || Id == TEXT("Gamma") || Id == TEXT("Brightness"))
	{
		PreviewDisplay(DraftPersonal);
	}
	SetStatus(FText::GetEmpty());
	HandleValuesChanged();
}

void UKnightSettingsWidget::EditKeyBinding(FName Id, FKey Key, bool bSecondary)
{
	if (bClosing || bDisplayConfirmShown || bUnsavedPromptShown || !DraftKeys.Contains(Id)) return;
	FText Status;
	if (!Key.IsValid() && bSecondary)
	{
		DraftSecondaryKeys.Remove(Id);
	}
	else if (!Key.IsValid() || Key == EKeys::Escape || Key.IsGamepadKey() || Key.IsTouch() || !Key.IsDigital())
	{
		Status = LOCTEXT("InvalidKey", "이 키는 지정할 수 없습니다. Esc는 예약되어 있습니다.");
	}
	else
	{
		for (const auto& Other : DraftKeys)
		{
			const bool bTapAndHold = (Id == TapAttackBinding && Other.Key == HoldAttackBinding)
				|| (Id == HoldAttackBinding && Other.Key == TapAttackBinding);
			const bool bSameAction = Other.Key == Id;
			const bool bPrimaryConflict = (!bSameAction || bSecondary) && Other.Value == Key;
			const bool bSecondaryConflict = (!bSameAction || !bSecondary) && DraftSecondaryKeys.FindRef(Other.Key) == Key;
			if (!bTapAndHold && (bPrimaryConflict || bSecondaryConflict))
			{
				Status = FText::Format(LOCTEXT("KeyConflict", "{0}에 이미 지정된 키입니다."), KeyLabels.FindRef(Other.Key));
				break;
			}
		}
		if (Status.IsEmpty()) (bSecondary ? DraftSecondaryKeys : DraftKeys).Add(Id, Key);
	}
	SetStatus(Status);
	HandleValuesChanged();
}

void UKnightSettingsWidget::Apply()
{
	if (bClosing) return;
	if (bDisplayConfirmShown || !IsDirty()) return;
	// A saved mode can become unavailable after a GPU, driver, or resolution change.
	// The disabled row displays Off; keep the value we apply and save in sync with it.
	if (DraftGraphics.DLSSMode != EknightDLSSMode::Off
		&& !UknightGameUserSettings::IsDLSSModeSupported(DraftGraphics.DLSSMode, DraftGraphics.Resolution))
	{
		DraftGraphics.DLSSMode = EknightDLSSMode::Off;
	}
	UknightGameUserSettings* const Graphics = UknightGameUserSettings::Get();
	ULocalPlayer* const Player = GetOwningLocalPlayer();
	UknightSettingsSubsystem* const Settings = Player ? Player->GetSubsystem<UknightSettingsSubsystem>() : nullptr;
	UknightSharedSettings* const Stored = Settings ? Settings->GetSharedSettings() : nullptr;
	if (!Graphics || !Stored) { SetStatus(LOCTEXT("LoadFailed", "설정 저장소를 사용할 수 없습니다.")); return; }
	FText Error;
	if (DraftGraphics != SavedGraphics && !UknightGameUserSettings::ValidateGraphics(DraftGraphics, Error))
	{ SetStatus(Error); return; }
	if (IsPersonalDirty())
	{
		CopyPersonal(Stored, DraftPersonal);
		if (!Settings->SaveSharedSettings())
		{
			CopyPersonal(Stored, SavedPersonal);
			SetStatus(LOCTEXT("SaveFailed", "설정을 저장하지 못했습니다. 변경 값을 확인해 주세요."));
			return;
		}
		CopyPersonal(SavedPersonal, DraftPersonal);
		Settings->EndDisplayPreview();
	}
	if (IsKeyDirty())
	{
		UEnhancedInputLocalPlayerSubsystem* const Input = Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
		UEnhancedInputUserSettings* const Keys = Input ? Input->GetUserSettings() : nullptr;
		if (!Keys) { SetStatus(LOCTEXT("KeyStoreMissing", "키 설정 저장소를 사용할 수 없습니다.")); return; }
		auto WriteSlot = [Keys](FName Name, EPlayerMappableKeySlot KeySlot, FKey Value, FKey Default)
		{
			FMapPlayerKeyArgs Args;
			Args.MappingName = Name;
			Args.Slot = KeySlot;
			Args.NewKey = Value;
			FGameplayTagContainer Failure;
			if (Value == Default) Keys->UnMapPlayerKey(Args, Failure);
			else Keys->MapPlayerKey(Args, Failure);
			return Failure.IsEmpty();
		};
		TArray<FMapPlayerKeyArgs> Undo;
		for (const TPair<FName, FKey>& Entry : DraftKeys)
		{
			for (const EPlayerMappableKeySlot KeySlot : {EPlayerMappableKeySlot::First, EPlayerMappableKeySlot::Second})
			{
				const bool bPrimary = KeySlot == EPlayerMappableKeySlot::First;
				const FKey Before = (bPrimary ? SavedKeys : SavedSecondaryKeys).FindRef(Entry.Key);
				const FKey After = bPrimary ? Entry.Value : DraftSecondaryKeys.FindRef(Entry.Key);
				if (Before == After) continue;
				if (!WriteSlot(Entry.Key, KeySlot, After, bPrimary ? DefaultKeys.FindRef(Entry.Key) : EKeys::Invalid))
				{
					for (const FMapPlayerKeyArgs& Edit : Undo)
						WriteSlot(Edit.MappingName, Edit.Slot, Edit.NewKey, Edit.Slot == EPlayerMappableKeySlot::First ? DefaultKeys.FindRef(Edit.MappingName) : EKeys::Invalid);
					SetStatus(LOCTEXT("KeySaveFailed", "키를 변경하지 못했습니다. 입력 에셋의 매핑을 확인해 주세요."));
					return;
				}
				auto& Old = Undo.AddDefaulted_GetRef();
				Old.MappingName = Entry.Key;
				Old.Slot = KeySlot;
				Old.NewKey = Before;
			}
		}
		Keys->ApplySettings();
		Keys->SaveSettings();
		SavedKeys = DraftKeys;
		SavedSecondaryKeys = DraftSecondaryKeys;
	}
	if (DraftCulture != SavedCulture)
	{
		bool bChanged = true;
		#if WITH_EDITOR
		if (GIsEditor)
		{
			// 에디터(PIE)에서는 에디터 화면 언어는 그대로 두고 게임 글자만 바꾼다(툴바 Preview Game Language와 같음). 저장하지 않는다.
			EditorPreviewCulture = DraftCulture;
			FTextLocalizationManager::Get().EnableGameLocalizationPreview(DraftCulture);
		}
		else
		#endif
		{
			// Save text and formatting without resetting the voice asset group's culture.
			bChanged = UKismetInternationalizationLibrary::SetCurrentLanguageAndLocale(DraftCulture, true);
		}
		if (!bChanged)
		{
			SetStatus(LOCTEXT("LanguageFailed", "언어를 바꾸지 못했습니다."));
			return;
		}
		SavedCulture = DraftCulture;
		// 새 언어로 줄 이름·선택지를 다시 만든다
		HandleTabChanged();
	}
	if (DraftGraphics != SavedGraphics)
	{
		const FKnightGraphicsChoice Previous = SavedGraphics;
		const bool bDisplayChanged = DraftGraphics.WindowMode != Previous.WindowMode || DraftGraphics.Resolution != Previous.Resolution
			|| DraftGraphics.DisplayID != Previous.DisplayID || DraftGraphics.DisplayIndex != Previous.DisplayIndex;
		if (!Graphics->ApplyGraphicsNow(DraftGraphics, bDisplayChanged ? &Previous : nullptr, Error)) { SetStatus(Error); return; }
		SavedGraphics = DraftGraphics;
		if (bDisplayChanged)
		{
			HandleValuesChanged();
			StartDisplayConfirm(Previous);
			return;
		}
	}
	SetStatus(LOCTEXT("Saved", "설정을 저장했습니다."));
	HandleValuesChanged();
}

void UKnightSettingsWidget::StartDisplayConfirm(const FKnightGraphicsChoice& Previous)
{
	DisplayRevertGraphics = Previous;
	DisplayConfirmDeadline = FPlatformTime::Seconds() + DisplayConfirmSeconds;
	DisplaySecondsShown = -1;
	bDisplayConfirmShown = true;
	// Core ticker: keeps counting while the raid is paused behind the settings screen.
	DisplayTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::TickDisplayConfirm), 0.1f);
	UpdateDisplayCountdown();
	HandleDisplayConfirm(true);
}

void UKnightSettingsWidget::StopDisplayConfirm()
{
	FTSTicker::RemoveTicker(DisplayTicker);
	DisplayTicker.Reset();
	bDisplayConfirmShown = false;
}

bool UKnightSettingsWidget::TickDisplayConfirm(float DeltaTime)
{
	if (FPlatformTime::Seconds() >= DisplayConfirmDeadline)
	{
		RevertDisplay();
		return false;
	}
	UpdateDisplayCountdown();
	return true;
}

void UKnightSettingsWidget::UpdateDisplayCountdown()
{
	const int32 Seconds = FMath::Max(0, FMath::CeilToInt(DisplayConfirmDeadline - FPlatformTime::Seconds()));
	if (Seconds == DisplaySecondsShown) return;
	DisplaySecondsShown = Seconds;
	SetStatus(FText::Format(LOCTEXT("DisplayCountdown", "이 화면 설정을 유지할까요? {0}초 후 이전 설정으로 돌아갑니다."), FText::AsNumber(Seconds)));
}

void UKnightSettingsWidget::KeepDisplay()
{
	if (!bDisplayConfirmShown) return;
	StopDisplayConfirm();
	if (UknightGameUserSettings* const Graphics = UknightGameUserSettings::Get()) Graphics->ConfirmGraphics();
	HandleDisplayConfirm(false);
	SetStatus(LOCTEXT("DisplayKept", "화면 설정을 저장했습니다."));
	const bool bClose = bCloseAfterDisplayConfirm && !IsDirty();
	bCloseAfterDisplayConfirm = false;
	if (bClose) CloseNow();
	else HandleFocusRequested();
}

void UKnightSettingsWidget::RevertDisplay()
{
	if (bDisplayConfirmShown) RestoreDisplay(true);
}

void UKnightSettingsWidget::RestoreDisplay(bool bRefreshScreen)
{
	StopDisplayConfirm();
	bCloseAfterDisplayConfirm = false;
	FText Error;
	UknightGameUserSettings* const Graphics = UknightGameUserSettings::Get();
	const bool bRestored = Graphics && Graphics->ApplyGraphicsNow(DisplayRevertGraphics, nullptr, Error, true);
	if (!bRestored)
	{
		// The pending revert stays saved, so the next launch still restores the previous display.
		UE_LOG(Logknight, Warning, TEXT("Display revert failed: %s"), *Error.ToString());
	}
	SavedGraphics = DisplayRevertGraphics;
	DraftGraphics = SavedGraphics;
	if (!bRefreshScreen) return;
	HandleDisplayConfirm(false);
	HandleTabChanged();
	SetStatus(bRestored ? LOCTEXT("DisplayReverted", "이전 화면 설정으로 되돌렸습니다.") : Error);
	HandleFocusRequested();
}

void UKnightSettingsWidget::Revert()
{
	RestoreCurrentTab(false);
}

void UKnightSettingsWidget::DiscardDraft()
{
	if (bDisplayConfirmShown) return;
	DraftGraphics = SavedGraphics;
	CopyPersonal(DraftPersonal, SavedPersonal);
	DraftKeys = SavedKeys;
	DraftSecondaryKeys = SavedSecondaryKeys;
	DraftCulture = SavedCulture;
	PreviewAudio(SavedPersonal);
	EndDisplayPreview();
	ShowUnsavedPrompt(false);
	SetStatus(LOCTEXT("Discarded", "편집한 내용을 버렸습니다."));
}

void UKnightSettingsWidget::RestoreDefaults()
{
	RestoreCurrentTab(true);
}

void UKnightSettingsWidget::RestoreCurrentTab(bool bDefaults)
{
	if (bClosing || bDisplayConfirmShown || bUnsavedPromptShown || !DraftPersonal || !SavedPersonal) return;
	const UknightSharedSettings& Source = bDefaults ? *GetDefault<UknightSharedSettings>() : *SavedPersonal;
	switch (CurrentTab)
	{
	case 0:
		if (bDefaults)
		{
			// 기본값은 그래픽 품질만 되돌린다. 디스플레이 칸(화면 모드·모니터·해상도·FPS 제한·수직 동기화)은
			// 지금 고른 값을 그대로 두어, 기본값을 눌렀다고 화면이 바뀌지 않게 한다 (#1040).
			const FKnightGraphicsChoice Current = DraftGraphics;
			DraftGraphics = FKnightGraphicsChoice();
			DraftGraphics.WindowMode = Current.WindowMode;
			DraftGraphics.Resolution = Current.Resolution;
			DraftGraphics.DisplayID = Current.DisplayID;
			DraftGraphics.DisplayIndex = Current.DisplayIndex;
			DraftGraphics.FrameRateLimit = Current.FrameRateLimit;
			DraftGraphics.bVSync = Current.bVSync;
		}
		else DraftGraphics = SavedGraphics;
		DraftCulture = bDefaults ? FString(GameCultures[0].Key) : SavedCulture;
		break;
	case 1:
		DraftKeys = bDefaults ? DefaultKeys : SavedKeys;
		DraftPersonal->bVibrationEnabled = Source.bVibrationEnabled;
		DraftPersonal->VibrationScale = Source.VibrationScale;
		DraftPersonal->ButtonIcons = Source.ButtonIcons;
		// 감도·가속·반전·흔들림은 기본값과 되돌리기 둘 다 Source를 따른다(예전엔 되돌리기에서만 바뀌어 기본값이 안 먹었다, #1230 B-1).
		DraftPersonal->MouseSensitivity = Source.MouseSensitivity;
		DraftPersonal->bMouseAcceleration = Source.bMouseAcceleration;
		DraftPersonal->GamepadSensitivity = Source.GamepadSensitivity;
		DraftPersonal->bInvertLookY = Source.bInvertLookY;
		DraftPersonal->CameraShakeScale = Source.CameraShakeScale;
		if (bDefaults) DraftSecondaryKeys.Reset();
		else DraftSecondaryKeys = SavedSecondaryKeys;
		break;
	case 2:
		DraftPersonal->MasterVolume = Source.MasterVolume;
		DraftPersonal->MusicVolume = Source.MusicVolume;
		DraftPersonal->SFXVolume = Source.SFXVolume;
		DraftPersonal->VoiceVolume = Source.VoiceVolume;
		DraftPersonal->bMuteWhenUnfocused = Source.bMuteWhenUnfocused;
		DraftPersonal->DubbingCulture = Source.DubbingCulture;
		DraftPersonal->bSubtitlesEnabled = Source.bSubtitlesEnabled;
		DraftPersonal->CombatGuideTextSize = Source.CombatGuideTextSize;
		PreviewAudio(DraftPersonal);
		break;
	case 3:
		// 기본값도 시야각을 80도로 되돌린다(예전엔 기본값에서 시야각만 건너뛰었다, #1230 B-2).
		DraftPersonal->FieldOfViewOffset = Source.FieldOfViewOffset;
		DraftPersonal->Brightness = Source.Brightness;
		DraftPersonal->Gamma = Source.Gamma;
		DraftPersonal->bDamageReadoutEnabled = Source.bDamageReadoutEnabled;
		PreviewDisplay(DraftPersonal);
		break;
	default:
		return;
	}
	HandleTabChanged();
	SetStatus(bDefaults ? LOCTEXT("DefaultsStaged", "현재 탭의 기본값을 불러왔습니다. 적용을 누르면 저장됩니다.")
		: LOCTEXT("TabDiscarded", "현재 탭을 마지막으로 적용한 값으로 되돌렸습니다."));
}

void UKnightSettingsWidget::RequestClose()
{
	if (bClosing || bDisplayConfirmShown || IsCapturingKey() || IsDropdownOpen()) return;
	if (IsDirty())
	{
		ShowUnsavedPrompt(true);
		SetStatus(LOCTEXT("Unsaved", "적용하지 않은 변경 사항이 있습니다."));
	}
	else CloseNow();
}

void UKnightSettingsWidget::ShowUnsavedPrompt(bool bShow)
{
	bUnsavedPromptShown = bShow;
	HandleUnsavedPrompt(bShow);
}

void UKnightSettingsWidget::CloseNow()
{
	if (bClosing) return;
	ShowUnsavedPrompt(false);
	EndDisplayPreview();
	bClosing = true;
	if (!ExitTransition) ExitTransition = MakeShared<FKnightSettingsExitTransition>(this);
	ExitTransition->Start();
}

void UKnightSettingsWidget::CompleteExit()
{
	if (!bClosing || bCloseBroadcast) return;
	bCloseBroadcast = true;
	OnClosed.Broadcast();
}

float UKnightSettingsWidget::GetExitElapsed() const
{
	return ExitTransition ? ExitTransition->GetElapsed() : 0.f;
}

int32 UKnightSettingsWidget::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull,
	FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool Enabled) const
{
	const int32 Painted = Super::NativePaint(Args, Geometry, Cull, Out, Layer, Style, Enabled);
	return ExitTransition ? ExitTransition->Paint(Geometry, Out, Painted) : Painted;
}

void UKnightSettingsWidget::ConfirmApply()
{
	if (bClosing) return;
	ShowUnsavedPrompt(false);
	Apply();
	if (bDisplayConfirmShown) bCloseAfterDisplayConfirm = true;
	else if (!IsDirty()) CloseNow();
	else ShowUnsavedPrompt(true);
}
void UKnightSettingsWidget::ConfirmDiscard() { if (bClosing) return; DiscardDraft(); CloseNow(); }
void UKnightSettingsWidget::ConfirmContinue() { if (bClosing) return; ShowUnsavedPrompt(false); SetStatus(FText::GetEmpty()); HandleFocusRequested(); }

FReply UKnightSettingsWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (bClosing) return FReply::Handled();
	if (KnightMenuHints::Back.Matches(Event.GetKey()) || Event.GetKey() == KnightMenuHints::Pause.Gamepad)
	{
		if (Event.IsRepeat()) return FReply::Handled();
		if (bDisplayConfirmShown) { RevertDisplay(); return FReply::Handled(); }
		// Key capture and an open option list take Back themselves (cancel only), the screen stays.
		if (IsCapturingKey() || IsDropdownOpen()) return FReply::Unhandled();
		// A second Esc on the unsaved-changes prompt means "keep editing", not "close anyway".
		if (bUnsavedPromptShown) ConfirmContinue();
		else if (!HandleBackRequested()) RequestClose();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}

void UKnightSettingsWidget::NativeDestruct()
{
	if (ExitTransition) ExitTransition->Cancel();
	ExitTransition.Reset();
	// Leaving the map mid-countdown counts as not keeping the display.
	if (bDisplayConfirmShown) RestoreDisplay(false);
	EndDisplayPreview();
	if (SavedPersonal) PreviewAudio(SavedPersonal);
	Super::NativeDestruct();
}

#undef LOCTEXT_NAMESPACE
