#include "Settings/knightSettingsSubsystem.h"
#include "Misc/App.h"

#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "InputMappingContext.h"
#include "Input/knightInputPromptDevice.h"
#include "Kismet/GameplayStatics.h"
#include "Internationalization/Culture.h"
#include "Internationalization/TextLocalizationManager.h"
#include "UserSettings/EnhancedInputUserSettings.h"
#include "knightAudioSubsystem.h"
#include "Settings/knightSharedSettings.h"
#include "Settings/knightDisplayCalibration.h"
#include "Settings/knightDisplayCalibrationViewExtension.h"

const FString UknightSettingsSubsystem::SlotName = TEXT("KnightSharedSettings");

namespace
{
	bool MigrateKeyboardDefaults(UEnhancedInputUserSettings& Settings)
	{
		const auto* Profile = Settings.GetActiveKeyProfile();
		if (!Profile) return false;
		const TPair<FName, FKey> PreviousDefaults[] = {
			{TEXT("Boost"), EKeys::LeftControl}, {TEXT("Jump"), EKeys::SpaceBar},
			{TEXT("Skill1"), EKeys::Q}, {TEXT("AttackSecondary"), EKeys::ThumbMouseButton}
		};
		bool bChanged = false;
		for (const auto& Old : PreviousDefaults)
		{
			const auto* Primary = Settings.FindCurrentMappingForSlot(Old.Key, EPlayerMappableKeySlot::First);
			// Enhanced Input can serialize a formerly restored default as a current key.
			if (!Primary || Primary->GetDefaultKey() == Old.Value || Primary->GetCurrentKey() != Old.Value) continue;
			FMapPlayerKeyArgs Args;
			Args.MappingName = Old.Key;
			Args.Slot = EPlayerMappableKeySlot::First;
			FGameplayTagContainer Failure;
			Settings.UnMapPlayerKey(Args, Failure);
			bChanged |= Failure.IsEmpty();
		}
		for (const auto& Old : PreviousDefaults)
		{
			const auto* Primary = Settings.FindCurrentMappingForSlot(Old.Key, EPlayerMappableKeySlot::First);
			if (!Primary || Primary->IsCustomized() || Primary->GetDefaultKey() == Old.Value) continue;
			TArray<FName> Conflicts;
			Profile->GetMappingNamesForKey(Primary->GetDefaultKey(), Conflicts);
			const bool bOverlapsCustom = Conflicts.ContainsByPredicate([&](FName Other)
			{
				if (Other == Old.Key || (Old.Key == TEXT("AttackSecondary") && Other == TEXT("AttackPrimary"))) return false;
				const auto* Row = Profile->FindKeyMappingRow(Other);
				if (!Row) return false;
				for (const FPlayerKeyMapping& Mapping : Row->Mappings)
					if (Mapping.IsCustomized() && Mapping.GetCurrentKey() == Primary->GetDefaultKey()) return true;
				return false;
			});
			TArray<FName> PreviousUsers;
			if (!bOverlapsCustom || Profile->GetMappingNamesForKey(Old.Value, PreviousUsers) > 0) continue;
			// The previous key is available in profiles that freed the new default by remapping another action.
			FMapPlayerKeyArgs Args;
			Args.MappingName = Old.Key;
			Args.Slot = EPlayerMappableKeySlot::First;
			Args.NewKey = Old.Value;
			FGameplayTagContainer Failure;
			Settings.MapPlayerKey(Args, Failure);
			bChanged |= Failure.IsEmpty();
		}
		return bChanged;
	}
}

void UknightSettingsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// Older profiles can still request Korean when running with the uncooked source resources.
	if (!GIsEditor && FInternationalization::Get().GetCurrentLanguage()->GetTwoLetterISOLanguageName() == TEXT("ko"))
	{
		FInternationalization::Get().SetCurrentLanguageAndLocale(TEXT("en"));
		FTextLocalizationManager::Get().WaitForAsyncTasks();
	}
#if WITH_EDITOR
	// PIE uses editor localization, so initialize the game preview without changing the editor or Standalone.
	if (GIsEditor)
	{
		const FString Configured = FTextLocalizationManager::Get().GetConfiguredGameLocalizationPreviewLanguage();
		SetPreviewLanguage(Configured.IsEmpty() ? GConfig->GetStr(TEXT("Internationalization"), TEXT("Language"), GGameIni) : Configured);
	}
#endif
	DisplayCalibration = FSceneViewExtensions::NewExtension<FknightDisplayCalibrationViewExtension>(this);
}

#if WITH_EDITOR
void UknightSettingsSubsystem::SetPreviewLanguage(const FString& Language)
{
	PreviewLanguage = FInternationalization::Get().GetPrioritizedCultureNames(Language).Contains(TEXT("ko")) ? TEXT("en") : Language;
	FTextLocalizationManager::Get().EnableGameLocalizationPreview(PreviewLanguage);
}
#endif

void UknightSettingsSubsystem::Deinitialize()
{
	DisplayCalibration.Reset();
	Super::Deinitialize();
}

UknightSharedSettings* UknightSettingsSubsystem::GetSharedSettings()
{
	if (!SharedSettings)
	{
		if (const ULocalPlayer* const LocalPlayer = GetLocalPlayer())
		{
			SharedSettings = Cast<UknightSharedSettings>(
				ULocalPlayerSaveGame::LoadOrCreateSaveGameForLocalPlayer(UknightSharedSettings::StaticClass(), LocalPlayer, SlotName));
			ApplyAudioSettings();
			ApplyCombatGuideSize();
		}
	}
	RegisterMappableContexts();
	return SharedSettings;
}

void UknightSettingsSubsystem::RegisterMappableContexts()
{
	if (bMappableContextsRegistered || !GetLocalPlayer()) return;
	UEnhancedInputLocalPlayerSubsystem* const Input = GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
	UEnhancedInputUserSettings* const Keys = Input ? Input->GetUserSettings() : nullptr;
	if (!Keys) return;
	const TCHAR* const ContextPaths[] = {
		TEXT("/Game/Input/IMC_Default.IMC_Default"),
		TEXT("/Game/Input/IMC_MouseLook.IMC_MouseLook"),
		TEXT("/Game/Knight/Input/IMC_Knight_Combat.IMC_Knight_Combat")
	};
	for (const TCHAR* Path : ContextPaths)
	{
		const UInputMappingContext* const Context = LoadObject<UInputMappingContext>(nullptr, Path);
		if (!Context) return;
		Keys->RegisterInputMappingContext(Context);
	}
	bMappableContextsRegistered = true;
	if (SharedSettings && SharedSettings->GetSavedDataVersion() < UknightSharedSettings::KeyboardDefaultsVersion)
	{
		const bool bChanged = MigrateKeyboardDefaults(*Keys);
		if (bChanged) Keys->ApplySettings();
		const auto* PlayerInput = Input->GetPlayerInput();
		if (!bChanged || (PlayerInput && UGameplayStatics::SaveGameToSlot(Keys, PlayerInput->GetUserSettingsSaveFileName(), GetLocalPlayer()->GetLocalPlayerIndex())))
			SharedSettings->SaveGameToSlotForLocalPlayer();
	}
}

void UknightSettingsSubsystem::PlayerControllerChanged(APlayerController* NewPlayerController)
{
	Super::PlayerControllerChanged(NewPlayerController);
	if (NewPlayerController)
	{
		GetSharedSettings();
		ApplyGamepadSettings(NewPlayerController);
	}
}

void UknightSettingsSubsystem::ApplyGamepadSettings(APlayerController* Controller)
{
	if (!SharedSettings) return;
	if (Controller)
	{
		Controller->ForceFeedbackScale = FMath::Clamp(SharedSettings->VibrationScale, 0.f, 1.f);
		if (Controller->bForceFeedbackEnabled && !SharedSettings->bVibrationEnabled)
		{
			// Discard active pulses so they cannot resume when vibration is re-enabled.
			Controller->ClientStopForceFeedback(nullptr, NAME_None);
		}
		Controller->bForceFeedbackEnabled = SharedSettings->bVibrationEnabled;
	}
	if (auto* Prompts = GetLocalPlayer()->GetSubsystem<UknightInputPromptDevice>())
	{
		Prompts->SetButtonIconMode(SharedSettings->ButtonIcons);
	}
}

bool UknightSettingsSubsystem::SaveSharedSettings()
{
	if (!GetSharedSettings() || !SharedSettings->SaveGameToSlotForLocalPlayer()) return false;
	ApplyGamepadSettings(GetLocalPlayer()->GetPlayerController(GetWorld()));
	ApplyAudioSettings();
	ApplyCombatGuideSize();
	return true;
}

float UknightSettingsSubsystem::GetCombatGuideScale(const ULocalPlayer* Player)
{
	const auto* Settings = ULocalPlayer::GetSubsystem<UknightSettingsSubsystem>(Player);
	return Settings ? Settings->CombatGuideScale : 1.15f;
}

void UknightSettingsSubsystem::ApplyCombatGuideSize()
{
	if (!SharedSettings) return;
	float Scale = 1.15f;
	switch (SharedSettings->CombatGuideTextSize)
	{
	case EKnightCombatGuideSize::Large: Scale = 1.35f; break;
	case EKnightCombatGuideSize::ExtraLarge: Scale = 1.55f; break;
	default: break;
	}
	if (CombatGuideScale != Scale)
	{
		CombatGuideScale = Scale;
		OnCombatGuideSizeChanged.Broadcast();
	}
}

bool UknightSettingsSubsystem::AreSubtitlesEnabled()
{
	const UknightSharedSettings* const Settings = GetSharedSettings();
	return Settings && Settings->bSubtitlesEnabled;
}

bool UknightSettingsSubsystem::IsDamageReadoutEnabled(const ULocalPlayer* Player)
{
	UknightSettingsSubsystem* const Subsystem = Player ? Player->GetSubsystem<UknightSettingsSubsystem>() : nullptr;
	const UknightSharedSettings* const Settings = Subsystem ? Subsystem->GetSharedSettings() : nullptr;
	return !Settings || Settings->bDamageReadoutEnabled;
}

void UknightSettingsSubsystem::ApplyAudioSettings()
{
	const ULocalPlayer* const LocalPlayer = GetLocalPlayer();
	UknightAudioSubsystem* const Audio = LocalPlayer && LocalPlayer->GetGameInstance()
		? LocalPlayer->GetGameInstance()->GetSubsystem<UknightAudioSubsystem>() : nullptr;
	if (!Audio || !SharedSettings)
	{
		return;
	}
	Audio->SetCategoryVolume(TEXT("Master"), SharedSettings->MasterVolume);
	Audio->SetCategoryVolume(TEXT("Music"), SharedSettings->MusicVolume);
	Audio->SetCategoryVolume(TEXT("SFX"), SharedSettings->SFXVolume);
	Audio->SetCategoryVolume(TEXT("Voice"), SharedSettings->VoiceVolume);
	FApp::SetUnfocusedVolumeMultiplier(SharedSettings->bMuteWhenUnfocused ? 0.f : 1.f);
	Audio->SetDubbingCulture(SharedSettings->DubbingCulture);
	SharedSettings->DubbingCulture = Audio->GetDubbingCulture();
}

void UknightSettingsSubsystem::PreviewDisplaySettings(float FieldOfViewOffset, float Brightness, float Gamma)
{
	bDisplayPreviewActive = true;
	PreviewFieldOfViewOffset = FMath::Clamp(FieldOfViewOffset, -20.f, 30.f);
	PreviewBrightness = KnightDisplayCalibration::Sanitize(Brightness);
	PreviewGamma = KnightDisplayCalibration::Sanitize(Gamma);
	RefreshActiveCamera();
}

void UknightSettingsSubsystem::EndDisplayPreview()
{
	if (bDisplayPreviewActive)
	{
		bDisplayPreviewActive = false;
		RefreshActiveCamera();
	}
}

void UknightSettingsSubsystem::GetEffectiveDisplaySettings(float& FieldOfViewOffset, float& Brightness, float& Gamma)
{
	const UknightSharedSettings* const Settings = GetSharedSettings();
	FieldOfViewOffset = bDisplayPreviewActive ? PreviewFieldOfViewOffset : Settings ? Settings->FieldOfViewOffset : 0.f;
	Brightness = KnightDisplayCalibration::Sanitize(bDisplayPreviewActive ? PreviewBrightness : Settings ? Settings->Brightness : 1.f);
	Gamma = KnightDisplayCalibration::Sanitize(bDisplayPreviewActive ? PreviewGamma : Settings ? Settings->Gamma : 1.f);
}

void UknightSettingsSubsystem::RefreshActiveCamera()
{
	const ULocalPlayer* const Player = GetLocalPlayer();
	APlayerController* const Controller = Player ? Player->GetPlayerController(Player->GetWorld()) : nullptr;
	if (Controller && Controller->PlayerCameraManager)
	{
		// Paused menu worlds do not tick their camera; refresh the cached view and PP blends now.
		Controller->PlayerCameraManager->UpdateCamera(0.f);
	}
}
