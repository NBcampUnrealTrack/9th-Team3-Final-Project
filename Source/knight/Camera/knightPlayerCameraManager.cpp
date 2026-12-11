#include "Camera/knightPlayerCameraManager.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Camera/CameraModifier_CameraShake.h"
#include "Camera/CameraShakeBase.h"
#include "CineCameraActor.h"
#include "Engine/AssetManager.h"
#include "Engine/Scene.h"
#include "Engine/StreamableManager.h"
#include "HAL/PlatformTime.h"
#include "Interfaces/Interface_PostProcessVolume.h"
#include "Camera/knightCameraImpactSettings.h"
#include "Camera/knightCameraModifier_Darkness.h"
#include "Camera/knightCameraModifier_Impact.h"
#include "Camera/knightCameraModifier_Deafen.h"
#include "Camera/knightCameraModifier_KnightSilhouette.h"
#include "Camera/knightCameraModifier_OcclusionMask.h"
#include "Camera/knightCameraModifier_StatusEdge.h"
#include "Camera/knightCameraModifier_Veil.h"
#include "Camera/knightCameraModifier_RoarShockwave.h"
#include "Engine/World.h"
#include "Engine/LocalPlayer.h"
#include "Misc/App.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Settings/knightSettingsSubsystem.h"
#include "Settings/knightSharedSettings.h"
#include "System/knightGameplayTags.h"
#include "Combat/knightAttackWarningSubsystem.h"
#include "Combat/knightCombatLibrary.h"
#include "Combat/knightGroggyFeedbackComponent.h"
#include "Environment/knightWaterRippleSubsystem.h"
#include "Raid/knightRaidDefinition.h"
#include "Raid/knightRaidGameState.h"
#include "Combat/knightTimeDilationSubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogknightCameraImpact, Log, All);

namespace knightCamera
{
	template <typename ModifierType>
	ModifierType* FindOrAddModifier(AknightPlayerCameraManager& Camera, TSubclassOf<ModifierType> Class)
	{
		if (!Class)
		{
			return nullptr;
		}
		ModifierType* Modifier = Cast<ModifierType>(Camera.FindCameraModifierByClass(Class));
		return Modifier ? Modifier : Cast<ModifierType>(Camera.AddNewCameraModifier(Class));
	}
}

AknightPlayerCameraManager::AknightPlayerCameraManager()
{
	ViewPitchMin = -70.f;
	ViewPitchMax = 60.f;
	RoarShockwaveClass = UknightCameraModifier_RoarShockwave::StaticClass();
	DarknessClass = UknightCameraModifier_Darkness::StaticClass();
	DeafenClass = UknightCameraModifier_Deafen::StaticClass();
	VeilClass = UknightCameraModifier_Veil::StaticClass();
	StatusEdgeClass = UknightCameraModifier_StatusEdge::StaticClass();
	KnightSilhouetteClass = UknightCameraModifier_KnightSilhouette::StaticClass();
	OcclusionMaskClass = UknightCameraModifier_OcclusionMask::StaticClass();
	ImpactSettings = TSoftObjectPtr<UknightCameraImpactSettings>(FSoftObjectPath(TEXT("/Game/Knight/Camera/DA_CameraImpact.DA_CameraImpact")));
	ImpactModifierClass = UknightCameraModifier_Impact::StaticClass();
}

void AknightPlayerCameraManager::BeginPlay()
{
	Super::BeginPlay();
	// The modifiers load their materials and sounds on first use, which stalls on the game thread (and waits for every
	// async load in flight). Load them now, during the raid loading hold.
	TArray<FSoftObjectPath> Paths;
	if (RoarShockwaveClass)
	{
		RoarShockwaveClass.GetDefaultObject()->GatherPreloadAssets(Paths);
	}
	if (DarknessClass)
	{
		DarknessClass.GetDefaultObject()->GatherPreloadAssets(Paths);
	}
	if (DeafenClass)
	{
		DeafenClass.GetDefaultObject()->GatherPreloadAssets(Paths);
	}
	if (VeilClass)
	{
		VeilClass.GetDefaultObject()->GatherPreloadAssets(Paths);
	}
	if (StatusEdgeClass)
	{
		StatusEdgeClass.GetDefaultObject()->GatherPreloadAssets(Paths);
	}
	if (KnightSilhouetteClass)
	{
		KnightSilhouetteClass.GetDefaultObject()->GatherPreloadAssets(Paths);
		// 가려짐은 언제든 생기므로 처음부터 붙여 둔다(스스로 켜고 끈다).
		knightCamera::FindOrAddModifier(*this, KnightSilhouetteClass);
	}
	if (OcclusionMaskClass)
	{
		OcclusionMaskClass.GetDefaultObject()->GatherPreloadAssets(Paths);
		// 보스 머티리얼이 늘 읽는 값이라 처음부터 붙여 둔다(스스로 켜고 끈다).
		knightCamera::FindOrAddModifier(*this, OcclusionMaskClass);
	}
	if (!Paths.IsEmpty())
	{
		PreloadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths, FStreamableDelegate(), FStreamableManager::AsyncLoadHighPriority);
	}
	// 작은 데이터 에셋 하나라 바로 읽는다. 첫 타격 전에 있어야 한다.
	LoadedImpactSettings = ImpactSettings.LoadSynchronous();
}

void AknightPlayerCameraManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	bChargeFocusActive = false;
	ChargeFocusTarget = 0.f;
	ChargeFocusCurrent = 0.f;
	ParryAccentStartTime = -1.0;
	FullChargeAccentStartTime = -1.0;
	GroggyOpportunityStartTime = -1.0;
	LastGroggyOpportunityAlpha = 0.f;
	LastAttackWarningAlpha = 0.f;
	bLastAttackWarningUnblockable = false;
	UnbindImpactEvents();
	Super::EndPlay(EndPlayReason);
}

void AknightPlayerCameraManager::RefreshImpactBinding()
{
	const APawn* const Pawn = PCOwner ? PCOwner->GetPawn() : nullptr;
	UAbilitySystemComponent* const ASC = LoadedImpactSettings ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn) : nullptr;
	if (ASC == ImpactASC.Get())
	{
		return;
	}
	UnbindImpactEvents();
	if (!ASC)
	{
		return;
	}
	ImpactASC = ASC;
	ImpactEffectHandle = ASC->OnGameplayEffectAppliedDelegateToTarget.AddUObject(this, &ThisClass::HandleImpactEffectApplied);
	static const FGameplayTag ParrySucceeded = FGameplayTag::RequestGameplayTag(TEXT("Event.ParrySucceeded"), false);
	for (const FGameplayTag& Tag : { knightGameplayTags::Event_Damaged.GetTag(), knightGameplayTags::Event_PoiseBroken.GetTag(),
		knightGameplayTags::Event_Guarded.GetTag(), knightGameplayTags::Event_GuardBroken.GetTag(),
		knightCombat::Event_KnockedDown.GetTag(), ParrySucceeded })
	{
		if (Tag.IsValid())
		{
			ImpactEventHandles.Emplace(Tag, ASC->GenericGameplayEventCallbacks.FindOrAdd(Tag).AddUObject(this, &ThisClass::HandleImpactEvent));
		}
	}
}

void AknightPlayerCameraManager::UnbindImpactEvents()
{
	if (UAbilitySystemComponent* const ASC = ImpactASC.Get())
	{
		ASC->OnGameplayEffectAppliedDelegateToTarget.Remove(ImpactEffectHandle);
		for (const TPair<FGameplayTag, FDelegateHandle>& Pair : ImpactEventHandles)
		{
			if (FGameplayEventMulticastDelegate* const Delegate = ASC->GenericGameplayEventCallbacks.Find(Pair.Key))
			{
				Delegate->Remove(Pair.Value);
			}
		}
	}
	ImpactASC.Reset();
	ImpactEffectHandle.Reset();
	ImpactEventHandles.Reset();
}

FVector AknightPlayerCameraManager::GetDirectionFrom(const AActor* Source) const
{
	const AActor* const Target = GetViewTarget();
	return Source && Target ? (Target->GetActorLocation() - Source->GetActorLocation()).GetSafeNormal2D() : FVector::ZeroVector;
}

void AknightPlayerCameraManager::HandleImpactEffectApplied(UAbilitySystemComponent* Target, const FGameplayEffectSpec& Spec, FActiveGameplayEffectHandle Handle)
{
	// 내가 다른 대상에게 근접 피해를 줬다. 근접 타격만 그로기 피해(SetByCaller)를 싣고 오므로 그걸로 가른다(화상 같은 지속 피해는 제외).
	const UknightCameraImpactSettings* const Settings = LoadedImpactSettings;
	if (!Settings || !Target || Target == ImpactASC.Get())
	{
		return;
	}
	const float Poise = Spec.GetSetByCallerMagnitude(knightGameplayTags::SetByCaller_PoiseDamage, false, -1.f);
	if (Poise < 0.f)
	{
		return;
	}
	// 때린 쪽에서 맞은 쪽으로 민다.
	const FVector Direction = -GetDirectionFrom(Target->GetAvatarActor());
	const FknightCameraImpactReaction& Heavy = Settings->PlayerHeavyHit;
	if (Heavy.bEnabled && Poise >= Heavy.MinStrength)
	{
		PlayImpactReaction(TEXT("PlayerHeavyHit"), Heavy, Poise, Direction);
		return;
	}
	PlayImpactReaction(TEXT("PlayerHit"), Settings->PlayerHit, Poise, Direction);
}

void AknightPlayerCameraManager::HandleImpactEvent(const FGameplayEventData* Payload)
{
	const UknightCameraImpactSettings* const Settings = LoadedImpactSettings;
	const UWorld* const World = GetWorld();
	if (!Settings || !Payload || !World)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	const FVector Direction = GetDirectionFrom(Payload->Instigator.Get());
	const FGameplayTag Tag = Payload->EventTag;
	if (Tag == knightGameplayTags::Event_Damaged)
	{
		// 가드·패링·다운 직후 겹쳐 들어오는 잔여 피해에는 일반 피격 반응을 중복 재생하지 않는다.
		if (Now - LastDefenseEventTime > Settings->DefenseDamageSuppressTime)
		{
			FknightCameraImpactReaction HitReaction = Settings->Damaged;
			const float DamageMag = Payload->EventMagnitude;
			const float HeavyAlpha = FMath::Clamp((DamageMag - 20.f) / 40.f, 0.f, 1.f);
			if (HeavyAlpha > 0.f)
			{
				HitReaction.bEnabled = true;
				HitReaction.FOVPunch = FMath::Max(HitReaction.FOVPunch, FMath::Lerp(2.2f, 3.8f, HeavyAlpha));
				HitReaction.Push = FMath::Max(HitReaction.Push, FMath::Lerp(14.f, 26.f, HeavyAlpha));
				HitReaction.ChromaticAberration = FMath::Max(HitReaction.ChromaticAberration, FMath::Lerp(0.9f, 1.7f, HeavyAlpha));
				HitReaction.Vignette = FMath::Max(HitReaction.Vignette, FMath::Lerp(0.28f, 0.42f, HeavyAlpha));
			}
			PlayImpactReaction(TEXT("Damaged"), HitReaction, DamageMag, Direction);
			if (DamageMag >= 20.f)
			{
				PlayHitShake(FMath::Lerp(0.45f, 0.95f, HeavyAlpha));
			}
		}
		return;
	}
	if (Tag == knightCombat::Event_KnockedDown)
	{
		// 다운·날려짐 피격이 애매하게 밀리는 느낌이 아니라 강하게 꽂히는 타격감으로 체감되도록 충격 펀치·쉐이크·짧은 히트스톱을 결합한다.
		LastDefenseEventTime = Now;
		FknightCameraImpactReaction KnockdownReaction;
		KnockdownReaction.bEnabled = true;
		KnockdownReaction.MinScale = 1.f;
		KnockdownReaction.FOVPunch = -5.5f;
		KnockdownReaction.Push = 36.f;
		KnockdownReaction.ChromaticAberration = 2.6f;
		KnockdownReaction.MotionBlur = 0.65f;
		KnockdownReaction.Vignette = 0.54f;
		KnockdownReaction.AttackTime = 0.02f;
		KnockdownReaction.HoldTime = 0.09f;
		KnockdownReaction.ReleaseTime = 0.34f;
		KnockdownReaction.Cooldown = 0.15f;
		PlayImpactReaction(TEXT("KnockedDown"), KnockdownReaction, 1.f, Direction);
		PlayHeavyImpactShake(1.25f);
		UknightTimeDilationSubsystem::RequestSlowMotion(World, 0.16f, 0.07f);
		return;
	}
	if (Tag == knightGameplayTags::Event_PoiseBroken)
	{
		LastDefenseEventTime = Now;
		FknightCameraImpactReaction PoiseReaction = Settings->PoiseBroken;
		PoiseReaction.bEnabled = true;
		PoiseReaction.FOVPunch = FMath::Max(PoiseReaction.FOVPunch, 4.5f);
		PoiseReaction.Push = FMath::Max(PoiseReaction.Push, 28.f);
		PoiseReaction.ChromaticAberration = FMath::Max(PoiseReaction.ChromaticAberration, 2.3f);
		PoiseReaction.Vignette = FMath::Max(PoiseReaction.Vignette, 0.52f);
		PoiseReaction.AttackTime = FMath::Min(PoiseReaction.AttackTime, 0.03f);
		PlayImpactReaction(TEXT("PoiseBroken"), PoiseReaction, Payload->EventMagnitude, Direction);
		PlayHeavyImpactShake(1.0f);
		return;
	}
	LastDefenseEventTime = Now;
	if (Tag == knightGameplayTags::Event_Guarded)
	{
		PlayImpactReaction(TEXT("Guarded"), Settings->Guarded, 1.f, Direction);
	}
	else if (Tag == knightGameplayTags::Event_GuardBroken)
	{
		// 가드 깨짐: 줌·밀림·색수차·모션 블러·비네트·시간은 DA_CameraImpact의 GuardBroken 값을 그대로 쓴다(코드 하한으로 덮어쓰지 않는다).
		// 흔들림은 가드 큐(GCN_Guard의 Burst Camera Shake)가 맡는다.
		PlayImpactReaction(TEXT("GuardBroken"), Settings->GuardBroken, 1.f, Direction);
	}
	else
	{
		// 패링 성공: 줌 펀치·당기기·색수차·모션 블러·비네트·시간은 DA_CameraImpact의 Parried 값을 그대로 쓴다(코드에서 덮어쓰지 않는다).
		// 흔들림은 패링 큐(GCN_Parry의 Burst Camera Shake)가 맡는다. 여기서 셰이크를 더 얹으면 다음 공격 동작·발밑이 흔들려 읽기 어렵다.
		// 화면 가장자리 광택 펄스(ParryAccentStartTime)는 가운데를 가리지 않아 그대로 둔다.
		PlayImpactReaction(TEXT("Parried"), Settings->Parried, 1.f, Direction);
		ParryAccentStartTime = FPlatformTime::Seconds();
	}
}

void AknightPlayerCameraManager::PlayImpactReaction(FName Moment, const FknightCameraImpactReaction& Reaction, float Strength,
	const FVector& Direction, bool bIgnoreGates)
{
	const UWorld* const World = GetWorld();
	if (!World || (!bIgnoreGates && (!Reaction.bEnabled || Strength < Reaction.MinStrength)))
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	if (!bIgnoreGates)
	{
		double& LastTime = LastImpactTimes.FindOrAdd(Moment, -UE_BIG_NUMBER);
		if (Now - LastTime < Reaction.Cooldown)
		{
			return;
		}
		LastTime = Now;
	}
	const float Alpha = Reaction.FullStrength > Reaction.MinStrength
		? FMath::Clamp((Strength - Reaction.MinStrength) / (Reaction.FullStrength - Reaction.MinStrength), 0.f, 1.f)
		: 1.f;
	// 움직임과 색 갈라짐 모두 화면 흔들림 설정을 따른다(0이면 끈다).
	const float Scale = FMath::Lerp(Reaction.MinScale, 1.f, Alpha) * GetShakeScale();
	if (UknightCameraModifier_Impact* const Modifier = knightCamera::FindOrAddModifier(*this, ImpactModifierClass))
	{
		Modifier->Play(Reaction, Scale, Direction);
		UE_LOG(LogknightCameraImpact, Verbose, TEXT("%s strength %.1f scale %.2f"), *Moment.ToString(), Strength, Scale);
	}
}

void AknightPlayerCameraManager::PlayMonsterWindBlast(float Strength, const FVector& Direction)
{
	if (const UknightCameraImpactSettings* const Settings = LoadedImpactSettings.Get())
	{
		PlayImpactReaction(TEXT("MonsterWindBlast"), Settings->MonsterWindBlast, Strength, Direction);
	}
}

void AknightPlayerCameraManager::SetChargeFocus(float ChargeRatio, bool bCharging)
{
	bChargeFocusActive = bCharging;
	ChargeFocusTarget = bCharging ? FMath::Clamp(ChargeRatio, 0.f, 1.f) : 0.f;
}

void AknightPlayerCameraManager::TriggerFullChargePulse()
{
	PlayHitShake(0.95f);
	PlayHeavyImpactShake(0.45f);
	FknightCameraImpactReaction FullChargeReaction;
	FullChargeReaction.bEnabled = true;
	FullChargeReaction.MinScale = 1.f;
	FullChargeReaction.FOVPunch = 3.2f;
	FullChargeReaction.PullIn = 0.08f;
	FullChargeReaction.ChromaticAberration = 1.35f;
	FullChargeReaction.Vignette = 0.38f;
	FullChargeReaction.AttackTime = 0.025f;
	FullChargeReaction.HoldTime = 0.06f;
	FullChargeReaction.ReleaseTime = 0.22f;
	FullChargeReaction.Cooldown = 0.05f;
	PlayImpactReaction(TEXT("FullChargePulse"), FullChargeReaction, 1.f, FVector::ZeroVector, true);
	FullChargeAccentStartTime = FPlatformTime::Seconds();
}

void AknightPlayerCameraManager::TriggerGroggyOpportunityPulse()
{
	GroggyOpportunityStartTime = FPlatformTime::Seconds();
}

void AknightPlayerCameraManager::PreviewImpactReaction(FName Moment, float Strength)
{
	const UknightCameraImpactSettings* const Settings = LoadedImpactSettings ? LoadedImpactSettings.Get() : ImpactSettings.LoadSynchronous();
	const FStructProperty* const Property = Settings ? FindFProperty<FStructProperty>(Settings->GetClass(), Moment) : nullptr;
	if (!Property || Property->Struct != FknightCameraImpactReaction::StaticStruct())
	{
		UE_LOG(LogTemp, Warning, TEXT("Camera impact reaction '%s' not found."), *Moment.ToString());
		return;
	}
	const FknightCameraImpactReaction& Reaction = *Property->ContainerPtrToValuePtr<FknightCameraImpactReaction>(Settings);
	const float PreviewStrength = Strength > 0.f ? Strength : FMath::Max3(Reaction.FullStrength, Reaction.MinStrength, 1.f);
	// 미리보기는 카메라가 보는 방향으로 민다.
	PlayImpactReaction(Moment, Reaction, PreviewStrength, GetCameraRotation().Vector().GetSafeNormal2D(), true);
}

void AknightPlayerCameraManager::SetRadialPullSource(UknightGroggyFeedbackComponent* Source)
{
	RadialPullSource = Source;
}

void AknightPlayerCameraManager::UpdateViewTarget(FTViewTarget& OutVT, float DeltaTime)
{
	Super::UpdateViewTarget(OutVT, DeltaTime);
	const ULocalPlayer* const LocalPlayer = PCOwner ? PCOwner->GetLocalPlayer() : nullptr;
	UknightSettingsSubsystem* const Settings = LocalPlayer ? LocalPlayer->GetSubsystem<UknightSettingsSubsystem>() : nullptr;
	const bool bCinematicCamera = OutVT.Target && OutVT.Target->IsA<ACineCameraActor>();
	if (Settings && !bCinematicCamera)
	{
		float Offset, Brightness, Gamma;
		Settings->GetEffectiveDisplaySettings(Offset, Brightness, Gamma);
		if (!FMath::IsNearlyZero(Offset))
		{
			// 게임플레이·메뉴 카메라에만 사용자 FOV 보정을 적용한다.
			// 컷신·처형 시네 카메라(19~56도 망원/클로즈업)에 60도 하한 클램프가 걸려 구도가 무너지는 문제를 막는다.
			// 보정으로 60~110도 밖으로 나가지는 않게 하되, 카메라가 원래 그 밖(넓은 연출 등)이면 그 값까지는 그대로 둔다.
			// 예전엔 결과 전체를 60~110으로 잘라 시야각을 81도로만 바꿔도 110도 넘는 연출 카메라가 잘렸다(#1230 B-7).
			const float BaseFOV = OutVT.POV.FOV;
			OutVT.POV.FOV = FMath::Clamp(BaseFOV + Offset, FMath::Min(BaseFOV, 60.f), FMath::Max(BaseFOV, 110.f));
		}
	}

	if (bKnockdownZoomActive)
	{
		if (!KnockdownViewTarget.IsValid() || OutVT.Target != KnockdownViewTarget.Get())
		{
			CancelKnockdownZoom();
			return;
		}
		const double Now = FPlatformTime::Seconds();
		if (bKnockdownZoomReturning && Now - KnockdownZoomReturnStartTime >= KnockdownZoomReturn)
		{
			CancelKnockdownZoom();
			return;
		}
		// OutVT contains this frame's camera mode and user FOV; never subtract from last frame's zoomed FOV.
		const float ZoomWeight = GetKnockdownZoomWeight(Now);
		const float ClampedWeight = FMath::Clamp(ZoomWeight, 0.f, 1.f);
		const float BaseFOV = OutVT.POV.FOV;
		OutVT.POV.FOV = FMath::Clamp(BaseFOV - GetKnockdownZoomDegrees(Now) * ZoomWeight, FMath::Min(BaseFOV, 64.f), 115.f);

		// 시네마틱 로우-와이드 구도 보정: FOV를 좁혀 집중감을 주되, 카메라를 살짝 뒤로 물리고 낮춰
		// 캐릭터의 머리만 보이지 않고 전신 실루엣과 대검 궤적·보스가 한 프레임에 묵직하게 담기도록 한다.
		if (ClampedWeight > KINDA_SMALL_NUMBER && (KnockdownFramingPullBack > 0.f || !FMath::IsNearlyZero(KnockdownFramingHeightOffset)))
		{
			const FRotationMatrix ViewAxes(OutVT.POV.Rotation);
			FVector DesiredLoc = OutVT.POV.Location
				- ViewAxes.GetUnitAxis(EAxis::X) * (KnockdownFramingPullBack * ClampedWeight)
				+ FVector(0.f, 0.f, KnockdownFramingHeightOffset * ClampedWeight);

			if (UWorld* const World = GetWorld())
			{
				FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(KnightGroggyFraming), false, OutVT.Target);
				FHitResult Hit;
				if (World->SweepSingleByChannel(Hit, OutVT.POV.Location, DesiredLoc, FQuat::Identity, ECC_Camera,
					FCollisionShape::MakeSphere(12.f), TraceParams))
				{
					DesiredLoc = Hit.Location;
				}
			}
			OutVT.POV.Location = DesiredLoc;
			OutVT.POV.Rotation.Pitch = FMath::ClampAngle(
				OutVT.POV.Rotation.Pitch + KnockdownFramingPitchOffset * ClampedWeight, ViewPitchMin, ViewPitchMax);
		}
	}
	if (UknightGroggyFeedbackComponent* const Pull = RadialPullSource.Get())
	{
		// Compose on this frame's underlying view (user FOV, lock-on and existing zoom).
		const float BaseFOV = OutVT.POV.FOV;
		OutVT.POV.FOV = FMath::Max(FMath::Min(BaseFOV, 62.f), BaseFOV - Pull->GetRadialPullFOVOffset());
	}
	// 무기 차징 진행도에 따라 시야각을 부드럽게 좁혀 집중감을 주고, 해방 시 빠르게 풀어 폭발적인 개방감을 만든다.
	// 시점이 플레이어 폰이 아닌 컷신 카메라로 넘어가면 차징 FOV 수축을 즉시 해제해 컷신에 섞이지 않게 한다.
	const bool bViewingPawn = PCOwner && OutVT.Target == PCOwner->GetPawn();
	if (!bViewingPawn)
	{
		bChargeFocusActive = false;
		ChargeFocusTarget = 0.f;
		ChargeFocusCurrent = 0.f;
	}
	else
	{
		const float RealDelta = FMath::Max(FApp::GetDeltaTime(), 0.f);
		const float DesiredCharge = bChargeFocusActive ? ChargeFocusTarget : 0.f;
		const float ChargeSpeed = bChargeFocusActive ? 7.f : 11.f;
		ChargeFocusCurrent = FMath::FInterpTo(ChargeFocusCurrent, DesiredCharge, RealDelta, ChargeSpeed);
		if (ChargeFocusCurrent > KINDA_SMALL_NUMBER)
		{
			const float ChargeZoomScale = FMath::Clamp(GetShakeScale(), 0.f, 1.5f);
			const float EasedCharge = FMath::Pow(ChargeFocusCurrent, 0.75f);
			OutVT.POV.FOV = FMath::Clamp(OutVT.POV.FOV - (EasedCharge * 5.5f * ChargeZoomScale), 5.f, 170.f);
		}
	}
	// 전투 순간 카메라 반응의 시야각은 사용자 FOV 보정과 다른 줌을 모두 더한 뒤에 뺀다(110도 자르기에 묻히지 않게).
	if (const UknightCameraModifier_Impact* const Impact = ImpactModifierClass
		? Cast<UknightCameraModifier_Impact>(FindCameraModifierByClass(ImpactModifierClass)) : nullptr)
	{
		OutVT.POV.FOV = FMath::Clamp(OutVT.POV.FOV - Impact->GetFOVDelta(), 5.f, 170.f);
	}
}

float AknightPlayerCameraManager::GetKnockdownZoomDegrees(double Now) const
{
	if (!bKnockdownPunched || KnockdownPunchDegrees <= 0.f)
	{
		return KnockdownZoomDegrees;
	}
	const float Alpha = KnockdownPunchTime > 0.f
		? FMath::Clamp(static_cast<float>((Now - KnockdownPunchStartTime) / KnockdownPunchTime), 0.f, 1.f) : 1.f;
	// 확 당기는 느낌: 처음에 거의 다 가고 끝에 멈춘다.
	return KnockdownZoomDegrees + KnockdownPunchDegrees * (1.f - FMath::Square(1.f - Alpha));
}

void AknightPlayerCameraManager::PunchKnockdownZoom(float ExtraDegrees, float Seconds)
{
	if (!bKnockdownZoomActive || bKnockdownZoomReturning || ExtraDegrees <= 0.f)
	{
		return;
	}
	bKnockdownPunched = true;
	KnockdownPunchDegrees = ExtraDegrees;
	KnockdownPunchTime = FMath::Max(Seconds, 0.f);
	KnockdownPunchStartTime = FPlatformTime::Seconds();
}

float AknightPlayerCameraManager::GetKnockdownZoomWeight(double Now) const
{
	if (bKnockdownZoomReturning)
	{
		const float Alpha = KnockdownZoomReturn > 0.f
			? FMath::Clamp(static_cast<float>((Now - KnockdownZoomReturnStartTime) / KnockdownZoomReturn), 0.f, 1.f) : 1.f;
		// Explosive snap-out on release with a subtle shockwave wide-FOV rebound (-0.12) before settling.
		const float FastOut = 1.f - FMath::Pow(1.f - Alpha, 2.6f);
		const float Rebound = FMath::Sin(Alpha * PI) * (1.f - Alpha) * 0.14f;
		return KnockdownZoomReturnStartWeight * ((1.f - FastOut) - Rebound);
	}
	const float Alpha = KnockdownZoomEnter > 0.f
		? FMath::Clamp(static_cast<float>((Now - KnockdownZoomStartTime) / KnockdownZoomEnter), 0.f, 1.f) : 1.f;
	return Alpha * Alpha * (3.f - 2.f * Alpha);
}

void AknightPlayerCameraManager::StartKnockdownZoom(AActor* InViewTarget, float Degrees, float EnterSeconds, double StartRealTime)
{
	CancelKnockdownZoom();
	if (!InViewTarget || Degrees <= 0.f)
	{
		return;
	}
	SetRadialPullSource(InViewTarget->FindComponentByClass<UknightGroggyFeedbackComponent>());
	KnockdownViewTarget = InViewTarget;
	KnockdownZoomDegrees = Degrees;
	KnockdownZoomEnter = FMath::Max(EnterSeconds, 0.f);
	KnockdownZoomStartTime = StartRealTime;
	bKnockdownZoomActive = true;
}

void AknightPlayerCameraManager::ReturnKnockdownZoom(float ReturnSeconds)
{
	if (!bKnockdownZoomActive || bKnockdownZoomReturning)
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	KnockdownZoomReturnStartWeight = GetKnockdownZoomWeight(Now);
	KnockdownZoomReturnStartTime = Now;
	KnockdownZoomReturn = FMath::Max(ReturnSeconds, 0.f);
	bKnockdownZoomReturning = true;
}

void AknightPlayerCameraManager::CancelKnockdownZoom()
{
	bKnockdownZoomActive = false;
	bKnockdownZoomReturning = false;
	bKnockdownPunched = false;
	KnockdownViewTarget.Reset();
}

void AknightPlayerCameraManager::SetCameraCachePOV(const FMinimalViewInfo& InPOV)
{
	// This is the view after both targets, their blend, and impact shake have been evaluated.
	const UWorld* World = GetWorld();
	const auto* Raid = World ? World->GetGameState<AknightRaidGameState>() : nullptr;
	const auto* Rules = Raid ? Raid->GetRaidDefinition() : nullptr;
	const AActor* Subject = Raid ? Raid->GetFinishCameraSubject() : nullptr;
	const float Clearance = Rules ? Rules->FinishPresentation.WaterCameraClearance : 0.f;
	if (Clearance > 0.f && Raid->GetRaidPhase() != EknightRaidPhase::Failed && Raid->GetRaidPhase() != EknightRaidPhase::Returning
		&& (Subject || Raid->IsIntroPlaying() || Raid->GetRaidPhase() == EknightRaidPhase::Success))
	{
		float PlaneZ, CrestZ;
		if (UknightWaterRippleSubsystem::FindWaterSurface(World, InPOV.Location, PlaneZ, &CrestZ))
		{
			// Use the envelope so passing waves cannot bob the camera. Round the join with the authored path.
			const double Floor = CrestZ + Clearance;
			constexpr double Knee = 24.0;
			const double Height = InPOV.Location.Z - Floor;
			if (Height < Knee)
			{
				FMinimalViewInfo SafePOV = InPOV;
				SafePOV.Location.Z = Floor + FMath::Square(FMath::Max(0.0, Height + Knee)) / (4.0 * Knee);
				if (Subject)
				{
					const FVector ToSubject = Subject->GetActorLocation() - InPOV.Location;
					if (FVector::DotProduct(ToSubject, InPOV.Rotation.Vector()) > 0.0 && ToSubject.Size2D() > 1.0)
					{
						const FVector RaisedToSubject = Subject->GetActorLocation() - SafePOV.Location;
						SafePOV.Rotation.Pitch += RaisedToSubject.Rotation().Pitch - ToSubject.Rotation().Pitch;
					}
				}
				Super::SetCameraCachePOV(SafePOV);
				return;
			}
		}
	}
	Super::SetCameraCachePOV(InPOV);
}

void AknightPlayerCameraManager::UpdateCamera(float DeltaTime)
{
	RefreshImpactBinding();
	Super::UpdateCamera(DeltaTime);
	ApplyExposureStabilization();

	if (bKnockdownZoomActive)
	{
		const float ShakeScale = FMath::Clamp(GetShakeScale(), 0.f, 2.f);
		if (ShakeScale > KINDA_SMALL_NUMBER)
		{
			const double Now = FPlatformTime::Seconds();
			FPostProcessSettings ImpactPP;
			if (RadialPullSource.IsValid() && RadialPullSource->UsesRaidPeripheralTone())
			{
				// Blend out the same grade that was visible at release. A zero blend
				// restores the active map volumes, including spatially varying grades.
				const double GradeTime = bKnockdownZoomReturning ? KnockdownZoomReturnStartTime : Now;
				const float Punch = bKnockdownPunched ? FMath::SmoothStep(0.f, FMath::Max(KnockdownPunchTime, .05f),
					static_cast<float>(GradeTime - KnockdownPunchStartTime)) : 0.f;
				const float Saturation = FMath::Lerp(.64f, 1.12f, Punch);
				const float Contrast = FMath::Lerp(1.f, 1.055f, Punch);
				ImpactPP.bOverride_ColorSaturation = true;
				ImpactPP.ColorSaturation = FVector4(Saturation, Saturation, Saturation, 1.f);
				ImpactPP.bOverride_ColorContrast = true;
				ImpactPP.ColorContrast = FVector4(Contrast, Contrast, Contrast, 1.f);
				ImpactPP.bOverride_SceneFringeIntensity = true;
				ImpactPP.SceneFringeIntensity = FMath::Lerp(.65f, 1.8f, Punch);
				ImpactPP.bOverride_VignetteIntensity = true;
				ImpactPP.VignetteIntensity = .55f;
				const float Weight = FMath::Clamp(GetKnockdownZoomWeight(Now) * ShakeScale, 0.f, 1.f);
				if (Weight > 0.f) AddCachedPPBlend(ImpactPP, Weight, VTBlendOrder_Override);
			}
			else if (!bKnockdownZoomReturning)
			{
				const float Weight = FMath::Clamp(GetKnockdownZoomWeight(Now), 0.f, 1.f) * ShakeScale;
				ImpactPP.bOverride_VignetteIntensity = true;
				ImpactPP.VignetteIntensity = FMath::Lerp(0.4f, 0.72f, Weight);
				ImpactPP.bOverride_SceneFringeIntensity = true;
				ImpactPP.SceneFringeIntensity = 2.4f * Weight;
				// (2026-10-20) 슬로 동안 색을 빼서(집중) 맞는 순간 색이 터지게 한다. 맞은 뒤(펀치~멈춤)에는 채도·대비를 올리고 색수차를 크게.
				ImpactPP.bOverride_ColorSaturation = true;
				if (bKnockdownPunched)
				{
					ImpactPP.ColorSaturation = FVector4(1.25f, 1.25f, 1.25f, 1.f);
					ImpactPP.bOverride_ColorContrast = true;
					ImpactPP.ColorContrast = FVector4(1.15f, 1.15f, 1.15f, 1.f);
					ImpactPP.SceneFringeIntensity = 4.5f * Weight;
				}
				else
				{
					const float Sat = FMath::Lerp(1.f, 0.55f, Weight);
					ImpactPP.ColorSaturation = FVector4(Sat, Sat, Sat, 1.f);
				}
				AddCachedPPBlend(ImpactPP, FMath::Clamp(Weight, 0.f, 1.f), VTBlendOrder_Override);
			}
			else
			{
				const float ReturnAlpha = KnockdownZoomReturn > 0.f
					? FMath::Clamp(static_cast<float>((Now - KnockdownZoomReturnStartTime) / KnockdownZoomReturn), 0.f, 1.f) : 1.f;
				const float Pulse = FMath::Pow(1.f - ReturnAlpha, 1.4f) * KnockdownZoomReturnStartWeight * ShakeScale;
				if (Pulse > KINDA_SMALL_NUMBER)
				{
					ImpactPP.bOverride_SceneFringeIntensity = true;
					ImpactPP.SceneFringeIntensity = 5.0f * Pulse;
					ImpactPP.bOverride_VignetteIntensity = true;
					ImpactPP.VignetteIntensity = FMath::Lerp(0.4f, 0.68f, Pulse);
					AddCachedPPBlend(ImpactPP, FMath::Clamp(Pulse, 0.f, 1.f), VTBlendOrder_Override);
				}
			}
		}
	}

	// 패링 성공·보스 그로기 기회·풀차지·강공격 예고·무기 차징 시 화면 가장자리와 비네트를 차별화해 전투 흐름이 직관적으로 읽히게 한다.
	// 컷신 카메라로 시점이 넘어간 동안에는 전투 강조 연출이 섞이지 않도록 비활성화한다.
	const bool bViewingPlayerPawn = PCOwner && GetViewTarget() == PCOwner->GetPawn();
	const float AccentShakeScale = FMath::Clamp(GetShakeScale(), 0.f, 1.5f);
	LastGroggyOpportunityAlpha = 0.f;
	if (!bViewingPlayerPawn)
	{
		ParryAccentStartTime = -1.0;
		FullChargeAccentStartTime = -1.0;
		GroggyOpportunityStartTime = -1.0;
		LastAttackWarningAlpha = 0.f;
		bLastAttackWarningUnblockable = false;
	}
	else
	{
		// 화면 흔들림을 0으로 꺼도 보스 공격 경고·그로기 기회·패링·풀차지 테두리 알림과 타이머 만료는 유지하고,
		// 색수차·비네트·채도 펄스 같은 화면 자극 요소만 흔들림 배율에 비례시킨다.
		const float EdgeCueScale = FMath::Clamp(AccentShakeScale, 0.75f, 1.5f);
		const double NowReal = FPlatformTime::Seconds();
		bool bInstantEdgeAccentActive = false;
		if (ParryAccentStartTime >= 0.0)
		{
			constexpr float ParryAccentDuration = 0.24f;
			const float Age = static_cast<float>(NowReal - ParryAccentStartTime);
			if (Age >= ParryAccentDuration)
			{
				ParryAccentStartTime = -1.0;
			}
			else
			{
				const float BasePulse = FMath::Pow(1.f - Age / ParryAccentDuration, 1.7f);
				HoldStatusEdge(FLinearColor(0.55f, 0.92f, 1.f, 1.f), FMath::Clamp(0.75f * BasePulse * EdgeCueScale, 0.f, 1.f));
				if (AccentShakeScale > KINDA_SMALL_NUMBER)
				{
					const float Pulse = BasePulse * AccentShakeScale;
					FPostProcessSettings ParryPP;
					ParryPP.bOverride_ColorSaturation = true;
					const float Sat = 1.f + 0.18f * Pulse;
					ParryPP.ColorSaturation = FVector4(Sat, Sat, Sat, 1.f);
					AddCachedPPBlend(ParryPP, FMath::Clamp(Pulse, 0.f, 1.f), VTBlendOrder_Override);
				}
				bInstantEdgeAccentActive = true;
			}
		}
		if (GroggyOpportunityStartTime >= 0.0)
		{
			constexpr float GroggyAttack = 0.08f;
			constexpr float GroggyHold = 0.22f;
			constexpr float GroggyRelease = 0.55f;
			constexpr float GroggyTotal = GroggyAttack + GroggyHold + GroggyRelease;
			const float Age = static_cast<float>(NowReal - GroggyOpportunityStartTime);
			if (Age >= GroggyTotal)
			{
				GroggyOpportunityStartTime = -1.0;
			}
			else
			{
				float Envelope = 1.f;
				if (Age < GroggyAttack)
				{
					Envelope = FMath::Lerp(0.35f, 1.f, FMath::SmoothStep(0.f, GroggyAttack, Age));
				}
				else if (Age > GroggyAttack + GroggyHold)
				{
					const float ReleaseAlpha = FMath::Clamp((Age - GroggyAttack - GroggyHold) / GroggyRelease, 0.f, 1.f);
					Envelope = FMath::Pow(1.f - ReleaseAlpha, 1.6f);
				}
				LastGroggyOpportunityAlpha = FMath::Clamp(Envelope, 0.f, 1.f);
				if (!bInstantEdgeAccentActive)
				{
					// 보스 그로기는 일반 스태거와 구분되는 밝은 금백색 기회 테두리로 알린다.
					HoldStatusEdge(FLinearColor(1.f, 0.92f, 0.62f, 1.f), FMath::Clamp(0.62f * LastGroggyOpportunityAlpha * EdgeCueScale, 0.f, 1.f));
					bInstantEdgeAccentActive = true;
				}
				if (AccentShakeScale > KINDA_SMALL_NUMBER)
				{
					const float Pulse = LastGroggyOpportunityAlpha * AccentShakeScale;
					FPostProcessSettings GroggyPP;
					GroggyPP.bOverride_VignetteIntensity = true;
					GroggyPP.VignetteIntensity = 0.20f;
					GroggyPP.bOverride_ColorSaturation = true;
					const float Sat = 1.f + 0.12f * Pulse;
					GroggyPP.ColorSaturation = FVector4(Sat, Sat, Sat, 1.f);
					GroggyPP.bOverride_ColorContrast = true;
					const float Contrast = 1.f + 0.04f * Pulse;
					GroggyPP.ColorContrast = FVector4(Contrast, Contrast, Contrast, 1.f);
					AddCachedPPBlend(GroggyPP, FMath::Clamp(Pulse * 0.72f, 0.f, 0.85f), VTBlendOrder_Override);
				}
			}
		}
		if (FullChargeAccentStartTime >= 0.0)
		{
			constexpr float FullChargeAccentDuration = 0.24f;
			const float Age = static_cast<float>(NowReal - FullChargeAccentStartTime);
			if (Age >= FullChargeAccentDuration)
			{
				FullChargeAccentStartTime = -1.0;
			}
			else
			{
				const float EdgePulse = FMath::Pow(1.f - Age / FullChargeAccentDuration, 1.8f) * EdgeCueScale;
				if (!bInstantEdgeAccentActive)
				{
					HoldStatusEdge(FLinearColor(1.f, 0.82f, 0.35f, 1.f), FMath::Clamp(0.58f * EdgePulse, 0.f, 1.f));
					bInstantEdgeAccentActive = true;
				}
			}
		}

		// 보스 강공격 경고(가드 불가/회피 전용 vs 패링 가능): 예비 동작 압박 비네트 후 타격 직전 밝은 반전 펄스로 구분한다.
		float TargetWarningAlpha = 0.f;
		bool bUrgentUnblockable = false;
		bool bUrgentImminent = false;
		if (const UWorld* const World = GetWorld())
		{
			if (const UknightAttackWarningSubsystem* const Warnings = World->GetSubsystem<UknightAttackWarningSubsystem>())
			{
				for (const FknightActiveAttackWarning& Warning : Warnings->GetWarnings())
				{
					if (Warning.Duration <= KINDA_SMALL_NUMBER)
					{
						continue;
					}
					const float Remaining = Warning.GetRemaining();
					if (Remaining <= 0.f)
					{
						continue;
					}
					const float Progress = FMath::Clamp(Warning.Elapsed / Warning.Duration, 0.f, 1.f);
					const bool bUnblockable = !Warning.bParryable || Warning.bRollOnly;
					const float Urgency = FMath::Clamp(0.25f + 0.75f * Progress, 0.f, 1.f) * (bUnblockable ? 1.f : 0.78f);
					if (Urgency > TargetWarningAlpha)
					{
						TargetWarningAlpha = Urgency;
						bUrgentUnblockable = bUnblockable;
						bUrgentImminent = Remaining <= 0.28f || Progress >= 0.78f;
					}
				}
			}
		}
		const float RealDelta = FMath::Max(FApp::GetDeltaTime(), 0.f);
		const float WarningSpeed = TargetWarningAlpha > LastAttackWarningAlpha ? 14.f : 10.f;
		LastAttackWarningAlpha = FMath::FInterpTo(LastAttackWarningAlpha, TargetWarningAlpha, RealDelta, WarningSpeed);
		if (LastAttackWarningAlpha < 0.01f)
		{
			LastAttackWarningAlpha = 0.f;
			bLastAttackWarningUnblockable = false;
		}
		else
		{
			if (TargetWarningAlpha > 0.f)
			{
				bLastAttackWarningUnblockable = bUrgentUnblockable;
			}
			const float WarningEdgeLevel = LastAttackWarningAlpha * EdgeCueScale;
			if (!bInstantEdgeAccentActive)
			{
				if (bLastAttackWarningUnblockable)
				{
					// 가드·패링 불가 위험 경고: 적홍색 테두리(타격 직전 선명하게 반전 강조).
					const FLinearColor DangerColor = bUrgentImminent
						? FLinearColor(1.f, 0.28f, 0.12f, 1.f)
						: FLinearColor(0.88f, 0.12f, 0.06f, 1.f);
					const float EdgeStrength = bUrgentImminent ? 0.56f : 0.28f;
					HoldStatusEdge(DangerColor, FMath::Clamp(EdgeStrength * WarningEdgeLevel, 0.f, 1.f));
				}
				else
				{
					// 패링 가능 강공격 경고: 적색과 구분되는 앰버-골드 테두리(패링 직전 밝은 백금색 전환).
					const FLinearColor ParryWarnColor = bUrgentImminent
						? FLinearColor(1.f, 0.90f, 0.58f, 1.f)
						: FLinearColor(1.f, 0.72f, 0.25f, 1.f);
					const float EdgeStrength = bUrgentImminent ? 0.44f : 0.22f;
					HoldStatusEdge(ParryWarnColor, FMath::Clamp(EdgeStrength * WarningEdgeLevel, 0.f, 1.f));
				}
			}
			if (AccentShakeScale > KINDA_SMALL_NUMBER)
			{
				const float WarningLevel = LastAttackWarningAlpha * AccentShakeScale;
				FPostProcessSettings WarningPP;
				WarningPP.bOverride_VignetteIntensity = true;
				if (bLastAttackWarningUnblockable)
				{
					WarningPP.VignetteIntensity = bUrgentImminent
						? 0.44f
						: FMath::Lerp(0.42f, 0.68f, LastAttackWarningAlpha);
					if (bUrgentImminent)
					{
						WarningPP.bOverride_SceneFringeIntensity = true;
						WarningPP.SceneFringeIntensity = 0.9f * WarningLevel;
					}
					else
					{
						WarningPP.bOverride_ColorSaturation = true;
						const float Sat = FMath::Lerp(1.f, 0.88f, LastAttackWarningAlpha);
						WarningPP.ColorSaturation = FVector4(Sat, Sat, Sat, 1.f);
					}
				}
				else
				{
					WarningPP.VignetteIntensity = bUrgentImminent
						? 0.36f
						: FMath::Lerp(0.42f, 0.56f, LastAttackWarningAlpha);
				}
				AddCachedPPBlend(WarningPP, FMath::Clamp(WarningLevel * 0.65f, 0.f, 0.75f), VTBlendOrder_Override);
			}
		}

		if (AccentShakeScale > KINDA_SMALL_NUMBER && ChargeFocusCurrent > 0.02f)
		{
			FPostProcessSettings ChargePP;
			ChargePP.bOverride_VignetteIntensity = true;
			ChargePP.VignetteIntensity = FMath::Lerp(0.42f, 0.62f, ChargeFocusCurrent);
			AddCachedPPBlend(ChargePP, FMath::Clamp(ChargeFocusCurrent * 0.5f * AccentShakeScale, 0.f, 0.65f), VTBlendOrder_Override);
		}
	}

	// Brightness/gamma compose on the final game view after all volume/camera blends.
	// A camera PP override would replace authored grading and depend on camera ticks.
}

void AknightPlayerCameraManager::ApplyExposureStabilization()
{
	const UWorld* const World = GetWorld();
	if (!bStabilizeAutoExposure || !World || !World->IsGameWorld())
	{
		return;
	}

	bool bHasMethod = false;
	EAutoExposureMethod Method = EAutoExposureMethod::AEM_Histogram;
	bool bHasMin = false;
	bool bHasMax = false;
	float LevelMin = AutoExposureMinEV100;
	float LevelMax = AutoExposureMaxEV100;

	auto InspectSettings = [&](const FPostProcessSettings& PP)
	{
		if (PP.bOverride_AutoExposureMethod)
		{
			bHasMethod = true;
			Method = PP.AutoExposureMethod;
		}
		if (PP.bOverride_AutoExposureMinBrightness)
		{
			bHasMin = true;
			LevelMin = PP.AutoExposureMinBrightness;
		}
		if (PP.bOverride_AutoExposureMaxBrightness)
		{
			bHasMax = true;
			LevelMax = PP.AutoExposureMaxBrightness;
		}
	};

	// 레벨의 활성 PostProcessVolume(GetPostProcessVolumeIterator는 우선순위 오름차순 반환)과 카메라 캐시 블렌드를 확인한다.
	const FVector CameraLoc = GetCameraLocation();
	for (IInterface_PostProcessVolume& Volume : World->GetPostProcessVolumeIterator())
	{
		const FPostProcessVolumeProperties Props = Volume.GetProperties();
		if (Props.bIsEnabled && Props.Settings && Props.BlendWeight > 0.f && (Props.bIsUnbound || Volume.EncompassesPoint(CameraLoc, 0.f, nullptr)))
		{
			InspectSettings(*Props.Settings);
		}
	}

	const TArray<FPostProcessSettings>* Blends = nullptr;
	const TArray<float>* Weights = nullptr;
	GetCachedPostProcessBlends(Blends, Weights);
	if (Blends && Weights)
	{
		for (int32 Index = 0; Index < Blends->Num(); ++Index)
		{
			if (Weights->IsValidIndex(Index) && (*Weights)[Index] > KINDA_SMALL_NUMBER)
			{
				InspectSettings((*Blends)[Index]);
			}
		}
	}

	// 수동 노출(AEM_Manual)이 지정된 구간은 레벨 의도를 그대로 둔다.
	if (bHasMethod && Method == EAutoExposureMethod::AEM_Manual)
	{
		return;
	}

	// 레벨이 노출 범위를 정하지 않았으면(타이틀·메인 메뉴 정비소 등) 그대로 둔다. 기본 범위를 걸면 어두운 실내가 검게 나온다.
	const bool bLevelRange = bHasMin && bHasMax;
	if (!bLevelRange && !bApplyDefaultRangeWithoutLevelRange)
	{
		return;
	}

	float EffectiveMin = AutoExposureMinEV100;
	float EffectiveMax = FMath::Max(AutoExposureMinEV100, AutoExposureMaxEV100);
	// 레벨 범위가 아주 넓으면(튜토리얼 4~20 등) 넓게 적응하도록 둔 것이라 범위는 건드리지 않고 속도만 늦춘다.
	// 가운데로 좁히면 어두운 곳에서도 밝은 곳 노출에 고정되어 화면이 검게 나온다.
	bool bOverrideRange = true;
	if (bLevelRange)
	{
		const float MinVal = FMath::Min(LevelMin, LevelMax);
		const float MaxVal = FMath::Max(LevelMin, LevelMax);
		if (MaxVal - MinVal > AutoExposureNarrowMaxLevelSpan)
		{
			bOverrideRange = false;
		}
		else if (MaxVal - MinVal > AutoExposureMaxEVSpan)
		{
			const float Mid = 0.5f * (MinVal + MaxVal);
			const float HalfSpan = 0.5f * FMath::Max(AutoExposureMaxEVSpan, 0.f);
			EffectiveMin = Mid - HalfSpan;
			EffectiveMax = Mid + HalfSpan;
		}
		else
		{
			EffectiveMin = MinVal;
			EffectiveMax = MaxVal;
		}
	}

	// AutoExposureBias와 AutoExposureMethod는 덮어쓰지 않아 맵별 색 보정과 DisplayCalibration을 유지한다.
	FPostProcessSettings ExposurePP;
	ExposurePP.bOverride_AutoExposureMinBrightness = bOverrideRange;
	ExposurePP.AutoExposureMinBrightness = EffectiveMin;
	ExposurePP.bOverride_AutoExposureMaxBrightness = bOverrideRange;
	ExposurePP.AutoExposureMaxBrightness = EffectiveMax;
	ExposurePP.bOverride_AutoExposureHighPercent = true;
	ExposurePP.AutoExposureHighPercent = AutoExposureHighPercent;
	ExposurePP.bOverride_AutoExposureSpeedUp = true;
	ExposurePP.AutoExposureSpeedUp = AutoExposureSpeedUp;
	ExposurePP.bOverride_AutoExposureSpeedDown = true;
	ExposurePP.AutoExposureSpeedDown = AutoExposureSpeedDown;
	AddCachedPPBlend(ExposurePP, 1.f, VTBlendOrder_Base);
}

float AknightPlayerCameraManager::GetShakeScale() const
{
	const ULocalPlayer* const LocalPlayer = PCOwner ? PCOwner->GetLocalPlayer() : nullptr;
	UknightSettingsSubsystem* const Settings = LocalPlayer ? LocalPlayer->GetSubsystem<UknightSettingsSubsystem>() : nullptr;
	const UknightSharedSettings* const Shared = Settings ? Settings->GetSharedSettings() : nullptr;
	return Shared ? Shared->CameraShakeScale : 1.f;
}

UCameraShakeBase* AknightPlayerCameraManager::StartCameraShake(TSubclassOf<UCameraShakeBase> ShakeClass, const FAddCameraShakeParams& Params)
{
	// Every shake (gameplay cues, abilities, the helpers below) passes through here.
	FAddCameraShakeParams Scaled = Params;
	Scaled.Scale *= GetShakeScale();
	if (Scaled.Scale <= 0.f)
	{
		return nullptr;
	}
	// 몬스터 큰 공격의 착지 셰이크에는 카메라 반응을 같이 건다. 세기는 설정 배율을 곱하기 전 값(거리 감쇠만 반영).
	if (LoadedImpactSettings && ShakeClass && ShakeClass == LoadedImpactSettings->MonsterImpactShake)
	{
		PlayImpactReaction(TEXT("MonsterImpact"), LoadedImpactSettings->MonsterImpact, Params.Scale, FVector::ZeroVector);
	}
	return Super::StartCameraShake(ShakeClass, Scaled);
}

void AknightPlayerCameraManager::PlayHitShake(float Intensity)
{
	if (HitShake && Intensity > 0.f)
	{
		StartCameraShake(HitShake, Intensity);
	}
}

void AknightPlayerCameraManager::PlayHeavyImpactShake(float Intensity)
{
	if (HeavyImpactShake && Intensity > 0.f)
	{
		StartCameraShake(HeavyImpactShake, Intensity);
	}
}

void AknightPlayerCameraManager::StartRoarShockwave(USceneComponent* Source, FName Socket)
{
	if (!RoarShockwaveClass)
	{
		return;
	}
	UknightCameraModifier_RoarShockwave* Modifier = Cast<UknightCameraModifier_RoarShockwave>(FindCameraModifierByClass(RoarShockwaveClass));
	if (!Modifier)
	{
		Modifier = Cast<UknightCameraModifier_RoarShockwave>(AddNewCameraModifier(RoarShockwaveClass));
	}
	if (Modifier)
	{
		Modifier->StartRoar(Source, Socket);
	}
}

void AknightPlayerCameraManager::StopRoarShockwave(const USceneComponent* Source)
{
	if (UknightCameraModifier_RoarShockwave* const Modifier = RoarShockwaveClass ? Cast<UknightCameraModifier_RoarShockwave>(FindCameraModifierByClass(RoarShockwaveClass)) : nullptr)
	{
		Modifier->StopRoar(Source);
	}
}

void AknightPlayerCameraManager::StartDarkness(UPrimitiveComponent* Source)
{
	if (UknightCameraModifier_Darkness* const Modifier = knightCamera::FindOrAddModifier(*this, DarknessClass))
	{
		Modifier->StartDarkness(Source);
	}
	SetLockOnBlocked(true);
}

void AknightPlayerCameraManager::StopDarkness(const UPrimitiveComponent* Source)
{
	if (UknightCameraModifier_Darkness* const Modifier = DarknessClass ? Cast<UknightCameraModifier_Darkness>(FindCameraModifierByClass(DarknessClass)) : nullptr)
	{
		Modifier->StopDarkness(Source);
	}
	SetLockOnBlocked(false);
}

void AknightPlayerCameraManager::SetLockOnBlocked(bool bBlocked) const
{
	const APawn* const Pawn = PCOwner ? PCOwner->GetPawn() : nullptr;
	if (UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn))
	{
		ASC->SetLooseGameplayTagCount(knightGameplayTags::State_LockOn_Blocked, bBlocked ? 1 : 0);
	}
}

void AknightPlayerCameraManager::FlashDarkness(const UPrimitiveComponent* Source, float Strength, float Seconds)
{
	if (UknightCameraModifier_Darkness* const Modifier = DarknessClass ? Cast<UknightCameraModifier_Darkness>(FindCameraModifierByClass(DarknessClass)) : nullptr)
	{
		Modifier->Flash(Source, Strength, Seconds);
	}
}

void AknightPlayerCameraManager::SetDarknessSilhouette(const UPrimitiveComponent* Source, bool bVisible)
{
	if (UknightCameraModifier_Darkness* const Modifier = DarknessClass ? Cast<UknightCameraModifier_Darkness>(FindCameraModifierByClass(DarknessClass)) : nullptr)
	{
		Modifier->SetSilhouette(Source, bVisible);
	}
}

void AknightPlayerCameraManager::SetDarknessWarning(const UPrimitiveComponent* Source, const FVector& Location, float Strength, float RearApproachStrength, bool bAllowEdge)
{
	if (UknightCameraModifier_Darkness* const Modifier = DarknessClass ? Cast<UknightCameraModifier_Darkness>(FindCameraModifierByClass(DarknessClass)) : nullptr)
	{
		Modifier->SetWarning(Source, Location, Strength, RearApproachStrength, bAllowEdge);
	}
}

void AknightPlayerCameraManager::SetDarknessEcho(const UPrimitiveComponent* Source, const FVector& Origin, float Radius, float Strength,
	const FLinearColor& Tint)
{
	if (UknightCameraModifier_Darkness* const Modifier = DarknessClass ? Cast<UknightCameraModifier_Darkness>(FindCameraModifierByClass(DarknessClass)) : nullptr)
	{
		Modifier->SetEcho(Source, Origin, Radius, Strength, Tint);
	}
}

void AknightPlayerCameraManager::StartDeafen(float Seconds)
{
	if (UknightCameraModifier_Deafen* const Modifier = knightCamera::FindOrAddModifier(*this, DeafenClass))
	{
		Modifier->StartDeafen(Seconds);
	}
}

void AknightPlayerCameraManager::StartSonicNearMiss()
{
	if (UknightCameraModifier_Deafen* const Modifier = knightCamera::FindOrAddModifier(*this, DeafenClass))
	{
		Modifier->StartNearMiss();
	}
}

void AknightPlayerCameraManager::HoldSonicJitter()
{
	if (UknightCameraModifier_Deafen* const Modifier = knightCamera::FindOrAddModifier(*this, DeafenClass))
	{
		Modifier->HoldJitter();
	}
}

void AknightPlayerCameraManager::HoldVeil(const FLinearColor& Tint, float Strength)
{
	if (UknightCameraModifier_Veil* const Modifier = knightCamera::FindOrAddModifier(*this, VeilClass))
	{
		Modifier->Hold(Tint, Strength);
	}
}

void AknightPlayerCameraManager::HoldStatusEdge(const FLinearColor& Tint, float Strength)
{
	if (UknightCameraModifier_StatusEdge* const Modifier = knightCamera::FindOrAddModifier(*this, StatusEdgeClass))
	{
		Modifier->Hold(Tint, Strength);
	}
}

void AknightPlayerCameraManager::ForEachLocalCamera(const UObject* WorldContext, TFunctionRef<void(AknightPlayerCameraManager&)> Function)
{
	UWorld* const World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World || !World->IsGameWorld())
	{
		return;
	}
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* const PC = It->Get();
		if (AknightPlayerCameraManager* const Camera = PC && PC->IsLocalController() ? Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager) : nullptr)
		{
			Function(*Camera);
		}
	}
}
