#include "AbilitySystem/Abilities/knightGameplayAbility_JanhyangResonance.h"

#include "AbilitySystem/Effects/knightGameplayEffect_Damage.h"
#include "Algo/AllOf.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Camera/knightCameraModifier_RoarShockwave.h"
#include "Camera/knightPlayerCameraManager.h"
#include "Combat/knightAttackWarningSubsystem.h"
#include "Combat/knightCombatLibrary.h"
#include "Environment/KnightSandstorm.h"
#include "knightAudioSubsystem.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/AssetManager.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterAirTurnComponent.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDebug.h"
#include "Monster/knightMonsterHoverComponent.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavigationSystem.h"
#include "NiagaraComponent.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "Sound/SoundWave.h"
#include "TimerManager.h"
#include "knight.h"

namespace
{
	constexpr float WingImpact = .53f; // Low point of wing_ray1_04_L in the 1.25s combat idle.
	constexpr float MaxWingSyncDelay = .10f;
	constexpr float OutwardSpeed = 4000.f;
	// The bounce travels as fast as the ring that made it, so both read as the same wave.
	constexpr float EchoSpeed = OutwardSpeed;
	// The ring stops on the wall this long, then bounces back toward where it came from.
	constexpr float EchoHoldTime = .3f;
	// The bounce reaches the player at least this long after the outgoing ring: two parries in a row, not one blur.
	constexpr float MinEchoFollow = .95f;
	// The returning ring fades out as it closes in on its origin.
	constexpr float EchoEndRadius = 400.f;
	// Out of the player's sight the arena wall is 50-90 m away, which would leave seconds between a ring and its bounce.
	// Once a bouncing ring is this far past the player it rushes to the wall and back at BehindRushSpeed.
	constexpr float OutwardRushAfter = 300.f;
	constexpr float EchoApproach = 1000.f;
	constexpr float BehindRushSpeed = 16000.f;

	/** Seconds to cover Distance beyond the player: the first NormalRange at Speed, the rest at the rush speed. */
	float BehindTravel(float Distance, float Speed, float NormalRange)
	{
		return FMath::Min(Distance, NormalRange) / Speed + FMath::Max(Distance - NormalRange, 0.f) / BehindRushSpeed;
	}
	float ContactWidth(const APawn& Player)
	{
		return 50.f + Player.GetSimpleCollisionRadius();
	}

	// Only the return path from the wall to the outside edge of the contact band.
	float ReturnTravel(float Behind, float Speed, float Width)
	{
		return BehindTravel(Behind, Speed, EchoApproach) - BehindTravel(FMath::Min(Behind, Width), Speed, EchoApproach);
	}
	constexpr float RoarImpact = .75f; // Shockwave notify in AM_Janhyang_Roar.
	// A roll moves for 0.8 s and can be used again 0.5 s later, so rings must reach the player at least this far apart.
	constexpr float MinArrivalGap = 1.4f;
	constexpr float ReleaseSlack = .15f;
	const FVector WaveSurfaceLift(0.f, 0.f, 95.f);
	const FName WaveDirectionParameter(TEXT("User.Direction"));

	FLinearColor SurfaceDirection(const FVector& Direction)
	{
		return FLinearColor(Direction.X, Direction.Y, 0.f);
	}

	enum class EPulse : uint8 { Single, Double, Fast, Rally };

	struct FResonancePulse
	{
		EPulse Kind;
		bool bEcho;
		/** Seconds this pulse's rings (and echo) keep from every other ring reaching the player. */
		float Gap;
		/** Degrees the boss glides around the center before this pulse (0 = stays). */
		float Move;
		float WindupRate;
		/** Ring speed scale. Act 3 speeds up. */
		float Speed;
	};

	// Wing low points measured from wing_ray1_04_L/R at 1.0x.
	constexpr float SingleImpact = WingImpact;  // idle_fight 1.25 s
	constexpr float FastImpact = .43f;          // sonic_wave: wings slam down and stay low through the cry
	constexpr float DoubleImpact = .75f;        // attack_01: the sideways sweep
	constexpr float DoubleTop = 1.10f;          // attack_01: wings back up before the second stroke
	constexpr float DoubleSpacing = 1.6f;       // second stroke lands this long after the sweep
	constexpr float DoubleLift = (DoubleTop - DoubleImpact) / (DoubleSpacing - (1.67f - DoubleTop)); // slow lift, fast stroke
	constexpr float RallySeconds = 1.9f;
	// Grand resonance: two heavy wing strikes 1.2 s apart, the roar gathers 1.0 s later, and the scream lands after a
	// short silence. The strikes reuse attack_01's full downstroke (top 1.10 -> low 1.67), started near the top.
	constexpr float StrikeStart = 1.0f;
	constexpr float StrikeLow = 1.67f;
	constexpr float FirstStrike = 0.f;
	// Finale music: the Enrage piece (156 BPM). Times below are seconds into the track.
	// Measured from the master: 157.5 BPM, first strong beat of the grand section at 3:01.20.
	constexpr float MusicBeat = 60.f / 157.5f;
	constexpr float Bar = 4.f * MusicBeat;
	// The rings stop before the track drops to a hush at 2:57.7; nothing may reach the player after this.
	constexpr float PatternEndsAt = 177.6f;
	// The three grand beats fall in the hush, two beats apart, and the scream opens the steady grand section at 3:00.9.
	constexpr float SecondStrike = 2.f * MusicBeat;
	constexpr float RoarStart = SecondStrike + (StrikeLow - StrikeStart) + 2.f * MusicBeat;
	constexpr float VolleyStartsAt = 181.2f;
	constexpr float GrandStartsAt = VolleyStartsAt - (RoarStart + RoarImpact);
	// The last and biggest scream lands where the grand section ends; the track rings out for 4 s after it.
	constexpr float FinalContactAt = 202.505f; // Accent in the Enrage master (track seconds).
	constexpr float FinalScreamAt = FinalContactAt - 2.f * MusicBeat;
	constexpr float FinalGatherAt = FinalScreamAt - Bar;
	constexpr float FinalWarningLead = .45f;
	constexpr float SilenceBeforeScream = .4f;
	// One wave a bar for eight bars, then two a bar (half a bar apart) for five bars: back-to-back parries at the peak.
	constexpr int32 SingleBars = 8;
	constexpr int32 DoubleBars = 5;
	constexpr float ScreamWaveSpeed = 5000.f;
	// A volley wave that hits cuts the flinch this short, so one missed parry does not drag the player through the rest:
	// at the peak the next wave comes half a bar (0.76 s) later, which leaves about 0.45 s to guard again.
	constexpr float VolleyMaxFlinch = .3f;
	// Each wave is cried out on a beat and reaches the player exactly two beats later (four if they are far away).
	constexpr float NearArrivalBeats = 2.f;
	constexpr float FarArrivalBeats = 4.f;
	constexpr float MaxSteeredSpeed = 12000.f;
	constexpr float FinalWaveSpeed = 9000.f;
	constexpr float DescentSeconds = 3.f;

	float VolleyTime(int32 Index)
	{
		if (Index < SingleBars) return VolleyStartsAt + Index * Bar;
		const int32 Double = Index - SingleBars;
		return VolleyStartsAt + (SingleBars + Double / 2) * Bar + (Double % 2) * 2.f * MusicBeat;
	}
	constexpr int32 VolleyCount = SingleBars + 2 * DoubleBars;
	// Sound wall: the leading wall and two fading ripples behind it.
	constexpr int32 WallSegments = 128;
	constexpr float RippleOffsets[] = {0.f, 170.f, 340.f};
	constexpr float RippleHeights[] = {1.f, .62f, .38f};
	constexpr float RippleAlphas[] = {1.f, .42f, .2f};
	constexpr float EdgeWarningRange = 500.f;
	const FLinearColor OutwardWall(.55f, .28f, 1.f);
	const FLinearColor EchoWall(.18f, .78f, 1.f);
	const FLinearColor FastLead(1.f, .95f, 1.15f);
	const FLinearColor ScreamWall(.8f, .55f, 1.25f);
	constexpr float RelocateRadius = 2250.f;

	// Act 1 searches with single rings and echoes, act 2 glides between three spots and adds double rings,
	// act 3 moves every beat, adds the fast cry and speeds up. Gaps never drop under the roll rule.
	constexpr FResonancePulse Pulses[] =
	{
		{EPulse::Single, false, 2.4f, 0.f, 1.00f, 1.f},
		{EPulse::Single, true, 2.0f, 0.f, 1.15f, 1.f},

		{EPulse::Rally, false, 0.f, 0.f, 1.f, 1.f},
		{EPulse::Single, true, 1.6f, 120.f, 1.15f, 1.f},
		{EPulse::Double, false, 1.6f, 0.f, 1.f, 1.f},
		{EPulse::Fast, true, 1.55f, 120.f, 1.f, 1.1f},

		{EPulse::Rally, false, 0.f, 0.f, 1.2f, 1.f},
		{EPulse::Double, false, 1.5f, 60.f, 1.f, 1.18f},
		{EPulse::Fast, true, 1.45f, 90.f, 1.f, 1.24f},
		{EPulse::Single, true, 1.4f, 70.f, 1.3f, 1.3f},
	};

	float FirstImpact(EPulse Kind)
	{
		return Kind == EPulse::Fast ? FastImpact : Kind == EPulse::Double ? DoubleImpact : SingleImpact;
	}
}

UknightGameplayAbility_JanhyangResonance::UknightGameplayAbility_JanhyangResonance(const FObjectInitializer& Initializer)
	: Super(Initializer)
{
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
	ActivationGroup = EknightAbilityActivationGroup::Independent;
	FAbilityTriggerData Trigger;
	Trigger.TriggerTag = knightMonsterTags::Event_FinalUltimate;
	Trigger.TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;
	AbilityTriggers.Add(Trigger);
	WingMotion = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Animations/States/AN_Janhyang_V2_025_idle_fight.AN_Janhyang_V2_025_idle_fight"));
	RoarMotion = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Montages/AM_Janhyang_Roar.AM_Janhyang_Roar"));
	FallMotion = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Animations/Reactions/AN_Janhyang_V2_012_land_hit.AN_Janhyang_V2_012_land_hit"));
	// 공격 몽타주(WingStrike, SonicShock)의 피해 노티파이가 돌지 않도록 안의 시퀀스를 직접 재생한다.
	DoubleMotion = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Animations/Attacks/AN_Janhyang_V2_006_attack_01.AN_Janhyang_V2_006_attack_01"));
	FastMotion = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Animations/Attacks/AN_Janhyang_V2_017_sonic_wave.AN_Janhyang_V2_017_sonic_wave"));
	RallyMotion = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Animations/States/AN_Janhyang_V2_003_alarm.AN_Janhyang_V2_003_alarm"));
	GlideLeftMotion = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Animations/Locomotion/AN_Janhyang_V2_041_walk_fight_left.AN_Janhyang_V2_041_walk_fight_left"));
	GlideRightMotion = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Animations/Locomotion/AN_Janhyang_V2_043_walk_fight_right.AN_Janhyang_V2_043_walk_fight_right"));

	WaveEffect.System = FSoftObjectPath(TEXT("/Game/External/__AoeVFX/NS/NS_AOE_LightningHoop.NS_AOE_LightningHoop"));
	WaveEffect.OnlyEmitters = {TEXT("Hoop")};
	OutwardWaveEffect.System = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/VFX/FinalResonance/NS_ResonanceOutward.NS_ResonanceOutward"));
	EchoWaveEffect.System = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/VFX/FinalResonance/NS_ResonanceEcho.NS_ResonanceEcho"));
	WallWarningEffect.System = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/VFX/FinalResonance/NS_ResonanceWallWarning.NS_ResonanceWallWarning"));
	WingbeatEffect.System = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/VFX/Systems/NS_Janhyang_SonicBurst.NS_Janhyang_SonicBurst"));
	ChargeEffect.System = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/VFX/Systems/NS_Janhyang_SonicBreathCharge_Resonance.NS_Janhyang_SonicBreathCharge_Resonance"));
	ChargeEffect.Scale = 2.f;
	SplashEffect.System = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/VFX/Systems/NS_Janhyang_DiveSplash.NS_Janhyang_DiveSplash"));
	SplashEffect.Scale = .22f;
	RingWallMaterial = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/VFX/FinalResonance/M_ResonanceRingWall.M_ResonanceRingWall"));
	BodyGlowOverlay = FSoftObjectPath(TEXT("/Game/External/___FlameThrowerDragonBreath/_GenericSource/Material/MI/MI_Vfx_Overlay_Berserk_Purple.MI_Vfx_Overlay_Berserk_Purple"));
	GrandBeatEffect.System = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/VFX/Systems/NS_Janhyang_SonicBurst.NS_Janhyang_SonicBurst"));
	GrandBeatEffect.Scale = 2.2f;
	FinaleMusic = FSoftObjectPath(TEXT("/Game/Knight/Audio/Music/Boss/Janhyang/MUS_Boss_Janhyang_Enrage.MUS_Boss_Janhyang_Enrage"));
	WindDomeMaterial = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/VFX/FinalResonance/M_ResonanceWindDome.M_ResonanceWindDome"));
	StormClass = FSoftObjectPath(TEXT("/Game/Knight/Environment/Sandstorm/BP_KnightSandstorm.BP_KnightSandstorm_C"));
	StormSound = FSoftObjectPath(TEXT("/Game/Knight/Audio/Ambience/AMB_Raid01_SandstormGust_Spot_Loop.AMB_Raid01_SandstormGust_Spot_Loop"));
	// The music carries on through the hush before the last scream.
	for (const TCHAR* Name : {TEXT("SC_Knight_SFX.SC_Knight_SFX"), TEXT("SC_Knight_Voice.SC_Knight_Voice")})
	{
		SilencedClasses.Add(TSoftObjectPtr<USoundClass>(FSoftObjectPath(FString(TEXT("/Game/Knight/Audio/Settings/")) + Name)));
	}
	WaveHitEffect.System = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/VFX/Systems/NS_Janhyang_SonicHit.NS_Janhyang_SonicHit"));
	ReflectEffect.System = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/VFX/Systems/NS_Janhyang_SonicParry.NS_Janhyang_SonicParry"));
	ReflectImpactEffect.System = WaveHitEffect.System;
	ReflectImpactEffect.Scale = 2.f;
	WingbeatSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Sounds/SC_Janhyang_WingFlap.SC_Janhyang_WingFlap"));
	WaveSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Sounds/S_Janhyang_Sonic_Shot.S_Janhyang_Sonic_Shot"));
	WallWarningSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Sounds/SC_Janhyang_DarkEcho.SC_Janhyang_DarkEcho"));
	EchoSound = WaveSound;
	ReflectSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Sounds/SC_Janhyang_HitScreech.SC_Janhyang_HitScreech"));
	DrumSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Sounds/S_Janhyang_GrandResonance_Drum.S_Janhyang_GrandResonance_Drum"));
	WaveHitSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Sounds/S_Janhyang_Sonic_Tinnitus.S_Janhyang_Sonic_Tinnitus"));
	LandSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Sounds/S_Janhyang_Exhaust_Landing_Thud.S_Janhyang_Exhaust_Landing_Thud"));
	LandEffect.System = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/VFX/Systems/NS_Janhyang_DiveSplash.NS_Janhyang_DiveSplash"));
	LandEffect.Scale = 1.6f;
	HeavyWingSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Sounds/S_Janhyang_WingFlap_Heavy_01.S_Janhyang_WingFlap_Heavy_01"));
	FastCrySound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Sounds/S_Janhyang_Hit_Screech_02.S_Janhyang_Hit_Screech_02"));
	RallySound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Sounds/S_Janhyang_Roar_GlideAlert.S_Janhyang_Roar_GlideAlert"));
	GlideSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Sounds/S_Janhyang_WingFlap_Hover.S_Janhyang_WingFlap_Hover"));
	PassSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Sounds/S_Janhyang_Glide_Dive_Whoosh.S_Janhyang_Glide_Dive_Whoosh"));
}

void UknightGameplayAbility_JanhyangResonance::OnGiveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec)
{
	Super::OnGiveAbility(ActorInfo, Spec);
	TArray<FSoftObjectPath> Paths;
	for (const FknightResonanceEffect* Effect : {&WaveEffect, &OutwardWaveEffect, &EchoWaveEffect, &WallWarningEffect,
		&WingbeatEffect, &GrandBeatEffect, &SplashEffect, &ChargeEffect, &WaveHitEffect, &ReflectEffect, &ReflectImpactEffect, &LandEffect})
	{
		if (!Effect->System.IsNull()) Paths.AddUnique(Effect->System.ToSoftObjectPath());
	}
	for (const TSoftObjectPtr<USoundBase>* Sound : {&WingbeatSound, &WaveSound, &WallWarningSound, &EchoSound, &DrumSound, &WaveHitSound, &ReflectSound,
		&LandSound, &HeavyWingSound, &FastCrySound, &RallySound, &GlideSound, &PassSound})
	{
		if (!Sound->IsNull()) Paths.AddUnique(Sound->ToSoftObjectPath());
	}
	Paths.AddUnique(RingWallMaterial.ToSoftObjectPath());
	Paths.AddUnique(WindDomeMaterial.ToSoftObjectPath());
	Paths.AddUnique(StormClass.ToSoftObjectPath());
	Paths.AddUnique(StormSound.ToSoftObjectPath());
	Paths.AddUnique(FinaleMusic.ToSoftObjectPath());
	Paths.AddUnique(BodyGlowOverlay.ToSoftObjectPath());
	for (const FSoftObjectPath& Motion : {WingMotion.ToSoftObjectPath(), RoarMotion.ToSoftObjectPath(), FallMotion.ToSoftObjectPath(),
		DoubleMotion.ToSoftObjectPath(), FastMotion.ToSoftObjectPath(), RallyMotion.ToSoftObjectPath(), GlideLeftMotion.ToSoftObjectPath(),
		GlideRightMotion.ToSoftObjectPath()})
	{
		if (!Motion.IsNull()) Paths.AddUnique(Motion);
	}
	if (!Paths.IsEmpty() && !HasAnyFlags(RF_ClassDefaultObject))
	{
		Preload = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths));
	}
}

void UknightGameplayAbility_JanhyangResonance::OnRemoveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec)
{
	if (Preload.IsValid()) Preload->ReleaseHandle();
	Preload.Reset();
	Super::OnRemoveAbility(ActorInfo, Spec);
}

void UknightGameplayAbility_JanhyangResonance::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, Event);
	Boss = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	Hover = Boss.IsValid() ? Boss->FindComponentByClass<UknightMonsterHoverComponent>() : nullptr;
	if (!Event || Event->EventTag != knightMonsterTags::Event_FinalUltimate || !Hover.IsValid()
		|| !Boss->CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Active))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	const FVector Home = Boss->GetHomeLocation();
	Arena.Init();
	for (TActorIterator<ANavMeshBoundsVolume> It(GetWorld()); It; ++It)
	{
		const FBox Bounds = It->GetComponentsBoundingBox(true);
		if (Bounds.IsValid && Bounds.IsInsideXY(Home))
		{
			Arena = Bounds;
			break;
		}
	}
	if (!Arena.IsValid || !UNavigationSystemV1::K2_ProjectPointToNavigation(Boss.Get(), Arena.GetCenter(), Center,
		nullptr, {}, FVector(250, 250, Arena.GetExtent().Z)))
	{
		UE_LOG(LogknightAI, Error, TEXT("Resonance could not find a walkable arena center."));
		// Leave the existing execution interaction available if the level lacks arena navigation.
		Boss->FinishFinalUltimate();
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	Start = Boss->GetActorLocation();
	WaveNumber = 0;
	ReleaseIndex = 0;
	RelocatedFor = -1;
	Elapsed = 0.f;
	ClearRings();
	bScreamReflected = false;
	bLanded = false;
	VolleyIndex = 0;
	bVolleyMotion = bFinalGathering = bFinalWarned = bFinalScreamed = false;
	FinaleAge = -1.f;
	StartFinaleMusic();
	bMusicPaused = false;
	PauseWatch = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::WatchPause));
	WaveOrigin = Center;
	WaveRadius = 0.f;
	SetDarkness(true);
	Boss->GetCharacterMovement()->StopMovementImmediately();
	Hover->SetAirborne(true, 1.6f);
	PlayMotion(WingMotion.LoadSynchronous());
	LastTime = GetWorld()->GetTimeSeconds();
	GetWorld()->GetTimerManager().SetTimer(Clock, this, &ThisClass::Step, 1.f / 60.f, true);
	SetStage(EknightResonanceStage::Ascend);
	if (IsActive() && (!Boss.IsValid() || !Boss->StartFinalUltimateRound(1))) K2_EndAbility();
}

void UknightGameplayAbility_JanhyangResonance::SetStage(EknightResonanceStage NewStage)
{
	StageTime = 0.f;
	Stage = NewStage;
	OnStageChanged.Broadcast(Stage);
}

void UknightGameplayAbility_JanhyangResonance::PlayMotion(UAnimSequence* Sequence, float Rate)
{
	UAnimInstance* Anim = Boss->GetMesh()->GetAnimInstance();
	PlayingMontage = Anim && Sequence ? Anim->PlaySlotAnimationAsDynamicMontage(Sequence, TEXT("DefaultSlot"), .12f, .15f, Rate) : nullptr;
}

void UknightGameplayAbility_JanhyangResonance::PrepareWingbeat()
{
	const FResonancePulse& Pulse = Pulses[WaveNumber++];
	const TSoftObjectPtr<UAnimSequence>& Motion = Pulse.Kind == EPulse::Fast ? FastMotion : Pulse.Kind == EPulse::Double ? DoubleMotion : WingMotion;
	PlayMotion(Motion.LoadSynchronous(), Pulse.WindupRate);
	ReleaseIndex = 0;
	SinceRelease = 0.f;
	SetStage(EknightResonanceStage::Wingbeat);
}

FVector UknightGameplayAbility_JanhyangResonance::BossGround() const
{
	return GroundAt(Boss->GetActorLocation());
}

void UknightGameplayAbility_JanhyangResonance::FaceTarget(float Delta)
{
	const APawn* Player = Target();
	if (!Player) return;
	const FVector Toward = (Player->GetActorLocation() - Boss->GetActorLocation()).GetSafeNormal2D();
	if (Toward.IsNearlyZero()) return;
	const FRotator Now = Boss->GetActorRotation();
	const float Yaw = FMath::FixedTurn(Now.Yaw, Toward.Rotation().Yaw, 300.f * Delta);
	Boss->SetActorRotation(FRotator(Now.Pitch, Yaw, Now.Roll));
}

void UknightGameplayAbility_JanhyangResonance::BeginRelocate(float Degrees, float Seconds)
{
	const FVector From = Boss->GetActorLocation() - Center;
	MoveFromRadius = float(From.Size2D());
	const APawn* Player = Target();
	const FVector Away = Player ? (Center - Player->GetActorLocation()).GetSafeNormal2D() : Boss->GetActorForwardVector();
	// From the center the first glide starts on the far side of the player.
	MoveFromAngle = MoveFromRadius > 100.f ? FMath::RadiansToDegrees(FMath::Atan2(From.Y, From.X)) : Away.Rotation().Yaw;
	// Turn whichever way ends farther from the player, so a ring never starts on top of them.
	const auto SpotAt = [this](float Angle)
	{
		const float Radians = FMath::DegreesToRadians(Angle);
		return Center + FVector(FMath::Cos(Radians), FMath::Sin(Radians), 0.f) * RelocateRadius;
	};
	const float Left = MoveFromAngle + Degrees;
	const float Right = MoveFromAngle - Degrees;
	const bool bLeft = !Player || FVector::Dist2D(SpotAt(Left), Player->GetActorLocation()) >= FVector::Dist2D(SpotAt(Right), Player->GetActorLocation());
	MoveToAngle = bLeft ? Left : Right;
	MoveSeconds = Seconds;
	UAnimSequence* const Glide = (bLeft ? GlideLeftMotion : GlideRightMotion).LoadSynchronous();
	PlayMotion(Glide, Glide ? FMath::Clamp(Glide->GetPlayLength() / Seconds, 1.f, 1.8f) : 1.f);
	// The wings carry the sound with them, so in the dark the glide can be followed by ear.
	PlaySoundAttached(GlideSound.Get(), Seconds < 1.f ? 1.2f : 1.f);
	SetStage(EknightResonanceStage::Relocate);
}

void UknightGameplayAbility_JanhyangResonance::UpdateRelocate()
{
	const float Alpha = FMath::SmoothStep(0.f, 1.f, FMath::Min(StageTime / MoveSeconds, 1.f));
	const float Angle = FMath::DegreesToRadians(FMath::Lerp(MoveFromAngle, MoveToAngle, Alpha));
	const float Radius = FMath::Lerp(MoveFromRadius, RelocateRadius, Alpha);
	FVector At = Center + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Radius;
	At.Z = Boss->GetActorLocation().Z;
	// No sweep: the glide passes over the player.
	Boss->SetActorLocation(At, false);
	if (StageTime >= MoveSeconds) SetStage(EknightResonanceStage::Outward);
}

const APawn* UknightGameplayAbility_JanhyangResonance::Target() const
{
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	return PC ? PC->GetPawn() : nullptr;
}

FVector UknightGameplayAbility_JanhyangResonance::FindWall(const FVector& From, const FVector& Through) const
{
	const APawn* Player = Target();
	const FVector Direction = (Through - From).GetSafeNormal2D(UE_SMALL_NUMBER, Boss->GetActorForwardVector());
	const FVector Beyond = Through + Direction * Arena.GetSize().Size2D();
	// Trace outwards from the player so the echo comes from the boundary behind them.
	FCollisionQueryParams Query(SCENE_QUERY_STAT(ResonanceWall), false, Boss.Get());
	if (Player) Query.AddIgnoredActor(Player);
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByChannel(Hit, Through, Beyond, ECC_Pawn, Query) && !Boss->GetCharacterMovement()->IsWalkable(Hit))
	{
		return Hit.ImpactPoint;
	}
	FVector Wall;
	if (UNavigationSystemV1::NavigationRaycast(Boss.Get(), Through, Beyond, Wall)) return Wall;
	// An open boundary may have neither a blocking collider nor a nav edge.
	FVector Normal;
	float Time;
	if (!FMath::LineExtentBoxIntersection(Arena, Beyond, From, FVector::ZeroVector, Wall, Normal, Time))
	{
		Wall = Arena.GetClosestPointTo(Beyond);
	}
	return Wall;
}

float UknightGameplayAbility_JanhyangResonance::PredictArrival(const FVector& Origin, float Speed, float Release) const
{
	const APawn* Player = Target();
	return Player ? Release + FMath::Max(0.f, float(FVector::Dist2D(Origin, Player->GetActorLocation())) - ContactWidth(*Player)) / Speed : Release;
}

float UknightGameplayAbility_JanhyangResonance::EchoHoldFor(const FVector& Origin, float Speed, float EchoRingSpeed) const
{
	const APawn* Player = Target();
	if (!Player) return EchoHoldTime;
	const FVector At = Player->GetActorLocation();
	// From the player out to the wall and back again.
	const float Behind = FMath::Max(float(FVector::Dist2D(Origin, FindWall(Origin, At)) - FVector::Dist2D(Origin, At)), 0.f);
	const float Width = ContactWidth(*Player);
	const float Travel = FMath::Min(Width, float(FVector::Dist2D(Origin, At))) / Speed
		+ BehindTravel(Behind, Speed, OutwardRushAfter) + ReturnTravel(Behind, EchoRingSpeed, Width);
	return FMath::Max(EchoHoldTime, MinEchoFollow - Travel);
}

float UknightGameplayAbility_JanhyangResonance::PredictEchoArrival(const FVector& Origin, float Speed, float EchoRingSpeed, float Release) const
{
	const APawn* Player = Target();
	if (!Player) return Release;
	const FVector At = Player->GetActorLocation();
	const float Near = float(FVector::Dist2D(Origin, At));
	const float Behind = FMath::Max(float(FVector::Dist2D(Origin, FindWall(Origin, At))) - Near, 0.f);
	return Release + Near / Speed + BehindTravel(Behind, Speed, OutwardRushAfter) + EchoHoldFor(Origin, Speed, EchoRingSpeed) + ReturnTravel(Behind, EchoRingSpeed, ContactWidth(*Player));
}

float UknightGameplayAbility_JanhyangResonance::FrontAhead(const FRing& Ring, const FVector& At) const
{
	const float Dist = float(FVector::Dist2D(Ring.Origin, At));
	return Ring.bInward ? Ring.Radius - Dist : Dist - Ring.Radius;
}

bool UknightGameplayAbility_JanhyangResonance::IsArrivalFree(float Arrival, float Gap) const
{
	for (const float Reserved : Arrivals)
	{
		if (FMath::Abs(Reserved - Arrival) < Gap) return false;
	}
	return true;
}

void UknightGameplayAbility_JanhyangResonance::TryStartWingbeat()
{
	if (WaveNumber >= UE_ARRAY_COUNT(Pulses))
	{
		// The grand resonance starts on the music, so its beats and the scream fall where the track builds up.
		if (MusicTime() >= GrandStartsAt) BeginGrandResonance();
		return;
	}
	const FResonancePulse& Next = Pulses[WaveNumber];
	if (Next.Kind == EPulse::Rally)
	{
		// The act changes: the wings spread wide while the last rings are still on their way.
		++WaveNumber;
		PlayMotion(RallyMotion.LoadSynchronous(), Next.WindupRate);
		PlaySoundAttached(RallySound.Get(), Next.WindupRate > 1.f ? 1.1f : 1.f);
		SetStage(EknightResonanceStage::Rally);
		return;
	}
	if (Next.Move > 0.f && RelocatedFor != WaveNumber)
	{
		RelocatedFor = WaveNumber;
		BeginRelocate(Next.Move, Next.Speed > 1.f ? .8f : 1.5f);
		return;
	}
	const FVector Origin = BossGround();
	const float Speed = OutwardSpeed * Next.Speed;
	const float Echo = EchoSpeed * Next.Speed;
	const float Windup = FirstImpact(Next.Kind) / Next.WindupRate;
	const float Gap = FMath::Max(MinArrivalGap, Next.Gap) + ReleaseSlack;
	// Earliest release whose rings (and echo) reach the player clear of every ring already on the way.
	// Two rings closer than a roll's recovery could not both be rolled through; only a ring and its own bounce may
	// come closer, as a pair to parry back to back.
	const float Last = Next.Kind == EPulse::Double ? DoubleSpacing : 0.f;
	float Release = Elapsed + Windup;
	for (int32 Try = 0; Try < 160; ++Try, Release += .05f)
	{
		if (IsArrivalFree(PredictArrival(Origin, Speed, Release), Gap)
			&& (Last <= 0.f || IsArrivalFree(PredictArrival(Origin, Speed, Release + Last), Gap))
			&& (!Next.bEcho || IsArrivalFree(PredictEchoArrival(Origin, Speed, Echo, Release + Last), Gap)))
		{
			break;
		}
	}
	// A pulse whose rings would still be landing when the music drops to the hush is never fired.
	const float LastArrival = FMath::Max(PredictArrival(Origin, Speed, Release + Last),
		Next.bEcho ? PredictEchoArrival(Origin, Speed, Echo, Release + Last) : 0.f);
	if (MusicTime() + (LastArrival - Elapsed) > PatternEndsAt)
	{
		UE_LOG(LogknightAI, Verbose, TEXT("Resonance: pattern cut at pulse %d (music %.2f)"), WaveNumber, MusicTime());
		WaveNumber = UE_ARRAY_COUNT(Pulses);
		SetStage(EknightResonanceStage::Outward);
		return;
	}
	if (Release - Windup <= Elapsed + KINDA_SMALL_NUMBER) PrepareWingbeat();
}

void UknightGameplayAbility_JanhyangResonance::ReleaseRing(int32 Index)
{
	const FResonancePulse& Pulse = Pulses[WaveNumber - 1];
	const bool bLast = Pulse.Kind != EPulse::Double || Index == 1;
	// 날갯짓 박이 곧 음파가 나가는 순간이다. 이중 고리는 첫 고리 뒤 날개를 천천히 들어 올렸다가 빠르게 내리친다.
	if (UAnimInstance* const Anim = Boss->GetMesh()->GetAnimInstance(); Anim && PlayingMontage)
	{
		Anim->Montage_SetPlayRate(PlayingMontage, Pulse.Kind == EPulse::Double ? (bLast ? 1.f : DoubleLift) : Pulse.Kind == EPulse::Fast ? 1.f : 1.2f);
	}
	SpawnEffect(WingbeatEffect, Boss->GetActorLocation(), Boss->GetActorRotation());
	// Each kind sounds different on its release, so it can be told apart without looking.
	if (Pulse.Kind == EPulse::Double)
	{
		PlaySoundAttached(HeavyWingSound.Get(), Index == 0 ? .95f : 1.15f, 1.3f);
	}
	else
	{
		PlaySoundAttached(WingbeatSound.Get());
	}
	if (Pulse.Kind == EPulse::Fast) PlaySoundAttached(FastCrySound.Get(), 1.25f, .9f);
	const APawn* Player = Target();
	const FVector Origin = BossGround();
	const float Speed = OutwardSpeed * Pulse.Speed;
	const float Echo = EchoSpeed * Pulse.Speed;
	const FVector At = Player ? Player->GetActorLocation() : Origin + Boss->GetActorForwardVector() * 1000.f;
	Arrivals.Add(PredictArrival(Origin, Speed, Elapsed));
	const bool bEcho = bLast && Pulse.bEcho;
	if (bEcho) Arrivals.Add(PredictEchoArrival(Origin, Speed, Echo, Elapsed));
	LaunchRing(Origin, FindWall(Origin, At), Origin, Speed, Echo, false, bEcho);
	Rings.Last().EchoHold = bEcho ? EchoHoldFor(Origin, Speed, Echo) : 0.f;
	// The fast cry has a white front; the double's second stroke rings brighter.
	StyleRing(Rings.Last(), Pulse.Kind == EPulse::Fast, Pulse.Kind == EPulse::Double && Index == 1);
	GlowFlash = 1.f;
	++ReleaseIndex;
	SinceRelease = 0.f;
	if (bLast) SetStage(EknightResonanceStage::Outward);
}

void UknightGameplayAbility_JanhyangResonance::LaunchRing(const FVector& Origin, const FVector& Wall, const FVector& Source, float Speed,
	float EchoRingSpeed, bool bEcho, bool bSpawnsEcho)
{
	FRing& Ring = Rings.AddDefaulted_GetRef();
	Ring.Origin = Origin;
	Ring.Wall = Wall;
	Ring.Source = Source;
	Ring.Speed = Speed;
	Ring.EchoSpeed = EchoRingSpeed;
	Ring.bEcho = bEcho;
	Ring.bSpawnsEcho = bSpawnsEcho;
	if (bEcho)
	{
		// The whole ring bounces off the wall and closes back in on where it started.
		Ring.Origin = Source;
		Ring.bInward = true;
		Ring.Radius = float(FVector::Dist2D(Source, Wall));
		Ring.Reach = EchoEndRadius;
	}
	else
	{
		Ring.Reach = float(FVector::Dist2D(Origin, Wall));
	}
	// The echo comes back lower and duller than the cry that made it, from the wall it bounced off.
	PlaySound((bEcho ? EchoSound : WaveSound).Get(), GroundAt(bEcho ? Wall : Origin), bEcho ? .8f : 1.f);
	// A standing wall of sound replaces the old floor surface (which also drew echoes near the center, not at the wall).
	StyleRing(Ring, false, false);
	UpdateRingWall(Ring);
	WaveOrigin = Ring.Origin;
	WallPoint = Wall;
	WaveRadius = 0.f;
}

EknightHitOutcome UknightGameplayAbility_JanhyangResonance::HitPlayer(APawn& Player, bool bScream, const FVector& From, bool bVolley)
{
	FknightMeleeHitParams Params;
	Params.DamageEffect = UknightGameplayEffect_Damage::StaticClass();
	Params.BaseDamage = bScream ? 26.f : 12.f;
	Params.MotionValue = 0.f;
	Params.PoiseDamage = 0.f;
	Params.bCanBeParried = true;
	Params.bParryBuildsPoise = false;
	Params.HitStopDuration = 0.f;
	Params.ParryHitStopDuration = 0.f;
	Params.MaxFlinchDuration = bVolley ? VolleyMaxFlinch : 0.f;
	const FVector At = Player.GetActorLocation();
	FHitResult Hit(&Player, Cast<UPrimitiveComponent>(Player.GetRootComponent()), At, (From - At).GetSafeNormal2D());
	Hit.TraceStart = From;
	Hit.TraceEnd = At;
	const auto Outcome = UknightCombatLibrary::ApplyMeleeHit(Boss.Get(), Hit, Params, this);
	UE_LOG(LogknightAI, Verbose, TEXT("Resonance %s %d at %.2f: %s"), bScream ? TEXT("Scream") : TEXT("Ring"), WaveNumber, Elapsed,
		*UEnum::GetValueAsString(Outcome));
	return Outcome;
}

bool UknightGameplayAbility_JanhyangResonance::UpdateRing(FRing& Ring, float Delta)
{
	const float Before = Ring.Radius;
	if (Ring.ArriveAt > Ring.LastMusicTime)
	{
		// Until it reaches the player, the front keeps whatever pace lands it there on the beat, however they move.
		if (const APawn* const Hero = Target())
		{
			const float Front = float(FVector::Dist2D(Ring.Origin, Hero->GetActorLocation())) - ContactWidth(*Hero);
			const float Now = MusicTime();
			const float Left = Ring.ArriveAt - Ring.LastMusicTime;
			if (Front > Before)
			{
				const float Fraction = FMath::Max(0.f, Now - Ring.LastMusicTime) / Left;
				Ring.Speed = FMath::Min((Front + .01f - Before) * Fraction / Delta, MaxSteeredSpeed * 1.5f);
			}
			Ring.LastMusicTime = Now;
		}
	}
	float Speed = Ring.Speed;
	if (Ring.ArriveAt > 0.f && Ring.Contacts.Num() > 0)
	{
		// Close-range contact may require a very slow approach. Let the wave clear the arena afterward.
		Speed = FMath::Max(Speed, 1500.f);
	}
	float RushFloor = 0.f;
	if (const APawn* const Hero = (Ring.bSpawnsEcho || Ring.bInward) ? Target() : nullptr)
	{
		// Behind the player the ring rushes to the wall and back (see BehindRushSpeed).
		const float Slow = float(FVector::Dist2D(Ring.Origin, Hero->GetActorLocation())) + (Ring.bInward ? EchoApproach : OutwardRushAfter);
		if (Before > Slow)
		{
			Speed = FMath::Max(Speed, BehindRushSpeed);
			// A long frame must not carry a rushing bounce past the point where it slows down for the player.
			if (Ring.bInward) RushFloor = Slow;
		}
	}
	Ring.Radius = Ring.bInward ? FMath::Max(FMath::Max(Ring.Reach, RushFloor), Before - Speed * Delta) : FMath::Min(Ring.Reach, Before + Speed * Delta);
#if ENABLE_DRAW_DEBUG
	if (knightMonsterDebug::ShouldDrawAttacks())
	{
		DrawDebugCircle(GetWorld(), Ring.Origin + FVector(0, 0, 40), Ring.Radius, 64, Ring.bEcho ? FColor::Cyan : FColor::Purple, false, 0.f, 0, 5.f,
			FVector::ForwardVector, FVector::RightVector, false);
	}
#endif
	for (auto It = GetWorld()->GetPlayerControllerIterator(); It && !Ring.bHarmless; ++It)
	{
		APawn* Player = It->IsValid() ? It->Get()->GetPawn() : nullptr;
		if (!Player || Ring.Contacts.Contains(Player)) continue;
		const float Dist = FVector::Dist2D(Ring.Origin, Player->GetActorLocation());
		const float Offset = Dist - Ring.Radius;
		const float Previous = Ring.PreviousOffsets.FindRef(Player, Dist - Before);
		Ring.PreviousOffsets.Add(Player, Offset);
		const float Width = ContactWidth(*Player);
		if (FMath::Min(Offset, Previous) <= Width && FMath::Max(Offset, Previous) >= -Width)
		{
			Ring.Contacts.Add(Player);
			UE_LOG(LogknightAI, Verbose, TEXT("Resonance %s ring reached %s at %.2f (radius %.0f, music %.3f, beat target %.3f, drift %.3f)"),
				Ring.bInward ? TEXT("returning") : TEXT("outgoing"), *Player->GetName(), Elapsed, Ring.Radius, MusicTime(), Ring.ArriveAt, MusicDrift);
			// A short jolt and a rush of air as the wall passes through, hit or not.
			ShakeAll(.3f);
			PlaySound(PassSound.Get(), Player->GetActorLocation(), 1.3f, .7f);
			const EknightHitOutcome Outcome = HitPlayer(*Player, Ring.bFinal, Ring.Origin, Ring.bScream && !Ring.bFinal);
			if (Outcome == EknightHitOutcome::Hit || Outcome == EknightHitOutcome::Guarded)
			{
				SpawnEffect(WaveHitEffect, Player->GetActorLocation(), (Ring.Origin - Player->GetActorLocation()).GetSafeNormal2D().Rotation());
				PlaySound(WaveHitSound.Get(), Player->GetActorLocation(), 1.f, .8f);
			}
		}
	}
	UpdateRingWall(Ring);
	Ring.SplashIn -= Delta;
	const APawn* const Viewer = Target();
	const int32 SplashQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	const bool bMidway = Ring.bInward ? Ring.Radius > Ring.Reach + 300.f : Ring.Radius > 200.f && Ring.Radius < Ring.Reach - 300.f;
	if (SplashQuality >= 2 && (!Ring.bScream || Ring.bFinal || SplashQuality >= 3) && Ring.SplashIn <= 0.f && Viewer && !Ring.bHarmless && bMidway)
	{
		// Water thrown up along the stretch of the front that faces the player: where it is seen, not all the way round.
		Ring.SplashIn = SplashQuality >= 3 ? .12f : .18f;
		const FVector Toward = (Viewer->GetActorLocation() - Ring.Origin).GetSafeNormal2D();
		const float Base = FMath::Atan2(Toward.Y, Toward.X);
		const float SplashScale = SplashQuality >= 3 ? SplashEffect.Scale : SplashEffect.Scale * 0.85f;
		static constexpr float TripleOffsets[] = {-18.f, 0.f, 18.f};
		static constexpr float SingleOffsets[] = {0.f};
		const TConstArrayView<float> Offsets = SplashQuality >= 3
			? MakeArrayView(TripleOffsets)
			: MakeArrayView(SingleOffsets);
		for (const float Offset : Offsets)
		{
			const float Angle = Base + FMath::DegreesToRadians(Offset + FMath::FRandRange(-6.f, 6.f));
			const FVector Out(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
			const FVector At = GroundAt(Ring.Origin) + Out * Ring.Radius;
			// Near the player the spray would hang in front of the camera and wash the screen out; the wall itself reads there.
			if (FVector::Dist2D(At, Viewer->GetActorLocation()) < 1000.f) continue;
			if (UNiagaraSystem* const System = SplashEffect.System.Get())
			{
				UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), System, At, (Ring.bInward ? -Out : Out).Rotation(), FVector(SplashScale), true, true,
					ENCPoolMethod::AutoRelease);
			}
		}
	}
	if (Ring.bInward ? Ring.Radius > Ring.Reach : Ring.Radius < Ring.Reach) return true;
	if (UProceduralMeshComponent* const Wall = Ring.Wall3D.Get()) Wall->DestroyComponent();
	ReleaseWaveEffect(Ring.Effect);
	if (Ring.bSpawnsEcho)
	{
		// 반사파가 오기 전에 벽 쪽(대개 플레이어 등 뒤)에서 먼저 소리가 난다.
		FWallCue& Cue = WallCues.AddDefaulted_GetRef();
		Cue.Wall = Ring.Wall;
		Cue.Source = Ring.Origin;
		Cue.ReleaseAt = Elapsed + Ring.EchoHold;
		Cue.EchoSpeed = Ring.EchoSpeed;
		PlaySound(WallWarningSound.Get(), Ring.Wall);
		Cue.Effect = SpawnEffect(WallWarningEffect, GroundAt(Ring.Wall) + WaveSurfaceLift);
		if (UNiagaraComponent* const Warning = Cue.Effect.Get())
		{
			Warning->SetVariableLinearColor(WaveDirectionParameter, SurfaceDirection((Ring.Origin - Ring.Wall).GetSafeNormal2D()));
		}
	}
	return false;
}

void UknightGameplayAbility_JanhyangResonance::UpdateRings(float Delta)
{
	for (int32 Index = Rings.Num() - 1; Index >= 0; --Index)
	{
		if (!UpdateRing(Rings[Index], Delta)) Rings.RemoveAt(Index);
	}
}

void UknightGameplayAbility_JanhyangResonance::UpdateWallCues()
{
	for (int32 Index = WallCues.Num() - 1; Index >= 0; --Index)
	{
		FWallCue& Cue = WallCues[Index];
		if (Elapsed < Cue.ReleaseAt) continue;
		ReleaseWaveEffect(Cue.Effect);
		const FVector Wall = Cue.Wall;
		const FVector Source = Cue.Source;
		const float Speed = Cue.EchoSpeed;
		WallCues.RemoveAt(Index);
		LaunchRing(Wall, Wall, Source, Speed, Speed, true, false);
		UE_LOG(LogknightAI, Verbose, TEXT("Resonance ring bounced at %.2f from radius %.0f"), Elapsed, Rings.Last().Radius);
	}
}

void UknightGameplayAbility_JanhyangResonance::ClearRings()
{
	for (FRing& Ring : Rings)
	{
		ReleaseWaveEffect(Ring.Effect);
		if (UProceduralMeshComponent* const Wall = Ring.Wall3D.Get()) Wall->DestroyComponent();
	}
	for (FWallCue& Cue : WallCues) ReleaseWaveEffect(Cue.Effect);
	Rings.Reset();
	WallCues.Reset();
	Arrivals.Reset();
}

void UknightGameplayAbility_JanhyangResonance::BeginGrandResonance()
{
	// The scream comes from wherever the last glide left the boss.
	WaveOrigin = BossGround();
	SetStage(EknightResonanceStage::GrandResonance);
	UE_LOG(LogknightAI, Verbose, TEXT("Resonance grand at music %.2f (elapsed %.2f)"), MusicTime(), Elapsed);
	Charge = SpawnEffectAttached(ChargeEffect, MouthSocket);
	// First strike starts near the top of the wing so it comes down at once.
	PlayMotion(DoubleMotion.LoadSynchronous());
	if (UAnimInstance* const Anim = Boss->GetMesh()->GetAnimInstance(); Anim && PlayingMontage) Anim->Montage_SetPosition(PlayingMontage, StrikeStart);
}

void UknightGameplayAbility_JanhyangResonance::ShakeAll(float Strength) const
{
	AknightPlayerCameraManager::ForEachLocalCamera(Boss.Get(), [Strength](AknightPlayerCameraManager& Camera)
	{
		Camera.PlayHeavyImpactShake(Strength);
	});
}

void UknightGameplayAbility_JanhyangResonance::LaunchHarmlessRing(const FVector& Origin, float Speed, float Reach, bool bScream)
{
	FRing& Ring = Rings.AddDefaulted_GetRef();
	Ring.Origin = Origin;
	Ring.Wall = Origin;
	Ring.Source = Origin;
	Ring.Speed = Speed;
	Ring.Reach = Reach;
	Ring.bHarmless = true;
	Ring.bScream = bScream;
	StyleRing(Ring, false, false);
	UpdateRingWall(Ring);
}

void UknightGameplayAbility_JanhyangResonance::StyleRing(FRing& Ring, bool bFast, bool bBright) const
{
	if (Ring.bScream)
	{
		Ring.LeadColor = Ring.TrailColor = ScreamWall * (Ring.bFinal ? 2.2f : 1.4f);
		Ring.Height = Ring.bFinal ? 700.f : Ring.bHarmless ? 450.f : 330.f;
		return;
	}
	const FLinearColor Base = Ring.bEcho ? EchoWall : OutwardWall;
	Ring.TrailColor = Base;
	Ring.LeadColor = bFast ? FastLead : Base * (bBright ? 1.6f : 1.f);
	Ring.Height = Ring.bHarmless ? 120.f : 200.f;
	if (Ring.bHarmless) Ring.LeadColor = Ring.TrailColor = Base * .7f;
}

void UknightGameplayAbility_JanhyangResonance::UpdateRingWall(FRing& Ring)
{
	UProceduralMeshComponent* Mesh = Ring.Wall3D.Get();
	const bool bCreate = !Mesh;
	if (bCreate)
	{
		if (!Boss.IsValid()) return;
		Mesh = NewObject<UProceduralMeshComponent>(Boss.Get(), NAME_None, RF_Transient);
		Mesh->SetUsingAbsoluteLocation(true);
		Mesh->SetUsingAbsoluteRotation(true);
		Mesh->SetUsingAbsoluteScale(true);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCastShadow(false);
		Mesh->RegisterComponent();
		Mesh->SetWorldLocationAndRotation(GroundAt(Ring.Origin) + FVector(0.f, 0.f, 5.f), FRotator::ZeroRotator);
		Mesh->SetMaterial(0, RingWallMaterial.LoadSynchronous());
		Ring.Wall3D = Mesh;
	}
	// Fade in over the first few meters and out before the ring ends. A bounce starts at full strength on the wall.
	const float Fade = Ring.bInward ? FMath::Clamp((Ring.Radius - Ring.Reach) / 700.f, 0.f, 1.f)
		: FMath::Clamp(Ring.Radius / 300.f, 0.f, 1.f) * FMath::Clamp((Ring.Reach - Ring.Radius) / 700.f, 0.f, 1.f);
	// The ripples trail behind the front: inside an outgoing ring, outside a returning one.
	const float Behind = Ring.bInward ? -1.f : 1.f;
	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	TArray<FVector2D> UV;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	const int32 Count = UE_ARRAY_COUNT(RippleOffsets) * (WallSegments + 1) * 2;
	Vertices.Reserve(Count);
	Normals.Reserve(Count);
	UV.Reserve(Count);
	Colors.Reserve(Count);
	Tangents.Reserve(Count);
	const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	for (int32 Layer = 0; Layer < UE_ARRAY_COUNT(RippleOffsets); ++Layer)
	{
		const float LayerWeight = Layer == 0 ? 1.f
			: (EffectsQuality >= 3 ? 1.f
			: (EffectsQuality == 2 ? (Layer == 1 ? 1.f : 0.6f)
			: (EffectsQuality == 1 ? (Layer == 1 ? (Ring.bHarmless ? 0.35f : 0.7f) : 0.f) : 0.f)));
		const float Radius = FMath::Max(Ring.Radius - Behind * RippleOffsets[Layer], 1.f);
		const float BaseAlpha = Ring.bInward || Ring.Radius > RippleOffsets[Layer] ? RippleAlphas[Layer] * Fade : 0.f;
		const float Alpha = BaseAlpha * LayerWeight;
		const float Top = LayerWeight > 0.f ? Ring.Height * RippleHeights[Layer] : 0.f;
		const FLinearColor Color = Layer == 0 ? Ring.LeadColor : Ring.TrailColor;
		const int32 First = Vertices.Num();
		for (int32 Segment = 0; Segment <= WallSegments; ++Segment)
		{
			const float Angle = 2.f * PI * Segment / WallSegments;
			const FVector Out(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
			for (int32 Row = 0; Row < 2; ++Row)
			{
				Vertices.Add(Out * Radius + FVector(0.f, 0.f, Row * Top));
				Normals.Add(Out);
				UV.Add(FVector2D(float(Segment) / WallSegments, Row));
				Colors.Add(FLinearColor(Color.R, Color.G, Color.B, Alpha));
				Tangents.Add(FProcMeshTangent(FVector(-Out.Y, Out.X, 0.f), false));
			}
			if (bCreate && Segment < WallSegments)
			{
				const int32 A = First + Segment * 2;
				Triangles.Append({A, A + 1, A + 2, A + 1, A + 3, A + 2});
			}
		}
	}
	if (bCreate)
	{
		Mesh->CreateMeshSection_LinearColor(0, Vertices, Triangles, Normals, UV, Colors, Tangents, false);
	}
	else
	{
		Mesh->UpdateMeshSection_LinearColor(0, Vertices, Normals, UV, Colors, Tangents);
	}
	if (!Ring.bScream || Ring.bHarmless) return;
	// A scream is a sphere of wind, not just a ripple on the water: a dome over Janhyang that sweeps over the player.
	// The darkness only lifts in a band of horizontal distance just inside the front (UknightCameraModifier_Darkness),
	// so in the dark the dome stops where it curves out of that band: a tall, rounded wall of wind. The last scream
	// lifts the darkness and shows the whole dome.
	constexpr int32 DomeSegments = 64;
	constexpr int32 DomeRows = 10;
	// Once it has swept past the player the dome thins out within a few metres: it never lingers behind them (or behind
	// the fall after the last scream).
	const APawn* const Viewer = Target();
	const float Past = Viewer ? Ring.Radius - float(FVector::Dist2D(Ring.Origin, Viewer->GetActorLocation())) : 0.f;
	const float Passing = FMath::Clamp(1.f - (Past - 300.f) / 2500.f, 0.f, 1.f);
	const float DomeAlpha = (Ring.bFinal ? .8f : .75f) * Fade * Passing;
	const FLinearColor DomeColor = Ring.LeadColor * (Ring.bFinal ? .9f : 1.2f);
	Vertices.Reset();
	Triangles.Reset();
	Normals.Reset();
	UV.Reset();
	Colors.Reset();
	Tangents.Reset();
	const float TopLatitude = Ring.bFinal ? .5f * PI
		: FMath::Clamp(FMath::Acos(FMath::Clamp(1.f - 650.f / FMath::Max(Ring.Radius, 1.f), -1.f, 1.f)), FMath::DegreesToRadians(15.f), FMath::DegreesToRadians(70.f));
	const float DomeWeight = EffectsQuality >= 3 ? 1.f : (EffectsQuality == 2 && Ring.bFinal ? 0.75f : 0.f);
	for (int32 Row = 0; Row <= DomeRows; ++Row)
	{
		const float Latitude = TopLatitude * Row / DomeRows;
		const float Across = FMath::Cos(Latitude);
		const float Up = FMath::Sin(Latitude);
		const float Alpha = DomeAlpha * DomeWeight * FMath::Lerp(1.f, Ring.bFinal ? .15f : 0.f, float(Row) / DomeRows);
		for (int32 Segment = 0; Segment <= DomeSegments; ++Segment)
		{
			const float Angle = 2.f * PI * Segment / DomeSegments;
			const FVector Out(FMath::Cos(Angle) * Across, FMath::Sin(Angle) * Across, Up);
			Vertices.Add(DomeWeight > 0.f ? Out * Ring.Radius : FVector::ZeroVector);
			Normals.Add(Out);
			UV.Add(FVector2D(float(Segment) / DomeSegments, float(Row) / DomeRows));
			Colors.Add(FLinearColor(DomeColor.R, DomeColor.G, DomeColor.B, Alpha));
			Tangents.Add(FProcMeshTangent(FVector(-FMath::Sin(Angle), FMath::Cos(Angle), 0.f), false));
			if (bCreate && Row < DomeRows && Segment < DomeSegments)
			{
				const int32 A = Row * (DomeSegments + 1) + Segment;
				const int32 B = A + DomeSegments + 1;
				Triangles.Append({A, B, A + 1, A + 1, B, B + 1});
			}
		}
	}
	if (bCreate)
	{
		Mesh->CreateMeshSection_LinearColor(1, Vertices, Triangles, Normals, UV, Colors, Tangents, false);
		Mesh->SetMaterial(1, WindDomeMaterial.LoadSynchronous());
	}
	else
	{
		Mesh->UpdateMeshSection_LinearColor(1, Vertices, Normals, UV, Colors, Tangents);
	}
}

void UknightGameplayAbility_JanhyangResonance::UpdateBodyGlow(float Delta)
{
	USkeletalMeshComponent* const Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr;
	if (!Mesh) return;
	if (!bOverlaySet)
	{
		UMaterialInterface* const Overlay = BodyGlowOverlay.LoadSynchronous();
		if (!Overlay) return;
		PreviousOverlay = Mesh->GetOverlayMaterial();
		BodyGlow = UMaterialInstanceDynamic::Create(Overlay, this);
		BodyGlow->SetVectorParameterValue(TEXT("ColorGlowRim(RF)"), BodyGlowColor);
		Mesh->SetOverlayMaterial(BodyGlow);
		bOverlaySet = true;
	}
	// A faint rim all the time; it fills up through each windup and bursts on the release.
	float Fill = 0.f;
	if (Stage == EknightResonanceStage::Wingbeat && ReleaseIndex == 0 && WaveNumber > 0)
	{
		const FResonancePulse& Pulse = Pulses[WaveNumber - 1];
		Fill = FMath::Square(FMath::Clamp(StageTime * Pulse.WindupRate / FirstImpact(Pulse.Kind), 0.f, 1.f));
	}
	else if (Stage == EknightResonanceStage::GrandResonance)
	{
		Fill = FMath::Clamp(StageTime / (RoarStart + RoarImpact), 0.f, 1.f);
	}
	else if (bFinalGathering && !bFinalScreamed)
	{
		Fill = FMath::Clamp((MusicTime() - FinalGatherAt) / Bar, 0.f, 1.f);
	}
	GlowFlash = FMath::Max(GlowFlash - Delta * 3.f, 0.f);
	const float Glow = FMath::Max(Fill * .75f, GlowFlash);
	BodyGlow->SetScalarParameterValue(TEXT("RimBoost(RF)"), FMath::Lerp(260.f, 2000.f, Glow));
	BodyGlow->SetScalarParameterValue(TEXT("_VfxMix"), FMath::Lerp(.55f, 1.f, Glow));
}

void UknightGameplayAbility_JanhyangResonance::RestoreBodyGlow()
{
	if (!bOverlaySet) return;
	if (USkeletalMeshComponent* const Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr) Mesh->SetOverlayMaterial(PreviousOverlay);
	PreviousOverlay = nullptr;
	BodyGlow = nullptr;
	bOverlaySet = false;
}

void UknightGameplayAbility_JanhyangResonance::UpdateEdgeWarning(const FRing* Approaching, float Ahead)
{
	const APawn* Player = Target();
	const auto* PC = Player ? Cast<APlayerController>(Player->GetController()) : nullptr;
	UPrimitiveComponent* const Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr;
	if (!Player || !PC || !Mesh) return;
	FVector Location = Player->GetActorLocation();
	float Strength = 0.f;
	float Rear = 0.f;
	if (Approaching && !Approaching->bHarmless && Ahead > 0.f && Ahead < EdgeWarningRange)
	{
		// The nearest point of the ring front, so the glow sits on the side the ring comes from.
		const FVector Toward = (Approaching->Origin - Location).GetSafeNormal2D() * (Approaching->bInward ? -1.f : 1.f);
		Location += Toward * Ahead;
		Strength = 1.f - Ahead / EdgeWarningRange;
		const FVector Forward = PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraRotation().Vector().GetSafeNormal2D() : Player->GetActorForwardVector();
		Rear = FVector::DotProduct(Forward, Toward) < -.2f ? Strength : 0.f;
	}
	if (Strength <= 0.f && !bEdgeWarning) return;
	bEdgeWarning = Strength > 0.f;
	AknightPlayerCameraManager::ForEachLocalCamera(Boss.Get(), [&](AknightPlayerCameraManager& Camera)
	{
		Camera.SetDarknessWarning(Mesh, Location, Strength, Rear);
	});
}

void UknightGameplayAbility_JanhyangResonance::GrandBeat(int32 Beat)
{
	OnGrandBeat.Broadcast(Beat);
	// A heavy war drum, a semitone deeper on each beat. The player stands 20-50 m off, where a sound on the boss is lost to
	// distance, so the drum plays flat (no attenuation) for the whole arena. The drum sits around 43 Hz, which small
	// speakers cannot play, so a layer one octave up gives it a body.
	if (USoundBase* const Drum = DrumSound.Get(); Drum && GetWorld()->GetNetMode() != NM_DedicatedServer)
	{
		const float Pitch = Beat == 1 ? 1.f : Beat == 2 ? .94f : .89f;
		UGameplayStatics::SpawnSound2D(this, Drum, DrumVolume, Pitch);
		if (DrumBodyVolume > 0.f) UGameplayStatics::SpawnSound2D(this, Drum, DrumBodyVolume, Pitch * 2.f);
	}
	// The whole body flares on the beat and a thick ring runs out over the water: felt and seen, never a hit.
	SpawnEffect(GrandBeatEffect, Boss->GetActorLocation(), Boss->GetActorRotation());
	LaunchHarmlessRing(BossGround(), 9000.f, 3500.f, false);
	ShakeAll(Beat == 3 ? .6f : .9f);
	// Each strike lifts the dark for a blink, a little more each beat, building to the scream.
	USkeletalMeshComponent* const Mesh = Boss->GetMesh();
	const float Lift = Beat == 1 ? .35f : Beat == 2 ? .5f : .25f;
	AknightPlayerCameraManager::ForEachLocalCamera(Boss.Get(), [Mesh, Lift](AknightPlayerCameraManager& Camera)
	{
		Camera.FlashDarkness(Mesh, Lift, .35f);
	});
}

void UknightGameplayAbility_JanhyangResonance::ScreamPresentation()
{
	EndSilence();
	// Harder than the Heukgwan blast: the last cry of the fight.
	ShakeAll(2.6f);
	// The scream lays the whole arena bare, and the dark does not come back: the storm and the ringing music are the
	// afterglow.
	USkeletalMeshComponent* const Mesh = Boss->GetMesh();
	AknightPlayerCameraManager::ForEachLocalCamera(Boss.Get(), [Mesh](AknightPlayerCameraManager& Camera)
	{
		Camera.FlashDarkness(Mesh, 1.f, 1.8f);
	});
	LaunchScreamWave(true);
	ScreamFxLeft = 3.5f;
	FinaleAge = 0.f;
	NextAftershock = .3f;
	if (UClass* const Class = StormClass.LoadSynchronous(); Class && GetWorld()->GetNetMode() != NM_DedicatedServer
		&& UknightCombatLibrary::GetEffectsQualityLevel() >= 3)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Storm = GetWorld()->SpawnActor<AActor>(Class, FTransform(BossGround() + FVector::UpVector * 400.f), Params);
		if (AKnightSandstorm* const Sand = Cast<AKnightSandstorm>(Storm.Get()))
		{
			// Dust only (no fog handed over): a gale blown out from Janhyang toward the player.
			const APawn* const Player = Target();
			Sand->WindDirection = Player ? (Player->GetActorLocation() - Boss->GetActorLocation()).GetSafeNormal2D() : Boss->GetActorForwardVector();
			Sand->WindSpeed = 1200.f;
			Sand->GustStrength = 1.f;
			Sand->DustAmount = 2.f;
			Sand->DustSize = 2.6f;
			Sand->FogTint = StormTint;
			Sand->CoverageExtent = FVector(9000.f, 9000.f, 1800.f);
			Sand->Intensity = 0.f;
			Sand->ApplySettings();
		}
	}
	if (USoundBase* const Gust = StormSound.LoadSynchronous(); Gust && GetWorld()->GetNetMode() != NM_DedicatedServer)
	{
		StormAudio = UGameplayStatics::SpawnSound2D(this, Gust, 1.4f, .8f, 0.f, nullptr, false, false);
	}
}

float UknightGameplayAbility_JanhyangResonance::MusicTime() const
{
	const UWorld* const World = GetWorld();
	const float Estimate = FinaleMusicStart + (World ? float(World->GetAudioTimeSeconds() - MusicStartedAt) : 0.f);
	return Estimate + MusicDrift - FinaleBeatOffset;
}

void UknightGameplayAbility_JanhyangResonance::HandleMusicPlayback(const UAudioComponent* Component, const USoundWave* Wave, float Percent)
{
	const UWorld* const World = GetWorld();
	if (!World || !Wave || Wave->Duration <= 0.f || Component != FinaleAudio.Get()) return;
	// What the speakers play, against the clock estimate: the start can lag by the audio thread's latency.
	const float Played = Percent * Wave->Duration;
	const float Estimate = FinaleMusicStart + float(World->GetAudioTimeSeconds() - MusicStartedAt);
	const float Drift = Played - Estimate;
	if (FMath::Abs(Drift) > 1.f) return;
	MusicDrift = bMusicDriftKnown ? FMath::Lerp(MusicDrift, Drift, .1f) : Drift;
	bMusicDriftKnown = true;
}

void UknightGameplayAbility_JanhyangResonance::StopFollowingMusic()
{
	const UWorld* const World = GetWorld();
	if (auto* const Audio = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UknightAudioSubsystem>() : nullptr)
	{
		Audio->OnMusicPlaybackPercent.RemoveAll(this);
	}
	FinaleAudio.Reset();
}

bool UknightGameplayAbility_JanhyangResonance::WatchPause(float DeltaTime)
{
	const UWorld* const World = GetWorld();
	SetMusicPaused(World && World->IsPaused());
	return true;
}

void UknightGameplayAbility_JanhyangResonance::SetMusicPaused(bool bPause)
{
	if (bMusicPaused == bPause) return;
	bMusicPaused = bPause;
	// Both are 2D sounds, which the engine treats as UI sounds and keeps playing through a pause. The rings follow the
	// game clock, so the track must stop with it or every wave after the pause misses its beat.
	if (UAudioComponent* const Music = FinaleAudio.Get()) Music->SetPaused(bPause);
	if (UAudioComponent* const Gust = StormAudio.Get()) Gust->SetPaused(bPause);
}

void UknightGameplayAbility_JanhyangResonance::StartFinaleMusic()
{
	UWorld* const World = GetWorld();
	MusicStartedAt = World ? World->GetAudioTimeSeconds() : 0.;
	MusicDrift = 0.f;
	bMusicDriftKnown = false;
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;
	UknightAudioSubsystem* const Audio = World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UknightAudioSubsystem>() : nullptr;
	USoundBase* const Music = FinaleMusic.LoadSynchronous();
	// The fight's music crossfades into the Enrage piece's last section, so its climax and the end of the pattern meet.
	if (Audio && Music)
	{
		Audio->PlayMusic(Music, FinaleMusicFade, 0.f, FinaleMusicStart);
		FinaleAudio = Audio->GetMusicComponent();
		Audio->OnMusicPlaybackPercent.AddUObject(this, &ThisClass::HandleMusicPlayback);
	}
}

void UknightGameplayAbility_JanhyangResonance::BeginScreamVolley()
{
	// The third beat's cry is the first wave of the volley.
	VolleyIndex = 0;
	SetStage(EknightResonanceStage::ScreamVolley);
	ReleaseWaveEffect(Charge);
	LaunchScreamWave(false);
	++VolleyIndex;
	ShakeAll(1.2f);
	ScreamFxLeft = 1.f;
}

void UknightGameplayAbility_JanhyangResonance::UpdateScreamVolley()
{
	const float Now = MusicTime();
	// Each scream tears at the dark: it thins as the volley builds (and the wind domes show through it), and the last
	// scream lifts it completely.
	if (!bFinalScreamed)
	{
		const float Torn = FMath::Lerp(.3f, .6f, FMath::Clamp((Now - VolleyStartsAt) / (FinalScreamAt - VolleyStartsAt), 0.f, 1.f));
		USkeletalMeshComponent* const Mesh = Boss->GetMesh();
		AknightPlayerCameraManager::ForEachLocalCamera(Boss.Get(), [Mesh, Torn](AknightPlayerCameraManager& Camera)
		{
			Camera.FlashDarkness(Mesh, Torn, .25f);
		});
	}
	if (VolleyIndex < VolleyCount)
	{
		const float Next = VolleyTime(VolleyIndex);
		// The cry motion starts so its wings slam down on the beat.
		if (!bVolleyMotion && Now >= Next - FastImpact)
		{
			PlayMotion(FastMotion.LoadSynchronous());
			bVolleyMotion = true;
		}
		if (Now >= Next)
		{
			LaunchScreamWave(false);
			++VolleyIndex;
			bVolleyMotion = false;
		}
		return;
	}
	if (!bFinalGathering && Now >= FinalGatherAt)
	{
		// One empty bar: everything it has left gathers at the mouth.
		bFinalGathering = true;
		Charge = SpawnEffectAttached(ChargeEffect, MouthSocket);
		PlaySoundAttached(RallySound.Get(), .8f, 1.2f);
	}
	if (bFinalGathering && !bFinalScreamed)
	{
		if (UNiagaraComponent* const Gather = Charge.Get())
		{
			Gather->SetWorldScale3D(FVector(ChargeEffect.Scale * FMath::Lerp(1.f, 3.f, FMath::Clamp((Now - FinalGatherAt) / Bar, 0.f, 1.f))));
		}
	}
	if (!bFinalWarned && Now >= FinalScreamAt - RoarImpact)
	{
		// The roar's own notify lands on the scream; the parry cue flashes on the mouth just before it.
		bFinalWarned = true;
		PlayingMontage = RoarMotion.LoadSynchronous();
		Boss->PlayAnimMontage(PlayingMontage);
	}
	if (!FinalWarningId && Now >= FinalScreamAt - FinalWarningLead)
	{
		if (auto* const Warnings = GetWorld()->GetSubsystem<UknightAttackWarningSubsystem>())
		{
			FknightAttackWarningSettings Cue;
			Cue.bEnabled = true;
			Cue.bParryable = true;
			Cue.Socket = MouthSocket;
			Cue.EmberScale = 2.5f;
			FinalWarningId = Warnings->Start(Boss->GetMesh(), Cue, FinalWarningLead);
		}
	}
	if (Now >= FinalScreamAt - SilenceBeforeScream) StartSilence();
	if (!bFinalScreamed && Now >= FinalScreamAt)
	{
		bFinalScreamed = true;
		ReleaseWaveEffect(Charge);
		ScreamPresentation();
		SetStage(EknightResonanceStage::RoarRecovery);
	}
}

void UknightGameplayAbility_JanhyangResonance::LaunchScreamWave(bool bFinal)
{
	FRing& Ring = Rings.AddDefaulted_GetRef();
	Ring.Origin = Ring.Wall = Ring.Source = BossGround();
	Ring.Speed = bFinal ? FinalWaveSpeed : ScreamWaveSpeed;
	// Out to the far corners of the arena; nothing comes back.
	Ring.Reach = float(Arena.GetSize().Size2D());
	Ring.bScream = true;
	Ring.bFinal = bFinal;
	if (const APawn* const Player = Target())
	{
		const float Dist = FMath::Max(0.f, float(FVector::Dist2D(Ring.Origin, Player->GetActorLocation())) - ContactWidth(*Player));
		const float Beats = Dist / (NearArrivalBeats * MusicBeat) > MaxSteeredSpeed ? FarArrivalBeats : NearArrivalBeats;
		// Launched on a beat, so the arrival is a beat too.
		Ring.LastMusicTime = MusicTime();
		Ring.ArriveAt = bFinal ? FinalContactAt : VolleyTime(VolleyIndex) + Beats * MusicBeat;
	}
	UE_LOG(LogknightAI, Verbose, TEXT("Resonance scream wave %d%s at music %.2f (elapsed %.2f)"), VolleyIndex, bFinal ? TEXT(" FINAL") : TEXT(""), MusicTime(), Elapsed);
	StyleRing(Ring, false, false);
	UpdateRingWall(Ring);
	WaveOrigin = Ring.Origin;
	GlowFlash = 1.f;
	SpawnEffect(bFinal ? GrandBeatEffect : WingbeatEffect, Boss->GetActorLocation(), Boss->GetActorRotation());
	PlaySound(WaveSound.Get(), Ring.Origin, bFinal ? .6f : .85f, bFinal ? 2.f : 1.3f);
	if (bFinal) return;
	ShakeAll(.35f);
	USkeletalMeshComponent* const Mesh = Boss->GetMesh();
	AknightPlayerCameraManager::ForEachLocalCamera(Boss.Get(), [Mesh](AknightPlayerCameraManager& Camera)
	{
		Camera.FlashDarkness(Mesh, .3f, .25f);
	});
}

void UknightGameplayAbility_JanhyangResonance::UpdateFinale(float Delta)
{
	if (FinaleAge < 0.f) return;
	FinaleAge += Delta;
	if (FinaleAge >= 1.6f) SetDarkness(false);
	// The gale hits at once, holds while the cry tears past, and dies away with the music.
	const float Gale = FinaleAge < .3f ? FinaleAge / .3f : FinaleAge < 2.f ? 1.f : FMath::Max(0.f, 1.f - (FinaleAge - 2.f) / 4.f);
	if (AKnightSandstorm* const Sand = Cast<AKnightSandstorm>(Storm.Get()))
	{
		Sand->Intensity = 1.6f * Gale;
		Sand->ApplySettings();
	}
	if (UAudioComponent* const Gust = StormAudio.Get()) Gust->SetVolumeMultiplier(1.4f * Gale);
	// The picture grinds and shudders through the blast, then settles in fading aftershocks.
	if (FinaleAge < 2.4f)
	{
		AknightPlayerCameraManager::ForEachLocalCamera(Boss.Get(), [](AknightPlayerCameraManager& Camera) { Camera.HoldSonicJitter(); });
	}
	NextAftershock -= Delta;
	if (NextAftershock <= 0.f && FinaleAge < 3.f)
	{
		NextAftershock = .35f;
		ShakeAll(FMath::Lerp(.9f, .15f, FinaleAge / 3.f));
	}
	if (Gale <= 0.f && FinaleAge > 2.f) EndStorm();
}

void UknightGameplayAbility_JanhyangResonance::EndStorm()
{
	if (AActor* const Actor = Storm.Get()) Actor->Destroy();
	Storm.Reset();
	if (UAudioComponent* const Gust = StormAudio.Get()) Gust->FadeOut(.5f, 0.f);
	StormAudio.Reset();
}

void UknightGameplayAbility_JanhyangResonance::StartSilence()
{
	// Everything drops away for a moment so the scream lands on silence.
	if (bSilenced) return;
	if (!SilenceMix)
	{
		SilenceMix = NewObject<USoundMix>(this, TEXT("ResonanceSilence"));
		SilenceMix->FadeInTime = 0.f;
		SilenceMix->FadeOutTime = 0.f;
	}
	for (const TSoftObjectPtr<USoundClass>& Class : SilencedClasses)
	{
		if (USoundClass* const SoundClass = Class.LoadSynchronous())
		{
			UGameplayStatics::SetSoundMixClassOverride(this, SilenceMix, SoundClass, .05f, 1.f, .12f, true);
		}
	}
	UGameplayStatics::PushSoundMixModifier(this, SilenceMix);
	bSilenced = true;
}

void UknightGameplayAbility_JanhyangResonance::EndSilence()
{
	if (!bSilenced || !SilenceMix) return;
	for (const TSoftObjectPtr<USoundClass>& Class : SilencedClasses)
	{
		if (USoundClass* const SoundClass = Class.Get())
		{
			UGameplayStatics::ClearSoundMixClassOverride(this, SilenceMix, SoundClass, 0.f);
		}
	}
	UGameplayStatics::PopSoundMixModifier(this, SilenceMix);
	bSilenced = false;
}

void UknightGameplayAbility_JanhyangResonance::BeginFall()
{
	// Spent: no hit throws it down, it sinks slowly on tired wings while the music rings out.
	Hover->SetAirAlpha(0.f, DescentSeconds);
	PlayMotion(WingMotion.LoadSynchronous(), .55f);
	SetStage(EknightResonanceStage::Fall);
}

void UknightGameplayAbility_JanhyangResonance::Step()
{
	if (!Boss.IsValid() || !Hover.IsValid() || !Boss->CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Active))
	{
		K2_EndAbility();
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const float Delta = float(Now - LastTime) * Boss->CustomTimeDilation;
	LastTime = Now;
	if (Delta <= 0.f) return;
	const float Before = StageTime;
	StageTime += Delta;
	Elapsed += Delta;
	// Rings live apart from the stages so an outward ring and an echo can be on their way together.
	UpdateRings(Delta);
	UpdateWallCues();
	Arrivals.RemoveAll([this](float Arrival) { return Arrival < Elapsed - 3.f; });
	if (ScreamFxLeft > 0.f)
	{
		// The roar notify opens the screen ripple with its normal look; for the last cry it runs at full strength,
		// swirls the whole screen and pulls toward Janhyang. Applied every tick so it holds whenever the notify opens.
		ScreamFxLeft -= Delta;
		USkeletalMeshComponent* const Mesh = Boss->GetMesh();
		AknightPlayerCameraManager::ForEachLocalCamera(Boss.Get(), [Mesh](AknightPlayerCameraManager& Camera)
		{
			if (UknightCameraModifier_RoarShockwave* const Modifier = UknightCameraModifier_RoarShockwave::FindOrAdd(Camera))
			{
				Modifier->SetRoarStyle(Mesh, true, 2.f, .35f, FLinearColor(.45f, .3f, 1.f));
				Modifier->SetRoarStrength(Mesh, 2.5f);
				Modifier->SetRoarPull(Mesh, 1.5f, 20000.f, .15f);
			}
		});
	}
	if (Stage != EknightResonanceStage::Ascend && Stage != EknightResonanceStage::Fall) FaceTarget(Delta);
	UpdateBodyGlow(Delta);
	switch (Stage)
	{
	case EknightResonanceStage::Ascend:
	{
		const float Alpha = FMath::SmoothStep(0.f, 1.f, FMath::Min(StageTime / 1.6f, 1.f));
		FVector At = FMath::Lerp(Start, Center, Alpha);
		At.Z = Boss->GetActorLocation().Z; // The walking capsule follows the floor while the mesh flies.
		// No sweep: the player standing in the way would stop the boss short of the center the rings start from.
		Boss->SetActorLocation(At, false);
		if (StageTime >= 1.6f) TryStartWingbeat();
		break;
	}
	case EknightResonanceStage::Wingbeat:
	{
		const FResonancePulse& Pulse = Pulses[WaveNumber - 1];
		if (ReleaseIndex == 0)
		{
			const UAnimInstance* const Anim = Boss->GetMesh()->GetAnimInstance();
			const float Impact = FirstImpact(Pulse.Kind);
			const float ExpectedMotionTime = StageTime * Pulse.WindupRate;
			const float MotionTime = Anim && PlayingMontage && Anim->Montage_IsPlaying(PlayingMontage)
				? Anim->Montage_GetPosition(PlayingMontage)
				: ExpectedMotionTime;
			// Keep gameplay moving when an off-screen or server mesh does not advance the montage.
			if (MotionTime >= Impact || ExpectedMotionTime >= Impact + MaxWingSyncDelay) ReleaseRing(0);
		}
		else
		{
			// Second ring of the double: slow lift, then the stroke at full speed. The ring keeps the exact spacing the schedule reserved.
			SinceRelease += Delta;
			UAnimInstance* const Anim = Boss->GetMesh()->GetAnimInstance();
			if (Anim && PlayingMontage && Anim->Montage_GetPosition(PlayingMontage) >= DoubleTop)
			{
				Anim->Montage_SetPlayRate(PlayingMontage, 1.f);
			}
			if (SinceRelease >= DoubleSpacing) ReleaseRing(1);
		}
		break;
	}
	case EknightResonanceStage::Outward:
		TryStartWingbeat();
		break;
	case EknightResonanceStage::Relocate:
		UpdateRelocate();
		break;
	case EknightResonanceStage::Rally:
		if (StageTime >= RallySeconds / Pulses[WaveNumber - 1].WindupRate) SetStage(EknightResonanceStage::Outward);
		break;
	case EknightResonanceStage::GrandResonance:
	{
		// The grand beats follow the music itself, not the frame clock, so a long frame cannot push them off the beat.
		StageTime = MusicTime() - GrandStartsAt;
		const auto Crossed = [this, Before](float Time) { return Before < Time && StageTime >= Time; };
		if (Crossed(FirstStrike + (StrikeLow - StrikeStart))) GrandBeat(1);
		if (Crossed(SecondStrike))
		{
			PlayMotion(DoubleMotion.LoadSynchronous());
			if (UAnimInstance* const Anim = Boss->GetMesh()->GetAnimInstance(); Anim && PlayingMontage) Anim->Montage_SetPosition(PlayingMontage, StrikeStart);
		}
		if (Crossed(SecondStrike + (StrikeLow - StrikeStart))) GrandBeat(2);
		if (Crossed(RoarStart))
		{
			// The wings fold in and the cry gathers: the third beat.
			PlayingMontage = RoarMotion.LoadSynchronous();
			Boss->PlayAnimMontage(PlayingMontage);
			GrandBeat(3);
		}
		if (UNiagaraComponent* const Gather = Charge.Get())
		{
			// The mouth glow swells all through the grand resonance.
			Gather->SetWorldScale3D(FVector(ChargeEffect.Scale * FMath::Lerp(1.f, 2.2f, FMath::Clamp(StageTime / (RoarStart + RoarImpact), 0.f, 1.f))));
		}
		if (Crossed(RoarStart + RoarImpact)) BeginScreamVolley();
		break;
	}
	case EknightResonanceStage::ScreamVolley:
		UpdateScreamVolley();
		break;
	case EknightResonanceStage::RoarRecovery:
		if (StageTime >= 1.2f) BeginFall();
		break;
	case EknightResonanceStage::Fall:
		if (StageTime >= DescentSeconds)
		{
			bLanded = true;
			const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
			if (EffectsQuality >= 3)
			{
				SpawnEffect(LandEffect, Boss->GetActorLocation());
			}
			else if (EffectsQuality >= 1)
			{
				FknightResonanceEffect ScaledLand = LandEffect;
				ScaledLand.Scale *= (EffectsQuality == 1 ? 0.55f : 0.80f);
				SpawnEffect(ScaledLand, Boss->GetActorLocation());
			}
			PlaySound(LandSound.Get(), Boss->GetActorLocation(), .8f, 1.6f);
			Boss->FinishFinalUltimate();
			K2_EndAbility();
		}
		break;
	default: break;
	}
	UpdateFinale(Delta);
	UpdateEcho();
}

void UknightGameplayAbility_JanhyangResonance::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (!IsEndAbilityValid(Handle, ActorInfo)) return;
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(Clock);
	FTSTicker::GetCoreTicker().RemoveTicker(PauseWatch);
	PauseWatch.Reset();
	StopPresentation();
	if (Boss.IsValid() && PlayingMontage) Boss->StopAnimMontage(PlayingMontage);
	if (Hover.IsValid() && Boss.IsValid() && Stage != EknightResonanceStage::Inactive)
	{
		const auto* Air = Boss->FindComponentByClass<UknightMonsterAirTurnComponent>();
		Hover->SetAirborne(Air && Air->IsAirborne(), 0.f);
	}
	PlayingMontage = nullptr;
	Hover.Reset();
	Boss.Reset();
	SetStage(EknightResonanceStage::Inactive);
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

FVector UknightGameplayAbility_JanhyangResonance::GroundAt(const FVector& Location) const
{
	return FVector(Location.X, Location.Y, Center.Z);
}

void UknightGameplayAbility_JanhyangResonance::SetDarkness(bool bOn)
{
	if (bOn == bDarknessOn) return;
	UPrimitiveComponent* const Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr;
	AknightPlayerCameraManager::ForEachLocalCamera(GetAvatarActorFromActorInfo(), [Mesh, bOn](AknightPlayerCameraManager& Camera)
	{
		if (bOn)
		{
			Camera.StartDarkness(Mesh);
		}
		else
		{
			Camera.SetDarknessEcho(Mesh, FVector::ZeroVector, 0.f, 0.f, FLinearColor::Black);
			Camera.StopDarkness(Mesh);
		}
	});
	bDarknessOn = bOn;
}

void UknightGameplayAbility_JanhyangResonance::UpdateEcho()
{
	if (!bDarknessOn || !Boss.IsValid()) return;
	// The darkness shows one band: the ring about to reach the player, else the newest one, else a wall cue.
	const APawn* Player = Target();
	const FRing* Focus = nullptr;
	float Nearest = MAX_flt;
	for (const FRing& Ring : Rings)
	{
		const float Ahead = Player ? FrontAhead(Ring, Player->GetActorLocation()) : 0.f;
		if (Ahead >= -300.f && Ahead < Nearest)
		{
			Nearest = Ahead;
			Focus = &Ring;
		}
	}
	UpdateEdgeWarning(Focus, Nearest);
	if (!Focus && !Rings.IsEmpty()) Focus = &Rings.Last();
	FVector Origin = GroundAt(WaveOrigin);
	float Radius = 0.f;
	float Strength = 0.f;
	FLinearColor Tint = OutwardTint;
	if (Focus)
	{
		WaveOrigin = Focus->Origin;
		WaveRadius = Focus->Radius;
		Origin = GroundAt(Focus->Origin);
		Radius = Focus->Radius;
		Strength = 1.f;
		Tint = Focus->bScream ? ScreamTint : Focus->bEcho ? EchoTint : OutwardTint;
	}
	else if (!WallCues.IsEmpty())
	{
		// 암전에서 벽 예고만 보이도록 발원점의 작은 영역을 미리 드러낸다.
		Origin = GroundAt(WallCues.Last().Wall);
		Radius = 700.f;
		Strength = .75f;
		Tint = EchoTint;
	}
	UPrimitiveComponent* const Mesh = Boss->GetMesh();
	AknightPlayerCameraManager::ForEachLocalCamera(Boss.Get(), [&](AknightPlayerCameraManager& Camera)
	{
		Camera.SetDarknessEcho(Mesh, Origin, Radius, Strength, Tint);
	});
}

namespace
{
	UNiagaraComponent* StartEffect(UNiagaraComponent* Component, const FknightResonanceEffect& Effect)
	{
		if (Component && !Effect.OnlyEmitters.IsEmpty())
		{
			for (const FNiagaraEmitterHandle& Handle : Effect.System->GetEmitterHandles())
			{
				Component->SetEmitterEnable(Handle.GetName(), Effect.OnlyEmitters.Contains(Handle.GetName()));
			}
		}
		if (Component) Component->Activate(true);
		return Component;
	}
}

UNiagaraComponent* UknightGameplayAbility_JanhyangResonance::SpawnEffect(const FknightResonanceEffect& Effect, const FVector& Location, const FRotator& Rotation)
{
	UNiagaraSystem* const System = Effect.System.Get();
	if (!System || !GetWorld()) return nullptr;
	UNiagaraComponent* const Component = StartEffect(UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), System, Location, Rotation,
		FVector(Effect.Scale), true, false, ENCPoolMethod::None, false), Effect);
	if (Component) Effects.Add(Component);
	return Component;
}

UNiagaraComponent* UknightGameplayAbility_JanhyangResonance::SpawnEffectAttached(const FknightResonanceEffect& Effect, FName Socket)
{
	UNiagaraSystem* const System = Effect.System.Get();
	USkeletalMeshComponent* const Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr;
	if (!System || !Mesh) return nullptr;
	UNiagaraComponent* const Component = StartEffect(UNiagaraFunctionLibrary::SpawnSystemAttached(System, Mesh, Socket, FVector::ZeroVector,
		FRotator::ZeroRotator, FVector(Effect.Scale), EAttachLocation::SnapToTarget, true, ENCPoolMethod::None, false, false), Effect);
	if (Component) Effects.Add(Component);
	return Component;
}

UAudioComponent* UknightGameplayAbility_JanhyangResonance::PlaySound(USoundBase* Sound, const FVector& Location, float Pitch, float Volume)
{
	UAudioComponent* const Audio = Sound ? UGameplayStatics::SpawnSoundAtLocation(this, Sound, Location, FRotator::ZeroRotator, Volume, Pitch) : nullptr;
	if (Audio) Sounds.Add(Audio);
	return Audio;
}

UAudioComponent* UknightGameplayAbility_JanhyangResonance::PlaySoundAttached(USoundBase* Sound, float Pitch, float Volume)
{
	UAudioComponent* const Audio = Sound && Boss.IsValid()
		? UGameplayStatics::SpawnSoundAttached(Sound, Boss->GetMesh(), NAME_None, FVector::ZeroVector, EAttachLocation::KeepRelativeOffset, false, Volume, Pitch)
		: nullptr;
	if (Audio) Sounds.Add(Audio);
	return Audio;
}

void UknightGameplayAbility_JanhyangResonance::ReleaseWaveEffect(TWeakObjectPtr<UNiagaraComponent>& Effect)
{
	if (UNiagaraComponent* const Ring = Effect.Get())
	{
		// 외부 팩 효과 중에는 스스로 끝나지 않는 것이 있어 바로 끈다. 어둠 속 음파 띠가 대신 서서히 사라진다.
		Ring->DeactivateImmediate();
	}
	Effect.Reset();
}

void UknightGameplayAbility_JanhyangResonance::StopPresentation()
{
	UpdateEdgeWarning(nullptr, 0.f);
	SetDarkness(false);
	ClearRings();
	EndSilence();
	RestoreBodyGlow();
	ScreamFxLeft = 0.f;
	SetMusicPaused(false);
	EndStorm();
	StopFollowingMusic();
	FinaleAge = -1.f;
	if (FinalWarningId)
	{
		if (auto* const Warnings = GetWorld() ? GetWorld()->GetSubsystem<UknightAttackWarningSubsystem>() : nullptr) Warnings->Stop(FinalWarningId);
		FinalWarningId = 0;
	}
	// 바닥에 내려앉아 정상으로 끝나면 남은 효과·소리는 끝까지 둔다. 그 밖에(레이드 실패, 보스 제거) 끊기면 모두 끈다.
	const bool bFinished = Stage == EknightResonanceStage::Fall && bLanded;
	for (const TWeakObjectPtr<UNiagaraComponent>& Effect : Effects)
	{
		if (UNiagaraComponent* const Component = Effect.Get(); Component && !bFinished)
		{
			Component->DeactivateImmediate();
		}
	}
	for (const TWeakObjectPtr<UAudioComponent>& Sound : Sounds)
	{
		if (UAudioComponent* const Audio = Sound.Get(); Audio && !bFinished)
		{
			Audio->FadeOut(SoundFadeOutTime, 0.f);
		}
	}
	Effects.Reset();
	Sounds.Reset();
	Charge.Reset();
}
