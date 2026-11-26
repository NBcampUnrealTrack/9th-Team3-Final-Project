#include "Combat/knightFinalUltimateExecutionComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_JanyeolCoreOverload.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_HeukgwanCrystalCollapse.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_JanhyangResonance.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "Animation/AnimMontage.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/knightPlayerCameraManager.h"
#include "Combat/knightHitStopComponent.h"
#include "Combat/knightTimeDilationSubsystem.h"
#include "Components/LineBatchComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidGameMode.h"
#include "Sound/SoundBase.h"
#include "System/knightGameplayTags.h"
#include "TimerManager.h"
#include "knight.h"

namespace
{
	FknightFinalUltimateShot MakeDefaultShot(float Yaw, float DistanceScale, float HeightScale, float AimHeightScale, float FieldOfView,
		float FollowTime, float BlendIn, float BlendOut, bool bAlignToPlayerAxis = false, float AimPlayerWeight = 0.f, float DriftIn = 0.f)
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
		Shot.bAlignToPlayerAxis = bAlignToPlayerAxis;
		Shot.AimPlayerWeight = AimPlayerWeight;
		Shot.DriftIn = DriftIn;
		return Shot;
	}

	FknightExecutionCut MakeCut(float StartTime, const FknightFinalUltimateShot& Shot)
	{
		FknightExecutionCut Cut;
		Cut.StartTime = StartTime;
		Cut.Shot = Shot;
		return Cut;
	}
}

UknightFinalUltimateExecutionComponent::UknightFinalUltimateExecutionComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	// 옆에서 보스와 나이트를 함께 잡는 1초 노심 찌르기 컷, 기본 처형 컷(BP_Knight → FinalUltimateExecution에서 조절).
	CoreStabShot = MakeDefaultShot(65.f, 2.0f, 0.2f, -0.05f, 60.f, 0.25f, 0.16f, 0.35f, true, 0.42f, 0.1f);
	ExecutionShot = MakeDefaultShot(-55.f, 1.9f, 0.2f, 0.f, 54.f, 0.35f, 0.22f, 0.4f, true, 0.4f, 0.1f);

	// 잔열 3회차 노심 꿰뚫기 처형 3컷: 측면 2샷 진입 → 반대편 로우 임팩트 클로즈업 → 식어가는 전신 와이드.
	JanyeolExecution.Duration = 2.4f;
	JanyeolExecution.ImpactDelay = 0.8f;
	JanyeolExecution.MontagePlayRate = 0.72f;
	JanyeolExecution.HitStop = 0.14f;
	JanyeolExecution.SlowMotionDilation = 0.35f;
	JanyeolExecution.SlowMotionSeconds = 0.45f;
	JanyeolExecution.ShakeIntensity = 1.0f;
	JanyeolExecution.FlashAlpha = 0.4f;
	JanyeolExecution.FlashDuration = 0.26f;
	JanyeolExecution.Cuts = {
		MakeCut(0.f, MakeDefaultShot(62.f, 1.7f, 0.15f, -0.1f, 54.f, 0.25f, 0.18f, 0.3f, true, 0.45f, 0.12f)),
		MakeCut(0.75f, MakeDefaultShot(-42.f, 1.25f, 0.05f, -0.1f, 46.f, 0.2f, 0.f, 0.3f, true, 0.55f, 0.15f)),
		MakeCut(1.55f, MakeDefaultShot(30.f, 2.3f, 0.35f, 0.05f, 60.f, 0.35f, 0.f, 0.4f, true, 0.2f, -0.08f))
	};

	// 잔향 처형 3컷: 수면 로우앵글 진입 → 반대편 임팩트 클로즈업 → 꺾인 날개·수면 하이 와이드.
	JanhyangExecution.Duration = 2.5f;
	JanhyangExecution.ImpactDelay = 0.7f;
	JanhyangExecution.MontagePlayRate = 0.65f;
	JanhyangExecution.HitStop = 0.14f;
	JanhyangExecution.SlowMotionDilation = 0.32f;
	JanhyangExecution.SlowMotionSeconds = 0.45f;
	JanhyangExecution.ShakeIntensity = 1.0f;
	JanhyangExecution.FlashAlpha = 0.4f;
	JanhyangExecution.FlashDuration = 0.26f;
	JanhyangExecution.Cuts = {
		MakeCut(0.f, MakeDefaultShot(-58.f, 1.5f, -0.05f, -0.1f, 52.f, 0.25f, 0.2f, 0.3f, true, 0.5f, 0.14f)),
		MakeCut(0.65f, MakeDefaultShot(48.f, 1.15f, 0.15f, -0.05f, 44.f, 0.2f, 0.f, 0.3f, true, 0.55f, 0.12f)),
		MakeCut(1.55f, MakeDefaultShot(-25.f, 2.1f, 0.65f, -0.15f, 58.f, 0.35f, 0.f, 0.4f, true, 0.25f, -0.06f))
	};

	// 흑관 처형 3컷: 쓰러진 거체의 날개·앞발 가림을 피하는 플레이어 축 3/4 진입 → 반대편 어깨선 임팩트 → 붕괴 전신 와이드.
	HeukgwanExecution.Duration = 2.6f;
	HeukgwanExecution.ImpactDelay = 0.93f;
	HeukgwanExecution.MontagePlayRate = 0.88f;
	HeukgwanExecution.HitStop = 0.16f;
	HeukgwanExecution.SlowMotionDilation = 0.3f;
	HeukgwanExecution.SlowMotionSeconds = 0.5f;
	HeukgwanExecution.ShakeIntensity = 1.2f;
	HeukgwanExecution.FlashAlpha = 0.42f;
	HeukgwanExecution.FlashDuration = 0.28f;
	HeukgwanExecution.Cuts = {
		MakeCut(0.f, MakeDefaultShot(30.f, 2.15f, -0.22f, -0.42f, 60.f, 0.25f, 0.22f, 0.3f, true, 0.4f, 0.1f)),
		MakeCut(0.88f, MakeDefaultShot(-22.f, 2.05f, -0.18f, -0.45f, 56.f, 0.2f, 0.f, 0.3f, true, 0.42f, 0.14f)),
		MakeCut(1.75f, MakeDefaultShot(22.f, 2.55f, 0.08f, -0.35f, 64.f, 0.35f, 0.f, 0.4f, true, 0.25f, -0.08f))
	};

	// 기본 처형 프로필(새 보스·예외 보스용 2컷).
	DefaultExecution.Duration = 2.2f;
	DefaultExecution.ImpactDelay = 0.85f;
	DefaultExecution.Cuts = {
		MakeCut(0.f, MakeDefaultShot(-55.f, 1.6f, 0.15f, 0.f, 54.f, 0.25f, 0.2f, 0.3f, true, 0.45f, 0.12f)),
		MakeCut(0.8f, MakeDefaultShot(45.f, 1.25f, 0.1f, 0.f, 46.f, 0.25f, 0.f, 0.4f, true, 0.5f, 0.1f))
	};
}

void UknightFinalUltimateExecutionComponent::BeginPlay()
{
	Super::BeginPlay();
	if (auto* Raid = GetWorld()->GetAuthGameMode<AknightRaidGameMode>())
	{
		Raid->OnUltimateInteractionRequested.AddUniqueDynamic(this, &ThisClass::HandleInteractionRequested);
		if (auto* State = GetWorld()->GetGameState<AknightRaidGameState>())
			State->OnRaidPhaseChanged.AddUniqueDynamic(this, &ThisClass::HandleRaidPhaseChanged);
		SetComponentTickEnabled(true);
	}
}

void UknightFinalUltimateExecutionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	CancelSequence(TEXT("end play"));
	HideRangeMarker();
	if (auto* World = GetWorld())
	{
		if (auto* Raid = World->GetAuthGameMode<AknightRaidGameMode>())
			Raid->OnUltimateInteractionRequested.RemoveDynamic(this, &ThisClass::HandleInteractionRequested);
		if (auto* State = World->GetGameState<AknightRaidGameState>())
			State->OnRaidPhaseChanged.RemoveDynamic(this, &ThisClass::HandleRaidPhaseChanged);
	}
	Super::EndPlay(EndPlayReason);
}

void UknightFinalUltimateExecutionComponent::HandleRaidPhaseChanged(EknightRaidPhase OldPhase, EknightRaidPhase NewPhase)
{
	if (NewPhase == EknightRaidPhase::Failed || NewPhase == EknightRaidPhase::Returning)
	{
		CancelSequence(TEXT("raid ended"));
		HideRangeMarker();
	}
}

void UknightFinalUltimateExecutionComponent::HandleInteractionRequested(AknightMonsterCharacterBase* Monster, int32 Round,
	EknightUltimateInteraction Interaction, FGuid RequestId)
{
	auto* Player = Cast<APawn>(GetOwner());
	if (!Player || !Player->IsLocallyControlled() || !Monster || !RequestId.IsValid() || IsSequenceActive()) return;

	HideRangeMarker();
	SequenceRequestId = RequestId;
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: approved request %s round=%d kind=%d"),
		*RequestId.ToString(), Round, static_cast<int32>(Interaction));
	if (Interaction == EknightUltimateInteraction::CoreStab)
		StartCoreStabSequence(*Monster, *Player, Round);
	else if (Interaction == EknightUltimateInteraction::Execution)
		StartExecutionSequence(*Monster, *Player);
}

void UknightFinalUltimateExecutionComponent::HideRangeMarker()
{
	if (!bRangeMarkerVisible) return;
	bRangeMarkerVisible = false;
	MarkerKind = EknightUltimateInteraction::None;
	if (RangeLines) RangeLines->Flush();
	if (RangeEffect) RangeEffect->DeactivateImmediate();
}

void UknightFinalUltimateExecutionComponent::UpdateRangeMarker(APawn* Player)
{
	auto* World = GetWorld();
	const auto* Raid = World->GetAuthGameMode<AknightRaidGameMode>();
	const auto* Monster = Raid ? Raid->GetUltimateBoss() : nullptr;
	const auto Kind = Monster ? Raid->GetAvailableUltimateInteraction(Player) : EknightUltimateInteraction::None;
	if (Kind == EknightUltimateInteraction::None)
	{
		HideRangeMarker();
		return;
	}

	const FVector Center = Monster->GetActorLocation() - FVector::UpVector * Monster->GetSimpleCollisionHalfHeight();
	const bool bNewMarker = Kind != MarkerKind;
	if (!bNewMarker && Center.Equals(MarkerCenter, 8.)) return;
	if (bNewMarker) HideRangeMarker();
	MarkerCenter = Center;
	MarkerKind = Kind;
	bRangeMarkerVisible = true;
	const float Radius = Raid->GetUltimateInteractionRadius(Kind);
	FCollisionQueryParams GroundQuery(SCENE_QUERY_STAT(KnightUltimateMarker), false, Monster);
	GroundQuery.AddIgnoredActor(Player);
	const FCollisionObjectQueryParams GroundObjects(ECC_WorldStatic);
	const auto TraceGround = [World, &GroundObjects, &GroundQuery](const FVector& Point, FVector& OutGround)
	{
		FHitResult Hit;
		if (!World->LineTraceSingleByObjectType(Hit, Point + FVector(0, 0, 300), Point - FVector(0, 0, 950),
			GroundObjects, GroundQuery)) return false;
		OutGround = Hit.ImpactPoint + FVector(0, 0, 4);
		return true;
	};

	if (auto* Effect = Kind == EknightUltimateInteraction::CoreStab ? CoreStabMarkerEffect.Get() : ExecutionMarkerEffect.Get())
	{
		if (!RangeEffect)
		{
			RangeEffect = NewObject<UNiagaraComponent>(GetOwner());
			RangeEffect->SetAutoActivate(false);
			RangeEffect->RegisterComponent();
		}
		FVector Ground = Center;
		TraceGround(Center, Ground);
		RangeEffect->SetWorldLocation(Ground);
		RangeEffect->SetWorldScale3D(FVector(MarkerEffectScale));
		if (bNewMarker)
		{
			RangeEffect->SetAsset(Effect);
			RangeEffect->SetVariableFloat(TEXT("User.Radius"), Radius);
			RangeEffect->Activate(true);
		}
		return;
	}

	if (!RangeLines)
	{
		RangeLines = NewObject<ULineBatchComponent>(GetOwner());
		RangeLines->RegisterComponent();
	}
	RangeLines->Flush();
	constexpr int32 Segments = 48;
	TArray<FBatchedLine, TInlineAllocator<Segments>> Lines;
	FVector Previous;
	bool bPreviousOnGround = false;
	for (int32 Index = 0; Index <= Segments; ++Index)
	{
		float Sin, Cos;
		FMath::SinCos(&Sin, &Cos, 2.f * PI * Index / Segments);
		FVector Contact;
		const bool bOnGround = TraceGround(Center + FVector(Cos * Radius, Sin * Radius, 0), Contact);
		if (bPreviousOnGround && bOnGround)
			Lines.Emplace(Previous, Contact, FLinearColor(.82f, .45f, .17f), -1.f, 3.f, SDPG_World);
		bPreviousOnGround = bOnGround;
		if (bOnGround) Previous = Contact;
	}
	RangeLines->DrawLines(Lines);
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
	SequenceMode = EknightUltimateInteraction::CoreStab;
	SequenceStabRound = Round;
	ActiveExecutionProfile = nullptr;
	ActiveExecutionProfileName = NAME_None;
	ActiveCutIndex = INDEX_NONE;
	SequenceStartTime = World->GetTimeSeconds();
	SequenceEndTime = SequenceStartTime + CoreStabDuration;

	if (ACharacter* const Character = Cast<ACharacter>(&Player))
	{
		if (UCharacterMovementComponent* const Movement = Character->GetCharacterMovement())
		{
			Movement->StopMovementImmediately();
		}
	}
	FaceBoss(Player, Monster);
	ApplyPlayerProtection(true, true);
	PlayMontageSafe(Player, SelectStanceMontage(Player, CoreStabMontage, CoreStabMontage1H), CoreStabMontagePlayRate);

	if (UknightFinalUltimateCameraComponent* const UltimateCamera = GetUltimateCamera())
	{
		// 슬로모션 중 카메라가 먼저 꺼지지 않게 여유 시간을 주고 FinishCoreStabSequence에서 정확히 종료한다.
		UltimateCamera->PlayExternalShot(&Monster, CoreStabShot, CoreStabDuration + 2.f, TEXT("CoreStab"));
	}

	const float ImpactDelay = FMath::Clamp(CoreStabImpactDelay, 0.f, FMath::Max(0.f, CoreStabDuration - 0.05f));
	const bool bHasImpact = CoreStabHitStop > 0.f || CoreStabShake > 0.f || CoreStabFlashAlpha > 0.f
		|| CoreStabSlowMotionSeconds > 0.f || CoreStabImpactEffect != nullptr || CoreStabImpactSound != nullptr;
	if (bHasImpact)
	{
		if (ImpactDelay > 0.f)
		{
			World->GetTimerManager().SetTimer(ImpactTimer, this, &ThisClass::HandleSequenceImpact, ImpactDelay, false);
		}
		else
		{
			HandleSequenceImpact();
		}
	}
	World->GetTimerManager().SetTimer(SequenceTimer, this, &ThisClass::FinishSequence, CoreStabDuration, false);
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: core stab start on %s (round %d, %.2fs)"), *Monster.GetName(), Round, CoreStabDuration);
}

void UknightFinalUltimateExecutionComponent::StartExecutionSequence(AknightMonsterCharacterBase& Monster, APawn& Player)
{
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	World->GetTimerManager().ClearTimer(InvulnerableGraceTimer);
	FName ProfileName = NAME_None;
	const FknightFinalExecutionProfile& Profile = SelectExecutionProfile(Monster, ProfileName);

	SequenceBoss = &Monster;
	SequencePlayer = &Player;
	SequenceMode = EknightUltimateInteraction::Execution;
	SequenceStabRound = 0;
	ActiveExecutionProfile = &Profile;
	ActiveExecutionProfileName = ProfileName;
	ActiveCutIndex = INDEX_NONE;
	SequenceStartTime = World->GetTimeSeconds();
	SequenceEndTime = SequenceStartTime + Profile.Duration;

	if (ACharacter* const Character = Cast<ACharacter>(&Player))
	{
		if (UCharacterMovementComponent* const Movement = Character->GetCharacterMovement())
		{
			Movement->StopMovementImmediately();
		}
	}
	FaceBoss(Player, Monster);
	ApplyPlayerProtection(true, true);
	PlayMontageSafe(Player, SelectStanceMontage(Player, Profile.Montage2H, Profile.Montage1H), Profile.MontagePlayRate);
	AdvanceExecutionCut(0.0);

	const float ImpactDelay = FMath::Clamp(Profile.ImpactDelay, 0.f, FMath::Max(0.f, Profile.Duration - 0.05f));
	const bool bHasImpact = Profile.HitStop > 0.f || Profile.ShakeIntensity > 0.f || Profile.FlashAlpha > 0.f
		|| Profile.SlowMotionSeconds > 0.f || Profile.ImpactEffect != nullptr || Profile.ImpactSound != nullptr;
	if (bHasImpact)
	{
		if (ImpactDelay > 0.f)
		{
			World->GetTimerManager().SetTimer(ImpactTimer, this, &ThisClass::HandleSequenceImpact, ImpactDelay, false);
		}
		else
		{
			HandleSequenceImpact();
		}
	}
	World->GetTimerManager().SetTimer(SequenceTimer, this, &ThisClass::FinishSequence, Profile.Duration, false);
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: execution start on %s [profile %s, %d cuts, %.2fs]"),
		*Monster.GetName(), *ProfileName.ToString(), Profile.Cuts.Num(), Profile.Duration);
}

void UknightFinalUltimateExecutionComponent::AdvanceExecutionCut(double Elapsed)
{
	if (SequenceMode != EknightUltimateInteraction::Execution || !ActiveExecutionProfile)
	{
		return;
	}
	AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	UknightFinalUltimateCameraComponent* const UltimateCamera = GetUltimateCamera();
	UWorld* const World = GetWorld();
	if (!Monster || !UltimateCamera || !World)
	{
		return;
	}
	const TArray<FknightExecutionCut>& Cuts = ActiveExecutionProfile->Cuts;
	if (Cuts.IsEmpty())
	{
		if (ActiveCutIndex == INDEX_NONE)
		{
			ActiveCutIndex = 0;
			const float Remaining = FMath::Max(0.5f, static_cast<float>(SequenceEndTime - World->GetTimeSeconds()) + 2.f);
			UltimateCamera->PlayExternalShot(Monster, ExecutionShot, Remaining, TEXT("Execution"));
		}
		return;
	}
	int32 BestIndex = INDEX_NONE;
	float BestStartTime = -1.f;
	for (int32 Index = 0; Index < Cuts.Num(); ++Index)
	{
		if (Cuts[Index].StartTime <= Elapsed + 0.001 && Cuts[Index].StartTime >= BestStartTime)
		{
			BestIndex = Index;
			BestStartTime = Cuts[Index].StartTime;
		}
	}
	if (BestIndex == INDEX_NONE)
	{
		BestIndex = 0;
	}
	if (BestIndex == ActiveCutIndex)
	{
		return;
	}
	ActiveCutIndex = BestIndex;
	// 이 컷의 길이를 계산해 DriftIn 진행률이 컷 길이에 맞춰 움직이도록 넘긴다(마지막 컷은 종료까지).
	float NextCutStart = ActiveExecutionProfile->Duration;
	for (const FknightExecutionCut& Candidate : Cuts)
	{
		if (Candidate.StartTime > Cuts[BestIndex].StartTime + 0.001f && Candidate.StartTime < NextCutStart)
		{
			NextCutStart = Candidate.StartTime;
		}
	}
	const float CutDuration = FMath::Max(0.25f, NextCutStart - Cuts[BestIndex].StartTime);
	const FName CutLabel(*FString::Printf(TEXT("Exec_%s_Cut%d"), *ActiveExecutionProfileName.ToString(), BestIndex + 1));
	UltimateCamera->PlayExternalShot(Monster, Cuts[BestIndex].Shot, CutDuration + 1.5f, CutLabel);
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: cut %d/%d (%s, t=%.2fs)"), BestIndex + 1, Cuts.Num(), *CutLabel.ToString(), Elapsed);
}

void UknightFinalUltimateExecutionComponent::HandleSequenceImpact()
{
	if (SequenceMode == EknightUltimateInteraction::None)
	{
		return;
	}
	APawn* const Player = SequencePlayer.Get();
	AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	const bool bCoreStab = SequenceMode == EknightUltimateInteraction::CoreStab;

	float HitStop = 0.f;
	float SlowDilation = 1.f;
	float SlowSeconds = 0.f;
	float Shake = 0.f;
	float FlashAlpha = 0.f;
	float FlashDuration = 0.25f;
	UNiagaraSystem* ImpactEffect = nullptr;
	float ImpactScale = 1.f;
	USoundBase* ImpactSound = nullptr;

	if (bCoreStab)
	{
		HitStop = CoreStabHitStop;
		SlowDilation = CoreStabSlowMotionDilation;
		SlowSeconds = CoreStabSlowMotionSeconds;
		Shake = CoreStabShake;
		FlashAlpha = CoreStabFlashAlpha;
		FlashDuration = 0.22f;
		ImpactEffect = CoreStabImpactEffect;
		ImpactScale = CoreStabImpactEffectScale;
		ImpactSound = CoreStabImpactSound;
	}
	else if (ActiveExecutionProfile)
	{
		HitStop = ActiveExecutionProfile->HitStop;
		SlowDilation = ActiveExecutionProfile->SlowMotionDilation;
		SlowSeconds = ActiveExecutionProfile->SlowMotionSeconds;
		Shake = ActiveExecutionProfile->ShakeIntensity;
		FlashAlpha = ActiveExecutionProfile->FlashAlpha;
		FlashDuration = ActiveExecutionProfile->FlashDuration;
		ImpactEffect = ActiveExecutionProfile->ImpactEffect;
		ImpactScale = ActiveExecutionProfile->ImpactEffectScale;
		ImpactSound = ActiveExecutionProfile->ImpactSound;
	}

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
	if (SlowSeconds > 0.f && SlowDilation < 0.99f)
	{
		UknightTimeDilationSubsystem::RequestSlowMotion(this, SlowDilation, SlowSeconds);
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
	if (FlashAlpha > 0.f && Player)
	{
		PlayCameraFlash(*Player, FlashAlpha, FlashDuration);
	}
	if (Monster && Player)
	{
		SpawnImpactFX(*Monster, *Player, ImpactEffect, ImpactScale, ImpactSound);
	}
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: impact (%s, hitstop=%.2fs slow=%.2fx/%.2fs flash=%.2f)"),
		bCoreStab ? TEXT("CoreStab") : *ActiveExecutionProfileName.ToString(), HitStop, SlowDilation, SlowSeconds, FlashAlpha);
}

void UknightFinalUltimateExecutionComponent::FinishSequence()
{
	auto* World = GetWorld();
	auto* Raid = World ? World->GetAuthGameMode<AknightRaidGameMode>() : nullptr;
	auto* Monster = SequenceBoss.Get();
	const FGuid RequestId = SequenceRequestId;
	const int32 Round = SequenceStabRound;
	const auto Kind = SequenceMode;
	if (Kind == EknightUltimateInteraction::None) return;

	// The authored cut timeline reached its normal end. Release presentation before calling game flow.
	CancelSequence(nullptr);
	bool bAccepted = false;
	if (Raid && Kind == EknightUltimateInteraction::CoreStab)
	{
		ApplyPlayerProtection(true, false);
		if (CoreStabInvulnerableGrace > 0.f)
			World->GetTimerManager().SetTimer(InvulnerableGraceTimer, this, &ThisClass::ClearInvulnerableLater, CoreStabInvulnerableGrace, false);
		else
			ClearInvulnerableLater();
		bAccepted = Raid->NotifyUltimateCoreStabFinished(Monster, Round, RequestId);
	}
	else if (Raid)
	{
		bAccepted = Raid->NotifyUltimateExecutionFinished(Monster, RequestId);
	}
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: timeline finished id=%s round=%d kind=%d accepted=%d"),
		*RequestId.ToString(), Round, static_cast<int32>(Kind), bAccepted);
}

void UknightFinalUltimateExecutionComponent::CancelSequence(const TCHAR* Reason)
{
	if (auto* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ImpactTimer);
		World->GetTimerManager().ClearTimer(SequenceTimer);
		World->GetTimerManager().ClearTimer(InvulnerableGraceTimer);
	}
	if (IsSequenceActive())
	{
		if (Reason) UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: sequence cancelled (%s)"), Reason);
		if (auto* UltimateCamera = GetUltimateCamera()) UltimateCamera->StopExternalShot(0.f);
	}
	SequenceMode = EknightUltimateInteraction::None;
	SequenceRequestId.Invalidate();
	SequenceBoss.Reset();
	SequencePlayer.Reset();
	SequenceStabRound = 0;
	ActiveExecutionProfile = nullptr;
	ActiveExecutionProfileName = NAME_None;
	ActiveCutIndex = INDEX_NONE;
	ClearPlayerProtection();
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
	auto* Player = Cast<APawn>(GetOwner());
	if (!Player || !Player->IsLocallyControlled())
	{
		HideRangeMarker();
		return;
	}
	UpdateRangeMarker(Player);
	if (IsSequenceActive() && (!SequenceBoss.IsValid() || SequenceBoss->IsDead()))
		CancelSequence(TEXT("boss gone"));
	else if (SequenceMode == EknightUltimateInteraction::Execution)
		AdvanceExecutionCut(GetWorld()->GetTimeSeconds() - SequenceStartTime);
}

const FknightFinalExecutionProfile& UknightFinalUltimateExecutionComponent::SelectExecutionProfile(const AknightMonsterCharacterBase& Monster,
	FName& OutProfileName) const
{
	if (const UAbilitySystemComponent* const ASC = Monster.GetAbilitySystemComponent())
	{
		for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
		{
			const UGameplayAbility* const Instance = Spec.GetPrimaryInstance();
			if (Cast<UknightGameplayAbility_JanyeolCoreOverload>(Instance))
			{
				OutProfileName = TEXT("Janyeol");
				return JanyeolExecution;
			}
			if (Cast<UknightGameplayAbility_JanhyangResonance>(Instance))
			{
				OutProfileName = TEXT("Janhyang");
				return JanhyangExecution;
			}
			if (Cast<UknightGameplayAbility_HeukgwanCrystalCollapse>(Instance))
			{
				OutProfileName = TEXT("Heukgwan");
				return HeukgwanExecution;
			}
		}
	}
	const FString ClassName = Monster.GetClass()->GetName();
	if (ClassName.Contains(TEXT("Janyeol")))
	{
		OutProfileName = TEXT("Janyeol");
		return JanyeolExecution;
	}
	if (ClassName.Contains(TEXT("Janhyang")))
	{
		OutProfileName = TEXT("Janhyang");
		return JanhyangExecution;
	}
	if (ClassName.Contains(TEXT("Heukgwan")))
	{
		OutProfileName = TEXT("Heukgwan");
		return HeukgwanExecution;
	}
	OutProfileName = TEXT("Default");
	return DefaultExecution;
}

UAnimMontage* UknightFinalUltimateExecutionComponent::SelectStanceMontage(const APawn& Player, UAnimMontage* Montage2H,
	UAnimMontage* Montage1H) const
{
	const UknightAbilitySystemComponent* const ASC = Player.FindComponentByClass<UknightAbilitySystemComponent>();
	const bool bTwoHanded = !ASC || ASC->HasMatchingGameplayTag(knightGameplayTags::State_Stance_TwoHanded);
	if (!bTwoHanded && Montage1H)
	{
		return Montage1H;
	}
	return Montage2H ? Montage2H : Montage1H;
}

void UknightFinalUltimateExecutionComponent::SpawnImpactFX(const AknightMonsterCharacterBase& Monster, const APawn& Player,
	UNiagaraSystem* Effect, float Scale, USoundBase* Sound) const
{
	UWorld* const World = GetWorld();
	if (!World || (!Effect && !Sound))
	{
		return;
	}
	const USkeletalMeshComponent* const Mesh = Monster.GetMesh();
	const FVector BossCenter = (Mesh && Mesh->IsRegistered()) ? Mesh->Bounds.Origin : Monster.GetActorLocation();
	const FVector PlayerCenter = Player.GetActorLocation() + FVector::UpVector * 60.f;
	const FVector ImpactLoc = FMath::Lerp(PlayerCenter, BossCenter, 0.45f);
	const FRotator ImpactRot = (BossCenter - PlayerCenter).Rotation();

	if (Effect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Effect, ImpactLoc, ImpactRot, FVector(Scale), true, true);
	}
	if (Sound)
	{
		UGameplayStatics::PlaySoundAtLocation(World, Sound, ImpactLoc);
	}
}

void UknightFinalUltimateExecutionComponent::PlayCameraFlash(const APawn& Player, float Alpha, float Duration) const
{
	if (Alpha <= 0.f || Duration <= 0.f)
	{
		return;
	}
	if (APlayerController* const PC = Cast<APlayerController>(Player.GetController()))
	{
		if (APlayerCameraManager* const CameraManager = PC->PlayerCameraManager)
		{
			CameraManager->StartCameraFade(Alpha, 0.f, Duration, FLinearColor::White, false, false);
		}
	}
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
