#include "KnightCombatHaptics.h"

#include "Engine/World.h"
#include "GameFramework/ForceFeedbackEffect.h"
#include "GameFramework/PlayerController.h"
#include "Misc/App.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"
#include <cmath>

namespace
{
	using EPattern = EKnightHapticPattern;
	const FName ChargeHoldTag(TEXT("KnightCombatHaptics.ChargeHold"));

	// UE advances PlayTime before sampling an active effect. Back up just this new
	// effect by the upcoming real-time step so its first output uses the authored onset.
	void PrepareFirstSample(FActiveForceFeedbackEffect& Active, double FrameSeconds)
	{
		// UE wraps at exactly Duration, even for a one-shot. Start just inside the curve
		// so an integral number of steady frames doesn't repeat the onset at the end.
		const double Onset = FMath::Min(0.000001, static_cast<double>(Active.ForceFeedbackEffect->Duration) * 0.0001);
		const float BeforeUpdate = static_cast<float>(FMath::Min(Onset - FrameSeconds, 0.0));
		Active.PlayTime = std::nextafter(BeforeUpdate, 0.f);
	}

	class FKnightCombatHapticsModule final : public IModuleInterface
	{
	public:
		void StartupModule() override
		{
			PreTick = FWorldDelegates::OnWorldPreActorTick.AddRaw(this, &FKnightCombatHapticsModule::BeforeActorTick);
		}

		void ShutdownModule() override
		{
			FWorldDelegates::OnWorldPreActorTick.Remove(PreTick);
			Pending.Reset();
		}

		void TrackFirstSample(APlayerController& Controller, UForceFeedbackEffect& Effect)
		{
			if (Controller.ActiveForceFeedbackEffects.IsEmpty()) return;
			FActiveForceFeedbackEffect& Active = Controller.ActiveForceFeedbackEffects.Last();
			if (Active.ForceFeedbackEffect != &Effect) return;
			PrepareFirstSample(Active, FApp::GetDeltaTime());
			Pending.Add({ &Controller, &Effect });
		}

	private:
		struct FPendingStart
		{
			TWeakObjectPtr<APlayerController> Controller;
			TWeakObjectPtr<UForceFeedbackEffect> Effect;
		};
		TArray<FPendingStart> Pending;
		FDelegateHandle PreTick;

		void BeforeActorTick(UWorld* World, ELevelTick, float)
		{
			// A notify may fire after its controller has ticked. Use the actual next
			// frame's delta, including after a hitch or pause, until UE samples it once.
			Pending.RemoveAllSwap([World](const FPendingStart& Start)
			{
				APlayerController* Controller = Start.Controller.Get();
				UForceFeedbackEffect* Effect = Start.Effect.Get();
				if (!Controller || !Effect) return true;
				if (Controller->GetWorld() != World) return false;
				FActiveForceFeedbackEffect* Active = Controller->ActiveForceFeedbackEffects.FindByPredicate(
					[Effect](const FActiveForceFeedbackEffect& Item) { return Item.ForceFeedbackEffect == Effect; });
				if (!Active || Active->bActivatedDeviceProperties) return true;
				PrepareFirstSample(*Active, FApp::GetDeltaTime());
				return false;
			}, EAllowShrinking::No);
		}
	};

	struct FEnvelopePoint
	{
		float Time;
		float Large;
		float Small;
	};

	// Normalized time, low-frequency motor level and high-frequency motor level.
	TConstArrayView<FEnvelopePoint> GetEnvelope(EPattern Pattern)
	{
		static constexpr FEnvelopePoint Pulse[] = {
			{0.f, .55f, 1.f}, {.24f, .42f, .8f}, {1.f, 0.f, 0.f}
		};
		static constexpr FEnvelopePoint DoublePulse[] = {
			{0.f, .65f, .9f}, {.25f, 0.f, 0.f}, {.43f, 0.f, 0.f},
			{.49f, .85f, 1.f}, {.68f, .38f, .55f}, {1.f, 0.f, 0.f}
		};
		static constexpr FEnvelopePoint HeavyImpact[] = {
			{0.f, 1.f, .72f}, {.18f, .96f, .25f}, {.57f, .49f, .07f}, {1.f, 0.f, 0.f}
		};
		static constexpr FEnvelopePoint Sweep[] = {
			{0.f, .18f, .40f}, {.32f, .45f, .75f}, {.62f, 1.f, .9f}, {1.f, 0.f, 0.f}
		};
		static constexpr FEnvelopePoint Rumble[] = {
			{0.f, .65f, .40f}, {.15f, 1.f, .65f}, {.32f, .62f, .25f},
			{.5f, .92f, .6f}, {.7f, .56f, .20f}, {.82f, .68f, .42f}, {1.f, 0.f, 0.f}
		};

		switch (Pattern)
		{
		case EPattern::Pulse: return MakeArrayView(Pulse);
		case EPattern::DoublePulse: return MakeArrayView(DoublePulse);
		case EPattern::HeavyImpact: return MakeArrayView(HeavyImpact);
		case EPattern::Sweep: return MakeArrayView(Sweep);
		case EPattern::Rumble: return MakeArrayView(Rumble);
		default: return {};
		}
	}

	float GetStrength(const FKnightHapticSettings& Settings, EKnightHapticEvent Event, float ChargeAlpha)
	{
		if (!FMath::IsFinite(Settings.Strength)) return 0.f;
		const float Maximum = FMath::Clamp(Settings.Strength, 0.f, 1.f);
		if (Event != EKnightHapticEvent::Charge1H && Event != EKnightHapticEvent::Charge2H) return Maximum;
		if (!FMath::IsFinite(ChargeAlpha) || !FMath::IsFinite(Settings.MinStrength)) return 0.f;
		return FMath::Lerp(FMath::Clamp(Settings.MinStrength, 0.f, Maximum), Maximum, FMath::Clamp(ChargeAlpha, 0.f, 1.f));
	}

	const FKnightHapticSettings* FindPlayableSettings(APlayerController* Controller, EKnightHapticEvent Event)
	{
		if (!IsValid(Controller) || !Controller->IsLocalPlayerController() || !Controller->GetLocalPlayer() ||
			!Controller->bForceFeedbackEnabled || Event >= EKnightHapticEvent::Count) return nullptr;
		const UWorld* World = Controller->GetWorld();
		if (!World || World->IsPaused()) return nullptr;

		const UKnightHapticProfile* Profile = FKnightCombatHaptics::LoadProfile();
		const int32 Index = static_cast<int32>(Event);
		return Profile && Profile->Entries.IsValidIndex(Index) ? &Profile->Entries[Index] : nullptr;
	}

	void PlayOneShot(APlayerController* Controller, EKnightHapticEvent Event, const FKnightHapticSettings& Settings, float ChargeAlpha)
	{
		if (UForceFeedbackEffect* Effect = FKnightCombatHaptics::MakeEffect(Controller, Settings, Event, ChargeAlpha))
		{
			FForceFeedbackParameters Params;
			Params.bIgnoreTimeDilation = true;
			Controller->ClientPlayForceFeedback(Effect, Params);
			FModuleManager::GetModuleChecked<FKnightCombatHapticsModule>(TEXT("KnightCombatHapticsRuntime"))
				.TrackFirstSample(*Controller, *Effect);
		}
	}
}

IMPLEMENT_MODULE(FKnightCombatHapticsModule, KnightCombatHapticsRuntime)

UKnightHapticProfile::UKnightHapticProfile()
{
	Entries.SetNum(static_cast<int32>(EKnightHapticEvent::Count));
	auto Set = [this](EKnightHapticEvent Event, EPattern Pattern, float Strength, float Duration, float Minimum = 0.f)
	{
		FKnightHapticSettings& Settings = Entries[static_cast<int32>(Event)];
		Settings.Pattern = Pattern;
		Settings.Strength = Strength;
		Settings.Duration = Duration;
		Settings.MinStrength = Minimum;
	};

	using E = EKnightHapticEvent;
	Set(E::Light1H1, EPattern::Pulse, .28f, .08f);
	Set(E::Light2H1, EPattern::HeavyImpact, .44f, .11f);
	Set(E::Light1H2, EPattern::Pulse, .34f, .09f);
	Set(E::Light2H2, EPattern::Pulse, .48f, .12f);
	Set(E::Light1H3, EPattern::Sweep, .40f, .12f);
	Set(E::Light2H3, EPattern::HeavyImpact, .54f, .15f);
	Set(E::Light1H4, EPattern::DoublePulse, .48f, .17f);
	Set(E::Light2H4, EPattern::HeavyImpact, .63f, .19f);
	Set(E::Charge1H, EPattern::Sweep, .77f, .21f, .30f);
	Set(E::Charge2H, EPattern::HeavyImpact, .93f, .27f, .40f);
	Set(E::Run1H, EPattern::Pulse, .40f, .11f);
	Set(E::Run2H, EPattern::HeavyImpact, .55f, .15f);
	Set(E::Lunge1H, EPattern::Sweep, .43f, .13f);
	Set(E::Lunge2H, EPattern::Sweep, .62f, .17f);
	Set(E::Jump1H, EPattern::Pulse, .45f, .12f);
	Set(E::Jump2H, EPattern::HeavyImpact, .60f, .17f);
	Set(E::Plunge1H, EPattern::HeavyImpact, .64f, .18f);
	Set(E::Plunge2H, EPattern::HeavyImpact, .80f, .23f);
	Set(E::Counter1H, EPattern::DoublePulse, .62f, .17f);
	Set(E::Counter2H, EPattern::DoublePulse, .77f, .21f);
	Set(E::Danjeol1H, EPattern::Sweep, .64f, .19f);
	Set(E::Danjeol2H, EPattern::HeavyImpact, .83f, .24f);
	Set(E::Janyeol1H, EPattern::Rumble, .58f, .22f);
	Set(E::Janyeol2H, EPattern::Rumble, .76f, .28f);
	Set(E::Janhyang1H, EPattern::DoublePulse, .57f, .20f);
	Set(E::Janhyang2H, EPattern::Sweep, .74f, .26f);
	Set(E::Heukgwan1H, EPattern::HeavyImpact, .64f, .20f);
	Set(E::Heukgwan2H, EPattern::DoublePulse, .81f, .26f);
	Set(E::Damaged, EPattern::Rumble, .67f, .20f);
	Set(E::Guarded, EPattern::Pulse, .43f, .11f);
	Set(E::Parried, EPattern::DoublePulse, .75f, .18f);
	Set(E::JanyeolRoar, EPattern::Rumble, .66f, .36f);
	Set(E::JanhyangRoar, EPattern::Sweep, .55f, .32f);
	Set(E::HeukgwanRoar, EPattern::HeavyImpact, .80f, .42f);
	Set(E::MinotaurRoar, EPattern::DoublePulse, .49f, .25f);
	Set(E::JanyeolBodyDrop, EPattern::HeavyImpact, .83f, .24f);
	Set(E::JanyeolBackSpike, EPattern::Pulse, .32f, .08f);
	Set(E::JanyeolGroundFire, EPattern::Rumble, .68f, .28f);
	Set(E::JanhyangDive, EPattern::HeavyImpact, .72f, .22f);
	Set(E::HeukgwanWindLeapRock, EPattern::DoublePulse, .66f, .20f);
	Set(E::HeukgwanRockThrow, EPattern::HeavyImpact, .76f, .23f);
	Set(E::KnightRoll, EPattern::Pulse, .25f, .08f);
	Set(E::KnightKnockdown, EPattern::HeavyImpact, .72f, .22f);
	Set(E::ChargeHold1H, EPattern::Sweep, .32f, 2.f, .08f);
	Set(E::ChargeHold2H, EPattern::Sweep, .43f, 2.f, .12f);
	Set(E::ChargeFull1H, EPattern::Pulse, .48f, .09f);
	Set(E::ChargeFull2H, EPattern::HeavyImpact, .58f, .12f);
}

void UKnightHapticProfile::PostLoad()
{
	Super::PostLoad();
	const TArray<FKnightHapticSettings>& Defaults = GetDefault<UKnightHapticProfile>()->Entries;
	const int32 FirstMissing = Entries.Num();
	if (FirstMissing < Defaults.Num())
	{
		// A designer-edited profile may serialize the entire array from an earlier version.
		Entries.Append(Defaults.GetData() + FirstMissing, Defaults.Num() - FirstMissing);
	}
}

UKnightHapticProfile* FKnightCombatHaptics::LoadProfile()
{
	static TWeakObjectPtr<UKnightHapticProfile> CachedProfile;
	if (!CachedProfile.IsValid())
	{
		CachedProfile = LoadObject<UKnightHapticProfile>(nullptr, TEXT("/Game/Knight/Data/Haptics/DA_CombatHaptics.DA_CombatHaptics"));
	}
	return CachedProfile.Get();
}

bool FKnightCombatHaptics::IsChargeHold(EKnightHapticEvent Event)
{
	return Event == EKnightHapticEvent::ChargeHold1H || Event == EKnightHapticEvent::ChargeHold2H;
}

bool FKnightCombatHaptics::UsesDistanceFalloff(EKnightHapticEvent Event)
{
	return Event == EKnightHapticEvent::HeukgwanRockThrow || Event == EKnightHapticEvent::HeukgwanWindLeapRock;
}

float FKnightCombatHaptics::GetDistanceScale(const FKnightHapticSettings& Settings, double DistanceMeters)
{
	const double Cutoff = Settings.CutoffDistanceMeters;
	if (!FMath::IsFinite(DistanceMeters) || DistanceMeters < 0.0 || !FMath::IsFinite(Cutoff) ||
		!FMath::IsFinite(Settings.FullStrengthDistanceMeters) || DistanceMeters >= Cutoff) return 0.f;

	const double FullStrength = FMath::Clamp(static_cast<double>(Settings.FullStrengthDistanceMeters), 0.0, Cutoff);
	if (DistanceMeters <= FullStrength) return 1.f;
	return static_cast<float>((Cutoff - DistanceMeters) / (Cutoff - FullStrength));
}

UForceFeedbackEffect* FKnightCombatHaptics::MakeEffect(UObject* Outer, const FKnightHapticSettings& Settings,
	EKnightHapticEvent Event, float ChargeAlpha)
{
	if (Event >= EKnightHapticEvent::Count || !FMath::IsFinite(Settings.Duration) || Settings.Duration <= UE_SMALL_NUMBER) return nullptr;
	const float Strength = GetStrength(Settings, Event, ChargeAlpha);
	if (Strength <= 0.f) return nullptr;
	TConstArrayView<FEnvelopePoint> Envelope = GetEnvelope(Settings.Pattern);
	FEnvelopePoint Ramp[2];
	float Scale = Strength;
	if (IsChargeHold(Event))
	{
		if (!FMath::IsFinite(Settings.MinStrength)) return nullptr;
		const float Start = FMath::Clamp(Settings.MinStrength, 0.f, Strength);
		const bool bOneHanded = Event == EKnightHapticEvent::ChargeHold1H;
		const float LargeMotor = bOneHanded ? .55f : 1.f;
		const float SmallMotor = bOneHanded ? 1.f : .50f;
		Ramp[0] = {0.f, Start * LargeMotor, Start * SmallMotor};
		Ramp[1] = {1.f, Strength * LargeMotor, Strength * SmallMotor};
		Envelope = MakeArrayView(Ramp);
		Scale = 1.f;
	}
	if (Envelope.IsEmpty()) return nullptr;

	UForceFeedbackEffect* Effect = NewObject<UForceFeedbackEffect>(Outer ? Outer : GetTransientPackage(), NAME_None, RF_Transient);
	Effect->ChannelDetails.SetNum(2);
	FForceFeedbackChannelDetails& Large = Effect->ChannelDetails[0];
	Large.bAffectsLeftSmall = Large.bAffectsRightSmall = false;
	FForceFeedbackChannelDetails& Small = Effect->ChannelDetails[1];
	Small.bAffectsLeftLarge = Small.bAffectsRightLarge = false;
	FRichCurve* LargeCurve = Large.Curve.GetRichCurve();
	FRichCurve* SmallCurve = Small.Curve.GetRichCurve();
	for (const FEnvelopePoint& Point : Envelope)
	{
		const float Time = Settings.Duration * Point.Time;
		LargeCurve->SetKeyInterpMode(LargeCurve->AddKey(Time, Scale * Point.Large), RCIM_Linear);
		SmallCurve->SetKeyInterpMode(SmallCurve->AddKey(Time, Scale * Point.Small), RCIM_Linear);
	}
	Effect->Duration = Settings.Duration;
	return Effect;
}

void FKnightCombatHaptics::Play(APlayerController* Controller, EKnightHapticEvent Event, float ChargeAlpha)
{
	const FKnightHapticSettings* Settings = FindPlayableSettings(Controller, Event);
	if (!Settings || IsChargeHold(Event)) return;
	PlayOneShot(Controller, Event, *Settings, ChargeAlpha);
}

void FKnightCombatHaptics::PlayRockLanding(APlayerController* Controller, EKnightHapticEvent Event, double DistanceMeters)
{
	if (!UsesDistanceFalloff(Event)) return;
	const FKnightHapticSettings* Settings = FindPlayableSettings(Controller, Event);
	if (!Settings) return;
	const float DistanceScale = GetDistanceScale(*Settings, DistanceMeters);
	if (DistanceScale <= 0.f) return;

	FKnightHapticSettings Playback = *Settings;
	Playback.Strength = GetStrength(*Settings, Event, 1.f) * DistanceScale;
	PlayOneShot(Controller, Event, Playback, 1.f);
}

UForceFeedbackEffect* FKnightCombatHaptics::StartChargeHold(APlayerController* Controller, EKnightHapticEvent Event,
	float FullChargeSeconds, float ElapsedChargeSeconds)
{
	if (!IsChargeHold(Event) || !FMath::IsFinite(FullChargeSeconds) || !FMath::IsFinite(ElapsedChargeSeconds) ||
		FullChargeSeconds <= UE_SMALL_NUMBER || ElapsedChargeSeconds >= FullChargeSeconds) return nullptr;
	const FKnightHapticSettings* Settings = FindPlayableSettings(Controller, Event);
	if (!Settings || !FMath::IsFinite(Settings->MinStrength) || !FMath::IsFinite(Settings->Strength)) return nullptr;

	// A charge-on-press attack can already have accrued charge while waiting for the tap threshold.
	FKnightHapticSettings Ramp = *Settings;
	const float Maximum = FMath::Clamp(Ramp.Strength, 0.f, 1.f);
	const float Elapsed = FMath::Max(0.f, ElapsedChargeSeconds);
	Ramp.MinStrength = FMath::Lerp(FMath::Clamp(Ramp.MinStrength, 0.f, Maximum), Maximum, Elapsed / FullChargeSeconds);
	Ramp.Duration = FullChargeSeconds - Elapsed;
	UForceFeedbackEffect* Effect = MakeEffect(Controller, Ramp, Event);
	if (Effect)
	{
		FForceFeedbackParameters Params;
		Params.Tag = ChargeHoldTag;
		Params.bIgnoreTimeDilation = false;
		Controller->ClientPlayForceFeedback(Effect, Params);
	}
	return Effect;
}

void FKnightCombatHaptics::StopChargeHold(APlayerController* Controller, UForceFeedbackEffect* Effect)
{
	if (IsValid(Controller) && Controller->IsLocalPlayerController() && IsValid(Effect))
	{
		Controller->ClientStopForceFeedback(Effect, ChargeHoldTag);
	}
}
