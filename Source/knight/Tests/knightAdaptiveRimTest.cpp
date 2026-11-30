#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "Character/knightStatusFeedbackComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Engine.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "Misc/ScopeExit.h"
#include "System/knightGameplayTags.h"
#include "knightCharacter.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKnightAdaptiveRimTest, "Knight.Character.AdaptiveRim",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKnightAdaptiveRimTest::RunTest(const FString& Parameters)
{
	UWorld* const World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Isolated adaptive rim world"), World))
	{
		return false;
	}
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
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

	ADirectionalLight* const Sun = World->SpawnActor<ADirectionalLight>(FVector(0.f, 0.f, 500.f), FRotator(-55.f, 0.f, 0.f), Spawn);
	ASkyLight* const Sky = World->SpawnActor<ASkyLight>(FVector(0.f, 0.f, 500.f), FRotator::ZeroRotator, Spawn);
	AknightCharacter* const Knight = World->SpawnActor<AknightCharacter>(KnightClass, FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
	if (!TestNotNull(TEXT("DirectionalLight"), Sun) || !TestNotNull(TEXT("SkyLight"), Sky) || !TestNotNull(TEXT("Knight"), Knight))
	{
		return false;
	}

	UDirectionalLightComponent* const SunComp = Cast<UDirectionalLightComponent>(Sun->GetLightComponent());
	USkyLightComponent* const SkyComp = Sky->GetLightComponent();
	UknightStatusFeedbackComponent* const Feedback = Knight->FindComponentByClass<UknightStatusFeedbackComponent>();
	UknightAbilitySystemComponent* const ASC = Cast<UknightAbilitySystemComponent>(Knight->GetAbilitySystemComponent());
	if (!TestNotNull(TEXT("Sun component"), SunComp) || !TestNotNull(TEXT("Sky component"), SkyComp)
		|| !TestNotNull(TEXT("StatusFeedback component"), Feedback) || !TestNotNull(TEXT("Knight ASC"), ASC))
	{
		return false;
	}

	// 1) 밝은 야외(주간 직사광 + 스카이라이트): 기본 림은 은은한 하한을 유지하고 예외 망토 림은 끈다.
	SunComp->SetIntensity(8.f);
	SunComp->SetLightColor(FLinearColor::White);
	SkyComp->SetIntensity(1.2f);
	SkyComp->SetLightColor(FLinearColor::White);

	ASC->InitAbilityActorInfo(Knight, Knight);
	ASC->bSuppressGameplayCues = true;
	if (!Knight->HasActorBegunPlay())
	{
		Knight->DispatchBeginPlay();
	}

	auto StepFeedback = [&](int32 Steps, float DeltaTime)
	{
		for (int32 Index = 0; Index < Steps; ++Index)
		{
			Feedback->TickComponent(DeltaTime, LEVELTICK_All, nullptr);
		}
	};

	StepFeedback(10, 0.1f);
	const float BrightDarkness = Feedback->GetAmbientDarkness();
	const float BrightIntensity = Feedback->GetEffectiveBaseRimIntensity();
	const float BrightExcludedIntensity = Feedback->GetEffectiveExcludedRimIntensity();
	TestTrue(TEXT("Bright outdoor world produces low ambient darkness (< 0.15)"), BrightDarkness < 0.15f);
	TestTrue(TEXT("Bright outdoor world keeps base rim subtle (<= 0.08)"), BrightIntensity <= 0.08f);
	TestTrue(TEXT("Bright outdoor world keeps excluded cloak rim off (<= 0.01)"), BrightExcludedIntensity <= 0.01f);

	// 2) 개방된 야간·안개 맵(잔향 호수 등, 천장 없음): 상한(<= 0.36)으로 과광택을 막고 예외 망토 오버레이는 끈다.
	SunComp->SetIntensity(0.2f);
	SkyComp->SetIntensity(0.15f);
	StepFeedback(25, 0.1f);
	const float OpenNightDarkness = Feedback->GetAmbientDarkness();
	const float OpenNightIntensity = Feedback->GetEffectiveBaseRimIntensity();
	const float OpenNightExcludedIntensity = Feedback->GetEffectiveExcludedRimIntensity();
	TestTrue(TEXT("Open-sky dim map caps ambient darkness (<= 0.36)"), OpenNightDarkness > 0.2f && OpenNightDarkness <= 0.36f);
	TestTrue(TEXT("Open-sky dim map keeps rim non-glossy (<= 0.075)"), OpenNightIntensity > BrightIntensity && OpenNightIntensity <= 0.075f);
	TestTrue(TEXT("Open-sky dim map keeps excluded cloak overlay off (<= 0.001)"), OpenNightExcludedIntensity <= 0.001f);
	if (USkeletalMeshComponent* const Mesh = Knight->GetMesh())
	{
		TestTrue(TEXT("Base rim yields overlay priority via CanTakeOverlay"), UknightStatusFeedbackComponent::CanTakeOverlay(Mesh));
	}

	// 3) 보스 암전(State.LockOn.Blocked) 및 밀폐 어둠: 무광 위주 은은한 보강(0.075~0.11)과 예외 망토 미세 리프트(<= 0.02)를 적용한다.
	SunComp->SetIntensity(8.f);
	SkyComp->SetIntensity(1.2f);
	ASC->AddLooseGameplayTag(knightGameplayTags::State_LockOn_Blocked);
	StepFeedback(25, 0.1f);
	const float BlackoutIntensity = Feedback->GetEffectiveBaseRimIntensity();
	const float BlackoutExcludedIntensity = Feedback->GetEffectiveExcludedRimIntensity();
	TestTrue(TEXT("Boss darkness blackout forces maximum ambient darkness (>= 0.95)"), Feedback->GetAmbientDarkness() >= 0.95f);
	TestTrue(TEXT("Enclosed/blackout rim stays subtle and non-glossy (0.075..0.11)"), BlackoutIntensity >= 0.075f && BlackoutIntensity <= 0.11f);
	TestTrue(TEXT("Enclosed/blackout cloak lift stays matte and tiny (0.008..0.02)"), BlackoutExcludedIntensity >= 0.008f && BlackoutExcludedIntensity <= 0.02f);
	ASC->RemoveLooseGameplayTag(knightGameplayTags::State_LockOn_Blocked);

	// 4) 슈퍼아머 활성화 시 기본 림 겹치기를 비켜 주고, 해제 시 다시 복원한다.
	if (USkeletalMeshComponent* const Mesh = Knight->GetMesh())
	{
		ASC->AddLooseGameplayTag(knightGameplayTags::State_SuperArmor);
		TestNull(TEXT("SuperArmor clears base rim overlay"), Mesh->GetOverlayMaterial());
		ASC->RemoveLooseGameplayTag(knightGameplayTags::State_SuperArmor);
		StepFeedback(4, 0.1f);
		TestNotNull(TEXT("Removing SuperArmor restores base rim overlay"), Mesh->GetOverlayMaterial());
	}

	return true;
}
#endif
