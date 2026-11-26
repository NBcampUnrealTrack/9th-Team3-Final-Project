#if WITH_DEV_AUTOMATION_TESTS

#include "KnightCombatHaptics.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/ForceFeedbackEffect.h"
#include "GameFramework/PlayerController.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Class.h"
#include "UObject/Package.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKnightCombatHapticEnvelopesTest, "Knight.Combat.Haptics.Envelopes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKnightCombatHapticEnvelopesTest::RunTest(const FString& Parameters)
{
	const UKnightHapticProfile* Defaults = GetDefault<UKnightHapticProfile>();
	TestEqual(TEXT("47 authored combat events"), static_cast<int32>(EKnightHapticEvent::Count), 47);
	if (!TestEqual(TEXT("One default per event"), Defaults->Entries.Num(), static_cast<int32>(EKnightHapticEvent::Count))) return false;

	for (int32 Index = 0; Index < Defaults->Entries.Num(); ++Index)
	{
		const EKnightHapticEvent Event = static_cast<EKnightHapticEvent>(Index);
		const FKnightHapticSettings& Settings = Defaults->Entries[Index];
		const FString Name = StaticEnum<EKnightHapticEvent>()->GetNameStringByValue(Index);
		const UForceFeedbackEffect* Effect = FKnightCombatHaptics::MakeEffect(GetTransientPackage(), Settings, Event);
		if (!TestNotNull(Name + TEXT(" creates an effect"), Effect)) continue;
		if (!TestEqual(Name + TEXT(" has two motor curves"), Effect->ChannelDetails.Num(), 2)) continue;
		TestNearlyEqual(Name + TEXT(" uses the configured duration"), Effect->Duration, Settings.Duration);

		const FForceFeedbackChannelDetails& Large = Effect->ChannelDetails[0];
		const FForceFeedbackChannelDetails& Small = Effect->ChannelDetails[1];
		TestTrue(Name + TEXT(" routes the low-frequency channel"), Large.bAffectsLeftLarge && Large.bAffectsRightLarge && !Large.bAffectsLeftSmall && !Large.bAffectsRightSmall);
		TestTrue(Name + TEXT(" routes the high-frequency channel"), Small.bAffectsLeftSmall && Small.bAffectsRightSmall && !Small.bAffectsLeftLarge && !Small.bAffectsRightLarge);

		for (int32 Channel = 0; Channel < Effect->ChannelDetails.Num(); ++Channel)
		{
			const FRichCurve* Curve = Effect->ChannelDetails[Channel].Curve.GetRichCurveConst();
			const FString ChannelName = FString::Printf(TEXT("%s channel %d"), *Name, Channel);
			float Peak = 0.f;
			bool bInRange = true;
			for (int32 Sample = 0; Sample <= 32; ++Sample)
			{
				const float Value = Curve->Eval(Effect->Duration * (Sample / 32.f));
				Peak = FMath::Max(Peak, Value);
				bInRange &= FMath::IsFinite(Value) && Value >= 0.f && Value <= Settings.Strength + UE_SMALL_NUMBER;
			}
			TestTrue(ChannelName + TEXT(" produces bounded motor output"), bInRange && Peak > 0.f);
			if (FKnightCombatHaptics::IsChargeHold(Event))
			{
				const float Start = Curve->Eval(0.f);
				const float End = Curve->Eval(Effect->Duration);
				TestTrue(ChannelName + TEXT(" builds to full strength"), Start > 0.f && End > Start);
				TestNearlyEqual(ChannelName + TEXT(" builds evenly with charge time"), Curve->Eval(.5f * Effect->Duration), .5f * (Start + End));
			}
			else
			{
				TestNearlyEqual(ChannelName + TEXT(" stops at the end"), Curve->Eval(Effect->Duration), 0.f);
			}
		}
	}

	// Sample the synthesized curve used by the editor preview and by runtime playback.
	FKnightHapticSettings Charge;
	Charge.Pattern = EKnightHapticPattern::HeavyImpact;
	Charge.Strength = .8f;
	Charge.MinStrength = .2f;
	Charge.Duration = .3f;
	for (EKnightHapticEvent Event : { EKnightHapticEvent::Charge1H, EKnightHapticEvent::Charge2H, EKnightHapticEvent::Damaged })
	{
		for (float Alpha : { 0.f, .5f, 1.f })
		{
			const UForceFeedbackEffect* Effect = FKnightCombatHaptics::MakeEffect(GetTransientPackage(), Charge, Event, Alpha);
			const FString Name = FString::Printf(TEXT("%s at charge %.1f"), *StaticEnum<EKnightHapticEvent>()->GetNameStringByValue(static_cast<int64>(Event)), Alpha);
			if (!TestNotNull(Name, Effect) || !TestTrue(Name + TEXT(" has a motor curve"), !Effect->ChannelDetails.IsEmpty())) continue;
			const float Expected = Event == EKnightHapticEvent::Damaged ? Charge.Strength : FMath::Lerp(Charge.MinStrength, Charge.Strength, Alpha);
			TestNearlyEqual(Name + TEXT(" low-frequency impulse"), Effect->ChannelDetails[0].Curve.GetRichCurveConst()->Eval(0.f), Expected);
		}
	}

	Charge.MinStrength = 0.f;
	TestNull(TEXT("An uncharged release can be muted"), FKnightCombatHaptics::MakeEffect(nullptr, Charge, EKnightHapticEvent::Charge1H, 0.f));
	for (EKnightHapticEvent Hold : { EKnightHapticEvent::ChargeHold1H, EKnightHapticEvent::ChargeHold2H })
	{
		const UForceFeedbackEffect* Effect = FKnightCombatHaptics::MakeEffect(nullptr, Charge, Hold);
		if (!TestNotNull(TEXT("An initially silent charge can grow"), Effect)) continue;
		const int32 MainMotor = Hold == EKnightHapticEvent::ChargeHold1H ? 1 : 0;
		const FRichCurve* Curve = Effect->ChannelDetails[MainMotor].Curve.GetRichCurveConst();
		TestNearlyEqual(TEXT("Starts at the authored minimum"), Curve->Eval(0.f), Charge.MinStrength);
		TestNearlyEqual(TEXT("Reaches the authored maximum"), Curve->Eval(Effect->Duration), Charge.Strength);
	}
	Charge.Strength = 0.f;
	TestNull(TEXT("Zero strength mutes a hold"), FKnightCombatHaptics::MakeEffect(nullptr, Charge, EKnightHapticEvent::ChargeHold1H));
	TestNull(TEXT("Zero strength mutes an event"), FKnightCombatHaptics::MakeEffect(nullptr, Charge, EKnightHapticEvent::Guarded));
	Charge.Strength = .8f;
	Charge.Duration = 0.f;
	TestNull(TEXT("Zero duration mutes an event"), FKnightCombatHaptics::MakeEffect(nullptr, Charge, EKnightHapticEvent::Parried));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKnightHapticFirstSampleTest, "Knight.Combat.Haptics.FirstControllerSample",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKnightHapticFirstSampleTest::RunTest(const FString& Parameters)
{
	constexpr auto Event = EKnightHapticEvent::Light2H1;
	constexpr int32 Index = static_cast<int32>(Event);
	UKnightHapticProfile* Profile = FKnightCombatHaptics::LoadProfile();
	if (!TestTrue(TEXT("Local impact profile"), Profile && Profile->Entries.IsValidIndex(Index))) return false;
	const FKnightHapticSettings Saved = Profile->Entries[Index];
	ON_SCOPE_EXIT { Profile->Entries[Index] = Saved; };
	Profile->Entries[Index].Pattern = EKnightHapticPattern::HeavyImpact;
	Profile->Entries[Index].Strength = .8f;
	Profile->Entries[Index].Duration = .15f;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Game world"), World)) return false;
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); };
	World->InitializeActorsForPlay(FURL());
	APlayerController* PC = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("Player controller"), PC)) return false;
	PC->Player = NewObject<ULocalPlayer>(GEngine);
	PC->bForceFeedbackEnabled = true;
	const double OriginalDelta = FApp::GetDeltaTime();
	ON_SCOPE_EXIT { FApp::SetDeltaTime(OriginalDelta); PC->Player = nullptr; };

	for (const double FirstDelta : { 1. / 30., 1. / 60., 1. / 120., .055 })
	{
		// The notify queued this impact after the previous controller tick.
		FApp::SetDeltaTime(1. / 90.);
		FKnightCombatHaptics::Play(PC, Event);
		if (!TestEqual(TEXT("One local impact"), PC->ActiveForceFeedbackEffects.Num(), 1)) return false;
		auto& Active = PC->ActiveForceFeedbackEffects[0];
		FApp::SetDeltaTime(FirstDelta);
		FWorldDelegates::OnWorldPreActorTick.Broadcast(World, LEVELTICK_All, FirstDelta);
		FForceFeedbackValues Expected, Actual;
		FActiveForceFeedbackEffect Preview(Active.ForceFeedbackEffect, FForceFeedbackParameters(), Active.PlatformUser);
		Preview.GetValues(Expected);
		TestTrue(TEXT("First controller update plays the impact"), Active.Update(FirstDelta, Actual));
		TestNearlyEqual(TEXT("Large motor starts at the preview onset"), Actual.LeftLarge, Expected.LeftLarge, .0001f);
		TestNearlyEqual(TEXT("Small motor starts at the preview onset"), Actual.LeftSmall, Expected.LeftSmall, .0001f);

		const float NextDelta = 1.f / 60.f;
		FApp::SetDeltaTime(NextDelta);
		FWorldDelegates::OnWorldPreActorTick.Broadcast(World, LEVELTICK_All, NextDelta);
		FForceFeedbackValues NextExpected, NextActual;
		Preview.PlayTime = NextDelta;
		Preview.GetValues(NextExpected);
		Active.Update(NextDelta, NextActual);
		TestNearlyEqual(TEXT("Playback advances after the onset"), NextActual.LeftSmall, NextExpected.LeftSmall, .0001f);
		const float Remaining = Active.ForceFeedbackEffect->Duration - NextDelta;
		FApp::SetDeltaTime(Remaining);
		FForceFeedbackValues AtEnd;
		Active.Update(Remaining, AtEnd);
		TestNearlyEqual(TEXT("A one-shot ends without replaying its onset"), AtEnd.LeftSmall, 0.f, .0001f);
		PC->ActiveForceFeedbackEffects.Reset();
	}
	return true;
}

#endif
