#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterRockThrow.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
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
	if (!TestNotNull(TEXT("Boss"), Boss) || !TestNotNull(TEXT("Floor"), Floor)) return false;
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
	auto ThrowRock = [&](const TCHAR* SourceName, float Y, E Expected)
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
		if (!TestTrue(TEXT("Rock launched"), Throw->LaunchRock(*Boss, *Rock, FVector(400, Y, 0), *Source))) return;
		ExpectLanding(TEXT("No landing pulse on launch"), E::Count);
		RockActor->Tick(5.f);
		ExpectLanding(SourceName, Expected);
		if (IsValid(Rock) && !Rock->IsActorBeingDestroyed()) Rock->Destroy();
	};
	ThrowRock(TEXT("GA_Heukgwan_RockThrow"), -1000, E::HeukgwanRockThrow);
	ThrowRock(TEXT("GA_Heukgwan_WindLeapRock"), 0, E::HeukgwanWindLeapRock);
	ThrowRock(TEXT("GA_Heukgwan_RockBarrage"), 1000, E::Count);
	ThrowRock(TEXT("GA_Heukgwan_RockThrow"), 10000, E::Count);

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
	return true;
}
#endif
