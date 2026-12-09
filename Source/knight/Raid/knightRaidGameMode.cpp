#include "Raid/knightRaidGameMode.h"
#include "Raid/knightEndingCredits.h"
#include "Raid/knightRaidIntroDirector.h"
#include "Raid/knightRaidIntroDefinition.h"
#include "Raid/knightRaidIntroTrigger.h"
#include "knightCharacter.h"
#include "AI/knightBossAIController.h"
#include "Components/StateTreeAIComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SkyLightComponent.h"
#include "ContentStreaming.h"
#include "Engine/AssetManager.h"
#include "Engine/SkyLight.h"
#include "Engine/StreamableManager.h"
#include "Kismet/GameplayStatics.h"
#include "PipelineStateCache.h"
#include "ShaderPipelineCache.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif
#include "AbilitySystem/knightGameplayCueManager.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_JanyeolCoreOverload.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_JanhyangResonance.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_HeukgwanCrystalCollapse.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterReaction.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/Attributes/knightAttributeSet.h"
#include "Combat/knightAttackWarningSubsystem.h"
#include "Combat/knightFinalUltimateExecutionComponent.h"
#include "Engine/GameInstance.h"
#include "knightAudioSubsystem.h"
#include "Sound/SoundBase.h"
#include "System/knightGameplayTags.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "GameFlow/KnightStageCatalog.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterPartComponent.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "Raid/knightRaidDefinition.h"
#include "Raid/knightRaidFinishPresentation.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidSubsystem.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "Quest/KnightProgressionIds.h"
#include "Quest/KnightQuestData.h"
#include "System/knightAssetManager.h"
#include "TimerManager.h"
#include "knight.h"

AknightRaidGameMode::AknightRaidGameMode()
{
	GameStateClass = AknightRaidGameState::StaticClass();
}

void AknightRaidGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);
	ResolveRaidDefinition();
}

void AknightRaidGameMode::ResolveRaidDefinition()
{
	RaidDefinition = nullptr;
	const UGameInstance* const GameInstance = GetGameInstance();
	const UKnightGameFlowSubsystem* const Flow = GameInstance ? GameInstance->GetSubsystem<UKnightGameFlowSubsystem>() : nullptr;
	FKnightStageDefinition Stage;
	if (Flow && !Flow->GetActiveStageId().IsNone() && Flow->FindStageDefinition(Flow->GetActiveStageId(), Stage) && !Stage.RaidDefinition.IsNull())
	{
		RaidDefinition = UknightAssetManager::GetAsset(Stage.RaidDefinition);
	}
	if (!RaidDefinition)
	{
		RaidDefinition = DefaultRaidDefinition;
	}
	if (!RaidDefinition)
	{
		UE_LOG(Logknight, Warning, TEXT("%s: no raid definition (stage has none and DefaultRaidDefinition is empty). The raid has no time limit or target."), *GetNameSafe(this));
	}
}

APawn* AknightRaidGameMode::SpawnDefaultPawnAtTransform_Implementation(AController* NewPlayer, const FTransform& SpawnTransform)
{
	const UknightRaidIntroDefinition* Intro = RaidDefinition ? RaidDefinition->Entrance.Get() : nullptr;
	if (!Intro || Intro->bStartOnRaidReady || Intro->ApproachSpawnDistance <= 0.f || !NewPlayer
		|| !NewPlayer->IsPlayerController() || !GetWorld()->IsGameWorld())
	{
		return Super::SpawnDefaultPawnAtTransform_Implementation(NewPlayer, SpawnTransform);
	}
	TActorIterator<AknightRaidIntroTrigger> Trigger(GetWorld());
	const UClass* PawnClass = GetDefaultPawnClassForController(NewPlayer);
	const auto* Character = PawnClass ? Cast<ACharacter>(PawnClass->GetDefaultObject()) : nullptr;
	if (Trigger && Character)
	{
		// Preserve the start's authored forward direction. Both the travel before overlap
		// and the player's later landing viewpoint take place on the same arena floor.
		const UCapsuleComponent& Capsule = *Character->GetCapsuleComponent();
		const FVector Forward = SpawnTransform.GetUnitAxis(EAxis::X).GetSafeNormal2D();
		const float Standoff = Trigger->GetDetectionRadius() + Capsule.GetScaledCapsuleRadius() + Intro->ApproachSpawnDistance;
		const FVector Mark = Trigger->GetActorLocation() - Forward * Standoff;
		const float FloorRange = Trigger->GetDetectionRadius();
		const FCollisionShape Shape = Capsule.GetCollisionShape();
		const FCollisionResponseParams Responses(Capsule.GetCollisionResponseToChannels());
		FCollisionQueryParams Query(SCENE_QUERY_STAT(KnightEntrancePlayerStart), false);
		FHitResult Ground;
		if (GetWorld()->SweepSingleByChannel(Ground, Mark + FVector::UpVector * FloorRange, Mark - FVector::UpVector * FloorRange,
			FQuat::Identity, Capsule.GetCollisionObjectType(), Shape, Query, Responses)
			&& !Ground.bStartPenetrating && Character->GetCharacterMovement()->IsWalkable(Ground))
		{
			const FVector Start = Ground.Location + FVector::UpVector * UCharacterMovementComponent::MAX_FLOOR_DIST;
			if (APawn* Pawn = Super::SpawnDefaultPawnAtTransform_Implementation(NewPlayer, FTransform(Forward.Rotation(), Start, SpawnTransform.GetScale3D())))
			{
				UE_LOG(Logknight, Log, TEXT("Encounter approach spawn: %s, %.0f cm before %s"), *Start.ToCompactString(), Intro->ApproachSpawnDistance, *Trigger->GetName());
				return Pawn;
			}
		}
	}
	UE_LOG(Logknight, Warning, TEXT("Could not place the encounter approach start for %s. Using the map PlayerStart."), *Intro->GetName());
	return Super::SpawnDefaultPawnAtTransform_Implementation(NewPlayer, SpawnTransform);
}

void AknightRaidGameMode::StartPlay()
{
	Super::StartPlay();
	StartAmbience();
	if (IsMapTestMode())
	{
		if (UknightRaidSubsystem* const Session = GetGameInstance()->GetSubsystem<UknightRaidSubsystem>())
		{
			Session->EndRun();
		}
		if (AknightRaidGameState* const RaidState = GetRaidGameState())
		{
			RaidState->SetRaidDefinition(RaidDefinition);
		}
		// Release the raid loading gate without starting an encounter or its clock.
		RecaptureSceneSkyLights();
		GetWorldTimerManager().SetTimer(SkyLightRecaptureTimer, this, &ThisClass::RecaptureSceneSkyLights, 0.8f, false);
		SetPhase(EknightRaidPhase::Explore);
		return;
	}
	if (UknightRaidSubsystem* const Session = GetGameInstance()->GetSubsystem<UknightRaidSubsystem>())
	{
		if (!Session->GetCurrentRunId().IsValid())
		{
			const UKnightGameFlowSubsystem* const Flow = GetGameInstance()->GetSubsystem<UKnightGameFlowSubsystem>();
			Session->BeginRun(Flow ? Flow->GetActiveStageId() : NAME_None);
		}
	}

	if (AknightRaidGameState* const RaidState = GetRaidGameState())
	{
		RaidState->SetRaidDefinition(RaidDefinition);
	}
	BindPlacedTargetMonsters();
	// The first shot is much closer than the player's spawn camera. Request the real boss's
	// close-up resources before the existing loading gate evaluates streaming readiness.
	if (IsBossEncounterPending())
	{
		for (const auto& Target : TargetMonsters)
			if (Target.IsValid() && Target->GetMesh())
			{
				Target->GetMesh()->PrestreamTextures(MaxLoadingHoldTime + 12.f, true);
				Target->GetMesh()->PrestreamMeshLODs(MaxLoadingHoldTime + 12.f);
			}
	}

	if (RaidDefinition)
	{
		if (UknightGameplayCueManager* const CueManager = UknightGameplayCueManager::Get())
		{
			CueManager->PreloadCues(RaidDefinition->PreloadGameplayCues);
		}
		if (UknightAudioSubsystem* const Audio = GetGameInstance()->GetSubsystem<UknightAudioSubsystem>())
		{
			Audio->SetMusicState(RaidDefinition->MusicStates.Explore);
			Audio->PlayMusic(UknightAssetManager::GetAsset(RaidDefinition->Music));
		}
		const UknightAttackWarningConfig* Warning = GetDefault<UknightAttackWarningConfig>();
		TArray<FSoftObjectPath> CombatPaths;
		for (const FSoftObjectPath& Path : { RaidDefinition->CombatMusic.ToSoftObjectPath(),
			RaidDefinition->CombatMusicLowHealth.ToSoftObjectPath(), Warning->GlintEffect.ToSoftObjectPath(),
			Warning->EmberEffect.ToSoftObjectPath() })
		{
			if (!Path.IsNull())
			{
				CombatPaths.AddUnique(Path);
			}
		}
		if (!CombatPaths.IsEmpty())
		{
			CombatPreloadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(CombatPaths);
		}
	}

	// 월드가 안정될 때까지 로딩 화면(단계 None)과 일시정지를 유지한 뒤 출격한다.
	if (bHoldLoadingUntilReady || !IsAutomaticEntranceReady())
	{
		LoadingHoldStartTime = FPlatformTime::Seconds();
		if (AknightRaidGameState* const RaidState = GetRaidGameState())
		{
			RaidState->SetLoadingStatus(NSLOCTEXT("knight", "RaidLoadingPreparing", "레이드 준비 중"));
		}
		bPausedForLoading = !UGameplayStatics::IsGamePaused(this) && UGameplayStatics::SetGamePaused(this, true);
		LoadingHoldTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::TickLoadingHold), 0.1f);
	}
	else
	{
		BeginDeploy();
	}
}

bool AknightRaidGameMode::IsAutomaticEntranceReady() const
{
	if (!IsBossEncounterPending() || !RaidDefinition->Entrance->bStartOnRaidReady) return true;
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const auto* Boss = TargetMonsters.IsEmpty() ? nullptr : TargetMonsters[0].Get();
	return PC && Cast<AknightCharacter>(PC->GetPawn()) && PC->PlayerCameraManager && PC->GetViewTarget()
		&& Boss && Boss->GetMesh() && Boss->GetMesh()->IsRegistered();
}

bool AknightRaidGameMode::TickLoadingHold(float DeltaTime)
{
	const double Elapsed = FPlatformTime::Seconds() - LoadingHoldStartTime;
	const int32 StreamingResources = IStreamingManager::Get().GetNumWantingResources();
	const uint32 BundledPSOs = FShaderPipelineCache::NumPrecompilesRemaining();
	const uint32 PrecacheRequests = PipelineStateCache::NumActivePrecacheRequests();
	const int32 ActivePSOTasks = PipelineStateCache::GetNumActivePipelinePrecompileTasks();
	int32 ShaderJobs = 0;
#if WITH_EDITOR
	ShaderJobs = GShaderCompilingManager ? GShaderCompilingManager->GetNumRemainingJobs() : 0;
#endif
	// Any load still in flight (preloaded cues, camera screen effects, combat music) would be waited for by the first
	// synchronous load after the raid starts, so it stalls a frame the player sees.
	const int32 AsyncPackages = GetNumAsyncPackages();
	const bool bCombatAssetsReady = !CombatPreloadHandle || CombatPreloadHandle->HasLoadCompleted();
	const bool bResourcesReady = bCombatAssetsReady && Elapsed >= MinLoadingHoldTime && StreamingResources <= MaxStreamingResources
		&& ShaderJobs == 0 && BundledPSOs == 0 && PrecacheRequests == 0 && ActivePSOTasks == 0 && AsyncPackages == 0;
	const bool bReady = IsAutomaticEntranceReady() && (!bHoldLoadingUntilReady || bResourcesReady);
	if (!bReady)
	{
		if (AknightRaidGameState* const RaidState = GetRaidGameState())
		{
			// These counters can describe the same compile, so do not add them into a misleading job count.
			const FText PSOStatus = (BundledPSOs > 0 || PrecacheRequests > 0 || ActivePSOTasks > 0)
				? NSLOCTEXT("knight", "RaidLoadingPSOActive", "일반 PSO 준비 중")
				: NSLOCTEXT("knight", "RaidLoadingPSOReady", "일반 PSO 준비 완료");
			RaidState->SetLoadingStatus(FText::Format(NSLOCTEXT("knight", "RaidLoadingProgress", "레이드 준비 중 · 스트리밍 {0} · 셰이더 {1} · {2} · 에셋 {3}"),
				FText::AsNumber(StreamingResources), FText::AsNumber(ShaderJobs), PSOStatus, FText::AsNumber(AsyncPackages)));
		}
		if (Elapsed < FMath::Max<double>(MaxLoadingHoldTime, MinLoadingHoldTime))
		{
			return true;
		}
	}
	if (bReady)
	{
		UE_LOG(Logknight, Log, TEXT("%s: raid loading hold %.2fs (tracked tasks ready, streaming %d, shader jobs %d, bundled PSOs %u, precache requests %u, active PSO tasks %d, async packages %d; RTPSOs untracked)."),
			*GetNameSafe(this), Elapsed, StreamingResources, ShaderJobs, BundledPSOs, PrecacheRequests, ActivePSOTasks, AsyncPackages);
	}
	else
	{
		UE_LOG(Logknight, Error, TEXT("%s: raid loading hold %.2fs (tracked preparation timed out, streaming %d, shader jobs %d, bundled PSOs %u, precache requests %u, active PSO tasks %d, async packages %d; RTPSOs untracked)."),
			*GetNameSafe(this), Elapsed, StreamingResources, ShaderJobs, BundledPSOs, PrecacheRequests, ActivePSOTasks, AsyncPackages);
	}
	LoadingHoldTicker.Reset();
	if (bPausedForLoading)
	{
		bPausedForLoading = false;
		UGameplayStatics::SetGamePaused(this, false);
	}
	if (bReady)
	{
		BeginDeploy();
	}
	else
	{
		// Never begin the raid while tracked preparation is incomplete. Keep phase None visible until travel starts.
		Super::ReturnToMainMenu();
	}
	return false;
}

void AknightRaidGameMode::RecaptureSceneSkyLights()
{
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}

	// 패키지 빌드에서는 첫 프레임 캡처가 PSO 프리캐시·스트리밍 완료 전에 끝나면 재시도하지 않으므로
	// 비실시간 캡처형 스카이라이트를 로딩 준비 완료 후 다시 캡처한다.
	int32 RecapturedCount = 0;
	for (TActorIterator<ASkyLight> It(World); It; ++It)
	{
		USkyLightComponent* const SkyComp = It->GetLightComponent();
		if (SkyComp && SkyComp->bAffectsWorld && SkyComp->IsVisible()
			&& SkyComp->SourceType == SLS_CapturedScene && !SkyComp->IsRealTimeCaptureEnabled())
		{
			SkyComp->RecaptureSky();
			++RecapturedCount;
		}
	}
	if (RecapturedCount > 0)
	{
		USkyLightComponent::UpdateSkyCaptureContents(World);
		UE_LOG(Logknight, Log, TEXT("%s: recaptured %d scene sky light(s) after loading readiness."),
			*GetNameSafe(this), RecapturedCount);
	}
}

void AknightRaidGameMode::BeginDeploy()
{
	RecaptureSceneSkyLights();
	GetWorldTimerManager().SetTimer(SkyLightRecaptureTimer, this, &ThisClass::RecaptureSceneSkyLights, 0.8f, false);
	if (IsBossEncounterPending())
	{
		const auto& Intro = *RaidDefinition->Entrance;
		// The flight profile also uses the volume as its authored landing anchor.
		const bool bNeedsTrigger = !Intro.bStartOnRaidReady || Intro.Flight;
		if (bNeedsTrigger)
		{
			for (TActorIterator<AknightRaidIntroTrigger> It(GetWorld()); It; ++It)
			{
				EntranceTrigger = *It;
				break;
			}
		}
		if ((bNeedsTrigger && !EntranceTrigger) || TargetMonsters.IsEmpty() || !TargetMonsters[0].IsValid())
		{
			UE_LOG(Logknight, Error, TEXT("Missing boss or required entrance anchor for %s; returning to lobby."), *Intro.GetName());
			ReturnToMainMenu();
			return;
		}
		auto& Boss = *TargetMonsters[0].Get();
		EntranceCombatTransform = Boss.GetActorTransform();
		if (Intro.Flight)
		{
			const FVector Landing = EntranceTrigger->GetActorTransform().TransformPosition(EntranceTrigger->FlightLandingPoint);
			const FRotator Facing = (Landing - Boss.GetActorLocation()).GetSafeNormal2D().Rotation();
			EntranceCombatTransform.SetLocation(Landing);
			EntranceCombatTransform.SetRotation(Facing.Quaternion());
			Boss.SetActorRotation(Facing, ETeleportType::TeleportPhysics);
			// Frame the high perch on arrival. The player retains free camera control throughout approach.
			if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0); PC && PC->GetPawn())
			{
				const FVector ViewOrigin = PC->GetPawn()->GetPawnViewLocation();
				const FVector Perch = Boss.GetActorLocation();
				PC->SetControlRotation((Perch - ViewOrigin).Rotation());
			}
		}
		else
		{
			Boss.SetActorLocation(AknightRaidIntroDirector::FindWalkStart(Boss, Intro), false, nullptr, ETeleportType::TeleportPhysics);
		}
		if (Intro.bStartOnRaidReady)
		{
			StartBossEntrance(*GetWorld()->GetFirstPlayerController());
			return;
		}
		if (Intro.bVisibleOnApproach)
		{
			for (auto& Hold : HeldBosses) Hold.ShowWaitingBoss();
		}
		SetPhase(EknightRaidPhase::Approach);
		UE_LOG(Logknight, Log, TEXT("Boss waiting for approach: trigger=%s center=%s radius=%.1f"),
			*EntranceTrigger->GetName(), *EntranceTrigger->GetActorLocation().ToString(), EntranceTrigger->GetDetectionRadius());
		EntranceTrigger->Arm();
		return;
	}
	SetPhase(EknightRaidPhase::Deploy);
	const float DeployDuration = RaidDefinition ? RaidDefinition->DeployDuration : 0.f;
	if (DeployDuration > 0.f)
	{
		GetWorldTimerManager().SetTimer(PhaseTimer, this, &ThisClass::BeginExploration, DeployDuration, false);
	}
	else
	{
		BeginExploration();
	}
}

void AknightRaidGameMode::BindPlacedTargetMonsters()
{
	for (TActorIterator<AknightMonsterCharacterBase> It(GetWorld()); It; ++It)
	{
		if (IsTargetMonster(*It))
		{
			RegisterTargetMonster(*It);
		}
	}
	if (TargetMonsters.IsEmpty())
	{
		UE_LOG(Logknight, Warning, TEXT("%s: no target monster found in the map; the raid cannot be cleared."), *GetNameSafe(this));
	}
}

bool AknightRaidGameMode::IsTargetMonster(const AknightMonsterCharacterBase* Monster) const
{
	if (!Monster || IsMapTestMode())
	{
		return false;
	}
	return !RaidDefinition || !RaidDefinition->TargetMonster || Monster->GetMonsterDefinition() == RaidDefinition->TargetMonster;
}

void AknightRaidGameMode::RegisterTargetMonster(AknightMonsterCharacterBase* Monster)
{
	if (IsMapTestMode() || !Monster || Monster->IsDead() || TargetMonsters.Contains(Monster))
	{
		return;
	}
	TargetMonsters.Add(Monster);
	if (IsBossEncounterPending())
	{
		HeldBosses.AddDefaulted_GetRef().Begin(*Monster, !RaidDefinition->Entrance->bStartOnRaidReady);
	}
	Monster->OnMonsterDefeated.AddUniqueDynamic(this, &ThisClass::HandleMonsterDefeated);
	if (UknightMonsterTargetingComponent* const Targeting = Monster->GetTargetingComponent())
	{
		Targeting->OnTargetChanged.AddUniqueDynamic(this, &ThisClass::HandleMonsterTargetChanged);
	}
	if (UknightMonsterPartComponent* const Parts = Monster->GetPartComponent())
	{
		Parts->OnPartBrokenNative.AddUObject(this, &ThisClass::HandlePartBroken);
	}
	if (UAbilitySystemComponent* const ASC = Monster->GetAbilitySystemComponent())
	{
		ASC->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Enraged, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &ThisClass::HandleMonsterEnragedChanged);
		// 보스 BGM은 2페이즈에 들어가도 Enrage 곡으로 바뀐다(bCombatMusicDynamic).
		ASC->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Phase2, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &ThisClass::HandleMonsterEnragedChanged);
		ASC->GetGameplayAttributeValueChangeDelegate(UknightCoreAttributeSet::GetHealthAttribute())
			.AddUObject(this, &ThisClass::HandleMonsterHealthChanged);
		if (HasAuthority() && IsTargetMonster(Monster))
		{
			const UknightRaidSubsystem* const Raid = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightRaidSubsystem>() : nullptr;
			FKnightQuestRunContext Quest;
			if (Raid && Raid->GetActiveQuestRunContext(Quest) && Quest.Difficulty == EKnightQuestDifficulty::Hard && Quest.BossId == TEXT("Heukgwan"))
			{
				UClass* const Pattern = UknightGameplayAbility_HeukgwanCrystalCollapse::StaticClass();
				if (!ASC->GetActivatableAbilities().ContainsByPredicate([Pattern](const FGameplayAbilitySpec& Spec)
				{
					return Spec.Ability && Spec.Ability->IsA(Pattern);
				}))
				{
					ASC->GiveAbility(FGameplayAbilitySpec(Pattern, 1));
				}
			}
		}
	}
}

bool AknightRaidGameMode::TryHandleBossLethalDamage(AknightMonsterCharacterBase* Boss)
{
	if (!HasAuthority() || !IsValid(Boss) || Boss->GetWorld() != GetWorld() || !TargetMonsters.Contains(Boss))
	{
		return false;
	}
	// Consume an already deferred hit even if the encounter state or run context has since changed.
	if (Boss->IsInFinalUltimate()) return true;

	AknightRaidGameState* const State = GetRaidGameState();
	const EknightRaidPhase Phase = State ? State->GetRaidPhase() : EknightRaidPhase::None;
	const UGameInstance* const GameInstance = GetGameInstance();
	const auto* Raid = GameInstance ? GameInstance->GetSubsystem<UknightRaidSubsystem>() : nullptr;
	const auto* Flow = GameInstance ? GameInstance->GetSubsystem<UKnightGameFlowSubsystem>() : nullptr;
	FKnightQuestRunContext Quest;
	if (bRaidResultCommitted || (Phase != EknightRaidPhase::Explore && Phase != EknightRaidPhase::Combat)
		|| IsBossEncounterPending() || UltimateBoss.IsValid()
		|| !RaidDefinition || !RaidDefinition->TargetMonster || !IsTargetMonster(Boss)
		|| !Raid || !Flow || !Raid->GetActiveQuestRunContext(Quest) || Quest.StageId != Flow->GetActiveStageId()
		|| Quest.Difficulty != EKnightQuestDifficulty::Hard
		|| Boss->GetAbilitySystemComponent()->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute()) > 0.f)
	{
		return false;
	}
	// These native abilities are the registered Hard patterns until the monster ability-set assets provide overrides.
	UClass* Pattern = nullptr;
	if (Quest.BossId == TEXT("Janyeol")) Pattern = UknightGameplayAbility_JanyeolCoreOverload::StaticClass();
	else if (Quest.BossId == TEXT("Janhyang")) Pattern = UknightGameplayAbility_JanhyangResonance::StaticClass();
	else if (Quest.BossId == TEXT("Heukgwan")) Pattern = UknightGameplayAbility_HeukgwanCrystalCollapse::StaticClass();
	if (!Pattern) return false;
	auto* ASC = Boss->GetAbilitySystemComponent();
	if (!ASC->GetActivatableAbilities().ContainsByPredicate([Pattern](const FGameplayAbilitySpec& Spec)
	{
		return Spec.Ability && Spec.Ability->IsA(Pattern);
	}))
	{
		if (!ASC->GiveAbility(FGameplayAbilitySpec(Pattern, 1)).IsValid()) return false;
	}
	UltimateBoss = Boss;
	UltimateRunId = Quest.RunId;
	UltimateBossId = Quest.BossId;
	Boss->OnFinalUltimateChanged.AddUniqueDynamic(this, &ThisClass::HandleUltimatePhaseChanged);
	State->SetRaidRecordPaused(true);
	if (Boss->PrepareFinalUltimate())
	{
		// 어려움 최후 궁극기에 들어갈 때 수리 키트 1개를 준다(최대 개수까지만).
		for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		{
			APawn* const Player = It->IsValid() ? It->Get()->GetPawn() : nullptr;
			UAbilitySystemComponent* const PlayerASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player);
			if (!PlayerASC || !PlayerASC->HasAttributeSetForAttribute(UknightAttributeSet::GetRepairKitCountAttribute())) continue;
			const float Count = PlayerASC->GetNumericAttribute(UknightAttributeSet::GetRepairKitCountAttribute());
			const float Max = PlayerASC->GetNumericAttribute(UknightAttributeSet::GetMaxRepairKitCountAttribute());
			if (Count < Max)
			{
				PlayerASC->SetNumericAttributeBase(UknightAttributeSet::GetRepairKitCountAttribute(), FMath::Min(Count + 1.f, Max));
				UE_LOG(Logknight, Log, TEXT("Raid final ultimate: repair kit %.0f -> %.0f"), Count, FMath::Min(Count + 1.f, Max));
				if (AknightCharacter* const Knight = Cast<AknightCharacter>(Player))
				{
					Knight->PlayRepairKitGainEffect();
				}
			}
		}
		return true;
	}

	State->SetRaidRecordPaused(false);
	ClearUltimateTracking();
	return false;
}

bool AknightRaidGameMode::IsCurrentUltimateBoss(const AknightMonsterCharacterBase* Boss) const
{
	const auto* State = GetRaidGameState();
	const EknightRaidPhase Phase = State ? State->GetRaidPhase() : EknightRaidPhase::None;
	const auto* Raid = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightRaidSubsystem>() : nullptr;
	return HasAuthority() && !bRaidResultCommitted && IsValid(Boss) && UltimateBoss.Get() == Boss && UltimateRunId.IsValid()
		&& Raid && Raid->GetCurrentRunId() == UltimateRunId
		&& (Phase == EknightRaidPhase::Explore || Phase == EknightRaidPhase::Combat);
}

bool AknightRaidGameMode::NotifyUltimateIntroFinished(AknightMonsterCharacterBase* Boss)
{
	if (!IsCurrentUltimateBoss(Boss) || Boss->GetFinalUltimatePhase() != EknightFinalUltimatePhase::Preparing) return false;
	return Boss->StartFinalUltimate();
}

bool AknightRaidGameMode::NotifyUltimateRoundChanged(AknightMonsterCharacterBase* Boss, int32 Round)
{
	if (!IsCurrentUltimateBoss(Boss) || Boss->GetFinalUltimatePhase() != EknightFinalUltimatePhase::Active
		|| Round <= 0 || Round != UltimateRound + 1 || Round != Boss->GetFinalUltimateRound()) return false;
	UltimateRound = Round;
	UE_LOG(Logknight, Log, TEXT("Raid final ultimate round %d boss=%s"), Round, *Boss->GetName());
	OnUltimateRoundChanged.Broadcast(Boss, Round);
	return true;
}

bool AknightRaidGameMode::IsUltimatePlayer(const APawn* Player) const
{
	if (!IsValid(Player) || Player->GetWorld() != GetWorld() || !Player->IsPlayerControlled()) return false;
	const auto* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player);
	return ASC && !ASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead);
}

UknightGameplayAbility_JanyeolCoreOverload* AknightRaidGameMode::GetActiveCoreOverload() const
{
	if (!UltimateBoss.IsValid()) return nullptr;
	const auto* ASC = UltimateBoss->GetAbilitySystemComponent();
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		if (Spec.IsActive())
		{
			if (auto* Core = Cast<UknightGameplayAbility_JanyeolCoreOverload>(Spec.GetPrimaryInstance())) return Core;
		}
	}
	return nullptr;
}

EknightUltimateInteraction AknightRaidGameMode::GetAvailableUltimateInteraction(APawn* Player) const
{
	const auto* Boss = UltimateBoss.Get();
	if (bUltimateInteractionPending || !IsCurrentUltimateBoss(Boss) || !IsUltimatePlayer(Player) || GetWorld()->IsPaused())
		return EknightUltimateInteraction::None;
	const auto* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player);
	if (ASC->HasMatchingGameplayTag(knightGameplayTags::State_InputBlocked) || ASC->HasMatchingGameplayTag(knightGameplayTags::State_HitReact))
		return EknightUltimateInteraction::None;
	// 잔열의 1~3회차(Active)에는 F 상호작용이 없다. 노심을 강하게 친 공격이 TryRequestCoreBreak로 찌르기 컷을 연다.
	if (UltimateBossId == TEXT("Janyeol") && Boss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Active)
	{
		return EknightUltimateInteraction::None;
	}
	if (!IsUltimateExecutionOffered())
		return EknightUltimateInteraction::None;
	// 처형 자리(나이트 처형 프로필의 부위 앞 한 자리)가 있는 보스는 그 원 안에서만 F. 바닥 표시도 같은 자리에 뜬다.
	FVector Spot = FVector::ZeroVector;
	float SpotRadius = 0.f;
	if (const auto* Execution = Player->FindComponentByClass<UknightFinalUltimateExecutionComponent>();
		Execution && Execution->GetExecutionSpot(*Boss, *Player, Spot, SpotRadius))
	{
		const FVector ToSpot = Player->GetActorLocation() - Spot;
		return ToSpot.SizeSquared2D() <= FMath::Square(SpotRadius) && FMath::Abs(ToSpot.Z) <= Player->GetSimpleCollisionHalfHeight() + 120.f
			? EknightUltimateInteraction::Execution : EknightUltimateInteraction::None;
	}
	const double Reach = GetUltimateInteractionRadius(EknightUltimateInteraction::Execution);
	const FVector Delta = Player->GetActorLocation() - Boss->GetActorLocation();
	const double Height = Player->GetSimpleCollisionHalfHeight() + Boss->GetSimpleCollisionHalfHeight() + 120.f;
	return Delta.SizeSquared2D() <= FMath::Square(Reach) && FMath::Abs(Delta.Z) <= Height
		? EknightUltimateInteraction::Execution : EknightUltimateInteraction::None;
}

bool AknightRaidGameMode::IsUltimateExecutionOffered() const
{
	const auto* Boss = UltimateBoss.Get();
	if (bUltimateInteractionPending || !IsCurrentUltimateBoss(Boss) || GetWorld()->IsPaused())
		return false;
	// 마지막 처형은 다른 보스와 같이 F. 잔열은 3회차 뒤 쓰러지지 않고 서서 헐떡이며(IsFinalExecutionStanding) 처형을 기다린다.
	const bool bJanyeol = UltimateBossId == TEXT("Janyeol");
	const bool bExecutionPose = Boss->GetAbilitySystemComponent()->HasMatchingGameplayTag(knightGameplayTags::State_HitReact_Knockdown)
		|| (bJanyeol && Boss->IsFinalExecutionStanding());
	return (UltimateBossId == TEXT("Janhyang") || UltimateBossId == TEXT("Heukgwan") || bJanyeol)
		&& bUltimateDownReady && Boss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::ExecutionReady && bExecutionPose;
}

float AknightRaidGameMode::GetUltimateInteractionRadius(EknightUltimateInteraction Interaction) const
{
	const auto* Boss = UltimateBoss.Get();
	if (!Boss || Interaction == EknightUltimateInteraction::None) return 0.f;
	return Interaction == EknightUltimateInteraction::CoreStab ? UknightGameplayAbility_JanyeolCoreOverload::CoreReach
		: FMath::Max(250.f, Boss->GetTargetRadius()) + UltimateExecutionReachMargin;
}

bool AknightRaidGameMode::TryRequestUltimateInteraction(APawn* Player)
{
	const auto Available = GetAvailableUltimateInteraction(Player);
	if (Available == EknightUltimateInteraction::None) return false;
	return RequestUltimateInteraction(Player, Available);
}

bool AknightRaidGameMode::TryRequestCoreBreak(APawn* Player)
{
	const auto* Boss = UltimateBoss.Get();
	if (bUltimateInteractionPending || !IsCurrentUltimateBoss(Boss) || !IsUltimatePlayer(Player) || GetWorld()->IsPaused()
		|| UltimateBossId != TEXT("Janyeol"))
		return false;
	// 4페이즈(처형 대기)는 노심을 쳐도 넘어가지 않는다. 처형은 다른 보스와 같이 F(TryRequestUltimateInteraction).
	if (Boss->GetFinalUltimatePhase() != EknightFinalUltimatePhase::Active)
		return false;
	const auto* Core = GetActiveCoreOverload();
	if (!Core || UltimateRound <= 0 || UltimateRound > UknightGameplayAbility_JanyeolCoreOverload::RoundCount
		|| !Core->CanStabCore(Player, UltimateRound))
		return false;
	// 3회차도 찌르기 컷을 거친다(컷이 끝나면 잔열이 쓰러진다).
	return RequestUltimateInteraction(Player, EknightUltimateInteraction::CoreStab, true);
}

bool AknightRaidGameMode::RequestUltimateInteraction(APawn* Player, EknightUltimateInteraction Available, bool bCoreStabCutEveryRound)
{
	auto* Boss = UltimateBoss.Get();
	const int32 Round = UltimateRound;
	const FGuid RequestId = FGuid::NewGuid();
	bUltimateInteractionPending = true;
	if (Available == EknightUltimateInteraction::CoreStab && (bCoreStabCutEveryRound || Round < UknightGameplayAbility_JanyeolCoreOverload::RoundCount))
	{
		PendingCoreStabId = RequestId;
		PendingCoreStabPlayer = Player;
		OnUltimateInteractionRequested.Broadcast(Boss, Round, Available, RequestId);
		return true;
	}
	const bool bStarted = Available == EknightUltimateInteraction::CoreStab
		? GetActiveCoreOverload()->ConfirmCoreStab(Player, Round) : Boss->BeginFinalExecution();
	if (!bStarted)
	{
		bUltimateInteractionPending = false;
		return false;
	}
	// Entering Executing broadcasts a phase change. A subscriber may have already ended the raid.
	if (!IsCurrentUltimateBoss(Boss)) return false;
	PendingExecutionId = RequestId;
	PendingExecutionPlayer = Player;
	GetRaidGameState()->FinishCameraSubject = Boss;
	OnUltimateInteractionRequested.Broadcast(Boss, Round, EknightUltimateInteraction::Execution, RequestId);
	return true;
}

bool AknightRaidGameMode::NotifyUltimateCoreStabFinished(AknightMonsterCharacterBase* Boss, int32 Round, FGuid RequestId)
{
	if (!IsCurrentUltimateBoss(Boss) || Round != UltimateRound || !PendingCoreStabId.IsValid() || PendingCoreStabId != RequestId)
		return false;
	APawn* Player = PendingCoreStabPlayer.Get();
	PendingCoreStabPlayer.Reset();
	PendingCoreStabId.Invalidate();
	auto* Core = GetActiveCoreOverload();
	const bool bApplied = Core && IsUltimatePlayer(Player) && Core->ApplyCoreStab(Player, Round);
	// Keep input reserved during the apply callback to reject reentrant presses.
	bUltimateInteractionPending = false;
	return bApplied;
}

bool AknightRaidGameMode::NotifyUltimateExecutionFinished(AknightMonsterCharacterBase* Boss, FGuid RequestId)
{
	APawn* const Player = PendingExecutionPlayer.Get();
	if (!IsCurrentUltimateBoss(Boss) || !PendingExecutionId.IsValid() || PendingExecutionId != RequestId
		|| !Boss->CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Executing) || !IsUltimatePlayer(Player))
	{
		return false;
	}

	PendingExecutionId.Invalidate();
	PendingExecutionPlayer.Reset();
	// Die dispatches events synchronously. A failure raised by those events must not replace the accepted finish.
	const TGuardValue<bool> CompletingDefeat(bCompletingBossDefeat, true);
	return Boss->CompleteFinalExecution(Player);
}

bool AknightRaidGameMode::NotifyUltimateDownReady(AknightMonsterCharacterBase* Boss, int32 Round)
{
	if (!IsCurrentUltimateBoss(Boss) || Round != UltimateRound || bUltimateDownReady
		|| Boss->GetFinalUltimatePhase() != EknightFinalUltimatePhase::ExecutionReady
		|| (!Boss->IsFinalExecutionStanding() && !Boss->GetAbilitySystemComponent()->HasMatchingGameplayTag(knightGameplayTags::State_HitReact_Knockdown)))
		return false;
	bUltimateDownReady = true;
	GetWorldTimerManager().ClearTimer(UltimateDownPoseTimer);
	OnUltimateExecutionOffered.Broadcast();
	return true;
}

void AknightRaidGameMode::CheckUltimateDownPose()
{
	auto* Boss = UltimateBoss.Get();
	if (!IsCurrentUltimateBoss(Boss) || Boss->GetFinalUltimatePhase() != EknightFinalUltimatePhase::ExecutionReady)
	{
		GetWorldTimerManager().ClearTimer(UltimateDownPoseTimer);
		return;
	}
	const auto* ASC = Boss->GetAbilitySystemComponent();
	const auto* Reaction = Cast<UknightGameplayAbility_MonsterReaction>(ASC->GetAnimatingAbility());
	// 서서 처형을 기다리는 보스(잔열 4페이즈 헐떡임)는 다운 자세를 기다리지 않는다.
	if (Boss->IsFinalExecutionStanding() || (Reaction && Reaction->GetKnockdownPoseTimeRemaining(TEXT("Loop")) > 0.f))
		NotifyUltimateDownReady(Boss, UltimateRound);
}

void AknightRaidGameMode::HandleUltimatePhaseChanged(AknightMonsterCharacterBase* Boss, EknightFinalUltimatePhase Phase, int32 Round)
{
	if (!IsCurrentUltimateBoss(Boss)) return;
	if (Phase == EknightFinalUltimatePhase::Preparing && UltimateBossId == TEXT("Heukgwan"))
	{
		// Lethal damage can start the finale before the first aggro or phase-change music event.
		UpdateCombatMusic(EknightRaidPhase::Combat);
	}
	else if (Phase == EknightFinalUltimatePhase::Active)
	{
		UpdateMusic();
	}
	// Resume at execution entry. Change this policy here if execution is later excluded from the record.
	if (Phase == EknightFinalUltimatePhase::ExecutionReady || Phase == EknightFinalUltimatePhase::Executing)
	{
		GetRaidGameState()->SetRaidRecordPaused(false);
		if (Phase == EknightFinalUltimatePhase::ExecutionReady)
		{
			GetWorldTimerManager().SetTimer(UltimateDownPoseTimer, this, &ThisClass::CheckUltimateDownPose, .05f, true);
			CheckUltimateDownPose();
		}
	}
}

void AknightRaidGameMode::ClearUltimateTracking()
{
	if (AknightMonsterCharacterBase* Boss = UltimateBoss.Get())
	{
		Boss->OnFinalUltimateChanged.RemoveDynamic(this, &ThisClass::HandleUltimatePhaseChanged);
	}
	UltimateBoss.Reset();
	UltimateRunId.Invalidate();
	UltimateBossId = NAME_None;
	UltimateRound = 0;
	GetWorldTimerManager().ClearTimer(UltimateDownPoseTimer);
	bUltimateDownReady = false;
	bUltimateInteractionPending = false;
	PendingCoreStabId.Invalidate();
	PendingCoreStabPlayer.Reset();
	PendingExecutionId.Invalidate();
	PendingExecutionPlayer.Reset();
}

void AknightRaidGameMode::HandleMonsterHealthChanged(const FOnAttributeChangeData& Data)
{
	if (bCombatMusicLowHealth || !RaidDefinition)
	{
		return;
	}
	// The change data does not say whose health changed, so check every target monster.
	for (const TWeakObjectPtr<AknightMonsterCharacterBase>& Monster : TargetMonsters)
	{
		const UAbilitySystemComponent* const MonsterASC = Monster.IsValid() ? Monster->GetAbilitySystemComponent() : nullptr;
		if (!MonsterASC)
		{
			continue;
		}
		bool bFound = false;
		const float MaxHealth = MonsterASC->GetGameplayAttributeValue(UknightCoreAttributeSet::GetMaxHealthAttribute(), bFound);
		const float Health = MonsterASC->GetGameplayAttributeValue(UknightCoreAttributeSet::GetHealthAttribute(), bFound);
		if (MaxHealth > 0.f && Health / MaxHealth < RaidDefinition->CombatMusicLowHealthRatio)
		{
			bCombatMusicLowHealth = true;
			UpdateMusic();
			return;
		}
	}
}

void AknightRaidGameMode::HandleMonsterEnragedChanged(const FGameplayTag Tag, int32 NewCount)
{
	UpdateMusic();
}

void AknightRaidGameMode::UpdateMusic()
{
	UknightAudioSubsystem* const Audio = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightAudioSubsystem>() : nullptr;
	const AknightRaidGameState* const RaidState = GetRaidGameState();
	if (!Audio || !RaidDefinition || !RaidState)
	{
		return;
	}
	const EknightRaidPhase Phase = RaidState->GetRaidPhase();
	if (Phase == EknightRaidPhase::Explore || Phase == EknightRaidPhase::Combat)
	{
		// Phase changes, health and aggro can all update music within the same frame.
		if (bCombatMusicSuspendedForUltimate) return;
		if (UltimateBossId != TEXT("Heukgwan") && UltimateBoss.IsValid() &&
			UltimateBoss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Active)
		{
			bCombatMusicSuspendedForUltimate = true;
			// Resonance crossfades into its own track and uses its playback position for parries.
			if (UltimateBossId != TEXT("Janhyang"))
			{
				Audio->StopMusic(RaidDefinition->CombatMusicSwitchFadeTime);
			}
			PlayingCombatTrack = nullptr;
			return;
		}
	}
	UpdateCombatMusic(Phase);
	const FknightRaidMusicStates& States = RaidDefinition->MusicStates;
	switch (RaidState->GetRaidPhase())
	{
	case EknightRaidPhase::Combat:
	{
		bool bEnraged = false;
		for (const TWeakObjectPtr<AActor>& Fighting : MonstersFightingPlayer)
		{
			const UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Fighting.Get());
			bEnraged |= ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged);
		}
		Audio->SetMusicState(bEnraged ? States.Enraged : States.Combat);
		break;
	}
	case EknightRaidPhase::Success:
		Audio->SetMusicState(States.Success);
		break;
	case EknightRaidPhase::Returning:
		// Keep the result music playing until the map changes.
		break;
	case EknightRaidPhase::Failed:
		Audio->SetMusicState(States.Failed);
		break;
	default:
		Audio->SetMusicState(States.Explore);
		break;
	}
}

void AknightRaidGameMode::UpdateCombatMusic(EknightRaidPhase Phase)
{
	UknightAudioSubsystem* const Audio = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightAudioSubsystem>() : nullptr;
	if (!Audio || !RaidDefinition || RaidDefinition->CombatMusic.IsNull() || bCombatMusicEnded)
	{
		return;
	}
	if (Phase == EknightRaidPhase::Success || Phase == EknightRaidPhase::Failed || Phase == EknightRaidPhase::Returning)
	{
		if ((PlayingCombatTrack || bCombatMusicSuspendedForUltimate) && Phase == EknightRaidPhase::Success && RaidDefinition->bCombatMusicDynamic)
		{
			// 처치 연출 중에는 몸이 땅에 닿을 때(HandleFinishImpact)까지 지금 곡을 이어 간다.
			const AknightRaidGameState* const RaidState = GetRaidGameState();
			if (RaidState && RaidState->IsFinishPresentationPlaying() && RaidState->GetFinishStage() < EknightRaidFinishStage::Impact)
			{
				return;
			}
			if (bCombatMusicSuspendedForUltimate)
			{
				// PlayEnding belongs to the boss MetaSound. The ultimate may have stopped or replaced it.
				Audio->PlayMusic(UknightAssetManager::GetAsset(RaidDefinition->CombatMusic), 0.f);
				Audio->SetMusicFloatParameter(TEXT("IntensityFadeTime"), 0.f);
				Audio->SetMusicFloatParameter(TEXT("Intensity"), FMath::Max(0.f, CombatMusicIntensity));
			}
			// 끄지 않고 지금 상태(Normal/Enrage)의 엔딩으로 넘어간다. 엔딩이 끝나면 MetaSound가 스스로 끝난다.
			Audio->SetMusicFloatParameter(TEXT("Ending"), 1.f);
			Audio->TriggerMusicParameter(TEXT("PlayEnding"));
		}
		else if (PlayingCombatTrack || bCombatMusicSuspendedForUltimate)
		{
			Audio->StopMusic(RaidDefinition->CombatMusicSwitchFadeTime);
		}
		PlayingCombatTrack = nullptr;
		bCombatMusicEnded = true;
		return;
	}
	// The first fight starts the music; after that it carries on through exploring.
	if (Phase != EknightRaidPhase::Combat && !PlayingCombatTrack)
	{
		return;
	}
	const TSoftObjectPtr<USoundBase>& Wanted = bCombatMusicLowHealth && !RaidDefinition->CombatMusicLowHealth.IsNull()
		? RaidDefinition->CombatMusicLowHealth : RaidDefinition->CombatMusic;
	USoundBase* const Track = UknightAssetManager::GetAsset(Wanted);
	if (Track && Track != PlayingCombatTrack)
	{
		// Starts with the default fade, switches tracks with the longer crossfade.
		Audio->PlayMusic(Track, PlayingCombatTrack ? RaidDefinition->CombatMusicSwitchFadeTime : -1.f, RaidDefinition->CombatMusicLoopGap);
		PlayingCombatTrack = Track;
		CombatMusicIntensity = 0.f;  // 새 MetaSound는 Normal에서 시작한다.
	}
	if (PlayingCombatTrack && RaidDefinition->bCombatMusicDynamic)
	{
		UpdateCombatMusicIntensity(*Audio);
	}
}

void AknightRaidGameMode::UpdateCombatMusicIntensity(UknightAudioSubsystem& Audio)
{
	// 싸우는 중인지가 아니라 살아 있는 대상 몬스터를 본다. 잠깐 어그로가 풀려도 2페이즈 곡은 그대로 간다.
	bool bIntense = UltimateBossId == TEXT("Heukgwan") && UltimateBoss.IsValid() && UltimateBoss->IsInFinalUltimate();
	bool bAnyAlive = false;
	for (const TWeakObjectPtr<AknightMonsterCharacterBase>& Monster : TargetMonsters)
	{
		const UAbilitySystemComponent* const ASC = Monster.IsValid() && !Monster->IsDead() ? Monster->GetAbilitySystemComponent() : nullptr;
		bAnyAlive |= ASC != nullptr;
		bIntense |= ASC && (ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Phase2)
			|| ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged));
	}
	// 마지막 대상이 죽으면 그때 곡을 유지한다. 사망으로 분노가 풀려 Normal로 돌아가면 엔딩도 Normal 쪽이 골라진다.
	if (!bAnyAlive && !bIntense)
	{
		return;
	}
	const float Wanted = bIntense ? 1.f : 0.f;
	if (Wanted == CombatMusicIntensity)
	{
		return;
	}
	// 페이드 시간을 먼저 바꿔야 이번 전환에 쓰인다.
	Audio.SetMusicFloatParameter(TEXT("IntensityFadeTime"), bIntense ? RaidDefinition->CombatMusicEnrageFadeTime : RaidDefinition->CombatMusicCalmFadeTime);
	Audio.SetMusicFloatParameter(TEXT("Intensity"), Wanted);
	CombatMusicIntensity = Wanted;
	UE_LOG(Logknight, Log, TEXT("Combat music intensity -> %.0f"), Wanted);
}

void AknightRaidGameMode::StartAmbience()
{
	if (!RaidDefinition || RaidDefinition->Ambience.IsNull() || AmbienceAudio)
	{
		return;
	}
	USoundBase* const Sound = UknightAssetManager::GetAsset(RaidDefinition->Ambience);
	if (!Sound)
	{
		return;
	}
	// 2D 루프. 로딩 중 일시정지에는 같이 멈췄다가 출격하면 이어진다.
	AmbienceAudio = UGameplayStatics::CreateSound2D(this, Sound, 1.f, 1.f, 0.f, nullptr, false, false);
	if (AmbienceAudio)
	{
		AmbienceAudio->FadeIn(RaidDefinition->AmbienceFadeIn, RaidDefinition->AmbienceVolume);
	}
}

void AknightRaidGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(FiveMinuteWarningTimer);
	GetWorldTimerManager().ClearTimer(OneMinuteWarningTimer);
	ClearUltimateTracking();
	StopEntrance();
	if (AmbienceAudio)
	{
		AmbienceAudio->Stop();
		AmbienceAudio = nullptr;
	}
	if (FinishPresentation)
	{
		FinishPresentation->Stop();
		FinishPresentation = nullptr;
	}
	if (LoadingHoldTicker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(LoadingHoldTicker);
		LoadingHoldTicker.Reset();
	}
	GetWorldTimerManager().ClearTimer(SkyLightRecaptureTimer);
	if (bPausedForLoading)
	{
		bPausedForLoading = false;
		UGameplayStatics::SetGamePaused(this, false);
	}
	if (UknightGameplayCueManager* const CueManager = UknightGameplayCueManager::Get())
	{
		CueManager->ReleasePreloadedCues();
	}
	if (UknightAudioSubsystem* const Audio = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightAudioSubsystem>() : nullptr)
	{
		Audio->StopMusic(0.5f);
	}
	Super::EndPlay(EndPlayReason);
}

void AknightRaidGameMode::BeginExploration()
{
	if (AknightRaidGameState* const RaidState = GetRaidGameState())
	{
		RaidState->StartRaidClock();
	}
	SetPhase(MonstersFightingPlayer.IsEmpty() ? EknightRaidPhase::Explore : EknightRaidPhase::Combat);

	const float TimeLimit = RaidDefinition ? RaidDefinition->TimeLimit : 0.f;
	if (TimeLimit > 0.f)
	{
		GetWorldTimerManager().SetTimer(TimeLimitTimer, this, &ThisClass::HandleTimeUp, TimeLimit, false);
		ScheduleTimeWarning(FiveMinuteWarningTimer, TimeLimit, 5);
		ScheduleTimeWarning(OneMinuteWarningTimer, TimeLimit, 1);
	}
}

void AknightRaidGameMode::ScheduleTimeWarning(FTimerHandle& Handle, float TimeLimit, int32 RemainingMinutes)
{
	const float Delay = TimeLimit - RemainingMinutes * 60.f;
	if (Delay > 0.f)
	{
		GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, RemainingMinutes]()
		{
			OnTimeWarning.Broadcast(RemainingMinutes);
		}), Delay, false);
	}
}

bool AknightRaidGameMode::RequestStartRaid()
{
	if (IsBossEncounterPending()) return false;
	if (IsMapTestMode()) return false;
	const AknightRaidGameState* const State = GetRaidGameState();
	if (!State || State->GetRaidPhase() != EknightRaidPhase::Deploy) return false;
	GetWorldTimerManager().ClearTimer(PhaseTimer);
	BeginExploration();
	return true;
}

void AknightRaidGameMode::NotifyObjectiveCompleted()
{
	if (IsBossEncounterPending()) return;
	FinishRaid(true, EknightRaidFailReason::None);
}

void AknightRaidGameMode::NotifyPlayerDefeated()
{
	if (IsBossEntranceBlocking()) return;
	FinishRaid(false, EknightRaidFailReason::KnightDestroyed);
}

bool AknightRaidGameMode::ShouldShowEndingCredits() const
{
	const auto* Instance = GetGameInstance();
	const auto* Raid = Instance ? Instance->GetSubsystem<UknightRaidSubsystem>() : nullptr;
	FknightRaidResult Result;
	return Raid && Raid->GetLastResult(Result) && Result.bSuccess && Result.RunId == Raid->GetCurrentRunId()
		&& Result.QuestContext.IsValid() && Result.QuestContext.BossId == TEXT("Heukgwan");
}

void AknightRaidGameMode::RequestReturnToLobby()
{
	const auto* State = GetRaidGameState();
	const auto Phase = State ? State->GetRaidPhase() : EknightRaidPhase::None;
	if (Phase == EknightRaidPhase::Returning || bEndingCreditsStarted) return;
	if (Phase != EknightRaidPhase::Success && Phase != EknightRaidPhase::Failed)
	{
		AbandonRaid();
		return;
	}
	if (Phase == EknightRaidPhase::Success && ShouldShowEndingCredits())
	{
		if (IsFinishPresentationPlaying()) return;
		const TWeakObjectPtr<AknightRaidGameMode> Raid(this);
		bEndingCreditsStarted = KnightEndingCredits::Play(*GetGameInstance(), [Raid]()
		{
			if (AknightRaidGameMode* Mode = Raid.Get()) Mode->ReturnToMainMenu();
		});
		if (bEndingCreditsStarted) return;
	}
	ReturnToMainMenu();
}

void AknightRaidGameMode::DebugFinishRaid(bool bSuccess)
{
	if (bSuccess) NotifyObjectiveCompleted();
	else NotifyPlayerDefeated();
}

#if !UE_BUILD_SHIPPING
bool AknightRaidGameMode::CheatKillCurrentBoss()
{
	const auto* State = GetRaidGameState();
	const auto Phase = State ? State->GetRaidPhase() : EknightRaidPhase::None;
	if (!HasAuthority() || bRaidResultCommitted || bCompletingBossDefeat || !RaidDefinition || !RaidDefinition->TargetMonster
		|| (Phase != EknightRaidPhase::Approach && Phase != EknightRaidPhase::Deploy
			&& Phase != EknightRaidPhase::Explore && Phase != EknightRaidPhase::Combat))
	{
		return false;
	}

	for (const auto& Target : TargetMonsters)
	{
		auto* Boss = Target.Get();
		if (!Boss || Boss->IsDead() || !IsTargetMonster(Boss)) continue;

		const TGuardValue<bool> CompletingDefeat(bCompletingBossDefeat, true);
		if (auto* Saves = GetGameInstance()->GetSubsystem<UknightSaveSubsystem>(); Saves && Saves->HasSelectedSlot())
		{
			// The regular settlement saves this flag together with the rewards.
			Saves->GetSaveGame()->bCheatsUsed = true;
		}
		if (IsBossEncounterPending())
		{
			StopEntrance();
			bEntranceConsumed = true;
		}
		if (UltimateBoss.Get() == Boss) ClearUltimateTracking();
		const auto* PC = GetWorld()->GetFirstPlayerController();
		Boss->CheatDefeat(PC ? PC->GetPawn() : nullptr);
		return true;
	}
	return false;
}

bool AknightRaidGameMode::CheatStartHardUltimate(FName QuestId, FText& OutReason)
{
	UGameInstance* const GameInstance = GetGameInstance();
	auto* Flow = GameInstance ? GameInstance->GetSubsystem<UKnightGameFlowSubsystem>() : nullptr;
	auto* Session = GameInstance ? GameInstance->GetSubsystem<UknightRaidSubsystem>() : nullptr;
	auto* Saves = GameInstance ? GameInstance->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	const UKnightQuestCatalog* const Catalog = UKnightQuestSettings::LoadCatalog();
	const UKnightQuestDefinition* const Quest = Catalog ? Catalog->FindQuest(QuestId) : nullptr;
	if (!Quest || Quest->Difficulty != EKnightQuestDifficulty::Hard || !Flow || !Session || !Saves)
	{
		OutReason = NSLOCTEXT("KnightCheat", "UltimateNoQuest", "어려움 퀘스트 정보를 찾을 수 없습니다.");
		return false;
	}
	const FName StageId = KnightProgressionIds::Stage(Quest->StageId);
	if (Flow->GetActiveStageId() != StageId)
	{
		OutReason = NSLOCTEXT("KnightCheat", "UltimateWrongRaid", "이 번호의 보스 레이드가 아닙니다.");
		return false;
	}
	const auto* State = GetRaidGameState();
	const auto Phase = State ? State->GetRaidPhase() : EknightRaidPhase::None;
	// 다가가야 등장하는 보스(흑관 등)는 등장 연출 위치·착지가 정해진 뒤에 시작해야 자리가 맞는다.
	if (Phase == EknightRaidPhase::Approach || Phase == EknightRaidPhase::Deploy || EntranceDirector)
	{
		OutReason = NSLOCTEXT("KnightCheat", "UltimateApproach", "보스에게 다가가 등장 연출이 끝난 뒤 써 주세요.");
		return false;
	}
	if (!HasAuthority() || bRaidResultCommitted || bCompletingBossDefeat || UltimateBoss.IsValid()
		|| (Phase != EknightRaidPhase::Explore && Phase != EknightRaidPhase::Combat))
	{
		OutReason = NSLOCTEXT("KnightCheat", "UltimateBusy", "레이드가 시작된 뒤, 궁극기·정산 중이 아닐 때 쓸 수 있습니다.");
		return false;
	}
	AknightMonsterCharacterBase* Boss = nullptr;
	for (const auto& Target : TargetMonsters)
	{
		if (Target.IsValid() && !Target->IsDead() && IsTargetMonster(Target.Get()))
		{
			Boss = Target.Get();
			break;
		}
	}
	if (!Boss)
	{
		OutReason = NSLOCTEXT("KnightCheat", "UltimateNoBoss", "현재 레이드 보스가 없습니다.");
		return false;
	}

	// 프로필 없이 레이드를 바로 켰으면 1번 프로필을 고른다. 진행 중인 판이 있으면 프로필을 바꿀 수 없어 먼저 닫는다.
	if (!Saves->HasSelectedSlot())
	{
		Session->EndRun();
		if (!Saves->SelectFixedSlot(1))
		{
			Session->BeginRun(StageId);
			OutReason = NSLOCTEXT("KnightCheat", "UltimateNoProfile", "1번 프로필을 고를 수 없습니다.");
			return false;
		}
	}
	// 보상과 함께 저장되는 치트 사용 표시(monsterkill과 같음).
	Saves->GetSaveGame()->bCheatsUsed = true;
	if (IsBossEncounterPending())
	{
		StopEntrance();
		bEntranceConsumed = true;
	}
	// 지금 판을 어려움 퀘스트 출격 판으로 바꾼다(로비에서 출격할 때와 같은 내용).
	Session->BeginRun(StageId, Quest->QuestId, Quest->BossId, EKnightQuestDifficulty::Hard, Saves->GetActiveSlotId());

	// 체력 0에서 게임 모드가 원래 하는 처리로 최후 궁극기를 시작한다.
	UAbilitySystemComponent* const ASC = Boss->GetAbilitySystemComponent();
	const FGameplayAttribute Health = UknightCoreAttributeSet::GetHealthAttribute();
	const float PreviousHealth = ASC->GetNumericAttributeBase(Health);
	ASC->SetNumericAttributeBase(Health, 0.f);
	if (!TryHandleBossLethalDamage(Boss))
	{
		ASC->SetNumericAttributeBase(Health, PreviousHealth);
		OutReason = NSLOCTEXT("KnightCheat", "UltimateRejected", "최후 궁극기를 시작하지 못했습니다.");
		return false;
	}
	return true;
}
#endif

void AknightRaidGameMode::HandleMonsterTargetChanged(AActor* OldTarget, AActor* NewTarget)
{
	// The targeting component does not say which monster changed, so re-check every target monster.
	MonstersFightingPlayer.Reset();
	for (const TWeakObjectPtr<AknightMonsterCharacterBase>& Monster : TargetMonsters)
	{
		const UknightMonsterTargetingComponent* const Targeting = Monster.IsValid() ? Monster->GetTargetingComponent() : nullptr;
		const APawn* const Target = Targeting ? Cast<APawn>(Targeting->GetCurrentTarget()) : nullptr;
		if (Target && Target->IsPlayerControlled() && !Monster->IsDead())
		{
			MonstersFightingPlayer.Add(Monster.Get());
		}
	}

	const AknightRaidGameState* const RaidState = GetRaidGameState();
	const EknightRaidPhase Phase = RaidState ? RaidState->GetRaidPhase() : EknightRaidPhase::None;
	if (Phase == EknightRaidPhase::Explore || Phase == EknightRaidPhase::Combat)
	{
		SetPhase(MonstersFightingPlayer.IsEmpty() ? EknightRaidPhase::Explore : EknightRaidPhase::Combat);
	}
}

bool AknightRaidGameMode::RecordBrokenPart(FGuid RunId, FName BossId,
	AknightMonsterCharacterBase* Monster, FGameplayTag PartTag)
{
	const UGameInstance* const GameInstance = GetGameInstance();
	const UknightRaidSubsystem* const Raid = GameInstance ? GameInstance->GetSubsystem<UknightRaidSubsystem>() : nullptr;
	const AknightRaidGameState* const State = GetRaidGameState();
	const EknightRaidPhase Phase = State ? State->GetRaidPhase() : EknightRaidPhase::None;
	if (!Raid || !RunId.IsValid() || Raid->GetCurrentRunId() != RunId || !Monster
		|| !TargetMonsters.Contains(Monster) || !IsTargetMonster(Monster)
		|| (Phase != EknightRaidPhase::Explore && Phase != EknightRaidPhase::Combat)
		|| !PartTag.IsValid() || !PartTag.MatchesTag(knightGameplayTags::Monster_Part)
		|| BrokenParts.HasTagExact(PartTag))
	{
		return false;
	}
	FKnightQuestRunContext Context;
	const bool bQuestRun = Raid->GetActiveQuestRunContext(Context);
	if ((bQuestRun && BossId != Context.BossId) || (!bQuestRun && !BossId.IsNone())) return false;
	const UknightMonsterPartComponent* const Parts = Monster->GetPartComponent();
	if (!Parts || !Parts->IsPartBroken(PartTag)) return false;
	BrokenParts.AddTag(PartTag);
	return true;
}

void AknightRaidGameMode::HandlePartBroken(FGameplayTag PartTag, AActor* BreakInstigator, AActor* BrokenMonster)
{
	const UGameInstance* const GameInstance = GetGameInstance();
	const UknightRaidSubsystem* const Raid = GameInstance ? GameInstance->GetSubsystem<UknightRaidSubsystem>() : nullptr;
	if (!Raid) return;
	FKnightQuestRunContext Context;
	const FName BossId = Raid->GetActiveQuestRunContext(Context) ? Context.BossId : NAME_None;
	RecordBrokenPart(Raid->GetCurrentRunId(), BossId, Cast<AknightMonsterCharacterBase>(BrokenMonster), PartTag);
}

void AknightRaidGameMode::HandleMonsterDefeated(AknightMonsterCharacterBase* Monster, AActor* Killer)
{
	MonstersFightingPlayer.Remove(Monster);
	for (const TWeakObjectPtr<AknightMonsterCharacterBase>& Target : TargetMonsters)
	{
		if (Target.IsValid() && !Target->IsDead())
		{
			return;
		}
	}
	FinishRaid(true, EknightRaidFailReason::None, Monster);
}

void AknightRaidGameMode::StartFinishPresentation(AknightMonsterCharacterBase& Monster)
{
	AknightRaidGameState* const RaidState = GetRaidGameState();
	APlayerController* const PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	const EknightRaidPhase Phase = RaidState ? RaidState->GetRaidPhase() : EknightRaidPhase::None;
	if (!RaidDefinition || !RaidState || !PC || IsMapTestMode() || FinishPresentation
		|| Phase == EknightRaidPhase::Success || Phase == EknightRaidPhase::Failed || Phase == EknightRaidPhase::Returning)
	{
		return;
	}
	UknightRaidFinishPresentation* const Presentation = NewObject<UknightRaidFinishPresentation>(this);
	Presentation->OnImpact = [this]() { HandleFinishImpact(); };
	Presentation->OnDone = [this]() { HandleFinishDone(); };
	if (Presentation->Start(Monster, *PC, *RaidState, RaidDefinition->FinishPresentation))
	{
		RaidState->FinishCameraSubject = &Monster;
		FinishPresentation = Presentation;
	}
}

bool AknightRaidGameMode::IsFinishPresentationPlaying() const
{
	const AknightRaidGameState* const RaidState = GetRaidGameState();
	return RaidState && RaidState->IsFinishPresentationPlaying();
}

void AknightRaidGameMode::HandleFinishImpact()
{
	// 쓰러져 땅에 닿는 순간 보스 BGM 엔딩으로 넘어간다.
	UpdateCombatMusic(EknightRaidPhase::Success);
}

void AknightRaidGameMode::HandleFinishDone()
{
	if (ShouldShowEndingCredits()) return;
	if (PendingReturnDelay > 0.f)
	{
		GetWorldTimerManager().SetTimer(PhaseTimer, this, &ThisClass::ReturnToMainMenu, PendingReturnDelay, false);
	}
	else
	{
		ReturnToMainMenu();
	}
}

void AknightRaidGameMode::HandlePlayerDeath(AController* PlayerController)
{
	// Replaces the base behaviour: the raid result decides the return delay.
	NotifyPlayerDefeated();
}

void AknightRaidGameMode::HandleTimeUp()
{
	FinishRaid(false, EknightRaidFailReason::TimeUp);
}

void AknightRaidGameMode::AbandonRaid()
{
	if (IsMapTestMode())
	{
		ReturnToMainMenu();
		return;
	}
	FinishRaid(false, EknightRaidFailReason::Abandoned);
}

bool AknightRaidGameMode::IsMapTestMode() const
{
	return RaidDefinition && RaidDefinition->IsWaitingForTargetMonster();
}

void AknightRaidGameMode::FinishRaid(bool bSuccess, EknightRaidFailReason FailReason, AknightMonsterCharacterBase* FinishedMonster)
{
	if (bRaidResultCommitted || (!bSuccess && bCompletingBossDefeat)) return;
	if (IsBossEncounterPending() && bSuccess) return;
	if (bSuccess && TargetMonsters.ContainsByPredicate([](const auto& Target)
	{
		return Target.IsValid() && Target->IsInFinalUltimate();
	})) return;
	if (IsBossEntranceBlocking() && FailReason != EknightRaidFailReason::Abandoned) return;
	if (IsMapTestMode()) return;
	AknightRaidGameState* const RaidState = GetRaidGameState();
	const EknightRaidPhase Phase = RaidState ? RaidState->GetRaidPhase() : EknightRaidPhase::None;
	if (Phase == EknightRaidPhase::Success || Phase == EknightRaidPhase::Failed || Phase == EknightRaidPhase::Returning)
	{
		return;
	}

	bRaidResultCommitted = true;
	GetWorldTimerManager().ClearTimer(PhaseTimer);
	GetWorldTimerManager().ClearTimer(TimeLimitTimer);
	GetWorldTimerManager().ClearTimer(FiveMinuteWarningTimer);
	GetWorldTimerManager().ClearTimer(OneMinuteWarningTimer);
	if (RaidState)
	{
		RaidState->StopRaidClock();
	}
	ClearUltimateTracking();

	FknightRaidResult Result;
	const UGameInstance* const GameInstance = GetGameInstance();
	if (const UknightRaidSubsystem* const Session = GameInstance ? GameInstance->GetSubsystem<UknightRaidSubsystem>() : nullptr)
	{
		Result.RunId = Session->GetCurrentRunId();
	}
	if (const UKnightGameFlowSubsystem* const Flow = GameInstance ? GameInstance->GetSubsystem<UKnightGameFlowSubsystem>() : nullptr)
	{
		Result.StageId = Flow->GetActiveStageId();
	}
	Result.bSuccess = bSuccess;
	Result.FailReason = FailReason;
	Result.ElapsedTime = RaidState ? RaidState->GetRecordedRaidTime() : 0.f;
	// Limit the recorded value if the deadline is delivered on the frame after expiry.
	if (FailReason == EknightRaidFailReason::TimeUp && RaidDefinition && RaidDefinition->TimeLimit > 0.f)
	{
		Result.ElapsedTime = FMath::Min(Result.ElapsedTime, RaidDefinition->TimeLimit);
	}
	if (FailReason != EknightRaidFailReason::Abandoned)
	{
		// 정산 직전 파괴된 부위도 알림 순서에 관계없이 보상에 반영한다.
		for (const TWeakObjectPtr<AknightMonsterCharacterBase>& Target : TargetMonsters)
		{
			const UknightMonsterPartComponent* const Parts = Target.IsValid() ? Target->GetPartComponent() : nullptr;
			if (!Parts)
			{
				continue;
			}
			for (const FknightMonsterPartState& State : Parts->GetPartStates())
			{
				if (State.bBroken && !BrokenParts.HasTagExact(State.PartTag))
				{
					HandlePartBroken(State.PartTag, nullptr, Target.Get());
				}
			}
		}
	}
	Result.BrokenParts = BrokenParts;
	if (!bSuccess)
	{
		// 실패 결과 화면의 "이번 시도 요약": 보스를 얼마나 몰아붙였는지.
		for (const TWeakObjectPtr<AknightMonsterCharacterBase>& Target : TargetMonsters)
		{
			const UAbilitySystemComponent* const ASC = Target.IsValid() ? Target->GetAbilitySystemComponent() : nullptr;
			const float MaxHealth = ASC ? ASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute()) : 0.f;
			if (MaxHealth <= 0.f) continue;
			const float Ratio = FMath::Clamp(ASC->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute()) / MaxHealth, 0.f, 1.f);
			Result.TargetHealthRatio = Result.TargetHealthRatio < 0.f ? Ratio : FMath::Min(Result.TargetHealthRatio, Ratio);
		}
	}
	FKnightQuestRunContext QuestContext;
	const UknightRaidSubsystem* const ActiveRun = GameInstance ? GameInstance->GetSubsystem<UknightRaidSubsystem>() : nullptr;
	const bool bQuestRun = ActiveRun && ActiveRun->GetActiveQuestRunContext(QuestContext)
		&& QuestContext.RunId == Result.RunId && QuestContext.StageId == Result.StageId;
	if (bSuccess && RaidDefinition && !bQuestRun)
	{
		RaidDefinition->RollRewards(BrokenParts, Result.Rewards);
	}
	if (UknightRaidSubsystem* const RaidSubsystem = GameInstance ? GameInstance->GetSubsystem<UknightRaidSubsystem>() : nullptr)
	{
		RaidSubsystem->RecordResult(Result);
	}

	// 전투 중에 요청돼 줄 서 있던 음성(경직·기믹 안내 등)은 종료 장면에 나오지 않게 지운다. 토벌 성공 음성은 이후에 요청된다.
	if (UknightAudioSubsystem* const Audio = GameInstance ? GameInstance->GetSubsystem<UknightAudioSubsystem>() : nullptr)
	{
		Audio->StopVoices();
	}
	if (bSuccess && FinishedMonster && FinishedMonster->GetFinalUltimatePhase() != EknightFinalUltimatePhase::Finished)
	{
		StartFinishPresentation(*FinishedMonster);
	}
	SetPhase(bSuccess ? EknightRaidPhase::Success : EknightRaidPhase::Failed);

	if (bSuccess && ShouldShowEndingCredits()) return;
	float Delay = bSuccess ? 20.f : 5.f;
	if (RaidDefinition)
	{
		Delay = bSuccess ? RaidDefinition->SuccessReturnDelay : RaidDefinition->FailureReturnDelay;
	}
	if (FailReason == EknightRaidFailReason::Abandoned)
	{
		Delay = 0.f;
	}
	if (bSuccess && IsFinishPresentationPlaying())
	{
		// 귀환 대기는 처치 연출이 끝나고 결과 화면이 열릴 때부터 센다.
		PendingReturnDelay = Delay;
		return;
	}
	if (Delay > 0.f)
	{
		GetWorldTimerManager().SetTimer(PhaseTimer, this, &ThisClass::ReturnToMainMenu, Delay, false);
	}
	else
	{
		ReturnToMainMenu();
	}
}

void AknightRaidGameMode::ReturnToMainMenu()
{
	StopEntrance();
	SetPhase(EknightRaidPhase::Returning);
	Super::ReturnToMainMenu();
}

bool AknightRaidGameMode::IsBossEntranceBlocking() const
{
	return EntranceDirector != nullptr;
}

bool AknightRaidGameMode::IsBossEncounterPending() const
{
	return RaidDefinition && RaidDefinition->Entrance && !bEntranceConsumed && !IsMapTestMode();
}

bool AknightRaidGameMode::IsEntrancePendingFor(const AActor* Actor) const
{
	return IsBossEncounterPending() && IsTargetMonster(Cast<AknightMonsterCharacterBase>(Actor));
}

bool AknightRaidGameMode::ResolvePlayerFacingLanding(const AknightCharacter& Player, const AknightMonsterCharacterBase& Boss)
{
	const FVector Anchor = EntranceTrigger->GetActorTransform().TransformPosition(EntranceTrigger->FlightLandingPoint);
	const UCapsuleComponent* Capsule = Boss.GetCapsuleComponent();
	const double Radius = Capsule->GetScaledCapsuleRadius();
	// The authored landing marker identifies the battle arena, even while the boss is still on its perch.
	FBox Arena(ForceInit);
	for (TActorIterator<ANavMeshBoundsVolume> It(GetWorld()); It; ++It)
	{
		const FBox Bounds = It->GetComponentsBoundingBox(true);
		if (Bounds.IsValid && Bounds.IsInsideXY(Anchor))
		{
			Arena = Bounds.ExpandBy(-Radius);
			break;
		}
	}
	if (!Arena.IsValid) return false;

	const FVector Origin = Player.GetActorLocation();
	const FVector Forward = Player.GetActorForwardVector().GetSafeNormal2D();
	const double Minimum = Radius + Player.GetCapsuleComponent()->GetScaledCapsuleRadius() + FMath::Max(200., Radius);
	const double Distance = FMath::Max<double>(RaidDefinition->Entrance->LandingPlayerDistance, Minimum);
	const double FloorRange = FMath::Max(2. * Radius, 2. * Boss.GetCharacterMovement()->MaxStepHeight);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(BossEntranceLanding), false, &Boss);
	Query.AddIgnoredActor(&Player);
	const FCollisionResponseParams Responses(Capsule->GetCollisionResponseToChannels());
	const ECollisionChannel Channel = Capsule->GetCollisionObjectType();
	const FCollisionShape Shape = Capsule->GetCollisionShape();

	// Try the player's forward line first. Only a shallow fan is allowed if a wall or drop blocks it.
	for (const double Angle : {0., -12., 12., -24., 24.})
	{
		const FVector Direction = Forward.RotateAngleAxis(Angle, FVector::UpVector);
		for (const double Scale : {1., .84, 1.16})
		{
			const FVector Probe = Origin + Direction * FMath::Max(Minimum, Distance * Scale);
			if (!Arena.IsInsideXY(Probe)) continue;
			const FVector Start(Probe.X, Probe.Y, Anchor.Z + FloorRange);
			const FVector End(Probe.X, Probe.Y, Anchor.Z - FloorRange);
			FHitResult Floor;
			if (!GetWorld()->SweepSingleByChannel(Floor, Start, End, FQuat::Identity, Channel, Shape, Query, Responses)
				|| Floor.bStartPenetrating || !Boss.GetCharacterMovement()->IsWalkable(Floor)) continue;
			const FVector Center = Floor.Location + FVector::UpVector *
				((UCharacterMovementComponent::MIN_FLOOR_DIST + UCharacterMovementComponent::MAX_FLOOR_DIST) * .5);
			if (GetWorld()->OverlapBlockingTestByChannel(Center, FQuat::Identity, Channel, Shape, Query, Responses)
				|| GetWorld()->LineTraceTestByObjectType(Player.GetPawnViewLocation(), Center, FCollisionObjectQueryParams(ECC_WorldStatic), Query)) continue;
			const FRotator Facing = (Origin - Center).GetSafeNormal2D().Rotation();
			EntranceCombatTransform.SetLocation(Center);
			EntranceCombatTransform.SetRotation(Facing.Quaternion());
			UE_LOG(Logknight, Log, TEXT("Boss intro locked landing: player=%s forward=%s anchor=%s destination=%s distance=%.1f yaw=%.1f floor=%s"),
				*Origin.ToCompactString(), *Forward.ToCompactString(), *Anchor.ToCompactString(), *Center.ToCompactString(),
				FVector::Dist2D(Origin, Center), Facing.Yaw, *GetNameSafe(Floor.GetActor()));
			return true;
		}
	}
	return false;
}

void AknightRaidGameMode::RetryEntranceLanding()
{
	auto* Player = Cast<AknightCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (IsBossEncounterPending() && EntranceTrigger && EntranceTrigger->ContainsPlayer(Player))
	{
		TryStartBossEntrance(EntranceTrigger, Player);
	}
	else GetWorldTimerManager().ClearTimer(EntranceLandingRetry);
}

bool AknightRaidGameMode::TryStartBossEntrance(AknightRaidIntroTrigger* Trigger, AknightCharacter* Player)
{
	APlayerController* PC = Player ? Cast<APlayerController>(Player->GetController()) : nullptr;
	const auto* State = GetRaidGameState();
	if (!IsBossEncounterPending() || EntranceDirector || Trigger != EntranceTrigger || !Trigger
		|| !State || State->GetRaidPhase() != EknightRaidPhase::Approach || !PC || PC->GetPawn() != Player
		|| GetWorld()->IsPaused() || !Trigger->ContainsPlayer(Player)) return false;
	const auto& Intro = *RaidDefinition->Entrance;
	if (Intro.Flight && Intro.bUseLandingShot)
	{
		if (TargetMonsters.IsEmpty() || !TargetMonsters[0].IsValid()) return false;
		if (!ResolvePlayerFacingLanding(*Player, *TargetMonsters[0].Get()))
		{
			// The player can turn or move while still inside the volume. Don't consume it on an unsafe approach.
			if (!GetWorldTimerManager().IsTimerActive(EntranceLandingRetry))
			{
				UE_LOG(Logknight, Log, TEXT("Boss entrance awaiting a clear landing in front of %s at %s"),
					*GetNameSafe(Player), *Player->GetActorLocation().ToCompactString());
				GetWorldTimerManager().SetTimer(EntranceLandingRetry, this, &ThisClass::RetryEntranceLanding, .2f, true);
			}
			return false;
		}
	}
	GetWorldTimerManager().ClearTimer(EntranceLandingRetry);
	// Consume the volume before callbacks/overlap changes can re-enter this path.
	Trigger->Disarm();
	return StartBossEntrance(*PC);
}

bool AknightRaidGameMode::StartBossEntrance(APlayerController& PC)
{
	AknightMonsterCharacterBase* Boss = TargetMonsters.IsEmpty() ? nullptr : TargetMonsters[0].Get();
	if (!IsBossEncounterPending() || EntranceDirector || !Boss) return false;
	for (auto& Hold : HeldBosses) Hold.RestoreSimulation();
	FActorSpawnParameters Spawn; Spawn.ObjectFlags |= RF_Transient;
	EntranceDirector = GetWorld()->SpawnActor<AknightRaidIntroDirector>(Spawn);
	if (EntranceDirector)
	{
		EntranceDirector->OnDone = [WeakThis = TWeakObjectPtr<AknightRaidGameMode>(this)]
		{ if (WeakThis.IsValid()) WeakThis->HandleEntranceDone(); };
		if (EntranceDirector->Start(*Boss, PC, *RaidDefinition->Entrance, EntranceCombatTransform))
		{
			// Start initializes pose/camera, input and HUD before revealing anything in this frame.
			for (auto& Hold : HeldBosses) Hold.Reveal();
			SetPhase(EknightRaidPhase::Deploy);
			return true;
		}
	}
	UE_LOG(Logknight, Error, TEXT("Boss cinematic initialization failed; returning safely to lobby."));
	ReturnToMainMenu();
	return false;
}

bool AknightRaidGameMode::SkipBossEntrance()
{
	if (!IsBossEntranceBlocking()) return false;
	if (EntranceDirector) EntranceDirector->Skip();
	return true;
}

void AknightRaidGameMode::HandleEntranceDone()
{
	bEntranceConsumed = true;
	EntranceDirector = nullptr;
	for (auto& Hold : HeldBosses) Hold.Restore();
	HeldBosses.Reset();
	BeginExploration();
	for (const auto& Target : TargetMonsters)
		if (Target.IsValid())
			if (AknightBossAIController* AI = Cast<AknightBossAIController>(Target->GetController())) AI->GetStateTreeComponent()->StartLogic();
}

void AknightRaidGameMode::StopEntrance()
{
	GetWorldTimerManager().ClearTimer(EntranceLandingRetry);
	if (EntranceTrigger) { EntranceTrigger->Disarm(); EntranceTrigger = nullptr; }
	if (EntranceDirector) { EntranceDirector->Stop(false); EntranceDirector->Destroy(); EntranceDirector = nullptr; }
	for (auto& Hold : HeldBosses) Hold.Restore();
	HeldBosses.Reset();
}

void AknightRaidGameMode::SetPhase(EknightRaidPhase NewPhase)
{
	if (AknightRaidGameState* const RaidState = GetRaidGameState())
	{
		RaidState->SetRaidPhase(NewPhase);
	}
	// Also runs when the phase is unchanged: which monsters are fighting may have changed.
	UpdateMusic();
}

AknightRaidGameState* AknightRaidGameMode::GetRaidGameState() const
{
	return GetGameState<AknightRaidGameState>();
}
