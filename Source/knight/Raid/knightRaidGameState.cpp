#include "Raid/knightRaidGameState.h"

#include "Engine/World.h"
#include "Raid/knightRaidDefinition.h"
#include "knight.h"

bool AknightRaidGameState::ShouldShowLoadingScreen(FString& OutReason) const
{
	if (RaidPhase == EknightRaidPhase::None)
	{
		OutReason = TEXT("Raid is starting");
		return true;
	}
	return false;
}

float AknightRaidGameState::GetElapsedRaidTime() const
{
	if (RaidClockStartTime < 0.0 || !GetWorld())
	{
		return 0.f;
	}
	return static_cast<float>(GetRaidClockEndTime() - RaidClockStartTime);
}

float AknightRaidGameState::GetRecordedRaidTime() const
{
	if (RaidClockStartTime < 0.0 || !GetWorld()) return 0.f;
	const double End = RaidRecordPausedAt >= 0.0 ? RaidRecordPausedAt : GetRaidClockEndTime();
	return static_cast<float>(FMath::Max(0.0, End - RaidClockStartTime - RaidRecordExcludedTime));
}

double AknightRaidGameState::GetRaidClockEndTime() const
{
	return RaidClockStopTime >= 0.0 ? RaidClockStopTime : GetWorld()->GetTimeSeconds();
}

float AknightRaidGameState::GetRemainingRaidTime() const
{
	if (!RaidDefinition || RaidDefinition->TimeLimit <= 0.f)
	{
		return -1.f;
	}
	return FMath::Max(0.f, RaidDefinition->TimeLimit - GetElapsedRaidTime());
}

void AknightRaidGameState::SetRaidPhase(EknightRaidPhase NewPhase)
{
	if (RaidPhase == NewPhase)
	{
		return;
	}
	const EknightRaidPhase OldPhase = RaidPhase;
	RaidPhase = NewPhase;
	UE_LOG(Logknight, Log, TEXT("Raid phase %s -> %s"), *UEnum::GetValueAsString(OldPhase), *UEnum::GetValueAsString(NewPhase));
	OnRaidPhaseChanged.Broadcast(OldPhase, NewPhase);
}

void AknightRaidGameState::AnnounceBossHintOnce(const TSoftObjectPtr<USoundBase>& Voice)
{
	if (Voice.IsNull() || !OnBossHint.IsBound() || (RaidPhase != EknightRaidPhase::Combat && RaidPhase != EknightRaidPhase::Explore))
	{
		return;
	}
	bool bAlreadyAnnounced = false;
	AnnouncedBossHints.Add(Voice.ToSoftObjectPath(), &bAlreadyAnnounced);
	if (!bAlreadyAnnounced)
	{
		OnBossHint.Broadcast(Voice);
	}
}

void AknightRaidGameState::StartRaidClock()
{
	RaidClockStartTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	RaidClockStopTime = -1.0;
	RaidRecordPausedAt = -1.0;
	RaidRecordExcludedTime = 0.0;
}

void AknightRaidGameState::SetRaidRecordPaused(bool bPaused)
{
	if (RaidClockStartTime < 0.0 || RaidClockStopTime >= 0.0 || !GetWorld()) return;
	const double Now = GetWorld()->GetTimeSeconds();
	if (bPaused && RaidRecordPausedAt < 0.0)
	{
		RaidRecordPausedAt = Now;
	}
	else if (!bPaused && RaidRecordPausedAt >= 0.0)
	{
		RaidRecordExcludedTime += Now - RaidRecordPausedAt;
		RaidRecordPausedAt = -1.0;
	}
}

void AknightRaidGameState::StopRaidClock()
{
	if (RaidClockStartTime >= 0.0 && RaidClockStopTime < 0.0 && GetWorld())
	{
		RaidClockStopTime = GetWorld()->GetTimeSeconds();
	}
}
