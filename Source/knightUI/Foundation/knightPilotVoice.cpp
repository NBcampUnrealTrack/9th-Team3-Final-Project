#include "Foundation/knightPilotVoice.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_JanyeolCoreOverload.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/Attributes/knightAttributeSet.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Burn.h"
#include "knightCharacter.h"
#include "System/knightGameplayTags.h"
#include "Engine/AssetManager.h"
#include "Engine/GameInstance.h"
#include "Engine/StreamableManager.h"
#include "Foundation/knightUISettings.h"
#include "knightAudioSubsystem.h"
#include "LoadingScreenManager.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDefinition.h"
#include "Raid/knightRaidDefinition.h"
#include "Tutorial/KnightTutorialGameMode.h"
#include "Raid/knightRaidGameMode.h"
#include "Raid/knightRaidGameState.h"
#include "Sound/SoundBase.h"

void UknightPilotVoice::Preload()
{
	const UknightUISettings* const Settings = GetDefault<UknightUISettings>();
	TArray<FSoftObjectPath> Paths;
	for (const TSoftObjectPtr<USoundBase>* const Voice : { &Settings->SystemActivatedVoice, &Settings->EnemyDetectedVoice,
		&Settings->CombatModeVoice, &Settings->HealthWarningVoice, &Settings->RaidSuccessVoice,
		&Settings->RaidDestroyedVoice, &Settings->RaidTimeUpVoice, &Settings->CoreExposedVoice, &Settings->ExecutionReadyVoice,
		&Settings->RepairKitGainVoice, &Settings->EnergyOverheatVoice, &Settings->BurnWarningVoice,
		&Settings->WeaponSkillReadyVoice, &Settings->UseRepairKitVoice, &Settings->RepairKitEmptyVoice,
		&Settings->PoiseWarningVoice, &Settings->GroggyVoice, &Settings->TutorialWeaponSkillVoice,
		&Settings->TimeWarning5MinVoice, &Settings->TimeWarning1MinVoice })
	{
		if (!Voice->IsNull())
		{
			Paths.AddUnique(UknightAudioSubsystem::GetPlaybackVoice(*Voice).ToSoftObjectPath());
		}
	}
	for (const auto& Entry : Settings->UltimateStartVoices)
	{
		if (!Entry.Value.IsNull())
		{
			Paths.AddUnique(UknightAudioSubsystem::GetPlaybackVoice(Entry.Value).ToSoftObjectPath());
		}
	}
	if (!Paths.IsEmpty())
	{
		PreloadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths);
	}
}

void UknightPilotVoice::BindPawn(UAbilitySystemComponent* InASC)
{
	if (BoundASC.Get() == InASC)
	{
		return;
	}
	UnbindPawn();
	BoundASC = InASC;
	// A new Knight may warn again.
	bHealthWarningPlayed = false;
	bHealthWarningStarted = false;
	bRepairAdvicePending = false;
	bPoiseWarningArmed = true;
	LastDebtTime = LastGroggyTime = LastPoiseTime = LastRepairAdviceTime = -TNumericLimits<double>::Max();
	if (!InASC)
	{
		return;
	}
	if (auto* Knight = Cast<AknightCharacter>(InASC->GetAvatarActor()))
	{
		BoundKnight = Knight;
		Knight->OnRepairKitGained.AddUObject(this, &ThisClass::HandleKitGained);
	}
	if (auto* Audio = UGameInstance::GetSubsystem<UknightAudioSubsystem>(InASC->GetWorld()->GetGameInstance()))
	{
		BoundAudio = Audio;
		Audio->OnVoiceStarted.AddUObject(this, &ThisClass::HandleVoiceStarted);
	}
	InASC->GetGameplayAttributeValueChangeDelegate(UknightAttributeSet::GetRepairKitCountAttribute()).AddUObject(this, &ThisClass::HandleKitCount);
	InASC->GetGameplayAttributeValueChangeDelegate(UknightAttributeSet::GetBoostGaugeAttribute()).AddUObject(this, &ThisClass::HandleBoost);
	InASC->GetGameplayAttributeValueChangeDelegate(UknightCoreAttributeSet::GetPoiseAttribute()).AddUObject(this, &ThisClass::HandlePoise);
	InASC->OnActiveGameplayEffectAddedDelegateToSelf.AddUObject(this, &ThisClass::HandleEffectAdded);
	InASC->RegisterGameplayTagEvent(knightGameplayTags::State_HitReact_Groggy).AddUObject(this, &ThisClass::HandleGroggy);
	BoundCombatTag = GetDefault<UknightUISettings>()->CombatStateTag;
	if (BoundCombatTag.IsValid())
	{
		CombatStateHandle = InASC->RegisterGameplayTagEvent(BoundCombatTag, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &ThisClass::HandleCombatStateChanged);
	}
	HealthHandle = InASC->GetGameplayAttributeValueChangeDelegate(UknightCoreAttributeSet::GetHealthAttribute())
		.AddUObject(this, &ThisClass::HandleHealthChanged);
}

void UknightPilotVoice::BindRaid(AknightRaidGameState* InRaidState)
{
	if (BoundRaidState.Get() == InRaidState)
	{
		return;
	}
	UnbindRaid();
	BoundRaidState = InRaidState;
	// Each raid greets and spots the enemy once.
	bSystemActivatedPlayed = false;
	bEnemyDetectedPlayed = false;
	bBurnAnnounced = false;
	bSkillReadyAnnounced = false;
	if (InRaidState)
	{
		InRaidState->OnRaidPhaseChanged.AddUniqueDynamic(this, &ThisClass::HandleRaidPhaseChanged);
		InRaidState->OnBossHint.AddUObject(this, &ThisClass::HandleBossHint);
		if (auto* Mode = InRaidState->GetWorld()->GetAuthGameMode<AknightRaidGameMode>())
		{
			BoundRaidMode = Mode;
			Mode->OnUltimateRoundChanged.AddUniqueDynamic(this, &ThisClass::HandleUltimateRound);
			Mode->OnUltimateExecutionOffered.AddUObject(this, &ThisClass::HandleExecutionOffered);
			Mode->OnTimeWarning.AddUObject(this, &ThisClass::HandleTimeWarning);
		}
	}
}

void UknightPilotVoice::Unbind()
{
	UnbindPawn();
	UnbindRaid();
}

void UknightPilotVoice::UnbindPawn()
{
	if (auto* Knight = BoundKnight.Get())
	{
		Knight->OnRepairKitGained.RemoveAll(this);
	}
	if (auto* Audio = BoundAudio.Get())
	{
		Audio->OnVoiceStarted.RemoveAll(this);
	}
	BoundKnight.Reset();
	BoundAudio.Reset();
	if (UAbilitySystemComponent* const ASC = BoundASC.Get())
	{
		ASC->RegisterGameplayTagEvent(knightGameplayTags::State_HitReact_Groggy).RemoveAll(this);
		ASC->OnActiveGameplayEffectAddedDelegateToSelf.RemoveAll(this);
		ASC->GetGameplayAttributeValueChangeDelegate(UknightCoreAttributeSet::GetPoiseAttribute()).RemoveAll(this);
		ASC->GetGameplayAttributeValueChangeDelegate(UknightAttributeSet::GetBoostGaugeAttribute()).RemoveAll(this);
		ASC->GetGameplayAttributeValueChangeDelegate(UknightAttributeSet::GetRepairKitCountAttribute()).RemoveAll(this);
		if (BoundCombatTag.IsValid())
		{
			ASC->RegisterGameplayTagEvent(BoundCombatTag, EGameplayTagEventType::NewOrRemoved).Remove(CombatStateHandle);
		}
		ASC->GetGameplayAttributeValueChangeDelegate(UknightCoreAttributeSet::GetHealthAttribute()).Remove(HealthHandle);
	}
	CombatStateHandle.Reset();
	HealthHandle.Reset();
	BoundASC.Reset();
}

void UknightPilotVoice::UnbindRaid()
{
	if (auto* Core = BoundCore.Get())
	{
		Core->OnStageChanged.RemoveDynamic(this, &ThisClass::HandleCoreStage);
	}
	if (auto* Mode = BoundRaidMode.Get())
	{
		Mode->OnUltimateRoundChanged.RemoveDynamic(this, &ThisClass::HandleUltimateRound);
		Mode->OnUltimateExecutionOffered.RemoveAll(this);
		Mode->OnTimeWarning.RemoveAll(this);
	}
	BoundCore.Reset();
	BoundRaidMode.Reset();
	LastCoreExposedRound = INDEX_NONE;
	if (AknightRaidGameState* const RaidState = BoundRaidState.Get())
	{
		RaidState->OnRaidPhaseChanged.RemoveDynamic(this, &ThisClass::HandleRaidPhaseChanged);
		RaidState->OnBossHint.RemoveAll(this);
	}
	BoundRaidState.Reset();
}

void UknightPilotVoice::Refresh()
{
	const AknightRaidGameState* const RaidState = BoundRaidState.Get();
	if (bRepairAdvicePending)
	{
		TryRepairAdvice();
	}
	if (bSystemActivatedPlayed || !RaidState || !BoundASC.IsValid())
	{
		return;
	}
	// The loading screen also blocks input, so once it is gone the Knight is in the player's hands.
	const UGameInstance* const GameInstance = RaidState->GetGameInstance();
	const ULoadingScreenManager* const LoadingScreen = GameInstance ? GameInstance->GetSubsystem<ULoadingScreenManager>() : nullptr;
	if (LoadingScreen && LoadingScreen->GetLoadingScreenDisplayStatus())
	{
		return;
	}
	bSystemActivatedPlayed = true;
	Play(GetDefault<UknightUISettings>()->SystemActivatedVoice);
}

void UknightPilotVoice::HandleUltimateRound(AknightMonsterCharacterBase* Boss, int32 Round)
{
	AknightRaidGameMode* const Mode = BoundRaidMode.Get();
	if (!Mode || !Boss || Round != 1)
	{
		return;
	}
	if (auto* Core = Mode->GetActiveCoreOverload())
	{
		BoundCore = Core;
		Core->OnStageChanged.AddUniqueDynamic(this, &ThisClass::HandleCoreStage);
	}
	if (const auto* Voice = GetDefault<UknightUISettings>()->UltimateStartVoices.Find(Mode->GetUltimateBossId()))
	{
		PlayInWorld(Boss->GetWorld(), *Voice, true, false);
	}
}

void UknightPilotVoice::HandleCoreStage(EknightCoreOverloadStage Stage, int32 Round, int32 Ring)
{
	if (Stage == EknightCoreOverloadStage::CoreExposed && Round != LastCoreExposedRound && BoundRaidMode.IsValid())
	{
		LastCoreExposedRound = Round;
		PlayInWorld(BoundRaidMode->GetWorld(), GetDefault<UknightUISettings>()->CoreExposedVoice, true, false);
	}
}

void UknightPilotVoice::HandleExecutionOffered()
{
	if (AknightRaidGameMode* Mode = BoundRaidMode.Get(); Mode && Mode->IsUltimateExecutionOffered())
	{
		PlayInWorld(Mode->GetWorld(), GetDefault<UknightUISettings>()->ExecutionReadyVoice, true, false);
	}
}

void UknightPilotVoice::HandleCombatStateChanged(const FGameplayTag Tag, int32 NewCount)
{
	const double Now = FPlatformTime::Seconds();
	if (NewCount <= 0 || IsRaidOver() || Now - LastCombatModeTime < GetDefault<UknightUISettings>()->CombatModeVoiceCooldown)
	{
		return;
	}
	LastCombatModeTime = Now;
	Play(GetDefault<UknightUISettings>()->CombatModeVoice);
}

void UknightPilotVoice::HandleHealthChanged(const FOnAttributeChangeData& Data)
{
	const UAbilitySystemComponent* const ASC = BoundASC.Get();
	if (!ASC || IsRaidOver())
	{
		return;
	}
	bool bFound = false;
	const float MaxHealth = ASC->GetGameplayAttributeValue(UknightCoreAttributeSet::GetMaxHealthAttribute(), bFound);
	const float Threshold = MaxHealth * GetDefault<UknightUISettings>()->HealthWarningRatio;
	// Only on the way down through the threshold, never for a Knight that is spawned or healed below it.
	if (CanAnnouncePlayerStatus() && MaxHealth > 0.f && Data.NewValue < Data.OldValue && Data.NewValue <= Threshold && Data.NewValue > 0.f)
	{
		bRepairAdvicePending = true;
	}
	if (!bHealthWarningPlayed && MaxHealth > 0.f && Data.OldValue > Threshold && Data.NewValue <= Threshold && Data.NewValue > 0.f)
	{
		bHealthWarningPlayed = true;
		Play(GetDefault<UknightUISettings>()->HealthWarningVoice, true);
	}
}

bool UknightPilotVoice::CanAnnouncePlayerStatus() const
{
	const auto* State = BoundRaidState.Get();
	return BoundASC.IsValid() && State && State->GetWorld() == BoundASC->GetWorld()
		&& (State->GetRaidPhase() == EknightRaidPhase::Explore || State->GetRaidPhase() == EknightRaidPhase::Combat)
		&& !State->IsFinishPresentationPlaying();
}

void UknightPilotVoice::HandleKitGained()
{
	if (CanAnnouncePlayerStatus())
	{
		PlayInWorld(BoundASC->GetWorld(), GetDefault<UknightUISettings>()->RepairKitGainVoice, false, false);
		bRepairAdvicePending = bHealthWarningPlayed;
	}
}

void UknightPilotVoice::HandleKitCount(const FOnAttributeChangeData& Data)
{
	if (Data.OldValue > 0.f && Data.NewValue <= 0.f && CanAnnouncePlayerStatus())
	{
		bRepairAdvicePending = false;
		PlayInWorld(BoundASC->GetWorld(), GetDefault<UknightUISettings>()->RepairKitEmptyVoice, false, false);
	}
}

void UknightPilotVoice::HandleBoost(const FOnAttributeChangeData& Data)
{
	const double Now = FPlatformTime::Seconds();
	if (Data.OldValue > 0.f && Data.NewValue <= 0.f && Now - LastDebtTime >= 20.0 && CanAnnouncePlayerStatus())
	{
		LastDebtTime = Now;
		Play(GetDefault<UknightUISettings>()->EnergyOverheatVoice);
	}
}

void UknightPilotVoice::HandleEffectAdded(UAbilitySystemComponent* Target, const FGameplayEffectSpec& Spec, FActiveGameplayEffectHandle Handle)
{
	if (!bBurnAnnounced && Spec.Def && Spec.Def->IsA<UknightGameplayEffect_Burn>() && CanAnnouncePlayerStatus())
	{
		bBurnAnnounced = true;
		PlayInWorld(BoundASC->GetWorld(), GetDefault<UknightUISettings>()->BurnWarningVoice, false, false);
	}
}

void UknightPilotVoice::NotifyWeaponSkillReady()
{
	if (!bSkillReadyAnnounced && CanAnnouncePlayerStatus())
	{
		bSkillReadyAnnounced = true;
		PlayInWorld(BoundASC->GetWorld(), GetDefault<UknightUISettings>()->WeaponSkillReadyVoice, false, false);
	}
}

void UknightPilotVoice::HandlePoise(const FOnAttributeChangeData& Data)
{
	if (!CanAnnouncePlayerStatus()) return;
	const float Max = BoundASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxPoiseAttribute());
	if (Max <= 0.f) return;
	if (Data.NewValue > Max * 0.5f)
	{
		bPoiseWarningArmed = true;
	}
	else if (bPoiseWarningArmed && Data.OldValue > Max * 0.2f && Data.NewValue <= Max * 0.2f)
	{
		bPoiseWarningArmed = false;
		const double Now = FPlatformTime::Seconds();
		if (Data.NewValue > 0.f && Now - LastPoiseTime >= 30.0)
		{
			LastPoiseTime = Now;
			Play(GetDefault<UknightUISettings>()->PoiseWarningVoice, true);
		}
	}
}

void UknightPilotVoice::HandleGroggy(const FGameplayTag Tag, int32 Count)
{
	const double Now = FPlatformTime::Seconds();
	if (Count > 0 && Now - LastGroggyTime >= 30.0 && CanAnnouncePlayerStatus())
	{
		LastGroggyTime = Now;
		Play(GetDefault<UknightUISettings>()->GroggyVoice);
	}
}

void UknightPilotVoice::HandleVoiceStarted(USoundBase* Voice)
{
	if (Voice && Voice->GetFName() == GetDefault<UknightUISettings>()->HealthWarningVoice.ToSoftObjectPath().GetAssetFName())
	{
		bHealthWarningStarted = true;
	}
}

void UknightPilotVoice::TryRepairAdvice()
{
	const auto* Settings = GetDefault<UknightUISettings>();
	if (!CanAnnouncePlayerStatus()) return;
	const float HP = BoundASC->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute());
	if (HP <= 0.f || HP > BoundASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute()) * Settings->HealthWarningRatio
		|| BoundASC->GetNumericAttribute(UknightAttributeSet::GetRepairKitCountAttribute()) < 1.f)
	{
		bRepairAdvicePending = false;
		return;
	}
	const auto* Audio = BoundAudio.Get();
	if (bHealthWarningStarted && Audio && !Audio->IsVoicePlaying())
	{
		bRepairAdvicePending = false;
		const double Now = FPlatformTime::Seconds();
		if (Now - LastRepairAdviceTime >= 60.0)
		{
			LastRepairAdviceTime = Now;
			Play(Settings->UseRepairKitVoice);
		}
	}
}

bool UknightPilotVoice::IsRaidOver() const
{
	// 전투가 끝난 뒤(처치 연출, 결과, 귀환)에는 전투 음성을 내지 않는다. 토벌 성공 음성만 남긴다.
	const AknightRaidGameState* const RaidState = BoundRaidState.Get();
	if (!RaidState)
	{
		return false;
	}
	const EknightRaidPhase Phase = RaidState->GetRaidPhase();
	return Phase == EknightRaidPhase::Success || Phase == EknightRaidPhase::Failed || Phase == EknightRaidPhase::Returning
		|| RaidState->IsFinishPresentationPlaying();
}

void UknightPilotVoice::HandleTimeWarning(int32 RemainingMinutes)
{
	if (BoundRaidMode.IsValid() && !IsRaidOver())
	{
		const UknightUISettings* Settings = GetDefault<UknightUISettings>();
		const bool bUrgent = RemainingMinutes == 1;
		PlayInWorld(BoundRaidMode->GetWorld(), bUrgent ? Settings->TimeWarning1MinVoice : Settings->TimeWarning5MinVoice, bUrgent, false);
	}
}

void UknightPilotVoice::HandleBossHint(const TSoftObjectPtr<USoundBase>& Voice)
{
	if (BoundRaidState.IsValid() && !IsRaidOver())
	{
		PlayInWorld(BoundRaidState->GetWorld(), Voice, false, false);
	}
}

void UknightPilotVoice::HandleRaidPhaseChanged(EknightRaidPhase OldPhase, EknightRaidPhase NewPhase)
{
	if (NewPhase == EknightRaidPhase::Combat && !bEnemyDetectedPlayed)
	{
		bEnemyDetectedPlayed = true;
		const UWorld* World = BoundRaidState->GetWorld();
		const auto* Tutorial = World->GetAuthGameMode<AKnightTutorialGameMode>();
		const auto* Raid = BoundRaidState->GetRaidDefinition();
		const UknightMonsterDefinition* Monster = Tutorial ? Tutorial->GetTrainerDefinition() : (Raid ? Raid->TargetMonster.Get() : nullptr);
		if (Monster && !Monster->EncounterVoice.IsNull())
		{
			PlayInWorld(World, Monster->EncounterVoice, false, false);
		}
		else
		{
			Play(GetDefault<UknightUISettings>()->EnemyDetectedVoice);
		}
	}
}

void UknightPilotVoice::Play(const TSoftObjectPtr<USoundBase>& Voice, bool bUrgent) const
{
	const AknightRaidGameState* const RaidState = BoundRaidState.Get();
	const UAbilitySystemComponent* const ASC = BoundASC.Get();
	const UWorld* const World = RaidState ? RaidState->GetWorld() : (ASC ? ASC->GetWorld() : nullptr);
	PlayInWorld(World, Voice, bUrgent);
}

void UknightPilotVoice::PlayInWorld(const UWorld* World, const TSoftObjectPtr<USoundBase>& Voice, bool bUrgent, bool bCanExpire)
{
	UGameInstance* const GameInstance = World ? World->GetGameInstance() : nullptr;
	UknightAudioSubsystem* const Audio = GameInstance ? GameInstance->GetSubsystem<UknightAudioSubsystem>() : nullptr;
	if (Audio && !Voice.IsNull())
	{
		Audio->QueueVoice(UknightAudioSubsystem::GetPlaybackVoice(Voice).LoadSynchronous(), bUrgent, bCanExpire);
	}
}
