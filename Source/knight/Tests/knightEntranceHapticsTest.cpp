#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AbilitySystemComponent.h"
#include "CineCameraActor.h"
#include "CineCameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/ForceFeedbackEffect.h"
#include "GameFramework/PlayerController.h"
#include "KnightCombatHaptics.h"
#include "knightCharacter.h"
#include "Misc/ScopeExit.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "Raid/knightRaidIntroDefinition.h"
#include "Raid/knightRaidIntroDirector.h"
#include "System/knightGameplayTags.h"
#include "Tutorial/KnightTutorialEntrance.h"
#include "Tutorial/knightTutorialMonsterComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKnightEntranceHapticsTest, "Knight.Combat.Haptics.EntranceRoars",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKnightEntranceHapticsTest::RunTest(const FString& Parameters)
{
	using E = EKnightHapticEvent;
	UKnightHapticProfile* Profile = FKnightCombatHaptics::LoadProfile();
	if (!TestNotNull(TEXT("Combat profile"), Profile) ||
		!TestEqual(TEXT("Complete profile"), Profile->Entries.Num(), static_cast<int32>(E::Count))) return false;
	const auto Original = Profile->Entries;
	ON_SCOPE_EXIT { Profile->Entries = Original; };
	for (E Event : { E::JanyeolRoar, E::JanhyangRoar, E::HeukgwanRoar, E::MinotaurRoar })
	{
		auto& Settings = Profile->Entries[static_cast<int32>(Event)];
		Settings.Strength = 1.f;
		Settings.Duration = .01f * (1 + static_cast<int32>(Event));
	}

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.OwningGameInstance = Instance;
	World->SetGameInstance(Instance);
	Context.SetCurrentWorld(World);
	ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); };
	World->InitializeActorsForPlay(FURL());
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APlayerController* PC = World->SpawnActor<APlayerController>(Spawn);
	UClass* PlayerClass = LoadClass<AknightCharacter>(nullptr, TEXT("/Game/Knight/Blueprints/Character/BP_Knight.BP_Knight_C"));
	if (!TestNotNull(TEXT("Playable knight class"), PlayerClass)) return false;
	AknightCharacter* Player = World->SpawnActor<AknightCharacter>(PlayerClass, FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
	if (!TestNotNull(TEXT("Controller"), PC) || !TestNotNull(TEXT("Player pawn"), Player)) return false;
	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	LocalPlayer->PlayerController = PC;
	PC->Player = LocalPlayer;
	PC->bForceFeedbackEnabled = true;
	PC->SetPawn(Player);
	Player->APawn::PossessedBy(PC);
	ON_SCOPE_EXIT { PC->Player = nullptr; PC->ActiveForceFeedbackEffects.Reset(); };
	// The cinematic intentionally runs without a game viewport or hardware output.
	AddExpectedMessagePlain(TEXT("No game viewport was found."), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);

	auto SpawnBoss = [&](const TCHAR* Name)
	{
		const FString Path = FString::Printf(TEXT("/Game/Knight/Creatures/%s/BP_%s.BP_%s_C"), Name, Name, Name);
		UClass* Class = LoadClass<AknightMonsterCharacterBase>(nullptr, *Path);
		return Class ? World->SpawnActor<AknightMonsterCharacterBase>(Class, FVector(1200, 0, 300), FRotator::ZeroRotator, Spawn) : nullptr;
	};
	auto ExpectRoar = [&](const FString& Stage, E Event)
	{
		const auto& Effects = PC->ActiveForceFeedbackEffects;
		if (TestEqual(Stage, Effects.Num(), Event == E::Count ? 0 : 1) && !Effects.IsEmpty()
			&& TestNotNull(Stage, Effects[0].ForceFeedbackEffect.Get()))
		{
			TestEqual(Stage, Effects[0].ForceFeedbackEffect->Duration, Profile->Entries[static_cast<int32>(Event)].Duration);
		}
		PC->ActiveForceFeedbackEffects.Reset();
	};
	auto CheckRaid = [&](const TCHAR* Name, E Event)
	{
		AknightMonsterCharacterBase* Boss = SpawnBoss(Name);
		const FString Path = FString::Printf(TEXT("/Game/Knight/Cinematics/Intros/DA_Intro_%s.DA_Intro_%s"), Name, Name);
		const UknightRaidIntroDefinition* Asset = LoadObject<UknightRaidIntroDefinition>(nullptr, *Path);
		if (!TestNotNull(Name, Boss) || !TestNotNull(Path, Asset)) return;
		// A mixer clock may be running in a desktop editor. Drive the unchanged roar track on game time.
		auto* Definition = DuplicateObject<UknightRaidIntroDefinition>(Asset, GetTransientPackage());
		Definition->LandingSound = nullptr;
		auto Start = [&]()
		{
			auto* Director = World->SpawnActor<AknightRaidIntroDirector>(Spawn);
			if (!TestNotNull(TEXT("Raid director"), Director) ||
				!TestTrue(Name, Director->Start(*Boss, *PC, *Definition, Boss->GetActorTransform()))) return static_cast<AknightRaidIntroDirector*>(nullptr);
			return Director;
		};
		const FString Label(Name);
		auto* Skipped = Start();
		if (!Skipped) return;
		Skipped->Tick(.01f);
		Skipped->Skip();
		Skipped->Tick(Definition->ReturnDuration + .01f);
		ExpectRoar(Label + TEXT(" skipped before the roar"), E::Count);
		auto* Interrupted = Start();
		if (!Interrupted) return;
		if (!Definition->Flight)
		{
			const ACineCameraActor* Shot = Cast<ACineCameraActor>(PC->GetViewTarget());
			if (!TestNotNull(Label + TEXT(" uses the opening Cine Camera"), Shot)) return;
			const UCineCameraComponent* Lens = Shot->GetCineCameraComponent();
			const float FirstFrame = Lens->GetHorizontalFieldOfView();
			TestTrue(Label + TEXT(" starts inside the authored opening lens range"),
				FMath::Abs(FirstFrame - Definition->FieldOfView) <= 5.05f);
			Interrupted->Tick(.10f);
			TestTrue(Label + TEXT(" holds its opening composition without a snap zoom"),
				FMath::Abs(Lens->GetHorizontalFieldOfView() - FirstFrame) < 5.f);
		}
		Interrupted->Stop(false);
		Interrupted->Tick(60.f);
		ExpectRoar(Label + TEXT(" stopped before the roar"), E::Count);
		Interrupted->Destroy();
		auto* Director = Start();
		if (!Director) return;
		const float CueTime = Definition->CloseDuration + Definition->TravelDuration() + Definition->SoundDelay;
		Director->Tick(CueTime - .01f);
		ExpectRoar(Label + TEXT(" before the voice"), E::Count);
		Director->Tick(.02f);
		ExpectRoar(Label + TEXT(" voice onset"), Event);
		Director->Tick(Definition->RoarDuration + .02f);
		Director->Tick(Definition->ReturnDuration + .02f);
		ExpectRoar(Label + TEXT(" return to combat"), E::Count);
		Boss->Destroy();
	};
	CheckRaid(TEXT("Janyeol"), E::JanyeolRoar);
	CheckRaid(TEXT("Janhyang"), E::JanhyangRoar);
	CheckRaid(TEXT("Heukgwan"), E::HeukgwanRoar);

	AknightMonsterCharacterBase* Trainer = SpawnBoss(TEXT("Minotaur"));
	if (!TestNotNull(TEXT("Tutorial trainer"), Trainer)) return false;
	if (!TestNotNull(TEXT("Tutorial player camera manager"), PC->PlayerCameraManager.Get())) return false;
	if (!Trainer->HasActorBegunPlay()) Trainer->DispatchBeginPlay();
	auto* Practice = Trainer->FindComponentByClass<UknightTutorialMonsterComponent>();
	if (!TestNotNull(TEXT("Tutorial practice component"), Practice)) return false;
	Practice->PrepareForBriefing();
	auto StartTutorial = [&]()
	{
		auto* Entrance = NewObject<UKnightTutorialEntrance>(Trainer);
		Entrance->RegisterComponent();
		return Entrance->Start(*PC, *Trainer) ? Entrance : nullptr;
	};
	auto* Aborted = StartTutorial();
	if (!TestNotNull(TEXT("Abortable tutorial entrance"), Aborted)) return false;
	static_cast<UActorComponent*>(Aborted)->TickComponent(.1f, LEVELTICK_All, nullptr);
	Aborted->Abort();
	TestFalse(TEXT("Aborting clears the entrance fade"), PC->PlayerCameraManager->bEnableFading);
	static_cast<UActorComponent*>(Aborted)->TickComponent(60.f, LEVELTICK_All, nullptr);
	ExpectRoar(TEXT("Tutorial aborted before the roar"), E::Count);

	auto* Entrance = StartTutorial();
	if (!TestNotNull(TEXT("Tutorial entrance"), Entrance)) return false;
	UActorComponent* Track = Entrance;
	AActor* OriginalView = PC->GetViewTarget();
	auto Advance = [&](float Dt) { Track->TickComponent(Dt, LEVELTICK_All, nullptr); };
	auto IsCovered = [&]() { return PC->PlayerCameraManager->bEnableFading && PC->PlayerCameraManager->FadeAmount == 1.f; };
	Advance(.2f);
	TestTrue(TEXT("First foot is heard on the clear gameplay view"), !PC->PlayerCameraManager->bEnableFading && PC->GetViewTarget() == OriginalView);
	Advance(1.f);
	TestTrue(TEXT("Entry covers the gameplay view even on a long frame"), IsCovered() && PC->GetViewTarget() == OriginalView);
	Advance(1.f);
	TestTrue(TEXT("Entry cuts to the feet under full black"), IsCovered() && PC->GetViewTarget()->ActorHasTag(TEXT("Tutorial.MinotaurCamera")));
	Advance(1.f);
	TestFalse(TEXT("Walk starts with a clear camera"), PC->PlayerCameraManager->bEnableFading);
	Track->TickComponent(Entrance->GetWalkDuration(), LEVELTICK_All, nullptr);
	ExpectRoar(TEXT("Tutorial walk"), E::Count);
	Advance(.5f);
	ExpectRoar(TEXT("Camera rises before the threat"), E::Count);
	Advance(Entrance->GetRoarStartSeconds() - Entrance->GetElapsedSeconds() + .05f);
	ExpectRoar(TEXT("Tutorial roar onset"), E::MinotaurRoar);
	Track->TickComponent(.1f, LEVELTICK_All, nullptr);
	Track->TickComponent(10.f, LEVELTICK_All, nullptr);
	TestTrue(TEXT("Return covers the cinematic view before cutting"), IsCovered() && PC->GetViewTarget()->ActorHasTag(TEXT("Tutorial.MinotaurCamera")));
	Advance(1.f);
	TestTrue(TEXT("Return cuts to the player under full black"), IsCovered() && PC->GetViewTarget() == OriginalView);
	Advance(1.f);
	TestFalse(TEXT("Combat starts with a clear camera"), PC->PlayerCameraManager->bEnableFading);
	TestFalse(TEXT("Tutorial cinematic completed"), Entrance->IsPlaying());
	ExpectRoar(TEXT("Tutorial roar tail and exit"), E::Count);
	TestFalse(TEXT("Same visit cannot replay the entrance"), Entrance->Start(*PC, *Trainer));
	int32 EngageRoars = 0;
	auto& OnEngaged = Trainer->GetAbilitySystemComponent()->GenericGameplayEventCallbacks.FindOrAdd(knightGameplayTags::Event_Monster_Engaged);
	const FDelegateHandle Listening = OnEngaged.AddLambda([&](const FGameplayEventData*) { ++EngageRoars; });
	Practice->BeginFreePractice(true);
	Practice->EngagePlayer(*Player);
	TestTrue(TEXT("Trainer engaged the player"), Trainer->GetTargetingComponent()->GetCurrentTarget() == Player);
	TestEqual(TEXT("Entering combat does not start a second encounter roar"), EngageRoars, 0);
	OnEngaged.Remove(Listening);
	ExpectRoar(TEXT("Tutorial-to-combat handoff"), E::Count);
	return true;
}
#endif
