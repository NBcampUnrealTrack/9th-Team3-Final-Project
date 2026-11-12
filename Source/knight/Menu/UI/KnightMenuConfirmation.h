#pragma once
#include "CoreMinimal.h"

class APlayerController;
class UUserWidget;
DECLARE_DELEGATE_OneParam(FKnightMenuConfirmationResult, bool);
DECLARE_DELEGATE_RetVal_FiveParams(UUserWidget*, FKnightShowMenuConfirmation, APlayerController*, const FText&, const FText&, const FText&, FKnightMenuConfirmationResult);
DECLARE_DELEGATE_OneParam(FKnightCancelMenuConfirmation, UUserWidget*);

/** UI-module bridge: menus reuse the common modal without a circular knight -> knightUI dependency. */
struct KNIGHT_API FKnightMenuConfirmation
{
	static FKnightShowMenuConfirmation Show;
	static FKnightCancelMenuConfirmation Cancel;
};
