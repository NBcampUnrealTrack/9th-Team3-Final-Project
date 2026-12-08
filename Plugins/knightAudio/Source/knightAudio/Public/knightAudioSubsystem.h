#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Components/AudioComponent.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "knightAudioSubsystem.generated.h"

class UAudioComponent;
class USoundBase;
class USoundClass;
class USoundMix;
class UWorld;

DECLARE_MULTICAST_DELEGATE_OneParam(FknightVoiceStarted, USoundBase* /*Voice*/);

/**
 * Game-wide audio services.
 *
 * Volume: the user mix scales the sound classes, including active voices. Master scales their parent.
 * Audio Modulation buses serve as a fallback for categories without a class.
 *
 * Music: one looping music sound per world. SetMusicState writes an int parameter (MusicStateParameter)
 * so a MetaSound can switch layers or sections without restarting (explore, combat, enraged, victory).
 * A non-looping track can be repeated with a pause between plays (LoopGap).
 *
 * Voice: one voice line at a time. A line requested while another plays waits in a queue and follows it after
 * VoiceQueueGap. Combat callouts expire after VoiceMaxWait. One-time mechanic hints can wait until played.
 * SubtitleOnlyVoices and callouts inside ChatterGap are not spoken; OnVoiceStarted still fires so their subtitle shows.
 */
UCLASS()
class KNIGHTAUDIO_API UknightAudioSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	/** A voice line starts playing (after any wait in the queue). The HUD shows its subtitle from here. */
	FknightVoiceStarted OnVoiceStarted;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** 0..1. Unknown categories are logged and ignored. */
	UFUNCTION(BlueprintCallable, Category="Knight|Audio")
	void SetCategoryVolume(FName Category, float Volume);

	UFUNCTION(BlueprintPure, Category="Knight|Audio")
	float GetCategoryVolume(FName Category) const;

	/**
	 * Starts Music (replacing the current track with a crossfade). FadeTime below zero uses the default.
	 * LoopGap above zero replays a non-looping track that many seconds after it ends.
	 * StartTime starts the track that many seconds in (a section of a longer piece).
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Audio")
	void PlayMusic(USoundBase* Music, float FadeTime = -1.f, float LoopGap = 0.f, float StartTime = 0.f);

	/** Plays a voice line now, or queues it behind the one playing. Urgent lines go to the front of the queue. */
	UFUNCTION(BlueprintCallable, Category="Knight|Audio")
	void PlayVoice(USoundBase* Voice, bool bUrgent = false);

	bool IsVoicePlaying() const;

	/** Pilot language is independent of the text culture. Changes apply when the next line starts. */
	static const TArray<FString>& GetDubbingCultures();
	UFUNCTION(BlueprintCallable, Category="Knight|Audio")
	void SetDubbingCulture(const FString& Culture);
	UFUNCTION(BlueprintPure, Category="Knight|Audio")
	const FString& GetDubbingCulture() const { return DubbingCulture; }

	/** One-time mechanic hints can wait past the normal combat callout deadline. */
	void QueueVoice(USoundBase* Voice, bool bUrgent, bool bCanExpire);

	UFUNCTION(BlueprintCallable, Category="Knight|Audio")
	void StopMusic(float FadeTime = -1.f);

	/** 지금 재생 중인 음악 트랙의 볼륨 배율(0..1)을 조절한다. 사용자 설정(Music 카테고리 볼륨)은 바꾸지 않으며 새 음악 재생·정지 시 1로 돌아간다. */
	UFUNCTION(BlueprintCallable, Category="Knight|Audio")
	void SetMusicVolume(float Volume, float FadeTime = 0.5f);

	UFUNCTION(BlueprintPure, Category="Knight|Audio")
	float GetMusicVolume() const { return MusicVolumeScale; }

	UFUNCTION(BlueprintPure, Category="Knight|Audio")
	bool IsMusicPlaying() const;

	/**
	 * Fades out the voice line that is playing and drops the queued ones. Used when a fight ends so lines asked for during the
	 * fight do not play (and show their subtitles) over the ending; lines asked for afterwards play as usual.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Audio")
	void StopVoices(float FadeTime = 0.2f);

	/** Sets the music state parameter. Ignored while no music plays. */
	UFUNCTION(BlueprintCallable, Category="Knight|Audio")
	void SetMusicState(int32 State);

	UFUNCTION(BlueprintPure, Category="Knight|Audio")
	int32 GetMusicState() const { return MusicState; }

	/** The track playing now (null when none). */
	UAudioComponent* GetMusicComponent() const { return MusicComponent.Get(); }

	/** Playback progress of the current track, for gameplay timed to the music. Bound before play, so it reports from the start. */
	FOnAudioPlaybackPercentNative OnMusicPlaybackPercent;

	/** 지금 음악(MetaSound)의 입력 값을 바꾼다. 그 입력이 없는 음악(사운드 웨이브 등)은 그냥 무시한다. */
	UFUNCTION(BlueprintCallable, Category="Knight|Audio")
	void SetMusicFloatParameter(FName Name, float Value);

	/** 지금 음악(MetaSound)의 트리거 입력을 실행한다. */
	UFUNCTION(BlueprintCallable, Category="Knight|Audio")
	void TriggerMusicParameter(FName Name);

private:
	void HandlePostLoadMap(UWorld* LoadedWorld);
	void HandleWorldInitialized(const struct FActorsInitializedParams& Params);
	void ApplyAllVolumes(UWorld* World);
	void ApplyVolume(UWorld* World, FName Category, float Volume);
	bool EnsureUserSoundMix(UWorld* World, USoundMix* SoundMix);
	USoundMix* GetUserSoundMix();
	USoundClass* GetSoundClass(FName Category);
	float ResolveFadeTime(float FadeTime) const;
	void HandleMusicFinished(UAudioComponent* Component);
	void ReplayMusic();
	USoundBase* GetPlaybackVoice(USoundBase* Source) const;
	void StartVoice(USoundBase* Voice, bool bCanExpire);
	void HandleVoiceFinished(UAudioComponent* Component);
	void PlayNextVoice();
	/** Fires OnVoiceStarted without audio, so subtitle listeners still show the line. */
	void ShowSubtitleOnly(USoundBase* Voice, const TCHAR* Reason);
	static bool IsSubtitleOnly(const USoundBase* Voice);
	void ClearVoices();

	TMap<FName, float> Volumes;
	// The audio device keeps raw sound-class pointers in its async mix overrides.
	// Keep dynamically loaded assets alive for as long as this subsystem can use them.
	UPROPERTY(Transient)
	TObjectPtr<USoundMix> LoadedUserSoundMix;
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<USoundClass>> LoadedSoundClasses;
	// The modifier belongs to an audio device, which can survive a map change.
	uint32 PushedSoundMixDeviceId = MAX_uint32;
	TWeakObjectPtr<UAudioComponent> MusicComponent;
	int32 MusicState = 0;
	float MusicLoopGap = 0.f;
	float MusicVolumeScale = 1.f;
	FTSTicker::FDelegateHandle MusicReplayTicker;

	/** Pending voices in playback order, with matching expiry deadlines. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundBase>> VoiceQueue;
	TArray<double> VoiceQueueDeadlines;
	FString DubbingCulture = TEXT("ko");
	UPROPERTY(Transient)
	TObjectPtr<USoundBase> ActiveVoiceSource;
	TWeakObjectPtr<UAudioComponent> VoiceComponent;
	bool bPlayingExpirableVoice = false;
	/** FPlatformTime seconds when the last spoken line started or finished (ChatterGap). */
	double LastVoiceTime = -TNumericLimits<double>::Max();
	FTSTicker::FDelegateHandle VoiceGapTicker;
	FDelegateHandle PostLoadMapHandle;
	FDelegateHandle WorldInitializedHandle;
};
