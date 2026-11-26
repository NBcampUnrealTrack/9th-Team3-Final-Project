#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AbilitySystem/Abilities/knightGameplayAbility_HeavyAttack.h"
#include "AbilitySystem/Attributes/knightAttributeSet.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/ForceFeedbackEffect.h"
#include "GameFramework/PlayerController.h"
#include "KnightCombatHaptics.h"
#include "Misc/ScopeExit.h"
#include "System/knightGameplayTags.h"
#include "TimerManager.h"
#include "UObject/UnrealType.h"
#include "knightCharacter.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKnightChargeHapticsTest, "Knight.Combat.Haptics.ChargeInput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKnightChargeHapticsTest::RunTest(const FString& Parameters)
{
	using E = EKnightHapticEvent;
	UKnightHapticProfile* Profile = FKnightCombatHaptics::LoadProfile();
	if (!TestNotNull(TEXT("Combat haptic profile"), Profile) ||
		!TestEqual(TEXT("Current profile layout"), Profile->Entries.Num(), static_cast<int32>(E::Count))) return false;
	const auto SavedEntries = Profile->Entries;
	ON_SCOPE_EXIT { Profile->Entries = SavedEntries; };
	for (E Event : {E::ChargeHold1H, E::ChargeHold2H, E::ChargeFull1H, E::ChargeFull2H, E::Guarded})
	{
		auto& Settings = Profile->Entries[static_cast<int32>(Event)];
		Settings.MinStrength = .05f;
		Settings.Strength = .65f;
		Settings.Duration = .01f * (1 + static_cast<int32>(Event));
	}

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Charge test world"), World)) return false;
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); };
	World->InitializeActorsForPlay(FURL());
	UClass* KnightClass = LoadClass<AknightCharacter>(nullptr, TEXT("/Game/Knight/Blueprints/Character/BP_Knight.BP_Knight_C"));
	UClass* HeavyClass = LoadClass<UknightGameplayAbility_HeavyAttack>(nullptr, TEXT("/Game/Knight/Abilities/GA_Knight_HeavyAttack.GA_Knight_HeavyAttack_C"));
	if (!TestNotNull(TEXT("Knight class"), KnightClass) || !TestNotNull(TEXT("Charge ability"), HeavyClass)) return false;
	AknightCharacter* Knight = World->SpawnActor<AknightCharacter>(KnightClass);
	APlayerController* PC = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("Knight"), Knight) || !TestNotNull(TEXT("Local controller"), PC)) return false;
	PC->Player = NewObject<ULocalPlayer>(GEngine);
	PC->bForceFeedbackEnabled = true;
	ON_SCOPE_EXIT { PC->ActiveForceFeedbackEffects.Reset(); PC->Player = nullptr; };
	PC->SetPawn(Knight);
	Knight->APawn::PossessedBy(PC);
	auto* ASC = CastChecked<UknightAbilitySystemComponent>(Knight->GetAbilitySystemComponent());
	ASC->InitAbilityActorInfo(Knight, Knight);
	ASC->bSuppressGameplayCues = true;
	const FGameplayTag Input = knightGameplayTags::InputTag_Attack_Secondary;
	FGameplayAbilitySpec Spec(HeavyClass, 1);
	Spec.GetDynamicSpecSourceTags().AddTag(Input);
	const FGameplayAbilitySpecHandle Handle = ASC->GiveAbility(Spec);
	const FGameplayAbilitySpec* Granted = ASC->FindAbilitySpecFromHandle(Handle);
	auto* Heavy = Granted ? Cast<UknightGameplayAbility_HeavyAttack>(Granted->GetPrimaryInstance()) : nullptr;
	if (!TestNotNull(TEXT("Instanced heavy attack"), Heavy)) return false;
	ON_SCOPE_EXIT { ASC->ClearAbility(Handle); };
	// Use known time windows on this test instance. In particular, tactile feedback must work with visual effects disabled.
	const auto* VisualEffects = FindFProperty<FBoolProperty>(HeavyClass, TEXT("bPlayChargeEffects"));
	const auto* Threshold = FindFProperty<FFloatProperty>(HeavyClass, TEXT("HoldThreshold"));
	const auto* MaxTime = FindFProperty<FFloatProperty>(HeavyClass, TEXT("MaxChargeTime"));
	const auto* OnPress = FindFProperty<FBoolProperty>(HeavyClass, TEXT("bChargeOnPress"));
	if (!TestTrue(TEXT("Charge timing and presentation settings exist"), VisualEffects && Threshold && MaxTime && OnPress)) return false;
	VisualEffects->SetPropertyValue_InContainer(Heavy, false);
	Threshold->SetPropertyValue_InContainer(Heavy, .2f);
	MaxTime->SetPropertyValue_InContainer(Heavy, 1.f);
	auto Press = [&]() { ASC->AbilityInputTagPressed(Input); ASC->ProcessAbilityInput(0.f, false); };
	auto Release = [&]() { ASC->AbilityInputTagReleased(Input); ASC->ProcessAbilityInput(0.f, false); };
	auto Advance = [&](int32 Steps)
	{
		// Advance the clocks used by the ability, without ticking the controller/physical device.
		for (int32 Index = 0; Index < Steps; ++Index)
		{
			++GFrameCounter;
			World->TimeSeconds += .025;
			World->GetTimerManager().Tick(.025f);
		}
	};
	auto& Effects = PC->ActiveForceFeedbackEffects;
	for (bool bTwoHanded : {false, true})
	{
		// Exercise both the immediate-charge and tap-combo input modes.
		OnPress->SetPropertyValue_InContainer(Heavy, !bTwoHanded);
		ASC->SetLooseGameplayTagCount(knightGameplayTags::State_Stance_TwoHanded, bTwoHanded ? 1 : 0);
		if (ASC->HasAttributeSetForAttribute(UknightAttributeSet::GetBoostGaugeAttribute()))
			ASC->SetNumericAttributeBase(UknightAttributeSet::GetBoostGaugeAttribute(), 100.f);

		Press();
		if (!TestTrue(TEXT("Actual secondary input activates the ability"), Heavy->IsActive())) return false;
		Advance(2);
		TestTrue(TEXT("Short press is silent"), Effects.IsEmpty());
		Release();
		ASC->CancelAbilityHandle(Handle);
		Advance(12);
		TestTrue(TEXT("Tap leaves no delayed hold or full cue"), Effects.IsEmpty());

		Press();
		Advance(16);
		if (!TestEqual(TEXT("Actual charge starts one ramp"), Effects.Num(), 1)) return false;
		auto* Ramp = Effects[0].ForceFeedbackEffect.Get();
		if (!TestNotNull(TEXT("Charge ramp"), Ramp) || !TestEqual(TEXT("Large and small motors"), Ramp->ChannelDetails.Num(), 2)) return false;
		const auto* Curve = Ramp->ChannelDetails[0].Curve.GetRichCurveConst();
		TestTrue(TEXT("Motor grows as time held increases"), Curve->Eval(Ramp->Duration * .75f) > Curve->Eval(Ramp->Duration * .25f));
		const float PeakLarge = Curve->Eval(Ramp->Duration);
		const float PeakSmall = Ramp->ChannelDetails[1].Curve.GetRichCurveConst()->Eval(Ramp->Duration);
		TestTrue(TEXT("One-handed ramp emphasizes small motor; two-handed emphasizes large"), bTwoHanded ? PeakLarge > PeakSmall : PeakSmall > PeakLarge);
		FKnightCombatHaptics::Play(PC, E::Guarded);
		Release();
		if (!TestEqual(TEXT("Early release removes only the ramp"), Effects.Num(), 1)) return false;
		TestEqual(TEXT("Other playing feedback survives release"), Effects[0].ForceFeedbackEffect->Duration, Profile->Entries[static_cast<int32>(E::Guarded)].Duration);
		Effects.Reset();
		ASC->CancelAbilityHandle(Handle);

		Press();
		Advance(16);
		if (!TestEqual(TEXT("New charge restarts one ramp"), Effects.Num(), 1)) return false;
		FKnightCombatHaptics::StopChargeHold(PC, Ramp);
		TestEqual(TEXT("Late stop for previous charge leaves this ramp playing"), Effects.Num(), 1);
		ASC->CancelAbilityHandle(Handle);
		Release();
		Advance(80);
		TestTrue(TEXT("Cancelled charge also cancels its pending full cue"), Effects.IsEmpty());

		Press();
		Advance(85);
		if (!TestEqual(TEXT("Full charge replaces ramp with one pulse"), Effects.Num(), 1)) return false;
		const E FullEvent = bTwoHanded ? E::ChargeFull2H : E::ChargeFull1H;
		TestEqual(TEXT("Correct stance full-charge cue"), Effects[0].ForceFeedbackEffect->Duration, Profile->Entries[static_cast<int32>(FullEvent)].Duration);
		Effects.Reset();
		Advance(80);
		Release();
		TestTrue(TEXT("Holding past full and releasing without a hit stay silent"), Effects.IsEmpty());
		ASC->CancelAbilityHandle(Handle);
	}
	return true;
}
#endif
