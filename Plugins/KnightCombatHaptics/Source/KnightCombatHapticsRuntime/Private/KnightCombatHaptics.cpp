#include "KnightCombatHaptics.h"

#include "Engine/World.h"
#include "GameFramework/ForceFeedbackEffect.h"
#include "GameFramework/PlayerController.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, KnightCombatHapticsRuntime)

namespace
{
	using EPattern = EKnightHapticPattern;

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
}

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

UForceFeedbackEffect* FKnightCombatHaptics::MakeEffect(UObject* Outer, const FKnightHapticSettings& Settings,
	EKnightHapticEvent Event, float ChargeAlpha)
{
	if (Event >= EKnightHapticEvent::Count || !FMath::IsFinite(Settings.Duration) || Settings.Duration <= UE_SMALL_NUMBER) return nullptr;
	const float Strength = GetStrength(Settings, Event, ChargeAlpha);
	const TConstArrayView<FEnvelopePoint> Envelope = GetEnvelope(Settings.Pattern);
	if (Strength <= 0.f || Envelope.IsEmpty()) return nullptr;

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
		LargeCurve->SetKeyInterpMode(LargeCurve->AddKey(Time, Strength * Point.Large), RCIM_Linear);
		SmallCurve->SetKeyInterpMode(SmallCurve->AddKey(Time, Strength * Point.Small), RCIM_Linear);
	}
	Effect->Duration = Settings.Duration;
	return Effect;
}

void FKnightCombatHaptics::Play(APlayerController* Controller, EKnightHapticEvent Event, float ChargeAlpha)
{
	if (!IsValid(Controller) || !Controller->IsLocalPlayerController() || !Controller->GetLocalPlayer() ||
		!Controller->bForceFeedbackEnabled || Event >= EKnightHapticEvent::Count) return;
	const UWorld* World = Controller->GetWorld();
	if (!World || World->IsPaused()) return;

	const UKnightHapticProfile* Profile = LoadProfile();
	const int32 Index = static_cast<int32>(Event);
	if (!Profile || !Profile->Entries.IsValidIndex(Index)) return;

	if (UForceFeedbackEffect* Effect = MakeEffect(Controller, Profile->Entries[Index], Event, ChargeAlpha))
	{
		FForceFeedbackParameters Params;
		Params.bIgnoreTimeDilation = true;
		// Called only for the owning local player. The controller retains the effect until playback ends.
		Controller->ClientPlayForceFeedback(Effect, Params);
	}
}
