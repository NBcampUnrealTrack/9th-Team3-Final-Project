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
	Entrance = CreateDefaultSubobject<UKnightTutorialEntrance>(TEXT("TutorialEntrance"));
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
		Trainer->OnDied.AddDynamic(this, &ThisClass::OnDied);
	}
	Super::StartPlay();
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
	if (auto* ASC = Cast<UknightAbilitySystemComponent>(UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PC.GetPawn()))) ASC->ClearAbilityInput();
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
	// All three pages share this pause until the final Close button releases it.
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
	auto* PC = LessonPopup ? LessonPopup->GetOwningPlayer() : nullptr;
	APawn* Player = PC ? PC->GetPawn() : nullptr;
	if (!Player || !IsValid(Trainer) || Lesson != EKnightLesson::Tunnel || bRestarting) return;

	Lesson = EKnightLesson::Battle;
	auto* ASC = Monster->GetAbilitySystemComponent();
	const float MaxHealth = ASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute());
	ASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetHealthAttribute(), FMath::Max(1.f, MaxHealth * FreeCombatHealthFraction));
	Trainer->BeginFreePractice();
	CloseLessonPopup(true);
	StartApproach(*Player);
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
	return !bRestarting && Lesson != EKnightLesson::Saving && !IsPracticeInputBlocked();
}

void AKnightTutorialGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bRestarting) return;
	if (Lesson == EKnightLesson::Saving)
	{
		auto* Flow = GetGameInstance()->GetSubsystem<UKnightGameFlowSubsystem>();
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

	if (Lesson == EKnightLesson::Battle)
	{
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
		ShowLessonPopup();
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
	StopApproach();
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
	Entrance->OnFinished.RemoveAll(this);
	Entrance->Abort();
	StopApproach();
	CloseLessonPopup(false);
	Super::EndPlay(Reason);
}
