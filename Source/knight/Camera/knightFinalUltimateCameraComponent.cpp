#include "Camera/knightFinalUltimateCameraComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/knightCameraComponent.h"
#include "Camera/knightCinematicCameraUtils.h"
#include "Camera/knightPlayerCameraManager.h"
#include "CineCameraActor.h"
#include "CineCameraComponent.h"
#include "Combat/knightTimeDilationSubsystem.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidGameMode.h"
#include "Settings/knightGameUserSettings.h"
#include "System/knightGameplayTags.h"
#include "knight.h"

namespace
{
	// 보스 최후 궁극기 카메라 값 화면 표시(조절용).
	TAutoConsoleVariable<int32> CVarDebugFinalUltimateCamera(TEXT("knight.Camera.DebugFinalUltimate"), 0,
		TEXT("1 = 보스 최후 궁극기 카메라(보스, 프로필, 단계, 더한 거리·시야각·올려다보기·끌림, 연출 컷 남은 시간)를 화면에 표시, 0 = 끔."),
		ECVF_Cheat);

	/** 처형 대기에 들어갈 때 쓸 구도의 Stages 키. */
	const TCHAR* const ExecutionReadyKey = TEXT("ExecutionReady");

	FknightFinalUltimateCameraBeat MakeBeat(float ExtraArmLength, float ExtraFOV, float ExtraPitch = 0.f, float BossPull = 0.f,
		float ShakeIntensity = 0.f, bool bReturnControl = false)
	{
		FknightFinalUltimateCameraBeat Beat;
		Beat.ExtraArmLength = ExtraArmLength;
		Beat.ExtraFOV = ExtraFOV;
		Beat.ExtraPitch = ExtraPitch;
		Beat.BossPull = BossPull;
		Beat.ShakeIntensity = ShakeIntensity;
		Beat.bReturnControl = bReturnControl;
		return Beat;
	}

	FknightFinalUltimateShot MakeShot(float Yaw, float DistanceScale, float HeightScale, float AimHeightScale, float FieldOfView,
		float FollowTime, float DriftIn = 0.f)
	{
		FknightFinalUltimateShot Shot;
		Shot.Yaw = Yaw;
		Shot.DistanceScale = DistanceScale;
		Shot.HeightScale = HeightScale;
		Shot.AimHeightScale = AimHeightScale;
		Shot.FieldOfView = FieldOfView;
		Shot.FollowTime = FollowTime;
		Shot.DriftIn = DriftIn;
		return Shot;
	}

	FknightFinalUltimateColorGrade MakeColorGrade(const FLinearColor& SceneTint, const FLinearColor& ColorGain, float Saturation,
		float Contrast, float VignetteIntensity, float IntroWeight, float ActiveWeight)
	{
		FknightFinalUltimateColorGrade Grade;
		Grade.SceneTint = SceneTint;
		Grade.ColorGain = ColorGain;
		Grade.Saturation = Saturation;
		Grade.Contrast = Contrast;
		Grade.VignetteIntensity = VignetteIntensity;
		Grade.IntroWeight = IntroWeight;
		Grade.ActiveWeight = ActiveWeight;
		return Grade;
	}

	/** 단계 enum 값의 이름(프로필 Stages의 키). */
	template<typename TEnum>
	FName StageName(TEnum Stage)
	{
		const UEnum* const Enum = StaticEnum<TEnum>();
		return Enum ? FName(*Enum->GetNameStringByValue(static_cast<int64>(Stage))) : NAME_None;
	}
}

void UknightCameraModifier_FinalUltimateGrade::SetGrade(const FknightFinalUltimateColorGrade& InGrade, float InTargetWeight)
{
	Grade = InGrade;
	TargetWeight = FMath::Clamp(InTargetWeight, 0.f, 1.f);
	ActiveFadeOutTime = FMath::Max(InGrade.FadeOutTime, 0.05f);
}

void UknightCameraModifier_FinalUltimateGrade::ClearGrade(float InFadeOutTime)
{
	TargetWeight = 0.f;
	ActiveFadeOutTime = FMath::Max(InFadeOutTime, 0.05f);
}

bool UknightCameraModifier_FinalUltimateGrade::ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV)
{
	const float RealDelta = FMath::Max(FApp::GetDeltaTime(), 0.f);
	const bool bEntering = TargetWeight > CurrentWeight;
	const float Duration = bEntering ? FMath::Max(Grade.FadeInTime, 0.05f) : ActiveFadeOutTime;
	CurrentWeight = FMath::FInterpConstantTo(CurrentWeight, TargetWeight, RealDelta, 1.f / Duration);
	return Super::ModifyCamera(DeltaTime, InOutPOV);
}

void UknightCameraModifier_FinalUltimateGrade::ModifyPostProcess(float DeltaTime, float& PostProcessBlendWeight,
	FPostProcessSettings& PostProcessSettings)
{
	if (CurrentWeight <= KINDA_SMALL_NUMBER)
	{
		return;
	}
	// 맵의 PostProcessVolume에 설정된 고유 SceneColorTint·ColorContrast(어두운 톤·강한 대비)는 보존하고,
	// 궁극기·처형 전용 ColorGain·채도·비네트만 부드럽게 덧입힌다.
	PostProcessSettings.bOverride_ColorGain = true;
	PostProcessSettings.ColorGain = FVector4(Grade.ColorGain.R, Grade.ColorGain.G, Grade.ColorGain.B, 1.f);
	PostProcessSettings.bOverride_ColorSaturation = true;
	PostProcessSettings.ColorSaturation = FVector4(Grade.Saturation, Grade.Saturation, Grade.Saturation, 1.f);
	PostProcessSettings.bOverride_VignetteIntensity = true;
	PostProcessSettings.VignetteIntensity = Grade.VignetteIntensity;
	PostProcessBlendWeight = FMath::Clamp(CurrentWeight, 0.f, 1.f);
}

UknightFinalUltimateCameraComponent::UknightFinalUltimateCameraComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	// 기본값은 시작점이다. 모두 바뀔 수 있는 값(BP_Knight → FinalUltimateCamera).
	DefaultProfile.Intro = MakeShot(25.f, 1.8f, 0.4f, 0.2f, 55.f, 0.5f);
	DefaultProfile.Base = MakeBeat(250.f, 5.f);

	// 잔열: 경기장 가운데에 몸을 박고 브레스를 흩뿌린 뒤 불의 고리를 퍼뜨린다.
	// 몸을 박을 때 경기장 전체, 고리 때 앞쪽 고리 두 개가 함께 보이게 더 빼고, 찌른 뒤 밀려날 때 크게 빼며 한 번 크게 흔든다.
	Janyeol.Intro = MakeShot(25.f, 2.6f, 0.45f, 0.15f, 62.f, 0.5f, 0.08f);
	Janyeol.ColorGrade = MakeColorGrade(FLinearColor(1.06f, 0.94f, 0.88f), FLinearColor(1.08f, 0.96f, 0.90f), 1.12f, 1.08f, 0.58f, 0.85f, 0.55f);
	Janyeol.Base = MakeBeat(250.f, 5.f);
	Janyeol.Stages.Add(TEXT("BodyDrop"), MakeBeat(350.f, 6.f));
	Janyeol.Stages.Add(TEXT("Breath"), MakeBeat(300.f, 6.f, 0.f, 0.f, 0.f, true));
	Janyeol.Stages.Add(TEXT("RingWarning"), MakeBeat(450.f, 8.f, 0.f, 0.f, 0.35f, true));
	Janyeol.Stages.Add(TEXT("Ring"), MakeBeat(450.f, 8.f, 0.f, 0.f, 0.f, true));
	Janyeol.Stages.Add(TEXT("CoreExposed"), MakeBeat(250.f, 4.f, 0.f, 0.15f));
	{
		FknightFinalUltimateCameraBeat Push = MakeBeat(650.f, 10.f, 0.f, 0.f, 0.9f);
		Push.BlendTime = 0.3f;
		Janyeol.Stages.Add(TEXT("Push"), Push);
	}

	// 잔향: 하늘로 떠올라 날갯짓마다 음파를 쏜다. 발동 때 아래에서 올려다보고, 궁극기 동안 잔향이 화면 위쪽에 오게 올려다본다.
	// 대공명에서 한 단계 더 넓히며 잔향 쪽으로 살짝 끌고, 추락은 떨어지는 잔향을 따라가는 2초 컷.
	Janhyang.Intro = MakeShot(15.f, 2.05f, -0.15f, -0.12f, 62.f, 0.5f, 0.08f);
	Janhyang.ColorGrade = MakeColorGrade(FLinearColor(0.88f, 0.98f, 1.08f), FLinearColor(0.90f, 1.00f, 1.12f), 0.88f, 1.10f, 0.55f, 0.85f, 0.45f);
	Janhyang.Base = MakeBeat(300.f, 5.f, 8.f);
	Janhyang.Stages.Add(TEXT("Ascend"), MakeBeat(300.f, 5.f, 10.f));
	for (const TCHAR* const Stage : { TEXT("Wingbeat"), TEXT("Outward"), TEXT("WallWarning"), TEXT("Echo") })
	{
		Janhyang.Stages.Add(Stage, MakeBeat(300.f, 5.f, 8.f, 0.f, 0.f, true));
	}
	Janhyang.Stages.Add(TEXT("GrandResonance"), MakeBeat(450.f, 8.f, 10.f, 0.3f, 0.f, true));
	Janhyang.Stages.Add(TEXT("RoarRecovery"), MakeBeat(300.f, 5.f, 6.f));
	{
		FknightFinalUltimateCameraBeat Fall = MakeBeat(300.f, 5.f);
		Fall.ShotSeconds = 2.f;
		Fall.Shot = MakeShot(40.f, 2.2f, 0.5f, -0.1f, 60.f, 0.18f);
		Fall.Shot.BlendIn = 0.35f;
		Fall.Shot.BlendOut = 0.8f;
		Janhyang.Stages.Add(TEXT("Fall"), Fall);
	}

	// 흑관: 결정을 흡수하고 기둥을 세운 뒤 쓸기·결정 창, 마지막에 맵 전체 폭발.
	// 발동은 흑관과 주변 결정이 함께 보이는 넓은 컷, 기둥이 솟을 때 짧게 흔들고, 패링 성공 때 흑관 쪽으로 시선을 끈다.
	// 폭발 직전 크게 넓히고, 붕괴는 무너지는 흑관을 잡는 2초 컷.
	Heukgwan.Intro = MakeShot(30.f, 2.2f, 0.55f, -0.15f, 64.f, 0.6f, 0.08f);
	// 포효(1.4초 지점부터 1.2배)가 날개를 펴고 우는 순간까지 이어지게 둔다.
	Heukgwan.IntroSeconds = 2.6f;
	// 배경은 어둡고 차갑게 눌러 보라 공격과 흑관의 빛만 떠오르게 한다. 진행할수록 짙어진다(HandleCollapseStage).
	Heukgwan.ColorGrade = MakeColorGrade(FLinearColor(0.80f, 0.82f, 0.95f), FLinearColor(0.60f, 0.61f, 0.78f), 0.70f, 1.20f, 0.85f, 0.90f, 0.70f);
	Heukgwan.Base = MakeBeat(300.f, 5.f);
	Heukgwan.Stages.Add(TEXT("Absorb"), MakeBeat(350.f, 6.f));
	Heukgwan.Stages.Add(TEXT("PillarWarning"), MakeBeat(300.f, 5.f, 0.f, 0.f, 0.f, true));
	Heukgwan.Stages.Add(TEXT("Rise"), MakeBeat(300.f, 5.f, 0.f, 0.f, 0.35f, true));
	for (const TCHAR* const Stage : { TEXT("BlinkWarning"), TEXT("BreathReady") })
	{
		Heukgwan.Stages.Add(Stage, MakeBeat(350.f, 6.f, 0.f, 0.f, 0.f, true));
	}
	// 불을 뿜는 순간 크게 한 번 흔든다. 쓸기 동안의 울림은 어빌리티가 불과 플레이어 거리에 맞춰 이어 준다.
	Heukgwan.Stages.Add(TEXT("Sweep"), MakeBeat(350.f, 6.f, 0.f, 0.f, 1.f, true));
	for (const TCHAR* const Stage : { TEXT("SpearWarning"), TEXT("Spear") })
	{
		Heukgwan.Stages.Add(Stage, MakeBeat(300.f, 5.f, 0.f, 0.f, 0.f, true));
	}
	{
		FknightFinalUltimateCameraBeat Reflected = MakeBeat(300.f, 5.f, 0.f, 0.35f);
		Reflected.BlendTime = 0.2f;
		Reflected.SlowMotionDilation = 0.35f;
		Reflected.SlowMotionSeconds = 0.22f;
		Heukgwan.Stages.Add(TEXT("Reflected"), Reflected);
	}
	Heukgwan.Stages.Add(TEXT("Stagger"), MakeBeat(300.f, 5.f, 0.f, 0.2f));
	Heukgwan.Stages.Add(TEXT("BlastWarning"), MakeBeat(550.f, 10.f, 0.f, 0.f, 0.f, true));
	Heukgwan.Stages.Add(TEXT("Overload"), MakeBeat(500.f, 9.f, 0.f, 0.f, 0.f, true));
	{
		// 대폭발 순간 0.2초 느려져 섬광과 충격파를 보여 준다.
		FknightFinalUltimateCameraBeat Blast = MakeBeat(550.f, 10.f, 0.f, 0.f, 1.6f, true);
		Blast.SlowMotionDilation = 0.35f;
		Blast.SlowMotionSeconds = 0.2f;
		Heukgwan.Stages.Add(TEXT("Blast"), Blast);
	}
	{
		FknightFinalUltimateCameraBeat Collapse = MakeBeat(300.f, 5.f);
		Collapse.ShotSeconds = 2.f;
		Collapse.Shot = MakeShot(-35.f, 2.4f, 0.6f, 0.f, 62.f, 0.4f);
		Collapse.Shot.BlendOut = 0.8f;
		Heukgwan.Stages.Add(TEXT("Collapse"), Collapse);
	}
}

void UknightFinalUltimateCameraComponent::BeginPlay()
{
	Super::BeginPlay();
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	// 몬스터는 맵에 놓인 것도, 나중에 생기는 것(2페이즈 등)도 있다. 어느 보스가 궁극기를 쓸지는 신호를 받아야 안다.
	for (TActorIterator<AknightMonsterCharacterBase> It(World); It; ++It)
	{
		BindMonster(*It);
	}
	ActorSpawnedHandle = World->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateUObject(this, &ThisClass::HandleActorSpawned));
	if (auto* Raid = World->GetAuthGameMode<AknightRaidGameMode>())
		Raid->OnUltimateRoundChanged.AddUniqueDynamic(this, &ThisClass::HandleRoundChanged);
}

void UknightFinalUltimateCameraComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	EndSession(0.05f, TEXT("end play"));
	EndShot(0.f);
	ClearColorGrade();
	UWorld* const World = GetWorld();
	if (auto* Raid = World ? World->GetAuthGameMode<AknightRaidGameMode>() : nullptr)
		Raid->OnUltimateRoundChanged.RemoveDynamic(this, &ThisClass::HandleRoundChanged);
	if (ShotHeroLight)
	{
		ShotHeroLight->SetVisibility(false);
		ShotHeroLight = nullptr;
	}
	if (ShotCamera)
	{
		APlayerController* const PC = GetLocalController();
		if (PC && PC->GetPawn() && PC->GetViewTarget() == ShotCamera.Get())
		{
			PC->SetViewTarget(PC->GetPawn());
		}
		if (World && !World->bIsTearingDown && !ShotCamera->IsActorBeingDestroyed())
		{
			ShotCamera->Destroy();
		}
		ShotCamera = nullptr;
	}
	for (const TWeakObjectPtr<AknightMonsterCharacterBase>& Monster : BoundMonsters)
	{
		if (Monster.IsValid())
		{
			Monster->OnFinalUltimateChanged.RemoveDynamic(this, &ThisClass::HandleFinalUltimateChanged);
		}
	}
	BoundMonsters.Reset();
	if (World && ActorSpawnedHandle.IsValid())
	{
		World->RemoveOnActorSpawnedHandler(ActorSpawnedHandle);
		ActorSpawnedHandle.Reset();
	}
	Super::EndPlay(EndPlayReason);
}

void UknightFinalUltimateCameraComponent::HandleActorSpawned(AActor* Actor)
{
	BindMonster(Cast<AknightMonsterCharacterBase>(Actor));
}

void UknightFinalUltimateCameraComponent::BindMonster(AknightMonsterCharacterBase* Monster)
{
	if (!Monster || BoundMonsters.Contains(Monster))
	{
		return;
	}
	Monster->OnFinalUltimateChanged.AddUniqueDynamic(this, &ThisClass::HandleFinalUltimateChanged);
	BoundMonsters.Add(Monster);
}

void UknightFinalUltimateCameraComponent::HandleFinalUltimateChanged(AknightMonsterCharacterBase* Monster, EknightFinalUltimatePhase Phase,
	int32 Round)
{
	// 이 나이트를 보는 로컬 플레이어 카메라만 맞춘다.
	if (!Monster || !GetLocalController())
	{
		return;
	}
	const bool bThisBoss = bSession && Boss.Get() == Monster;
	switch (Phase)
	{
	case EknightFinalUltimatePhase::Preparing:
		if (const auto* Raid = GetWorld()->GetAuthGameMode<AknightRaidGameMode>();
			Raid && Raid->GetUltimateBoss() == Monster && !bSession)
		{
			BeginSession(*Monster);
			bPatternActive = false;
			bIntroPending = true;
			TryStartIntro();
		}
		break;
	case EknightFinalUltimatePhase::Active:
		if (Round == 0)
		{
			if (!bSession) BeginSession(*Monster);
			if (Boss.Get() == Monster)
			{
				bPatternActive = true;
				if (Profile)
				{
					ApplyColorGrade(Profile->ColorGrade, Profile->ColorGrade.ActiveWeight);
				}
				ApplyBeat(NAME_None);
			}
		}
		break;
	case EknightFinalUltimatePhase::ExecutionReady:
		if (bThisBoss)
		{
			// 처형 대기: 다가가는 동안은 평소 카메라(Stages에 ExecutionReady가 있으면 그 구도). 돌고 있는 컷(추락·붕괴)은 그대로 둔다.
			bPatternActive = false;
			ClearColorGrade();
			if (Profile && Profile->Stages.Contains(FName(ExecutionReadyKey)))
			{
				ApplyBeat(FName(ExecutionReadyKey));
			}
			else
			{
				bFraming = false;
				BeatName = FName(ExecutionReadyKey);
				if (UknightCameraComponent* const Camera = GetCamera())
				{
					Camera->ClearExternalFraming(ReleaseBlendTime);
				}
				UE_LOG(LogknightCamera, Log, TEXT("final ultimate camera: execution ready, framing released"));
			}
		}
		break;
	case EknightFinalUltimatePhase::Executing:
		if (bThisBoss)
		{
			EndSession(ReleaseBlendTime, TEXT("execution"));
		}
		break;
	case EknightFinalUltimatePhase::Disabled:
	case EknightFinalUltimatePhase::Finished:
		if (bThisBoss)
		{
			EndSession(ReleaseBlendTime, TEXT("finished"));
		}
		break;
	default:
		break;
	}
}

void UknightFinalUltimateCameraComponent::BeginSession(AknightMonsterCharacterBase& Monster)
{
	Boss = &Monster;
	bSession = true;
	bPatternActive = true;
	BindUltimateAbility(Monster);
	UE_LOG(LogknightCamera, Log, TEXT("final ultimate camera: start %s, profile %s (ability %s)"), *Monster.GetName(),
		*ProfileName.ToString(), *GetNameSafe(UltimateAbility.Get()));
	UpdateTickEnabled();
}

void UknightFinalUltimateCameraComponent::HandleRoundChanged(AknightMonsterCharacterBase* Monster, int32 Round)
{
	if (bPatternActive && Boss.Get() == Monster)
		UE_LOG(LogknightCamera, Log, TEXT("final ultimate camera: round %d"), Round);
}

void UknightFinalUltimateCameraComponent::SetIntroProtection(bool bProtected)
{
	if (bIntroProtected == bProtected) return;
	bIntroProtected = bProtected;
	if (auto* ASC = GetOwner()->FindComponentByClass<UknightAbilitySystemComponent>())
	{
		if (bProtected)
		{
			ASC->AddLooseGameplayTag(knightGameplayTags::State_Invulnerable);
		}
		else
		{
			ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Invulnerable);
		}
	}
}

void UknightFinalUltimateCameraComponent::TryStartIntro()
{
	const auto* PC = GetLocalController();
	if (!PC || PC->GetViewTarget() != PC->GetPawn() || PC->IsMoveInputIgnored() || PC->IsLookInputIgnored()) return;
	if (Profile && Profile->IntroSeconds > 0.f && StartShot(Boss.Get(), Profile->Intro, Profile->IntroSeconds, TEXT("UltimateIntro"), false))
	{
		SetIntroProtection(true);
		ApplyColorGrade(Profile->ColorGrade, Profile->ColorGrade.IntroWeight);
	}
	else
		FinishIntro();
}

void UknightFinalUltimateCameraComponent::FinishIntro()
{
	bIntroPending = false;
	// Return the actual view target before dispatching the first attack.
	EndShot(0.f);
	SetIntroProtection(false);
	if (Profile)
	{
		ApplyColorGrade(Profile->ColorGrade, Profile->ColorGrade.ActiveWeight);
	}
	if (auto* Raid = GetWorld()->GetAuthGameMode<AknightRaidGameMode>())
	{
		const auto* PC = GetLocalController();
		UE_LOG(LogknightCamera, Log, TEXT("final ultimate camera: intro restored view=%d move=%d look=%d"),
			PC && PC->GetViewTarget() == PC->GetPawn(), PC && !PC->IsMoveInputIgnored(), PC && !PC->IsLookInputIgnored());
		Raid->NotifyUltimateIntroFinished(Boss.Get());
	}
}

void UknightFinalUltimateCameraComponent::EndSession(float BlendTime, const TCHAR* Reason)
{
	if (!bSession)
	{
		return;
	}
	UnbindUltimateAbility();
	bIntroPending = false;
	SetIntroProtection(false);
	ClearColorGrade();
	if (bShotActive && !bExternalShot)
	{
		EndShot(Shot.BlendOut);
	}
	if (UknightCameraComponent* const Camera = GetCamera())
	{
		Camera->ClearExternalFraming(BlendTime);
	}
	UE_LOG(LogknightCamera, Log, TEXT("final ultimate camera: end (%s)"), Reason);
	bSession = false;
	bPatternActive = false;
	bFraming = false;
	Boss.Reset();
	Profile = nullptr;
	ProfileName = NAME_None;
	BeatName = NAME_None;
	UpdateTickEnabled();
}

void UknightFinalUltimateCameraComponent::BindUltimateAbility(AknightMonsterCharacterBase& Monster)
{
	UnbindUltimateAbility();
	Profile = &DefaultProfile;
	ProfileName = TEXT("Default");
	UAbilitySystemComponent* const ASC = Monster.GetAbilitySystemComponent();
	if (!ASC)
	{
		return;
	}
	// 궁극기 어빌리티는 액터마다 인스턴스가 하나라 부여될 때 이미 있다. 발동 신호(Active)가 어빌리티 실행보다 먼저 오므로
	// 여기서 붙으면 첫 단계부터 받는다.
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		UGameplayAbility* const Instance = Spec.GetPrimaryInstance();
		if (UknightGameplayAbility_JanyeolCoreOverload* const CoreOverload = Cast<UknightGameplayAbility_JanyeolCoreOverload>(Instance))
		{
			CoreOverload->OnStageChanged.AddUniqueDynamic(this, &ThisClass::HandleCoreOverloadStage);
			Profile = &Janyeol;
			ProfileName = TEXT("Janyeol");
		}
		else if (UknightGameplayAbility_JanhyangResonance* const Resonance = Cast<UknightGameplayAbility_JanhyangResonance>(Instance))
		{
			Resonance->OnStageChanged.AddUniqueDynamic(this, &ThisClass::HandleResonanceStage);
			Profile = &Janhyang;
			ProfileName = TEXT("Janhyang");
		}
		else if (UknightGameplayAbility_HeukgwanCrystalCollapse* const Collapse = Cast<UknightGameplayAbility_HeukgwanCrystalCollapse>(Instance))
		{
			Collapse->OnStageChanged.AddUniqueDynamic(this, &ThisClass::HandleCollapseStage);
			Profile = &Heukgwan;
			ProfileName = TEXT("Heukgwan");
		}
		else
		{
			continue;
		}
		UltimateAbility = Instance;
		return;
	}
}

void UknightFinalUltimateCameraComponent::UnbindUltimateAbility()
{
	UGameplayAbility* const Instance = UltimateAbility.Get();
	if (UknightGameplayAbility_JanyeolCoreOverload* const CoreOverload = Cast<UknightGameplayAbility_JanyeolCoreOverload>(Instance))
	{
		CoreOverload->OnStageChanged.RemoveDynamic(this, &ThisClass::HandleCoreOverloadStage);
	}
	else if (UknightGameplayAbility_JanhyangResonance* const Resonance = Cast<UknightGameplayAbility_JanhyangResonance>(Instance))
	{
		Resonance->OnStageChanged.RemoveDynamic(this, &ThisClass::HandleResonanceStage);
	}
	else if (UknightGameplayAbility_HeukgwanCrystalCollapse* const Collapse = Cast<UknightGameplayAbility_HeukgwanCrystalCollapse>(Instance))
	{
		Collapse->OnStageChanged.RemoveDynamic(this, &ThisClass::HandleCollapseStage);
	}
	UltimateAbility.Reset();
}

void UknightFinalUltimateCameraComponent::HandleCoreOverloadStage(EknightCoreOverloadStage Stage, int32 Round, int32 Ring)
{
	if (bPatternActive && Stage != EknightCoreOverloadStage::Inactive)
	{
		ApplyBeat(StageName(Stage));
	}
}

void UknightFinalUltimateCameraComponent::HandleResonanceStage(EknightResonanceStage Stage)
{
	if (bPatternActive && Stage != EknightResonanceStage::Inactive)
	{
		ApplyBeat(StageName(Stage));
	}
}

void UknightFinalUltimateCameraComponent::HandleCollapseStage(EknightCrystalCollapseStage Stage)
{
	if (bPatternActive && Stage != EknightCrystalCollapseStage::Inactive)
	{
		ApplyBeat(StageName(Stage));
		if (Profile)
		{
			// 결정 붕괴는 세 번에 걸쳐 짙어진다: 1막, 압박 2회차부터, 3막(과부하·대폭발). 붕괴하면 걷히기 시작한다.
			const auto* Collapse = Cast<UknightGameplayAbility_HeukgwanCrystalCollapse>(UltimateAbility.Get());
			const bool bFinale = Stage == EknightCrystalCollapseStage::Overload || Stage == EknightCrystalCollapseStage::BlastWarning
				|| Stage == EknightCrystalCollapseStage::Blast;
			const float Weight = Stage == EknightCrystalCollapseStage::Collapse ? Profile->ColorGrade.ActiveWeight * .3f
				: bFinale ? 1.f
				: Collapse && Collapse->SweepNumber >= 3 ? .85f
				: Profile->ColorGrade.ActiveWeight;
			ApplyColorGrade(Profile->ColorGrade, Weight);
		}
	}
}

void UknightFinalUltimateCameraComponent::ApplyBeat(FName Key)
{
	const FknightFinalUltimateCameraBeat* const Found = Profile && !Key.IsNone() ? Profile->Stages.Find(Key) : nullptr;
	Beat = Found ? *Found : (Profile ? Profile->Base : FknightFinalUltimateCameraBeat());
	BeatName = Key.IsNone() ? FName(TEXT("Base")) : Key;
	bFraming = true;
	UE_LOG(LogknightCamera, Log, TEXT("final ultimate camera: stage %s%s"), *BeatName.ToString(),
		Found || Key.IsNone() ? TEXT("") : TEXT(" (no entry, Base)"));
	if (Found)
	{
		// 피할 공격이 시작되면 연출 컷을 끊고 플레이어 카메라로 돌려준다(카메라를 뺏긴 채 맞지 않게).
		if (Found->bReturnControl && bShotActive && !bExternalShot)
		{
			EndShot(ReturnControlBlendTime);
		}
		if (Found->ShakeIntensity > 0.f)
		{
			if (APlayerController* const PC = GetLocalController())
			{
				if (AknightPlayerCameraManager* const CameraManager = Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager))
				{
					CameraManager->PlayHeavyImpactShake(Found->ShakeIntensity);
				}
			}
		}
		if (Found->SlowMotionSeconds > 0.f && Found->SlowMotionDilation < 0.99f)
		{
			UknightTimeDilationSubsystem::RequestSlowMotion(this, Found->SlowMotionDilation, Found->SlowMotionSeconds);
		}
		if (Found->ShotSeconds > 0.f)
		{
			StartShot(Boss.Get(), Found->Shot, Found->ShotSeconds, BeatName, false);
		}
	}
	PushFraming();
	UpdateTickEnabled();
}

void UknightFinalUltimateCameraComponent::PushFraming()
{
	UknightCameraComponent* const Camera = GetCamera();
	if (!Camera || !bFraming)
	{
		return;
	}
	FknightCameraFraming Framing;
	Framing.ExtraArmLength = Beat.ExtraArmLength;
	Framing.ExtraFOV = Beat.ExtraFOV;
	Framing.ExtraPitch = Beat.ExtraPitch;
	Framing.FocusWeight = Beat.BossPull;
	Framing.MaxArmLength = MaxArmLength;
	FVector Center = FVector::ZeroVector;
	float Radius = 0.f;
	float HalfHeight = 0.f;
	if (GetBossBody(Center, Radius, HalfHeight))
	{
		Framing.FocusLocation = Center;
	}
	else
	{
		Framing.FocusWeight = 0.f;
	}
	Camera->SetExternalFraming(Framing, Beat.BlendTime);
}

namespace
{
	/** 처형·노심 찌르기 컷별 시네마틱 카메라 연출(오빗 회전·더치 롤·FOV 펀치·히어로 클로즈업). 높이는 발바닥(지면) 기준. */
	struct FknightCinematicCutStyle
	{
		bool bActive = false;
		bool bHeroAnchor = false;
		float HeroDistance = 365.f;
		float HeroHeight = 132.f;
		float HeroAimHeight = 108.f;
		float HeroBossAimBias = 0.30f;
		/** 0보다 크면 컷 기본 Yaw의 좌우 부호를 유지한 채 측면·전측면 히어로 각도로 맞춘다. */
		float HeroYawAbs = 0.f;
		/** true면 나이트 발 위치를 부드럽게 따라가 연격·스텝 반동에 카메라가 흔들리지 않게 한다. */
		bool bSmoothAnchor = false;
		/** bSmoothAnchor가 켜진 컷에서 나이트 발 위치를 따라가는 보간 속도. */
		float SmoothAnchorSpeed = 3.0f;
		float OrbitDegrees = 0.f;
		float RollStart = 0.f;
		float RollEnd = 0.f;
		float FovDelta = 0.f;
		float CraneHeight = 0.f;
		/** 컷 카메라 보조 라이트 세기(lm). 0이면 끈다. 어두운 맵 보스는 낮은 세기로 실루엣 윤곽만 살린다. */
		float HeroLightIntensity = 0.f;
		/** 컷 카메라 보조 라이트 색. */
		FLinearColor HeroLightColor = FLinearColor(0.96f, 0.94f, 0.91f);
		/** 컷 카메라 보조 라이트 감쇠 반경(cm). */
		float HeroLightRadius = 640.f;
		/** 비우지 않으면 바라보는 점을 이 보스 뼈·소켓(입·머리) 쪽으로 AimBossBoneWeight만큼 매 프레임 당겨, 고개를 젖히거나 무너지는 보스를 틸트로 따라간다. */
		FName AimBossBone = NAME_None;
		/** AimBossBone 쪽으로 바라보는 점을 당기는 비율(0~1). */
		float AimBossBoneWeight = 0.f;
		/**
		 * false면 나이트가 아니라 보스가 주인공인 컷(보스 얼굴 로우앵글 등)으로 보고, 나이트를 화면 안에 묶는 보정과
		 * 나이트 기준 가림 회피(시작 각도 탐색·크레인·재조준·당기기)를 하지 않는다. 카메라가 보스 몸 안에 들어간 경우만 빼낸다.
		 */
		bool bKeepKnightInFrame = true;
		/**
		 * 0이 아니면 컷 기준 축을 보스 반대쪽이 아니라 컷이 시작될 때 나이트가 향한 방향으로 잡는다. 1이면 나이트 앞이 0°, -1이면 나이트 등 뒤가 0°다.
		 * 나이트가 보스 몸 밑에 들어가 있으면 가장 가까운 몸이 사방에 있어 보스 반대쪽 방향이 뒤집힐 수 있다.
		 */
		float KnightFacingAxis = 0.f;
		/** false면 나이트를 가리는 보스 몸을 점무늬로 비우지 않는다. 배 밑을 지나는 컷에서 앞을 스치는 다리와 배를 그대로 보여 준다. */
		bool bFadeBossOcclusion = true;
		/** 0 이상이면 이 컷의 모션 블러 세기(그래픽 설정에서 모션 블러를 끈 경우는 항상 0). 음수면 기본값(0.08)을 쓴다. */
		float MotionBlurAmount = -1.f;
	};

	FknightCinematicCutStyle ResolveCinematicCutStyle(FName Label)
	{
		FknightCinematicCutStyle Style;
		const FString Name = Label.ToString();
		if (Name == TEXT("CoreStab"))
		{
			Style.bActive = true;
			Style.bHeroAnchor = true;
			Style.HeroDistance = 365.f;
			Style.HeroHeight = 135.f;
			Style.HeroAimHeight = 108.f;
			Style.HeroBossAimBias = 0.30f;
			Style.HeroYawAbs = 50.f;
			Style.OrbitDegrees = 14.f;
			Style.RollStart = -3.0f;
			Style.RollEnd = 0.f;
			Style.FovDelta = 4.5f;
			return Style;
		}
		if (!Name.StartsWith(TEXT("Exec_")))
		{
			return Style;
		}
		Style.bActive = true;
		if (Name == TEXT("Exec_Janhyang_Cut1"))
		{
			// 잔향 강베기 2타·음파 기상 연속 컷: 수면에 스칠 듯 낮게 들어가 돌리 줌으로 1·2타와 고개를 드는 잔향을 함께 잡는다.
			Style.bHeroAnchor = true;
			Style.bSmoothAnchor = true;
			Style.SmoothAnchorSpeed = 3.0f;
			Style.HeroDistance = 540.f;
			Style.HeroHeight = 85.f;
			Style.HeroAimHeight = 185.f;
			Style.HeroBossAimBias = 0.40f;
			Style.HeroYawAbs = 32.f;
			Style.OrbitDegrees = -14.f;
			Style.RollStart = -4.f;
			Style.RollEnd = 0.f;
			Style.FovDelta = 10.f;
			Style.CraneHeight = 45.f;
			Style.HeroLightIntensity = 36.f;
			Style.HeroLightColor = FLinearColor(0.68f, 0.93f, 1.00f);
			Style.HeroLightRadius = 1150.f;
			return Style;
		}
		if (Name == TEXT("Exec_Janhyang_Cut2"))
		{
			// 잔향 이륙·후퇴·공중 날개 접기·송곳 다이브 출발 로우앵글 와이드 컷: 대기 자세로 서 있는 나이트 등 뒤 가까운 각도(26°)에서
			// 수직으로 솟아 12.5m 뒤 상공으로 물러난 잔향이 달빛 아래 날개를 접고 고속 몸통박치기로 내리꽂는 궤적 전체를 한 화면에 담는다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 980.f;
			Style.HeroHeight = 125.f;
			Style.HeroAimHeight = 365.f;
			Style.HeroBossAimBias = 0.25f;
			Style.HeroYawAbs = 26.f;
			Style.OrbitDegrees = 8.f;
			Style.RollStart = -1.5f;
			Style.RollEnd = 0.5f;
			Style.FovDelta = 8.0f;
			Style.CraneHeight = 40.f;
			Style.HeroLightIntensity = 52.f;
			Style.HeroLightColor = FLinearColor(0.68f, 0.93f, 1.00f);
			Style.HeroLightRadius = 1350.f;
			return Style;
		}
		if (Name == TEXT("Exec_Janhyang_Cut3"))
		{
			// 잔향 상공 다이브 망원 컷: 나이트 등 뒤 낮은 자리에서 좁은 화각으로 상공의 잔향 몸통을 따라 보며, 날개를 접고 송곳 몸통박치기로
			// 나이트를 향해 내리꽂는 잔향을 크게 담는다. 화면 아래에는 대기 자세의 나이트가 걸치고, 잔향이 다가올수록 화각을 넓혀 화면 밖으로 넘치지 않게 한다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 650.f;
			Style.HeroHeight = 70.f;
			Style.HeroAimHeight = 400.f;
			Style.HeroBossAimBias = 0.f;
			Style.HeroYawAbs = 14.f;
			Style.AimBossBone = TEXT("spine_02");
			Style.AimBossBoneWeight = 0.80f;
			Style.OrbitDegrees = 0.f;
			Style.RollStart = -2.0f;
			Style.RollEnd = 0.f;
			Style.FovDelta = 12.0f;
			Style.CraneHeight = 0.f;
			Style.MotionBlurAmount = 0.25f;
			Style.HeroLightIntensity = 40.f;
			Style.HeroLightColor = FLinearColor(0.68f, 0.93f, 1.00f);
			Style.HeroLightRadius = 1100.f;
			return Style;
		}
		if (Name == TEXT("Exec_Janhyang_Cut4"))
		{
			// 잔향 몸통박치기 직전 퍼펙트 패링·힘겨루기 어깨 너머 근접 컷: 나이트 등 뒤 어깨 높이에 붙어 칼날과 맞물린 잔향 턱·머리가 화면 위를 가득 채우게 잡는다.
			// 옆에서 멀리 잡으면 공중에 뜬 잔향 몸통이 맞대는 힘 없이 떠 보였다. 몸통은 화면 밖으로 빼고 턱을 따라 보며 천천히 화각을 좁혀 들어가고,
			// 힘겨루기 불꽃마다 화면이 흔들려(SparkShake) 맞대고 버티는 무게가 느껴지게 한다.
			// 2.5m까지 붙으면 나이트가 화면 아래로 빠지고 칼날 불꽃이 렌즈 앞에서 큰 빛뭉치로 번져, 3.8m에서 나이트 상반신이 화면 아래 한쪽에 걸치게 한다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 380.f;
			Style.HeroHeight = 120.f;
			Style.HeroAimHeight = 150.f;
			Style.HeroBossAimBias = 0.20f;
			Style.HeroYawAbs = 28.f;
			Style.AimBossBone = TEXT("jaw");
			Style.AimBossBoneWeight = 0.45f;
			Style.OrbitDegrees = 4.f;
			Style.RollStart = -2.0f;
			Style.RollEnd = 1.0f;
			Style.FovDelta = -6.0f;
			Style.CraneHeight = 0.f;
			Style.HeroLightIntensity = 70.f;
			Style.HeroLightColor = FLinearColor(0.68f, 0.93f, 1.00f);
			Style.HeroLightRadius = 900.f;
			return Style;
		}
		if (Name == TEXT("Exec_Janhyang_Cut5"))
		{
			// 잔향 힘겨루기 활주 컷: 물살을 가르며 밀려나는 나이트를 수면 가까이 옆에서 나란히 따라간다. 왼쪽에 버티는 나이트, 오른쪽에 얼굴을 들이민 잔향을 두고
			// 버텨 멈추는 동안 천천히 화각을 좁혀 맞댄 얼굴과 칼로 다가간다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 470.f;
			Style.HeroHeight = 92.f;
			Style.HeroAimHeight = 135.f;
			Style.HeroBossAimBias = 0.22f;
			Style.HeroYawAbs = 62.f;
			Style.AimBossBone = TEXT("jaw");
			Style.AimBossBoneWeight = 0.42f;
			Style.OrbitDegrees = -7.f;
			Style.RollStart = -3.0f;
			Style.RollEnd = 0.f;
			Style.FovDelta = -9.0f;
			Style.CraneHeight = 0.f;
			Style.bKeepKnightInFrame = false;
			Style.bFadeBossOcclusion = false;
			Style.MotionBlurAmount = 0.25f;
			Style.HeroLightIntensity = 60.f;
			Style.HeroLightColor = FLinearColor(0.68f, 0.93f, 1.00f);
			Style.HeroLightRadius = 1000.f;
			return Style;
		}
		if (Name == TEXT("Exec_Janhyang_Cut6"))
		{
			// 잔향 쳐올리기·기 모으기 뒤쪽 사선 로우앵글 컷: 쳐올려져 나가떨어진 잔향이 날개를 펼친 채 가슴을 드러내고, 그 앞에 낮게 가라앉아 칼끝을 심장에 겨눈
			// 나이트를 왼쪽 앞에 크게 둔다. 튀어 나가는 순간 나이트가 화면 안쪽의 잔향에게 빨려 들어간다.
			// 카메라 높이는 수면 아래로 잠기지 않게 80cm 위로 둔다(다른 컷도 같다). 나이트를 쫓아 각도를 바꾸면 화면이 튀므로 가림 회피는 하지 않는다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 560.f;
			Style.HeroHeight = 82.f;
			Style.HeroAimHeight = 150.f;
			Style.HeroBossAimBias = 0.20f;
			Style.AimBossBone = TEXT("spine_02");
			Style.AimBossBoneWeight = 0.36f;
			Style.HeroYawAbs = 38.f;
			Style.OrbitDegrees = -5.f;
			Style.RollStart = 2.5f;
			Style.RollEnd = 0.f;
			Style.FovDelta = 4.0f;
			Style.CraneHeight = 0.f;
			Style.bKeepKnightInFrame = false;
			Style.KnightFacingAxis = -1.f;
			Style.HeroLightIntensity = 48.f;
			Style.HeroLightColor = FLinearColor(0.68f, 0.93f, 1.00f);
			Style.HeroLightRadius = 1300.f;
			return Style;
		}
		if (Name == TEXT("Exec_Janhyang_Cut7"))
		{
			// 잔향 심장 꿰뚫기 컷: 칼끝이 닿기 직전 하드컷으로 전환해, 몸 밑으로 파고들어 아래에서 위로 꿰뚫어 올리는 나이트와
			// 고개를 하늘로 젖히는 잔향의 상체·펼친 날개를 뒤쪽 사선 아래에서 올려다본다. 나이트가 보스 몸 안쪽에 들어가 있어 나이트 등 뒤를 0°로 삼는다.
			Style.bHeroAnchor = true;
			Style.bSmoothAnchor = true;
			Style.SmoothAnchorSpeed = 8.0f;
			Style.HeroDistance = 650.f;
			Style.HeroHeight = 84.f;
			Style.HeroAimHeight = 190.f;
			Style.HeroBossAimBias = 0.34f;
			Style.AimBossBone = TEXT("spine_02");
			Style.AimBossBoneWeight = 0.40f;
			Style.HeroYawAbs = 60.f;
			Style.KnightFacingAxis = -1.f;
			Style.OrbitDegrees = -5.f;
			Style.RollStart = -4.0f;
			Style.RollEnd = 0.f;
			Style.FovDelta = -3.0f;
			Style.CraneHeight = 0.f;
			Style.bKeepKnightInFrame = false;
			Style.bFadeBossOcclusion = false;
			Style.MotionBlurAmount = 0.25f;
			Style.HeroLightIntensity = 64.f;
			Style.HeroLightColor = FLinearColor(0.68f, 0.93f, 1.00f);
			Style.HeroLightRadius = 1500.f;
			return Style;
		}
		if (Name == TEXT("Exec_Janhyang_Cut8"))
		{
			// 잔향 정적 컷: 칼에 매달려 고개를 젖힌 채 날개가 처져 가는 잔향과, 그 밑에서 두 손으로 버티는 나이트를 수면 가까이에서 넓게 잡고 천천히 다가간다.
			// 심장이 뛸 때마다 수면에 파문이 번진다. 옆(80° 이상)에서 잡으면 처지는 가까운 날개가 화면을 가려 뒤쪽 사선에서 본다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 980.f;
			Style.HeroHeight = 86.f;
			Style.HeroAimHeight = 215.f;
			Style.HeroBossAimBias = 0.35f;
			Style.AimBossBone = TEXT("spine_02");
			Style.AimBossBoneWeight = 0.35f;
			Style.HeroYawAbs = 62.f;
			Style.KnightFacingAxis = -1.f;
			Style.OrbitDegrees = 5.f;
			Style.RollStart = 0.f;
			Style.RollEnd = 0.f;
			Style.FovDelta = -8.0f;
			Style.CraneHeight = 10.f;
			Style.bKeepKnightInFrame = false;
			Style.bFadeBossOcclusion = false;
			Style.HeroLightIntensity = 46.f;
			Style.HeroLightColor = FLinearColor(0.68f, 0.93f, 1.00f);
			Style.HeroLightRadius = 1500.f;
			return Style;
		}
		if (Name == TEXT("Exec_Janhyang_Cut9"))
		{
			// 잔향 칼 뽑기·마지막 발악 컷: 나이트 등 뒤 낮은 자리에서, 칼을 뽑아 물러난 나이트가 칼을 머리 위로 치켜드는 동안
			// 비틀거리던 잔향이 날개를 치켜들며 화면을 가득 채우고 덮쳐 오는 것을 올려다본다.
			Style.bHeroAnchor = true;
			Style.bSmoothAnchor = true;
			Style.SmoothAnchorSpeed = 7.0f;
			Style.HeroDistance = 600.f;
			Style.HeroHeight = 84.f;
			Style.HeroAimHeight = 180.f;
			Style.HeroBossAimBias = 0.40f;
			Style.AimBossBone = TEXT("spine_02");
			Style.AimBossBoneWeight = 0.45f;
			Style.HeroYawAbs = 30.f;
			Style.KnightFacingAxis = -1.f;
			Style.OrbitDegrees = -8.f;
			Style.RollStart = 2.5f;
			Style.RollEnd = -1.5f;
			Style.FovDelta = 6.0f;
			Style.CraneHeight = 0.f;
			Style.bKeepKnightInFrame = false;
			Style.bFadeBossOcclusion = false;
			Style.HeroLightIntensity = 54.f;
			Style.HeroLightColor = FLinearColor(0.68f, 0.93f, 1.00f);
			Style.HeroLightRadius = 1500.f;
			return Style;
		}
		if (Name == TEXT("Exec_Janhyang_Cut10"))
		{
			// 잔향 내리꽂기·메아리 폭발 컷: 왼쪽에 칼을 꽂고 무릎 꿇은 나이트, 오른쪽에 덮쳐 오다 굳은 잔향을 옆에서 넓게 둔다.
			// 칼을 치켜든 순간의 슬로부터 시작해, 칼끝에서 번진 파문이 화면을 가로질러 달려가고, 연달아 터지는 음파에 잔향이 오른쪽으로 튕겨 나가는 만큼 시야각을 넓혀 간다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 900.f;
			Style.HeroHeight = 92.f;
			Style.HeroAimHeight = 195.f;
			Style.HeroBossAimBias = 0.36f;
			Style.AimBossBone = TEXT("spine_02");
			Style.AimBossBoneWeight = 0.42f;
			Style.HeroYawAbs = 70.f;
			Style.KnightFacingAxis = -1.f;
			Style.OrbitDegrees = -6.f;
			Style.RollStart = -2.0f;
			Style.RollEnd = 0.f;
			Style.FovDelta = 12.0f;
			Style.CraneHeight = 20.f;
			Style.bKeepKnightInFrame = false;
			Style.bFadeBossOcclusion = false;
			Style.HeroLightIntensity = 54.f;
			Style.HeroLightColor = FLinearColor(0.68f, 0.93f, 1.00f);
			Style.HeroLightRadius = 1600.f;
			return Style;
		}
		if (Name == TEXT("Exec_Janhyang_Finale"))
		{
			// 잔향 여운: 칼을 꽂고 무릎 꿇은 나이트의 등 뒤 사선에서, 몸부림치다 수면으로 무너지는 잔향을 나이트 어깨 너머로 보며 크레인으로 올라간다.
			// 잔향은 나이트에게서 5m 넘게 떨어져 있어 휘두르는 날개·꼬리가 렌즈를 스치지 않는다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 760.f;
			Style.HeroHeight = 130.f;
			Style.HeroAimHeight = 170.f;
			Style.HeroBossAimBias = 0.40f;
			Style.AimBossBone = TEXT("spine_02");
			Style.AimBossBoneWeight = 0.25f;
			Style.HeroYawAbs = 34.f;
			Style.KnightFacingAxis = -1.f;
			Style.OrbitDegrees = -8.f;
			Style.RollStart = 1.0f;
			Style.RollEnd = 0.f;
			Style.FovDelta = 4.f;
			Style.CraneHeight = 170.f;
			Style.bKeepKnightInFrame = false;
			Style.HeroLightIntensity = 36.f;
			Style.HeroLightColor = FLinearColor(0.68f, 0.93f, 1.00f);
			Style.HeroLightRadius = 1500.f;
			return Style;
		}
		if (Name == TEXT("Exec_Heukgwan_Cut1"))
		{
			// 흑관 강베기 2타 연속 컷: 외갑 강베기와 쓰러진 거대 뿔 머리를 보라 역광과 함께 또렷하게 잡는다. 낮게 올려다보아 기체가 무겁고 크게 보이게 한다.
			Style.bHeroAnchor = true;
			Style.bSmoothAnchor = true;
			Style.SmoothAnchorSpeed = 3.0f;
			Style.HeroDistance = 580.f;
			Style.HeroHeight = 110.f;
			Style.HeroAimHeight = 170.f;
			Style.HeroBossAimBias = 0.40f;
			Style.HeroYawAbs = 42.f;
			Style.OrbitDegrees = 8.f;
			Style.RollStart = -1.5f;
			Style.RollEnd = 0.5f;
			Style.FovDelta = -1.5f;
			Style.CraneHeight = 0.f;
			Style.HeroLightIntensity = 260.f;
			Style.HeroLightColor = FLinearColor(0.76f, 0.56f, 1.00f);
			Style.HeroLightRadius = 1400.f;
			return Style;
		}
		if (Name == TEXT("Exec_Heukgwan_Cut2"))
		{
			// 흑관 기상 로우앵글 와이드 컷: 측면에서는 엎드린 날개에 시선이 걸려 재조준이 걸리므로, 나이트 등 뒤 정면 가까운 10°에서
			// 양 날개를 활짝 펴고 일어나 고개를 치켜드는 흑관과 그 앞에서 대기 자세로 서 있는 나이트를 가림 없이 한 화면에 담는다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 1320.f;
			Style.HeroHeight = 175.f;
			Style.HeroAimHeight = 480.f;
			Style.HeroBossAimBias = 0.40f;
			Style.HeroYawAbs = 10.f;
			Style.OrbitDegrees = 6.f;
			Style.RollStart = -1.5f;
			Style.RollEnd = 0.5f;
			Style.FovDelta = 12.0f;
			Style.CraneHeight = 80.f;
			Style.HeroLightIntensity = 190.f;
			Style.HeroLightColor = FLinearColor(0.78f, 0.58f, 1.00f);
			Style.HeroLightRadius = 1500.f;
			return Style;
		}
		if (Name == TEXT("Exec_Heukgwan_Cut3"))
		{
			// 흑관 불 뿜기 로우앵글 컷: 나이트 앞(흑관 쪽) 바닥 가까이에서 고개를 젖혀 입에 불을 모으는 흑관 머리를 올려다보며 화각을 좁혀 들어가고,
			// 입에서 화염구가 터져 나오는 순간(흔들림)까지 담는다. 보스가 주인공인 컷이라 나이트는 카메라 뒤에 두고, 머리 뼈를 따라 틸트한다.
			Style.bHeroAnchor = true;
			Style.bKeepKnightInFrame = false;
			Style.HeroDistance = 380.f;
			Style.HeroHeight = 60.f;
			Style.HeroAimHeight = 300.f;
			Style.HeroBossAimBias = 1.0f;
			Style.HeroYawAbs = 155.f;
			Style.AimBossBone = TEXT("head");
			Style.AimBossBoneWeight = 0.80f;
			Style.OrbitDegrees = 0.f;
			Style.RollStart = -3.0f;
			Style.RollEnd = 0.f;
			Style.FovDelta = -10.0f;
			Style.CraneHeight = 0.f;
			Style.HeroLightIntensity = 150.f;
			Style.HeroLightColor = FLinearColor(0.78f, 0.58f, 1.00f);
			Style.HeroLightRadius = 1600.f;
			return Style;
		}
		if (Name == TEXT("Exec_Heukgwan_Cut4"))
		{
			// 흑관 화염구 돌진 클로즈업: 나이트 어깨 뒤 낮은 자리에서 흑관 입을 올려다보고, 쏘아진 화염구가 렌즈 쪽으로 커지며 달려드는 순간을 담는다.
			// 멀리서 공중을 가로지르는 비행 궤적은 보이지 않고, 화면 아래에는 대검을 올리는 나이트 어깨가 걸친다. 돌진감을 위해 모션 블러를 키운다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 240.f;
			Style.HeroHeight = 75.f;
			Style.HeroAimHeight = 200.f;
			Style.HeroBossAimBias = 0.f;
			Style.HeroYawAbs = 25.f;
			Style.AimBossBone = TEXT("mouth");
			Style.AimBossBoneWeight = 0.80f;
			Style.OrbitDegrees = 0.f;
			Style.RollStart = -4.0f;
			Style.RollEnd = -1.0f;
			Style.FovDelta = 6.0f;
			Style.CraneHeight = 0.f;
			Style.MotionBlurAmount = 0.45f;
			Style.HeroLightIntensity = 190.f;
			Style.HeroLightColor = FLinearColor(0.78f, 0.58f, 1.00f);
			Style.HeroLightRadius = 1200.f;
			return Style;
		}
		if (Name == TEXT("Exec_Heukgwan_Cut5"))
		{
			// 흑관 화염구 정면 수비 근접 컷: 흑관 쪽으로 돌아 들어간 전측면에서 대검으로 화염구를 받아 버티는 나이트 상반신을 크게 잡는다.
			// 칼에 막힌 불길이 화면 한쪽을 덮고, 받는 순간 기울어진 화면이 바로 서며 힘겨루기 불꽃마다 화면이 흔들린다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 300.f;
			Style.HeroHeight = 125.f;
			Style.HeroAimHeight = 125.f;
			Style.HeroBossAimBias = 0.05f;
			Style.HeroYawAbs = 110.f;
			Style.OrbitDegrees = 6.f;
			Style.RollStart = -6.0f;
			Style.RollEnd = 0.f;
			Style.FovDelta = -4.0f;
			Style.CraneHeight = 0.f;
			Style.HeroLightIntensity = 220.f;
			Style.HeroLightColor = FLinearColor(0.80f, 0.62f, 1.00f);
			Style.HeroLightRadius = 900.f;
			return Style;
		}
		if (Name == TEXT("Exec_Heukgwan_Cut6"))
		{
			// 흑관 화염구 튕겨내기 컷: 거의 바로 옆에서 칼에 막힌 화염구를 강베기로 흑관 얼굴 쪽으로 쳐 올리는 휘두름과 섬광을 담는다.
			// 뒤 3/4에서는 쳐 낸 화염구가 화면 안쪽으로 날아가 읽히지 않았다. 옆에서 보스 쪽으로 시선을 기울여 화염구가 화면을 가로질러 위로 빠져나가게 한다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 450.f;
			Style.HeroHeight = 120.f;
			Style.HeroAimHeight = 170.f;
			Style.HeroBossAimBias = 0.45f;
			Style.HeroYawAbs = 88.f;
			Style.OrbitDegrees = -8.f;
			Style.RollStart = 3.0f;
			Style.RollEnd = 0.f;
			Style.FovDelta = 8.0f;
			Style.CraneHeight = 20.f;
			Style.HeroLightIntensity = 190.f;
			Style.HeroLightColor = FLinearColor(0.78f, 0.58f, 1.00f);
			Style.HeroLightRadius = 1300.f;
			return Style;
		}
		if (Name == TEXT("Exec_Heukgwan_Cut7"))
		{
			// 흑관 피격·앞발 내려찍기 로우앵글 와이드 컷: 낮게 멀리 물러나, 되돌아간 화염구가 얼굴에서 터지며 고개가 젖혀지는 순간과 앞발로 땅을 찍으며 내려오는 흑관을 담는다.
			// 바라보는 점을 머리 뼈 쪽으로 당겨 내려오는 머리를 틸트 다운으로 쫓고, 나이트는 화면 아래에 둔다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 1250.f;
			Style.HeroHeight = 60.f;
			Style.HeroAimHeight = 300.f;
			Style.HeroBossAimBias = 0.30f;
			Style.HeroYawAbs = 38.f;
			Style.AimBossBone = TEXT("head");
			Style.AimBossBoneWeight = 0.60f;
			Style.OrbitDegrees = 5.0f;
			Style.RollStart = 0.0f;
			Style.RollEnd = 0.0f;
			Style.FovDelta = 4.0f;
			Style.CraneHeight = 0.0f;
			Style.HeroLightIntensity = 260.f;
			Style.HeroLightColor = FLinearColor(0.80f, 0.64f, 1.00f);
			Style.HeroLightRadius = 1900.f;
			return Style;
		}
		if (Name == TEXT("Exec_Heukgwan_Cut8"))
		{
			// 흑관 물어뜯기 컷: 나이트 등 뒤 낮은 사선에서, 목을 치켜들었던 흑관의 부리가 렌즈 쪽으로 내리꽂히고 나이트가 가로 누인 칼날로 받아 내는 순간을 담는다. 이 각도라야 부리에 물린 칼날이 옆으로 길게 보인다.
			// 넓게 시작해 물린 뒤 조여 들어가고, 돌진감을 위해 모션 블러를 키운다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 390.f;
			Style.HeroHeight = 50.f;
			Style.HeroAimHeight = 165.f;
			Style.HeroBossAimBias = 0.12f;
			Style.HeroYawAbs = 28.f;
			Style.KnightFacingAxis = -1.0f;
			Style.AimBossBone = TEXT("head");
			Style.AimBossBoneWeight = 0.42f;
			Style.OrbitDegrees = 6.0f;
			Style.RollStart = -5.0f;
			Style.RollEnd = 0.0f;
			Style.FovDelta = -12.f;
			Style.CraneHeight = 4.0f;
			Style.bKeepKnightInFrame = false;
			Style.bFadeBossOcclusion = false;
			Style.MotionBlurAmount = 0.35f;
			Style.HeroLightIntensity = 420.f;
			Style.HeroLightColor = FLinearColor(0.80f, 0.64f, 1.00f);
			Style.HeroLightRadius = 1300.f;
			return Style;
		}
		if (Name == TEXT("Exec_Heukgwan_Cut9"))
		{
			// 흑관 부리 힘겨루기 측면 근접 컷: 왼쪽에 칼날을 받쳐 든 나이트, 오른쪽에 부리로 칼날을 물고 짓누르는 머리를 두고 천천히 다가간다.
			// 무릎이 꿇릴 때까지 눌리는 높이 변화가 보이게 카메라는 높이를 바꾸지 않고, 입안에서 차오르는 불빛이 두 얼굴을 비춘다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 410.f;
			Style.HeroHeight = 70.f;
			Style.HeroAimHeight = 118.f;
			Style.HeroBossAimBias = 0.16f;
			Style.HeroYawAbs = 88.f;
			Style.KnightFacingAxis = -1.0f;
			Style.AimBossBone = TEXT("head");
			Style.AimBossBoneWeight = 0.15f;
			Style.OrbitDegrees = 8.0f;
			Style.RollStart = 2.50f;
			Style.RollEnd = -1.50f;
			Style.FovDelta = -7.0f;
			Style.CraneHeight = 0.0f;
			Style.bKeepKnightInFrame = false;
			Style.bFadeBossOcclusion = false;
			Style.HeroLightIntensity = 420.f;
			Style.HeroLightColor = FLinearColor(0.80f, 0.64f, 1.00f);
			Style.HeroLightRadius = 1000.f;
			return Style;
		}
		if (Name == TEXT("Exec_Heukgwan_Cut10"))
		{
			// 흑관 턱 쳐올리기·칼 세우기 컷: 흑관 쪽 앞 낮은 자리에서, 턱을 쳐올린 나이트가 무릎 꿇고 두 손으로 칼을 세우는 모습과 그 머리 위에서 불을 모으며 다시 내려오는 입을 한 화면에 세로로 쌓는다.
			// 흑백 슬로가 이 컷에서 걸린다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 440.f;
			Style.HeroHeight = 46.f;
			Style.HeroAimHeight = 132.f;
			Style.HeroBossAimBias = 0.10f;
			Style.HeroYawAbs = 104.f;
			Style.KnightFacingAxis = -1.0f;
			Style.AimBossBone = TEXT("head");
			Style.AimBossBoneWeight = 0.24f;
			Style.OrbitDegrees = -6.0f;
			Style.RollStart = -3.0f;
			Style.RollEnd = 0.0f;
			Style.FovDelta = -6.0f;
			Style.CraneHeight = 0.0f;
			Style.bKeepKnightInFrame = false;
			Style.bFadeBossOcclusion = false;
			Style.HeroLightIntensity = 560.f;
			Style.HeroLightColor = FLinearColor(0.80f, 0.64f, 1.00f);
			Style.HeroLightRadius = 1100.f;
			return Style;
		}
		if (Name == TEXT("Exec_Heukgwan_Cut11"))
		{
			// 흑관 머리 꿰뚫기 측면 컷: 솟구쳐 일어서는 나이트와 부리 위로 뚫고 나온 칼끝, 들려 올라가는 머리 전체를 옆에서 담는다. 낮은 자리에서 올려다봐 칼끝이 하늘을 배경으로 드러나게 한다.
			// 칼에 꿰인 채 멈춘 동안 천천히 다가가며 상처와 입가로 새는 불을 보여 준다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 560.f;
			Style.HeroHeight = 40.f;
			Style.HeroAimHeight = 232.f;
			Style.HeroBossAimBias = 0.20f;
			Style.HeroYawAbs = 76.f;
			Style.KnightFacingAxis = -1.0f;
			Style.AimBossBone = TEXT("head");
			Style.AimBossBoneWeight = 0.30f;
			Style.OrbitDegrees = -6.0f;
			Style.RollStart = -2.0f;
			Style.RollEnd = 1.0f;
			Style.FovDelta = -5.0f;
			Style.CraneHeight = 8.0f;
			Style.bKeepKnightInFrame = false;
			Style.bFadeBossOcclusion = false;
			Style.HeroLightIntensity = 620.f;
			Style.HeroLightColor = FLinearColor(0.80f, 0.64f, 1.00f);
			Style.HeroLightRadius = 1500.f;
			return Style;
		}
		if (Name == TEXT("Exec_Heukgwan_Cut12"))
		{
			// 흑관 칼 뽑기 컷: 나이트 등 뒤 사선에서, 찌른 직선 그대로 칼을 뽑아 미끄러지며 물러나 칼을 바깥으로 털어 내는 나이트와 고개가 튕겨 오르는 흑관을 담는다.
			Style.bHeroAnchor = true;
			Style.bSmoothAnchor = true;
			Style.SmoothAnchorSpeed = 7.0f;
			Style.HeroDistance = 600.f;
			Style.HeroHeight = 64.f;
			Style.HeroAimHeight = 175.f;
			Style.HeroBossAimBias = 0.30f;
			Style.HeroYawAbs = 46.f;
			Style.KnightFacingAxis = -1.0f;
			Style.AimBossBone = TEXT("head");
			Style.AimBossBoneWeight = 0.30f;
			Style.OrbitDegrees = -10.f;
			Style.RollStart = 2.0f;
			Style.RollEnd = 0.0f;
			Style.FovDelta = 6.0f;
			Style.CraneHeight = 0.0f;
			Style.bKeepKnightInFrame = false;
			Style.bFadeBossOcclusion = false;
			Style.HeroLightIntensity = 700.f;
			Style.HeroLightColor = FLinearColor(0.80f, 0.64f, 1.00f);
			Style.HeroLightRadius = 1600.f;
			return Style;
		}
		if (Name == TEXT("Exec_Heukgwan_Cut13"))
		{
			// 흑관 머리 폭발 정면 컷: 돌아서서 렌즈 쪽으로 걸어 나오는 나이트를 앞에서 낮게 잡고, 그 뒤로 흑관이 날개를 펴고 일어서 마지막 불을 뿜으려다 머리가 터지고 무너지는 모습을 한 화면에 담는다.
			// 카메라가 늦게 따라가(SmoothAnchorSpeed) 나이트가 조금씩 다가온다. 머리 뼈를 따라 틸트해 일어설 때 올려다보고 무너질 때 내려온다. 머리 폭발이 화면 위로 잘리지 않게 넓은 화각을 쓴다.
			Style.bHeroAnchor = true;
			Style.bSmoothAnchor = true;
			Style.SmoothAnchorSpeed = 1.0f;
			Style.HeroDistance = 720.f;
			Style.HeroHeight = 50.f;
			Style.HeroAimHeight = 215.f;
			Style.HeroBossAimBias = 0.0f;
			Style.HeroYawAbs = 20.f;
			Style.KnightFacingAxis = -1.0f;
			Style.AimBossBone = TEXT("head");
			Style.AimBossBoneWeight = 0.36f;
			Style.OrbitDegrees = 6.0f;
			Style.RollStart = 0.0f;
			Style.RollEnd = 0.0f;
			Style.FovDelta = -6.0f;
			Style.CraneHeight = 14.f;
			Style.bKeepKnightInFrame = false;
			Style.bFadeBossOcclusion = false;
			Style.HeroLightIntensity = 1300.f;
			Style.HeroLightColor = FLinearColor(0.80f, 0.64f, 1.00f);
			Style.HeroLightRadius = 2600.f;
			return Style;
		}
		if (Name == TEXT("Exec_Heukgwan_Finale"))
		{
			// 흑관 여운: 걸어 나오다 멈춰 선 나이트의 앞쪽 사선에서, 뒤에 무너져 누운 흑관을 함께 담으며 크레인으로 천천히 올라간다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 700.f;
			Style.HeroHeight = 105.f;
			Style.HeroAimHeight = 150.f;
			Style.HeroBossAimBias = 0.36f;
			Style.HeroYawAbs = 30.f;
			Style.KnightFacingAxis = 1.0f;
			Style.AimBossBone = TEXT("head");
			Style.AimBossBoneWeight = 0.30f;
			Style.OrbitDegrees = 6.0f;
			Style.RollStart = 1.0f;
			Style.RollEnd = 0.0f;
			Style.FovDelta = 2.0f;
			Style.CraneHeight = 70.f;
			Style.bKeepKnightInFrame = false;
			Style.bFadeBossOcclusion = false;
			Style.HeroLightIntensity = 1400.f;
			Style.HeroLightColor = FLinearColor(0.80f, 0.64f, 1.00f);
			Style.HeroLightRadius = 2600.f;
			return Style;
		}
		if (Name == TEXT("Exec_Janyeol_Cut1"))
		{
			// 잔열 1·2타~왼팔 치켜들기 연속 컷: 강베기 2타와 머리 쪽에서 왼팔을 치켜들어 휘두르는 동작에서 잔열 머리·앞발이 화면 밖으로
			// 빠지지 않게 보스 쪽 조준 비중을 높인다. 두 거구가 크게 보이도록 허리 아래 높이에서 올려다본다. 발 위치만 부드럽게 따라가 연격 반동 떨림을 줄인다.
			Style.bHeroAnchor = true;
			Style.bSmoothAnchor = true;
			Style.SmoothAnchorSpeed = 3.0f;
			Style.HeroDistance = 620.f;
			Style.HeroHeight = 95.f;
			Style.HeroAimHeight = 225.f;
			Style.HeroBossAimBias = 0.42f;
			Style.HeroYawAbs = 42.f;
			Style.OrbitDegrees = 6.f;
			Style.RollStart = -1.5f;
			Style.RollEnd = 0.5f;
			Style.FovDelta = -1.5f;
			Style.CraneHeight = 0.f;
			return Style;
		}
		if (Name == TEXT("Exec_Janyeol_Cut2"))
		{
			// 잔열 왼팔 힘겨루기·패링 측면 미디엄 컷: 머리 위로 내려오는 왼팔을 닿는 순간 가드로 받아 내는 순간 하드컷으로 전환해,
			// 칼날을 짓누르는 앞발·발톱과 불꽃, 버티는 나이트를 한 화면에 담고, 밀쳐 내는 패링에 두 팔을 치켜들며 일어서는 잔열까지 이어 간다.
			// 나이트 가슴 높이를 조준해 짓누르는 앞발 팔뚝이 나이트를 가리지 않고 잔열 머리가 화면을 메우지 않게 한다.
			// 나이트 오른쪽 조금 앞(100°, 컷 부호 -)의 낮은 자리에서 칼날을 누르는 앞발을 올려다본다. 50°(등 뒤 왼쪽)에서는 앞발과 칼날이 떨어져 보인다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 480.f;
			Style.HeroHeight = 110.f;
			Style.HeroAimHeight = 180.f;
			Style.HeroBossAimBias = 0.25f;
			Style.HeroYawAbs = 100.f;
			Style.OrbitDegrees = 10.f;
			Style.RollStart = -2.5f;
			Style.RollEnd = 1.0f;
			Style.FovDelta = 6.0f;
			Style.CraneHeight = 0.f;
			return Style;
		}
		if (Name == TEXT("Exec_Janyeol_Cut3"))
		{
			// 잔열 만세·기 모으기 뒤쪽 사선 로우앵글 컷: 패링에 두 팔을 치켜들며 일어선 잔열(만세)을 올려다보며, 그 앞에 바닥에 붙듯 웅크려 기를 모으는
			// 나이트를 앞에 크게 둔다. 바라보는 점을 일으킨 몸통(spine_02) 쪽으로 당겨 잔열 머리까지 담는다.
			// 튀어 나가는 순간 카메라가 뒤처지며(FollowTime) 나이트가 배 밑으로 빨려 들어간다. 배 밑에 들어간 나이트를 쫓아 각도를 바꾸면
			// 화면이 튀므로 가림 회피는 하지 않는다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 590.f;
			Style.HeroHeight = 60.f;
			Style.HeroAimHeight = 130.f;
			Style.HeroBossAimBias = 0.25f;
			Style.AimBossBone = TEXT("spine_02");
			Style.AimBossBoneWeight = 0.26f;
			Style.HeroYawAbs = 45.f;
			Style.OrbitDegrees = -6.f;
			Style.RollStart = 2.5f;
			Style.RollEnd = 0.f;
			Style.FovDelta = 6.0f;
			Style.CraneHeight = 0.f;
			Style.bKeepKnightInFrame = false;
			return Style;
		}
		if (Name == TEXT("Exec_Janyeol_Cut4"))
		{
			// 잔열 배 밑 슬라이딩 가르기 측면 추적 컷: 칼끝이 배에 닿기 직전 하드컷으로 전환해, 바닥 높이에서 나이트와 나란히 미끄러지며
			// 치켜든 대검이 머리 위 배를 가르는 모습을 옆에서 잡는다. 구간 끝에는 가까운 쪽 뒷다리가 화면 앞을 스쳐 다음 컷으로 넘어간다.
			// 배 밑에서는 보스 반대쪽 방향을 정할 수 없어 나이트 등 뒤를 0°로 삼고, 배와 다리는 비우지 않고 그대로 보여 준다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 580.f;
			Style.HeroHeight = 50.f;
			Style.HeroAimHeight = 105.f;
			Style.HeroBossAimBias = 0.12f;
			Style.HeroYawAbs = 68.f;
			Style.KnightFacingAxis = -1.f;
			Style.OrbitDegrees = 0.f;
			Style.RollStart = -3.0f;
			Style.RollEnd = 1.5f;
			Style.FovDelta = 0.f;
			Style.CraneHeight = 0.f;
			Style.bKeepKnightInFrame = false;
			Style.bFadeBossOcclusion = false;
			Style.MotionBlurAmount = 0.25f;
			return Style;
		}
		if (Name == TEXT("Exec_Janyeol_Cut5"))
		{
			// 잔열 등 뒤로 빠져나온 나이트 앞쪽 로우앵글 컷: 뒷다리 사이로 미끄러져 나와 카메라 앞에서 멈춘 나이트를 앞에 두고, 등 뒤에 굳은 채 솟은 잔열을 함께 담는다.
			// 정적 동안 천천히 다가가다가, 칼을 털어 내는 순간 뒤에서 배가 연달아 터지며 무너지는 잔열까지 끊지 않고 보여 준다.
			// 발 위치를 부드럽게 따라가 나이트가 카메라 쪽으로 미끄러져 들어오게 하고, 꼬리가 앞을 막지 않는 쪽(컷 부호 -)에서 잡는다.
			Style.bHeroAnchor = true;
			Style.bSmoothAnchor = true;
			Style.SmoothAnchorSpeed = 6.0f;
			Style.HeroDistance = 580.f;
			Style.HeroHeight = 50.f;
			Style.HeroAimHeight = 145.f;
			Style.HeroBossAimBias = 0.10f;
			Style.AimBossBone = TEXT("spine_01");
			Style.AimBossBoneWeight = 0.12f;
			Style.HeroYawAbs = 20.f;
			Style.KnightFacingAxis = 1.f;
			Style.OrbitDegrees = -4.f;
			Style.RollStart = -2.0f;
			Style.RollEnd = 0.f;
			Style.FovDelta = -4.0f;
			Style.CraneHeight = 0.f;
			Style.bKeepKnightInFrame = false;
			Style.bFadeBossOcclusion = false;
			return Style;
		}
		if (Name == TEXT("Exec_Janyeol_Finale"))
		{
			// 잔열 여운: 배 밑을 지나온 나이트는 잔열을 등지고 서 있고, 잔열은 그 뒤에서 옆으로 쓰러진다. 나이트 앞쪽 사선(42°, 폭발 컷과 같은 쪽)으로
			// 물러나 앞에 선 나이트와 뒤에 쓰러지는 잔열 전신을 한 화면에 두고, 크레인으로 올라가며 마무리한다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 1120.f;
			Style.HeroHeight = 190.f;
			Style.HeroAimHeight = 150.f;
			Style.HeroBossAimBias = 0.50f;
			Style.HeroYawAbs = 42.f;
			Style.KnightFacingAxis = 1.f;
			Style.OrbitDegrees = -8.f;
			Style.RollStart = 1.0f;
			Style.RollEnd = 0.f;
			Style.FovDelta = 0.f;
			Style.CraneHeight = 220.f;
			return Style;
		}
		if (Name.EndsWith(TEXT("_Cut1")))
		{
			// 1타 선제 강베기: 나이트 전신과 보스 몸통 타격 지점이 한눈에 들어오는 3/4 히어로 구도.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 375.f;
			Style.HeroHeight = 135.f;
			Style.HeroAimHeight = 108.f;
			Style.HeroBossAimBias = 0.32f;
			Style.HeroYawAbs = 48.f;
			Style.OrbitDegrees = 15.f;
			Style.RollStart = -3.5f;
			Style.RollEnd = -0.8f;
			Style.FovDelta = -3.0f;
			Style.CraneHeight = 10.f;
		}
		else if (Name.EndsWith(TEXT("_Cut2")))
		{
			// 2타 반대편 카운터 앵글: 반대쪽 3/4에서 나이트의 연계 베기와 보스 피격을 밀착 포착.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 355.f;
			Style.HeroHeight = 122.f;
			Style.HeroAimHeight = 106.f;
			Style.HeroBossAimBias = 0.30f;
			Style.HeroYawAbs = 52.f;
			Style.OrbitDegrees = -16.f;
			Style.RollStart = 3.8f;
			Style.RollEnd = 0.6f;
			Style.FovDelta = -3.5f;
			Style.CraneHeight = -6.f;
		}
		else if (Name.EndsWith(TEXT("_Cut3")))
		{
			// 히어로 기합 미디엄 클로즈업: 측면(96°)에서 나이트 상반신·거상한 검과 뒤편 보스 머리를 함께 담아 줌인 오빗.
			// 250cm 안쪽으로 붙으면 망토가 화면을 덮어 실루엣이 뭉개지므로 320cm에서 시작해 DriftIn으로만 다가간다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 320.f;
			Style.HeroHeight = 150.f;
			Style.HeroAimHeight = 132.f;
			Style.HeroBossAimBias = 0.12f;
			Style.HeroYawAbs = 96.f;
			Style.OrbitDegrees = 16.f;
			Style.RollStart = -2.4f;
			Style.RollEnd = 0.f;
			Style.FovDelta = -5.0f;
			Style.CraneHeight = 12.f;
		}
		else if (Name.EndsWith(TEXT("_Cut4")))
		{
			// 최후 필살기 클라이맥스: 로우앵글 3/4에서 나이트 전신의 도약·스매시·발도와 보스 타격 폭발을 함께 담는다.
			// 스매시 도약이 화면 밖으로 잘리지 않게 한 걸음 물러서(430cm) 낮게 잡고, 타격 순간 크레인으로 따라 오른다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 430.f;
			Style.HeroHeight = 100.f;
			Style.HeroAimHeight = 118.f;
			Style.HeroBossAimBias = 0.24f;
			Style.HeroYawAbs = 50.f;
			Style.OrbitDegrees = -18.f;
			Style.RollStart = 4.6f;
			Style.RollEnd = 0.f;
			Style.FovDelta = 8.0f;
			Style.CraneHeight = 36.f;
		}
		else if (Name.EndsWith(TEXT("_Cut5")))
		{
			// 여운 엔딩 히어로 와이드: 나이트 전신의 피니시 자세와 쓰러지는 거대 보스를 크레인 업으로 함께 살린다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 540.f;
			Style.HeroHeight = 165.f;
			Style.HeroAimHeight = 115.f;
			Style.HeroBossAimBias = 0.42f;
			Style.HeroYawAbs = 46.f;
			Style.OrbitDegrees = 14.f;
			Style.RollStart = 0.f;
			Style.RollEnd = 0.f;
			Style.FovDelta = 5.0f;
			Style.CraneHeight = 90.f;
		}
		else if (Name.EndsWith(TEXT("_Finale")))
		{
			// 처형 여운: 나이트 등 뒤에서 한 걸음 물러나 쓰러진 보스 전신을 내려다보며 천천히 돌고 크레인 업으로 빠진다.
			// 바라보는 점을 보스 쪽으로 기울여(0.52) 나이트는 화면 아래 옆 실루엣, 보스 몸통은 가운데에 오게 한다.
			// 너무 낮고 가까우면(560cm·105cm) 검은 보스 몸이 화면을 메워 형태가 읽히지 않으므로 거리·높이를 넉넉히 둔다.
			Style.bHeroAnchor = true;
			Style.HeroDistance = 690.f;
			Style.HeroHeight = 135.f;
			Style.HeroAimHeight = 145.f;
			Style.HeroBossAimBias = 0.52f;
			Style.HeroYawAbs = 34.f;
			Style.OrbitDegrees = 12.f;
			Style.RollStart = 1.5f;
			Style.RollEnd = 0.f;
			Style.FovDelta = -3.f;
			Style.CraneHeight = 65.f;
		}
		return Style;
	}

	/** 크레인 아웃(Cut5)·처형 여운(Finale)처럼 보스 전신을 담는 넓은 컷인지. 흑관 Cut5(화염구 정면 수비)·잔향 Cut5(힘겨루기 활주)는 근접 컷이다. */
	bool IsWideEndingCut(FName Label)
	{
		const FString Name = Label.ToString();
		if (Name == TEXT("Exec_Heukgwan_Cut5") || Name == TEXT("Exec_Janhyang_Cut5"))
		{
			return false;
		}
		return Name.EndsWith(TEXT("_Cut5")) || Name.EndsWith(TEXT("_Finale"));
	}

	float GetActorFeetZ(const AActor* Actor)
	{
		if (!Actor)
		{
			return 0.f;
		}
		float HalfHeight = Actor->GetSimpleCollisionHalfHeight();
		if (const ACharacter* const Char = Cast<ACharacter>(Actor))
		{
			if (const UCapsuleComponent* const Capsule = Char->GetCapsuleComponent())
			{
				HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
			}
		}
		return Actor->GetActorLocation().Z - HalfHeight;
	}

	/** 컷 시작 시각(실제 시간)을 컴포넌트별로 보관해 슬로우모션(불릿 타임) 중에도 카메라가 부드럽게 흐르게 한다. */
	TMap<TWeakObjectPtr<const UknightFinalUltimateCameraComponent>, double> GShotRealStartTimes;

	/**
	 * 히어로 컷(처형·노심 찌르기) 방향 기준축과 보스 몸 가림 회피.
	 * 흐름:
	 *   0) 기준축: 나이트 정면(애니메이션 루트 회전으로 보스 반대쪽을 볼 수 있음) 대신 "보스 몸의 가장 가까운 점 → 나이트" 방향을
	 *      컷 시작 때 정해 0°(나이트 등 뒤)로 쓴다(노심 찌르기는 노심 → 나이트). 근접 컷의 바라보는 점도 이 축의 보스 쪽으로 잡는다.
	 *      컷 시작 때 후보 각도마다 벽·바디 가림에 더해 바디 스침(ProxyMargin)·카메라와 바디 거리(CameraBodyClearance)를
	 *      점수에 넣어(근접 컷만) 가장 트인 방향을 고른다. 화면 밖으로 밀리면 바라보는 점을 돌려 나이트를 남긴다(HeroFrameKeep).
	 *      처음 컷으로 넘어갈 때 블렌드 길이 보스 몸·날개 막을 뚫거나 나이트 몸을 스치면 블렌드 없이 바로 끊는다(BlendPathRadius·BlendPathKnightClearance).
	 *   1) 크레인: 카메라→나이트(골반·가슴) 시선을 보스 피직스 바디나 날개 막(살대 사이를 잇는 근사 삼각형)이 막으면
	 *      막히지 않는 가장 낮은 높이로 끊어 올린다.
	 *      가림이 풀리면 천천히(LiftFallSpeed) 원래 높이로 내려온다.
	 *   2) 재조준: 어떤 높이로도 안 되면(날개·꼬리가 나이트를 감싼 경우) 나이트 둘레의 가까운 각도부터 찾아 바로 컷을 바꾼다
	 *      (없으면 높은 크레인 ReaimHighLifts에서 내려다보는 자리, 그래도 없으면 나이트 상체만 트인 자리를 골라
	 *      그 컷 동안은 가슴 높이 시선만 본다. 꼬리·뒷다리가 나이트 발치를 감싼 경우).
	 *      벽에 막혀 너무 가까워지는 자리는 고르지 않는다. 1)·2)의 끊어 옮기기는 HeroCutCooldown 동안 한 번만 한다.
	 *      넓은 엔딩 컷(Cut5·Finale)은 구도 유지를 위해 컷 첫 프레임에만 재조준한다.
	 *   3) 마무리: 보간 중인 실제 자리만 막혔으면 트인 목표 자리로 바로 옮기고, 목표까지 막혔으면 가린 지점 앞으로 당긴다
	 *      (MinPullDistance보다 가까워지면 당기지 않고 다음 프레임 1)·2)에 맡긴다).
	 * 튜닝: 아래 상수(OcclusionLiftSteps·LiftRiseSpeed·LiftFallSpeed·ReaimYawOffsets·ReaimLifts·ReaimHighLifts·HeroCutCooldown·
	 *       OcclusionViewRadius·ClearanceRadius·MinPullDistance·ProxyMargin·CameraBodyClearance·HeroFrameKeep·
	 *       WingRayMinLength·WingMembraneKnightSkip·BlendPathRadius·BlendPathKnightClearance).
	 *   4) 안전망: 히어로 컷 시네 카메라에는 "KnightHeroShotCamera" 태그를 붙여 보스 가림 부분 투명(OcclusionMask)을 켠 채로 둔다.
	 *      피직스 바디가 없는 흑관 날개 막처럼 위 검사로 못 잡는 몸이 렌즈 앞을 덮어도 그 부분만 점무늬로 비워진다.
	 * 확인: "final ultimate camera: <컷> boss occlusion lift/re-aim/pull-in" 로그(lift·pull-in은 컷마다 처음 한 번),
	 *       "re-aim … upper body", "yaw adjusted … (base near-miss n/3)", "keep knight in frame", "blend skipped".
	 */
	struct FknightHeroShotState
	{
		/** 컷 시작 때 정한 나이트→보스 수평 방향(0이면 나이트 정면을 쓴다). */
		FVector TowardBoss = FVector::ZeroVector;
		float Lift = 0.f;
		double LastHeroCutTime = -1.0e9;
		bool bLoggedLift = false;
		bool bLoggedPull = false;
		bool bLoggedFrameKeep = false;
		bool bHasSmoothedFeet = false;
		FVector SmoothedFeet = FVector::ZeroVector;
	};
	TMap<TWeakObjectPtr<const UknightFinalUltimateCameraComponent>, FknightHeroShotState> GHeroShotStates;
	/**
	 * 재조준 마지막 단계에서 나이트 상체만 트인 자리를 고른 컷. 꼬리·뒷다리가 나이트 발치를 감싼 경우 골반 높이 시선은 어느 자리에서도 막히므로,
	 * 그 컷이 끝날 때까지 가슴 높이 시선만 본다(그렇지 않으면 매 프레임 막힌 것으로 보고 나이트 코앞까지 당겨 버린다).
	 */
	TSet<TWeakObjectPtr<const UknightFinalUltimateCameraComponent>> GHeroUpperBodyViews;

	constexpr float OcclusionLiftSteps[] = { 70.f, 140.f, 210.f, 280.f };
	constexpr float LiftRiseSpeed = 12.f;
	constexpr float LiftFallSpeed = 2.5f;
	constexpr float ReaimYawOffsets[] = { 35.f, -35.f, 70.f, -70.f, 110.f, -110.f, 150.f, -150.f, 180.f };
	constexpr float ReaimLifts[] = { 0.f, 140.f };
	/** 어느 각도·높이(ReaimLifts)로도 트이지 않을 때 마지막으로 찾는 높은 크레인. 당기기(망토에 붙는 초근접)보다 내려다보는 컷이 낫다. */
	constexpr float ReaimHighLifts[] = { 210.f, 280.f };
	constexpr double HeroCutCooldown = 0.35;
	constexpr float OcclusionViewRadius = 12.f;
	/** 끊어 옮길 새 자리를 고를 때 요구하는 여유 반경. 막 트인 자리를 고르면 날개가 조금만 움직여도 다시 막혀 컷이 연달아 바뀐다. */
	constexpr float ClearanceRadius = 35.f;
	constexpr float MinPullDistance = 230.f;
	/**
	 * 컷 방향을 고를 때 보는 보스 몸 "스침" 여유. 피직스 바디 밖으로 튀어나온 몸(잔열 턱 아래 주름·이빨, 등 가시 등)은
	 * 바디 가림 검사에 걸리지 않으므로, 카메라 쪽 시선이 바디를 이만큼 안으로 스치기만 해도 가린 것으로 보고 다른 각도를 고른다.
	 * 나이트 바로 앞(ProxyNearKnightSkip)은 빼고 본다(나이트가 보스에 붙어 있어도 모든 각도가 막힌 것으로 나오지 않게).
	 */
	constexpr float ProxyMargin = 45.f;
	constexpr float ProxyNearKnightSkip = 90.f;
	constexpr float ProxyPenalty = 0.7f;
	/**
	 * 컷 방향을 고를 때 카메라 자리와 보스 바디 사이에 두는 여유(cm). 이보다 가까우면 가까울수록 점수를 깎는다(맞닿으면 CameraBodyPenalty).
	 * 나이트를 가리지 않아도 렌즈 바로 앞의 보스 몸(서 있는 잔열의 턱·입)은 가림 마스크 근접 비움으로 조각난 면처럼 보여 화면을 덮는다.
	 */
	constexpr float CameraBodyClearance = 170.f;
	constexpr float CameraBodyPenalty = 0.9f;
	/**
	 * 히어로 컷에서 나이트 몸 가운데가 들어와 있어야 하는 화면 반폭의 비율. 보스 쪽으로 기운 시선(HeroBossAimBias)이
	 * 거대 보스 중심까지 끌려가 나이트가 화면 끝에 걸리거나 밖으로 밀리면(처형 여운·도약 컷) 바라보는 점을 나이트 쪽으로 돌린다.
	 */
	constexpr float HeroFrameKeep = 0.7f;
	/**
	 * 날개 막 근사. 이름에 wing이 들어간 뼈에서 갈라지지 않는 긴 사슬(살대·손가락)이 3개 이상 뻗으면 날개 손목으로 보고,
	 * 이웃한 사슬끼리와 마지막 사슬~날개 뿌리(몸 쪽 막)를 삼각형으로 잇는다. 막에는 피직스 바디가 없어 바디 검사가 못 잡는다.
	 * 잔향(wing_fore → wing_ray1~4)·흑관(wing_wrist → wing_finger_01~04)이 이 모양이고, 짧은 사슬(발톱)은 WingRayMinLength로 뺀다.
	 */
	constexpr float WingRayMinLength = 150.f;
	/** 시선이 막을 지나도 나이트 바로 앞(이만큼)은 가린 것으로 보지 않는다(날개 밑·옆에 붙어 선 나이트). */
	constexpr float WingMembraneKnightSkip = 40.f;
	/** 첫 컷 블렌드 길 검사: 보스 바디를 쓸어 볼 반지름과 나이트 몸 가운데에서 떼어 둘 거리(cm). */
	constexpr float BlendPathRadius = 20.f;
	constexpr float BlendPathKnightClearance = 90.f;

	struct FknightWingFan
	{
		int32 Wrist = INDEX_NONE;
		/** 날개 뿌리(손목에서 위로 wing 뼈가 이어지는 마지막 뼈 = 몸에 붙는 어깨). */
		int32 Root = INDEX_NONE;
		/** 날개 뿌리의 부모(몸통 뼈). 몸 쪽 막이 여기까지 이어진다. */
		int32 Body = INDEX_NONE;
		TArray<TArray<int32>> Chains;
	};
	TMap<TWeakObjectPtr<const USkeletalMesh>, TArray<FknightWingFan>> GWingFans;

	struct FknightWingMembrane
	{
		uint64 Frame = MAX_uint64;
		TArray<FVector> Tris;
		FBox Bounds = FBox(ForceInit);
	};
	TMap<TWeakObjectPtr<const USkeletalMeshComponent>, FknightWingMembrane> GWingMembranes;

	const TArray<FknightWingFan>& FindWingFans(const USkeletalMesh& Asset)
	{
		if (const TArray<FknightWingFan>* const Found = GWingFans.Find(&Asset))
		{
			return *Found;
		}
		TArray<FknightWingFan>& Fans = GWingFans.Add(&Asset);
		const FReferenceSkeleton& Ref = Asset.GetRefSkeleton();
		for (int32 Bone = 0; Bone < Ref.GetNum(); ++Bone)
		{
			if (!Ref.GetBoneName(Bone).ToString().Contains(TEXT("wing")))
			{
				continue;
			}
			TArray<int32> Kids;
			Ref.GetDirectChildBones(Bone, Kids);
			FknightWingFan Fan;
			for (const int32 Kid : Kids)
			{
				TArray<int32> Chain;
				int32 Current = Kid;
				bool bBranched = false;
				while (Current != INDEX_NONE)
				{
					Chain.Add(Current);
					TArray<int32> Next;
					Ref.GetDirectChildBones(Current, Next);
					if (Next.Num() > 1)
					{
						bBranched = true;
						break;
					}
					Current = Next.Num() == 1 ? Next[0] : INDEX_NONE;
				}
				if (!bBranched && Chain.Num() >= 2)
				{
					Fan.Chains.Add(MoveTemp(Chain));
				}
			}
			if (Fan.Chains.Num() < 3)
			{
				continue;
			}
			Fan.Wrist = Bone;
			Fan.Root = Bone;
			for (int32 Parent = Ref.GetParentIndex(Bone);
				Parent != INDEX_NONE && Ref.GetBoneName(Parent).ToString().Contains(TEXT("wing"));
				Parent = Ref.GetParentIndex(Parent))
			{
				Fan.Root = Parent;
			}
			Fan.Body = Ref.GetParentIndex(Fan.Root);
			Fans.Add(MoveTemp(Fan));
		}
		UE_LOG(LogknightCamera, Log, TEXT("final ultimate camera: wing membrane proxy %d fan(s) on %s"), Fans.Num(), *Asset.GetName());
		return Fans;
	}

	/** 날개 막 근사 삼각형(월드, 3개씩)과 AABB. 프레임마다 한 번만 만들며 스택 인라인 할당자로 힙 할당을 피한다. */
	const FknightWingMembrane& GetWingMembraneCache(const USkeletalMeshComponent& Mesh)
	{
		FknightWingMembrane& Cache = GWingMembranes.FindOrAdd(&Mesh);
		if (Cache.Frame == GFrameCounter)
		{
			return Cache;
		}
		Cache.Frame = GFrameCounter;
		Cache.Tris.Reset();
		Cache.Bounds.Init();
		const USkeletalMesh* const Asset = Mesh.GetSkeletalMeshAsset();
		if (!Asset)
		{
			return Cache;
		}
		auto AddTri = [&Cache](const FVector& A, const FVector& B, const FVector& C)
		{
			Cache.Tris.Add(A);
			Cache.Tris.Add(B);
			Cache.Tris.Add(C);
			Cache.Bounds += A;
			Cache.Bounds += B;
			Cache.Bounds += C;
		};
		for (const FknightWingFan& Fan : FindWingFans(*Asset))
		{
			const FVector Wrist = Mesh.GetBoneTransform(Fan.Wrist).GetLocation();
			using FInlinePoints = TArray<FVector, TInlineAllocator<8>>;
			TArray<FInlinePoints, TInlineAllocator<6>> Rays;
			for (const TArray<int32>& Chain : Fan.Chains)
			{
				FInlinePoints Points;
				Points.Add(Wrist);
				float Length = 0.f;
				for (const int32 Bone : Chain)
				{
					const FVector Point = Mesh.GetBoneTransform(Bone).GetLocation();
					Length += FVector::Dist(Points.Last(), Point);
					Points.Add(Point);
				}
				if (Length >= WingRayMinLength)
				{
					Rays.Add(MoveTemp(Points));
				}
			}
			for (int32 R = 0; R + 1 < Rays.Num(); ++R)
			{
				const FInlinePoints& A = Rays[R];
				const FInlinePoints& B = Rays[R + 1];
				const int32 Common = FMath::Min(A.Num(), B.Num());
				for (int32 J = 0; J + 1 < Common; ++J)
				{
					AddTri(A[J], A[J + 1], B[J]);
					AddTri(A[J + 1], B[J + 1], B[J]);
				}
				for (int32 J = Common - 1; J + 1 < A.Num(); ++J)
				{
					AddTri(A[J], A[J + 1], B.Last());
				}
				for (int32 J = Common - 1; J + 1 < B.Num(); ++J)
				{
					AddTri(B[J], B[J + 1], A.Last());
				}
			}
			if (Rays.Num() > 0 && Fan.Root != Fan.Wrist && Fan.Body != INDEX_NONE)
			{
				// 몸 쪽 막: 양 끝 살대 중 끝이 몸통에 더 가까운 쪽(안쪽 살대)과 날개 뿌리·몸통 사이.
				const FVector Root = Mesh.GetBoneTransform(Fan.Root).GetLocation();
				const FVector Body = Mesh.GetBoneTransform(Fan.Body).GetLocation();
				const FInlinePoints& Inner = FVector::DistSquared(Rays[0].Last(), Body) < FVector::DistSquared(Rays.Last().Last(), Body)
					? Rays[0] : Rays.Last();
				for (int32 J = 0; J + 1 < Inner.Num(); ++J)
				{
					AddTri(Inner[J], Inner[J + 1], Root);
				}
				AddTri(Root, Inner.Last(), Body);
			}
		}
		return Cache;
	}

	/** Eye에서 Target(나이트 몸)으로 가는 시선이 날개 막 근사를 지나는지(나이트 바로 앞 WingMembraneKnightSkip은 뺀다). */
	bool IsWingMembraneBetween(const USkeletalMeshComponent* BossMesh, const FVector& Eye, const FVector& Target)
	{
		if (!BossMesh || !BossMesh->IsRegistered())
		{
			return false;
		}
		const FknightWingMembrane& Cache = GetWingMembraneCache(*BossMesh);
		const TArray<FVector>& Tris = Cache.Tris;
		const FVector ToTarget = Target - Eye;
		const float Length = ToTarget.Size();
		if (Tris.IsEmpty() || !Cache.Bounds.IsValid || Length <= WingMembraneKnightSkip + 1.f)
		{
			return false;
		}
		const FVector End = Eye + ToTarget / Length * (Length - WingMembraneKnightSkip);
		// AABB 빠른 거절로 날개 막과 무관한 시선의 삼각형 루프를 생략한다.
		if (!FMath::LineBoxIntersection(Cache.Bounds, Eye, End, End - Eye))
		{
			return false;
		}
		FVector HitPoint = FVector::ZeroVector;
		FVector HitNormal = FVector::ZeroVector;
		for (int32 Index = 0; Index + 2 < Tris.Num(); Index += 3)
		{
			if (FMath::SegmentTriangleIntersection(Eye, End, Tris[Index], Tris[Index + 1], Tris[Index + 2], HitPoint, HitNormal))
			{
				return true;
			}
		}
		return false;
	}

	/**
	 * 나이트 기준 "보스에서 멀어지는" 수평 방향. 거대 보스는 액터 중심이 멀리 있으므로 피직스 바디의 가장 가까운 점을 쓰고,
	 * 가까운 점이 머리 위(날개 아래에 선 경우)라 수평 성분이 작으면 보스 중심 방향으로 대신한다.
	 */
	FVector ComputeAwayFromBoss(const AknightMonsterCharacterBase* Monster, const FVector& PlayerLoc)
	{
		if (!Monster)
		{
			return FVector::ZeroVector;
		}
		if (const USkeletalMeshComponent* const Mesh = Monster->GetMesh())
		{
			FVector Closest = FVector::ZeroVector;
			if (Mesh->IsRegistered() && Mesh->GetClosestPointOnCollision(PlayerLoc, Closest) > 1.f)
			{
				const FVector Away2D(PlayerLoc.X - Closest.X, PlayerLoc.Y - Closest.Y, 0.f);
				if (Away2D.SizeSquared() > FMath::Square(30.f))
				{
					return Away2D.GetSafeNormal();
				}
			}
		}
		return (PlayerLoc - Monster->GetActorLocation()).GetSafeNormal2D();
	}

	/** 보스 메시(피직스 에셋 바디·날개 막 근사)가 Eye에서 나이트 가슴·골반으로 향하는 시선 중 하나라도 가리는지(bUpperBodyOnly면 가슴만 본다). */
	bool IsBossBlockingHeroView(USkeletalMeshComponent* BossMesh, const FVector& Eye, const FVector& PlayerFeet,
		float Radius = OcclusionViewRadius, bool bUpperBodyOnly = false)
	{
		if (!BossMesh || !BossMesh->IsRegistered())
		{
			return false;
		}
		const FVector Targets[] = { PlayerFeet + FVector::UpVector * 140.f, PlayerFeet + FVector::UpVector * 70.f };
		for (int32 Index = 0; Index < (bUpperBodyOnly ? 1 : 2); ++Index)
		{
			const FVector& Target = Targets[Index];
			FHitResult Hit;
			if (BossMesh->SweepComponent(Hit, Eye, Target, FQuat::Identity, FCollisionShape::MakeSphere(Radius), false)
				|| IsWingMembraneBetween(BossMesh, Eye, Target))
			{
				return true;
			}
		}
		return false;
	}

	/** 최후 궁극기 패턴이 락온 지점을 하나로 좁혀 둔 경우(잔열 노심 노출) 그 지점. */
	bool GetSingleUltimateLockPoint(const AknightMonsterCharacterBase* Monster, FVector& OutPoint)
	{
		if (!Monster)
		{
			return false;
		}
		TArray<FknightTargetPoint> Points;
		Monster->GetTargetPoints(Points);
		if (Points.Num() != 1 || !Points[0].Component)
		{
			return false;
		}
		OutPoint = Points[0].GetLocation();
		return true;
	}

	/** Eye에서 나이트 쪽 Target으로 가는 시선 중 카메라 쪽 구간이 보스 바디를 BaseRadius + ProxyMargin 안으로 스치는지. */
	bool IsBossNearHeroView(USkeletalMeshComponent* BossMesh, const FVector& Eye, const FVector& Target, float BaseRadius)
	{
		if (!BossMesh || !BossMesh->IsRegistered())
		{
			return false;
		}
		const FVector ToEye = Eye - Target;
		const float Length = ToEye.Size();
		if (Length <= ProxyNearKnightSkip + 1.f)
		{
			return false;
		}
		const FVector End = Target + ToEye / Length * ProxyNearKnightSkip;
		FHitResult Hit;
		return BossMesh->SweepComponent(Hit, Eye, End, FQuat::Identity, FCollisionShape::MakeSphere(BaseRadius + ProxyMargin), false);
	}

	/**
	 * 피직스 에셋 바디로 메시 바운드가 과도하게 부풀어 오른 보스(흑관 다운 래그돌 등)는
	 * 실제 뼈 범위로 보정해 카메라 중심과 높이가 왜곡되지 않게 한다.
	 */
	FBoxSphereBounds GetSafeBossBounds(const USkeletalMeshComponent& Mesh)
	{
		const TArray<FTransform>& Transforms = Mesh.GetComponentSpaceTransforms();
		if (Transforms.IsEmpty())
		{
			return Mesh.Bounds;
		}
		const FTransform& ToWorld = Mesh.GetComponentTransform();
		FBox Box(ForceInit);
		for (const FTransform& Bone : Transforms)
		{
			Box += ToWorld.TransformPosition(Bone.GetLocation());
		}
		const FBoxSphereBounds BoneBounds(Box);
		return Mesh.Bounds.SphereRadius <= BoneBounds.SphereRadius * 2.f ? Mesh.Bounds : BoneBounds;
	}
}

bool UknightFinalUltimateCameraComponent::PlayExternalShot(AknightMonsterCharacterBase* TargetBoss, const FknightFinalUltimateShot& InShot,
	float Seconds, FName Label)
{
	if (!TargetBoss || Seconds <= 0.f)
	{
		return false;
	}
	const FName ResolvedLabel = Label.IsNone() ? FName(TEXT("External")) : Label;
	const bool bStarted = StartShot(TargetBoss, InShot, Seconds, ResolvedLabel, true);
	if (bStarted)
	{
		const FString LabelStr = ResolvedLabel.ToString();
		if (LabelStr.StartsWith(TEXT("Exec_")) || ResolvedLabel == TEXT("CoreStab"))
		{
			FName GradeProfileName;
			const FknightFinalUltimateCameraProfile& GradeProfile = ResolveProfile(*TargetBoss, GradeProfileName);
			FknightFinalUltimateColorGrade ExecGrade = GradeProfile.ColorGrade;
			// 맵 고유의 어두운 그레이딩을 날리지 않도록 게인이 1.0을 넘지 않게 제한하고, 비네트만 차분하게 맞춘다.
			ExecGrade.ColorGain.R = FMath::Min(ExecGrade.ColorGain.R, 0.96f);
			ExecGrade.ColorGain.G = FMath::Min(ExecGrade.ColorGain.G, 0.96f);
			ExecGrade.ColorGain.B = FMath::Min(ExecGrade.ColorGain.B, 0.98f);
			ExecGrade.VignetteIntensity = FMath::Min(ExecGrade.VignetteIntensity, 0.42f);
			ExecGrade.FadeInTime = 0.22f;
			ExecGrade.FadeOutTime = 0.55f;
			ApplyColorGrade(ExecGrade, FMath::Min(ExecGrade.IntroWeight, 0.40f));
		}
	}
	return bStarted;
}

void UknightFinalUltimateCameraComponent::StopExternalShot(float BlendOut)
{
	if (bShotActive && bExternalShot)
	{
		EndShot(BlendOut);
	}
}

bool UknightFinalUltimateCameraComponent::IsShotOnScreen() const
{
	if (bShotActive && bViewOnShot)
	{
		return true;
	}
	const UWorld* const World = GetWorld();
	return World && ShotReturnEndTime >= 0.0 && World->GetTimeSeconds() < ShotReturnEndTime;
}

bool UknightFinalUltimateCameraComponent::PreviewUltimateShot(AknightMonsterCharacterBase* TargetBoss, FName ShotKey, float Seconds)
{
	if (ShotKey == TEXT("Clear"))
	{
		EndShot(0.2f);
		ClearColorGrade();
		return true;
	}
	if (!TargetBoss)
	{
		return false;
	}
	FName ResolvedName;
	const FknightFinalUltimateCameraProfile& ResolvedProfile = ResolveProfile(*TargetBoss, ResolvedName);
	if (ShotKey == TEXT("Intro"))
	{
		const float Duration = Seconds > 0.f ? Seconds : FMath::Max(ResolvedProfile.IntroSeconds, 1.5f);
		if (StartShot(TargetBoss, ResolvedProfile.Intro, Duration, TEXT("PreviewIntro"), true))
		{
			ApplyColorGrade(ResolvedProfile.ColorGrade, ResolvedProfile.ColorGrade.IntroWeight);
			UE_LOG(LogknightCamera, Log, TEXT("final ultimate camera: preview %s Intro (%.1fs, grade=%.2f)"),
				*ResolvedName.ToString(), Duration, ResolvedProfile.ColorGrade.IntroWeight);
			return true;
		}
		return false;
	}
	if (const FknightFinalUltimateCameraBeat* const Found = ResolvedProfile.Stages.Find(ShotKey))
	{
		if (Found->ShotSeconds > 0.f)
		{
			const float Duration = Seconds > 0.f ? Seconds : Found->ShotSeconds;
			if (StartShot(TargetBoss, Found->Shot, Duration, ShotKey, true))
			{
				ApplyColorGrade(ResolvedProfile.ColorGrade, ResolvedProfile.ColorGrade.ActiveWeight);
				UE_LOG(LogknightCamera, Log, TEXT("final ultimate camera: preview %s %s (%.1fs, grade=%.2f)"),
					*ResolvedName.ToString(), *ShotKey.ToString(), Duration, ResolvedProfile.ColorGrade.ActiveWeight);
				return true;
			}
		}
	}
	return false;
}

const FknightFinalUltimateCameraProfile& UknightFinalUltimateCameraComponent::ResolveProfile(const AknightMonsterCharacterBase& Monster,
	FName& OutName) const
{
	if (const UAbilitySystemComponent* const ASC = Monster.GetAbilitySystemComponent())
	{
		for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
		{
			const UGameplayAbility* const Instance = Spec.GetPrimaryInstance();
			if (Cast<UknightGameplayAbility_JanyeolCoreOverload>(Instance))
			{
				OutName = TEXT("Janyeol");
				return Janyeol;
			}
			if (Cast<UknightGameplayAbility_JanhyangResonance>(Instance))
			{
				OutName = TEXT("Janhyang");
				return Janhyang;
			}
			if (Cast<UknightGameplayAbility_HeukgwanCrystalCollapse>(Instance))
			{
				OutName = TEXT("Heukgwan");
				return Heukgwan;
			}
		}
	}
	const FString ClassName = Monster.GetClass()->GetName();
	if (ClassName.Contains(TEXT("Janyeol")))
	{
		OutName = TEXT("Janyeol");
		return Janyeol;
	}
	if (ClassName.Contains(TEXT("Janhyang")))
	{
		OutName = TEXT("Janhyang");
		return Janhyang;
	}
	if (ClassName.Contains(TEXT("Heukgwan")))
	{
		OutName = TEXT("Heukgwan");
		return Heukgwan;
	}
	OutName = TEXT("Default");
	return DefaultProfile;
}

void UknightFinalUltimateCameraComponent::ApplyColorGrade(const FknightFinalUltimateColorGrade& Grade, float TargetWeight)
{
	APlayerController* const PC = GetLocalController();
	APlayerCameraManager* const CameraManager = PC ? PC->PlayerCameraManager : nullptr;
	if (!CameraManager)
	{
		return;
	}
	UknightCameraModifier_FinalUltimateGrade* Modifier = Cast<UknightCameraModifier_FinalUltimateGrade>(
		CameraManager->FindCameraModifierByClass(UknightCameraModifier_FinalUltimateGrade::StaticClass()));
	if (!Modifier)
	{
		if (TargetWeight <= 0.f)
		{
			return;
		}
		Modifier = Cast<UknightCameraModifier_FinalUltimateGrade>(
			CameraManager->AddNewCameraModifier(UknightCameraModifier_FinalUltimateGrade::StaticClass()));
	}
	if (Modifier)
	{
		Modifier->SetGrade(Grade, TargetWeight);
	}
}

void UknightFinalUltimateCameraComponent::ClearColorGrade()
{
	APlayerController* const PC = GetLocalController();
	APlayerCameraManager* const CameraManager = PC ? PC->PlayerCameraManager : nullptr;
	if (!CameraManager)
	{
		return;
	}
	if (UknightCameraModifier_FinalUltimateGrade* const Modifier = Cast<UknightCameraModifier_FinalUltimateGrade>(
		CameraManager->FindCameraModifierByClass(UknightCameraModifier_FinalUltimateGrade::StaticClass())))
	{
		const float FadeOut = Profile ? Profile->ColorGrade.FadeOutTime : 0.6f;
		Modifier->ClearGrade(FadeOut);
	}
}

bool UknightFinalUltimateCameraComponent::StartShot(AknightMonsterCharacterBase* TargetBoss, const FknightFinalUltimateShot& InShot,
	float Seconds, FName Label, bool bExternal)
{
	APlayerController* const PC = GetLocalController();
	UWorld* const World = GetWorld();
	if (!PC || !World || !PC->PlayerCameraManager || !PC->GetPawn() || !TargetBoss)
	{
		return false;
	}
	// 시점이 플레이어 카메라(또는 이 컷)일 때만 잡는다. 다른 연출(보스 등장, 처치 연출)이 시점을 갖고 있으면 끼어들지 않는다.
	const AActor* const ViewTarget = PC->GetViewTarget();
	const AActor* const OwnCamera = ShotCamera.Get();
	const bool bAlreadyOnOwnCamera = OwnCamera && ViewTarget == OwnCamera;
	const bool bViewFree = ViewTarget == PC->GetPawn() || bAlreadyOnOwnCamera;
	if (!bViewFree)
	{
		UE_LOG(LogknightCamera, Log, TEXT("final ultimate camera: shot skipped, view is %s"), *GetNameSafe(ViewTarget));
		return false;
	}
	if (!ShotCamera)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.ObjectFlags |= RF_Transient;
		ShotCamera = World->SpawnActor<ACineCameraActor>(TargetBoss->GetActorLocation(), FRotator::ZeroRotator, Params);
		if (!ShotCamera)
		{
			return false;
		}
		knightCinematicCamera::ConfigureCineCamera(ShotCamera, InShot.FieldOfView, 4.0f, false);
	}
	if (!ShotHeroLight && ShotCamera)
	{
		// 어두운 맵·보스(흑관·잔향) 배경에서도 나이트 갑옷 윤곽과 검이 또렷하게 보이도록 컷 카메라에 부드러운 보조 키 라이트를 둔다.
		ShotHeroLight = NewObject<UPointLightComponent>(ShotCamera, TEXT("ExecutionHeroFillLight"));
		ShotHeroLight->SetupAttachment(ShotCamera->GetRootComponent());
		ShotHeroLight->SetIntensityUnits(ELightUnits::Lumens);
		ShotHeroLight->SetIntensity(2000.f);
		ShotHeroLight->SetAttenuationRadius(640.f);
		ShotHeroLight->SetSourceRadius(45.f);
		ShotHeroLight->SetLightColor(FLinearColor(0.96f, 0.94f, 0.91f));
		ShotHeroLight->SetVolumetricScatteringIntensity(0.f);
		ShotHeroLight->SetCastShadows(false);
		ShotHeroLight->SetVisibility(false);
		ShotHeroLight->RegisterComponent();
	}
	ShotBoss = TargetBoss;
	ShotLabel = Label;
	bExternalShot = bExternal;
	Shot = InShot;
	const FknightCinematicCutStyle CutStyle = ResolveCinematicCutStyle(Label);
	// 히어로 컷(처형·노심 찌르기) 동안에는 보스 가림 부분 투명(UknightCameraModifier_OcclusionMask)이 시네 카메라에서도 켜지게 표시한다.
	// 피직스 바디가 없는 흑관 날개 막처럼 위 가림 검사로 못 잡는 몸이 렌즈 앞을 덮어도 그 부분만 점무늬로 비워진다.
	if (CutStyle.bActive && CutStyle.bHeroAnchor && CutStyle.bFadeBossOcclusion)
	{
		ShotCamera->Tags.AddUnique(knightCinematicCamera::GetHeroShotCameraTag());
	}
	else
	{
		ShotCamera->Tags.Remove(knightCinematicCamera::GetHeroShotCameraTag());
	}
	if (UCineCameraComponent* const CineComp = ShotCamera->GetCineCameraComponent())
	{
		const bool bCloseHeroCut = CutStyle.bActive && !IsWideEndingCut(Label);
		const float TargetAperture = bCloseHeroCut ? 4.5f : 5.6f;
		knightCinematicCamera::ConfigureCineCamera(ShotCamera, Shot.FieldOfView, TargetAperture, false);
		CineComp->LensSettings.DiaphragmBladeCount = 5;
		CineComp->PostProcessSettings.bOverride_DepthOfFieldFstop = true;
		CineComp->PostProcessSettings.DepthOfFieldFstop = CineComp->CurrentAperture;
		// Circle DOF 위에 중복으로 도는 두 번째 풀스크린 DepthBlur 패스를 꺼서 포스트프로세싱 GPU 비용을 절감한다.
		CineComp->PostProcessSettings.bOverride_DepthOfFieldDepthBlurAmount = true;
		CineComp->PostProcessSettings.DepthOfFieldDepthBlurAmount = 0.f;
		CineComp->PostProcessSettings.bOverride_DepthOfFieldDepthBlurRadius = true;
		CineComp->PostProcessSettings.DepthOfFieldDepthBlurRadius = 0.f;
		const UknightGameUserSettings* const Graphics = UknightGameUserSettings::Get();
		const bool bAllowMotionBlur = !Graphics || Graphics->IsMotionBlurEnabled();
		CineComp->PostProcessSettings.bOverride_MotionBlurAmount = true;
		const float CutMotionBlur = CutStyle.bActive && CutStyle.MotionBlurAmount >= 0.f ? CutStyle.MotionBlurAmount : 0.08f;
		CineComp->PostProcessSettings.MotionBlurAmount = bAllowMotionBlur ? CutMotionBlur : 0.f;
		CineComp->PostProcessBlendWeight = 1.f;
	}
	if (ShotHeroLight)
	{
		// 보스별 컷 스타일에 지정된 보조 라이트 세기·색을 적용한다.
		// 잔열은 주간 사막에 맞춰 220 lm, 야간 수면(잔향)은 노출이 날리지 않는 낮은 세기(20~45 lm)로 윤곽만 살린다.
		// 어두운 동굴(흑관)은 검은 나이트와 검은 흑관이 함께 묻히므로 근접 컷을 잔열에 가깝게(170~190 lm) 밝힌다.
		float LightIntensity = CutStyle.HeroLightIntensity;
		if (CutStyle.bActive && LightIntensity <= 0.f
			&& knightCinematicCamera::ResolvePresetForBoss(TargetBoss) == knightCinematicCamera::EFilmPreset::Janyeol)
		{
			LightIntensity = 220.f;
		}
		const bool bUseFillLight = CutStyle.bActive && LightIntensity > 0.f;
		ShotHeroLight->SetIntensity(bUseFillLight ? LightIntensity : 0.f);
		ShotHeroLight->SetLightColor(CutStyle.HeroLightColor);
		ShotHeroLight->SetAttenuationRadius(CutStyle.HeroLightRadius);
		ShotHeroLight->SetVisibility(bUseFillLight);
	}
	// 컷 방향은 시작할 때 한 번 정한다(보스가 돌아도 카메라가 휘돌지 않게).
	// bAlignToPlayerAxis가 켜져 있으면 나이트 등 뒤(보스에서 멀어지는 쪽)를 0°로 삼아 나이트와 타격 지점을 함께 잡는다.
	// 스매시·발도 애니메이션의 루트 회전으로 나이트가 보스 반대쪽을 보더라도 카메라가 보스 몸속으로 들어가지 않게
	// 나이트 정면이 아닌 보스 몸 기준 방향을 쓴다.
	FVector Forward = FVector::ZeroVector;
	if (Shot.bAlignToPlayerAxis && GetOwner())
	{
		if (CutStyle.bActive)
		{
			// 노심 찌르기는 나이트가 휘두른 자리 그대로 컷이 시작된다(정렬 없음). 가장 가까운 몸(다리·턱)이 아니라
			// 노심(궁극기가 좁혀 둔 하나뿐인 락온 지점)에서 멀어지는 축을 써서 나이트 뒤로 노심이 보이게 잡는다.
			FVector CorePoint = FVector::ZeroVector;
			if (Label == TEXT("CoreStab") && GetSingleUltimateLockPoint(TargetBoss, CorePoint))
			{
				Forward = (GetOwner()->GetActorLocation() - CorePoint).GetSafeNormal2D();
			}
			if (!FMath::IsNearlyZero(CutStyle.KnightFacingAxis))
			{
				Forward = GetOwner()->GetActorForwardVector().GetSafeNormal2D() * FMath::Sign(CutStyle.KnightFacingAxis);
			}
			if (Forward.IsNearlyZero())
			{
				Forward = ComputeAwayFromBoss(TargetBoss, GetOwner()->GetActorLocation());
			}
			if (Forward.IsNearlyZero())
			{
				Forward = -GetOwner()->GetActorForwardVector().GetSafeNormal2D();
			}
		}
		if (Forward.IsNearlyZero())
		{
			Forward = (GetOwner()->GetActorLocation() - TargetBoss->GetActorLocation()).GetSafeNormal2D();
		}
	}
	if (Forward.IsNearlyZero())
	{
		Forward = TargetBoss->GetActorForwardVector().GetSafeNormal2D();
	}
	if (Forward.IsNearlyZero())
	{
		Forward = FVector::ForwardVector;
	}
	const float EffectiveYaw = (CutStyle.bActive && CutStyle.HeroYawAbs > 0.f)
		? (Shot.Yaw < 0.f ? -CutStyle.HeroYawAbs : CutStyle.HeroYawAbs)
		: Shot.Yaw;
	const FVector BaseShotDirection = FRotator(0.f, EffectiveYaw, 0.f).RotateVector(Forward);
	ShotDirection = BaseShotDirection;

	// 처형·노심 찌르기 컷은 시작 시점에 한 번 벽·결정·보스 날개 가림을 검사해 가리지 않는 가장 가까운 각도를 고른다.
	// 보스가 주인공인 컷(bKeepKnightInFrame 끔)은 나이트 가림을 보지 않고 정한 각도 그대로 잡는다.
	if (CutStyle.bActive && CutStyle.bKeepKnightInFrame && Shot.bAlignToPlayerAxis && GetOwner())
	{
		FVector BossCenter = TargetBoss->GetActorLocation();
		float BossRadius = 0.f;
		float BossHalfHeight = 0.f;
		if (GetBossBody(TargetBoss, BossCenter, BossRadius, BossHalfHeight))
		{
			const FVector PlayerLoc = GetOwner()->GetActorLocation();
			const float FeetZ = GetActorFeetZ(GetOwner());
			const FVector PlayerFeet(PlayerLoc.X, PlayerLoc.Y, FeetZ);
			const FVector PlayerTorso = PlayerFeet + FVector::UpVector * 68.f;
			const FVector PlayerEye = PlayerFeet + FVector::UpVector * 112.f;
			const FVector PlayerHead = PlayerFeet + FVector::UpVector * 165.f;
			const bool bWideEnding = IsWideEndingCut(Label);
			const float BodySweepRadius = bWideEnding ? 32.f : 24.f;
			USkeletalMeshComponent* const BossMesh = TargetBoss->GetMesh();

			FCollisionQueryParams WallParams(SCENE_QUERY_STAT(knightFinalUltimateShotPick), false);
			WallParams.AddIgnoredActor(TargetBoss);
			if (Boss.IsValid() && Boss.Get() != TargetBoss)
			{
				WallParams.AddIgnoredActor(Boss.Get());
			}
			WallParams.AddIgnoredActor(GetOwner());
			WallParams.AddIgnoredActor(ShotCamera);

			const float MirrorOffset = FRotator::NormalizeAxis(-2.f * EffectiveYaw);
			const float CandidateOffsets[] = { 0.f, MirrorOffset, 30.f, -30.f, 60.f, -60.f, 90.f, -90.f, 120.f, -120.f, 150.f, -150.f, 180.f };
			float BestScore = -1e9f;
			float BestOffset = 0.f;
			FVector BestDir = BaseShotDirection;
			const float Samples[] = { 0.f, 0.5f, 0.85f };
			constexpr int32 NumSamples = UE_ARRAY_COUNT(Samples);
			int32 BaseNearMisses = 0;

			for (const float Offset : CandidateOffsets)
			{
				const FVector CandDir = FRotator(0.f, Offset, 0.f).RotateVector(BaseShotDirection);
				float Score = -FMath::Abs(FRotator::NormalizeAxis(Offset)) / 720.f;
				bool bPruned = false;
				for (int32 SampleIdx = 0; SampleIdx < NumSamples; ++SampleIdx)
				{
					const float Eased = Samples[SampleIdx];
					const FVector SampleDir = !FMath::IsNearlyZero(CutStyle.OrbitDegrees)
						? FRotator(0.f, CutStyle.OrbitDegrees * Eased, 0.f).RotateVector(CandDir)
						: CandDir;
					FVector Desired = FVector::ZeroVector;
					FVector SweepOrigin = BossCenter;
					if (CutStyle.bHeroAnchor)
					{
						const float HeroDist = CutStyle.HeroDistance * (1.f - Shot.DriftIn * Eased);
						Desired = PlayerFeet + SampleDir * HeroDist + FVector::UpVector * (CutStyle.HeroHeight + CutStyle.CraneHeight * Eased);
						SweepOrigin = PlayerFeet + FVector::UpVector * 115.f;
					}
					else
					{
						const float DistanceScale = Shot.DistanceScale * (1.f - Shot.DriftIn * Eased);
						Desired = BossCenter + SampleDir * BossRadius * DistanceScale
							+ FVector::UpVector * (BossHalfHeight * Shot.HeightScale + CutStyle.CraneHeight * Eased);
					}

					FHitResult WallHit;
					FVector ClearEye = Desired;
					if (World->SweepSingleByChannel(WallHit, SweepOrigin, Desired, FQuat::Identity, ECC_Camera,
						FCollisionShape::MakeSphere(ShotProbeRadius), WallParams) && !WallHit.bStartPenetrating)
					{
						ClearEye = WallHit.Location;
					}
					const float DesiredDist = FMath::Max(1.f, FVector::Distance(SweepOrigin, Desired));
					const float ClearRatio = FVector::Distance(SweepOrigin, ClearEye) / DesiredDist;
					Score += ClearRatio;
					if (ClearRatio < 0.60f)
					{
						Score -= 0.85f;
					}

					if (BossMesh && BossMesh->IsRegistered())
					{
						// 근접 컷만: 넓은 엔딩 컷(Cut5·Finale)은 멀어도 거대 보스 날개 가까이에 서는 일이 많아, 이 감점으로 옆으로 돌면
						// 쓰러지는 날개가 나이트를 오래 덮는다(흑관 여운).
						FVector EyeClosest = FVector::ZeroVector;
						const float EyeToBody = bWideEnding ? -1.f : BossMesh->GetClosestPointOnCollision(ClearEye, EyeClosest);
						if (EyeToBody >= 0.f && EyeToBody < CameraBodyClearance)
						{
							Score -= CameraBodyPenalty * (1.f - EyeToBody / CameraBodyClearance);
						}
						FHitResult BodyHit;
						// 단락 평가로 앞선 스윕에서 이미 가림이 확정되면 나머지 물리 스윕을 생략한다.
						const bool bBlocked =
							BossMesh->SweepComponent(BodyHit, ClearEye, PlayerTorso, FQuat::Identity, FCollisionShape::MakeSphere(BodySweepRadius), false)
							|| BossMesh->SweepComponent(BodyHit, ClearEye, PlayerEye, FQuat::Identity, FCollisionShape::MakeSphere(BodySweepRadius), false)
							|| BossMesh->SweepComponent(BodyHit, ClearEye, PlayerHead, FQuat::Identity, FCollisionShape::MakeSphere(20.f), false)
							|| IsWingMembraneBetween(BossMesh, ClearEye, PlayerTorso)
							|| IsWingMembraneBetween(BossMesh, ClearEye, PlayerEye);
						if (bBlocked)
						{
							Score -= 1.45f;
						}
						// 바디에 걸리진 않아도 카메라 쪽 시선이 바디를 바짝 스치면 바디 밖 주름·가시가 나이트를 덮기 쉽다.
						// 넓은 엔딩 컷(Cut5·Finale)은 멀리서 거대 보스 옆의 나이트를 담아 거의 모든 각도가 스치므로 뺀다
						// (옆으로 돌면 쓰러지는 날개·결정이 나이트 앞을 오래 덮는다).
						if (!bWideEnding && (IsBossNearHeroView(BossMesh, ClearEye, PlayerTorso, BodySweepRadius)
							|| IsBossNearHeroView(BossMesh, ClearEye, PlayerEye, BodySweepRadius)))
						{
							Score -= ProxyPenalty;
							if (FMath::IsNearlyZero(Offset))
							{
								++BaseNearMisses;
							}
						}
					}

					if (CutStyle.bHeroAnchor)
					{
						const FVector Outward = (ClearEye - PlayerLoc).GetSafeNormal2D();
						if (FVector::DotProduct(Forward, Outward) < -0.75f)
						{
							Score -= 0.30f;
						}
					}

					// 남은 샘플이 모두 만점(+1.0)이어도 현재 BestScore를 넘을 수 없으면 조기 중단한다.
					const float MaxPossible = Score + static_cast<float>(NumSamples - 1 - SampleIdx);
					if (MaxPossible <= BestScore)
					{
						bPruned = true;
						break;
					}
				}
				if (!bPruned && Score > BestScore)
				{
					BestScore = Score;
					BestOffset = Offset;
					BestDir = CandDir;
				}
				// 기본 연출 각도(Offset == 0)가 벽·가림·근접 페널티 없이 완전히 트였으면 나머지 12개 후보 탐색을 생략한다.
				if (FMath::IsNearlyZero(Offset) && BestScore >= static_cast<float>(NumSamples) - 0.05f)
				{
					break;
				}
			}
			ShotDirection = BestDir;
			if (!FMath::IsNearlyZero(BestOffset, 0.5f))
			{
				UE_LOG(LogknightCamera, Log, TEXT("final ultimate camera: %s yaw adjusted %+.0f deg to avoid occlusion (base near-miss %d/%d)"),
					*Label.ToString(), BestOffset, BaseNearMisses, static_cast<int32>(UE_ARRAY_COUNT(Samples)));
			}
		}
	}
	ShotStartTime = World->GetTimeSeconds();
	ShotDuration = FMath::Max(Seconds, 0.01f);
	ShotEndTime = ShotStartTime + Seconds;
	GShotRealStartTimes.Add(this, World->GetRealTimeSeconds());
	PunchReturnSeconds = 0.f;
	FknightHeroShotState& HeroState = GHeroShotStates.Add(this, FknightHeroShotState());
	GHeroUpperBodyViews.Remove(this);
	HeroState.TowardBoss = (CutStyle.bActive && Shot.bAlignToPlayerAxis) ? -Forward : FVector::ZeroVector;
	const bool bSnapCut = !bAlreadyOnOwnCamera || Shot.BlendIn <= 0.01f;
	UpdateShotCamera(0.f, bSnapCut);
	if (!bAlreadyOnOwnCamera)
	{
		// 플레이어 카메라에서 컷 자리로 미끄러지는 길이 보스 몸·날개 막을 뚫거나 나이트 몸을 스치면 블렌드 없이 바로 끊는다
		// (날개를 펼친 채 누운 잔향 반대편으로 넘어가는 첫 처형 컷에서 화면이 보스 몸속을 지나간다).
		float BlendIn = Shot.BlendIn;
		if (BlendIn > 0.f && CutStyle.bActive && GetOwner())
		{
			const FVector From = PC->PlayerCameraManager->GetCameraLocation();
			USkeletalMeshComponent* const PathMesh = TargetBoss->GetMesh();
			FHitResult PathHit;
			const bool bThroughBoss = PathMesh && PathMesh->IsRegistered()
				&& (PathMesh->SweepComponent(PathHit, From, ShotLocation, FQuat::Identity, FCollisionShape::MakeSphere(BlendPathRadius), false)
					|| IsWingMembraneBetween(PathMesh, From, ShotLocation));
			const bool bThroughKnight = FMath::PointDistToSegment(GetOwner()->GetActorLocation(), From, ShotLocation) < BlendPathKnightClearance;
			if (bThroughBoss || bThroughKnight)
			{
				BlendIn = 0.f;
				UE_LOG(LogknightCamera, Log, TEXT("final ultimate camera: %s blend skipped (path through %s)"), *Label.ToString(),
					bThroughBoss ? TEXT("boss") : TEXT("knight"));
			}
		}
		PC->SetViewTargetWithBlend(ShotCamera, BlendIn, VTBlend_EaseInOut, 2.f);
	}
	bViewOnShot = true;
	bShotActive = true;
	SetInputBlocked(Shot.bBlockInput);
	UE_LOG(LogknightCamera, Log, TEXT("final ultimate camera: shot %.1fs (%s)"), Seconds, *ShotLabel.ToString());
	UpdateTickEnabled();
	return true;
}

void UknightFinalUltimateCameraComponent::EndShot(float BlendOut)
{
	if (!bShotActive)
	{
		return;
	}
	bShotActive = false;
	bExternalShot = false;
	if (ShotHeroLight)
	{
		ShotHeroLight->SetVisibility(false);
	}
	GShotRealStartTimes.Remove(this);
	GHeroShotStates.Remove(this);
	GHeroUpperBodyViews.Remove(this);
	if (ShotCamera)
	{
		ShotCamera->Tags.Remove(knightCinematicCamera::GetHeroShotCameraTag());
	}
	ShotBoss.Reset();
	ShotLabel = NAME_None;
	SetInputBlocked(false);
	APlayerController* const PC = GetLocalController();
	if (PC && ShotCamera && bViewOnShot && PC->GetPawn())
	{
		// 시점이 아직 이 컷(또는 이 컷으로 넘어오는 중)일 때만 돌려놓는다. 처치 연출 등이 이미 가져갔으면 그대로 둔다.
		// 넘어오는 중에는 시점이 아직 폰이라, 폰으로 다시 정하면 넘어가던 것이 취소된다.
		const AActor* const ViewTarget = PC->GetViewTarget();
		if (ViewTarget == ShotCamera.Get() || ViewTarget == PC->GetPawn())
		{
			PC->SetViewTargetWithBlend(PC->GetPawn(), BlendOut, VTBlend_EaseInOut, 2.f);
			// 돌아가는 블렌드도 연출의 일부다. 끝날 때까지 HUD는 숨긴 채로 두고 결과 화면도 기다리게 한다(IsShotOnScreen).
			if (const UWorld* const World = GetWorld())
			{
				ShotReturnEndTime = World->GetTimeSeconds() + FMath::Max(BlendOut, 0.f);
			}
		}
	}
	bViewOnShot = false;
	if (!bSession)
	{
		ClearColorGrade();
	}
	UE_LOG(LogknightCamera, Log, TEXT("final ultimate camera: shot end (blend %.2fs)"), BlendOut);
	UpdateTickEnabled();
}

void UknightFinalUltimateCameraComponent::UpdateShotCamera(float DeltaTime, bool bSnap)
{
	FVector Center = FVector::ZeroVector;
	float Radius = 0.f;
	float HalfHeight = 0.f;
	UWorld* const World = GetWorld();
	const AknightMonsterCharacterBase* const TargetBoss = ShotBoss.IsValid() ? ShotBoss.Get() : Boss.Get();
	if (!ShotCamera || !World || !GetBossBody(TargetBoss, Center, Radius, HalfHeight))
	{
		return;
	}
	const FknightCinematicCutStyle Style = ResolveCinematicCutStyle(ShotLabel);
	// 슬로우모션(불릿 타임) 중에도 카메라는 실제 시간으로 유려하게 오빗·줌인되도록 실측 경과 시간을 쓴다.
	const float UnscaledDelta = FMath::Clamp(static_cast<float>(FApp::GetDeltaTime()), 0.001f, 0.05f);
	float Progress = 0.f;
	if (Style.bActive)
	{
		const double* const RealStart = GShotRealStartTimes.Find(this);
		const double RealElapsed = RealStart ? (World->GetRealTimeSeconds() - *RealStart) : (World->GetTimeSeconds() - ShotStartTime);
		// ExecutionComponent가 슬로우모션 여유분(+1.5s / +2.0s)을 더해 넘기므로 실제 컷 길이에 맞춰 진행률을 계산한다.
		// 여운 컷은 여유분 없이 제 길이대로 넘겨받는다.
		const float Padding = ShotLabel == TEXT("CoreStab") ? 2.0f : (ShotLabel.ToString().EndsWith(TEXT("_Finale")) ? 0.f : 1.5f);
		const float EffectiveDuration = FMath::Max(0.55f, ShotDuration - Padding);
		Progress = FMath::Clamp(static_cast<float>(RealElapsed / EffectiveDuration), 0.f, 1.f);
	}
	else if (ShotDuration > 0.f)
	{
		Progress = FMath::Clamp(static_cast<float>((World->GetTimeSeconds() - ShotStartTime) / ShotDuration), 0.f, 1.f);
	}
	const float EasedProgress = FMath::SmoothStep(0.f, 1.f, Progress);
	const FVector CurrentDir = Style.bActive && !FMath::IsNearlyZero(Style.OrbitDegrees)
		? FRotator(0.f, Style.OrbitDegrees * EasedProgress, 0.f).RotateVector(ShotDirection)
		: ShotDirection;
	// 보스 가림 재조준으로 각도를 바꾼 프레임은 보간 없이 바로 끊어 새 자리로 옮긴다.
	bool bSnapNow = bSnap;

	FVector Desired = FVector::ZeroVector;
	FVector SweepOrigin = Center;
	FVector Aim = Center + FVector::UpVector * HalfHeight * Shot.AimHeightScale;
	if (Style.bHeroAnchor && GetOwner())
	{
		// 초근접 히어로 샷: 캡슐 중심이 아닌 발바닥(지면) 기준으로 높이를 계산해 나이트 전신이 화면 중앙에 오도록 잡는다.
		const FVector PlayerLoc = GetOwner()->GetActorLocation();
		const float FeetZ = GetActorFeetZ(GetOwner());
		const FVector RawPlayerFeet(PlayerLoc.X, PlayerLoc.Y, FeetZ);
		FknightHeroShotState& HeroState = GHeroShotStates.FindOrAdd(this);
		if (Style.bSmoothAnchor)
		{
			if (bSnap || !HeroState.bHasSmoothedFeet)
			{
				HeroState.SmoothedFeet = RawPlayerFeet;
				HeroState.bHasSmoothedFeet = true;
			}
			else
			{
				HeroState.SmoothedFeet = FMath::VInterpTo(HeroState.SmoothedFeet, RawPlayerFeet, UnscaledDelta, Style.SmoothAnchorSpeed);
			}
		}
		const FVector PlayerFeet = Style.bSmoothAnchor ? HeroState.SmoothedFeet : RawPlayerFeet;
		const FVector AnchorLoc = Style.bSmoothAnchor ? FVector(PlayerFeet.X, PlayerFeet.Y, PlayerLoc.Z) : PlayerLoc;
		const float HeroDist = Style.HeroDistance * (1.f - Shot.DriftIn * EasedProgress);
		Desired = PlayerFeet + CurrentDir * HeroDist + FVector::UpVector * (Style.HeroHeight + Style.CraneHeight * EasedProgress);
		SweepOrigin = PlayerFeet + FVector::UpVector * 115.f;
		const FVector PlayerAim = PlayerFeet + FVector::UpVector * Style.HeroAimHeight;
		// 바라보는 점은 컷 시작 때 정한 보스 쪽 방향을 쓴다(애니메이션이 나이트를 돌려도 타격 지점이 화면에 남게).
		const FVector PlayerForward = !HeroState.TowardBoss.IsNearlyZero()
			? HeroState.TowardBoss
			: GetOwner()->GetActorForwardVector().GetSafeNormal2D();
		const bool bWideEnding = IsWideEndingCut(ShotLabel);
		const float ClampedBossZ = FMath::Clamp(Center.Z + HalfHeight * Shot.AimHeightScale,
			FeetZ + 95.f, FeetZ + (bWideEnding ? 250.f : 195.f));
		// 근접 액션 컷(1~4·찌르기)은 보스 바운드 중심이 옆으로 치우쳐도 나이트와 검격 타격 지점이 화면 중앙에 머물게 맞춘다.
		const FVector FocusTarget = bWideEnding
			? FVector(Center.X, Center.Y, ClampedBossZ)
			: FVector(AnchorLoc.X + PlayerForward.X * 190.f, AnchorLoc.Y + PlayerForward.Y * 190.f, ClampedBossZ);
		Aim = FMath::Lerp(PlayerAim, FocusTarget, Style.HeroBossAimBias);
		// 보스 부위 조준: 지정한 뼈·소켓을 매 프레임 따라 바라봐, 고개를 젖혀 불을 뿜거나 무너지는 보스를 카메라가 틸트로 쫓는다.
		if (!Style.AimBossBone.IsNone() && Style.AimBossBoneWeight > 0.f)
		{
			const USkeletalMeshComponent* const AimMesh = TargetBoss->GetMesh();
			if (AimMesh && AimMesh->DoesSocketExist(Style.AimBossBone))
			{
				Aim = FMath::Lerp(Aim, AimMesh->GetSocketLocation(Style.AimBossBone), FMath::Clamp(Style.AimBossBoneWeight, 0.f, 1.f));
			}
		}

		// 보스 몸 가림 회피(크레인 → 재조준). 막힌 순간에는 보간하지 않고 바로 끊어 옮겨 카메라가 보스 몸을 뚫고 지나가지 않게 한다.
		// 보스가 주인공인 컷(bKeepKnightInFrame 끔)은 나이트가 화면 밖에 있어도 되므로 나이트 기준 가림 회피를 하지 않는다.
		if (Style.bActive && Style.bKeepKnightInFrame)
		{
			USkeletalMeshComponent* const BossMesh = TargetBoss->GetMesh();
			const FVector HeroUp = FVector::UpVector * (Style.HeroHeight + Style.CraneHeight * EasedProgress);
			const double RealNow = World->GetRealTimeSeconds();
			const bool bCanCut = bSnap || RealNow - HeroState.LastHeroCutTime >= HeroCutCooldown;
			const bool bUpperBody = GHeroUpperBodyViews.Contains(this);

			// 지금 자리(목표 위치와 보간 중인 실제 카메라 위치)에서 막혔는지, 그리고 막히지 않는 가장 낮은 높이(없으면 -1)를 구한다.
			// 가림 판정은 부드럽게 지연된 앵커가 아니라 나이트의 실제 발 위치(RawPlayerFeet)를 기준으로 한다.
			// Lift가 0이면 Desired 검사를 한 번만 수행해 매 프레임 중복 물리 스윕을 피한다.
			const bool bZeroLift = FMath::IsNearlyZero(HeroState.Lift);
			const bool bBlockedDesiredBase = IsBossBlockingHeroView(BossMesh, Desired, RawPlayerFeet, OcclusionViewRadius, bUpperBody);
			const bool bBlockedDesiredLifted = bZeroLift
				? bBlockedDesiredBase
				: IsBossBlockingHeroView(BossMesh, Desired + FVector::UpVector * HeroState.Lift, RawPlayerFeet, OcclusionViewRadius, bUpperBody);
			const bool bBlockedNow = bBlockedDesiredLifted
				|| (!bSnap && IsBossBlockingHeroView(BossMesh, ShotLocation, RawPlayerFeet, OcclusionViewRadius, bUpperBody));
			float LowestClearLift = -1.f;
			if (!bBlockedDesiredBase)
			{
				LowestClearLift = 0.f;
			}
			else
			{
				for (const float Step : OcclusionLiftSteps)
				{
					if (!IsBossBlockingHeroView(BossMesh, Desired + FVector::UpVector * Step, RawPlayerFeet, OcclusionViewRadius, bUpperBody))
					{
						LowestClearLift = Step;
						break;
					}
				}
			}

			if (bBlockedNow && bCanCut && LowestClearLift >= 0.f)
			{
				// 1) 크레인: 여유 반경까지 트인 가장 낮은 높이로 끊어 올린다(없으면 겨우 트인 높이).
				float CutLift = LowestClearLift;
				if (LowestClearLift > 0.f || IsBossBlockingHeroView(BossMesh, Desired, RawPlayerFeet, ClearanceRadius, bUpperBody))
				{
					for (const float Step : OcclusionLiftSteps)
					{
						if (Step >= LowestClearLift
							&& !IsBossBlockingHeroView(BossMesh, Desired + FVector::UpVector * Step, RawPlayerFeet, ClearanceRadius, bUpperBody))
						{
							CutLift = Step;
							break;
						}
					}
				}
				HeroState.Lift = CutLift;
				HeroState.LastHeroCutTime = RealNow;
				bSnapNow = true;
				if (!HeroState.bLoggedLift)
				{
					HeroState.bLoggedLift = true;
					UE_LOG(LogknightCamera, Log, TEXT("final ultimate camera: %s boss occlusion lift %.0fcm"), *ShotLabel.ToString(), CutLift);
				}
			}
			else if (bBlockedNow && bCanCut && (bSnap || (!bWideEnding && !Style.bSmoothAnchor)))
			{
				// 2) 재조준: 어떤 높이로도 안 되면 나이트 둘레의 가까운 각도부터 찾는다. 벽에 막혀 너무 가까워지는 자리는 버린다.
				// 넓은 엔딩 컷(Cut5·Finale)은 컷 첫 프레임에만 재조준한다. 도중에 옆으로 돌면 나이트가 화면 끝으로 밀려
				// 남은 여운 내내 구도가 무너지므로, 쓰러지는 날개가 잠깐 앞을 쓸고 지나가는 쪽(전경 와이프)이 낫다.
				HeroState.LastHeroCutTime = RealNow;
				FCollisionQueryParams ReaimParams(SCENE_QUERY_STAT(knightFinalUltimateShotReaim), false);
				ReaimParams.AddIgnoredActor(TargetBoss);
				ReaimParams.AddIgnoredActor(GetOwner());
				ReaimParams.AddIgnoredActor(ShotCamera);
				bool bFound = false;
				// 먼저 여유 반경까지 트인 자리를 찾고, 없으면 겨우 트인 자리라도 고른다.
				// 둘 다 없으면 높은 크레인(ReaimHighLifts)에서 내려다보는 자리를 찾는다(날개를 펼친 채 누운 잔향처럼
				// 보스 몸이 나이트를 감싼 경우). 그래도 없으면 나이트 상체만 트인 자리를 찾고(꼬리·뒷다리가 발치를 감싼 경우)
				// 그 컷 동안은 상체 기준으로만 가림을 본다. 그래도 없을 때만 뒤 단계에서 가린 지점 앞으로 당긴다.
				struct FReaimPass
				{
					float PickRadius;
					TArrayView<const float> Lifts;
					bool bUpperBodyOnly;
				};
				const FReaimPass ReaimPasses[] = {
					{ ClearanceRadius, MakeArrayView(ReaimLifts), bUpperBody },
					{ OcclusionViewRadius, MakeArrayView(ReaimLifts), bUpperBody },
					{ OcclusionViewRadius, MakeArrayView(ReaimHighLifts), bUpperBody },
					{ OcclusionViewRadius, MakeArrayView(ReaimLifts), true },
					{ OcclusionViewRadius, MakeArrayView(ReaimHighLifts), true } };
				for (const FReaimPass& Pass : ReaimPasses)
				{
					const float PickRadius = Pass.PickRadius;
					for (const float Offset : ReaimYawOffsets)
					{
						const FVector CandBase = FRotator(0.f, Offset, 0.f).RotateVector(ShotDirection);
						const FVector CandDir = !FMath::IsNearlyZero(Style.OrbitDegrees)
							? FRotator(0.f, Style.OrbitDegrees * EasedProgress, 0.f).RotateVector(CandBase)
							: CandBase;
						const FVector CandEye = PlayerFeet + CandDir * HeroDist + HeroUp;
						for (const float Lift : Pass.Lifts)
						{
							const FVector LiftedEye = CandEye + FVector::UpVector * Lift;
							if (IsBossBlockingHeroView(BossMesh, LiftedEye, RawPlayerFeet, PickRadius, Pass.bUpperBodyOnly))
							{
								continue;
							}
							FHitResult WallHit;
							const float CandDist = FMath::Max(1.f, FVector::Distance(SweepOrigin, LiftedEye));
							if (World->SweepSingleByChannel(WallHit, SweepOrigin, LiftedEye, FQuat::Identity, ECC_Camera,
								FCollisionShape::MakeSphere(ShotProbeRadius), ReaimParams) && WallHit.Distance < CandDist * 0.6f)
							{
								continue;
							}
							ShotDirection = CandBase;
							Desired = CandEye;
							HeroState.Lift = Lift;
							bSnapNow = true;
							bFound = true;
							if (Pass.bUpperBodyOnly)
							{
								GHeroUpperBodyViews.Add(this);
							}
							UE_LOG(LogknightCamera, Log, TEXT("final ultimate camera: %s boss occlusion re-aim %+.0f deg (lift %.0fcm, clearance %.0fcm%s)"),
								*ShotLabel.ToString(), Offset, Lift, PickRadius, Pass.bUpperBodyOnly ? TEXT(", upper body") : TEXT(""));
							break;
						}
						if (bFound)
						{
							break;
						}
					}
					if (bFound)
					{
						break;
					}
				}
			}
			else
			{
				// 막히지 않았으면(또는 막 끊은 직후) 가장 낮은 안전 높이로 부드럽게 맞춘다. 내려올 때는 천천히 내려온다.
				const float TargetLift = FMath::Max(LowestClearLift, 0.f);
				HeroState.Lift = FMath::FInterpTo(HeroState.Lift, TargetLift, UnscaledDelta,
					TargetLift > HeroState.Lift ? LiftRiseSpeed : LiftFallSpeed);
			}
			Desired += FVector::UpVector * HeroState.Lift;
		}
	}
	else
	{
		const float DistanceScale = Shot.DistanceScale * (1.f - Shot.DriftIn * EasedProgress);
		Desired = Center + CurrentDir * Radius * DistanceScale + FVector::UpVector * (HalfHeight * Shot.HeightScale + Style.CraneHeight * EasedProgress);
		if (Shot.AimPlayerWeight > 0.f && GetOwner())
		{
			const FVector PlayerAim = GetOwner()->GetActorLocation() + FVector::UpVector * 45.f;
			Aim = FMath::Lerp(Aim, PlayerAim, FMath::Clamp(Shot.AimPlayerWeight, 0.f, 1.f));
		}
	}

	// 벽·바닥·천장에 묻히지 않게 기준점에서 쓸어 보고, 막히면 그 앞에 둔다.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightFinalUltimateShot), false);
	Params.AddIgnoredActor(TargetBoss);
	if (Boss.IsValid() && Boss.Get() != TargetBoss)
	{
		Params.AddIgnoredActor(Boss.Get());
	}
	Params.AddIgnoredActor(GetOwner());
	Params.AddIgnoredActor(ShotCamera);
	FHitResult Hit;
	if (World->SweepSingleByChannel(Hit, SweepOrigin, Desired, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(ShotProbeRadius), Params)
		&& !Hit.bStartPenetrating)
	{
		Desired = Hit.Location;
	}
	// 잔향 수면이나 바닥 아래로 연출 카메라가 침투하지 않도록 안전 하한을 유지한다.
	const TArray<const AActor*> IgnoredForFloor = { TargetBoss, Boss.Get(), GetOwner(), ShotCamera.Get() };
	Desired = knightCinematicCamera::ClampToSafeSpace(World, SweepOrigin, Desired, IgnoredForFloor, 65.f, 38.f);
	if (bSnapNow)
	{
		ShotLocation = Desired;
	}
	else if (Shot.FollowTime > 0.f)
	{
		const float InterpDt = Style.bActive ? UnscaledDelta : DeltaTime;
		ShotLocation = FMath::VInterpTo(ShotLocation, Desired, InterpDt, 3.f / Shot.FollowTime);
		ShotLocation = knightCinematicCamera::ClampToSafeSpace(World, SweepOrigin, ShotLocation, IgnoredForFloor, 65.f, 38.f);
	}
	// 보스 몸 가림 회피 마지막 단계: 보간 중인 실제 카메라 자리만 막혔으면(빠르게 쓰러지는 날개 등) 트인 목표 자리로 바로 옮긴다.
	// 목표 자리까지 막혔을 때만 스프링 암처럼 가린 지점 앞으로 당기되, 망토에 달라붙는 초근접(MinPullDistance 미만)은 하지 않는다.
	// 그 경우 이번 프레임은 그대로 두고, 다음 프레임 크레인·재조준 단계가 실제 자리의 가림을 보고 컷을 바꾼다.
	// 넓은 엔딩 컷은 날개가 앞을 쓸고 지나가게 두고, 카메라가 보스 몸 안에 들어갔을 때만 당긴다.
	if (Style.bActive && Style.bHeroAnchor && GetOwner())
	{
		USkeletalMeshComponent* const BossMesh = TargetBoss->GetMesh();
		const FVector OwnerLoc = GetOwner()->GetActorLocation();
		const FVector OwnerFeet(OwnerLoc.X, OwnerLoc.Y, GetActorFeetZ(GetOwner()));
		const bool bUpperBodyView = GHeroUpperBodyViews.Contains(this);
		// 보스가 주인공인 컷(bKeepKnightInFrame 끔)은 나이트 가림은 보지 않고, 카메라가 보스 몸 안에 들어간 경우만 빼낸다.
		const auto IsBadEye = [&](const FVector& Eye)
		{
			return Style.bKeepKnightInFrame
				? IsBossBlockingHeroView(BossMesh, Eye, OwnerFeet, OcclusionViewRadius, bUpperBodyView)
				: (BossMesh && BossMesh->IsRegistered()
					&& BossMesh->OverlapComponent(Eye, FQuat::Identity, FCollisionShape::MakeSphere(OcclusionViewRadius)));
		};
		if (IsBadEye(ShotLocation))
		{
			FknightHeroShotState& HeroState = GHeroShotStates.FindOrAdd(this);
			// 카메라가 보스 몸 안에 들어가 화면이 검게 덮이는 경우는 거리와 상관없이 반드시 빼낸다.
			const bool bInsideBoss = BossMesh->OverlapComponent(ShotLocation, FQuat::Identity, FCollisionShape::MakeSphere(OcclusionViewRadius));
			if (!IsBadEye(Desired))
			{
				ShotLocation = Desired;
			}
			else if (bInsideBoss || !IsWideEndingCut(ShotLabel))
			{
				const FVector PullDir = (ShotLocation - SweepOrigin).GetSafeNormal();
				const FVector PullStart = SweepOrigin + PullDir * 40.f;
				FHitResult BodyHit;
				if (BossMesh->SweepComponent(BodyHit, PullStart, ShotLocation, FQuat::Identity, FCollisionShape::MakeSphere(OcclusionViewRadius), false)
					&& !BodyHit.bStartPenetrating
					&& (bInsideBoss || FVector::Distance(SweepOrigin, BodyHit.Location) >= MinPullDistance))
				{
					ShotLocation = BodyHit.Location;
					if (!HeroState.bLoggedPull)
					{
						HeroState.bLoggedPull = true;
						UE_LOG(LogknightCamera, Log, TEXT("final ultimate camera: %s boss occlusion pull-in to %.0fcm"), *ShotLabel.ToString(),
							FVector::Distance(SweepOrigin, ShotLocation));
					}
				}
			}
		}
	}

	const float DynamicFov = Style.bActive ? FMath::Clamp(Shot.FieldOfView + Style.FovDelta * EasedProgress, 28.f, 100.f) : Shot.FieldOfView;
	if (Style.bActive && Style.bHeroAnchor && Style.bKeepKnightInFrame && GetOwner())
	{
		// 나이트가 화면 가장자리 밖으로 밀리지 않게 수평 각도 차를 화면 반폭의 HeroFrameKeep 안으로 묶는다(보스가 주인공인 컷은 제외).
		const FVector OwnerLoc = GetOwner()->GetActorLocation();
		const FVector KnightCenter(OwnerLoc.X, OwnerLoc.Y, GetActorFeetZ(GetOwner()) + 100.f);
		const FVector ToAim = Aim - ShotLocation;
		const float DeltaYaw = FMath::FindDeltaAngleDegrees(ToAim.Rotation().Yaw, (KnightCenter - ShotLocation).Rotation().Yaw);
		const float MaxYaw = DynamicFov * 0.5f * HeroFrameKeep;
		if (FMath::Abs(DeltaYaw) > MaxYaw)
		{
			const float Correction = DeltaYaw - FMath::Sign(DeltaYaw) * MaxYaw;
			Aim = ShotLocation + FRotator(0.f, Correction, 0.f).RotateVector(ToAim);
			FknightHeroShotState& HeroState = GHeroShotStates.FindOrAdd(this);
			if (!HeroState.bLoggedFrameKeep)
			{
				HeroState.bLoggedFrameKeep = true;
				UE_LOG(LogknightCamera, Log, TEXT("final ultimate camera: %s keep knight in frame (aim turned %+.0f deg)"),
					*ShotLabel.ToString(), Correction);
			}
		}
	}

	FRotator CamRot = (Aim - ShotLocation).Rotation();
	UCineCameraComponent* const CineComp = ShotCamera->GetCineCameraComponent();
	if (Style.bActive)
	{
		CamRot.Roll = FMath::Lerp(Style.RollStart, Style.RollEnd, EasedProgress);
		knightCinematicCamera::SetCinematicFOV(CineComp, DynamicFov);
	}
	else
	{
		knightCinematicCamera::SetCinematicFOV(CineComp, Shot.FieldOfView);
	}
	FVector EyeLocation = ShotLocation;
	if (PunchReturnSeconds > 0.f)
	{
		// 타격 순간의 파고들기. 따라가는 카메라 자리(ShotLocation)는 건드리지 않고 화면에 내보내는 자리에만 더한다.
		const float PunchTime = static_cast<float>(FPlatformTime::Seconds() - PunchStartRealTime);
		const float ReturnAlpha = (PunchTime - PunchHoldSeconds) / PunchReturnSeconds;
		if (ReturnAlpha >= 1.f)
		{
			PunchReturnSeconds = 0.f;
		}
		else
		{
			// 멈춤 동안은 끝까지 파고든 채 버티고, 풀리면 원래 자리를 지나 살짝 물러났다가 제자리로 돌아온다.
			constexpr float ReboundCycles = 0.75f;
			const float Amount = ReturnAlpha <= 0.f ? 1.f : FMath::Square(1.f - ReturnAlpha) * FMath::Cos(2.f * UE_PI * ReboundCycles * ReturnAlpha);
			// 조준점을 지나치지 않게 남은 거리의 1/3까지만 다가간다.
			const float MaxPush = FVector::Distance(Aim, ShotLocation) / 3.f;
			EyeLocation += CamRot.Vector() * FMath::Min(PunchDistance * Amount, MaxPush);
			CamRot.Roll += PunchRoll * Amount;
			const float BaseFov = Style.bActive ? DynamicFov : Shot.FieldOfView;
			knightCinematicCamera::SetCinematicFOV(CineComp, FMath::Clamp(BaseFov - PunchFovDelta * Amount, 20.f, 110.f));
		}
	}
	ShotCamera->SetActorLocationAndRotation(EyeLocation, CamRot);
	knightCinematicCamera::UpdateManualFocus(CineComp, EyeLocation, Aim);
}

void UknightFinalUltimateCameraComponent::PunchShot(float Distance, float FovDelta, float Roll, float HoldSeconds, float ReturnSeconds)
{
	if (!bShotActive || ReturnSeconds <= 0.f)
	{
		return;
	}
	PunchStartRealTime = FPlatformTime::Seconds();
	PunchDistance = Distance;
	PunchFovDelta = FovDelta;
	PunchRoll = Roll;
	PunchHoldSeconds = FMath::Max(HoldSeconds, 0.f);
	PunchReturnSeconds = ReturnSeconds;
}

void UknightFinalUltimateCameraComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	if (bSession)
	{
		const AknightRaidGameState* const Raid = World->GetGameState<AknightRaidGameState>();
		const EknightRaidPhase RaidPhase = Raid ? Raid->GetRaidPhase() : EknightRaidPhase::None;
		if (!Boss.IsValid() || Boss->IsDead())
		{
			EndSession(ReleaseBlendTime, TEXT("boss gone"));
		}
		else if (RaidPhase == EknightRaidPhase::Failed || RaidPhase == EknightRaidPhase::Returning)
		{
			EndSession(ReleaseBlendTime, TEXT("raid ended"));
		}
		else if (bFraming)
		{
			// 보스가 움직이므로 끌림 초점을 매 프레임 갱신한다. 구도 값은 같아서 카메라 쪽 스프링이 그대로 이어진다.
			PushFraming();
		}
	}
	if (bShotActive)
	{
		if (!ShotBoss.IsValid())
		{
			EndShot(Shot.BlendOut);
		}
		else
		{
			UpdateShotCamera(DeltaTime, false);
			if (World->GetTimeSeconds() >= ShotEndTime)
			{
				if (bIntroPending) FinishIntro();
				else EndShot(Shot.BlendOut);
			}
		}
	}
	else if (bIntroPending)
	{
		TryStartIntro();
	}
	DrawDebug();
	UpdateTickEnabled();
}

bool UknightFinalUltimateCameraComponent::GetBossBody(FVector& OutCenter, float& OutRadius, float& OutHalfHeight) const
{
	return GetBossBody(Boss.Get(), OutCenter, OutRadius, OutHalfHeight);
}

bool UknightFinalUltimateCameraComponent::GetBossBody(const AknightMonsterCharacterBase* Monster, FVector& OutCenter, float& OutRadius,
	float& OutHalfHeight) const
{
	if (!Monster)
	{
		return false;
	}
	const USkeletalMeshComponent* const Mesh = Monster->GetMesh();
	if (Mesh && Mesh->IsRegistered())
	{
		const FBoxSphereBounds Bounds = GetSafeBossBounds(*Mesh);
		OutCenter = Bounds.Origin;
		OutHalfHeight = Bounds.BoxExtent.Z;
	}
	else
	{
		OutCenter = Monster->GetActorLocation();
		OutHalfHeight = Monster->GetSimpleCollisionHalfHeight();
	}
	OutRadius = FMath::Max(100.f, Monster->GetTargetRadius());
	OutHalfHeight = FMath::Max(50.f, OutHalfHeight);
	return true;
}

APlayerController* UknightFinalUltimateCameraComponent::GetLocalController() const
{
	const APawn* const Pawn = Cast<APawn>(GetOwner());
	APlayerController* const PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	return PC && PC->IsLocalController() ? PC : nullptr;
}

UknightCameraComponent* UknightFinalUltimateCameraComponent::GetCamera() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<UknightCameraComponent>() : nullptr;
}

void UknightFinalUltimateCameraComponent::SetInputBlocked(bool bBlocked)
{
	if (bInputBlocked == bBlocked)
	{
		return;
	}
	bInputBlocked = bBlocked;
	if (auto* ASC = GetOwner()->FindComponentByClass<UknightAbilitySystemComponent>())
	{
		if (bBlocked)
		{
			ASC->ClearAbilityInput();
			ASC->AddLooseGameplayTag(knightGameplayTags::State_InputBlocked);
		}
		else
		{
			ASC->RemoveLooseGameplayTag(knightGameplayTags::State_InputBlocked);
		}
	}
	if (APlayerController* const PC = GetLocalController())
	{
		PC->SetIgnoreMoveInput(bBlocked);
		PC->SetIgnoreLookInput(bBlocked);
	}
}

void UknightFinalUltimateCameraComponent::UpdateTickEnabled()
{
	const bool bNeedTick = bSession || bShotActive;
	if (IsComponentTickEnabled() != bNeedTick)
	{
		SetComponentTickEnabled(bNeedTick);
	}
}

void UknightFinalUltimateCameraComponent::DrawDebug() const
{
#if !UE_BUILD_SHIPPING
	if (CVarDebugFinalUltimateCamera.GetValueOnGameThread() == 0 || !GEngine || !GetWorld())
	{
		return;
	}
	const float ShotLeft = bShotActive ? FMath::Max(0.f, static_cast<float>(ShotEndTime - GetWorld()->GetTimeSeconds())) : 0.f;
	const AknightMonsterCharacterBase* const DebugBoss = ShotBoss.IsValid() ? ShotBoss.Get() : Boss.Get();
	const FName DebugStage = bExternalShot && !ShotLabel.IsNone() ? ShotLabel : BeatName;
	GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()) + 9580, 0.f, FColor::Orange, FString::Printf(
		TEXT("FinalUltimateCamera %s [%s] stage %s | arm +%.0f fov +%.1f pitch +%.1f pull %.2f%s | shot %s %.1fs"),
		*GetNameSafe(DebugBoss), *ProfileName.ToString(), *DebugStage.ToString(), Beat.ExtraArmLength, Beat.ExtraFOV, Beat.ExtraPitch,
		Beat.BossPull, bFraming ? TEXT("") : TEXT(" (released)"), bShotActive ? TEXT("on") : TEXT("off"), ShotLeft));
#endif
}
