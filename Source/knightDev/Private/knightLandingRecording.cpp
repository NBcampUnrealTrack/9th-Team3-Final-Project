#include "knightLandingRecording.h"

#if WITH_EDITOR
#include "Audio.h"
#include "AudioDevice.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "HAL/PlatformFileManager.h"
#include "ISubmixBufferListener.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeLock.h"
#include "Framework/Application/SlateApplication.h"
#include "Raid/knightRaidGameMode.h"
#include "Raid/knightRaidIntroDirector.h"
#include "Rendering/SlateRenderer.h"
#include "RenderingThread.h"
#include "RHICommandList.h"
#include "RHIGPUReadback.h"
#include "Slate/SlateViewportProvider.h"
#include "Tasks/Pipe.h"

namespace
{
class FRecordedMix final : public ISubmixBufferListener
{
public:
	void OnNewSubmixBuffer(const USoundSubmix*, float* Buffer, int32 Count, int32 Channels, int32 Rate, double) override
	{
		FScopeLock Lock(&Mutex);
		if (bFinished || Count <= 0 || Channels <= 0 || Rate <= 0) return;
		if (Samples.IsEmpty())
		{
			NumChannels = Channels;
			SampleRate = Rate;
			Samples.Reserve(20 * Channels * Rate);
		}
		if (NumChannels != Channels || SampleRate != Rate) return;
		BlockStart = double(Samples.Num()) / (Rate * Channels);
		BlockDuration = double(Count) / (Rate * Channels);
		BlockWallTime = FPlatformTime::Seconds();
		Samples.Append(Buffer, Count);
	}

	bool IsRenderingAudio() const override { return true; }

	double GetSampleTime()
	{
		FScopeLock Lock(&Mutex);
		return BlockStart + FMath::Clamp(FPlatformTime::Seconds() - BlockWallTime, 0., BlockDuration);
	}

	void WriteWave(const FString& Path)
	{
		TArray<float> Recorded;
		{
			FScopeLock Lock(&Mutex);
			bFinished = true;
			Recorded = MoveTemp(Samples);
		}
		if (Recorded.IsEmpty()) return;
		TArray<int16> PCM;
		PCM.Reserve(Recorded.Num());
		for (const float Sample : Recorded)
			PCM.Add(FMath::RoundToInt(FMath::Clamp(Sample, -1.f, 1.f) * 32767.f));
		TArray<uint8> Wave;
		SerializeWaveFile(Wave, reinterpret_cast<const uint8*>(PCM.GetData()), PCM.Num() * sizeof(int16), NumChannels, SampleRate);
		FFileHelper::SaveArrayToFile(Wave, *Path);
	}

private:
	FCriticalSection Mutex;
	TArray<float> Samples;
	int32 NumChannels = 0, SampleRate = 0;
	double BlockStart = 0., BlockDuration = 0., BlockWallTime = 0.;
	bool bFinished = false;
};
}

struct FKnightLandingRecordingState
{
	struct FFrame
	{
		TUniquePtr<FRHIGPUTextureReadback> Readback;
		int32 Width = 0, Height = 0;
		double MixSeconds = 0.;
		float WorldSeconds = 0.f, IntroSeconds = -1.f;
		EPixelFormat Format = PF_Unknown;
	};

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UGameViewportClient> GameViewport;
	TSharedPtr<SWindow> Window;
	FString Directory;
	FString Timeline = TEXT("frame,width,height,mix_s,world_s,intro_s,format\n");
	TUniquePtr<IFileHandle> Pixels;
	TSharedPtr<FRecordedMix> Mix;
	FDelegateHandle OnPresent;
	FDelegateHandle OnBeginDraw;
	UE::Tasks::FPipe DiskWrites{TEXT("Landing movie output")};
	FFrame Ring[5];
	int32 Head = 0, Queued = 0, Written = 0;
	float WorldSeconds = 0.f, IntroSeconds = -1.f;
	double LastCapture = -1.;

	// Capture pose metadata before this draw's render commands. CoreTicker runs after Slate presents.
	void OnDraw()
	{
		if (!World.IsValid()) return;
		const auto* GameMode = World->GetAuthGameMode<AknightRaidGameMode>();
		const auto* Director = GameMode ? GameMode->GetBossEntrance() : nullptr;
		const float Elapsed = Director ? Director->GetPresentationTime() : -1.f;
		ENQUEUE_RENDER_COMMAND(KnightLandingFrameTime)([this, Seconds = World->GetTimeSeconds(), Elapsed](FRHICommandListImmediate&)
		{
			WorldSeconds = Seconds;
			IntroSeconds = Elapsed;
		});
	}

	// Only map a copy once its GPU fence has signalled. Keep row alignment out of the file.
	void DrainReadyFrames()
	{
		while (Queued)
		{
			FFrame& Frame = Ring[Head];
			if (!Frame.Readback->IsReady()) break;
			int32 Pitch = 0;
			const uint8* Source = static_cast<const uint8*>(Frame.Readback->Lock(Pitch));
			if (Source)
			{
				const int32 RowBytes = Frame.Width * sizeof(FColor);
				TArray<uint8> Packed;
				Packed.SetNumUninitialized(RowBytes * Frame.Height);
				for (int32 Row = 0; Row < Frame.Height; ++Row)
					FMemory::Memcpy(Packed.GetData() + Row * RowBytes, Source + Row * Pitch * sizeof(FColor), RowBytes);
				const FString Metadata = FString::Printf(TEXT("%d,%d,%.6f,%.6f,%.6f,%s\n"), Frame.Width, Frame.Height,
					Frame.MixSeconds, Frame.WorldSeconds, Frame.IntroSeconds, GetPixelFormatString(Frame.Format));
				DiskWrites.Launch(UE_SOURCE_LOCATION, [this, Bytes = MoveTemp(Packed), Metadata]()
				{
					if (Pixels->Write(Bytes.GetData(), Bytes.Num()))
						Timeline += FString::Printf(TEXT("%d,"), Written++) + Metadata;
				});
			}
			Frame.Readback->Unlock();
			Head = (Head + 1) % UE_ARRAY_COUNT(Ring);
			--Queued;
		}
	}

	void OnBackBuffer(SWindow& InWindow, ISlateViewportProvider& Viewport)
	{
		if (&InWindow != Window.Get()) return;
		DrainReadyFrames();
		const double Now = FPlatformTime::Seconds();
		if (Queued == UE_ARRAY_COUNT(Ring) || Now - LastCapture < 1. / 60.) return;
		FRHITexture* Buffer = Viewport.GetBackBufferResource();
		if (!Buffer) return;
		const EPixelFormat Format = Buffer->GetFormat();
		if (Format != PF_B8G8R8A8 && Format != PF_A2B10G10R10 && Format != PF_R8G8B8A8) return;

		// Timestamp the presented frame here, independently of subsequent GPU/IO latency.
		FFrame& Frame = Ring[(Head + Queued) % UE_ARRAY_COUNT(Ring)];
		if (!Frame.Readback) Frame.Readback = MakeUnique<FRHIGPUTextureReadback>(TEXT("KnightLandingFrame"));
		Frame.Width = Buffer->GetSizeX();
		Frame.Height = Buffer->GetSizeY();
		Frame.Format = Format;
		Frame.MixSeconds = Mix->GetSampleTime();
		Frame.WorldSeconds = WorldSeconds;
		Frame.IntroSeconds = IntroSeconds;
		FRHICommandListImmediate& Commands = FRHICommandListImmediate::Get();
		Commands.Transition(FRHITransitionInfo(Buffer, ERHIAccess::Unknown, ERHIAccess::CopySrc));
		Frame.Readback->EnqueueCopy(Commands, Buffer);
		Commands.Transition(FRHITransitionInfo(Buffer, ERHIAccess::CopySrc, ERHIAccess::Present));
		LastCapture = Now;
		++Queued;
	}
};

FKnightLandingRecording::FKnightLandingRecording() = default;
FKnightLandingRecording::~FKnightLandingRecording()
{
	if (State) Stop(State->World.Get());
}

void FKnightLandingRecording::Start(UWorld* World, const FString& Directory)
{
	if (State || !World || !FParse::Param(FCommandLine::Get(), TEXT("KnightLandingRecord"))) return;
	FAudioDevice* Device = World->GetAudioDeviceRaw();
	UGameViewportClient* GameViewport = World->GetGameViewport();
	if (!Device || !GameViewport || !GameViewport->GetWindow() || !FSlateApplication::IsInitialized()) return;
	State = MakeUnique<FKnightLandingRecordingState>();
	State->Directory = Directory;
	State->World = World;
	State->Window = GameViewport->GetWindow();
	State->GameViewport = GameViewport;
	State->Pixels.Reset(FPlatformFileManager::Get().GetPlatformFile().OpenWrite(*(Directory / TEXT("Viewport.bgra"))));
	if (!State->Pixels) { State.Reset(); return; }
	State->Mix = MakeShared<FRecordedMix>();
	Device->RegisterSubmixBufferListener(State->Mix.ToSharedRef(), Device->GetMainSubmixObject());
	State->OnPresent = FSlateApplication::Get().GetRenderer()->OnBackBufferReadyToPresent().AddRaw(State.Get(), &FKnightLandingRecordingState::OnBackBuffer);
	State->OnBeginDraw = GameViewport->OnBeginDraw().AddRaw(State.Get(), &FKnightLandingRecordingState::OnDraw);
}

void FKnightLandingRecording::Stop(UWorld*)
{
	if (!State) return;
	if (State->GameViewport.IsValid()) State->GameViewport->OnBeginDraw().Remove(State->OnBeginDraw);
	FSlateApplication::Get().GetRenderer()->OnBackBufferReadyToPresent().Remove(State->OnPresent);
	ENQUEUE_RENDER_COMMAND(FinishKnightLandingFrames)([Recording = State.Get()](FRHICommandListImmediate& Commands)
	{
		Commands.SubmitAndBlockUntilGPUIdle();
		Recording->DrainReadyFrames();
	});
	FlushRenderingCommands();
	State->DiskWrites.WaitUntilEmpty();
	if (State->World.IsValid())
		if (FAudioDevice* Device = State->World->GetAudioDeviceRaw())
			Device->UnregisterSubmixBufferListener(State->Mix.ToSharedRef(), Device->GetMainSubmixObject());
	State->Mix->WriteWave(State->Directory / TEXT("GameMix.wav"));
	FFileHelper::SaveStringToFile(State->Timeline, *(State->Directory / TEXT("MovieTimes.csv")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	State.Reset();
}
#endif
