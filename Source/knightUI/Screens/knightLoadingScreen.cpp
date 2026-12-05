#include "Screens/knightLoadingScreen.h"

#include "CommonTextBlock.h"
#include "System/KnightGameInstance.h"

#define LOCTEXT_NAMESPACE "knightUI"

UknightLoadingScreen::UknightLoadingScreen(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// Sample tips until the final copy arrives; the Widget Blueprint's defaults override these.
	Tips = {
		LOCTEXT("LoadingTip0", "부스트 게이지가 과열되면 회복될 때까지 기다려야 합니다. 게이지를 조금 남겨 두세요."),
		LOCTEXT("LoadingTip1", "게임 시작을 누르면 가장 최근에 플레이한 저장 슬롯으로 이어서 시작합니다."),
		LOCTEXT("LoadingTip2", "레이드 중에는 일시정지 메뉴에서 설정을 바꿀 수 있습니다."),
		LOCTEXT("LoadingTip3", "레이드에는 제한 시간이 있습니다. 남은 시간이 1분이 되면 타이머가 주황색으로 바뀝니다."),
		LOCTEXT("LoadingTip4", "설정의 화면 보정 탭에서 밝기와 감마를 맞추면 어두운 지역이 잘 보입니다."),
	};
}

void UknightLoadingScreen::NativeConstruct()
{
	Super::NativeConstruct();
	if (Txt_Tip)
	{
		SelectedTip = PickSharedTip(Tips);
		const auto* Game = GetGameInstance<UKnightGameInstance>();
		Txt_Tip->SetText(Game && Game->IsCheckingGraphics() ? LOCTEXT("CheckingGraphics", "PC에 맞는 그래픽 설정을 확인 중입니다") : SelectedTip);
	}
	LitDot = -1;
	ShowDots(GetLitDotIndex(DotInterval));
}

void UknightLoadingScreen::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	// 실제 시간으로 점을 고른다: 맵 로딩 중 MoviePlayer 화면(UknightLoadingScreenMovieSubsystem)과 같은 점이 켜져 넘어가는 순간이 보이지 않는다.
	ShowDots(GetLitDotIndex(DotInterval));
	if (Txt_Tip)
	{
		FText DisplayText = SelectedTip;
		if (const auto* Game = GetGameInstance<UKnightGameInstance>(); Game && Game->IsCheckingGraphics())
		{
			DisplayText = LOCTEXT("CheckingGraphics", "PC에 맞는 그래픽 설정을 확인 중입니다");
		}
		// 레이드 준비 상태(스트리밍·셰이더·에셋 수)는 개발용이라 화면에 띄우지 않고 팁을 계속 보여 준다. 진행 수치는 로그(raid loading hold)에 남는다.
		if (!Txt_Tip->GetText().EqualTo(DisplayText))
		{
			Txt_Tip->SetText(DisplayText);
		}
	}
}

FText UknightLoadingScreen::PickSharedTip(const TArray<FText>& InTips)
{
	static uint64 PickedFrame = MAX_uint64;
	static int32 PickedIndex = INDEX_NONE;
	if (InTips.IsEmpty())
	{
		return FText::GetEmpty();
	}
	if (PickedFrame != GFrameCounter || !InTips.IsValidIndex(PickedIndex))
	{
		PickedFrame = GFrameCounter;
		PickedIndex = FMath::RandRange(0, InTips.Num() - 1);
	}
	return InTips[PickedIndex];
}

int32 UknightLoadingScreen::GetLitDotIndex(float Interval)
{
	const double Step = FMath::Max(0.05, static_cast<double>(Interval));
	return static_cast<int32>(FMath::Fmod(FPlatformTime::Seconds(), Step * 3.0) / Step) % 3;
}

void UknightLoadingScreen::ShowDots(int32 LitIndex)
{
	if (LitIndex == LitDot)
	{
		return;
	}
	LitDot = LitIndex;
	UWidget* const Dots[] = { Img_Dot_0, Img_Dot_1, Img_Dot_2 };
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Dots); ++Index)
	{
		if (UWidget* const Dot = Dots[Index])
		{
			Dot->SetRenderOpacity(Index == LitIndex ? 1.f : DimDotOpacity);
		}
	}
}

#undef LOCTEXT_NAMESPACE
