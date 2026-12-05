#include "Screens/knightLoadingScreenMovie.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Misc/ConfigCacheIni.h"
#include "MoviePlayer.h"
#include "Screens/knightLoadingScreen.h"
#include "System/KnightGameInstance.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "knightUI"

namespace KnightLoadingMovie
{
	// WBP_KnightLoadingScreen과 같은 값. 그쪽을 바꾸면 여기도 같이 바꾼다.
	const FLinearColor BackgroundColor(0.001518f, 0.002428f, 0.004025f, 1.f);
	const FLinearColor InkColor(0.904661f, 0.938686f, 0.973445f, 1.f);
	const FVector2f MarkSize(72.f, 96.f);
	constexpr float CenterTopOffset = -40.f;
	constexpr float TipTopPadding = 28.f;
	constexpr int32 TipFontSize = 20;
	const FName TipTypeface(TEXT("Medium"));
	constexpr float DotSize = 12.f;
	constexpr float DotCornerRadius = 3.f;
	constexpr float DotSpacing = 6.f;
	const FVector2D DotsCornerOffset(-96.f, -64.f);
	const TCHAR* MarkTexturePath = TEXT("/Game/Knight/UI/Screens/Loading/T_UI_LoadingMark.T_UI_LoadingMark");
	const TCHAR* TipFontPath = TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR");

	/** 맵 로딩 동안 MoviePlayer가 별도 스레드에서 그리는 화면. 게임 오브젝트를 만지지 않고 시간만 읽는다. */
	class SScreen : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SScreen) {}
			SLATE_ARGUMENT(UTexture2D*, MarkTexture)
			SLATE_ARGUMENT(UFont*, TipFont)
			SLATE_ARGUMENT(FText, Tip)
			SLATE_ARGUMENT(float, DotInterval)
			SLATE_ARGUMENT(float, DimDotOpacity)
		SLATE_END_ARGS()

		SScreen()
			: BackgroundBrush(FLinearColor::White)
			, DotBrush(InkColor, DotCornerRadius, FVector2f(DotSize, DotSize))
		{
		}

		void Construct(const FArguments& InArgs)
		{
			DotInterval = FMath::Max(0.05f, InArgs._DotInterval);
			DimDotOpacity = InArgs._DimDotOpacity;
			MarkBrush.SetResourceObject(InArgs._MarkTexture);
			MarkBrush.ImageSize = MarkSize;
			const FSlateFontInfo Font(InArgs._TipFont, TipFontSize, TipTypeface);

			TSharedRef<SHorizontalBox> Dots = SNew(SHorizontalBox);
			for (int32 Index = 0; Index < 3; ++Index)
			{
				Dots->AddSlot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(Index == 0 ? 0.f : DotSpacing, 0.f, 0.f, 0.f)
					[
						SNew(SImage)
						.Image(&DotBrush)
						.ColorAndOpacity(this, &SScreen::GetDotColor, Index)
					];
			}

			ChildSlot
			[
				SNew(SConstraintCanvas)
				+ SConstraintCanvas::Slot()
				.Anchors(FAnchors(0.f, 0.f, 1.f, 1.f))
				.Offset(FMargin(0.f))
				[
					SNew(SImage)
					.Image(&BackgroundBrush)
					.ColorAndOpacity(BackgroundColor)
				]
				+ SConstraintCanvas::Slot()
				.Anchors(FAnchors(0.5f, 0.5f))
				.Offset(FMargin(0.f, CenterTopOffset, 0.f, 0.f))
				.Alignment(FVector2D(0.5f, 0.f))
				.AutoSize(true)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					[
						SNew(SImage)
						.Image(&MarkBrush)
						.ColorAndOpacity(InkColor)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					.Padding(0.f, TipTopPadding, 0.f, 0.f)
					[
						SNew(STextBlock)
						.Text(InArgs._Tip)
						.Font(Font)
						.ColorAndOpacity(InkColor)
						.Justification(ETextJustify::Center)
					]
				]
				+ SConstraintCanvas::Slot()
				.Anchors(FAnchors(1.f, 1.f))
				.Offset(FMargin(DotsCornerOffset.X, DotsCornerOffset.Y, 0.f, 0.f))
				.Alignment(FVector2D(1.f, 1.f))
				.AutoSize(true)
				[
					Dots
				]
			];
		}

	private:
		/** UknightLoadingScreen과 같은 계산(실제 시간 기준)이라 UMG 화면으로 넘어가도 점이 튀지 않는다. */
		FSlateColor GetDotColor(int32 Index) const
		{
			const int32 Lit = UknightLoadingScreen::GetLitDotIndex(DotInterval);
			return FLinearColor(1.f, 1.f, 1.f, Index == Lit ? 1.f : DimDotOpacity);
		}

		FSlateColorBrush BackgroundBrush;
		FSlateRoundedBoxBrush DotBrush;
		FSlateBrush MarkBrush;
		float DotInterval = 0.35f;
		float DimDotOpacity = 0.25f;
	};
}

bool UknightLoadingScreenMovieSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	// 에디터에는 MoviePlayer가 없다(PIE에서는 기존 로딩 화면만 쓴다).
	return !GIsEditor && !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void UknightLoadingScreenMovieSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (!IsMoviePlayerEnabled() || !GetMoviePlayer())
	{
		return;
	}
	MarkTexture = LoadObject<UTexture2D>(nullptr, KnightLoadingMovie::MarkTexturePath);
	TipFont = LoadObject<UFont>(nullptr, KnightLoadingMovie::TipFontPath);
	PrepareHandle = GetMoviePlayer()->OnPrepareLoadingScreen().AddUObject(this, &ThisClass::PrepareLoadingScreen);
}

void UknightLoadingScreenMovieSubsystem::Deinitialize()
{
	if (PrepareHandle.IsValid() && GetMoviePlayer())
	{
		GetMoviePlayer()->OnPrepareLoadingScreen().Remove(PrepareHandle);
	}
	PrepareHandle.Reset();
	Super::Deinitialize();
}

void UknightLoadingScreenMovieSubsystem::PrepareLoadingScreen()
{
	// 팁 목록·점 간격은 실제로 쓰는 로딩 화면 위젯(프로젝트 설정의 CommonLoadingScreen 위젯)의 기본값에서 읽는다.
	const UknightLoadingScreen* Defaults = GetDefault<UknightLoadingScreen>();
	FString WidgetPath;
	if (GConfig->GetString(TEXT("/Script/CommonLoadingScreen.CommonLoadingScreenSettings"), TEXT("LoadingScreenWidget"), WidgetPath, GGameIni))
	{
		if (const UClass* const WidgetClass = TSoftClassPtr<UknightLoadingScreen>(FSoftObjectPath(WidgetPath)).Get())
		{
			Defaults = WidgetClass->GetDefaultObject<UknightLoadingScreen>();
		}
	}

	const UKnightGameInstance* const Game = Cast<UKnightGameInstance>(GetGameInstance());
	const FText Tip = Game && Game->IsCheckingGraphics()
		? LOCTEXT("CheckingGraphics", "PC에 맞는 그래픽 설정을 확인 중입니다")
		: UknightLoadingScreen::PickSharedTip(Defaults->GetTips());

	FLoadingScreenAttributes Attributes;
	Attributes.bAutoCompleteWhenLoadingCompletes = true;
	Attributes.bMoviesAreSkippable = false;
	Attributes.bWaitForManualStop = false;
	Attributes.WidgetLoadingScreen = SNew(KnightLoadingMovie::SScreen)
		.MarkTexture(MarkTexture)
		.TipFont(TipFont)
		.Tip(Tip)
		.DotInterval(Defaults->GetDotInterval())
		.DimDotOpacity(Defaults->GetDimDotOpacity());
	GetMoviePlayer()->SetupLoadingScreen(Attributes);
}

#undef LOCTEXT_NAMESPACE
