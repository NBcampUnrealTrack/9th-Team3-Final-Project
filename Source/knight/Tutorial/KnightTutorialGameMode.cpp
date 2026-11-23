#include "Tutorial/KnightTutorialGameMode.h"
#include "Tutorial/KnightTutorialEntrance.h"
#include "Tutorial/KnightTutorialLessonPopup.h"
#include "AIController.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterLeapSlam.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
#include "AbilitySystem/Executions/knightDamageExecution.h"
#include "System/knightGameplayTags.h"
#include "Navigation/PathFollowingComponent.h"
#include "Components/Button.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterReaction.h"
#include "Input/knightInputBufferComponent.h"
#include "GameFramework/PlayerController.h"
#include "LoadingScreenManager.h"
#include "Tutorial/knightTutorialMonsterComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "Engine/TriggerBox.h"
#include "Components/CapsuleComponent.h"
#include "NavigationSystem.h"
#include "EngineUtils.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Raid/knightRaidFinishPresentation.h"
#include "Raid/knightRaidGameState.h"
#include "knightAudioSubsystem.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "knight.h"

namespace
{
	// Preserve the authored marker. Resolve an intersecting capsule only on this visit,
	// using a nearby walkable floor and the trainer's real pawn collision profile.
	void ResolveTrainerPenetration(AknightMonsterCharacterBase& Monster)
	{
		auto* World = Monster.GetWorld();
		const auto* Capsule = Monster.GetCapsuleComponent();
		const auto Profile = Capsule->GetCollisionProfileName();
		const FVector Start = Monster.GetActorLocation();
		FCollisionQueryParams Query(SCENE_QUERY_STAT(TutorialTrainerPlacement), false, &Monster);
		if (!World->OverlapBlockingTestByProfile(Start, FQuat::Identity, Profile, Capsule->GetCollisionShape(-1.f), Query)) return;
		auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
		if (!Nav) return;
		const float R = Capsule->GetScaledCapsuleRadius();
		const float H = Capsule->GetScaledCapsuleHalfHeight();
		for (float Distance = R * 0.5f; Distance <= R * 4.f; Distance += R * 0.5f)
		{
			for (int32 I = 0; I < 8; ++I)
			{
				const FVector Dir = Monster.GetActorForwardVector().RotateAngleAxis(I * 45., FVector::UpVector);
				FNavLocation Floor;
				if (!Nav->ProjectPointToNavigation(Start + Dir * Distance, Floor, FVector(35,35,H * 2))) continue;
				const FVector Center = Floor.Location + FVector(0,0,H + 3.f);
				if (World->OverlapBlockingTestByProfile(Center, FQuat::Identity, Profile, FCollisionShape::MakeCapsule(R+5,H), Query)) continue;
				if (Monster.TeleportTo(Center, Monster.GetActorRotation()))
				{
					UE_LOG(Logknight, Display, TEXT("Tutorial trainer cleared spawn penetration: %s -> %s"), *Start.ToString(), *Center.ToString());
					return;
				}
			}
		}
		UE_LOG(Logknight, Warning, TEXT("Tutorial trainer has no clear standing position near %s"), *Start.ToString());
	}
}

AKnightTutorialGameMode::AKnightTutorialGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	GameStateClass = AknightRaidGameState::StaticClass();
	Entrance = CreateDefaultSubobject<UKnightTutorialEntrance>(TEXT("TutorialEntrance"));
	// AN_Minotaur_Death1 hits the floor on frame 20 of 40, then rebounds and settles.
	FinishSettings.SlowTime = 1.f;
	FinishSettings.ImpactTime = 20.f / 30.f;
	FinishSettings.ReturnTime = 0.55f;
	FinishSettings.NormalSpeedLead = 0.05f;
	FinishSettings.MinSlowDilation = 0.07f;
	// Wider, low-angle variants of the same three raid shots suit the tunnel ceiling.
	for (FknightRaidFinishShot& Shot : FinishSettings.Shots)
	{
		Shot.Distance += 1.3f;
		Shot.FieldOfView += 14.f;
		Shot.Pitch = FMath::Clamp(Shot.Pitch, -3.f, 8.f);
	}
}

void AKnightTutorialGameMode::StartPlay()
{
	Entrance->OnFinished.AddUObject(this, &ThisClass::FinishEntrance);
	for (TActorIterator<AknightMonsterCharacterBase> It(GetWorld()); It; ++It)
	{
		if (auto* Found = It->FindComponentByClass<UknightTutorialMonsterComponent>())
		{
			Monster = *It;
			Trainer = Found;
			break;
		}
	}
	for (TActorIterator<ATriggerBox> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(TEXT("Tutorial.TunnelExit"))) { Exit = *It; break; }
	}
	if (ensureMsgf(Trainer && Exit, TEXT("Tutorial map needs its placed trainer and tunnel exit")))
	{
		Trainer->PrepareForBriefing();
		Trainer->OnAttackStarted.AddDynamic(this, &ThisClass::HandlePracticeAttack);
		Trainer->OnPausePoint.AddDynamic(this, &ThisClass::HandleGuardWindup);
		Trainer->OnDied.AddDynamic(this, &ThisClass::OnDied);
	}
	Super::StartPlay();
	if (auto* Audio = GetGameInstance()->GetSubsystem<UknightAudioSubsystem>())
	{
		Audio->PlayMusic(ExplorationMusic, 1.f);
	}
	if (auto* State = GetGameState<AknightRaidGameState>())
	{
		// Release the raid loading gate. The clock starts when the tunnel is playable.
		State->SetRaidPhase(EknightRaidPhase::Deploy);
	}
	if (Trainer)
	{
		Trainer->SetAIEnabled(false);
		ResolveTrainerPenetration(*Monster);
	}
}

bool AKnightTutorialGameMode::IsTutorialEntrancePlaying() const
{
	return Entrance && Entrance->IsPlaying();
}

bool AKnightTutorialGameMode::IsPracticeInputBlocked() const
{
	return IsFinishingTutorial() || IsTutorialEntrancePlaying() || bNeedsBriefing || IsLessonPopupOpen();
}

AknightMonsterCharacterBase* AKnightTutorialGameMode::GetTrainerMonster() const
{
	return Monster;
}

const UknightMonsterDefinition* AKnightTutorialGameMode::GetTrainerDefinition() const
{
	return IsValid(Monster) ? Monster->GetMonsterDefinition() : nullptr;
}

void AKnightTutorialGameMode::FinishEntrance()
{
	if (bRestarting) return;
	bNeedsBriefing = true;
	OnEntranceChanged.Broadcast(false);
	ShowLessonPopup(EKnightTutorialNotice::Briefing);
}

void AKnightTutorialGameMode::FlushPracticeInput(APlayerController& PC) const
{
	PC.FlushPressedKeys();
	if (auto* ASC = Cast<UknightAbilitySystemComponent>(UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PC.GetPawn()))) ASC->ClearAbilityInput();
	if (APawn* Pawn = PC.GetPawn())
	{
		Pawn->ConsumeMovementInputVector();
		if (auto* Buffer = Pawn->FindComponentByClass<UknightInputBufferComponent>()) Buffer->ClearBuffer();
	}
}

bool AKnightTutorialGameMode::ShouldShowRollHint() const
{
	return RollHintUntil > GetWorld()->GetTimeSeconds() && IsValid(Trainer) && !Trainer->IsExhaustedForFinish();
}

void AKnightTutorialGameMode::HandlePracticeAttack(TSubclassOf<UGameplayAbility> AttackClass)
{
	if (RollHintUntil >= 0. || Lesson != EKnightLesson::Battle || !AttackClass || bRestarting || Trainer->IsExhaustedForFinish()) return;
	if (AttackClass->IsChildOf(UknightGameplayAbility_MonsterLeapSlam::StaticClass()) ||
		Monster->GetAbilitySystemComponent()->HasMatchingGameplayTag(knightGameplayTags::State_Unguardable))
	{
		RollHintUntil = GetWorld()->GetTimeSeconds() + 3.;
		OnLessonPopupChanged.Broadcast();
	}
}

void AKnightTutorialGameMode::HandleGuardWindup(TSubclassOf<UGameplayAbility> AttackClass, FName Point)
{
	if (Point != UknightTutorialMonsterComponent::GuardWindup || Lesson != EKnightLesson::Battle || bGuardGuideShown || Trainer->IsExhaustedForFinish() || LessonPopup || bRestarting || Monster->IsDead()) return;
	const auto* PC = GetWorld()->GetFirstPlayerController();
	const auto* Player = PC ? PC->GetCharacter() : nullptr;
	const auto* AI = Monster->GetController<AAIController>();
	const auto* ASC = Monster->GetAbilitySystemComponent();
	const auto* Attack = Cast<UknightGameplayAbility_MonsterAttack>(ASC->GetAnimatingAbility());
	if (!Player || !Attack || Attack->IsA<UknightGameplayAbility_MonsterLeapSlam>() || Attack->GetClass() != AttackClass || Monster->GetTargetingComponent()->GetCurrentTarget() != Player ||
		!AI || !AI->LineOfSightTo(Player) || ASC->HasMatchingGameplayTag(knightGameplayTags::State_Unguardable)) return;
	const auto* Defender = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player);
	if (!Defender || Defender->HasMatchingGameplayTag(knightGameplayTags::State_Dead) ||
		Defender->HasMatchingGameplayTag(knightGameplayTags::State_Invulnerable) ||
		Defender->HasMatchingGameplayTag(knightGameplayTags::State_Airborne) || Defender->HasMatchingGameplayTag(knightGameplayTags::State_HitReact) ||
		!GetDefault<UknightDamageExecution>()->IsAttackerInGuardArc(Player, Monster) || !Attack->PredictGuardContact(*Player)) return;
	ShowLessonPopup(EKnightTutorialNotice::Guard);
}

void AKnightTutorialGameMode::ShowLessonPopup(EKnightTutorialNotice Notice)
{
	auto* PC = GetWorld()->GetFirstPlayerController();
	if (LessonPopup || !PC || !PC->IsLocalPlayerController() || !PC->PlayerState || GetWorld()->IsPaused()) return;
	if (const auto* Loading = GetGameInstance()->GetSubsystem<ULoadingScreenManager>(); Loading && Loading->GetLoadingScreenDisplayStatus()) return;

	LessonPopup = CreateWidget<UKnightTutorialLessonPopup>(PC);
	if (!ensure(LessonPopup)) return;
	if (!PC->SetPause(true, FCanUnpause::CreateUObject(this, &ThisClass::CanReleaseLessonPause)))
	{
		LessonPopup = nullptr;
		return;
	}
	bCursorBeforeBriefing = PC->bShowMouseCursor;
	FlushPracticeInput(*PC);
	LessonPopup->Configure(Notice);
	if (Notice != EKnightTutorialNotice::Briefing)
	{
		LessonPopup->OnConfirmed.BindUObject(this, &ThisClass::CloseLessonPopup, true);
	}
	else
	{
		LessonPopup->OnConfirmed.BindUObject(this, &ThisClass::StartPractice);
	}
	if (!LessonPopup->AddToPlayerScreen(1100))
	{
		CloseLessonPopup(false);
		return;
	}
	bNeedsBriefing = false;
	if (Notice == EKnightTutorialNotice::WeaponSkill) bWeaponGuideShown = true;
	if (Notice == EKnightTutorialNotice::Guard) bGuardGuideShown = true;
	if (Notice == EKnightTutorialNotice::Groggy) bGroggyGuideShown = true;
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(LessonPopup->GetStartButton()->TakeWidget());
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	PC->SetInputMode(Mode);
	PC->bShowMouseCursor = true;
	OnLessonPopupChanged.Broadcast();
}

void AKnightTutorialGameMode::StartPractice()
{
	auto* PC = LessonPopup ? LessonPopup->GetOwningPlayer() : nullptr;
	APawn* Player = PC ? PC->GetPawn() : nullptr;
	if (!Player || !IsValid(Trainer) || Lesson != EKnightLesson::Tunnel || bRestarting) return;

	Lesson = EKnightLesson::Battle;
	if (auto* State = GetGameState<AknightRaidGameState>()) State->SetRaidPhase(EknightRaidPhase::Combat);
	auto* ASC = Monster->GetAbilitySystemComponent();
	const float MaxHealth = ASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute());
	ASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetHealthAttribute(), FMath::Max(1.f, MaxHealth * FreeCombatHealthFraction));
	Trainer->BeginFreePractice(true);
	CloseLessonPopup(true);
	if (auto* Audio = GetGameInstance()->GetSubsystem<UknightAudioSubsystem>())
	{
		Audio->PlayMusic(CombatMusic, 1.8f);
	}
	StartApproach(*Player);
}

void AKnightTutorialGameMode::CloseLessonPopup(bool bReturnInput)
{
	if (!LessonPopup) return;
	auto* PC = LessonPopup->GetOwningPlayer();
	if (bReturnInput && LessonPopup->GetNotice() == EKnightTutorialNotice::WeaponSkill) Trainer->AllowFinishingHit();
	LessonPopup->OnConfirmed.Unbind();
	LessonPopup->RemoveFromParent();
	LessonPopup = nullptr;
	if (PC && bReturnInput)
	{
		FlushPracticeInput(*PC);
		// UI-only input may have consumed the release of a guard or charge held before the briefing.
		// Deliver that release through GAS on the first practice frame without synthesizing a press.
		if (auto* ASC = Cast<UknightAbilitySystemComponent>(UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PC->GetPawn())))
		{
			static const FGameplayTag InputRoot = FGameplayTag::RequestGameplayTag(TEXT("InputTag"));
			for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
			{
				if (!Spec.InputPressed) continue;
				for (const FGameplayTag Tag : Spec.GetDynamicSpecSourceTags())
				{
					if (Tag.MatchesTag(InputRoot)) ASC->AbilityInputTagReleased(Tag);
				}
			}
		}
		FInputModeGameOnly Mode;
		Mode.SetConsumeCaptureMouseDown(false);
		PC->SetInputMode(Mode);
		PC->bShowMouseCursor = bCursorBeforeBriefing;
	}
	ForceClearUnpauseDelegates(this);
	if (bReturnInput) OnLessonPopupChanged.Broadcast();
}

bool AKnightTutorialGameMode::HasPracticeFeedback() const
{
	return !bRestarting && !IsPracticeInputBlocked();
}

void AKnightTutorialGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bRestarting) return;
	if (Lesson == EKnightLesson::Saving)
	{
		auto* Flow = GetGameInstance()->GetSubsystem<UKnightGameFlowSubsystem>();
		if (FinishPresentation && GetGameState<AknightRaidGameState>()->IsFinishPresentationPlaying()) return;
		const double Now = GetWorld()->GetTimeSeconds();
		if (Flow->IsInTutorial() && !Flow->IsTutorialOutcomePending() && Now >= NextSaveAttempt)
		{
			NextSaveAttempt = Now + 5.;
			Flow->CompleteTutorial();
		}
		return;
	}
	auto* PC = GetWorld()->GetFirstPlayerController();
	APawn* Player = PC ? PC->GetPawn() : nullptr;
	if (!Player || !IsValid(Trainer) || !IsValid(Monster)) return;
	if (auto* State = GetGameState<AknightRaidGameState>(); State && State->GetRaidPhase() == EknightRaidPhase::Deploy)
	{
		const auto* Loading = GetGameInstance()->GetSubsystem<ULoadingScreenManager>();
		if (Loading && Loading->GetLoadingScreenDisplayStatus()) return;
		State->StartRaidClock();
		State->SetRaidPhase(EknightRaidPhase::Explore);
	}

	if (Lesson == EKnightLesson::Battle)
	{
		if (Trainer->IsExhaustedForFinish())
		{
			StopApproach();
			const auto* ASC = Monster->GetAbilitySystemComponent();
			if (!bWeaponGuideShown && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Exhausted) &&
				ASC->GetCurrentMontageSectionName() == TEXT("Loop"))
			{
				ShowLessonPopup(EKnightTutorialNotice::WeaponSkill);
			}
			return;
		}
		if (!bGroggyGuideShown && !Monster->IsDead())
		{
			// The state begins before the fall and lasts through get-up. Only its down loop is an attack window.
			static const FName DownPose(TEXT("Loop"));
			constexpr float MinAttackWindowSeconds = 0.75f;
			const auto* Reaction = Cast<UknightGameplayAbility_MonsterReaction>(Monster->GetAbilitySystemComponent()->GetAnimatingAbility());
			if (Reaction && Reaction->GetKnockdownPoseTimeRemaining(DownPose) >= MinAttackWindowSeconds)
			{
				ShowLessonPopup(EKnightTutorialNotice::Groggy);
				if (LessonPopup) return;
			}
		}
		if (PreviousWalkSpeed.IsSet())
		{
			const auto* AI = Cast<AAIController>(Monster->GetController());
			if (!AI || AI->GetMoveStatus() == EPathFollowingStatus::Idle ||
				FVector::Dist2D(Player->GetActorLocation(), Monster->GetActorLocation()) <= PracticeDistance)
			{
				StopApproach();
				Trainer->EngagePlayer(*Player);
			}
		}
		return;
	}

	if (bNeedsBriefing)
	{
		ShowLessonPopup(EKnightTutorialNotice::Briefing);
	}
	else if (!Entrance->HasPlayed() && IsValid(Exit) && Exit->IsOverlappingActor(Player) && PC->IsLocalPlayerController())
	{
		FlushPracticeInput(*PC);
		if (Entrance->Start(*PC, *Monster))
		{
			OnEntranceChanged.Broadcast(true);
			OnLessonPopupChanged.Broadcast();
		}
	}
}

void AKnightTutorialGameMode::StartApproach(APawn& Player)
{
	auto* AI = Cast<AAIController>(Monster->GetController());
	if (AI)
	{
		auto* Movement = Monster->GetCharacterMovement();
		PreviousWalkSpeed = Movement->MaxWalkSpeed;
		Movement->MaxWalkSpeed = FMath::Min(PracticeWalkSpeed, Movement->MaxWalkSpeed);
		FAIMoveRequest Walk(&Player);
		Walk.SetAcceptanceRadius(PracticeDistance);
		Walk.SetReachTestIncludesAgentRadius(false);
		Walk.SetReachTestIncludesGoalRadius(false);
		if (AI->MoveTo(Walk).Code == EPathFollowingRequestResult::RequestSuccessful) return;
		StopApproach();
	}
	Trainer->EngagePlayer(Player);
}

void AKnightTutorialGameMode::StopApproach()
{
	if (!PreviousWalkSpeed.IsSet()) return;
	if (IsValid(Monster))
	{
		if (auto* AI = Cast<AAIController>(Monster->GetController())) AI->StopMovement();
		Monster->GetCharacterMovement()->MaxWalkSpeed = PreviousWalkSpeed.GetValue();
	}
	PreviousWalkSpeed.Reset();
}

void AKnightTutorialGameMode::OnDied()
{
	if (Lesson != EKnightLesson::Battle || bRestarting) return;
	Lesson = EKnightLesson::Saving;
	CloseLessonPopup(true);
	StopApproach();
	auto* State = GetGameState<AknightRaidGameState>();
	if (!ensure(State)) return;
	State->StopRaidClock();
	if (auto* PC = GetWorld()->GetFirstPlayerController())
	{
		FlushPracticeInput(*PC);
		// The monster has already launched its own GAS death montage on this lethal hit.
		auto* Presentation = NewObject<UknightRaidFinishPresentation>(this);
		if (Presentation->Start(*Monster, *PC, *State, FinishSettings, /*bFindClearShotAngles=*/true))
		{
			FinishPresentation = Presentation;
		}
	}
}

void AKnightTutorialGameMode::MarkResultReady()
{
	Lesson = EKnightLesson::Saving;
	SetActorTickEnabled(false);
	// The public completion endpoint can also be called by a level event before the kill.
	if (IsValid(Monster) && !Monster->IsDead())
	{
		StopApproach();
		Trainer->SetAIEnabled(false);
		if (IsTutorialEntrancePlaying()) OnEntranceChanged.Broadcast(false);
		Entrance->Abort();
		bNeedsBriefing = false;
		CloseLessonPopup(true);
	}
	if (auto* State = GetGameState<AknightRaidGameState>())
	{
		State->StopRaidClock();
		State->SetRaidPhase(EknightRaidPhase::Success);
	}
}

void AKnightTutorialGameMode::HandlePlayerDeath(AController* PlayerController)
{
	if (bRestarting || Lesson == EKnightLesson::Saving) return;
	bRestarting = true;
	StopApproach();
	if (IsTutorialEntrancePlaying()) OnEntranceChanged.Broadcast(false);
	Entrance->Abort();
	CloseLessonPopup(true);
	if (Trainer) Trainer->SetAIEnabled(false);
	GetWorldTimerManager().SetTimer(RestartTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		const auto* Flow = GetGameInstance()->GetSubsystem<UKnightGameFlowSubsystem>();
		if (!Flow->IsTravelPending() && !Flow->IsTutorialOutcomePending())
		{
			GetWorldTimerManager().ClearTimer(RestartTimer);
			UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this)));
		}
	}), 0.5f, true, 2.f);
}

void AKnightTutorialGameMode::EndPlay(const EEndPlayReason::Type Reason)
{
	if (auto* Audio = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightAudioSubsystem>() : nullptr)
	{
		Audio->StopMusic(0.f);
	}
	if (FinishPresentation) FinishPresentation->Stop();
	if (Trainer)
	{
		Trainer->OnPausePoint.RemoveDynamic(this, &ThisClass::HandleGuardWindup);
		Trainer->OnAttackStarted.RemoveDynamic(this, &ThisClass::HandlePracticeAttack);
		Trainer->OnDied.RemoveDynamic(this, &ThisClass::OnDied);
	}
	Entrance->OnFinished.RemoveAll(this);
	Entrance->Abort();
	StopApproach();
	CloseLessonPopup(false);
	Super::EndPlay(Reason);
}
