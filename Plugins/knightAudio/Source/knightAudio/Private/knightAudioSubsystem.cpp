#include "knightAudioSubsystem.h"

#include "AudioModulationStatics.h"
#include "Components/AudioComponent.h"
#include "AudioDeviceHandle.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Internationalization/Internationalization.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "SoundControlBus.h"
#include "SoundControlBusMix.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "UObject/UObjectGlobals.h"
#include "knightAudioModule.h"
#include "knightAudioSettings.h"

const TArray<FString>& UknightAudioSubsystem::GetDubbingCultures()
{
	// The zh-Hans and zh-Hant tracks have identical audio for every pilot line.
	static const TArray<FString> Cultures = { TEXT("en"), TEXT("ja"), TEXT("zh-Hans") };
	return Cultures;
}

void UknightAudioSubsystem::SetDubbingCulture(const FString& Culture)
{
	const FString Language = Culture == TEXT("zh-Hant") ? TEXT("zh-Hans") : Culture;
	DubbingCulture = GetDubbingCultures().Contains(Language) ? Language : TEXT("en");
}

USoundBase* UknightAudioSubsystem::GetPlaybackVoice(USoundBase* Source) const
{
	const FString Package = Source->GetOutermost()->GetName();
	const auto LoadTrack = [Source, &Package](const FString& Culture) -> USoundBase*
	{
		const FString Localized = FPackageName::GetLocalizedPackagePath(Package, Culture);
		if (Localized == Package) return nullptr;
		const FSoftObjectPath Path(FTopLevelAssetPath(FName(*Localized), Source->GetFName()));
		return Cast<USoundBase>(Path.TryLoad());
	};
	if (USoundBase* Track = LoadTrack(DubbingCulture)) return Track;
	UE_LOG(LogknightAudio, Warning, TEXT("Missing pilot dub %s for %s."), *DubbingCulture, *Package);
	return DubbingCulture == TEXT("en") ? nullptr : LoadTrack(TEXT("en"));
}

UknightAudioSettings::UknightAudioSettings()
{
	SoundClasses.Add(TEXT("Master"), FSoftObjectPath(TEXT("/Game/Knight/Audio/Settings/SC_Knight_Master.SC_Knight_Master")));
	SoundClasses.Add(TEXT("Music"), FSoftObjectPath(TEXT("/Game/Knight/Audio/Settings/SC_Knight_BGM.SC_Knight_BGM")));
	SoundClasses.Add(TEXT("SFX"), FSoftObjectPath(TEXT("/Game/Knight/Audio/Settings/SC_Knight_SFX.SC_Knight_SFX")));
	SoundClasses.Add(TEXT("Voice"), FSoftObjectPath(TEXT("/Game/Knight/Audio/Settings/SC_Knight_Voice.SC_Knight_Voice")));
}

void UknightAudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// Command-line text cultures can supersede the project's asset-group default at startup.
	FInternationalization::Get().SetCurrentAssetGroupCulture(TEXT("KnightVoiceSource"), TEXT("ko"));
	PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &ThisClass::HandlePostLoadMap);
	WorldInitializedHandle = FWorldDelegates::OnWorldInitializedActors.AddUObject(this, &ThisClass::HandleWorldInitialized);
}

void UknightAudioSubsystem::Deinitialize()
{
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);
	FWorldDelegates::OnWorldInitializedActors.Remove(WorldInitializedHandle);
	if (UWorld* const World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr)
	{
		if (USoundMix* const Mix = LoadedUserSoundMix.Get(); Mix && World->AllowAudioPlayback()
			&& World->GetAudioDevice() && World->GetAudioDevice().GetDeviceID() == PushedSoundMixDeviceId)
		{
			UGameplayStatics::PopSoundMixModifier(World, Mix);
		}
	}
	FTSTicker::RemoveTicker(MusicReplayTicker);
	ClearVoices();
	Super::Deinitialize();
}

void UknightAudioSubsystem::HandlePostLoadMap(UWorld* LoadedWorld)
{
	if (LoadedWorld && LoadedWorld->GetGameInstance() == GetGameInstance())
	{
		ApplyAllVolumes(LoadedWorld);
		// Lines queued in the previous map belong to it.
		ClearVoices();
	}
}

void UknightAudioSubsystem::HandleWorldInitialized(const FActorsInitializedParams& Params)
{
	if (!Params.World || Params.World->GetGameInstance() != GetGameInstance()) return;
	const TWeakObjectPtr<UWorld> WeakWorld(Params.World);
	Params.World->OnWorldBeginPlay.AddWeakLambda(this, [this, WeakWorld]
	{
		if (UWorld* const World = WeakWorld.Get()) ApplyAllVolumes(World);
	});
}

bool UknightAudioSubsystem::EnsureUserSoundMix(UWorld* World, USoundMix* SoundMix)
{
	if (!World || !SoundMix || !World->AllowAudioPlayback() || !GEngine || !GEngine->UseSound()) return false;
	const FAudioDeviceHandle Device = World->GetAudioDevice();
	if (!Device) return false;
	if (PushedSoundMixDeviceId != Device.GetDeviceID())
	{
		UGameplayStatics::PushSoundMixModifier(World, SoundMix);
		PushedSoundMixDeviceId = Device.GetDeviceID();
	}
	return true;
}

USoundMix* UknightAudioSubsystem::GetUserSoundMix()
{
	if (!LoadedUserSoundMix)
	{
		LoadedUserSoundMix = Cast<USoundMix>(GetDefault<UknightAudioSettings>()->UserSoundMix.TryLoad());
	}
	return LoadedUserSoundMix;
}

USoundClass* UknightAudioSubsystem::GetSoundClass(FName Category)
{
	if (const TObjectPtr<USoundClass>* Loaded = LoadedSoundClasses.Find(Category))
	{
		return Loaded->Get();
	}
	const FSoftObjectPath* ClassPath = GetDefault<UknightAudioSettings>()->SoundClasses.Find(Category);
	USoundClass* SoundClass = ClassPath ? Cast<USoundClass>(ClassPath->TryLoad()) : nullptr;
	if (SoundClass)
	{
		LoadedSoundClasses.Add(Category, SoundClass);
	}
	return SoundClass;
}

void UknightAudioSubsystem::ApplyAllVolumes(UWorld* World)
{
	if (!World)
	{
		return;
	}
	const UknightAudioSettings* const Settings = GetDefault<UknightAudioSettings>();
	if (USoundMix* const SoundMix = GetUserSoundMix())
	{
		EnsureUserSoundMix(World, SoundMix);
	}
	if (USoundControlBusMix* const Mix = Cast<USoundControlBusMix>(Settings->UserVolumeMix.TryLoad()))
	{
		UAudioModulationStatics::ActivateBusMix(World, Mix);
	}
	for (const TPair<FName, float>& Entry : Volumes)
	{
		ApplyVolume(World, Entry.Key, Entry.Value);
	}
}

void UknightAudioSubsystem::SetCategoryVolume(FName Category, float Volume)
{
	const float Clamped = FMath::Clamp(Volume, 0.f, 1.f);
	Volumes.Add(Category, Clamped);
	ApplyVolume(GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr, Category, Clamped);
}

float UknightAudioSubsystem::GetCategoryVolume(FName Category) const
{
	const float* const Volume = Volumes.Find(Category);
	return Volume ? *Volume : 1.f;
}

void UknightAudioSubsystem::ApplyVolume(UWorld* World, FName Category, float Volume)
{
	if (!World)
	{
		return;
	}
	const UknightAudioSettings* const Settings = GetDefault<UknightAudioSettings>();
	USoundMix* const SoundMix = GetUserSoundMix();
	USoundClass* const SoundClass = GetSoundClass(Category);
	if (SoundMix && SoundClass)
	{
		if (EnsureUserSoundMix(World, SoundMix))
		{
			// Voice is the pilot-only child of Master. The mix also updates an already playing line.
			const float RampTime = Category == TEXT("Voice") ? .02f : .1f;
			UGameplayStatics::SetSoundMixClassOverride(World, SoundMix, SoundClass, Volume, 1.f, RampTime,
				Category == TEXT("Master"));
		}
		return;
	}
	const FSoftObjectPath* const BusPath = Settings->VolumeBuses.Find(Category);
	USoundControlBus* const Bus = BusPath ? Cast<USoundControlBus>(BusPath->TryLoad()) : nullptr;
	if (!Bus)
	{
		UE_LOG(LogknightAudio, Warning, TEXT("No control bus for volume category %s (Project Settings > Knight Audio)."), *Category.ToString());
		return;
	}
	UAudioModulationStatics::SetGlobalBusMixValue(World, Bus, Volume, 0.1f);
}

float UknightAudioSubsystem::ResolveFadeTime(float FadeTime) const
{
	return FadeTime >= 0.f ? FadeTime : GetDefault<UknightAudioSettings>()->DefaultMusicFadeTime;
}

void UknightAudioSubsystem::PlayMusic(USoundBase* Music, float FadeTime, float LoopGap, float StartTime)
{
	UWorld* const World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (!World || !Music)
	{
		return;
	}
	const float Fade = ResolveFadeTime(FadeTime);
	if (UAudioComponent* const Current = MusicComponent.Get())
	{
		if (Current->GetSound() == Music && Current->IsPlaying())
		{
			if (!FMath::IsNearlyEqual(MusicVolumeScale, 1.f))
			{
				MusicVolumeScale = 1.f;
				Current->AdjustVolume(Fade, 1.f);
			}
			return;
		}
		Current->OnAudioFinishedNative.RemoveAll(this);
		Current->FadeOut(Fade, 0.f);
	}
	FTSTicker::RemoveTicker(MusicReplayTicker);
	MusicReplayTicker.Reset();

	// A track replayed after a gap must outlive its first play, so it is not auto-destroyed.
	const bool bReplay = LoopGap > 0.f;
	UAudioComponent* const NewMusic = UGameplayStatics::CreateSound2D(World, Music, 1.f, 1.f, 0.f, nullptr, false, !bReplay);
	if (!NewMusic)
	{
		return;
	}
	NewMusic->SoundClassOverride = GetSoundClass(TEXT("Music"));
	NewMusic->SetIntParameter(GetDefault<UknightAudioSettings>()->MusicStateParameter, MusicState);
	if (bReplay)
	{
		NewMusic->OnAudioFinishedNative.AddUObject(this, &ThisClass::HandleMusicFinished);
	}
	// Progress is only reported for sounds that had a listener when they started.
	NewMusic->OnAudioPlaybackPercentNative.AddWeakLambda(this, [this](const UAudioComponent* Component, const USoundWave* Wave, float Percent)
	{
		if (Component == MusicComponent.Get()) OnMusicPlaybackPercent.Broadcast(Component, Wave, Percent);
	});
	NewMusic->FadeIn(Fade, 1.f, FMath::Max(StartTime, 0.f));
	MusicComponent = NewMusic;
	MusicLoopGap = LoopGap;
	MusicVolumeScale = 1.f;
}

void UknightAudioSubsystem::HandleMusicFinished(UAudioComponent* Component)
{
	if (Component != MusicComponent.Get() || MusicReplayTicker.IsValid())
	{
		return;
	}
	MusicReplayTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		MusicReplayTicker.Reset();
		ReplayMusic();
		return false;
	}), MusicLoopGap);
}

void UknightAudioSubsystem::ReplayMusic()
{
	if (UAudioComponent* const Current = MusicComponent.Get())
	{
		Current->SetIntParameter(GetDefault<UknightAudioSettings>()->MusicStateParameter, MusicState);
		Current->Play();
		if (!FMath::IsNearlyEqual(MusicVolumeScale, 1.f))
		{
			Current->AdjustVolume(0.f, MusicVolumeScale);
		}
	}
}

void UknightAudioSubsystem::StopMusic(float FadeTime)
{
	FTSTicker::RemoveTicker(MusicReplayTicker);
	MusicReplayTicker.Reset();
	if (UAudioComponent* const Current = MusicComponent.Get())
	{
		Current->OnAudioFinishedNative.RemoveAll(this);
		Current->FadeOut(ResolveFadeTime(FadeTime), 0.f);
	}
	MusicComponent.Reset();
	MusicVolumeScale = 1.f;
}

void UknightAudioSubsystem::SetMusicVolume(float Volume, float FadeTime)
{
	MusicVolumeScale = FMath::Clamp(Volume, 0.f, 1.f);
	UAudioComponent* const Current = MusicComponent.Get();
	if (Current)
	{
		Current->AdjustVolume(FMath::Max(FadeTime, 0.f), MusicVolumeScale);
	}
	UE_LOG(LogknightAudio, Log, TEXT("Music volume scale %.2f (fade %.2fs, playing=%d)."),
		MusicVolumeScale, FadeTime, Current && Current->IsPlaying() ? 1 : 0);
}

bool UknightAudioSubsystem::IsMusicPlaying() const
{
	const UAudioComponent* const Current = MusicComponent.Get();
	return Current && Current->IsPlaying();
}

void UknightAudioSubsystem::PlayVoice(USoundBase* Voice, bool bUrgent)
{
	QueueVoice(Voice, bUrgent, true);
}

void UknightAudioSubsystem::QueueVoice(USoundBase* Voice, bool bUrgent, bool bCanExpire)
{
	if (!Voice)
	{
		return;
	}
	UAudioComponent* const Current = VoiceComponent.Get();
	// Persistent notices have distinct gameplay triggers, e.g. a repaired part breaking again.
	if (bCanExpire && ((Current && Current->IsPlaying() && ActiveVoiceSource.Get() == Voice) || VoiceQueue.Contains(Voice)))
	{
		return;
	}
	if (IsSubtitleOnly(Voice))
	{
		ShowSubtitleOnly(Voice, TEXT("subtitle-only line"));
		return;
	}
	// Back-to-back ordinary callouts made the pilot talk constantly. Keep the text, skip the audio.
	const float ChatterGap = GetDefault<UknightAudioSettings>()->ChatterGap;
	if (bCanExpire && !bUrgent && ChatterGap > 0.f && (IsVoicePlaying() || FPlatformTime::Seconds() - LastVoiceTime < ChatterGap))
	{
		ShowSubtitleOnly(Voice, TEXT("inside chatter gap"));
		return;
	}
	// A time-critical mechanic can interrupt ordinary chatter or the queue gap.
	// Let a notice that promises full playback finish, and keep other pending notices.
	if (bUrgent && !bCanExpire && (!IsVoicePlaying() || bPlayingExpirableVoice))
	{
		FTSTicker::RemoveTicker(VoiceGapTicker);
		VoiceGapTicker.Reset();
		if (Current)
		{
			Current->OnAudioFinishedNative.RemoveAll(this);
			Current->Stop();
			VoiceComponent.Reset();
			ActiveVoiceSource = nullptr;
		}
	}
	if (!IsVoicePlaying() && !VoiceGapTicker.IsValid())
	{
		StartVoice(Voice, bCanExpire);
		return;
	}
	const int32 Index = bUrgent ? 0 : VoiceQueue.Num();
	VoiceQueue.Insert(Voice, Index);
	const double Deadline = bCanExpire ? FPlatformTime::Seconds() + GetDefault<UknightAudioSettings>()->VoiceMaxWait : TNumericLimits<double>::Max();
	VoiceQueueDeadlines.Insert(Deadline, Index);
}

bool UknightAudioSubsystem::IsVoicePlaying() const
{
	const UAudioComponent* const Current = VoiceComponent.Get();
	return Current && Current->IsPlaying();
}

void UknightAudioSubsystem::StartVoice(USoundBase* Voice, bool bCanExpire)
{
	UWorld* const World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	// Resolve at the head of the queue so pending lines follow a newly applied language.
	USoundBase* Track = Voice;
	if (Voice->GetOutermost()->GetName().StartsWith(TEXT("/Game/Knight/Audio/Voice/VO_Pilot_")))
	{
		Track = GetPlaybackVoice(Voice);
		if (!Track)
		{
			ShowSubtitleOnly(Voice, TEXT("missing pilot dub"));
			// No audio component will signal completion for this line.
			HandleVoiceFinished(nullptr);
			return;
		}
		// A muted non-looping wave normally finishes early, shortening its subtitle and queue slot.
		// Keep the pilot playhead advancing so unmuting resumes the same sentence.
		if (Track->VirtualizationMode != EVirtualizationMode::PlayWhenSilent)
		{
			Track->VirtualizationMode = EVirtualizationMode::PlayWhenSilent;
		}
	}
	UAudioComponent* const Component = World ? UGameplayStatics::CreateSound2D(World, Track, 1.f, 1.f, 0.f, nullptr, false, true) : nullptr;
	if (!Component)
	{
		return;
	}
	Component->SoundClassOverride = GetSoundClass(TEXT("Voice"));
	Component->OnAudioFinishedNative.AddUObject(this, &ThisClass::HandleVoiceFinished);
	Component->Play();
	VoiceComponent = Component;
	ActiveVoiceSource = Voice;
	bPlayingExpirableVoice = bCanExpire;
	LastVoiceTime = FPlatformTime::Seconds();
	UE_LOG(LogknightAudio, Verbose, TEXT("Voice %s"), *GetNameSafe(Track));
	OnVoiceStarted.Broadcast(Track);
}

void UknightAudioSubsystem::ShowSubtitleOnly(USoundBase* Voice, const TCHAR* Reason)
{
	UE_LOG(LogknightAudio, Verbose, TEXT("Voice %s not spoken (%s)"), *GetNameSafe(Voice), Reason);
	OnVoiceStarted.Broadcast(Voice);
}

bool UknightAudioSubsystem::IsSubtitleOnly(const USoundBase* Voice)
{
	const TArray<FSoftObjectPath>& Silent = GetDefault<UknightAudioSettings>()->SubtitleOnlyVoices;
	if (!Voice || Silent.IsEmpty())
	{
		return false;
	}
	// The playing asset may be a localized copy (L10N/<culture>/...). Compare its source asset.
	const FSoftObjectPath Source(FTopLevelAssetPath(FName(*FPackageName::GetSourcePackagePath(Voice->GetOutermost()->GetName())), Voice->GetFName()));
	return Silent.Contains(Source);
}

void UknightAudioSubsystem::HandleVoiceFinished(UAudioComponent* Component)
{
	if (Component != VoiceComponent.Get())
	{
		return;
	}
	VoiceComponent.Reset();
	ActiveVoiceSource = nullptr;
	LastVoiceTime = FPlatformTime::Seconds();
	if (VoiceQueue.IsEmpty() || VoiceGapTicker.IsValid())
	{
		return;
	}
	VoiceGapTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		VoiceGapTicker.Reset();
		PlayNextVoice();
		return false;
	}), GetDefault<UknightAudioSettings>()->VoiceQueueGap);
}

void UknightAudioSubsystem::PlayNextVoice()
{
	const double Now = FPlatformTime::Seconds();
	while (!VoiceQueue.IsEmpty())
	{
		USoundBase* const Next = VoiceQueue[0];
		const double Deadline = VoiceQueueDeadlines[0];
		VoiceQueue.RemoveAt(0);
		VoiceQueueDeadlines.RemoveAt(0);
		if (Next && Now <= Deadline)
		{
			StartVoice(Next, Deadline != TNumericLimits<double>::Max());
			return;
		}
	}
}

void UknightAudioSubsystem::StopVoices(float FadeTime)
{
	UAudioComponent* const Current = VoiceComponent.Get();
	ClearVoices();
	if (Current)
	{
		Current->OnAudioFinishedNative.RemoveAll(this);
		Current->FadeOut(FMath::Max(FadeTime, 0.f), 0.f);
	}
}

void UknightAudioSubsystem::ClearVoices()
{
	FTSTicker::RemoveTicker(VoiceGapTicker);
	VoiceGapTicker.Reset();
	VoiceQueue.Reset();
	VoiceQueueDeadlines.Reset();
	VoiceComponent.Reset();
	ActiveVoiceSource = nullptr;
}

void UknightAudioSubsystem::SetMusicState(int32 State)
{
	MusicState = State;
	if (UAudioComponent* const Current = MusicComponent.Get())
	{
		Current->SetIntParameter(GetDefault<UknightAudioSettings>()->MusicStateParameter, State);
	}
}

void UknightAudioSubsystem::SetMusicFloatParameter(FName Name, float Value)
{
	if (UAudioComponent* const Current = MusicComponent.Get())
	{
		Current->SetFloatParameter(Name, Value);
	}
}

void UknightAudioSubsystem::TriggerMusicParameter(FName Name)
{
	if (UAudioComponent* const Current = MusicComponent.Get())
	{
		Current->SetTriggerParameter(Name);
	}
}
