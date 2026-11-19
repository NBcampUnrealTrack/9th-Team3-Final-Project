#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR
class UWorld;
struct FKnightLandingRecordingState;

/** Opt-in real-time capture for the isolated raid check. Pixels and the game's master mix share a sample clock. */
class FKnightLandingRecording
{
public:
	FKnightLandingRecording();
	~FKnightLandingRecording();
	void Start(UWorld* World, const FString& Directory);
	void Stop(UWorld* World);

private:
	TUniquePtr<FKnightLandingRecordingState> State;
};
#endif
