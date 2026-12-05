#include "System/KnightStreamingHoldSubsystem.h"

#include "Components/MeshComponent.h"
#include "ContentStreaming.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "HAL/IConsoleManager.h"
#include "LoadingScreenManager.h"
#include "ShaderCompiler.h"
#include "UObject/UObjectGlobals.h"
#include "knight.h"

namespace KnightStreamingHold
{
	// 조정 값: 헤더 위 설명 참고.
	static int32 Enabled = 1;
	static FAutoConsoleVariableRef CVarEnabled(TEXT("knight.Loading.StreamingHold"), Enabled,
		TEXT("1이면 맵에 들어갈 때 텍스처·메시 스트리밍이 끝날 때까지 로딩 화면을 붙잡는다."));

	static float MinHoldTime = 0.3f;
	static FAutoConsoleVariableRef CVarMinHoldTime(TEXT("knight.Loading.MinHoldTime"), MinHoldTime,
		TEXT("맵 시작 뒤 최소 대기 시간(초)."));

	static float StableTime = 0.5f;
	static FAutoConsoleVariableRef CVarStableTime(TEXT("knight.Loading.StableTime"), StableTime,
		TEXT("스트리밍 대기 0 상태가 이 시간(초) 동안 계속돼야 로딩 화면을 닫는다."));

	static float MaxHoldTime = 10.f;
	static FAutoConsoleVariableRef CVarMaxHoldTime(TEXT("knight.Loading.MaxHoldTime"), MaxHoldTime,
		TEXT("이 시간(초)이 지나면 준비가 안 됐어도 로딩 화면을 닫는다."));

	static float PrestreamSeconds = 15.f;
	static FAutoConsoleVariableRef CVarPrestreamSeconds(TEXT("knight.Loading.PrestreamSeconds"), PrestreamSeconds,
		TEXT("캐릭터 메시의 텍스처·LOD를 전부 올려 붙잡아 두는 시간(초)."));
}

bool UKnightStreamingHoldSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKnightStreamingHoldSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!KnightStreamingHold::Enabled || !IStreamingManager::Get().IsTextureStreamingEnabled())
	{
		return;
	}
	ULoadingScreenManager* const Loading = InWorld.GetGameInstance() ? InWorld.GetGameInstance()->GetSubsystem<ULoadingScreenManager>() : nullptr;
	if (!Loading)
	{
		return;
	}
	bHolding = true;
	HoldStartTime = FPlatformTime::Seconds();
	ReadySince = -1.0;
	MaxInFlightSeen = 0;
	PrestreamNewCharacters();
	Loading->RegisterLoadingProcessor(this);
	// 게임이 일시정지돼 있어도(레이드 대기) 돌도록 월드 틱이 아닌 코어 티커를 쓴다.
	HoldTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::TickHold));
}

void UKnightStreamingHoldSubsystem::Deinitialize()
{
	if (HoldTicker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(HoldTicker);
		HoldTicker.Reset();
	}
	if (bHolding)
	{
		bHolding = false;
		const UWorld* const World = GetWorld();
		if (ULoadingScreenManager* const Loading = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<ULoadingScreenManager>() : nullptr)
		{
			Loading->UnregisterLoadingProcessor(this);
		}
	}
	Super::Deinitialize();
}

bool UKnightStreamingHoldSubsystem::ShouldShowLoadingScreen(FString& OutReason) const
{
	if (bHolding)
	{
		OutReason = TEXT("Waiting for texture and mesh streaming");
		return true;
	}
	return false;
}

bool UKnightStreamingHoldSubsystem::PrestreamNewCharacters()
{
	UWorld* const World = GetWorld();
	if (!World)
	{
		return false;
	}
	bool bRequested = false;
	for (TActorIterator<ACharacter> It(World); It; ++It)
	{
		ACharacter* const Character = *It;
		if (!IsValid(Character) || PrestreamedActors.Contains(Character))
		{
			continue;
		}
		PrestreamedActors.Add(Character);
		// 파츠는 캐릭터에 붙은 별도 메시 컴포넌트라 몸 메시만이 아니라 전부 요청한다.
		TArray<UMeshComponent*> Meshes;
		Character->GetComponents<UMeshComponent>(Meshes);
		for (UMeshComponent* const Mesh : Meshes)
		{
			if (Mesh && Mesh->IsRegistered())
			{
				Mesh->PrestreamTextures(KnightStreamingHold::PrestreamSeconds, true);
				Mesh->PrestreamMeshLODs(KnightStreamingHold::PrestreamSeconds);
				bRequested = true;
			}
		}
	}
	if (bRequested)
	{
		// 새 요청이 들어갔으니 다음 틱에 스트리밍 판단을 처음부터 다시 돌리고 준비 시간도 새로 잰다.
		LastFullUpdateTime = 0.0;
		ReadySince = -1.0;
	}
	return bRequested;
}

bool UKnightStreamingHoldSubsystem::TickHold(float DeltaTime)
{
	if (!bHolding)
	{
		HoldTicker.Reset();
		return false;
	}
	PrestreamNewCharacters();

	const double Now = FPlatformTime::Seconds();
	const double Elapsed = Now - HoldStartTime;
	FStreamingManagerCollection& Streaming = IStreamingManager::Get();
	if (!Streaming.IsTextureStreamingEnabled())
	{
		ReleaseHold(false, 0, 0, 0);
		HoldTicker.Reset();
		return false;
	}
	// 스트리밍은 화면에 보이는 것을 몇 프레임에 걸쳐 나눠 판단한다. 맵이 막 열린 뒤엔 아직 판단 안 된 것이 있으니
	// FullUpdateInterval마다 전부 다시 판단시켜(로딩 화면 동안만) 원하는 해상도 요청을 다 내보내게 한다.
	if (Now - LastFullUpdateTime >= FullUpdateInterval)
	{
		Streaming.UpdateResourceStreaming(0.f, true);
		LastFullUpdateTime = Now;
	}
	// 요청한 해상도와 올라온 해상도가 다른 텍스처·메시 수. 아주 짧은 제한 시간이라 기다리지 않고 수만 센다.
	// (IStreamingManager::GetNumWantingResources는 텍스처·메시 스트리밍이 세지 않아 늘 0이라 쓰지 않는다.)
	const int32 InFlight = Streaming.GetRenderAssetStreamingManager().BlockTillAllRequestsFinished(0.0001f, false);
	const int32 AsyncPackages = GetNumAsyncPackages();
	int32 ShaderJobs = 0;
#if WITH_EDITOR
	ShaderJobs = GShaderCompilingManager ? GShaderCompilingManager->GetNumRemainingJobs() : 0;
#endif

	MaxInFlightSeen = FMath::Max(MaxInFlightSeen, InFlight);

	if (InFlight == 0 && AsyncPackages == 0 && ShaderJobs == 0)
	{
		if (ReadySince < 0.0)
		{
			ReadySince = Now;
		}
	}
	else
	{
		ReadySince = -1.0;
	}

	const bool bReady = ReadySince >= 0.0 && Now - ReadySince >= KnightStreamingHold::StableTime && Elapsed >= KnightStreamingHold::MinHoldTime;
	if (bReady || Elapsed >= KnightStreamingHold::MaxHoldTime || !KnightStreamingHold::Enabled)
	{
		ReleaseHold(bReady, InFlight, AsyncPackages, ShaderJobs);
		HoldTicker.Reset();
		return false;
	}
	return true;
}

void UKnightStreamingHoldSubsystem::ReleaseHold(bool bReady, int32 InFlight, int32 AsyncPackages, int32 ShaderJobs)
{
	bHolding = false;
	const UWorld* const World = GetWorld();
	if (ULoadingScreenManager* const Loading = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<ULoadingScreenManager>() : nullptr)
	{
		Loading->UnregisterLoadingProcessor(this);
	}
	const double Elapsed = FPlatformTime::Seconds() - HoldStartTime;
	if (bReady)
	{
		UE_LOG(Logknight, Log, TEXT("Streaming hold %s: ready after %.2fs (%d characters prestreamed, up to %d render assets were in flight)."),
			*GetNameSafe(World), Elapsed, PrestreamedActors.Num(), MaxInFlightSeen);
	}
	else
	{
		UE_LOG(Logknight, Warning, TEXT("Streaming hold %s: released after %.2fs without settling (render assets in flight %d, async packages %d, shader jobs %d)."),
			*GetNameSafe(World), Elapsed, InFlight, AsyncPackages, ShaderJobs);
	}
	PrestreamedActors.Reset();
}
