// 잔향 분노 3연발 소닉 전용 약경직 단축 및 타 공격 무영향 자동화 테스트
//
// 실행 방법:
//   Automation RunTests Knight.Monster.Janhyang.EnragedSonicShortFlinch

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterProjectileAttack.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "AIController.h"
#include "BrainComponent.h"
#include "Combat/knightCombatLibrary.h"
#include "Combat/knightHitReactionComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/ScopeExit.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "System/knightGameplayTags.h"
#include "knightCharacter.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightJanhyangEnragedSonicShortFlinchTest, "Knight.Monster.Janhyang.EnragedSonicShortFlinch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightJanhyangEnragedSonicShortFlinchTest::RunTest(const FString& Parameters)
{
	UClass* const SonicClass = LoadClass<UknightGameplayAbility_MonsterProjectileAttack>(
		nullptr, TEXT("/Game/Knight/Creatures/Janhyang/Abilities/GA_Janhyang_Sonic.GA_Janhyang_Sonic_C"));
	UClass* const BreathTripleClass = LoadClass<UknightGameplayAbility_MonsterProjectileAttack>(
		nullptr, TEXT("/Game/Knight/Creatures/Heukgwan/Abilities/GA_Heukgwan_BreathTriple.GA_Heukgwan_BreathTriple_C"));
	UClass* const KnightClass = LoadClass<AknightCharacter>(
		nullptr, TEXT("/Game/Knight/Blueprints/Character/BP_Knight.BP_Knight_C"));
	UClass* const JanhyangClass = LoadClass<AknightMonsterCharacterBase>(
		nullptr, TEXT("/Game/Knight/Creatures/Janhyang/BP_Janhyang.BP_Janhyang_C"));

	if (!TestNotNull(TEXT("GA_Janhyang_Sonic 로드"), SonicClass)
		|| !TestNotNull(TEXT("GA_Heukgwan_BreathTriple 로드"), BreathTripleClass)
		|| !TestNotNull(TEXT("BP_Knight 로드"), KnightClass)
		|| !TestNotNull(TEXT("BP_Janhyang 로드"), JanhyangClass))
	{
		return false;
	}

	// 1. CDO 설정 및 분노/비분노 HitParams 분기 확인
	const UknightGameplayAbility_MonsterProjectileAttack* const SonicCDO =
		GetDefault<UknightGameplayAbility_MonsterProjectileAttack>(SonicClass);
	const UknightGameplayAbility_MonsterProjectileAttack* const BreathCDO =
		GetDefault<UknightGameplayAbility_MonsterProjectileAttack>(BreathTripleClass);

	TestEqual(TEXT("GA_Janhyang_Sonic EnragedMaxFlinchDuration == 0.32초"), SonicCDO->GetEnragedMaxFlinchDuration(), 0.32f, 0.001f);
	TestEqual(TEXT("GA_Janhyang_Sonic ShotInterval == 0.60초"), SonicCDO->GetShotInterval(), 0.60f, 0.001f);
	TestTrue(TEXT("약경직 상한(0.32초)이 재가드 감소 창(0.30초) 초과 및 발사 간격(0.60초) 미만"),
		SonicCDO->GetEnragedMaxFlinchDuration() > 0.30f && SonicCDO->GetEnragedMaxFlinchDuration() < SonicCDO->GetShotInterval());

	const FknightMeleeHitParams EnragedParams = SonicCDO->ResolveShotHitParams(true);
	const FknightMeleeHitParams NormalParams = SonicCDO->ResolveShotHitParams(false);
	TestEqual(TEXT("분노 Sonic 타격 MaxFlinchDuration == 0.32초"), EnragedParams.MaxFlinchDuration, 0.32f, 0.001f);
	TestEqual(TEXT("비분노 Sonic 타격 MaxFlinchDuration == 0.0초(기본 경직 유지)"), NormalParams.MaxFlinchDuration, 0.f, 0.001f);

	// 타 몬스터 투사체(흑관 3연 브레스) 무영향 검증
	TestEqual(TEXT("타 몬스터 EnragedMaxFlinchDuration == 0.0초"), BreathCDO->GetEnragedMaxFlinchDuration(), 0.f, 0.001f);
	TestEqual(TEXT("타 몬스터 분노 타격 MaxFlinchDuration == 0.0초"), BreathCDO->ResolveShotHitParams(true).MaxFlinchDuration, 0.f, 0.001f);

	// 2. 런타임 피격 경로에서 SetByCaller.MaxFlinchDuration -> HitReactionComponent 전달 검증
	UWorld* const World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("테스트 월드 생성"), World))
	{
		return false;
	}
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);

	APlayerController* PC = nullptr;
	ON_SCOPE_EXIT
	{
		if (PC)
		{
			PC->Player = nullptr;
		}
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	};

	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();

	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AknightMonsterCharacterBase* const Janhyang = World->SpawnActor<AknightMonsterCharacterBase>(
		JanhyangClass, FVector(-1000.f, 0.f, 0.f), FRotator::ZeroRotator, Spawn);
	AknightCharacter* const Knight = World->SpawnActor<AknightCharacter>(
		KnightClass, FVector::ZeroVector, FRotator(0.f, 180.f, 0.f), Spawn);
	PC = World->SpawnActor<APlayerController>();

	if (!TestNotNull(TEXT("잔향 스폰"), Janhyang)
		|| !TestNotNull(TEXT("나이트 스폰"), Knight)
		|| !TestNotNull(TEXT("플레이어 컨트롤러 스폰"), PC))
	{
		return false;
	}

	PC->Player = NewObject<ULocalPlayer>(GEngine);
	PC->SetPawn(Knight);
	Knight->APawn::PossessedBy(PC);
	if (!Janhyang->HasActorBegunPlay())
	{
		Janhyang->DispatchBeginPlay();
	}
	if (!Knight->HasActorBegunPlay())
	{
		Knight->DispatchBeginPlay();
	}
	if (AAIController* const AI = Cast<AAIController>(Janhyang->GetController()))
	{
		if (UBrainComponent* const Brain = AI->GetBrainComponent())
		{
			Brain->StopLogic(TEXT("EnragedSonicShortFlinchTest"));
		}
	}

	UknightAbilitySystemComponent* const KnightASC = Cast<UknightAbilitySystemComponent>(Knight->GetAbilitySystemComponent());
	UAbilitySystemComponent* const MonsterASC = Janhyang->GetAbilitySystemComponent();
	const UknightHitReactionComponent* const HitReaction = Knight->FindComponentByClass<UknightHitReactionComponent>();
	if (!TestNotNull(TEXT("나이트 ASC 존재"), KnightASC)
		|| !TestNotNull(TEXT("잔향 ASC 존재"), MonsterASC)
		|| !TestNotNull(TEXT("피격 반응 컴포넌트 존재"), HitReaction))
	{
		return false;
	}
	KnightASC->InitAbilityActorInfo(Knight, Knight);
	KnightASC->bSuppressGameplayCues = true;

	// 가드/무적/그로기 파괴/사망 없이 순수 Event.Damaged 경로만 타도록 초기 상태 고정
	const FGameplayAttribute HealthAttr = UknightCoreAttributeSet::GetHealthAttribute();
	const FGameplayAttribute MaxHealthAttr = UknightCoreAttributeSet::GetMaxHealthAttribute();
	const FGameplayAttribute PoiseAttr = UknightCoreAttributeSet::GetPoiseAttribute();
	const FGameplayAttribute MaxPoiseAttr = UknightCoreAttributeSet::GetMaxPoiseAttribute();
	KnightASC->SetNumericAttributeBase(MaxHealthAttr, 1000.f);
	KnightASC->SetNumericAttributeBase(HealthAttr, 1000.f);
	KnightASC->SetNumericAttributeBase(MaxPoiseAttr, 100.f);
	KnightASC->SetNumericAttributeBase(PoiseAttr, 100.f);

	int32 EventCount = 0;
	float CapturedMaxFlinch = -1.f;
	auto& DamagedDelegate = KnightASC->GenericGameplayEventCallbacks.FindOrAdd(knightGameplayTags::Event_Damaged);
	const FDelegateHandle ListenerHandle = DamagedDelegate.AddLambda([&](const FGameplayEventData*)
	{
		++EventCount;
		CapturedMaxFlinch = HitReaction->GetActiveMaxFlinchDuration();
	});
	ON_SCOPE_EXIT
	{
		DamagedDelegate.Remove(ListenerHandle);
	};

	const FVector At = Knight->GetActorLocation();
	FHitResult Hit(Knight, Knight->GetCapsuleComponent(), At, FVector(-1.f, 0.f, 0.f));
	Hit.TraceStart = Janhyang->GetActorLocation();
	Hit.TraceEnd = At;

	// 2-A. 분노 Sonic 피격 시 Event.Damaged 수신 동안 0.32초 전달, 완료 후 0초 복구
	const EknightHitOutcome EnragedOutcome = UknightCombatLibrary::ApplyMeleeHit(Janhyang, Hit, EnragedParams);
	TestEqual(TEXT("분노 Sonic ApplyMeleeHit 결과 Hit"), EnragedOutcome, EknightHitOutcome::Hit);
	TestEqual(TEXT("분노 Sonic 피격 시 Event.Damaged 1회 발생"), EventCount, 1);
	TestEqual(TEXT("분노 Sonic 피격 중 HitReaction MaxFlinchDuration == 0.32초"), CapturedMaxFlinch, 0.32f, 0.001f);
	TestEqual(TEXT("피격 처리 종료 후 ActiveEventMaxFlinchDuration 0초 복원"), HitReaction->GetActiveMaxFlinchDuration(), 0.f, 0.001f);

	// 2-B. 비분노 Sonic 피격 시 제한 없음(0초) 전달
	KnightASC->CancelAbilities();
	KnightASC->SetNumericAttributeBase(HealthAttr, 1000.f);
	KnightASC->SetNumericAttributeBase(PoiseAttr, 100.f);
	CapturedMaxFlinch = -1.f;

	const EknightHitOutcome NormalOutcome = UknightCombatLibrary::ApplyMeleeHit(Janhyang, Hit, NormalParams);
	TestEqual(TEXT("비분노 Sonic ApplyMeleeHit 결과 Hit"), NormalOutcome, EknightHitOutcome::Hit);
	TestEqual(TEXT("비분노 Sonic 피격 시 Event.Damaged 2회 누적"), EventCount, 2);
	TestEqual(TEXT("비분노 Sonic 피격 중 HitReaction MaxFlinchDuration == 0.0초"), CapturedMaxFlinch, 0.f, 0.001f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
