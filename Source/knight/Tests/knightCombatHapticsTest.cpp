#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AbilitySystem/Abilities/knightGameplayAbility_WeaponSkill.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Damage.h"
#include "AbilitySystem/Effects/knightGameplayEffect_DamageTick.h"
#include "AbilitySystem/Effects/knightGameplayEffect_TrueDamage.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "AbilitySystem/knightAbilitySet.h"
#include "Abilities/GameplayAbility.h"
#include "Animation/ActiveMontageInstanceScope.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifyQueue.h"
#include "Animation/knightAnimNotify_GroundImpact.h"
#include "Animation/knightAnimNotify_KnightKnockdownImpact.h"
#include "Combat/KnightHapticsBridge.h"
#include "Combat/knightCombatLibrary.h"
#include "Dev/KnightCoreInterfaceProbe.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/ForceFeedbackEffect.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "KnightCombatHaptics.h"
#include "knightCharacter.h"
#include "Misc/ScopeExit.h"
#include "System/knightGameplayTags.h"
#include "TimerManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightCombatHapticsRoutingTest, "Knight.Combat.Haptics.ResolvedCombat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightCombatHapticsRoutingTest::RunTest(const FString& Parameters)
{
	using E = EKnightHapticEvent;
	UKnightHapticProfile* Profile = FKnightCombatHaptics::LoadProfile();
	if (!TestNotNull(TEXT("Authored haptics profile"), Profile)
		|| !TestEqual(TEXT("Profile event count"), Profile->Entries.Num(), static_cast<int32>(E::Count)))
	{
		return false;
	}
	// Unique durations identify the event put in the controller queue even if a designer muted or retuned it.
	const TArray<FKnightHapticSettings> OriginalEntries = Profile->Entries;
	ON_SCOPE_EXIT { Profile->Entries = OriginalEntries; };
	for (int32 Index = 0; Index < Profile->Entries.Num(); ++Index)
	{
		Profile->Entries[Index].Duration = (Index + 1) * .01f;
		Profile->Entries[Index].Strength = 1.f;
		Profile->Entries[Index].Pattern = EKnightHapticPattern::Pulse;
	}

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Isolated combat world"), World)) return false;
	ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); };
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	// No game instance, save slots, viewport, player tick or physical controller output.
	UClass* KnightClass = LoadClass<AknightCharacter>(nullptr, TEXT("/Game/Knight/Blueprints/Character/BP_Knight.BP_Knight_C"));
	if (!TestNotNull(TEXT("Knight pawn class"), KnightClass)) return false;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AknightCharacter* Knight = World->SpawnActor<AknightCharacter>(KnightClass, FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
	APlayerController* PC = World->SpawnActor<APlayerController>(Spawn);
	AKnightCoreInterfaceProbe* Enemy = World->SpawnActor<AKnightCoreInterfaceProbe>(FVector(200.f, 0.f, 0.f), FRotator::ZeroRotator, Spawn);
	if (!TestNotNull(TEXT("Knight"), Knight) || !TestNotNull(TEXT("Controller"), PC) || !TestNotNull(TEXT("Combat target"), Enemy)) return false;
	PC->Player = NewObject<ULocalPlayer>(GEngine);
	ON_SCOPE_EXIT { PC->ActiveForceFeedbackEffects.Reset(); PC->Player = nullptr; };
	PC->SetPawn(Knight);
	static_cast<APawn*>(Knight)->APawn::PossessedBy(PC);
	UknightAbilitySystemComponent* PlayerASC = CastChecked<UknightAbilitySystemComponent>(Knight->GetAbilitySystemComponent());
	PlayerASC->InitAbilityActorInfo(Knight, Knight);
	PlayerASC->bSuppressGameplayCues = true;
	UknightCoreAttributeSet* Core = Cast<UknightCoreAttributeSet>(Knight->GetDefaultSubobjectByName(TEXT("CoreAttributeSet")));
	UKnightHapticsBridge* Bridge = Knight->FindComponentByClass<UKnightHapticsBridge>();
	if (!TestNotNull(TEXT("Knight attributes"), Core) || !TestNotNull(TEXT("Knight haptics component"), Bridge)) return false;
	PlayerASC->AddAttributeSetSubobject(Core);
	Bridge->BindDamageSource(*Core);
	UknightAbilitySystemComponent* EnemyASC = NewObject<UknightAbilitySystemComponent>(Enemy);
	EnemyASC->RegisterComponent();
	EnemyASC->InitAbilityActorInfo(Enemy, Enemy);
	EnemyASC->bSuppressGameplayCues = true;
	EnemyASC->AddAttributeSetSubobject(NewObject<UknightCoreAttributeSet>(Enemy));
	PlayerASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetGuardEfficiencyAttribute(), 1.f);

	auto ExpectPulse = [this, PC, Profile](const TCHAR* Name, E Event)
	{
		const auto& Effects = PC->ActiveForceFeedbackEffects;
		if (TestEqual(FString::Printf(TEXT("%s: exactly one pulse"), Name), Effects.Num(), 1)
			&& TestNotNull(Name, Effects[0].ForceFeedbackEffect.Get()))
		{
			TestEqual(Name, Effects[0].ForceFeedbackEffect->Duration, Profile->Entries[static_cast<int32>(Event)].Duration);
		}
		PC->ActiveForceFeedbackEffects.Reset();
	};
	FknightMeleeHitParams Melee;
	Melee.DamageEffect = UknightGameplayEffect_Damage::StaticClass();
	Melee.BaseDamage = 8.f;
	Melee.MotionValue = Melee.PoiseDamage = Melee.HitStopDuration = Melee.ParryHitStopDuration = 0.f;
	auto Strike = [&Melee](AActor* Attacker, AActor* Target, const UGameplayAbility* Ability = nullptr)
	{
		FHitResult Hit(Target, nullptr, Target->GetActorLocation(), FVector::UpVector);
		Hit.TraceStart = Attacker->GetActorLocation();
		return UknightCombatLibrary::ApplyMeleeHit(Attacker, Hit, Melee, Ability);
	};
	const auto ResolveIncoming = [&](const TCHAR* Name, EknightHitOutcome Expected)
	{
		TestTrue(Name, Strike(Enemy, Knight) == Expected);
	};

	PlayerASC->AddLooseGameplayTag(knightGameplayTags::State_Invulnerable);
	ResolveIncoming(TEXT("Evade"), EknightHitOutcome::Evaded);
	PlayerASC->RemoveLooseGameplayTag(knightGameplayTags::State_Invulnerable);
	TestEqual(TEXT("Evade is silent"), PC->ActiveForceFeedbackEffects.Num(), 0);
	PlayerASC->AddLooseGameplayTag(knightGameplayTags::State_Guarding);
	PlayerASC->AddLooseGameplayTag(knightGameplayTags::State_Parrying);
	ResolveIncoming(TEXT("Perfect guard"), EknightHitOutcome::Parried);
	ExpectPulse(TEXT("Perfect guard pulse"), E::Parried);
	Melee.bCanBeParried = false;
	const float BeforeFailedParry = Core->GetHealth();
	ResolveIncoming(TEXT("Unparryable attack from the front falls back to guard"), EknightHitOutcome::Guarded);
	TestTrue(TEXT("Failed front parry took chip damage"), Core->GetHealth() < BeforeFailedParry);
	ExpectPulse(TEXT("Only the guard plays after a failed front parry"), E::Guarded);
	Enemy->SetActorLocation(Knight->GetActorLocation() - Knight->GetActorForwardVector() * 200.f);
	const float BeforeRearHit = Core->GetHealth();
	ResolveIncoming(TEXT("Unparryable attack from behind beats raised guard"), EknightHitOutcome::Hit);
	TestTrue(TEXT("Failed rear parry reduced HP"), Core->GetHealth() < BeforeRearHit);
	ExpectPulse(TEXT("Only damage plays after a failed rear parry"), E::Damaged);
	Enemy->SetActorLocation(Knight->GetActorLocation() + Knight->GetActorForwardVector() * 200.f);
	Melee.bCanBeParried = true;
	PlayerASC->RemoveLooseGameplayTag(knightGameplayTags::State_Parrying);
	const float BeforeChip = Core->GetHealth();
	ResolveIncoming(TEXT("Front guard"), EknightHitOutcome::Guarded);
	TestTrue(TEXT("The guarded hit did inflict chip damage"), Core->GetHealth() < BeforeChip);
	ExpectPulse(TEXT("Guard suppresses its own damage pulse"), E::Guarded);
	PlayerASC->RemoveLooseGameplayTag(knightGameplayTags::State_Guarding);
	ResolveIncoming(TEXT("Unblocked hit"), EknightHitOutcome::Hit);
	ExpectPulse(TEXT("Unblocked damage pulse"), E::Damaged);
	Melee.bKnockdown = true;
	ResolveIncoming(TEXT("Knockdown requested without a hit reaction ability"), EknightHitOutcome::Hit);
	ExpectPulse(TEXT("Unresolved knockdown preserves damage"), E::Damaged);
	Melee.bKnockdown = false;

	auto ApplyDirectDamage = [&](TSubclassOf<UGameplayEffect> Type)
	{
		FGameplayEffectSpecHandle Spec = EnemyASC->MakeOutgoingSpec(Type, 1.f, EnemyASC->MakeEffectContext());
		Spec.Data->SetSetByCallerMagnitude(knightGameplayTags::SetByCaller_Damage, 4.f);
		EnemyASC->ApplyGameplayEffectSpecToTarget(*Spec.Data, PlayerASC);
	};
	const float BeforeDirect = Core->GetHealth();
	ApplyDirectDamage(UknightGameplayEffect_TrueDamage::StaticClass());
	TestTrue(TEXT("Direct effect reduced HP"), Core->GetHealth() < BeforeDirect);
	ExpectPulse(TEXT("Direct instant damage pulse"), E::Damaged);
	{
		const FGameplayEffectContextHandle OtherHit = EnemyASC->MakeEffectContext();
		FKnightHapticKnockdownScope Scope(Knight, OtherHit.Get());
		FKnightHapticKnockdownScope::ConfirmMontageStarted(Knight, OtherHit.Get());
		ApplyDirectDamage(UknightGameplayEffect_TrueDamage::StaticClass());
		ExpectPulse(TEXT("An unrelated instant damage context is independent"), E::Damaged);
	}
	const float BeforeTick = Core->GetHealth();
	ApplyDirectDamage(UknightGameplayEffect_DamageTick::StaticClass());
	// The timer manager may defer a newly scheduled periodic execution to the next engine frame.
	for (int32 Frame = 0; Frame < 2 && Core->GetHealth() == BeforeTick; ++Frame)
	{
		++GFrameCounter;
		World->GetTimerManager().Tick(.001f);
	}
	TestTrue(TEXT("Periodic execution reduced HP"), Core->GetHealth() < BeforeTick);
	TestEqual(TEXT("Periodic HP loss is silent"), PC->ActiveForceFeedbackEffects.Num(), 0);

	auto Grant = [&](const TCHAR* Path) -> UGameplayAbility*
	{
		UClass* Class = LoadClass<UGameplayAbility>(nullptr, Path);
		if (!Class) return nullptr;
		const FGameplayAbilitySpecHandle Handle = PlayerASC->GiveAbility(FGameplayAbilitySpec(Class, 1));
		const FGameplayAbilitySpec* Spec = PlayerASC->FindAbilitySpecFromHandle(Handle);
		return Spec ? Spec->GetPrimaryInstance() : nullptr;
	};
	UGameplayAbility* Light = Grant(TEXT("/Game/Knight/Abilities/GA_Knight_Attack_1.GA_Knight_Attack_1_C"));
	UGameplayAbility* Counter = Grant(TEXT("/Game/Knight/Abilities/GA_Knight_ParryCounter.GA_Knight_ParryCounter_C"));
	if (!TestNotNull(TEXT("Instanced light attack"), Light) || !TestNotNull(TEXT("Instanced counter"), Counter)) return false;
	TestEqual(TEXT("Arming an attack without a contact is silent"), PC->ActiveForceFeedbackEffects.Num(), 0);
	TestTrue(TEXT("A trace without a target is ignored"),
		UknightCombatLibrary::ApplyMeleeHit(Knight, FHitResult(), Melee, Light) == EknightHitOutcome::Ignored);
	TestEqual(TEXT("A trace without a target is silent"), PC->ActiveForceFeedbackEffects.Num(), 0);
	EnemyASC->AddLooseGameplayTag(knightGameplayTags::State_Invulnerable);
	TestTrue(TEXT("Outgoing attack evaded"), Strike(Knight, Enemy, Light) == EknightHitOutcome::Evaded);
	TestEqual(TEXT("Evaded outgoing attack is silent"), PC->ActiveForceFeedbackEffects.Num(), 0);
	EnemyASC->RemoveLooseGameplayTag(knightGameplayTags::State_Invulnerable);
	Strike(Knight, Enemy, Light);
	Strike(Knight, Enemy, Light);
	ExpectPulse(TEXT("One-handed hit coalesces duplicate contact"), E::Light1H1);
	PlayerASC->AddLooseGameplayTag(knightGameplayTags::State_Stance_TwoHanded);
	Strike(Knight, Enemy, Light);
	ExpectPulse(TEXT("Two-handed hit"), E::Light2H1);
	Strike(Knight, Enemy, Counter);
	ExpectPulse(TEXT("Counter contact is separate from the earlier parry"), E::Counter2H);

	struct FWeapon
	{
		const TCHAR* Folder;
		const TCHAR* Name;
		E OneHanded;
		E TwoHanded;
	};
	const FWeapon Weapons[] = {
		{TEXT("Danjeol"), TEXT("Danjeol"), E::Danjeol1H, E::Danjeol2H},
		{TEXT("JanyeolGreatsword"), TEXT("Janyeol"), E::Janyeol1H, E::Janyeol2H},
		{TEXT("JanhyangGreatsword"), TEXT("Janhyang"), E::Janhyang1H, E::Janhyang2H},
		{TEXT("HeukgwanGreatsword"), TEXT("Heukgwan"), E::Heukgwan1H, E::Heukgwan2H}
	};
	for (const FWeapon& Weapon : Weapons)
	{
		const FString Path = FString::Printf(TEXT("/Game/Knight/Character/Knights/Weapons/%s/DA_Knight_Weapon_%s_AbilitySet.DA_Knight_Weapon_%s_AbilitySet"),
			Weapon.Folder, Weapon.Name, Weapon.Name);
		const UknightAbilitySet* AbilitySet = LoadObject<UknightAbilitySet>(nullptr, *Path);
		if (!TestNotNull(Path, AbilitySet)) continue;
		FknightAbilitySet_GrantedHandles Granted;
		AbilitySet->GiveToAbilitySystem(PlayerASC, &Granted, Knight);
		for (const EknightSkillStance Stance : { EknightSkillStance::OneHanded, EknightSkillStance::TwoHanded })
		{
			const bool bTwoHanded = Stance == EknightSkillStance::TwoHanded;
			PlayerASC->SetLooseGameplayTagCount(knightGameplayTags::State_Stance_TwoHanded, bTwoHanded ? 1 : 0);
			const UknightGameplayAbility_WeaponSkill* Skill = UknightGameplayAbility_WeaponSkill::GetSkillForStance(PlayerASC, Stance);
			const FString Label = FString::Printf(TEXT("%s %s equipped skill"), Weapon.Name, bTwoHanded ? TEXT("2H") : TEXT("1H"));
			if (!TestNotNull(Label, Skill)) continue;
			EnemyASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetHealthAttribute(), 100.f);
			TestTrue(Label, Strike(Knight, Enemy, Skill) == EknightHitOutcome::Hit);
			ExpectPulse(*Label, bTwoHanded ? Weapon.TwoHanded : Weapon.OneHanded);
		}
		Granted.TakeFromAbilitySystem(PlayerASC);
	}

	AActor* Floor = World->SpawnActor<AActor>(Spawn);
	UBoxComponent* FloorBox = NewObject<UBoxComponent>(Floor);
	Floor->SetRootComponent(FloorBox);
	FloorBox->SetBoxExtent(FVector(300.f, 300.f, 10.f));
	FloorBox->SetCollisionProfileName(TEXT("BlockAll"));
	FloorBox->SetWorldLocation(Knight->GetActorLocation() - FVector(0.f, 0.f, Knight->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 12.f));
	FloorBox->RegisterComponent();
	UCharacterMovementComponent* Movement = Knight->GetCharacterMovement();
	Movement->SetMovementMode(MOVE_Walking);
	PlayerASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetHealthAttribute(), 100.f);
	UGameplayAbility* HitReact = Grant(TEXT("/Game/Knight/Abilities/GA_Knight_HitReact.GA_Knight_HitReact_C"));
	UGameplayAbility* Roll = Grant(TEXT("/Game/Knight/Abilities/GA_Knight_BoostDash.GA_Knight_BoostDash_C"));
	if (!TestNotNull(TEXT("Hit reaction ability"), HitReact) || !TestNotNull(TEXT("Roll ability"), Roll)) return false;

	auto CurrentMarker = [&](UClass* NotifyClass, float ExpectedTime, FAnimNotifyEventReference& Reference) -> UAnimNotify*
	{
		UAnimMontage* Montage = PlayerASC->GetCurrentMontage();
		if (!TestNotNull(TEXT("Active gameplay montage"), Montage)) return nullptr;
		UAnimInstance* Anim = Knight->GetMesh()->GetAnimInstance();
		FAnimMontageInstance* Instance = Anim ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
		const FAnimNotifyEvent* Marker = Montage->Notifies.FindByPredicate([&](const FAnimNotifyEvent& Candidate)
		{
			return Candidate.Notify && Candidate.Notify->IsA(NotifyClass);
		});
		if (!TestNotNull(TEXT("Montage instance"), Instance) || !TestNotNull(TEXT("Authored contact marker"), Marker)) return nullptr;
		TestTrue(TEXT("Authored contact time"), FMath::IsNearlyEqual(Marker->GetTime(), ExpectedTime, .0001f));
		Reference = FAnimNotifyEventReference(Marker, Montage);
		Reference.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(Instance->GetInstanceID());
		return Marker->Notify;
	};
	Melee.bKnockdown = true;
	ResolveIncoming(TEXT("Resolved knockdown"), EknightHitOutcome::Hit);
	TestEqual(TEXT("A confirmed knockdown waits for contact"), PC->ActiveForceFeedbackEffects.Num(), 0);
	FAnimNotifyEventReference OldDown;
	UAnimNotify* DownMarker = CurrentMarker(UknightAnimNotify_KnightKnockdownImpact::StaticClass(), 41.f / 60.f, OldDown);
	if (!DownMarker) return false;
	UAnimMontage* DownMontage = PlayerASC->GetCurrentMontage();
	// A second hit while grounded does not start a new knockdown.
	ResolveIncoming(TEXT("Separate hit against a downed knight"), EknightHitOutcome::Hit);
	ExpectPulse(TEXT("An additional hit keeps its damage pulse"), E::Damaged);
	PlayerASC->CancelAbilityHandle(HitReact->GetCurrentAbilitySpecHandle());
	DownMarker->Notify(Knight->GetMesh(), DownMontage, OldDown);
	TestEqual(TEXT("Interrupted knockdown stays silent"), PC->ActiveForceFeedbackEffects.Num(), 0);
	ResolveIncoming(TEXT("Next knockdown"), EknightHitOutcome::Hit);
	FAnimNotifyEventReference NewDown;
	DownMarker = CurrentMarker(UknightAnimNotify_KnightKnockdownImpact::StaticClass(), 41.f / 60.f, NewDown);
	if (!DownMarker) return false;
	DownMarker->Notify(Knight->GetMesh(), DownMontage, OldDown);
	TestEqual(TEXT("Previous instance of same down montage is silent"), PC->ActiveForceFeedbackEffects.Num(), 0);
	const FVector GroundedAt = Knight->GetActorLocation();
	Knight->SetActorLocation(GroundedAt + FVector(1000.f, 0.f, 0.f));
	DownMarker->Notify(Knight->GetMesh(), DownMontage, NewDown);
	TestEqual(TEXT("Down marker over a ledge is silent"), PC->ActiveForceFeedbackEffects.Num(), 0);
	Knight->SetActorLocation(GroundedAt);
	DownMarker->Notify(Knight->GetMesh(), DownMontage, NewDown);
	DownMarker->Notify(Knight->GetMesh(), DownMontage, NewDown);
	ExpectPulse(TEXT("Down floor marker plays once"), E::KnightKnockdown);
	PlayerASC->CancelAbilityHandle(HitReact->GetCurrentAbilitySpecHandle());

	Movement->AddInputVector(Knight->GetActorForwardVector(), true);
	Movement->ConsumeInputVector();
	if (!TestTrue(TEXT("Activate grounded roll"), PlayerASC->TryActivateAbilityByClass(Roll->GetClass()))) return false;
	TestEqual(TEXT("Roll waits for floor contact"), PC->ActiveForceFeedbackEffects.Num(), 0);
	FAnimNotifyEventReference RollReference;
	UAnimNotify* RollMarker = CurrentMarker(UknightAnimNotify_GroundImpact::StaticClass(), .340f, RollReference);
	if (!RollMarker) return false;
	UAnimMontage* RollMontage = PlayerASC->GetCurrentMontage();
	RollMarker->Notify(Knight->GetMesh(), RollMontage, RollReference);
	RollMarker->Notify(Knight->GetMesh(), RollMontage, RollReference);
	ExpectPulse(TEXT("Roll body contact plays once"), E::KnightRoll);
	PlayerASC->CancelAbilityHandle(Roll->GetCurrentAbilitySpecHandle());
	PlayerASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetHealthAttribute(), 1.f);
	ResolveIncoming(TEXT("Lethal knockdown attack"), EknightHitOutcome::Hit);
	TestEqual(TEXT("Lethal hit exhausted health"), Core->GetHealth(), 0.f);
	ExpectPulse(TEXT("Lethal hit preserves the original damage pulse"), E::Damaged);
	return true;
}
#endif
