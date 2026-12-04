#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/knightCameraImpactSettings.h"
#include "Camera/knightCameraModifier_Impact.h"
#include "Camera/knightCameraModifier_StatusEdge.h"
#include "Camera/knightPlayerCameraManager.h"
#include "Combat/knightCombatLibrary.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Misc/App.h"
#include "Misc/ScopeExit.h"
#include "System/knightGameplayTags.h"
#include "knightCharacter.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKnightCombatCameraFeedbackTest, "Knight.Camera.CombatFeedback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKnightCombatCameraFeedbackTest::RunTest(const FString& Parameters)
{
	UWorld* const World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Isolated camera feedback world"), World))
	{
		return false;
	}
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		// BeginPlay된 액터는 월드를 내리기 전에 EndPlay를 받아야 한다. 생략하면 다음 GC가 컴포넌트를 파괴하면서 EndPlay를 부르고,
		// 같은 GC에서 이미 파괴 중인 MID(MID_M_PP_GroggyPull)에 파라미터를 써서 에디터가 치명 오류로 종료된다.
		for (FActorIterator It(World); It; ++It)
		{
			It->RouteEndPlay(EEndPlayReason::Quit);
		}
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	};
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();

	UClass* const KnightClass = LoadClass<AknightCharacter>(nullptr, TEXT("/Game/Knight/Blueprints/Character/BP_Knight.BP_Knight_C"));
	if (!TestNotNull(TEXT("Knight class"), KnightClass))
	{
		return false;
	}

	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AknightCharacter* const Knight = World->SpawnActor<AknightCharacter>(KnightClass, FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
	APlayerController* const PC = World->SpawnActor<APlayerController>(Spawn);
	ACameraActor* const CutsceneCam = World->SpawnActor<ACameraActor>(FVector(300.f, 0.f, 150.f), FRotator::ZeroRotator, Spawn);
	AActor* const Attacker = World->SpawnActor<AActor>(FVector(250.f, 0.f, 0.f), FRotator::ZeroRotator, Spawn);
	if (!TestNotNull(TEXT("Knight"), Knight) || !TestNotNull(TEXT("PC"), PC)
		|| !TestNotNull(TEXT("CutsceneCam"), CutsceneCam) || !TestNotNull(TEXT("Attacker"), Attacker))
	{
		return false;
	}

	PC->PlayerCameraManagerClass = AknightPlayerCameraManager::StaticClass();
	PC->SpawnPlayerCameraManager();
	AknightPlayerCameraManager* const CamMgr = Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager);
	if (!TestNotNull(TEXT("Knight PlayerCameraManager"), CamMgr))
	{
		return false;
	}
	if (!CamMgr->HasActorBegunPlay())
	{
		CamMgr->DispatchBeginPlay();
	}
	TestTrue(TEXT("Camera manager began play"), CamMgr->HasActorBegunPlay());
	PC->Player = NewObject<ULocalPlayer>(GEngine);
	ON_SCOPE_EXIT { PC->Player = nullptr; };
	PC->SetPawn(Knight);
	static_cast<APawn*>(Knight)->APawn::PossessedBy(PC);
	PC->SetViewTarget(Knight);

	UknightAbilitySystemComponent* const ASC = CastChecked<UknightAbilitySystemComponent>(Knight->GetAbilitySystemComponent());
	ASC->InitAbilityActorInfo(Knight, Knight);
	ASC->bSuppressGameplayCues = true;

	const double SavedDelta = FApp::GetDeltaTime();
	ON_SCOPE_EXIT { FApp::SetDeltaTime(SavedDelta); };
	FApp::SetDeltaTime(0.05);

	auto StepCamera = [&](int32 Frames)
	{
		for (int32 Index = 0; Index < Frames; ++Index)
		{
			World->TimeSeconds += 0.05;
			CamMgr->UpdateCamera(0.05f);
		}
	};

	// 초기 기준 FOV 측정 및 ASC 이벤트 바인딩 활성화.
	StepCamera(3);
	const float BaselineFOV = CamMgr->GetFOVAngle();
	TestTrue(TEXT("Baseline FOV is valid"), BaselineFOV > 40.f && BaselineFOV < 130.f);

	// 1) 무기 차징 집중 FOV 수축 + 풀차지 펄스 + 컷신 전환 시 즉시 해제 검증.
	CamMgr->SetChargeFocus(1.0f, true);
	StepCamera(12);
	const float ChargedFOV = CamMgr->GetFOVAngle();
	TestTrue(TEXT("Charge focus narrows FOV noticeably while viewing pawn"), ChargedFOV < BaselineFOV - 3.5f);

	CamMgr->TriggerFullChargePulse();
	StepCamera(1);
	const UknightCameraModifier_Impact* const ImpactMod = Cast<UknightCameraModifier_Impact>(
		CamMgr->FindCameraModifierByClass(UknightCameraModifier_Impact::StaticClass()));
	TestNotNull(TEXT("Impact modifier created on full charge pulse"), ImpactMod);
	if (ImpactMod)
	{
		TestTrue(TEXT("Full charge pulse adds positive FOV punch"), ImpactMod->GetFOVDelta() > 2.0f);
	}

	// 컷신 카메라로 시점이 넘어가면 차징 FOV 수축이 컷신에 섞이지 않아야 한다.
	PC->SetViewTarget(CutsceneCam);
	StepCamera(2);
	PC->SetViewTarget(Knight);
	StepCamera(12);
	TestTrue(TEXT("FOV restores cleanly after charge focus ends"), FMath::Abs(CamMgr->GetFOVAngle() - BaselineFOV) < 0.5f);

	// 2) 패링 성공(Event.ParrySucceeded) 줌 펀치·가장자리 강조 검증. 줌 세기는 DA_CameraImpact의 Parried 값을 따른다.
	const FGameplayTag ParryTag = FGameplayTag::RequestGameplayTag(TEXT("Event.ParrySucceeded"), false);
	if (TestTrue(TEXT("Event.ParrySucceeded tag exists"), ParryTag.IsValid()))
	{
		FGameplayEventData ParryPayload;
		ParryPayload.EventTag = ParryTag;
		ParryPayload.Instigator = Attacker;
		ParryPayload.Target = Knight;
		ParryPayload.EventMagnitude = 1.f;
		ASC->HandleGameplayEvent(ParryTag, &ParryPayload);
		StepCamera(1);
		const UknightCameraModifier_Impact* const ParryImpact = Cast<UknightCameraModifier_Impact>(
			CamMgr->FindCameraModifierByClass(UknightCameraModifier_Impact::StaticClass()));
		if (TestNotNull(TEXT("Parry activates impact modifier"), ParryImpact))
		{
			const UknightCameraImpactSettings* const ImpactSettings = LoadObject<UknightCameraImpactSettings>(nullptr,
				TEXT("/Game/Knight/Camera/DA_CameraImpact.DA_CameraImpact"));
			const float ExpectedPunch = ImpactSettings ? ImpactSettings->Parried.FOVPunch : 0.f;
			TestTrue(TEXT("Parry FOV punch follows DA_CameraImpact Parried"), ExpectedPunch > 0.f
				&& FMath::IsNearlyEqual(ParryImpact->GetFOVDelta(), ExpectedPunch, 0.25f));
		}
		const UknightCameraModifier_StatusEdge* const StatusEdge = Cast<UknightCameraModifier_StatusEdge>(
			CamMgr->FindCameraModifierByClass(UknightCameraModifier_StatusEdge::StaticClass()));
		TestNotNull(TEXT("Parry triggers status edge accent"), StatusEdge);
	}

	// 2-b) 가드 브레이크(Event.GuardBroken) 반응이 코드 하한 없이 DA_CameraImpact의 GuardBroken 값을 그대로 따르는지 검증.
	StepCamera(15);
	{
		FGameplayEventData GuardBreakPayload;
		GuardBreakPayload.EventTag = knightGameplayTags::Event_GuardBroken.GetTag();
		GuardBreakPayload.Instigator = Attacker;
		GuardBreakPayload.Target = Knight;
		GuardBreakPayload.EventMagnitude = 1.f;
		ASC->HandleGameplayEvent(GuardBreakPayload.EventTag, &GuardBreakPayload);
		StepCamera(1);
		const UknightCameraModifier_Impact* const BreakImpact = Cast<UknightCameraModifier_Impact>(
			CamMgr->FindCameraModifierByClass(UknightCameraModifier_Impact::StaticClass()));
		const UknightCameraImpactSettings* const ImpactSettings = LoadObject<UknightCameraImpactSettings>(nullptr,
			TEXT("/Game/Knight/Camera/DA_CameraImpact.DA_CameraImpact"));
		if (TestNotNull(TEXT("GuardBroken activates impact modifier"), BreakImpact)
			&& TestNotNull(TEXT("DA_CameraImpact loaded for GuardBroken"), ImpactSettings))
		{
			const float ExpectedFOV = ImpactSettings->GuardBroken.FOVPunch;
			TestTrue(TEXT("GuardBroken FOV punch follows DA_CameraImpact without hardcoded floor"),
				ExpectedFOV > 0.f && FMath::IsNearlyEqual(BreakImpact->GetFOVDelta(), ExpectedFOV, 0.25f));
		}
		if (ImpactSettings)
		{
			const TArray<FPostProcessSettings>* PPList = nullptr;
			const TArray<float>* PPWeights = nullptr;
			CamMgr->GetCachedPostProcessBlends(PPList, PPWeights);
			float MaxFringe = 0.f;
			float MaxVignette = 0.f;
			if (PPList && PPWeights)
			{
				for (int32 Index = 0; Index < PPList->Num() && Index < PPWeights->Num(); ++Index)
				{
					if ((*PPWeights)[Index] <= 0.f) continue;
					const FPostProcessSettings& PP = (*PPList)[Index];
					if (PP.bOverride_SceneFringeIntensity) MaxFringe = FMath::Max(MaxFringe, PP.SceneFringeIntensity);
					if (PP.bOverride_VignetteIntensity) MaxVignette = FMath::Max(MaxVignette, PP.VignetteIntensity);
				}
			}
			TestTrue(TEXT("GuardBroken chromatic aberration matches DA_CameraImpact without floor override"),
				FMath::IsNearlyEqual(MaxFringe, ImpactSettings->GuardBroken.ChromaticAberration, 0.1f));
			TestTrue(TEXT("GuardBroken vignette matches DA_CameraImpact without floor override"),
				FMath::IsNearlyEqual(MaxVignette, ImpactSettings->GuardBroken.Vignette, 0.05f));
		}
	}

	// 3) 다운 피격(Event.KnockedDown) 광각 충격 펀치 검증.
	StepCamera(15);
	FGameplayEventData KnockdownPayload;
	KnockdownPayload.EventTag = knightCombat::Event_KnockedDown.GetTag();
	KnockdownPayload.Instigator = Attacker;
	KnockdownPayload.Target = Knight;
	KnockdownPayload.EventMagnitude = 1.f;
	ASC->HandleGameplayEvent(KnockdownPayload.EventTag, &KnockdownPayload);
	StepCamera(1);
	if (const UknightCameraModifier_Impact* const KnockImpact = Cast<UknightCameraModifier_Impact>(
		CamMgr->FindCameraModifierByClass(UknightCameraModifier_Impact::StaticClass())))
	{
		TestTrue(TEXT("Knockdown produces wide negative FOV shock (<= -4 deg)"), KnockImpact->GetFOVDelta() <= -4.0f);
	}

	// 4) 일반 피격(Event.Damaged) 강피격 스케일링 검증(억제 시간 경과 후).
	StepCamera(15);
	FGameplayEventData LightDmg;
	LightDmg.EventTag = knightGameplayTags::Event_Damaged.GetTag();
	LightDmg.Instigator = Attacker;
	LightDmg.Target = Knight;
	LightDmg.EventMagnitude = 10.f;
	ASC->HandleGameplayEvent(LightDmg.EventTag, &LightDmg);
	StepCamera(1);
	const UknightCameraModifier_Impact* const DmgImpact = Cast<UknightCameraModifier_Impact>(
		CamMgr->FindCameraModifierByClass(UknightCameraModifier_Impact::StaticClass()));
	const float LightDelta = DmgImpact ? DmgImpact->GetFOVDelta() : 0.f;

	StepCamera(15);
	FGameplayEventData HeavyDmg = LightDmg;
	HeavyDmg.EventMagnitude = 60.f;
	ASC->HandleGameplayEvent(HeavyDmg.EventTag, &HeavyDmg);
	StepCamera(1);
	const float HeavyDelta = DmgImpact ? DmgImpact->GetFOVDelta() : 0.f;
	TestTrue(TEXT("Heavy damage triggers stronger camera punch than light damage"), HeavyDelta > LightDelta + 0.8f);

	return true;
}
#endif
