#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterRockThrow.h"
#include "Combat/KnightHapticsBridge.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/ForceFeedbackEffect.h"
#include "GameFramework/PlayerController.h"
#include "KnightCombatHaptics.h"
#include "Misc/ScopeExit.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterSpikeProjectile.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKnightMonsterHapticsLandingTest, "Knight.Combat.Haptics.MonsterLandings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKnightMonsterHapticsLandingTest::RunTest(const FString& Parameters)
{
	using E = EKnightHapticEvent;
	UKnightHapticProfile* Profile = FKnightCombatHaptics::LoadProfile();
	if (!TestNotNull(TEXT("Combat profile"), Profile) ||
		!TestEqual(TEXT("Complete profile"), Profile->Entries.Num(), static_cast<int32>(E::Count))) return false;
	const TArray<FKnightHapticSettings> Original = Profile->Entries;
	ON_SCOPE_EXIT { Profile->Entries = Original; };
	for (E Event : { E::HeukgwanRockThrow, E::HeukgwanWindLeapRock, E::JanyeolBackSpike })
	{
		FKnightHapticSettings& Settings = Profile->Entries[static_cast<int32>(Event)];
		Settings.Strength = 1.f;
		Settings.Duration = (1 + static_cast<int32>(Event)) * .01f;
	}
	FKnightHapticSettings& ThrowSettings = Profile->Entries[static_cast<int32>(E::HeukgwanRockThrow)];
	FKnightHapticSettings& LeapSettings = Profile->Entries[static_cast<int32>(E::HeukgwanWindLeapRock)];
	AddInfo(FString::Printf(TEXT("Authored rock distances in meters: RockThrow %.2f/%.2f, WindLeapRock %.2f/%.2f"),
		ThrowSettings.FullStrengthDistanceMeters, ThrowSettings.CutoffDistanceMeters,
		LeapSettings.FullStrengthDistanceMeters, LeapSettings.CutoffDistanceMeters));
	const FKnightHapticSettings Defaults;
	TestEqual(TEXT("Default full strength radius in meters"), Defaults.FullStrengthDistanceMeters, 3.f);
	TestEqual(TEXT("Default cutoff radius in meters"), Defaults.CutoffDistanceMeters, 15.f);
	for (FKnightHapticSettings* Settings : { &ThrowSettings, &LeapSettings })
	{
		Settings->FullStrengthDistanceMeters = Defaults.FullStrengthDistanceMeters;
		Settings->CutoffDistanceMeters = Defaults.CutoffDistanceMeters;
	}

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); };
	World->InitializeActorsForPlay(FURL());
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APlayerController* PC = World->SpawnActor<APlayerController>(Spawn);
	UClass* BossClass = LoadClass<AknightMonsterCharacterBase>(nullptr, TEXT("/Game/Knight/Creatures/Heukgwan/BP_Heukgwan.BP_Heukgwan_C"));
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("Controller"), PC) || !TestNotNull(TEXT("Boss class"), BossClass) ||
		!TestNotNull(TEXT("Rock mesh"), Cube)) return false;
	PC->Player = NewObject<ULocalPlayer>(GEngine);
	PC->bForceFeedbackEnabled = true;
	ON_SCOPE_EXIT { PC->ActiveForceFeedbackEffects.Reset(); PC->Player = nullptr; };
	AknightMonsterCharacterBase* Boss = World->SpawnActor<AknightMonsterCharacterBase>(BossClass, FVector(-5000, 0, 500), FRotator::ZeroRotator, Spawn);
	AActor* Floor = World->SpawnActor<AActor>(Spawn);
	ACharacter* Listener = World->SpawnActor<ACharacter>(FVector(100, 0, 100), FRotator::ZeroRotator, Spawn);
	if (!TestNotNull(TEXT("Boss"), Boss) || !TestNotNull(TEXT("Floor"), Floor) || !TestNotNull(TEXT("Listener"), Listener)) return false;
	Listener->SetActorEnableCollision(false);
	PC->SetPawn(Listener);
	Listener->APawn::PossessedBy(PC);
	UBoxComponent* FloorBox = NewObject<UBoxComponent>(Floor);
	Floor->SetRootComponent(FloorBox);
	FloorBox->SetBoxExtent(FVector(3000, 3000, 10));
	FloorBox->SetCollisionProfileName(TEXT("BlockAll"));
	FloorBox->SetHiddenInGame(false);
	FloorBox->RegisterComponent();

	auto ExpectLanding = [this, PC, Profile](const TCHAR* Name, E Expected)
	{
		const auto& Effects = PC->ActiveForceFeedbackEffects;
		if (TestEqual(Name, Effects.Num(), Expected == E::Count ? 0 : 1) && !Effects.IsEmpty()
			&& TestNotNull(Name, Effects[0].ForceFeedbackEffect.Get()))
		{
			TestEqual(Name, Effects[0].ForceFeedbackEffect->Duration, Profile->Entries[static_cast<int32>(Expected)].Duration);
		}
		PC->ActiveForceFeedbackEffects.Reset();
	};
	auto ThrowRock = [&](const TCHAR* SourceName, float Y, E Expected, bool bOverFloor = true)
	{
		const FString SourcePath = FString::Printf(TEXT("/Game/Knight/Creatures/Heukgwan/Abilities/%s.%s_C"), SourceName, SourceName);
		UClass* SourceClass = LoadClass<UGameplayAbility>(nullptr, *SourcePath);
		const FVector Start(0, Y, 1200);
		AknightMonsterCrystal* Rock = World->SpawnActor<AknightMonsterCrystal>(Start, FRotator::ZeroRotator, Spawn);
		if (!TestNotNull(*SourcePath, SourceClass) || !TestNotNull(TEXT("Rock"), Rock)) return;
		Rock->FindComponentByClass<UStaticMeshComponent>()->SetStaticMesh(Cube);
		FknightThrownRockForm Form;
		Rock->BeginForm(Start, nullptr, 20.f, Form);
		// Use the public virtual actor entry point without ticking the controller or physical hardware.
		AActor* RockActor = Rock;
		RockActor->Tick(Form.FormTime + .1f);
		if (!TestTrue(TEXT("Rock reached aiming phase"), Rock->IsReadyToLaunch())) return;
		const UGameplayAbility* Source = SourceClass->GetDefaultObject<UGameplayAbility>();
		const auto* Throw = GetDefault<UknightGameplayAbility_MonsterRockThrow>();
		const FVector Aim(400, Y, 0);
		FVector TraceStart, Landing;
		const bool bHasGround = Rock->PredictThrowLanding(Aim, Throw->GetRockImpact(), TraceStart, Landing);
		if (!TestEqual(TEXT("Rock trajectory crosses the test floor"), bHasGround, bOverFloor)) return;
		if (bHasGround)
		{
			TestNearlyEqual(TEXT("Surface intersection is at top of floor"), Landing.Z, 10.);
			TestNearlyEqual(TEXT("Surface intersection is in the chosen lane"), Landing.Y, static_cast<double>(Y));
			if (Expected != E::Count)
			{
				TestTrue(TEXT("Audible impact is in the listener's range"), FVector::Distance(Listener->GetNavAgentLocation(), Landing) < 1500.);
			}
		}
		if (!TestTrue(TEXT("Rock launched"), Throw->LaunchRock(*Boss, *Rock, Aim, *Source))) return;
		ExpectLanding(TEXT("No landing pulse on launch"), E::Count);
		RockActor->Tick(5.f);
		ExpectLanding(SourceName, Expected);
		if (bHasGround)
		{
			RockActor->Tick(5.f); // Finish settling so the actor origin is at the embedded base.
			const FVector RestLocation = Landing - FVector::UpVector * Throw->GetRockImpact().EmbedDepth;
			TestTrue(TEXT("Rock settled at the predicted impact"), Rock->GetActorLocation().Equals(RestLocation, 1.f));
		}
		if (IsValid(Rock) && !Rock->IsActorBeingDestroyed()) Rock->Destroy();
	};
	ThrowRock(TEXT("GA_Heukgwan_RockThrow"), -1000, E::HeukgwanRockThrow);
	ThrowRock(TEXT("GA_Heukgwan_WindLeapRock"), 0, E::HeukgwanWindLeapRock);
	ThrowRock(TEXT("GA_Heukgwan_RockThrow"), 2400, E::Count); // Lands on the floor, beyond the listener's cutoff.
	ThrowRock(TEXT("GA_Heukgwan_RockBarrage"), 1000, E::Count);
	ThrowRock(TEXT("GA_Heukgwan_RockThrow"), 10000, E::Count, false);

	const FVector PillarStart(0, 500, 1200);
	AknightMonsterCrystal* Pillar = World->SpawnActor<AknightMonsterCrystal>(PillarStart, FRotator::ZeroRotator, Spawn);
	if (!TestNotNull(TEXT("Finale pillar"), Pillar)) return false;
	Pillar->SetOwner(Boss);
	Pillar->FindComponentByClass<UStaticMeshComponent>()->SetStaticMesh(Cube);
	Pillar->BeginForm(PillarStart, nullptr, 20.f, FknightThrownRockForm());
	if (!TestTrue(TEXT("Finale starts scripted flight"),
		Pillar->LaunchCollapsePillar(FVector(400, 500, 10), FknightThrownRockImpact()))) return false;
	const FVector LaunchPosition = Pillar->GetActorLocation();
	static_cast<AActor*>(Pillar)->Tick(5.f);
	TestTrue(TEXT("Ordinary flight tick leaves finale pillar in place"), Pillar->GetActorLocation().Equals(LaunchPosition, 1.f));
	Pillar->AdvanceCollapsePillar(.5f);
	TestTrue(TEXT("Finale advances pillar on its own clock"), FVector::Dist(Pillar->GetActorLocation(), LaunchPosition) > 100.);
	Pillar->AdvanceCollapsePillar(1.f);
	ExpectLanding(TEXT("Finale pillar does not play a ranged rock cue"), E::Count);
	Pillar->Destroy();

	auto DropSpike = [&](bool bBackSpike, bool bOverFloor)
	{
		const FVector Start(0, bOverFloor ? 0.f : 10000.f, 600);
		AknightMonsterSpikeProjectile* Spike = World->SpawnActor<AknightMonsterSpikeProjectile>(Start, FRotator::ZeroRotator, Spawn);
		if (!TestNotNull(TEXT("Spike"), Spike)) return;
		FknightSpikeImpact Impact;
		Impact.bPlayBackSpikeHaptic = bBackSpike;
		Impact.ResolveLanding(World, Boss, Start, 170.f);
		TestEqual(TEXT("Spike ground trace"), Impact.bHasLandingSurface, bOverFloor);
		if (!bOverFloor) TestEqual(TEXT("Spike still lands at the fallback height"), Impact.Landing.Z, 170.);
		FknightSpikeFall Fall;
		Spike->LaunchDown(Boss, FknightMeleeHitParams(), Impact, Fall, nullptr);
		Spike->Tick(.01f);
		ExpectLanding(TEXT("Falling spike"), E::Count);
		Spike->Tick(Fall.FallTime);
		ExpectLanding(TEXT("Spike landing"), bBackSpike && bOverFloor ? E::JanyeolBackSpike : E::Count);
		TestTrue(TEXT("Spike reached its authored destination"), Spike->GetActorLocation().Equals(Impact.Landing, .01));
		Spike->Tick(.01f);
		ExpectLanding(TEXT("Embedded spike"), E::Count);
	};
	DropSpike(true, true);
	DropSpike(true, true);
	DropSpike(false, true);
	DropSpike(true, false);

	ThrowSettings.Pattern = EKnightHapticPattern::HeavyImpact;
	ThrowSettings.Strength = .8f;
	LeapSettings.Pattern = EKnightHapticPattern::Pulse;
	LeapSettings.Strength = .6f;
	const FVector Feet = Listener->GetNavAgentLocation();
	auto LandAt = [&](E Event, const FVector& OffsetMeters)
	{
		UKnightHapticsBridge::PlayRockLanding(Boss, Event, Feet + OffsetMeters * 100.);
	};
	auto& Effects = PC->ActiveForceFeedbackEffects;
	for (const float DistanceMeters : { 0.f, 3.f, 6.f, 9.f, 12.f, 15.f, 18.f })
	{
		LandAt(E::HeukgwanRockThrow, FVector(0, 0, DistanceMeters));
		const FString Label = FString::Printf(TEXT("Rock landing at %.0f m"), DistanceMeters);
		if (DistanceMeters >= 15.f)
		{
			TestEqual(Label, Effects.Num(), 0);
		}
		else if (TestEqual(Label, Effects.Num(), 1))
		{
			Effects[0].PlayTime = 0.f;
			FForceFeedbackValues Onset;
			Effects[0].GetValues(Onset);
			const float Expected = .8f * FMath::Min(1.f, (15.f - DistanceMeters) / 12.f);
			TestNearlyEqual(Label + TEXT(" large motor"), Onset.LeftLarge, Expected);
			TestNearlyEqual(Label + TEXT(" small motor"), Onset.LeftSmall, Expected * .72f);
		}
		Effects.Reset();
	}

	LeapSettings.FullStrengthDistanceMeters = 9.f;
	LeapSettings.CutoffDistanceMeters = 21.f;
	LandAt(E::HeukgwanRockThrow, FVector(9, 0, 0));    // 50% of heavy impact
	LandAt(E::HeukgwanRockThrow, FVector(12, 0, 0));   // 25% of another heavy impact
	LandAt(E::HeukgwanWindLeapRock, FVector(9, 0, 0)); // 100% of the independently tuned pulse
	LandAt(E::HeukgwanRockThrow, FVector(20, 0, 0));   // Does not stop or replace another rock
	if (!TestEqual(TEXT("Three overlapping in-range rocks remain active"), Effects.Num(), 3)) return false;
	FForceFeedbackValues Mixed;
	for (FActiveForceFeedbackEffect& Active : Effects)
	{
		Active.PlayTime = 0.f;
		Active.GetValues(Mixed);
	}
	TestNearlyEqual(TEXT("Nearer normal rock supplies stronger large motor"), Mixed.LeftLarge, .4f);
	TestNearlyEqual(TEXT("Leap rock supplies stronger small motor"), Mixed.LeftSmall, .6f);
	TestEqual(TEXT("Playing rocks preserves authored strength"), ThrowSettings.Strength, .8f);

	auto& DamageSettings = Profile->Entries[static_cast<int32>(E::Damaged)];
	DamageSettings.Pattern = EKnightHapticPattern::Pulse;
	DamageSettings.Strength = .9f;
	DamageSettings.Duration = .1f;
	UKnightHapticsBridge::PlayDefense(Listener, Boss, E::Damaged);
	if (!TestEqual(TEXT("Damage can play alongside rock landings"), Effects.Num(), 4)) return false;
	Effects.Last().PlayTime = 0.f;
	FForceFeedbackValues DamageOnset;
	Effects.Last().GetValues(DamageOnset);
	TestNearlyEqual(TEXT("Damage retains full authored strength with a distant attacker"), DamageOnset.LeftSmall, .9f);
	return true;
}
#endif
