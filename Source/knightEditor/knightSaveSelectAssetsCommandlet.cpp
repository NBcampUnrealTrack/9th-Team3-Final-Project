#include "knightSaveSelectAssetsCommandlet.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/ScaleBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Factories/TextureFactory.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Menu/UI/KnightSaveSlotCard.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"
#include "WidgetBlueprint.h"

namespace KnightSaveSelectAssets
{
const TCHAR* Root = TEXT("/Game/Knight/UI/Menu/SaveSelect/");
FLinearColor Color(uint8 R, uint8 G, uint8 B, float A=1.f) { auto C=FLinearColor(FColor(R,G,B)); C.A=A; return C; }
const FLinearColor White=Color(239,234,225), Dim=Color(169,160,149), Orange=Color(224,132,57);

bool SaveAsset(UObject* Asset)
{
	auto* P=Asset->GetOutermost(); P->MarkPackageDirty(); FSavePackageArgs A;
	A.TopLevelFlags=RF_Public|RF_Standalone; A.SaveFlags=SAVE_NoError;
	return UPackage::SavePackage(P,Asset,*FPackageName::LongPackageNameToFilename(P->GetName(),FPackageName::GetAssetPackageExtension()),A);
}
bool Compile(UBlueprint* BP)
{
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
	FCompilerResultsLog Log; FKismetEditorUtilities::CompileBlueprint(BP,EBlueprintCompileOptions::None,&Log);
	UE_LOG(LogTemp,Display,TEXT("SaveSelectAssets compile %s errors=%d warnings=%d"),*BP->GetName(),Log.NumErrors,Log.NumWarnings);
	return Log.NumErrors==0;
}
template<class T> T* Make(UWidgetBlueprint* BP,const TCHAR* Name)
{
	auto* W=BP->WidgetTree->ConstructWidget<T>(T::StaticClass(),Name);
	W->bIsVariable=true; BP->OnVariableAdded(Name); return W;
}
void At(UCanvasPanel* P,UWidget* W,float X,float Y,float Width,float Height)
{
	auto* S=P->AddChildToCanvas(W); S->SetPosition({X,Y}); S->SetSize({Width,Height});
}
FSlateBrush PanelBrush(FLinearColor Fill,FLinearColor Edge,float Thickness=1.f)
{
	FSlateBrush B; B.DrawAs=ESlateBrushDrawType::RoundedBox; B.TintColor=Fill;
	B.OutlineSettings=FSlateBrushOutlineSettings(FVector4(3,3,3,3),FSlateColor(Edge),Thickness);
	B.OutlineSettings.RoundingType=ESlateBrushRoundingType::FixedRadius; return B;
}
UImage* SaveRect(UWidgetBlueprint* BP,const TCHAR* Name,FLinearColor Fill,FLinearColor Edge=FLinearColor::Transparent)
{
	auto* W=Make<UImage>(BP,Name); auto Brush=PanelBrush(Fill,Edge);
	if(Edge.A==0) { Brush.DrawAs=ESlateBrushDrawType::Image; Brush.TintColor=Fill; }
	W->SetBrush(Brush); W->SetVisibility(ESlateVisibility::HitTestInvisible); return W;
}
UTextBlock* Text(UWidgetBlueprint* BP,const TCHAR* Name,const TCHAR* Value,int32 Size,FLinearColor Tint=White,const TCHAR* Face=TEXT("Regular"))
{
	auto* W=Make<UTextBlock>(BP,Name); W->SetText(FText::FromString(Value));
	W->SetFont(FSlateFontInfo(LoadObject<UFont>(nullptr,TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR")),Size,Face));
	W->SetColorAndOpacity(Tint); W->SetVisibility(ESlateVisibility::HitTestInvisible); return W;
}
void FillOverlay(UOverlay* Overlay,UWidget* W)
{
	auto* S=Overlay->AddChildToOverlay(W); S->SetHorizontalAlignment(HAlign_Fill); S->SetVerticalAlignment(VAlign_Fill);
}
void BuildCard(UWidgetBlueprint* BP,UClass* Style)
{
	// Replace this one designer tree only; the existing class/bindings and activation API remain.
	TArray<UWidget*> Old; BP->WidgetTree->GetAllWidgets(Old);
	for(auto* W:Old) BP->OnVariableRemoved(W->GetFName());
	BP->WidgetTree->Rename(nullptr,GetTransientPackage(),REN_DontCreateRedirectors|REN_NonTransactional);
	BP->WidgetTree=NewObject<UWidgetTree>(BP,TEXT("WidgetTree"),RF_Transactional);
	auto* Size=Make<USizeBox>(BP,TEXT("SizeBox_Card")); Size->SetWidthOverride(480); Size->SetHeightOverride(520);
	BP->WidgetTree->RootWidget=Size;
	auto* Canvas=Make<UCanvasPanel>(BP,TEXT("Canvas_Card")); Size->SetContent(Canvas);
	At(Canvas,SaveRect(BP,TEXT("Img_Background"),Color(30,28,26,.74f),Color(131,122,112,.58f)),0,0,480,520);
	At(Canvas,SaveRect(BP,TEXT("Img_FocusFrame"),FLinearColor::Transparent,Color(209,199,184,.65f)),0,0,480,520);
	At(Canvas,SaveRect(BP,TEXT("Img_SelectedTop"),Orange),1,0,478,3);
	auto* Mark=SaveRect(BP,TEXT("Img_SelectedMark"),Orange); Mark->SetRenderTransformAngle(45);
	At(Canvas,Mark,17,37,6,6);
	At(Canvas,Text(BP,TEXT("Txt_SlotCaption"),TEXT("SLOT 01"),17,Dim,TEXT("Medium")),32,28,180,28);
	At(Canvas,Text(BP,TEXT("Txt_SlotName"),TEXT("저장 1"),32,White,TEXT("SemiBold")),32,62,260,54);
	auto* Badge=Make<UCanvasPanel>(BP,TEXT("Panel_Active")); At(Canvas,Badge,320,28,130,32);
	At(Badge,SaveRect(BP,TEXT("Img_RecentBorder"),Color(25,23,20,.35f),Color(190,127,64,.65f)),0,0,130,32);
	auto* Recent=Text(BP,TEXT("Txt_Active"),TEXT("최근 플레이"),16,Color(221,182,136)); Recent->SetJustification(ETextJustify::Center);
	At(Badge,Recent,0,3,130,26);
	auto* Filled=Make<UCanvasPanel>(BP,TEXT("Panel_Filled")); At(Canvas,Filled,32,144,416,236);
	const TCHAR* Labels[]={TEXT("총 플레이 시간"),TEXT("마지막 플레이"),TEXT("토벌한 지역"),TEXT("총 토벌 횟수")};
	const TCHAR* Values[]={TEXT("Txt_PlayTime"),TEXT("Txt_LastPlayed"),TEXT("Txt_ClearedStages"),TEXT("Txt_TotalClears")};
	for(int32 I=0;I<4;++I)
	{
		At(Filled,Text(BP,*FString::Printf(TEXT("Txt_RecordLabel%d"),I),Labels[I],18,Dim),0,I*59,155,34);
		auto* Value=Text(BP,Values[I],TEXT("—"),I==1?18:22,White,TEXT("Medium")); Value->SetJustification(ETextJustify::Right);
		At(Filled,Value,155,I*59,261,36);
		if(I<3) At(Filled,SaveRect(BP,*FString::Printf(TEXT("Img_RecordLine%d"),I),Color(143,133,120,.24f)),0,I*59+45,416,1);
	}
	auto* Empty=Make<UCanvasPanel>(BP,TEXT("Panel_Empty")); At(Canvas,Empty,32,150,416,210);
	auto* Plus=Text(BP,TEXT("Txt_EmptyPlus"),TEXT("+"),36,Dim,TEXT("Light")); Plus->SetJustification(ETextJustify::Center); At(Empty,Plus,0,28,416,56);
	auto* EmptyTitle=Text(BP,TEXT("Txt_EmptyTitle"),TEXT("빈 슬롯"),28,White,TEXT("Medium")); EmptyTitle->SetJustification(ETextJustify::Center); At(Empty,EmptyTitle,0,100,416,44);
	auto* EmptyBody=Text(BP,TEXT("Txt_EmptyBody"),TEXT("새 게임 시작"),18,Dim); EmptyBody->SetJustification(ETextJustify::Center); EmptyBody->SetAutoWrapText(true); At(Empty,EmptyBody,0,151,416,68);
	auto* Continue=Make<UButton>(BP,TEXT("Button_Continue"));
	// Designer property: UButton exposes no public focusability setter after construction.
	auto* Focusable=FindFProperty<FBoolProperty>(UButton::StaticClass(),TEXT("IsFocusable"));
	check(Focusable); Focusable->SetPropertyValue_InContainer(Continue,false);
	FButtonStyle ButtonStyle;
	ButtonStyle.SetNormal(PanelBrush(Color(69,47,28,.55f),Color(174,115,61,.7f)));
	ButtonStyle.SetHovered(PanelBrush(Color(91,57,31,.68f),Orange));
	ButtonStyle.SetPressed(PanelBrush(Color(46,31,22,.82f),Color(205,150,94)));
	ButtonStyle.SetDisabled(PanelBrush(Color(28,27,26,.6f),Color(94,87,78)));
	ButtonStyle.SetNormalPadding(FMargin(0)); ButtonStyle.SetPressedPadding(FMargin(0));
	Continue->SetStyle(ButtonStyle); At(Canvas,Continue,32,422,416,58);
	auto* ContinueText=Text(BP,TEXT("Txt_Continue"),TEXT("이어하기   ›"),22,White,TEXT("SemiBold")); ContinueText->SetJustification(ETextJustify::Center); Continue->SetContent(ContinueText);
	CastChecked<UKnightSaveSlotCard>(BP->GeneratedClass->GetDefaultObject())->SetStyle(Style);
}
}

int32 UknightSaveSelectAssetsCommandlet::Main(const FString& Params)
{
	using namespace KnightSaveSelectAssets;
	FString ImagePath; if(!FParse::Value(*Params,TEXT("Image="),ImagePath)) return 1;
	const FString TexturePath=FString(Root)+TEXT("Textures/T_SaveSelect_Robot");
	auto* Texture=LoadObject<UTexture2D>(nullptr,*TexturePath,nullptr,LOAD_NoWarn);
	if(!Texture)
	{
		auto* Factory=NewObject<UTextureFactory>(); Factory->SuppressImportOverwriteDialog();
		Texture=Cast<UTexture2D>(UFactory::StaticImportObject(UTexture2D::StaticClass(),CreatePackage(*TexturePath),TEXT("T_SaveSelect_Robot"),RF_Public|RF_Standalone,*ImagePath,nullptr,Factory));
	}
	if(!Texture) return 1;
	Texture->LODGroup=TEXTUREGROUP_UI; Texture->CompressionSettings=TC_EditorIcon; Texture->MipGenSettings=TMGS_NoMipmaps; Texture->NeverStream=true; Texture->SRGB=true; Texture->PostEditChange();
	if(!SaveAsset(Texture)) return 1;
	const FString StylePath=FString(Root)+TEXT("BS_SaveSlotCard");
	auto* Style=LoadObject<UBlueprint>(nullptr,*StylePath,nullptr,LOAD_NoWarn);
	if(!Style) { Style=FKismetEditorUtilities::CreateBlueprint(UCommonButtonStyle::StaticClass(),CreatePackage(*StylePath),TEXT("BS_SaveSlotCard"),BPTYPE_Normal,UBlueprint::StaticClass(),UBlueprintGeneratedClass::StaticClass()); FAssetRegistryModule::AssetCreated(Style); }
	if(!Compile(Style)) return 1;
	auto* CDO=CastChecked<UCommonButtonStyle>(Style->GeneratedClass->GetDefaultObject());
	FSlateBrush None; None.DrawAs=ESlateBrushDrawType::NoDrawType;
	CDO->NormalBase=CDO->NormalHovered=CDO->NormalPressed=CDO->SelectedBase=CDO->SelectedHovered=CDO->SelectedPressed=CDO->Disabled=None;
	CDO->ButtonPadding=CDO->CustomPadding=FMargin(0); CDO->MinWidth=CDO->MinHeight=0;
	if(!Compile(Style)||!SaveAsset(Style)) return 1;
	auto* Card=LoadObject<UWidgetBlueprint>(nullptr,TEXT("/Game/Knight/UI/Menu/WBP_KnightSaveSlotCard"));
	auto* Title=LoadObject<UWidgetBlueprint>(nullptr,TEXT("/Game/Knight/UI/Menu/WBP_KnightTitleMenu"));
	if(!Card||!Title||!Card->GeneratedClass) return 1;
	BuildCard(Card,Style->GeneratedClass); if(!Compile(Card)||!SaveAsset(Card)) return 1;
	// Change only the save page. Retain all existing title/intro/settings widgets and bindings.
	auto* Page=Cast<UOverlay>(Title->WidgetTree->FindWidget(TEXT("Panel_SaveSelect"))); if(!Page) return 1;
	auto* Slot1=Title->WidgetTree->FindWidget(TEXT("Button_Slot1"));
	auto* Slot2=Title->WidgetTree->FindWidget(TEXT("Button_Slot2"));
	auto* Slot3=Title->WidgetTree->FindWidget(TEXT("Button_Slot3"));
	if(!Slot1||!Slot2||!Slot3) return 1;
	for(auto* Slot:{Slot1,Slot2,Slot3}) CastChecked<UCommonButtonBase>(Slot)->SetStyle(TSubclassOf<UCommonButtonStyle>(Style->GeneratedClass.Get()));
	Slot1->RemoveFromParent(); Slot2->RemoveFromParent(); Slot3->RemoveFromParent();
	TArray<UWidget*> RemovedWidgets;
	for(UWidget* Child:Page->GetAllChildren())
	{
		RemovedWidgets.Add(Child); // ForWidgetAndChildren visits descendants, not the supplied root.
		UWidgetTree::ForWidgetAndChildren(Child,[&RemovedWidgets](UWidget* Removed){ RemovedWidgets.Add(Removed); });
	}
	Page->ClearChildren();
	for(UWidget* Removed:RemovedWidgets)
	{
		Title->OnVariableRemoved(Removed->GetFName());
		Removed->Rename(nullptr,GetTransientPackage(),REN_DontCreateRedirectors|REN_NonTransactional);
	}
	Page->SetClipping(EWidgetClipping::ClipToBounds);
	auto* Cover=Make<UScaleBox>(Title,TEXT("Scale_SaveBackground")); Cover->SetStretch(EStretch::ScaleToFill); Cover->SetVisibility(ESlateVisibility::HitTestInvisible);
	auto* Background=Make<UImage>(Title,TEXT("Img_SaveRobot"));
	// NullRHI import has no GPU resource size. Use source dimensions for the authored
	// brush, otherwise ScaleToFill receives a zero desired size and draws nothing.
	FSlateBrush RobotBrush; RobotBrush.SetResourceObject(Texture); RobotBrush.ImageType=ESlateBrushImageType::FullColor;
	RobotBrush.ImageSize=FVector2D(Texture->Source.GetSizeX(),Texture->Source.GetSizeY());
	Background->SetBrush(RobotBrush); Cover->SetContent(Background);
	CastChecked<UScaleBoxSlot>(Background->Slot)->SetHorizontalAlignment(HAlign_Right);
	CastChecked<UScaleBoxSlot>(Background->Slot)->SetVerticalAlignment(VAlign_Top); FillOverlay(Page,Cover);
	auto* Fit=Make<UScaleBox>(Title,TEXT("Scale_SaveLayout")); Fit->SetStretch(EStretch::ScaleToFit); FillOverlay(Page,Fit);
	auto* LayoutSize=Make<USizeBox>(Title,TEXT("Size_SaveLayout")); LayoutSize->SetWidthOverride(1920); LayoutSize->SetHeightOverride(1080); Fit->SetContent(LayoutSize);
	auto* Canvas=Make<UCanvasPanel>(Title,TEXT("Canvas_SaveLayout")); LayoutSize->SetContent(Canvas);
	At(Canvas,SaveRect(Title,TEXT("Img_SaveHeadingAccent"),Orange),86,56,3,72);
	auto* Caption=Text(Title,TEXT("Txt_SaveCardCaption"),TEXT("SELECT SAVE DATA"),18,Color(198,184,164),TEXT("Medium")); auto Font=Caption->GetFont(); Font.LetterSpacing=160; Caption->SetFont(Font);
	At(Canvas,Caption,118,50,700,32);
	At(Canvas,Text(Title,TEXT("Txt_SaveCardTitle"),TEXT("저장 파일 선택"),42,White,TEXT("SemiBold")),118,87,850,70);
	At(Canvas,Slot1,204,320,480,520); At(Canvas,Slot2,720,320,480,520); At(Canvas,Slot3,1236,320,480,520);
	At(Canvas,SaveRect(Title,TEXT("Img_SaveBottomRule"),Color(152,143,129,.4f)),92,978,1736,1);
	At(Canvas,Text(Title,TEXT("Txt_SaveCardHints"),TEXT("←  →   저장 슬롯 이동       │       Enter   선택"),18,Dim),92,1006,1050,36);
	// The existing Back remains outside the page switcher, as required by menu navigation.
	auto* Back=Cast<UCommonButtonBase>(Title->WidgetTree->FindWidget(TEXT("Button_Back")));
	if(Back) Back->SetStyle(TSubclassOf<UCommonButtonStyle>(Style->GeneratedClass.Get()));
	if(!Compile(Title)||!SaveAsset(Title)) return 1;
	UE_LOG(LogTemp,Display,TEXT("SaveSelectAssets PASS background=%s card=480x520 gap=36 layout=1920x1080"),*Texture->GetPathName());
	return 0;
}
