#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/knightCameraComponent.h"
#include "Camera/knightCameraMode_LockOn.h"
#include "Camera/knightCameraModifier_StatusEdge.h"
#include "Camera/knightCameraOcclusionHandler.h"
#include "Camera/knightPlayerCameraManager.h"
#include "Combat/knightAttackWarningSubsystem.h"
#include "Combat/knightTargetLockComponent.h"
#include "Components/BoxComponent.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Misc/App.h"
#include "Misc/ScopeExit.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "knightCharacter.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKnightGroggyAndWarningCameraTest, "Knight.Camera.GroggyAndWarning",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKnightGroggyAndWarningCameraTest::RunTest(const FString& Parameters)
{
	UWorld* const World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Isolated groggy/warning world"), World))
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
	AActor* const BossStub = World->SpawnActor<AActor>(FVector(400.f, 0.f, 100.f), FRotator::ZeroRotator, Spawn);
	USceneComponent* const BossRoot = BossStub ? NewObject<USceneComponent>(BossStub) : nullptr;
	if (BossStub && BossRoot)
	{
		BossStub->SetRootComponent(BossRoot);
		BossRoot->RegisterComponent();
		BossStub->SetActorLocation(FVector(400.f, 0.f, 100.f));
	}
	if (!TestNotNull(TEXT("Knight"), Knight) || !TestNotNull(TEXT("PC"), PC)
		|| !TestNotNull(TEXT("CutsceneCam"), CutsceneCam) || !TestNotNull(TEXT("BossRoot"), BossRoot))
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
	PC->Player = NewObject<ULocalPlayer>(GEngine);
	ON_SCOPE_EXIT { PC->Player = nullptr; };
	PC->SetPawn(Knight);
	static_cast<APawn*>(Knight)->APawn::PossessedBy(PC);
	PC->SetViewTarget(Knight);

	UknightAbilitySystemComponent* const ASC = CastChecked<UknightAbilitySystemComponent>(Knight->GetAbilitySystemComponent());
	ASC->InitAbilityActorInfo(Knight, Knight);
	ASC->bSuppressGameplayCues = true;

	UknightAttackWarningSubsystem* const Warnings = World->GetSubsystem<UknightAttackWarningSubsystem>();
	if (!TestNotNull(TEXT("AttackWarningSubsystem"), Warnings))
	{
		return false;
	}

	const double SavedDelta = FApp::GetDeltaTime();
	ON_SCOPE_EXIT { FApp::SetDeltaTime(SavedDelta); };
	FApp::SetDeltaTime(0.05);

	auto StepCamera = [&](int32 Frames)
	{
		for (int32 Index = 0; Index < Frames; ++Index)
		{
			World->TimeSeconds += 0.05;
			Warnings->Tick(0.05f);
			CamMgr->UpdateCamera(0.05f);
		}
	};

	StepCamera(2);

	// 1) 보스 그로기 기회 펄스: 밝은 기회 테두리 강조 활성화 + 컷신 전환 시 즉시 해제 검증.
	CamMgr->TriggerGroggyOpportunityPulse();
	StepCamera(1);
	TestTrue(TEXT("Groggy opportunity pulse activates immediately (>= 0.30)"), CamMgr->GetGroggyOpportunityAlpha() >= 0.30f);
	TestNotNull(TEXT("Groggy opportunity creates status edge modifier"),
		Cast<UknightCameraModifier_StatusEdge>(CamMgr->FindCameraModifierByClass(UknightCameraModifier_StatusEdge::StaticClass())));

	PC->SetViewTarget(CutsceneCam);
	StepCamera(1);
	TestEqual(TEXT("Cutscene camera clears groggy opportunity alpha"), CamMgr->GetGroggyOpportunityAlpha(), 0.f);
	PC->SetViewTarget(Knight);
	StepCamera(2);

	// 2) 보스 가드/패링 불가 강공격 예고: 위험 압박 비네트 활성화 및 종료 시 감쇠 검증.
	FknightAttackWarningSettings UnblockableSettings;
	UnblockableSettings.bEnabled = true;
	UnblockableSettings.bParryable = false;
	UnblockableSettings.bRollOnly = true;
	const int32 UnblockableId = Warnings->Start(BossRoot, UnblockableSettings, 1.0f);
	TestTrue(TEXT("Unblockable warning started"), UnblockableId > 0);
	StepCamera(8);
	TestTrue(TEXT("Unblockable warning raises camera warning alpha (> 0.25)"), CamMgr->GetAttackWarningAlpha() > 0.25f);
	TestTrue(TEXT("Unblockable warning flagged as unblockable"), CamMgr->IsAttackWarningUnblockable());

	Warnings->Stop(UnblockableId);
	StepCamera(12);
	TestTrue(TEXT("Stopping unblockable warning decays camera warning alpha (< 0.10)"), CamMgr->GetAttackWarningAlpha() < 0.10f);

	// 3) 패링 가능 강공격 예고: 위험 적색과 구분되는 패링 가능 상태로 기록되는지 검증.
	FknightAttackWarningSettings ParryableSettings;
	ParryableSettings.bEnabled = true;
	ParryableSettings.bParryable = true;
	ParryableSettings.bRollOnly = false;
	const int32 ParryableId = Warnings->Start(BossRoot, ParryableSettings, 1.0f);
	TestTrue(TEXT("Parryable warning started"), ParryableId > 0);
	StepCamera(8);
	TestTrue(TEXT("Parryable warning raises camera warning alpha (> 0.20)"), CamMgr->GetAttackWarningAlpha() > 0.20f);
	TestFalse(TEXT("Parryable warning distinguished from unblockable"), CamMgr->IsAttackWarningUnblockable());
	Warnings->Stop(ParryableId);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKnightLockOnCameraStabilityTest, "Knight.Camera.LockOnStability",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKnightLockOnCameraStabilityTest::RunTest(const FString& Parameters)
{
	UWorld* const World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Isolated lock-on stability world"), World))
	{
		return false;
	}
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		// 위 테스트와 같은 이유로 EndPlay를 먼저 보낸 뒤 월드를 내린다.
		for (FActorIterator It(World); It; ++It)
		{
			It->RouteEndPlay(EEndPlayReason::Quit);
		}
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	};
	World->InitializeActorsForPlay(FURL());

	UClass* const KnightClass = LoadClass<AknightCharacter>(nullptr, TEXT("/Game/Knight/Blueprints/Character/BP_Knight.BP_Knight_C"));
	UClass* const BossClass = LoadClass<AknightMonsterCharacterBase>(nullptr, TEXT("/Game/Knight/Creatures/Janhyang/BP_Janhyang.BP_Janhyang_C"));
	if (!TestNotNull(TEXT("Knight class"), KnightClass) || !TestNotNull(TEXT("Janhyang class"), BossClass))
	{
		return false;
	}

	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AknightCharacter* const Knight = World->SpawnActor<AknightCharacter>(KnightClass, FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
	APlayerController* const PC = World->SpawnActor<APlayerController>(Spawn);
	AknightMonsterCharacterBase* const Boss = World->SpawnActor<AknightMonsterCharacterBase>(BossClass, FVector(650.f, 0.f, 0.f), FRotator(0.f, 180.f, 0.f), Spawn);
	AActor* const WallActor = World->SpawnActor<AActor>(FVector(-200.f, 0.f, 100.f), FRotator::ZeroRotator, Spawn);
	UBoxComponent* const WallBox = WallActor ? NewObject<UBoxComponent>(WallActor) : nullptr;
	if (WallActor && WallBox)
	{
		WallActor->Tags.Add(TEXT("CameraBlock"));
		WallBox->InitBoxExtent(FVector(40.f, 200.f, 200.f));
		WallBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		WallBox->SetCollisionResponseToAllChannels(ECR_Ignore);
		WallBox->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
		WallActor->SetRootComponent(WallBox);
		WallBox->RegisterComponent();
		WallActor->SetActorLocation(FVector(-200.f, 0.f, 100.f));
	}
	if (!TestNotNull(TEXT("Knight"), Knight) || !TestNotNull(TEXT("PC"), PC)
		|| !TestNotNull(TEXT("Boss"), Boss) || !TestNotNull(TEXT("WallBox"), WallBox))
	{
		return false;
	}

	PC->Player = NewObject<ULocalPlayer>(GEngine);
	ON_SCOPE_EXIT { PC->Player = nullptr; };
	PC->SetPawn(Knight);
	static_cast<APawn*>(Knight)->APawn::PossessedBy(PC);
	PC->SetViewTarget(Knight);
	PC->SetControlRotation(FRotator::ZeroRotator);

	UknightAbilitySystemComponent* const ASC = CastChecked<UknightAbilitySystemComponent>(Knight->GetAbilitySystemComponent());
	ASC->InitAbilityActorInfo(Knight, Knight);
	ASC->bSuppressGameplayCues = true;
	if (!Knight->HasActorBegunPlay())
	{
		Knight->DispatchBeginPlay();
	}
	if (!Boss->HasActorBegunPlay())
	{
		Boss->DispatchBeginPlay();
	}

	// 1) 벽·기둥 가림 복귀 지연(RecoveryHoldTime): 당겨진 직후 1프레임 틈에 바로 바깥으로 튀지 않아야 한다.
	UknightCameraOcclusionHandler* const Occlusion = NewObject<UknightCameraOcclusionHandler>(Knight);
	const FVector Pivot(0.f, 0.f, 100.f);
	const FVector Desired(-420.f, 0.f, 100.f);
	Occlusion->ResolveCameraLocation(Knight, Pivot, Desired, 0.05f);
	const float PulledFraction = Occlusion->GetCurrentFraction();
	TestTrue(TEXT("Wall pulls camera in immediately (< 0.70)"), PulledFraction < 0.70f);

	WallBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Occlusion->ResolveCameraLocation(Knight, Pivot, Desired, 0.05f);
	const float HeldFraction = Occlusion->GetCurrentFraction();
	TestTrue(TEXT("Recovery hold prevents immediate single-frame outward bounce"), FMath::IsNearlyEqual(HeldFraction, PulledFraction, 0.005f));

	for (int32 Step = 0; Step < 10; ++Step)
	{
		Occlusion->ResolveCameraLocation(Knight, Pivot, Desired, 0.05f);
	}
	TestTrue(TEXT("Camera smoothly eases back out after hold expires"), Occlusion->GetCurrentFraction() > PulledFraction + 0.20f);

	// 2) 대형 비행 보스 락온 고도 프레이밍(암 길이·시야각 확대) 및 머리 위 급선회 요 감쇠 검증.
	UknightTargetLockComponent* const TargetLock = Knight->FindComponentByClass<UknightTargetLockComponent>();
	UknightCameraComponent* const CameraComp = Knight->FindComponentByClass<UknightCameraComponent>();
	if (!TestNotNull(TEXT("TargetLockComponent"), TargetLock) || !TestNotNull(TEXT("CameraComponent"), CameraComp))
	{
		return false;
	}
	TestTrue(TEXT("TargetLock locks onto Janhyang"), TargetLock->TryLockOn());

	FMinimalViewInfo GroundView;
	for (int32 Step = 0; Step < 25; ++Step)
	{
		TargetLock->TickComponent(0.05f, LEVELTICK_All, nullptr);
		CameraComp->GetCameraView(0.05f, GroundView);
	}
	const UknightCameraMode_LockOn* const LockOnMode = Cast<UknightCameraMode_LockOn>(CameraComp->GetActiveCameraMode());
	const float GroundFOV = GroundView.FOV;
	const float GroundExtraArm = LockOnMode ? LockOnMode->GetCurrentExtraArm() : 0.f;
	const float GroundDist2D = FVector::Dist2D(Knight->GetActorLocation(), GroundView.Location);

	Boss->SetActorLocation(FVector(650.f, 0.f, 850.f), false, nullptr, ETeleportType::TeleportPhysics);
	FMinimalViewInfo AirborneView;
	for (int32 Step = 0; Step < 30; ++Step)
	{
		TargetLock->TickComponent(0.05f, LEVELTICK_All, nullptr);
		CameraComp->GetCameraView(0.05f, AirborneView);
	}
	const float AirborneFOV = AirborneView.FOV;
	const float AirborneExtraArm = LockOnMode ? LockOnMode->GetCurrentExtraArm() : 0.f;
	const float AirborneDist2D = FVector::Dist2D(Knight->GetActorLocation(), AirborneView.Location);
	TestTrue(TEXT("Airborne boss lock-on widens FOV noticeably (>= +3 deg)"), AirborneFOV >= GroundFOV + 3.0f);
	TestTrue(TEXT("Airborne boss lock-on adds elevation extra arm (>= +80 cm)"), AirborneExtraArm >= GroundExtraArm + 80.f);
	// +35도 상향 시선에서도 cos(35°) 투영 축소와 기본 상향 줌인으로 카메라가 캐릭터에 바짝 붙지 않고 수평 거리의 90% 이상을 유지해야 한다.
	TestTrue(TEXT("Airborne boss lock-on resists tight zoom-in (>= 90% of ground horizontal distance)"), AirborneDist2D >= GroundDist2D * 0.90f);

	// 머리 바로 위를 급통과할 때 한 프레임에 180도 급회전(짐벌 튐)이 발생하지 않아야 한다.
	Boss->SetActorLocation(FVector(15.f, 0.f, 700.f), false, nullptr, ETeleportType::TeleportPhysics);
	for (int32 Step = 0; Step < 5; ++Step)
	{
		TargetLock->TickComponent(0.05f, LEVELTICK_All, nullptr);
	}
	const float YawBeforePass = PC->GetControlRotation().Yaw;
	Boss->SetActorLocation(FVector(-15.f, 0.f, 700.f), false, nullptr, ETeleportType::TeleportPhysics);
	TargetLock->TickComponent(0.05f, LEVELTICK_All, nullptr);
	const float YawDeltaOnOverheadPass = FMath::Abs(FMath::FindDeltaAngleDegrees(YawBeforePass, PC->GetControlRotation().Yaw));
	TestTrue(TEXT("Overhead flyby dampens abrupt yaw whip (< 25 deg/frame)"), YawDeltaOnOverheadPass < 25.f);

	return true;
}
#endif
