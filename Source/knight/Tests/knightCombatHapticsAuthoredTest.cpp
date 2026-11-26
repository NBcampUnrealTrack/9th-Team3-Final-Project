#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Animation/knightAnimNotifyState_ContactImpact.h"
#include "Animation/knightAnimNotify_GroundImpact.h"
#include "KnightCombatHaptics.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKnightAuthoredHapticNotifiesTest, "Knight.Combat.Haptics.AuthoredNotifies",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKnightAuthoredHapticNotifiesTest::RunTest(const FString& Parameters)
{
	using E = EKnightHapticEvent;
	auto LoadMontage = [this](const FString& Path)
	{
		const FString ObjectPath = Path + TEXT(".") + FPackageName::GetShortName(Path);
		UAnimMontage* Montage = LoadObject<UAnimMontage>(nullptr, *ObjectPath);
		TestNotNull(Path, Montage);
		return Montage;
	};
	auto ReadEvent = [](const UObject* Object)
	{
		const FEnumProperty* Property = Object ? FindFProperty<FEnumProperty>(Object->GetClass(), TEXT("HapticEvent")) : nullptr;
		return Property ? *Property->ContainerPtrToValuePtr<E>(Object) : E::Count;
	};
	auto CheckMontage = [&](const FString& Path, E Expected, float ExpectedTime)
	{
		const UAnimMontage* Montage = LoadMontage(Path);
		if (!Montage) return;
		int32 EnabledEvents = 0;
		for (const FAnimNotifyEvent& Notify : Montage->Notifies)
		{
			E Actual = ReadEvent(Notify.Notify ? static_cast<UObject*>(Notify.Notify.Get()) : static_cast<UObject*>(Notify.NotifyStateClass.Get()));
			if (Notify.Notify && Notify.Notify->GetClass()->GetFName() == TEXT("knightAnimNotify_KnightKnockdownImpact"))
			{
				Actual = E::KnightKnockdown;
				TestTrue(Path + TEXT(" dedicated haptics track"), Montage->AnimNotifyTracks.IsValidIndex(Notify.TrackIndex)
					&& Montage->AnimNotifyTracks[Notify.TrackIndex].TrackName == TEXT("Haptics"));
			}
			if (const auto* Contact = Cast<UknightAnimNotifyState_ContactImpact>(Notify.NotifyStateClass))
			{
				const FArrayProperty* Steps = FindFProperty<FArrayProperty>(Contact->GetClass(), TEXT("Steps"));
				if (!TestNotNull(Path + TEXT(" contact steps"), Steps)) continue;
				const TArray<FknightContactImpactStep>& Authored = *Steps->ContainerPtrToValuePtr<TArray<FknightContactImpactStep>>(Contact);
				if (Expected != E::JanhyangDive)
				{
					for (const FknightContactImpactStep& Step : Authored)
					{
						TestTrue(Path + TEXT(" unrelated ground impacts are silent"), ReadEvent(Step.Impact) == E::Count);
					}
					continue;
				}
				if (!TestEqual(Path + TEXT(" contact and secondary splash"), Authored.Num(), 2)) continue;
				TestNearlyEqual(Path + TEXT(" immediate contact"), Authored[0].Delay, 0.f);
				TestNearlyEqual(Path + TEXT(" delayed splash"), Authored[1].Delay, .55f);
				TestTrue(Path + TEXT(" secondary splash is silent"), ReadEvent(Authored[1].Impact) == E::Count);
				Actual = ReadEvent(Authored[0].Impact);
			}
			if (Actual == E::Count) continue;
			++EnabledEvents;
			TestTrue(Path + TEXT(" routes the authored event"), Actual == Expected);
			TestNearlyEqual(Path + TEXT(" authored montage time"), Notify.GetTime(), ExpectedTime, .005f);
		}
		TestEqual(Path + TEXT(" active haptics notifies"), EnabledEvents, Expected == E::Count ? 0 : 1);
	};

	struct FRoar
	{
		const TCHAR* Monster;
		E Event;
		float Engage;
		float Enrage;
	};
	const FRoar Roars[] = {
		{TEXT("Janyeol"), E::JanyeolRoar, .30f, 2.15f},
		{TEXT("Janhyang"), E::JanhyangRoar, .75f, 1.70f},
		{TEXT("Heukgwan"), E::HeukgwanRoar, 1.95f, 1.95f},
		{TEXT("Minotaur"), E::MinotaurRoar, .40f, .40f}
	};
	for (const FRoar& Roar : Roars)
	{
		const FString Prefix = FString::Printf(TEXT("/Game/Knight/Creatures/%s/Montages/AM_%s_"), Roar.Monster, Roar.Monster);
		CheckMontage(Prefix + TEXT("Roar"), Roar.Event, Roar.Engage);
		CheckMontage(Prefix + TEXT("EnrageStart"), Roar.Event, Roar.Enrage);
	}
	CheckMontage(TEXT("/Game/Knight/Creatures/Janyeol/Montages/AM_Janyeol_BodyDrop"), E::JanyeolBodyDrop, .66f);
	CheckMontage(TEXT("/Game/Knight/Creatures/Janhyang/Montages/AM_Janhyang_DiveFall"), E::JanhyangDive, 2.50f);
	CheckMontage(TEXT("/Game/Knight/Creatures/Janhyang/Montages/AM_Janhyang_DiveStuck"), E::JanhyangDive, 2.84f);
	// These attacks use the roar visual effect for another purpose.
	CheckMontage(TEXT("/Game/Knight/Creatures/Janhyang/Montages/AM_Janhyang_SonicBreath"), E::Count, 0.f);
	CheckMontage(TEXT("/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_Ult"), E::Count, 0.f);

	const FString Knight = TEXT("/Game/Knight/Abilities/v2/AM_Knight_");
	CheckMontage(Knight + TEXT("1H_Knockdown"), E::KnightKnockdown, 41.f / 60.f);
	CheckMontage(Knight + TEXT("Knockdown_Regrip"), E::KnightKnockdown, 41.f / 60.f);
	CheckMontage(Knight + TEXT("Death_Knockdown"), E::Count, 0.f);
	CheckMontage(Knight + TEXT("Knockdown"), E::Count, 0.f);
	for (const TCHAR* Stance : { TEXT(""), TEXT("1H_") })
	{
		for (const TCHAR* Direction : { TEXT(""), TEXT("_Left"), TEXT("_Right"), TEXT("_Back"), TEXT("_BackRight") })
		{
			CheckMontage(Knight + Stance + TEXT("Roll") + Direction, E::Count, 0.f);
		}
	}
	return true;
}

#endif
