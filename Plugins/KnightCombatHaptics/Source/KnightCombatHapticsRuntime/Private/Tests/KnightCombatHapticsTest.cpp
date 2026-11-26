#if WITH_DEV_AUTOMATION_TESTS

#include "KnightCombatHaptics.h"
#include "GameFramework/ForceFeedbackEffect.h"
#include "Misc/AutomationTest.h"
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

#endif
