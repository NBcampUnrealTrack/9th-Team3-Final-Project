#include "Combat/knightFinalUltimateExecutionComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "Animation/AnimMontage.h"
#include "Camera/knightPlayerCameraManager.h"
#include "Combat/knightHitStopComponent.h"
#include "Combat/knightFinalUltimateInteractPoint.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Interfaces/InteractableInterface.h"
#include "NiagaraSystem.h"
#include "Raid/knightRaidGameState.h"
#include "System/knightGameplayTags.h"
#include "TimerManager.h"
#include "knight.h"

#define LOCTEXT_NAMESPACE "knightFinalUltimateExecution"

namespace
{
	// 최후 궁극기 처형·노심 찌르기 상호작용 디버그 표시.
	TAutoConsoleVariable<int32> CVarDebugFinalExecution(TEXT("knight.Combat.DebugFinalExecution"), 0,
		TEXT("1 = 최후 궁극기 처형·찌르기 상호작용 상태(모드, 거리, 가능 여부, 연출 남은 시간)를 화면과 구로 표시, 0 = 끔."),
		ECVF_Cheat);

	FknightFinalUltimateShot MakeDefaultShot(float Yaw, float DistanceScale, float HeightScale, float AimHeightScale, float FieldOfView,
		float FollowTime, float BlendIn, float BlendOut)
	{
		FknightFinalUltimateShot Shot;
		Shot.Yaw = Yaw;
		Shot.DistanceScale = DistanceScale;
		Shot.HeightScale = HeightScale;
		Shot.AimHeightScale = AimHeightScale;
		Shot.FieldOfView = FieldOfView;
		Shot.FollowTime = FollowTime;
		Shot.BlendIn = BlendIn;
		Shot.BlendOut = BlendOut;
		Shot.bBlockInput = true;
		return Shot;
	}
}

UknightFinalUltimateExecutionComponent::UknightFinalUltimateExecutionComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	CoreStabPrompt = LOCTEXT("CoreStabPrompt", "노심 찌르기");
	ExecutionPrompt = LOCTEXT("ExecutionPrompt", "처형");

	// 옆에서 보스와 나이트를 함께 잡는 1초 노심 찌르기 컷, 2초 처형 기본 컷(BP_Knight → FinalUltimateExecution에서 조절).
	CoreStabShot = MakeDefaultShot(70.f, 2.3f, 0.25f, 0.1f, 62.f, 0.25f, 0.18f, 0.35f);
	ExecutionShot = MakeDefaultShot(-55.f, 2.0f, 0.25f, 0.1f, 54.f, 0.35f, 0.25f, 0.4f);
}

void UknightFinalUltimateExecutionComponent::BeginPlay()
{
	Super::BeginPlay();
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	for (TActorIterator<AknightMonsterCharacterBase> It(World); It; ++It)
	{
		BindMonster(*It);
	}
	ActorSpawnedHandle = World->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateUObject(this, &ThisClass::HandleActorSpawned));
}

void UknightFinalUltimateExecutionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	CancelSequence(TEXT("end play"));
	DeactivatePoint();
	UnbindCoreOverload();

	UWorld* const World = GetWorld();
	if (World)
	{
		World->GetTimerManager().ClearTimer(InvulnerableGraceTimer);
		if (ActorSpawnedHandle.IsValid())
		{
			World->RemoveOnActorSpawnedHandler(ActorSpawnedHandle);
			ActorSpawnedHandle.Reset();
		}
	}
	ClearPlayerProtection();

	if (InteractPoint)
	{
		if (World && !World->bIsTearingDown && !InteractPoint->IsActorBeingDestroyed())
		{
			InteractPoint->Destroy();
		}
		InteractPoint = nullptr;
	}

	for (const TWeakObjectPtr<AknightMonsterCharacterBase>& Monster : BoundMonsters)
	{
		if (Monster.IsValid())
		{
			Monster->OnFinalUltimateChanged.RemoveDynamic(this, &ThisClass::HandleFinalUltimateChanged);
		}
	}
	BoundMonsters.Reset();

	Super::EndPlay(EndPlayReason);
}

void UknightFinalUltimateExecutionComponent::HandleActorSpawned(AActor* Actor)
{
	BindMonster(Cast<AknightMonsterCharacterBase>(Actor));
}

void UknightFinalUltimateExecutionComponent::BindMonster(AknightMonsterCharacterBase* Monster)
{
	if (!Monster || BoundMonsters.Contains(Monster))
	{
		return;
	}
	Monster->OnFinalUltimateChanged.AddUniqueDynamic(this, &ThisClass::HandleFinalUltimateChanged);
	BoundMonsters.Add(Monster);
}

void UknightFinalUltimateExecutionComponent::BindCoreOverload(AknightMonsterCharacterBase& Monster)
{
	UnbindCoreOverload();
	UAbilitySystemComponent* const ASC = Monster.GetAbilitySystemComponent();
	if (!ASC)
	{
		return;
	}
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		if (UknightGameplayAbility_JanyeolCoreOverload* const CoreOverload = Cast<UknightGameplayAbility_JanyeolCoreOverload>(Spec.GetPrimaryInstance()))
		{
			CoreOverload->OnStageChanged.AddUniqueDynamic(this, &ThisClass::HandleCoreOverloadStage);
			CoreOverloadAbility = CoreOverload;
			PointBoss = &Monster;
			UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: bound Janyeol CoreOverload on %s"), *Monster.GetName());
			return;
		}
	}
}

void UknightFinalUltimateExecutionComponent::UnbindCoreOverload()
{
	if (UknightGameplayAbility_JanyeolCoreOverload* const CoreOverload = CoreOverloadAbility.Get())
	{
		CoreOverload->OnStageChanged.RemoveDynamic(this, &ThisClass::HandleCoreOverloadStage);
	}
	CoreOverloadAbility.Reset();
}

void UknightFinalUltimateExecutionComponent::HandleFinalUltimateChanged(AknightMonsterCharacterBase* Monster, EknightFinalUltimatePhase Phase,
	int32 Round)
{
	if (!Monster)
	{
		return;
	}
	switch (Phase)
	{
	case EknightFinalUltimatePhase::Active:
		if (Round == 0)
		{
			BindCoreOverload(*Monster);
		}
		break;
	case EknightFinalUltimatePhase::ExecutionReady:
	{
		// 쓰러짐 상태: 보스 반지름 + 여유 거리 안에서 F로 처형할 수 있게 상호작용 지점을 띄운다.
		const float Reach = GetExecutionReach(*Monster);
		const float SphereRadius = FMath::Max(150.f, Reach - 200.f);
		ActivatePoint(*Monster, EknightFinalUltimateInteractMode::Execution, ExecutionPrompt, SphereRadius, ExecutionMarkerEffect);
		UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: execution point ready on %s (reach %.0fcm)"), *Monster->GetName(), Reach);
		break;
	}
	case EknightFinalUltimatePhase::Executing:
		if (PointBoss.Get() == Monster)
		{
			DeactivatePoint();
		}
		break;
	case EknightFinalUltimatePhase::Finished:
		if (PointBoss.Get() == Monster)
		{
			DeactivatePoint();
			UnbindCoreOverload();
		}
		if (SequenceBoss.Get() == Monster && SequenceMode != EknightFinalUltimateInteractMode::None)
		{
			CancelSequence(TEXT("boss finished"));
		}
		break;
	default:
		break;
	}
}

void UknightFinalUltimateExecutionComponent::HandleCoreOverloadStage(EknightCoreOverloadStage Stage, int32 Round, int32 Ring)
{
	AknightMonsterCharacterBase* const Monster = PointBoss.Get();
	if (!Monster)
	{
		return;
	}
	if (Stage == EknightCoreOverloadStage::CoreExposed)
	{
		const FText& Prompt = Round >= 3 ? ExecutionPrompt : CoreStabPrompt;
		ActivatePoint(*Monster, EknightFinalUltimateInteractMode::CoreStab, Prompt, CoreStabSphereRadius, CoreStabMarkerEffect);
		UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: core stab point ready on %s (round %d)"), *Monster->GetName(), Round);
	}
	else if (InteractMode == EknightFinalUltimateInteractMode::CoreStab)
	{
		DeactivatePoint();
	}
}

void UknightFinalUltimateExecutionComponent::ActivatePoint(AknightMonsterCharacterBase& Monster, EknightFinalUltimateInteractMode Mode,
	const FText& Prompt, float SphereRadius, UNiagaraSystem* MarkerEffect)
{
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	if (!InteractPoint)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.ObjectFlags |= RF_Transient;
		InteractPoint = World->SpawnActor<AknightFinalUltimateInteractPoint>(GetBossGroundPoint(Monster), FRotator::ZeroRotator, Params);
		if (!InteractPoint)
		{
			return;
		}
	}
	PointBoss = &Monster;
	InteractMode = Mode;
	InteractPoint->Configure(this, SphereRadius, Prompt, MarkerEffect, MarkerEffectScale);
	UpdatePointLocation();
	InteractPoint->SetPointActive(true);
	UpdateTickEnabled();
}

void UknightFinalUltimateExecutionComponent::DeactivatePoint()
{
	if (InteractPoint)
	{
		InteractPoint->SetPointActive(false);
	}
	InteractMode = EknightFinalUltimateInteractMode::None;
	NotifyInteractState(false, EknightFinalUltimateInteractMode::None, FText::GetEmpty());
	UpdateTickEnabled();
}

void UknightFinalUltimateExecutionComponent::UpdatePointLocation()
{
	if (InteractPoint && PointBoss.IsValid())
	{
		InteractPoint->SetActorLocation(GetBossGroundPoint(*PointBoss));
	}
}

bool UknightFinalUltimateExecutionComponent::CanInteractPoint(AActor* Interactor) const
{
	if (SequenceMode != EknightFinalUltimateInteractMode::None || InteractMode == EknightFinalUltimateInteractMode::None)
	{
		return false;
	}
	APawn* const Player = Cast<APawn>(Interactor);
	AknightMonsterCharacterBase* const Monster = PointBoss.Get();
	if (!Player || Player != GetOwner() || !Monster || Monster->IsDead())
	{
		return false;
	}
	if (InteractMode == EknightFinalUltimateInteractMode::CoreStab)
	{
		const UknightGameplayAbility_JanyeolCoreOverload* const CoreOverload = CoreOverloadAbility.Get();
		return CoreOverload && CoreOverload->CanStabCore(Player, CoreOverload->Round);
	}
	if (InteractMode == EknightFinalUltimateInteractMode::Execution)
	{
		if (Monster->GetFinalUltimatePhase() != EknightFinalUltimatePhase::ExecutionReady)
		{
			return false;
		}
		const float Reach = GetExecutionReach(*Monster);
		const float DistSq2D = FVector::DistSquared2D(Player->GetActorLocation(), Monster->GetActorLocation());
		const float MaxDeltaZ = Monster->GetSimpleCollisionHalfHeight() + Player->GetSimpleCollisionHalfHeight() + 120.f;
		return DistSq2D <= FMath::Square(Reach)
			&& FMath::Abs(Player->GetActorLocation().Z - Monster->GetActorLocation().Z) <= MaxDeltaZ;
	}
	return false;
}

void UknightFinalUltimateExecutionComponent::HandlePointInteract(AActor* Interactor)
{
	if (!CanInteractPoint(Interactor))
	{
		return;
	}
	APawn* const Player = Cast<APawn>(Interactor);
	AknightMonsterCharacterBase* const Monster = PointBoss.Get();
	if (!Player || !Monster)
	{
		return;
	}

	if (InteractMode == EknightFinalUltimateInteractMode::CoreStab)
	{
		UknightGameplayAbility_JanyeolCoreOverload* const CoreOverload = CoreOverloadAbility.Get();
		if (!CoreOverload)
		{
			return;
		}
		const int32 Round = CoreOverload->Round;
		DeactivatePoint();
		if (Round >= 3)
		{
			// 잔열 3회차 찌르기는 곧바로 처형 진입. ConfirmCoreStab(3)이 FinishFinalUltimate → BeginFinalExecution까지 진행한다.
			if (CoreOverload->ConfirmCoreStab(Player, Round))
			{
				UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: Janyeol round 3 core stab -> execution"));
				StartExecutionSequence(*Monster, *Player);
			}
			else
			{
				UE_LOG(LogknightCombat, Warning, TEXT("final ultimate execution: ConfirmCoreStab failed on round %d"), Round);
			}
			return;
		}
		StartCoreStabSequence(*Monster, *Player, Round);
		return;
	}

	if (InteractMode == EknightFinalUltimateInteractMode::Execution)
	{
		DeactivatePoint();
		if (!Monster->BeginFinalExecution())
		{
			UE_LOG(LogknightCombat, Warning, TEXT("final ultimate execution: BeginFinalExecution failed on %s"), *Monster->GetName());
			return;
		}
		StartExecutionSequence(*Monster, *Player);
	}
}

void UknightFinalUltimateExecutionComponent::StartCoreStabSequence(AknightMonsterCharacterBase& Monster, APawn& Player, int32 Round)
{
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	World->GetTimerManager().ClearTimer(InvulnerableGraceTimer);
	SequenceBoss = &Monster;
	SequencePlayer = &Player;
	SequenceMode = EknightFinalUltimateInteractMode::CoreStab;
	SequenceStabRound = Round;
	SequenceEndTime = World->GetTimeSeconds() + CoreStabDuration;

	if (ACharacter* const Character = Cast<ACharacter>(&Player))
	{
		if (UCharacterMovementComponent* const Movement = Character->GetCharacterMovement())
		{
			Movement->StopMovementImmediately();
		}
	}
	FaceBoss(Player, Monster);
	ApplyPlayerProtection(true, true);
	PlayMontageSafe(Player, CoreStabMontage, CoreStabMontagePlayRate);

	if (UknightFinalUltimateCameraComponent* const UltimateCamera = GetUltimateCamera())
	{
		UltimateCamera->PlayExternalShot(&Monster, CoreStabShot, CoreStabDuration, TEXT("CoreStab"));
	}

	const float ImpactDelay = FMath::Clamp(CoreStabImpactDelay, 0.f, FMath::Max(0.f, CoreStabDuration - 0.05f));
	if (ImpactDelay > 0.f && (CoreStabHitStop > 0.f || CoreStabShake > 0.f))
	{
		World->GetTimerManager().SetTimer(ImpactTimer, this, &ThisClass::HandleSequenceImpact, ImpactDelay, false);
	}
	World->GetTimerManager().SetTimer(SequenceTimer, this, &ThisClass::FinishCoreStabSequence, CoreStabDuration, false);
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: core stab start on %s (round %d, %.2fs)"), *Monster.GetName(), Round, CoreStabDuration);
	UpdateTickEnabled();
}

void UknightFinalUltimateExecutionComponent::StartExecutionSequence(AknightMonsterCharacterBase& Monster, APawn& Player)
{
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	World->GetTimerManager().ClearTimer(InvulnerableGraceTimer);
	SequenceBoss = &Monster;
	SequencePlayer = &Player;
	SequenceMode = EknightFinalUltimateInteractMode::Execution;
	SequenceStabRound = 0;
	SequenceEndTime = World->GetTimeSeconds() + ExecutionDuration;

	if (ACharacter* const Character = Cast<ACharacter>(&Player))
	{
		if (UCharacterMovementComponent* const Movement = Character->GetCharacterMovement())
		{
			Movement->StopMovementImmediately();
		}
	}
	FaceBoss(Player, Monster);
	ApplyPlayerProtection(true, true);
	PlayMontageSafe(Player, ExecutionMontage, ExecutionMontagePlayRate);

	if (UknightFinalUltimateCameraComponent* const UltimateCamera = GetUltimateCamera())
	{
		UltimateCamera->PlayExternalShot(&Monster, ExecutionShot, ExecutionDuration, TEXT("Execution"));
	}

	const float ImpactDelay = FMath::Clamp(ExecutionImpactDelay, 0.f, FMath::Max(0.f, ExecutionDuration - 0.05f));
	if (ImpactDelay > 0.f && (ExecutionHitStop > 0.f || ExecutionShake > 0.f))
	{
		World->GetTimerManager().SetTimer(ImpactTimer, this, &ThisClass::HandleSequenceImpact, ImpactDelay, false);
	}
	World->GetTimerManager().SetTimer(SequenceTimer, this, &ThisClass::FinishExecutionSequence, ExecutionDuration, false);
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: execution start on %s (%.2fs)"), *Monster.GetName(), ExecutionDuration);
	UpdateTickEnabled();
}

void UknightFinalUltimateExecutionComponent::HandleSequenceImpact()
{
	if (SequenceMode == EknightFinalUltimateInteractMode::None)
	{
		return;
	}
	APawn* const Player = SequencePlayer.Get();
	AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	const bool bCoreStab = SequenceMode == EknightFinalUltimateInteractMode::CoreStab;
	const float HitStop = bCoreStab ? CoreStabHitStop : ExecutionHitStop;
	const float Shake = bCoreStab ? CoreStabShake : ExecutionShake;

	if (HitStop > 0.f)
	{
		for (AActor* const Actor : { static_cast<AActor*>(Player), static_cast<AActor*>(Monster) })
		{
			if (UknightHitStopComponent* const HitStopComp = Actor ? Actor->FindComponentByClass<UknightHitStopComponent>() : nullptr)
			{
				HitStopComp->ApplyHitStop(HitStop);
			}
		}
	}
	if (Shake > 0.f && Player)
	{
		if (APlayerController* const PC = Cast<APlayerController>(Player->GetController()))
		{
			if (AknightPlayerCameraManager* const CameraManager = Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager))
			{
				CameraManager->PlayHeavyImpactShake(Shake);
			}
		}
	}
}

void UknightFinalUltimateExecutionComponent::FinishCoreStabSequence()
{
	if (SequenceMode != EknightFinalUltimateInteractMode::CoreStab)
	{
		return;
	}
	AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	APawn* const Player = SequencePlayer.Get();
	UknightGameplayAbility_JanyeolCoreOverload* const CoreOverload = CoreOverloadAbility.Get();
	const int32 Round = SequenceStabRound;

	SequenceMode = EknightFinalUltimateInteractMode::None;
	SequenceBoss.Reset();
	SequencePlayer.Reset();
	SequenceStabRound = 0;

	if (UknightFinalUltimateCameraComponent* const UltimateCamera = GetUltimateCamera())
	{
		UltimateCamera->StopExternalShot(CoreStabShot.BlendOut);
	}

	// 1초 컷 도중 보스 몸 밀어내기(PushOut)로 CoreReach(550cm) 밖으로 밀렸으면 찌르기 거리 안으로 붙인 뒤 확정한다.
	if (Monster && Player)
	{
		FVector Offset = Player->GetActorLocation() - Monster->GetActorLocation();
		Offset.Z = 0.f;
		if (Offset.Size() > 500.f)
		{
			const FVector Dir = Offset.GetSafeNormal2D();
			const FVector BossLoc = Monster->GetActorLocation();
			const float Z = BossLoc.Z - Monster->GetSimpleCollisionHalfHeight() + Player->GetSimpleCollisionHalfHeight() + 5.f;
			Player->SetActorLocation(FVector(BossLoc.X + Dir.X * 480.f, BossLoc.Y + Dir.Y * 480.f, Z), false, nullptr, ETeleportType::TeleportPhysics);
		}
	}

	// 입력 잠금은 바로 풀고, 무적은 밀려남 초반 여유 시간 뒤 해제한다.
	ApplyPlayerProtection(true, false);
	if (UWorld* const World = GetWorld(); World && CoreStabInvulnerableGrace > 0.f)
	{
		World->GetTimerManager().SetTimer(InvulnerableGraceTimer, this, &ThisClass::ClearInvulnerableLater, CoreStabInvulnerableGrace, false);
	}
	else
	{
		ClearInvulnerableLater();
	}

	const bool bConfirmed = CoreOverload && Player && CoreOverload->ConfirmCoreStab(Player, Round);
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: core stab confirmed (round %d, ok=%d)"), Round, bConfirmed ? 1 : 0);
	// 만약 확정이 실패했는데 노심이 아직 열려 있으면 상호작용 지점을 다시 켜 막히지 않게 한다.
	if (!bConfirmed && Monster && CoreOverload && CoreOverload->Stage == EknightCoreOverloadStage::CoreExposed)
	{
		const FText& Prompt = CoreOverload->Round >= 3 ? ExecutionPrompt : CoreStabPrompt;
		ActivatePoint(*Monster, EknightFinalUltimateInteractMode::CoreStab, Prompt, CoreStabSphereRadius, CoreStabMarkerEffect);
	}
	UpdateTickEnabled();
}

void UknightFinalUltimateExecutionComponent::FinishExecutionSequence()
{
	if (SequenceMode != EknightFinalUltimateInteractMode::Execution)
	{
		return;
	}
	AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	APawn* const Player = SequencePlayer.Get();

	SequenceMode = EknightFinalUltimateInteractMode::None;
	SequenceBoss.Reset();
	SequencePlayer.Reset();

	// 먼저 CompleteFinalExecution을 불러 처치 연출이 시점을 이어받을 수 있게 한 뒤, 아직 우리 컷이면 플레이어 카메라로 돌려놓는다.
	const bool bCompleted = Monster && Player && Monster->CompleteFinalExecution(Player);
	if (UknightFinalUltimateCameraComponent* const UltimateCamera = GetUltimateCamera())
	{
		UltimateCamera->StopExternalShot(ExecutionShot.BlendOut);
	}
	ClearPlayerProtection();
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: execution completed on %s (ok=%d)"), *GetNameSafe(Monster), bCompleted ? 1 : 0);
	UpdateTickEnabled();
}

void UknightFinalUltimateExecutionComponent::CancelSequence(const TCHAR* Reason)
{
	UWorld* const World = GetWorld();
	if (World)
	{
		World->GetTimerManager().ClearTimer(ImpactTimer);
		World->GetTimerManager().ClearTimer(SequenceTimer);
	}
	if (SequenceMode == EknightFinalUltimateInteractMode::None)
	{
		return;
	}
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: sequence cancelled (%s)"), Reason);
	SequenceMode = EknightFinalUltimateInteractMode::None;
	SequenceBoss.Reset();
	SequencePlayer.Reset();
	SequenceStabRound = 0;

	if (UknightFinalUltimateCameraComponent* const UltimateCamera = GetUltimateCamera())
	{
		UltimateCamera->StopExternalShot(0.3f);
	}
	ClearPlayerProtection();
	UpdateTickEnabled();
}

void UknightFinalUltimateExecutionComponent::ApplyPlayerProtection(bool bInvulnerable, bool bBlockInput)
{
	UknightAbilitySystemComponent* const ASC = GetOwnerASC();
	if (!ASC)
	{
		return;
	}
	if (bInvulnerable != bInvulnerableApplied)
	{
		bInvulnerableApplied = bInvulnerable;
		if (bInvulnerable)
		{
			ASC->AddLooseGameplayTag(knightGameplayTags::State_Invulnerable);
		}
		else
		{
			ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Invulnerable);
		}
	}
	if (bBlockInput != bInputBlockedApplied)
	{
		bInputBlockedApplied = bBlockInput;
		if (bBlockInput)
		{
			ASC->ClearAbilityInput();
			ASC->AddLooseGameplayTag(knightGameplayTags::State_InputBlocked);
		}
		else
		{
			ASC->RemoveLooseGameplayTag(knightGameplayTags::State_InputBlocked);
		}
	}
}

void UknightFinalUltimateExecutionComponent::ClearPlayerProtection()
{
	ApplyPlayerProtection(false, false);
}

void UknightFinalUltimateExecutionComponent::ClearInvulnerableLater()
{
	ApplyPlayerProtection(false, bInputBlockedApplied);
}

void UknightFinalUltimateExecutionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	const AknightRaidGameState* const Raid = World->GetGameState<AknightRaidGameState>();
	const EknightRaidPhase RaidPhase = Raid ? Raid->GetRaidPhase() : EknightRaidPhase::None;
	const UknightAbilitySystemComponent* const OwnerASC = GetOwnerASC();
	const bool bPlayerDead = OwnerASC && OwnerASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead);

	if (bPlayerDead || RaidPhase == EknightRaidPhase::Failed || RaidPhase == EknightRaidPhase::Returning)
	{
		CancelSequence(bPlayerDead ? TEXT("player dead") : TEXT("raid ended"));
		DeactivatePoint();
		return;
	}

	if (InteractMode != EknightFinalUltimateInteractMode::None)
	{
		if (!PointBoss.IsValid() || PointBoss->IsDead())
		{
			DeactivatePoint();
		}
		else
		{
			UpdatePointLocation();
			const bool bAvailable = CanInteractPoint(GetOwner());
			const FText Prompt = InteractPoint ? IInteractableInterface::Execute_GetInteractionPrompt(InteractPoint) : FText::GetEmpty();
			NotifyInteractState(bAvailable, InteractMode, Prompt);
		}
	}
	if (SequenceMode != EknightFinalUltimateInteractMode::None)
	{
		if (!SequenceBoss.IsValid() || SequenceBoss->IsDead())
		{
			CancelSequence(TEXT("boss gone"));
		}
		else if (SequenceMode == EknightFinalUltimateInteractMode::CoreStab && SequencePlayer.IsValid())
		{
			// 찌르기 컷 동안 보스 밀어내기(PushOut)로 화면 밖·사거리 밖으로 밀리지 않게 유지한다.
			FVector Offset = SequencePlayer->GetActorLocation() - SequenceBoss->GetActorLocation();
			Offset.Z = 0.f;
			if (Offset.Size() > 500.f)
			{
				const FVector Dir = Offset.GetSafeNormal2D();
				const FVector BossLoc = SequenceBoss->GetActorLocation();
				const float Z = BossLoc.Z - SequenceBoss->GetSimpleCollisionHalfHeight() + SequencePlayer->GetSimpleCollisionHalfHeight() + 5.f;
				SequencePlayer->SetActorLocation(FVector(BossLoc.X + Dir.X * 480.f, BossLoc.Y + Dir.Y * 480.f, Z), false, nullptr,
					ETeleportType::TeleportPhysics);
			}
		}
	}
	DrawDebug();
	UpdateTickEnabled();
}

float UknightFinalUltimateExecutionComponent::GetExecutionReach(const AknightMonsterCharacterBase& Monster) const
{
	return FMath::Max(250.f, Monster.GetTargetRadius()) + ExecutionReachMargin;
}

FVector UknightFinalUltimateExecutionComponent::GetBossGroundPoint(const AknightMonsterCharacterBase& Monster) const
{
	FVector Location = Monster.GetActorLocation();
	Location.Z -= Monster.GetSimpleCollisionHalfHeight();
	Location.Z += PointHeightOffset;
	return Location;
}

void UknightFinalUltimateExecutionComponent::FaceBoss(APawn& Player, const AknightMonsterCharacterBase& Monster) const
{
	FVector ToBoss = Monster.GetActorLocation() - Player.GetActorLocation();
	ToBoss.Z = 0.f;
	if (!ToBoss.IsNearlyZero())
	{
		Player.SetActorRotation(FRotator(0.f, ToBoss.Rotation().Yaw, 0.f));
	}
}

void UknightFinalUltimateExecutionComponent::PlayMontageSafe(APawn& Player, UAnimMontage* Montage, float PlayRate) const
{
	if (!Montage)
	{
		return;
	}
	if (ACharacter* const Character = Cast<ACharacter>(&Player))
	{
		Character->PlayAnimMontage(Montage, PlayRate);
	}
}

UknightAbilitySystemComponent* UknightFinalUltimateExecutionComponent::GetOwnerASC() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<UknightAbilitySystemComponent>() : nullptr;
}

UknightFinalUltimateCameraComponent* UknightFinalUltimateExecutionComponent::GetUltimateCamera() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<UknightFinalUltimateCameraComponent>() : nullptr;
}

void UknightFinalUltimateExecutionComponent::NotifyInteractState(bool bAvailable, EknightFinalUltimateInteractMode Mode, const FText& Prompt)
{
	if (bLastPromptAvailable == bAvailable && LastPromptMode == Mode)
	{
		return;
	}
	bLastPromptAvailable = bAvailable;
	LastPromptMode = Mode;
	OnInteractStateChanged.Broadcast(bAvailable, Mode, bAvailable ? Prompt : FText::GetEmpty());
}

void UknightFinalUltimateExecutionComponent::UpdateTickEnabled()
{
	const bool bNeedTick = InteractMode != EknightFinalUltimateInteractMode::None
		|| SequenceMode != EknightFinalUltimateInteractMode::None;
	if (IsComponentTickEnabled() != bNeedTick)
	{
		SetComponentTickEnabled(bNeedTick);
	}
}

void UknightFinalUltimateExecutionComponent::DrawDebug() const
{
#if !UE_BUILD_SHIPPING
	if (CVarDebugFinalExecution.GetValueOnGameThread() == 0 || !GEngine || !GetWorld())
	{
		return;
	}
	const float SeqLeft = SequenceMode != EknightFinalUltimateInteractMode::None
		? FMath::Max(0.f, static_cast<float>(SequenceEndTime - GetWorld()->GetTimeSeconds())) : 0.f;
	const float Dist2D = PointBoss.IsValid() && GetOwner()
		? FVector::Dist2D(GetOwner()->GetActorLocation(), PointBoss->GetActorLocation()) : -1.f;
	const bool bCan = CanInteractPoint(GetOwner());
	GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()) + 9590, 0.f, bCan ? FColor::Green : FColor::Yellow,
		FString::Printf(TEXT("FinalUltimateExecution mode=%d seq=%d (%.2fs) | boss=%s dist2D=%.0f canInteract=%d | invuln=%d block=%d"),
			static_cast<int32>(InteractMode), static_cast<int32>(SequenceMode), SeqLeft, *GetNameSafe(PointBoss.Get()),
			Dist2D, bCan ? 1 : 0, bInvulnerableApplied ? 1 : 0, bInputBlockedApplied ? 1 : 0));
	if (InteractPoint && InteractPoint->IsPointActive())
	{
		const float Radius = InteractMode == EknightFinalUltimateInteractMode::CoreStab ? 550.f
			: (PointBoss.IsValid() ? GetExecutionReach(*PointBoss) : 300.f);
		DrawDebugCircle(GetWorld(), InteractPoint->GetActorLocation(), Radius, 32, bCan ? FColor::Green : FColor::Orange,
			false, 0.f, 0, 4.f, FVector::ForwardVector, FVector::RightVector, false);
	}
#endif
}

#undef LOCTEXT_NAMESPACE
