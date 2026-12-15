#pragma once

#include "CoreMinimal.h"
#include "Components/Button.h"
#include "Components/Widget.h"
#include "KnightCodexPresentation.generated.h"

class UTextBlock;

/** A noninteractive full-window layer. The atlas and key art never own reader focus. */
UCLASS()
class UKnightCodexBackdrop : public UWidget
{
	GENERATED_BODY()
public:
	void SetPage(int32 InPage);
	int32 GetPage() const { return Page; }
	const FSlateBrush& GetArtwork() const { return Page == 0 ? Atlas : Frame; }
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
private:
	int32 Page = INDEX_NONE;
	UPROPERTY(Transient) FSlateBrush Atlas;
	UPROPERTY(Transient) FSlateBrush Frame;
};

UENUM(BlueprintType)
enum class EKnightCodexSymbol : uint8
{
	World, Mech, Monster, Document, Material, Back, Close, Lock, Frame, Accent
};

/** Static panel frame and diagonal accent. Legacy icon enum values remain loadable. */
UCLASS()
class KNIGHT_API UKnightCodexSymbolWidget : public UWidget
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Codex") EKnightCodexSymbol Symbol = EKnightCodexSymbol::Document;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Codex") FLinearColor Ink = FLinearColor(0.3f, 0.6f, 0.8f, 1.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Codex") FVector2D SymbolSize = FVector2D(40.f, 40.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Codex") bool bGrid = false;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
private:
	TSharedPtr<SWidget> SymbolSlate;
};

/** Codex-only static button chrome. Selection and input focus have distinct edges. */
UCLASS()
class KNIGHT_API UKnightCodexArchiveButton : public UButton
{
	GENERATED_BODY()
public:
	UKnightCodexArchiveButton(const FObjectInitializer& ObjectInitializer);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Codex") bool bCategoryTile = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Codex") bool bTextOnly = false;
	void SetRecordState(bool bSelected, bool bLocked = false);
	bool IsRecordSelected() const { return bRecordSelected; }
	bool IsRecordLocked() const { return bRecordLocked; }
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
private:
	bool bRecordSelected = false;
	bool bRecordLocked = false;
};

/** Local typography and palette. Shared menu styles are not modified. */
namespace KnightCodexPresentation
{
	KNIGHT_API FLinearColor Color(const TCHAR* Hex, float Alpha = 1.f);
	KNIGHT_API void TextStyle(UTextBlock* Text, int32 Size, bool bStrong = false, bool bMuted = false);
}
