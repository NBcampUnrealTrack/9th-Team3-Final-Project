#include "Tutorial/KnightTutorialGameMode.h"
#include "Tutorial/KnightTutorialEntrance.h"
#include "Components/PostProcessComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"
#include "GameFramework/WorldSettings.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_WeaponSkill.h"
#include "AIController.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterLeapSlam.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterBackHop.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
#include "AbilitySystem/Executions/knightDamageExecution.h"
#include "System/knightGameplayTags.h"
#include "Navigation/PathFollowingComponent.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterReaction.h"
#include "Input/knightInputBufferComponent.h"
#include "Input/knightInputConfig.h"
#include "EnhancedInputSubsystems.h"
#include "knightCharacter.h"
#include "GameFramework/PlayerController.h"
#include "LoadingScreenManager.h"
#include "Tutorial/knightTutorialMonsterComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "Engine/TriggerBox.h"
#include "Components/BoxComponent.h"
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
	constexpr float GuideRampSeconds = 1.2f;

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
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> FocusMaterial(TEXT("/Game/Knight/Camera/PostProcess/M_PP_TutorialFocus.M_PP_TutorialFocus"));
	GuideMaterial = FocusMaterial.Object;
	// AM_Minotaur_Death (AN_Cheolsan_032_QTE_GL_Dead) drops the body to the floor at 1.15 s, then settles at 2.6 s.
	FinishSettings.SlowTime = 1.f;
	FinishSettings.ImpactTime = 1.15f;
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
	static const FName GateTags[] = {TEXT("Tutorial.ArenaGate.A"), TEXT("Tutorial.ArenaGate.B"), TEXT("Tutorial.ArenaGate.C")};
	static_assert(UE_ARRAY_COUNT(GateTags) == UE_ARRAY_COUNT(ArenaGates));
	for (TActorIterator<ATriggerBox> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(TEXT("Tutorial.TunnelExit"))) { Exit = *It; continue; }
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(GateTags); ++Index)
		{
			if (!It->ActorHasTag(GateTags[Index])) continue;
			auto* Box = CastChecked<UBoxComponent>(It->GetCollisionComponent());
			Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Box->SetCanEverAffectNavigation(false);
			Box->SetGenerateOverlapEvents(false);
			Box->SetCollisionObjectType(ECC_WorldStatic);
			Box->SetCollisionResponseToAllChannels(ECR_Ignore);
			Box->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
			ensureMsgf(!ArenaGates[Index].IsValid(), TEXT("Duplicate tutorial gate %s"), *GateTags[Index].ToString());
			ArenaGates[Index] = Box;
			break;
		}
	}
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(ArenaGates); ++Index)
	{
		if (!ArenaGates[Index].IsValid()) UE_LOG(Logknight, Warning, TEXT("Tutorial arena gate missing: %s"), *GateTags[Index].ToString());
	}
	if (ensureMsgf(Trainer && Exit, TEXT("Tutorial map needs its placed trainer and tunnel exit")))
	{
		Trainer->PrepareForBriefing();
		Trainer->OnAttackStarted.AddDynamic(this, &ThisClass::HandlePracticeAttack);
		Trainer->OnPausePoint.AddDynamic(this, &ThisClass::HandleAttackPoint);
		Trainer->OnRageStart.AddDynamic(this, &ThisClass::HandleRage);
		Trainer->OnAttackEnded.AddDynamic(this, &ThisClass::HandleAttackEnded);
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
	return IsFinishingTutorial() || IsTutorialEntrancePlaying();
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
	OnEntranceChanged.Broadcast(false);
	StartPractice();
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

bool AKnightTutorialGameMode::IsAwaitingWeaponFinisher() const
{
	return bWeaponGuideShown && Lesson == EKnightLesson::Battle && !bRestarting && !bDefeatPending
		&& IsValid(Trainer) && Trainer->IsExhaustedForFinish() && !Trainer->HasConfirmedFinisher();
}

EKnightCombatHint AKnightTutorialGameMode::GetCombatHint() const
{
	static const FGameplayTag CounterWindow = FGameplayTag::RequestGameplayTag(TEXT("State.ParryCounter"));
	if (CombatHint == EKnightCombatHint::None && Lesson == EKnightLesson::Battle && PracticePlayerASC.IsValid() &&
		PracticePlayerASC->HasMatchingGameplayTag(CounterWindow))
		return EKnightCombatHint::Counter;
	return CombatHint;
}

bool AKnightTutorialGameMode::IsTeachingRoll(const AActor* Player) const
{
	return CombatHint == EKnightCombatHint::Roll && PracticePlayerASC.IsValid() && PracticePlayerASC->GetAvatarActor() == Player;
}

void AKnightTutorialGameMode::HandleRage()
{
	if (bHasEnraged || Lesson != EKnightLesson::Battle || !IsValid(Monster)) return;
	bHasEnraged = true;
	for (const auto& Spec : Monster->GetAbilitySystemComponent()->GetActivatableAbilities())
	{
		const auto* Attack = Cast<UknightGameplayAbility_MonsterAttack>(Spec.Ability);
		if (Attack && Attack->GetRollLessonDuration() >= 0.f)
		{
			FirstRageLeap = Spec.Handle;
			BackHops = 0;
			bSkipRollLesson = false;
			// 돌진이 출발 순간 너무 가까우면 수업 없이 돌진하고 알린다(수업은 다음 돌진에서 한다).
			Trainer->SetChargeLessonMinRange(Attack->GetSelection().MinRange);
			StopApproach();
			// Pause only the selector. GAS continues playing the actual rage reaction.
			Trainer->SetAIEnabled(false);
			return;
		}
	}
}

FGameplayAbilitySpec* AKnightTutorialGameMode::FindBackHop() const
{
	for (FGameplayAbilitySpec& Spec : Monster->GetAbilitySystemComponent()->GetActivatableAbilities())
	{
		if (Spec.Ability && Spec.Ability->IsA<UknightGameplayAbility_MonsterBackHop>()) return &Spec;
	}
	return nullptr;
}

void AKnightTutorialGameMode::UpdateFirstRageLeap(APawn& Player)
{
	auto* ASC = Monster->GetAbilitySystemComponent();
	if (Trainer->IsFrozen() || Monster->IsDead() ||
		ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Reacting)) return;
	const auto* Spec = ASC->FindAbilitySpecFromHandle(FirstRageLeap);
	// 구르기를 가르치는 분노 첫 공격(도약 내리꽂기 또는 돌진).
	const auto* Leap = Spec ? Cast<UknightGameplayAbility_MonsterAttack>(Spec->Ability.Get()) : nullptr;
	if (!Leap)
	{
		FirstRageLeap = {};
		Trainer->SetChargeLessonMinRange(0.f);
		Trainer->EngagePlayer(Player);
		return;
	}
	auto* AI = Monster->GetController<AAIController>();
	const FGameplayAbilitySpec* Hop = FindBackHop();
	if (!AI || Spec->IsActive() || (Hop && Hop->IsActive())) return;
	const auto& Selection = Leap->GetSelection();
	const double Range = FVector::Dist2D(Monster->GetActorLocation(), Player.GetActorLocation());
	// 돌진은 너무 가까우면 달리는 시간이 없어 구르기 안내 중에 부딪힌다. 뒤로 한 번 가볍게 뛰어 거리를 벌린다.
	// 뛰기는 두 번까지(한 번 약 1.1초). 그래도 붙어 있으면 이번 돌진은 수업 없이 내고 다음 돌진에서 가르친다.
	if (Range < Selection.MinRange)
	{
		if (Hop && BackHops < MaxBackHops)
		{
			AI->StopMovement();
			if (ASC->TryActivateAbility(Hop->Handle))
			{
				++BackHops;
				UE_LOG(LogknightAI, Log, TEXT("Tutorial rage opener back hop %d, range %.0f < %.0f"), BackHops, Range, Selection.MinRange);
			}
			return;
		}
		if (!bSkipRollLesson)
		{
			bSkipRollLesson = true;
			Trainer->SetChargeLessonMinRange(0.f);
			UE_LOG(LogknightAI, Log, TEXT("Tutorial rage opener still %.0f cm away after %d hops; charging without the roll lesson"), Range, BackHops);
		}
	}
	else if (Range > Selection.MaxRange)
	{
		const double Now = GetWorld()->GetTimeSeconds();
		if (Now < CheckLeapApproachAt) return;
		CheckLeapApproachAt = Now + .65;
		const FVector Here = Monster->GetActorLocation();
		const bool bAdvancing = FVector::DistSquared2D(Here, LastLeapApproachLocation) > FMath::Square(12.f);
		LastLeapApproachLocation = Here;
		if (AI->GetMoveStatus() == EPathFollowingStatus::Moving && bAdvancing) return;

		// Against a tunnel wall the player's nav polygon can be unreachable for the
		// trainer's larger capsule. It only needs a walkable launch point inside range.
		FAIMoveRequest Approach;
		if (LeapApproachAttempt == 0)
		{
			Approach.SetGoalActor(&Player);
			Approach.SetAcceptanceRadius(Selection.MaxRange * .85f);
		}
		else
		{
			static constexpr float Angles[] = { 0.f, 55.f, -55.f, 95.f, -95.f, 180.f };
			const float Angle = Angles[(LeapApproachAttempt - 1) % UE_ARRAY_COUNT(Angles)];
			const FVector Offset = (Here - Player.GetActorLocation()).GetSafeNormal2D().RotateAngleAxis(Angle, FVector::UpVector);
			Approach.SetGoalLocation(Player.GetNavAgentLocation() + Offset * Selection.MaxRange * .75f);
			Approach.SetAcceptanceRadius(20.f);
		}
		Approach.SetAllowPartialPath(false);
		Approach.SetReachTestIncludesGoalRadius(false);
		Approach.SetReachTestIncludesAgentRadius(false);
		const auto Request = AI->MoveTo(Approach);
		UE_LOG(LogknightAI, Verbose, TEXT("Tutorial rage leap approach %d, range %.0f, from %s to %s, result %d"),
			LeapApproachAttempt, Range, *Here.ToCompactString(), *Approach.GetDestination().ToCompactString(), int32(Request.Code));
		++LeapApproachAttempt;
		return;
	}
	AI->StopMovement();
	if (Monster->GetTargetingComponent()->GetCurrentTarget() != &Player)
		Monster->GetTargetingComponent()->NotifyPerceived(&Player, true);
	ASC->TryActivateAbility(FirstRageLeap);
}

void AKnightTutorialGameMode::HandlePracticeAttack(TSubclassOf<UGameplayAbility> AttackClass)
{
	const auto* Attack = AttackClass ? Cast<UknightGameplayAbility_MonsterAttack>(AttackClass.GetDefaultObject()) : nullptr;
	bTeachingLeap = bHasEnraged && !bRollGuideShown && Attack && Attack->GetRollLessonDuration() >= 0.f;
}

void AKnightTutorialGameMode::HandleAttackEnded(TSubclassOf<UGameplayAbility> AttackClass, bool bParried)
{
	if (CombatHint == EKnightCombatHint::Guard || CombatHint == EKnightCombatHint::Roll)
		SetHint(EKnightCombatHint::None);
	// A reaction can cancel the crouch before takeoff. Keep the opener reserved
	// until its descent has delivered the guide, it charged without the lesson, or the encounter has ended.
	if (bTeachingLeap && FirstRageLeap.IsValid() && (bRollGuideShown || bSkipRollLesson || Trainer->IsExhaustedForFinish() || Monster->IsDead()))
	{
		FirstRageLeap = {};
		Trainer->SetChargeLessonMinRange(0.f);
		if (!Trainer->IsExhaustedForFinish() && !Monster->IsDead())
			Trainer->SetAIEnabled(true);
	}
	bTeachingLeap = false;
}

void AKnightTutorialGameMode::HandleAttackPoint(TSubclassOf<UGameplayAbility> AttackClass, FName Point)
{
	if (Lesson != EKnightLesson::Battle || bRestarting || Trainer->IsExhaustedForFinish() || Monster->IsDead()) return;
	if (Point == UknightTutorialMonsterComponent::ChargeTooClose && FirstRageLeap.IsValid())
	{
		// 분노 첫 돌진이 출발할 때 너무 가깝다. 돌진은 그대로 하고 수업은 다음 돌진에서 한다.
		// 끝나면 HandleAttackEnded가 예약을 풀고 AI를 다시 켠다.
		bSkipRollLesson = true;
		Trainer->SetChargeLessonMinRange(0.f);
		UE_LOG(LogknightAI, Log, TEXT("Tutorial rage opener charging without the roll lesson (too close at dash)."));
		return;
	}
	if (Point == UknightTutorialMonsterComponent::DiveApproach && bTeachingLeap && !bRollGuideShown)
	{
		// 뛰기를 다 쓰고도 붙어 있어 수업 없이 낸 돌진이다. 다음 돌진에서 가르친다.
		if (bSkipRollLesson && FirstRageLeap.IsValid()) return;
		const auto* Leap = Cast<UknightGameplayAbility_MonsterAttack>(AttackClass.GetDefaultObject());
		if (!Leap || Leap->GetRollLessonDuration() < 0.f) return;
		bRollGuideShown = true;
		// 실행 중인 공격이 실제로 맞을 때까지 남은 시간만큼 느려진다(가까이서 돌진하면 기본값보다 짧다).
		const auto* Live = Cast<UknightGameplayAbility_MonsterAttack>(Monster->GetAbilitySystemComponent()->GetAnimatingAbility());
		SetHint(EKnightCombatHint::Roll, Live && Live->GetClass() == AttackClass ? Live->GetRollLessonSecondsToImpact() : Leap->GetRollLessonDuration());
		return;
	}
	if (Point != UknightTutorialMonsterComponent::GuardSwing || bGuardGuideShown) return;
	const auto* PC = GetWorld()->GetFirstPlayerController();
	const auto* Player = PC ? PC->GetCharacter() : nullptr;
	const auto* AI = Monster->GetController<AAIController>();
	const auto* ASC = Monster->GetAbilitySystemComponent();
	const auto* Attack = Cast<UknightGameplayAbility_MonsterMeleeAttack>(ASC->GetAnimatingAbility());
	if (!Player || !Attack || Attack->GetClass() != AttackClass)
	{
		UE_LOG(LogknightAI, Log, TEXT("Tutorial guard skip (%s): missing player or animating attack mismatch (animating=%s)."),
			*GetNameSafe(AttackClass), *GetNameSafe(ASC ? ASC->GetAnimatingAbility() : nullptr));
		return;
	}
	if (Monster->GetTargetingComponent()->GetCurrentTarget() != Player)
	{
		UE_LOG(LogknightAI, Log, TEXT("Tutorial guard skip (%s): current target is not player."), *GetNameSafe(AttackClass));
		return;
	}
	if (!AI || !AI->LineOfSightTo(Player))
	{
		UE_LOG(LogknightAI, Log, TEXT("Tutorial guard skip (%s): no line of sight to player."), *GetNameSafe(AttackClass));
		return;
	}
	if (ASC->HasMatchingGameplayTag(knightGameplayTags::State_Unguardable))
	{
		UE_LOG(LogknightAI, Log, TEXT("Tutorial guard skip (%s): monster has State.Unguardable."), *GetNameSafe(AttackClass));
		return;
	}
	const auto* Defender = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player);
	if (!Defender || Defender->HasMatchingGameplayTag(knightGameplayTags::State_Dead) ||
		Defender->HasMatchingGameplayTag(knightGameplayTags::State_Invulnerable) ||
		Defender->HasMatchingGameplayTag(knightGameplayTags::State_Airborne) || Defender->HasMatchingGameplayTag(knightGameplayTags::State_HitReact))
	{
		UE_LOG(LogknightAI, Log, TEXT("Tutorial guard skip (%s): defender state ineligible (dead/invuln/airborne/hitreact)."), *GetNameSafe(AttackClass));
		return;
	}
	if (!GetDefault<UknightDamageExecution>()->IsAttackerInGuardArc(Player, Monster))
	{
		UE_LOG(LogknightAI, Log, TEXT("Tutorial guard skip (%s): monster outside player guard arc."), *GetNameSafe(AttackClass));
		return;
	}
	float SecondsToImpact = 0.f;
	if (!Attack->PredictGuardSwing(*Player, SecondsToImpact)) return;
	if (Defender->HasMatchingGameplayTag(knightGameplayTags::State_Guarding))
	{
		bGuardGuideShown = true;
		GuardGuideShownAt = GetWorld()->GetTimeSeconds();
		if (!bLessonGateReleased) Trainer->AllowAllAttacks();
		UE_LOG(LogknightAI, Log, TEXT("Tutorial guard lesson satisfied without pause: player already guarding %s (%.2fs to impact)."),
			*GetNameSafe(AttackClass), SecondsToImpact);
		return;
	}
	bGuardGuideShown = true;
	GuardGuideShownAt = GetWorld()->GetTimeSeconds();
	// 가드 수업을 위해 좁혀 둔 공격 선택을 되돌린다.
	if (!bLessonGateReleased) Trainer->AllowAllAttacks();
	SetHint(EKnightCombatHint::Guard, SecondsToImpact);
}

void AKnightTutorialGameMode::ReleaseLessonGate()
{
	if (bLessonGateReleased) return;
	bLessonGateReleased = true;
	if (!IsValid(Trainer)) return;
	if (bWaitingOutsideTightSpace)
	{
		bWaitingOutsideTightSpace = false;
		if (auto* PC = GetWorld()->GetFirstPlayerController(); PC && PC->GetPawn()) Trainer->EngagePlayer(*PC->GetPawn());
	}
	Trainer->SetHealthFloor(0.f);
	Trainer->AllowAllAttacks();
	UE_LOG(LogknightAI, Log, TEXT("Tutorial lesson gate released: guard=%d groggy=%d roll=%d after %.1fs"),
		bGuardGuideShown, bGroggyGuideShown, bRollGuideShown, GetWorld()->GetTimeSeconds() - PracticeStartedAt);
}

bool AKnightTutorialGameMode::IsPlayerInTightSpace(const APawn& Player) const
{
	const float Radius = Monster->GetCapsuleComponent()->GetScaledCapsuleRadius() * TightSpaceWidthScale;
	const FVector From = Monster->GetActorLocation();
	FVector To = Player.GetActorLocation();
	To.Z = From.Z;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightTutorialTightSpace), false, Monster);
	Params.AddIgnoredActor(&Player);
	TArray<FHitResult> Hits;
	GetWorld()->SweepMultiByObjectType(Hits, From, To, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(Radius), Params);
	const ECollisionChannel PawnChannel = Monster->GetCapsuleComponent()->GetCollisionObjectType();
	for (const FHitResult& Hit : Hits)
	{
		// 바닥·비탈과 이미 겹쳐 있던 면은 길을 막는 벽이 아니다.
		if (Hit.bStartPenetrating || FMath::Abs(Hit.ImpactNormal.Z) > .7f || !Hit.GetComponent() ||
			Hit.GetComponent()->GetCollisionResponseToChannel(PawnChannel) != ECR_Block) continue;
		return true;
	}
	return false;
}

void AKnightTutorialGameMode::UpdateTightSpaceWait(APawn& Player)
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now < NextTightSpaceCheck || PreviousWalkSpeed.IsSet()) return;
	NextTightSpaceCheck = Now + .5;
	auto* ASC = Monster->GetAbilitySystemComponent();
	auto* AI = Monster->GetController<AAIController>();
	if (!AI || ASC->GetAnimatingAbility() || ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Reacting)) return;
	const bool bTight = IsPlayerInTightSpace(Player);
	if (bTight)
	{
		if (!bWaitingOutsideTightSpace)
		{
			bWaitingOutsideTightSpace = true;
			Trainer->SetAIEnabled(false);
			// 공격 안내를 다시 띄워 앞으로 나오게 한다.
			if (CombatHint == EKnightCombatHint::None || CombatHint == EKnightCombatHint::Attack)
			{
				SetHint(EKnightCombatHint::None);
				SetHint(EKnightCombatHint::Attack);
			}
			UE_LOG(LogknightAI, Log, TEXT("Tutorial trainer waits outside: the player is in a space too narrow for its body (%.0f cm away)."),
				FVector::Dist2D(Player.GetActorLocation(), Monster->GetActorLocation()));
		}
		AI->SetFocus(&Player);
		// 너무 가까우면 공터 쪽으로 물러나 입구를 비운다.
		const FVector Away = (Monster->GetActorLocation() - Player.GetActorLocation()).GetSafeNormal2D();
		const float Gap = TightSpaceWaitDistance - float(FVector::Dist2D(Monster->GetActorLocation(), Player.GetActorLocation()));
		if (Gap > 60.f && AI->GetMoveStatus() != EPathFollowingStatus::Moving)
		{
			FAIMoveRequest Back(Monster->GetActorLocation() + Away * Gap);
			Back.SetAcceptanceRadius(40.f);
			Back.SetAllowPartialPath(true);
			AI->MoveTo(Back);
		}
	}
	else if (bWaitingOutsideTightSpace)
	{
		bWaitingOutsideTightSpace = false;
		// 입구에서 들락날락하면 대기와 접근이 번갈아 반복된다. 한 번 나오면 잠시 다시 재지 않는다.
		NextTightSpaceCheck = Now + 3.;
		AI->ClearFocus(EAIFocusPriority::Gameplay);
		Trainer->EngagePlayer(Player);
		UE_LOG(LogknightAI, Log, TEXT("Tutorial trainer engages: the player left the narrow space."));
	}
}

void AKnightTutorialGameMode::UpdateLessonGate(APawn& Player)
{
	if (bLessonGateReleased) return;
	const double Now = GetWorld()->GetTimeSeconds();
	if ((bGuardGuideShown && bGroggyGuideShown && bRollGuideShown) || Now - PracticeStartedAt > LessonGateTimeout)
	{
		ReleaseLessonGate();
		return;
	}
	auto* ASC = Monster->GetAbilitySystemComponent();
	const FGameplayAttribute Poise = UknightCoreAttributeSet::GetPoiseAttribute();
	if (!bGuardGuideShown)
	{
		UpdateTightSpaceWait(Player);
		if (!bWaitingOutsideTightSpace)
		{
			GuardLessonCombatSeconds += GetWorld()->GetDeltaSeconds();
			if (GuardLessonTimeout > 0.f && GuardLessonCombatSeconds >= GuardLessonTimeout)
			{
				bGuardGuideShown = true;
				GuardGuideShownAt = Now;
				if (!bLessonGateReleased) Trainer->AllowAllAttacks();
				UE_LOG(LogknightAI, Log, TEXT("Tutorial guard lesson timed out after %.1fs in combat; unlocking attacks and poise."), GuardLessonCombatSeconds);
				return;
			}
		}
		// 분노 중에는 가드할 수 없어 가드 수업이 안 나온다. 가드 수업 전에는 자세가 무너지지(그로기 → 분노) 않게 한다.
		ASC->SetNumericAttributeBase(Poise, ASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxPoiseAttribute()));
		return;
	}
	const bool bBusy = ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Reacting) || ASC->GetAnimatingAbility() != nullptr;
	if (!bGroggyGuideShown && !FirstRageLeap.IsValid() && !bBusy && Now - GuardGuideShownAt > GroggyAssistDelay && ASC->GetNumericAttribute(Poise) > 1.f)
	{
		// 그로기가 오래 안 나오면 다음 타격 한 번에 무너지게 한다.
		ASC->SetNumericAttributeBase(Poise, 1.f);
		UE_LOG(LogknightAI, Log, TEXT("Tutorial groggy assist: poise lowered %.0fs after the guard lesson"), Now - GuardGuideShownAt);
	}
	if (bHasEnraged && !bRollGuideShown && !bBusy && !ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged))
	{
		// 구르기 수업 전에 분노가 끝났다. 다시 분노시켜 첫 돌진부터 한 번 더 한다.
		bHasEnraged = false;
		FirstRageLeap = {};
		bTeachingLeap = false;
		Trainer->SetChargeLessonMinRange(0.f);
		Trainer->EnterRage();
		UE_LOG(LogknightAI, Log, TEXT("Tutorial rage ended before the roll lesson; enraging again"));
	}
}

void AKnightTutorialGameMode::PresentWeaponSkillGuide(UKnightTutorialLessonPopup* Popup)
{
	if (OnWeaponSkillGuide.IsBound())
	{
		const bool bAnnounce = !bWeaponGuideAnnounced;
		bWeaponGuideAnnounced = true;
		OnWeaponSkillGuide.Broadcast(Popup, bAnnounce);
	}
}

void AKnightTutorialGameMode::SetHint(EKnightCombatHint Hint, float SecondsToImpact)
{
	if (CombatHint == Hint) return;
	ReleaseGuidePause();
	bGuideInputPending = false;
	if (bOwnsTrainerHold && IsValid(Trainer)) Trainer->Resume();
	bOwnsTrainerHold = false;
	CombatHint = Hint;
	HintAge = 0.f;
	if (Hint == EKnightCombatHint::Guard || Hint == EKnightCombatHint::Roll)
	{
		GuideStartedAt = FPlatformTime::Seconds();
		auto* Settings = GetWorldSettings();
		if (!PreviousCinematicSpeed.IsSet()) PreviousCinematicSpeed = Settings->CinematicTimeDilation;
		// The integral of a linear deceleration is half its starting speed times its duration.
		// Budget motion in the attack's own clock and leave the hit window for live input.
		const float ActorRate = FMath::Max(.01f, Monster->CustomTimeDilation * Settings->GetEffectiveTimeDilation());
		// A charge keeps creeping while the guide waits (GuideSpeed floor), and the roll commits a frame after release.
		// Stop it a fixed margin short of contact so the press always lands before the ram.
		const float Reserve = Hint == EKnightCombatHint::Roll ? FMath::Max(SecondsToImpact * .06f, .15f) : .045f;
		const float Travel = FMath::Max(.01f, SecondsToImpact - Reserve);
		GuideStartSpeed = FMath::Clamp(2.f * Travel / (GuideRampSeconds * ActorRate), .01f, 1.f);
		GuideSpeed = GuideStartSpeed;
		FocusAmount = 0.f;
		Settings->SetCinematicTimeDilation(PreviousCinematicSpeed.GetValue() * GuideSpeed);
	}
	OnHintChanged.Broadcast();
}

void AKnightTutorialGameMode::ReleaseGuidePause()
{
	if (bOwnsGuidePause)
	{
		bOwnsGuidePause = false;
		ForceClearUnpauseDelegates(this);
	}
}

bool AKnightTutorialGameMode::FilterGuideInput(APlayerController& PC, const FInputKeyEventArgs& Event)
{
	const bool bRoll = CombatHint == EKnightCombatHint::Roll;
	if ((!bRoll && CombatHint != EKnightCombatHint::Guard) || Event.Event == IE_Released ||
		Event.Key == EKeys::Escape || Event.Key == EKeys::Gamepad_Special_Right) return false;
	const bool bAxis = Event.Event == IE_Axis;
	const bool bNewPress = Event.Event == IE_Pressed || (bAxis && Event.AmountDepressed >= .5f && PC.GetInputAnalogKeyState(Event.Key) < .5f);
	if (!bNewPress) return false;
	const auto* Player = Cast<AknightCharacter>(PC.GetPawn());
	const auto* Config = Player ? Player->GetKnightInputConfig() : nullptr;
	const auto* Input = PC.GetLocalPlayer() ? PC.GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	const FGameplayTag Tag = bRoll ? knightGameplayTags::InputTag_Boost : knightGameplayTags::InputTag_Guard;
	const auto* Action = Config ? Config->FindAbilityInputActionForTag(Tag, false) : nullptr;
	if (!Action || !Input || !Input->QueryKeysMappedToAction(Action).Contains(Event.Key)) return !bAxis;

	if (!bGuideInputPending)
	{
		// The actual Enhanced Input press and its eventual release still go to the pawn.
		// Keep the attacker on this pose until the player's GAS action commits, even
		// if an existing recovery, airborne state or cooldown delays activation.
		bGuideInputPending = true;
		if (IsValid(Trainer) && !Trainer->IsFrozen())
		{
			Trainer->Freeze();
			bOwnsTrainerHold = true;
		}
		ReleaseGuidePause();
	}
	return false;
}

void AKnightTutorialGameMode::DispatchPendingGuideInput()
{
	if (!bGuideInputPending || GetWorld()->IsPaused()) return;
	if (auto* ASC = Cast<UknightAbilitySystemComponent>(PracticePlayerASC.Get()))
	{
		// Normal input gets first chance. Keep one request for a temporarily blocked ability.
		ASC->TryActivateAbilityByInputTag(CombatHint == EKnightCombatHint::Roll ? knightGameplayTags::InputTag_Boost : knightGameplayTags::InputTag_Guard);
	}
}

void AKnightTutorialGameMode::TickHint(float RealDelta)
{
	HintAge += RealDelta;
	if ((CombatHint == EKnightCombatHint::Attack && HintAge >= 5.f) ||
		(CombatHint == EKnightCombatHint::Groggy && HintAge >= 2.f))
		SetHint(EKnightCombatHint::None);

	if (!PreviousCinematicSpeed.IsSet()) return;
	auto* Settings = GetWorldSettings();
	const bool bFocus = !bGuideInputPending && (CombatHint == EKnightCombatHint::Guard || CombatHint == EKnightCombatHint::Roll);
	if (bFocus)
	{
		FocusAmount = FMath::Clamp(static_cast<float>((FPlatformTime::Seconds() - GuideStartedAt) / GuideRampSeconds), 0.f, 1.f);
		GuideSpeed = FMath::Max(.005f, GuideStartSpeed * (1.f - FocusAmount));
	}
	else
	{
		FocusAmount = FMath::Max(0.f, FocusAmount - RealDelta / .15f);
		GuideSpeed = FMath::Min(1.f, GuideSpeed + RealDelta / .15f);
	}
	GuideGrading->BlendWeight = FMath::SmoothStep(0.f, 1.f, FocusAmount);
	Settings->SetCinematicTimeDilation(PreviousCinematicSpeed.GetValue() * GuideSpeed);
	if (bFocus && FocusAmount >= 1.f && !bOwnsGuidePause)
	{
		if (auto* PC = GetWorld()->GetFirstPlayerController())
			bOwnsGuidePause = SetPause(PC, FCanUnpause::CreateUObject(this, &ThisClass::RetainGuidePause));
	}
	else if (!bFocus && FocusAmount == 0.f && GuideSpeed >= 1.f) PreviousCinematicSpeed.Reset();
}

void AKnightTutorialGameMode::ResetHint()
{
	if (PreviousCinematicSpeed.IsSet())
	{
		GetWorldSettings()->SetCinematicTimeDilation(PreviousCinematicSpeed.GetValue());
		PreviousCinematicSpeed.Reset();
	}
	FocusAmount = 0.f;
	if (IsValid(GuideGrading)) GuideGrading->BlendWeight = 0.f;
	SetHint(EKnightCombatHint::None);
}

void AKnightTutorialGameMode::OnPlayerAbilityCommitted(UGameplayAbility* Ability)
{
	const auto* Spec = Ability ? Ability->GetCurrentAbilitySpec() : nullptr;
	if (!Spec) return;
	const auto& InputTags = Spec->GetDynamicSpecSourceTags();
	if (CombatHint == EKnightCombatHint::WeaponSkill && Ability->IsA<UknightGameplayAbility_WeaponSkill>())
	{
		Trainer->AllowFinishingHit();
		SetHint(EKnightCombatHint::None);
	}
	else if (bGuideInputPending && ((CombatHint == EKnightCombatHint::Guard && InputTags.HasTagExact(knightGameplayTags::InputTag_Guard)) ||
		(CombatHint == EKnightCombatHint::Roll && InputTags.HasTagExact(knightGameplayTags::InputTag_Boost))))
	{
		SetHint(EKnightCombatHint::None);
	}
}

void AKnightTutorialGameMode::StartPractice()
{
	auto* PC = GetWorld()->GetFirstPlayerController();
	APawn* Player = PC ? PC->GetPawn() : nullptr;
	if (!Player || !IsValid(Trainer) || Lesson != EKnightLesson::Tunnel || bRestarting) return;

	// Post process volumes use their owner's visibility. GameMode is hidden in game;
	// the visible practice pawn owns this transient, world-only colour grade.
	GuideGrading = NewObject<UPostProcessComponent>(Player, TEXT("TutorialGuideGrading"));
	GuideGrading->bUnbound = true;
	GuideGrading->Priority = 1000.f;
	GuideGrading->BlendWeight = 0.f;
	// Desaturate the composited scene after the arena's colour grading. UMG is drawn later.
	if (UMaterialInstanceDynamic* Grade = UMaterialInstanceDynamic::Create(GuideMaterial, GuideGrading))
	{
		Grade->SetScalarParameterValue(TEXT("Amount"), 1.f);
		GuideGrading->Settings.WeightedBlendables.Array.Emplace(1.f, Grade);
	}
	GuideGrading->RegisterComponent();
	Lesson = EKnightLesson::Battle;
	if (auto* State = GetGameState<AknightRaidGameState>()) State->SetRaidPhase(EknightRaidPhase::Combat);
	auto* ASC = Monster->GetAbilitySystemComponent();
	const float MaxHealth = ASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute());
	ASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetHealthAttribute(), FMath::Max(1.f, MaxHealth * FreeCombatHealthFraction));
	Trainer->BeginFreePractice(true);
	// 남은 수업이 있는 동안 탈진하지 않게 하고, 가드 수업 전에는 가드 표식(GuardSwing)이 있는 공격만 고르게 한다.
	PracticeStartedAt = GetWorld()->GetTimeSeconds();
	GuardLessonCombatSeconds = 0.f;
	Trainer->SetHealthFloor(MaxHealth * LessonHealthFloorFraction);
	FGameplayTagContainer GuardLessonAttacks;
	for (const TCHAR* Name : { TEXT("State.Monster.Tutorial.Allow.Attack1"), TEXT("State.Monster.Tutorial.Allow.Attack2"), TEXT("State.Monster.Tutorial.Allow.Attack5") })
	{
		if (const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(Name, false); Tag.IsValid()) GuardLessonAttacks.AddTag(Tag);
	}
	if (!GuardLessonAttacks.IsEmpty()) Trainer->SetAllowedAttacks(GuardLessonAttacks);
	PracticePlayerASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player);
	if (PracticePlayerASC.IsValid())
		PracticePlayerASC->AbilityCommittedCallbacks.AddUObject(this, &ThisClass::OnPlayerAbilityCommitted);
	SetHint(EKnightCombatHint::Attack);
	if (auto* Audio = GetGameInstance()->GetSubsystem<UknightAudioSubsystem>())
	{
		Audio->PlayMusic(CombatMusic, 1.8f);
	}
	StartApproach(*Player);
}

bool AKnightTutorialGameMode::HasPracticeFeedback() const
{
	return !bRestarting && !IsPracticeInputBlocked();
}

void AKnightTutorialGameMode::UpdateArenaGates(const APawn& Player)
{
	if (bArenaGatesClosed) return;
	const auto* Entry = ArenaGates[0].Get();
	const auto* Character = Cast<ACharacter>(&Player);
	if (!Entry || !Character) return;
	const auto* Capsule = Character->GetCapsuleComponent();
	const FVector Inward = Entry->GetForwardVector();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float CylinderHalfLength = Capsule->GetScaledCapsuleHalfHeight() - Radius;
	const double CapsuleDepth = Radius + CylinderHalfLength * FMath::Abs(FVector::DotProduct(Inward, Capsule->GetUpVector()));
	const FTransform& EntryTransform = Entry->GetComponentTransform();
	const FVector Extent = Entry->GetScaledBoxExtent();
	const FVector Current = EntryTransform.InverseTransformPositionNoScale(Capsule->GetComponentLocation());
	const double InnerFace = Extent.X + CapsuleDepth + 2.0;
	if (Current.X <= InnerFace)
	{
		bPlayerClearedEntry = false;
	}
	else if (PreviousEntrySample.IsSet() && PreviousEntrySample->X <= InnerFace)
	{
		// Use the swept crossing, so a fast roll or a long frame cannot skip the doorway.
		const FVector Previous = PreviousEntrySample.GetValue();
		const double Alpha = (InnerFace - Previous.X) / (Current.X - Previous.X);
		const FVector Crossing = FMath::Lerp(Previous, Current, Alpha);
		bPlayerClearedEntry = FMath::Abs(Crossing.Y) <= Extent.Y && FMath::Abs(Crossing.Z) <= Extent.Z;
	}
	PreviousEntrySample = Current;
	// The entry can be crossed before the exit trigger starts its cut, or after controls return.
	if (!bPlayerClearedEntry || !Entrance->HasPlayed()) return;
	for (const auto& Gate : ArenaGates)
	{
		if (Gate.IsValid()) Gate->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	}
	bArenaGatesClosed = true;
	UE_LOG(Logknight, Log, TEXT("Tutorial arena gates closed. Capsule clearance at entry: %.1f cm"), Current.X - Extent.X - CapsuleDepth);
}

void AKnightTutorialGameMode::OpenArenaGates()
{
	if (!bArenaGatesClosed) return;
	for (const auto& Gate : ArenaGates)
	{
		if (Gate.IsValid()) Gate->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	bArenaGatesClosed = false;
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
	if (!Player || !IsValid(Trainer) || !IsValid(Monster))
	{
		ResetHint();
		return;
	}
	if (auto* State = GetGameState<AknightRaidGameState>(); State && State->GetRaidPhase() == EknightRaidPhase::Deploy)
	{
		const auto* Loading = GetGameInstance()->GetSubsystem<ULoadingScreenManager>();
		if (Loading && Loading->GetLoadingScreenDisplayStatus()) return;
		State->StartRaidClock();
		State->SetRaidPhase(EknightRaidPhase::Explore);
	}

	UpdateArenaGates(*Player);
	if (Lesson == EKnightLesson::Battle)
	{
		TickHint(GetWorld()->GetTime().GetDeltaRealTimeSeconds());
		if (Trainer->IsExhaustedForFinish())
		{
			if (CombatHint != EKnightCombatHint::None && CombatHint != EKnightCombatHint::WeaponSkill) ResetHint();
			StopApproach();
			const auto* ASC = Monster->GetAbilitySystemComponent();
			if (!bWeaponGuideShown && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Exhausted) &&
				ASC->GetCurrentMontageSectionName() == TEXT("Loop"))
			{
				bWeaponGuideShown = true;
				if (auto* Skill = UknightGameplayAbility_WeaponSkill::GetCurrentSkill(PracticePlayerASC.Get()))
					Skill->ResetEquippedWeaponCooldown();
				SetHint(EKnightCombatHint::WeaponSkill);
				PresentWeaponSkillGuide(nullptr);
			}
			return;
		}
		UpdateLessonGate(*Player);
		if (FirstRageLeap.IsValid()) UpdateFirstRageLeap(*Player);
		if (!bGroggyGuideShown && !Monster->IsDead())
		{
			// The state begins before the fall and lasts through get-up. Only its down loop is an attack window.
			static const FName DownPose(TEXT("Loop"));
			constexpr float MinAttackWindowSeconds = 0.75f;
			const auto* Reaction = Cast<UknightGameplayAbility_MonsterReaction>(Monster->GetAbilitySystemComponent()->GetAnimatingAbility());
			if (Reaction && Reaction->GetKnockdownPoseTimeRemaining(DownPose) >= MinAttackWindowSeconds)
			{
				bGroggyGuideShown = true;
				SetHint(EKnightCombatHint::Groggy);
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

	if (!Entrance->HasPlayed() && IsValid(Exit) && Exit->IsOverlappingActor(Player) && PC->IsLocalPlayerController())
	{
		FlushPracticeInput(*PC);
		if (Entrance->Start(*PC, *Monster, Exit))
		{
			OnEntranceChanged.Broadcast(true);
			OnHintChanged.Broadcast();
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
	ResetHint();
	StopApproach();
	auto* State = GetGameState<AknightRaidGameState>();
	if (!ensure(State)) return;
	State->StopRaidClock();
	if (auto* PC = GetWorld()->GetFirstPlayerController())
	{
		FlushPracticeInput(*PC);
		// The monster has already launched its own GAS death montage on this lethal hit.
		auto* Presentation = NewObject<UknightRaidFinishPresentation>(this);
		if (Presentation->Start(*Monster, *PC, *State, FinishSettings, /*bFindClearShotAngles=*/true, UKnightTutorialEntrance::TrainerHeadBone))
		{
			FinishPresentation = Presentation;
		}
	}
}

void AKnightTutorialGameMode::MarkResultReady()
{
	Lesson = EKnightLesson::Saving;
	OpenArenaGates();
	ResetHint();
	SetActorTickEnabled(false);
	// The public completion endpoint can also be called by a level event before the kill.
	if (IsValid(Monster) && !Monster->IsDead())
	{
		StopApproach();
		Trainer->SetAIEnabled(false);
		if (IsTutorialEntrancePlaying()) OnEntranceChanged.Broadcast(false);
		Entrance->Abort();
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
	OpenArenaGates();
	StopApproach();
	if (IsTutorialEntrancePlaying()) OnEntranceChanged.Broadcast(false);
	Entrance->Abort();
	ResetHint();
	if (Trainer) Trainer->SetAIEnabled(false);
	if (auto* Audio = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightAudioSubsystem>() : nullptr)
	{
		Audio->SetMusicVolume(0.5f, 0.5f);
	}
	// 죽은 순간에서 멈추고 패배 창의 선택을 기다린다. 창을 열 HUD가 없으면(서버 단독 등) 예전처럼 바로 다시 시작한다.
	bDefeatPending = true;
	OnPlayerDefeated.Broadcast();
	if (!OnPlayerDefeated.IsBound())
	{
		bDefeatPending = false;
		ScheduleRestart(2.f);
		return;
	}
	if (auto* PC = Cast<APlayerController>(PlayerController ? PlayerController : GetWorld()->GetFirstPlayerController()))
		bOwnsDefeatPause = SetPause(PC, FCanUnpause::CreateUObject(this, &ThisClass::RetainDefeatPause));
}

void AKnightTutorialGameMode::ReleaseDefeatPause()
{
	bDefeatPending = false;
	if (bOwnsDefeatPause)
	{
		bOwnsDefeatPause = false;
		ForceClearUnpauseDelegates(this);
	}
}

void AKnightTutorialGameMode::RestartAfterDefeat()
{
	if (!bDefeatPending) return;
	ReleaseDefeatPause();
	ScheduleRestart(0.f);
}

bool AKnightTutorialGameMode::ReturnToLobbyAfterDefeat()
{
	if (!bDefeatPending) return false;
	auto* Flow = GetGameInstance()->GetSubsystem<UKnightGameFlowSubsystem>();
	ReleaseDefeatPause();
	const bool bTravel = Flow && Flow->RequestOpenMainMenu();
	UE_LOG(Logknight, Log, TEXT("Tutorial defeat: return to lobby requested (accepted=%d, paused=%d)."), bTravel, GetWorld()->IsPaused());
	if (bTravel) return true;
	UE_LOG(Logknight, Warning, TEXT("Tutorial defeat: return to lobby was rejected; keeping the defeat screen."));
	bDefeatPending = true;
	if (auto* PC = GetWorld()->GetFirstPlayerController())
		bOwnsDefeatPause = SetPause(PC, FCanUnpause::CreateUObject(this, &ThisClass::RetainDefeatPause));
	return false;
}

void AKnightTutorialGameMode::ScheduleRestart(float Delay)
{
	GetWorldTimerManager().SetTimer(RestartTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		const auto* Flow = GetGameInstance()->GetSubsystem<UKnightGameFlowSubsystem>();
		if (!Flow->IsTravelPending() && !Flow->IsTutorialOutcomePending())
		{
			GetWorldTimerManager().ClearTimer(RestartTimer);
			UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this)));
		}
	}), 0.5f, true, FMath::Max(Delay, KINDA_SMALL_NUMBER));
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
		Trainer->OnPausePoint.RemoveDynamic(this, &ThisClass::HandleAttackPoint);
		Trainer->OnAttackStarted.RemoveDynamic(this, &ThisClass::HandlePracticeAttack);
		Trainer->OnRageStart.RemoveDynamic(this, &ThisClass::HandleRage);
		Trainer->OnAttackEnded.RemoveDynamic(this, &ThisClass::HandleAttackEnded);
		Trainer->OnDied.RemoveDynamic(this, &ThisClass::OnDied);
	}
	ReleaseDefeatPause();
	Entrance->OnFinished.RemoveAll(this);
	Entrance->Abort();
	StopApproach();
	ResetHint();
	if (IsValid(GuideGrading)) GuideGrading->DestroyComponent();
	if (PracticePlayerASC.IsValid()) PracticePlayerASC->AbilityCommittedCallbacks.RemoveAll(this);
	Super::EndPlay(Reason);
}
