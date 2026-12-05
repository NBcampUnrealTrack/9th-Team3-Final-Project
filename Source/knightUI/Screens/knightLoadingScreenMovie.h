#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "knightLoadingScreenMovie.generated.h"

class UFont;
class UTexture2D;

/**
 * 맵을 불러오는 동안(게임 스레드가 맵 로딩에 묶인 몇~십여 초)에도 로딩 화면의 점이 계속 움직이게 하는 장치.
 *
 * 하는 일
 *  - 엔진 MoviePlayer가 맵 로딩을 시작할 때 묻는 OnPrepareLoadingScreen에 답해, WBP_KnightLoadingScreen과 똑같이 생긴
 *    Slate 화면(배경·마크·팁·점 3개)을 넘긴다. MoviePlayer는 이 화면을 별도 스레드에서 그려서 게임 스레드가 멈춰도 점이 돈다.
 *  - 맵 로딩이 끝나면 MoviePlayer가 스스로 멈추고, 그 뒤로는 기존 CommonLoadingScreen의 UMG 화면이 그대로 이어진다.
 *    팁은 같은 프레임에 고른 것을 같이 쓰고(UknightLoadingScreen::PickSharedTip), 점은 둘 다 실제 시간으로 돌아 바뀌는 순간이 보이지 않는다.
 *  - 에디터(PIE)에서는 MoviePlayer가 없어서 아무것도 하지 않는다. 패키지·독립 실행(-game)에서만 동작한다.
 *
 * 모양을 바꾸려면 WBP_KnightLoadingScreen과 이 파일의 값(색·크기·위치)을 같이 바꾼다.
 */
UCLASS()
class KNIGHTUI_API UknightLoadingScreenMovieSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

private:
	/** MoviePlayer가 맵 로딩 직전에 부른다. 로딩 화면 Slate 위젯을 만들어 넘긴다. */
	void PrepareLoadingScreen();

	/** 로딩 스레드가 그리는 동안 GC로 지워지지 않게 붙잡아 둔다. */
	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> MarkTexture;

	UPROPERTY(Transient)
	TObjectPtr<UFont> TipFont;

	FDelegateHandle PrepareHandle;
};
