#include "Tutorial/KnightTutorialGameMode.h"
#include "Tutorial/KnightTutorialEntrance.h"
#include "Tutorial/KnightTutorialLessonPopup.h"
#include "AIController.h"
#include "Navigation/PathFollowingComponent.h"
#include "Components/Button.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "Input/knightInputBufferComponent.h"
#include "GameFramework/PlayerController.h"
#include "LoadingScreenManager.h"
#include "Tutorial/knightTutorialMonsterComponent.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_HeavyAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAreaAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_WeaponSkill.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "Combat/knightTargetLockComponent.h"
#include "Engine/TriggerBox.h"
#include "Components/CapsuleComponent.h"
#include "NavigationSystem.h"
#include "EngineUtils.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "System/knightGameplayTags.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "knight.h"

using namespace knightGameplayTags;

namespace
{
	constexpr float PracticeRangeSlack = 80.f;

	FGameplayTag CounterWindow() { return FGameplayTag::RequestGameplayTag(TEXT("State.ParryCounter")); }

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

	TSubclassOf<UGameplayAbility> LessonAbility(const FString& Directory, const FString& Name)
	{
		ConstructorHelpers::FClassFinder<UGameplayAbility> Asset(*(Directory + Name));
		return Asset.Class;
	}
}

AKnightTutorialGameMode::AKnightTutorialGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	Entrance = CreateDefaultSubobject<UKnightTutorialEntrance>(TEXT("TutorialEntrance"));
	const FString Attacks = TEXT("/Game/Knight/Creatures/Minotaur/Abilities/GA_Minotaur_");
	GuardAttack = LessonAbility(Attacks, TEXT("Attack2"));
	ParryAttack = LessonAbility(Attacks, TEXT("Attack4"));
	LeapAttack = LessonAbility(Attacks, TEXT("LeapSlam"));
	Knockdown = LessonAbility(Attacks, TEXT("Down"));
	const FString Player = TEXT("/Game/Knight/Abilities/GA_Knight_");
	CounterAttack = LessonAbility(Player, TEXT("ParryCounter"));
	for (int32 N = 1; N <= 4; ++N) LightCombo.Add(LessonAbility(Player, FString::Printf(TEXT("Attack_%d"), N)));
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
		Trainer->SetGuidedPractice(true);
		Trainer->OnResolvedPlayerHit.AddUObject(this, &ThisClass::OnDamage);
		Trainer->OnAttackEnded.AddDynamic(this, &ThisClass::OnAttackEnded);
		Trainer->OnPausePoint.AddDynamic(this, &ThisClass::OnPause);
		Trainer->OnPerfectGuarded.AddDynamic(this, &ThisClass::OnParry);
		Trainer->OnPlayerHit.AddDynamic(this, &ThisClass::OnPlayerHit);
		Trainer->OnExhausted.AddDynamic(this, &ThisClass::OnExhausted);
		Trainer->OnDied.AddDynamic(this, &ThisClass::OnDied);
	}
	Super::StartPlay();
	if (Trainer)
	{
		Trainer->SetAIEnabled(false);
		ResolveTrainerPenetration(*Monster);
		Monster->GetAbilitySystemComponent()->GenericGameplayEventCallbacks.FindOrAdd(Event_PartBroken).AddUObject(this, &ThisClass::OnPartBroken);
	}
}

void AKnightTutorialGameMode::BindPlayer(APawn& Player)
{
	auto* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(&Player);
	if (!ASC || PlayerASC == ASC) return;
	PlayerASC = ASC;
	ASC->AbilityActivatedCallbacks.AddUObject(this, &ThisClass::OnPlayerAbility);
	ASC->GenericGameplayEventCallbacks.FindOrAdd(Event_Guarded).AddUObject(this, &ThisClass::OnGuard);
	for (const FGameplayTag Tag : {FGameplayTag(State_Guarding), FGameplayTag(State_Parrying), FGameplayTag(State_Rolling), FGameplayTag(State_Overheated)})
	{
		ASC->RegisterGameplayTagEvent(Tag).AddUObject(this, &ThisClass::OnPlayerAction);
	}
}

void AKnightTutorialGameMode::Advance(EKnightLesson Next)
{
	if (bRestarting || IsPracticeInputBlocked() || static_cast<int32>(Next) != static_cast<int32>(Lesson) + 1) return;
	StopPracticeApproach();
	if (bCounterWindow && PlayerASC.IsValid())
	{
		PlayerASC->RemoveLooseGameplayTag(CounterWindow());
		bCounterWindow = false;
	}
	Trainer->Resume();
	Lesson = Next;
	EnteredAt = GetWorld()->GetTimeSeconds();
	NextAttempt = EnteredAt + 0.65;
	bExerciseRunning = false;
	bWaitingForAction = false;
	UE_LOG(Logknight, Display, TEXT("Tutorial lesson %d entered"), static_cast<int32>(Lesson));
	switch (Next)
	{
	case EKnightLesson::Counter:
		Trainer->Freeze();
		PlayerASC->AddLooseGameplayTag(CounterWindow());
		bCounterWindow = true;
		break;
	case EKnightLesson::Groggy:
		Trainer->HoldKnockdown(true);
		break;
	case EKnightLesson::Rage:
		Trainer->HoldKnockdown(false);
		break;
	case EKnightLesson::Battle:
		Trainer->SetGuidedPractice(false);
		{
			auto* ASC = Monster->GetAbilitySystemComponent();
			const float MaxHealth = ASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute());
			ASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetHealthAttribute(), FMath::Max(2.f, MaxHealth * FreeCombatHealthFraction));
		}
		Trainer->AllowAllAttacks();
		Trainer->SetAIEnabled(true);
		NextHint = EnteredAt + 4;
		break;
	case EKnightLesson::Finisher:
		Trainer->SetAIEnabled(false);
		break;
	default: break;
	}
}

bool AKnightTutorialGameMode::IsTutorialEntrancePlaying() const
{
	return Entrance && Entrance->IsPlaying();
}

bool AKnightTutorialGameMode::IsPracticeInputBlocked() const
{
	return IsTutorialEntrancePlaying() || bNeedsBriefing || IsLessonPopupOpen();
}

void AKnightTutorialGameMode::FinishEntrance()
{
	if (bRestarting) return;
	bNeedsBriefing = true;
	OnEntranceChanged.Broadcast(false);
	ShowLessonPopup();
}

void AKnightTutorialGameMode::FlushPracticeInput(APlayerController& PC) const
{
	PC.FlushPressedKeys();
	if (auto* ASC = Cast<UknightAbilitySystemComponent>(PlayerASC.Get())) ASC->ClearAbilityInput();
	if (APawn* Pawn = PC.GetPawn())
	{
		Pawn->ConsumeMovementInputVector();
		if (auto* Buffer = Pawn->FindComponentByClass<UknightInputBufferComponent>()) Buffer->ClearBuffer();
	}
}

void AKnightTutorialGameMode::ShowLessonPopup()
{
	auto* PC = GetWorld()->GetFirstPlayerController();
	if (!bNeedsBriefing || LessonPopup || !PC || !PC->IsLocalPlayerController() || !PC->PlayerState || GetWorld()->IsPaused()) return;
	if (const auto* Loading = GetGameInstance()->GetSubsystem<ULoadingScreenManager>(); Loading && Loading->GetLoadingScreenDisplayStatus()) return;

	LessonPopup = CreateWidget<UKnightTutorialLessonPopup>(PC);
	if (!ensure(LessonPopup)) return;
	// The trainer's timing freeze is independent. Only the practice button releases this world pause.
	if (!PC->SetPause(true, FCanUnpause::CreateUObject(this, &ThisClass::CanReleaseLessonPause)))
	{
		LessonPopup = nullptr;
		return;
	}
	bNeedsBriefing = false;
	bCursorBeforeBriefing = PC->bShowMouseCursor;
	FlushPracticeInput(*PC);
	LessonPopup->OnStartPractice.BindUObject(this, &ThisClass::StartPractice);
	if (!LessonPopup->AddToPlayerScreen(1100))
	{
		CloseLessonPopup(false);
		bNeedsBriefing = true;
		return;
	}
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(LessonPopup->GetStartButton()->TakeWidget());
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	PC->SetInputMode(Mode);
	PC->bShowMouseCursor = true;
	OnLessonPopupChanged.Broadcast();
}

void AKnightTutorialGameMode::StartPractice()
{
	CloseLessonPopup(true);
	if (bReachedExit && bJumped) Advance(EKnightLesson::LockOn);
}

void AKnightTutorialGameMode::CloseLessonPopup(bool bReturnInput)
{
	if (!LessonPopup) return;
	auto* PC = LessonPopup->GetOwningPlayer();
	LessonPopup->OnStartPractice.Unbind();
	LessonPopup->RemoveFromParent();
	LessonPopup = nullptr;
	if (PC && bReturnInput)
	{
		FlushPracticeInput(*PC);
		// UI-only input may have consumed the release of a guard or charge held before the briefing.
		// Deliver that release through GAS on the first practice frame without synthesizing a press.
		if (auto* ASC = Cast<UknightAbilitySystemComponent>(PlayerASC.Get()))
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
	const double Now = GetWorld()->GetTimeSeconds();
	if (Lesson == EKnightLesson::Saving)
	{
		auto* Flow = GetGameInstance()->GetSubsystem<UKnightGameFlowSubsystem>();
		if (Flow->IsInTutorial() && !Flow->IsTutorialOutcomePending() && Now >= NextAttempt)
		{
			NextAttempt = Now + 5;
			Flow->CompleteTutorial();
		}
		return;
	}
	auto* Player = Cast<ACharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player || !IsValid(Trainer) || !IsValid(Monster) || !Exit || bRestarting) return;
	BindPlayer(*Player);
	if (!PlayerASC.IsValid()) return;
	if (IsTutorialEntrancePlaying()) return;
	if (bNeedsBriefing || LessonPopup)
	{
		ShowLessonPopup();
		return;
	}
	auto* ASC = Monster->GetAbilitySystemComponent();
	UpdatePracticeApproach(*Player);
	switch (Lesson)
	{
	case EKnightLesson::Tunnel:
		bJumped |= Player->JumpCurrentCount > 0 && Player->GetVelocity().Z > 0 && Player->GetCharacterMovement()->IsFalling();
		bReachedExit |= Exit->IsOverlappingActor(Player);
		if (bReachedExit && !Entrance->HasPlayed())
		{
			if (auto* PC = Cast<APlayerController>(Player->GetController()); PC && PC->IsLocalPlayerController())
			{
				FlushPracticeInput(*PC);
				if (Entrance->Start(*PC, *Monster))
				{
					OnEntranceChanged.Broadcast(true);
					OnLessonPopupChanged.Broadcast();
				}
			}
		}
		else if (bReachedExit && bJumped) Advance(EKnightLesson::LockOn);
		break;
	case EKnightLesson::LockOn:
		if (auto* Lock = Player->FindComponentByClass<UknightTargetLockComponent>(); Lock && Lock->GetLockedTarget() == Monster)
			Advance(EKnightLesson::LightCombo);
		break;
	case EKnightLesson::Guard:
	case EKnightLesson::PerfectGuard:
	case EKnightLesson::Roll:
		if (Lesson == EKnightLesson::Roll && bRolled && Monster->GetCharacterMovement()->IsMovingOnGround()) bLanded = true;
		if (!bExerciseRunning && Now >= NextAttempt) TryExerciseAttack(*Player);
		break;
	case EKnightLesson::Groggy:
	case EKnightLesson::Charge:
		if (!ASC->HasMatchingGameplayTag(State_HitReact_Knockdown) && Now >= NextAttempt)
		{
			NextAttempt = Now + 0.5;
			ASC->TryActivateAbilityByClass(Knockdown);
		}
		break;
	case EKnightLesson::Rage:
		if (ASC->HasMatchingGameplayTag(State_HitReact_Knockdown)) break;
		if (!bRageRequested) { bRageRequested = true; Trainer->EnterRage(); }
		if (Now - EnteredAt > 2 && ASC->HasMatchingGameplayTag(State_Monster_Enraged) && !ASC->HasMatchingGameplayTag(State_Monster_Reacting))
			Advance(EKnightLesson::Roll);
		break;
	case EKnightLesson::Battle:
		if (Now - EnteredAt > 12 && !(QueuedHints & 2)) OnPartBroken(nullptr);
		if (Now - EnteredAt > 18 && !(QueuedHints & 4) && PlayerASC->HasMatchingGameplayTag(State_LockedOn))
		{
			BattleHints.Add(3);
			QueuedHints |= 4;
		}
		if (Now >= NextHint)
		{
			BattleHint = BattleHints.IsEmpty() ? 4 : BattleHints[0];
			if (!BattleHints.IsEmpty()) BattleHints.RemoveAt(0);
			NextHint = Now + 4;
		}
		break;

	default: break;
	}
}

void AKnightTutorialGameMode::TryExerciseAttack(APawn& Player)
{
	const auto Attack = Lesson == EKnightLesson::Guard ? GuardAttack : Lesson == EKnightLesson::PerfectGuard ? ParryAttack : LeapAttack;
	NextAttempt = GetWorld()->GetTimeSeconds() + 0.75;
	// Start a practice swing only when the learner can actually block or evade it.
	const float Reach = Lesson == EKnightLesson::Roll ? 750.f : PracticeDistance + PracticeRangeSlack;
	if (FVector::Dist2D(Player.GetActorLocation(), Monster->GetActorLocation()) > Reach) return;
	StopPracticeApproach();
	Monster->GetTargetingComponent()->NotifyPerceived(&Player, true);
	Monster->GetTargetingComponent()->EvaluateTarget();
	Monster->SetActorRotation((Player.GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D().Rotation());
	bPlayerHit = bRolled = bLanded = false;
	ExerciseAttack = Attack;
	bExerciseRunning = Trainer->ForceAttack(Attack);
}

void AKnightTutorialGameMode::UpdatePracticeApproach(APawn& Player)
{
	// Only request navigation. The trainer's decision-making brain stays paused until free combat.
	const bool bMobileLesson = Lesson == EKnightLesson::LockOn || Lesson == EKnightLesson::LightCombo ||
		Lesson == EKnightLesson::Guard || Lesson == EKnightLesson::PerfectGuard || Lesson == EKnightLesson::Roll;
	if (!bMobileLesson || bExerciseRunning || Trainer->IsFrozen() || Monster->IsDead() ||
		Monster->GetAbilitySystemComponent()->HasMatchingGameplayTag(State_Monster_Reacting))
	{
		StopPracticeApproach();
		return;
	}

	auto* AI = Cast<AAIController>(Monster->GetController());
	if (!AI) return;
	const double Distance = FVector::Dist2D(Player.GetActorLocation(), Monster->GetActorLocation());
	if (Distance <= PracticeDistance || (!PreviousWalkSpeed.IsSet() && Distance <= PracticeDistance + PracticeRangeSlack))
	{
		StopPracticeApproach();
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now < NextApproachRequest || AI->GetMoveStatus() == EPathFollowingStatus::Moving) return;
	NextApproachRequest = Now + .5;
	auto* Movement = Monster->GetCharacterMovement();
	if (!PreviousWalkSpeed.IsSet())
	{
		PreviousWalkSpeed = Movement->MaxWalkSpeed;
		Movement->MaxWalkSpeed = FMath::Min(PracticeWalkSpeed, Movement->MaxWalkSpeed);
	}
	FAIMoveRequest Move(&Player);
	Move.SetAcceptanceRadius(PracticeDistance);
	Move.SetReachTestIncludesAgentRadius(false);
	Move.SetReachTestIncludesGoalRadius(false);
	AI->MoveTo(Move);
}

void AKnightTutorialGameMode::StopPracticeApproach()
{
	if (!PreviousWalkSpeed.IsSet()) return;
	if (IsValid(Monster))
	{
		if (auto* AI = Cast<AAIController>(Monster->GetController())) AI->StopMovement();
		Monster->GetCharacterMovement()->MaxWalkSpeed = PreviousWalkSpeed.GetValue();
	}
	PreviousWalkSpeed.Reset();
}

void AKnightTutorialGameMode::OnPause(TSubclassOf<UGameplayAbility> Attack, FName Point)
{
	const bool bGuard = Lesson == EKnightLesson::PerfectGuard && Attack && Attack == ParryAttack
		&& (!Attack->IsChildOf(UknightGameplayAbility_MonsterAreaAttack::StaticClass()) || Point == UknightTutorialMonsterComponent::BeforeAreaImpact);
	if (!bGuard && !(Lesson == EKnightLesson::Roll && Attack == LeapAttack && !bRolled)) return;
	bWaitingForAction = true;
	Trainer->Freeze();
}

void AKnightTutorialGameMode::OnPlayerAction(FGameplayTag Tag, int32 Count)
{
	if (Count <= 0 || bRestarting || LessonPopup) return;
	if (Lesson == EKnightLesson::Battle && Tag == State_Overheated && !(QueuedHints & 1))
	{
		QueuedHints |= 1;
		BattleHints.Add(1);
	}
	if (!bWaitingForAction) return;
	if (Lesson == EKnightLesson::Roll && Tag == State_Rolling) bRolled = true;
	else if (Lesson != EKnightLesson::PerfectGuard || Tag != State_Parrying) return;
	bWaitingForAction = false;
	Trainer->Resume();
}

void AKnightTutorialGameMode::OnPlayerAbility(UGameplayAbility* Ability)
{
	if (!LessonPopup && Lesson == EKnightLesson::Counter && Ability && Ability->IsA(CounterAttack)) Trainer->Resume();
}

void AKnightTutorialGameMode::OnGuard(const FGameplayEventData* Payload)
{
	if (!Payload || Payload->Instigator.Get() != Monster) return;
	if (Lesson == EKnightLesson::Guard) Advance(EKnightLesson::PerfectGuard);
	else if (Lesson == EKnightLesson::Roll) bPlayerHit = true;
}

void AKnightTutorialGameMode::OnParry(TSubclassOf<UGameplayAbility> Attack)
{
	// A parry reaction may already have interrupted the monster's attack when this fires.
	if (Lesson == EKnightLesson::Guard) Advance(EKnightLesson::PerfectGuard);
	else if (Lesson == EKnightLesson::PerfectGuard && ExerciseAttack == ParryAttack) Advance(EKnightLesson::Counter);
	else if (Lesson == EKnightLesson::Roll) bPlayerHit = true;
}

void AKnightTutorialGameMode::OnAttackEnded(TSubclassOf<UGameplayAbility> Attack, bool bParried)
{
	if ((Lesson == EKnightLesson::Guard && Attack == GuardAttack) || (Lesson == EKnightLesson::PerfectGuard && Attack == ParryAttack) ||
		(Lesson == EKnightLesson::Roll && Attack == LeapAttack))
	{
		bExerciseRunning = bWaitingForAction = false;
		Trainer->Resume();
		if (Lesson == EKnightLesson::Roll && bRolled && bLanded && !bPlayerHit) Advance(EKnightLesson::Battle);
		else NextAttempt = GetWorld()->GetTimeSeconds() + 1;
	}
}

void AKnightTutorialGameMode::OnPlayerHit(TSubclassOf<UGameplayAbility> Attack)
{
	if (Lesson == EKnightLesson::Roll && Attack == LeapAttack) bPlayerHit = true;
}

void AKnightTutorialGameMode::OnDamage(const UGameplayAbility* Ability, float Damage)
{
	UE_LOG(Logknight, Verbose, TEXT("Tutorial contact lesson=%d ability=%s damage=%.1f"), int32(Lesson), *GetNameSafe(Ability), Damage);
	if (!Ability || !PlayerASC.IsValid() || bRestarting || LessonPopup) return;
	switch (Lesson)
	{
	case EKnightLesson::LightCombo:
		if (LightCombo.IsValidIndex(ComboHits) && Ability->IsA(LightCombo[ComboHits]))
		{
			if (++ComboHits == LightCombo.Num()) Advance(EKnightLesson::Guard);
		}
		else if (LightCombo.Num() && Ability->IsA(LightCombo[0])) ComboHits = 1;
		break;
	case EKnightLesson::Counter:
		if (Ability->IsA(CounterAttack)) Advance(EKnightLesson::Groggy);
		break;
	case EKnightLesson::Groggy:
		if (Monster->GetAbilitySystemComponent()->HasMatchingGameplayTag(State_HitReact_Knockdown)) Advance(EKnightLesson::Charge);
		break;
	case EKnightLesson::Charge:
		if (const auto* Heavy = Cast<UknightGameplayAbility_HeavyAttack>(Ability); Heavy && Heavy->IsChargedReleaseHit() &&
			Monster->GetAbilitySystemComponent()->HasMatchingGameplayTag(State_HitReact_Knockdown)) Advance(EKnightLesson::Rage);
		break;
	default: break;
	}
}

void AKnightTutorialGameMode::OnPartBroken(const FGameplayEventData*)
{
	if (Lesson == EKnightLesson::Battle && !(QueuedHints & 2)) { BattleHints.Add(2); QueuedHints |= 2; }
}

void AKnightTutorialGameMode::OnExhausted()
{
	if (Lesson == EKnightLesson::Battle) Advance(EKnightLesson::Finisher);
}

void AKnightTutorialGameMode::OnDied()
{
	if (Lesson == EKnightLesson::Finisher && Trainer->HasConfirmedFinisher())
	{
		Advance(EKnightLesson::Saving);
		NextAttempt = 0;
	}
}

void AKnightTutorialGameMode::HandlePlayerDeath(AController* PlayerController)
{
	if (bRestarting || Lesson == EKnightLesson::Saving) return;
	bRestarting = true;
	StopPracticeApproach();
	if (IsTutorialEntrancePlaying()) OnEntranceChanged.Broadcast(false);
	Entrance->Abort();
	CloseLessonPopup(true);
	if (Trainer) { Trainer->Resume(); Trainer->SetAIEnabled(false); }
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
	Entrance->OnFinished.RemoveAll(this);
	Entrance->Abort();
	StopPracticeApproach();
	CloseLessonPopup(false);
	if (Trainer && Trainer->IsFrozen()) Trainer->Resume();
	if (bCounterWindow && PlayerASC.IsValid()) PlayerASC->RemoveLooseGameplayTag(CounterWindow());
	Super::EndPlay(Reason);
}

void AKnightTutorialGameMode::GetHint(FString& Body, TArray<FGameplayTag>& Inputs) const
{
	Inputs.Reset();
	auto Set = [&](const TCHAR* Text, std::initializer_list<FGameplayTag> Bindings)
	{
		Body = Text;
		for (const auto& Tag : Bindings) Inputs.Add(Tag);
	};
	switch (Lesson)
	{
	case EKnightLesson::Tunnel:
		if (bReachedExit) Set(TEXT("한 번 점프하세요."), {FGameplayTag::RequestGameplayTag(TEXT("InputTag.Jump"))});
		else if (bJumped) Set(TEXT("터널 출구까지 이동하세요."), {InputTag_Move});
		else Set(TEXT("터널 출구로 이동하며 한 번 점프하세요."), {InputTag_Move, FGameplayTag::RequestGameplayTag(TEXT("InputTag.Jump"))});
		break;
	case EKnightLesson::LockOn: Set(TEXT("미노타우로스에게 다가가 락온하세요."), {InputTag_LockOn}); break;
	case EKnightLesson::LightCombo:
		Set(TEXT("약공격 1~4타를 순서대로 명중시키세요."), {InputTag_Attack_Primary});
		Body += FString::Printf(TEXT("  %d/4"), ComboHits); break;
	case EKnightLesson::Guard: Set(TEXT("가까이에서 정면을 보고 가드를 유지해 공격을 막으세요."), {InputTag_Guard}); break;
	case EKnightLesson::PerfectGuard: Set(bWaitingForAction ? TEXT("지금 가드를 눌러 공격이 닿을 때까지 유지하세요.") : TEXT("가까이에서 공격이 닿기 직전에 가드하세요."), {InputTag_Guard}); break;
	case EKnightLesson::Counter: Set(TEXT("퍼펙트 가드 성공. 약공격으로 반격을 명중시키세요."), {InputTag_Attack_Primary}); break;
	case EKnightLesson::Groggy: Set(TEXT("쓰러진 미노타우로스에게 한 번 공격을 명중시키세요."), {InputTag_Attack_Primary}); break;
	case EKnightLesson::Charge: Set(TEXT("강공격을 길게 눌렀다 놓아 차지 공격을 명중시키세요."), {InputTag_Attack_Secondary}); break;
	case EKnightLesson::Rage: Set(TEXT("미노타우로스가 일어나 분노하면 새로운 패턴을 사용합니다."), {}); break;
	case EKnightLesson::Roll: Set(bWaitingForAction ? TEXT("지금 굴러서 내려찍기를 피하세요.") : TEXT("가까이에서 도약을 보고 구르기를 준비하세요."), {InputTag_Boost}); break;
	case EKnightLesson::Battle:
		switch (BattleHint)
		{
		case 0: Set(TEXT("자유 전투 · 달리는 중 약공격으로 찌르세요."), {InputTag_Run, InputTag_Attack_Primary}); break;
		case 1: Set(TEXT("과열되었습니다. 행동 에너지가 회복될 때까지 기다리세요."), {}); break;
		case 2: Set(TEXT("같은 부위를 집중 공격하면 파괴할 수 있습니다."), {}); break;
		case 3: Set(TEXT("락온 중 다른 부위로 표적을 옮겨 보세요."), {InputTag_LockOn_SwitchLeft, InputTag_LockOn_SwitchRight}); break;
		default: Set(TEXT("자유롭게 싸워 미노타우로스를 탈진시키세요."), {}); break;
		}
		break;
	case EKnightLesson::Finisher: Set(TEXT("무기 스킬을 명중시켜 전투를 마무리하세요."), {knightWeaponSkill::InputTag_Skill}); break;
	case EKnightLesson::Saving: Set(TEXT("훈련 완료 · 진행 상태 저장 중"), {}); break;
	}
}
