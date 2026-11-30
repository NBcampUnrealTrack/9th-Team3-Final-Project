#include "SKnightCombatHaptics.h"

#include "Editor.h"
#include "FileHelpers.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "GameFramework/InputDeviceSubsystem.h"
#include "GameFramework/InputSettings.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "GenericPlatform/IInputInterface.h"
#include "Misc/MessageDialog.h"
#include "UObject/Package.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	using EEvent = EKnightHapticEvent;
	struct FAttackRow
	{
		const TCHAR* Name;
		EEvent OneHand;
		EEvent TwoHand;
		const TCHAR* OneHandName = nullptr;
		const TCHAR* TwoHandName = nullptr;
	};

	const FAttackRow AttackRows[] = {
		{TEXT("약공격 1타"), EEvent::Light1H1, EEvent::Light2H1},
		{TEXT("약공격 2타"), EEvent::Light1H2, EEvent::Light2H2},
		{TEXT("약공격 3타"), EEvent::Light1H3, EEvent::Light2H3},
		{TEXT("약공격 4타"), EEvent::Light1H4, EEvent::Light2H4},
		{TEXT("강공격 충전 중"), EEvent::ChargeHold1H, EEvent::ChargeHold2H},
		{TEXT("강공격 풀차지 도달"), EEvent::ChargeFull1H, EEvent::ChargeFull2H},
		{TEXT("차지 강공격 명중"), EEvent::Charge1H, EEvent::Charge2H},
		{TEXT("달리기 찌르기"), EEvent::Run1H, EEvent::Run2H},
		{TEXT("부스트 돌진 베기"), EEvent::Lunge1H, EEvent::Lunge2H},
		{TEXT("점프 베기"), EEvent::Jump1H, EEvent::Jump2H},
		{TEXT("낙하 내려찍기"), EEvent::Plunge1H, EEvent::Plunge2H},
		{TEXT("패링 반격"), EEvent::Counter1H, EEvent::Counter2H},
		{TEXT("단절"), EEvent::Danjeol1H, EEvent::Danjeol2H, TEXT("단절 비상참"), TEXT("단절 대지 가르기")},
		{TEXT("염혼 · 잔열"), EEvent::Janyeol1H, EEvent::Janyeol2H, TEXT("잔열 화염 분사"), TEXT("잔열 불기둥")},
		{TEXT("공명 · 잔향"), EEvent::Janhyang1H, EEvent::Janhyang2H, TEXT("잔향 초음파 충격"), TEXT("잔향 회오리")},
		{TEXT("몰락 · 흑관"), EEvent::Heukgwan1H, EEvent::Heukgwan2H, TEXT("흑관 브레스 베기"), TEXT("흑관 삼연 브레스")}
	};

	struct FEventRow
	{
		EEvent Event;
		const TCHAR* Name;
	};

	const FEventRow DefenseRows[] = {
		{EEvent::Damaged, TEXT("피격")}, {EEvent::Guarded, TEXT("가드 성공")}, {EEvent::Parried, TEXT("패링 성공")}
	};
	const FEventRow KnightRows[] = {
		{EEvent::KnightRoll, TEXT("구르기 접촉")}, {EEvent::KnightKnockdown, TEXT("다운 착지")}
	};
	const FEventRow RoarRows[] = {
		{EEvent::JanyeolRoar, TEXT("잔열 포효")}, {EEvent::JanhyangRoar, TEXT("잔향 포효")},
		{EEvent::HeukgwanRoar, TEXT("흑관 포효")}, {EEvent::MinotaurRoar, TEXT("철산 포효")}
	};
	const FEventRow MonsterAttackRows[] = {
		{EEvent::JanyeolBodyDrop, TEXT("잔열 · 몸통 착지 (BodyDrop)")},
		{EEvent::JanyeolBackSpike, TEXT("잔열 · 등가시 착탄 (BackSpike)")},
		{EEvent::JanyeolGroundFire, TEXT("잔열 · 지면 분출 (GroundFire)")},
		{EEvent::JanhyangDive, TEXT("잔향 · 급강하 충격 (Dive)")},
		{EEvent::HeukgwanWindLeapRock, TEXT("흑관 · 도약 바위 착탄 (WindLeapRock)")},
		{EEvent::HeukgwanRockThrow, TEXT("흑관 · 바위 착탄 (RockThrow)")}
	};
	struct FEventSection
	{
		const TCHAR* Heading;
		TConstArrayView<FEventRow> Rows;
	};
	const FEventSection EventSections[] = {
		{TEXT("피격과 방어 · 자세 공통"), DefenseRows}, {TEXT("나이트 행동"), KnightRows},
		{TEXT("몬스터 포효"), RoarRows}, {TEXT("몬스터 공격"), MonsterAttackRows}
	};

	bool IsChargeImpact(EEvent Event)
	{
		return Event == EEvent::Charge1H || Event == EEvent::Charge2H;
	}

	FText Title(EEvent Event)
	{
		for (const FAttackRow& Row : AttackRows)
		{
			if (Event == Row.OneHand || Event == Row.TwoHand)
			{
				const bool bOne = Event == Row.OneHand;
				const TCHAR* Name = bOne ? Row.OneHandName : Row.TwoHandName;
				return FText::FromString(FString::Printf(TEXT("%s · %s"), bOne ? TEXT("한손") : TEXT("양손"), Name ? Name : Row.Name));
			}
		}
		for (const FEventSection& Section : EventSections)
		{
			for (const FEventRow& Row : Section.Rows)
			{
				if (Row.Event == Event) return FText::FromString(Row.Name);
			}
		}
		return FText::GetEmpty();
	}

	FText PatternName(EKnightHapticPattern Pattern)
	{
		return StaticEnum<EKnightHapticPattern>()->GetDisplayNameTextByValue(static_cast<int64>(Pattern));
	}

	bool AreEqual(const TArray<FKnightHapticSettings>& A, const TArray<FKnightHapticSettings>& B)
	{
		if (A.Num() != B.Num()) return false;
		for (int32 I = 0; I < A.Num(); ++I)
		{
			if (!FKnightHapticSettings::StaticStruct()->CompareScriptStruct(&A[I], &B[I], 0)) return false;
		}
		return true;
	}

	struct FGamepadRoute
	{
		FPlatformUserId User = PLATFORMUSERID_NONE;
		FInputDeviceId Device = INPUTDEVICEID_NONE;
		int32 Controller = INDEX_NONE;
	};

	bool FindGamepad(FGamepadRoute& Out)
	{
		if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().IsGamepadAttached()) return false;
		IPlatformInputDeviceMapper& Mapper = IPlatformInputDeviceMapper::Get();
		const UInputDeviceSubsystem* Subsystem = UInputDeviceSubsystem::Get();
		if (!Subsystem) return false;
		TArray<FInputDeviceId> Devices;
		Mapper.GetAllConnectedInputDevices(Devices);
		for (const FInputDeviceId Device : Devices)
		{
			const FPlatformUserId User = Mapper.GetUserForInputDevice(Device);
			int32 Controller = INDEX_NONE;
			if (!User.IsValid() || !Mapper.RemapUserAndDeviceToControllerId(User, Controller, Device) || Controller < 0) continue;
			// The UE 5.8 Windows backend sends force feedback only to this user's latest gamepad.
			if (Subsystem->GetLatestDeviceOfType(User, EHardwareDevicePrimaryType::Gamepad) == Device)
			{
				Out = {User, Device, Controller};
				return true;
			}
		}
		return false;
	}
}

void SKnightCombatHaptics::Construct(const FArguments& Args)
{
	EditingProfile = Args._EditingProfile;
	Load();
	ChildSlot [
		SNew(SBorder).Padding(8)[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1.f)[
				SNew(SSplitter)
				+ SSplitter::Slot().Value(0.68f)[SNew(SScrollBox) + SScrollBox::Slot()[BuildTable()]]
				+ SSplitter::Slot().Value(0.32f)[SNew(SScrollBox) + SScrollBox::Slot()[BuildInspector()]]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(4, 8, 4, 2)[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[
					SNew(STextBlock).AutoWrapText(true).Text_Lambda([this] {
						if (!SaveStatus.IsEmpty()) return SaveStatus;
						return FText::FromString(IsDirty() ? TEXT("저장하지 않은 변경 사항") : TEXT("저장된 전투 진동 프로필"));
					})
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(3, 0)[SNew(SButton).Tag("ReloadProfile").Text(FText::FromString(TEXT("다시 읽기")))
					.OnClicked_Lambda([this] {
						if (!IsDirty() || FMessageDialog::Open(EAppMsgType::YesNo,
							FText::FromString(TEXT("저장하지 않은 변경 사항을 버리고 프로필을 다시 읽을까요?"))) == EAppReturnType::Yes) Load();
						return FReply::Handled();
					})]
				+ SHorizontalBox::Slot().AutoWidth()[SNew(SButton).Tag("SaveProfile").Text(FText::FromString(TEXT("프로필 저장")))
					.IsEnabled_Lambda([this] { return IsDirty(); }).OnClicked_Lambda([this] { Save(); return FReply::Handled(); })]
			]
		]
	];
}

TSharedRef<SWidget> SKnightCombatHaptics::BuildTable()
{
	TSharedRef<SVerticalBox> Table = SNew(SVerticalBox);
	Table->AddSlot().AutoHeight().Padding(4, 6)[SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(114)[SNew(STextBlock).Text(FText::FromString(TEXT("공격")))]]
		+ SHorizontalBox::Slot().FillWidth(1.f)[SNew(STextBlock).Text(FText::FromString(TEXT("한손")))]
		+ SHorizontalBox::Slot().FillWidth(1.f)[SNew(STextBlock).Text(FText::FromString(TEXT("양손")))]];
	for (const FAttackRow& Row : AttackRows)
	{
		Table->AddSlot().AutoHeight().Padding(3, 2)[SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(114)[SNew(STextBlock).Text(FText::FromString(Row.Name))]]
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0,0,4,0)[BuildCell(Row.OneHand)]
			+ SHorizontalBox::Slot().FillWidth(1.f)[BuildCell(Row.TwoHand)]];
	}
	for (const FEventSection& Section : EventSections)
	{
		Table->AddSlot().AutoHeight().Padding(4, 12, 4, 2)[SNew(STextBlock).Text(FText::FromString(Section.Heading))];
		for (const FEventRow& Row : Section.Rows)
		{
			Table->AddSlot().AutoHeight().Padding(3, 2)[SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(0.48f).VAlign(VAlign_Center).Padding(0, 0, 4, 0)[
					SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(Row.Name))]
				+ SHorizontalBox::Slot().FillWidth(0.52f)[BuildCell(Row.Event)]];
		}
	}
	return Table;
}

TSharedRef<SWidget> SKnightCombatHaptics::BuildCell(EEvent Event)
{
	return SNew(SHorizontalBox).IsEnabled_Lambda([this] { return Profile.IsValid(); })
		+ SHorizontalBox::Slot().FillWidth(1.f)[
			SNew(SButton).Tag(FName(*FString::Printf(TEXT("Select_%d"), static_cast<int32>(Event)))).ToolTipText(Title(Event)).OnClicked_Lambda([this, Event] { Select(Event); return FReply::Handled(); })
			.ButtonColorAndOpacity_Lambda([this, Event] { return Selected == Event ? FLinearColor(0.19f, 0.48f, 0.78f) : FLinearColor::White; })
			[SNew(STextBlock).AutoWrapText(true).Text_Lambda([this, Event] {
				const int32 Index = static_cast<int32>(Event);
				if (!Draft.IsValidIndex(Index)) return FText::FromString(TEXT("—"));
				const auto& Entry = Draft[Index];
				if (FKnightCombatHaptics::IsChargeHold(Event))
				{
					return FText::FromString(FString::Printf(TEXT("점점 강해짐  %.2f → %.2f"), Entry.MinStrength, Entry.Strength));
				}
				FString Caption;
				for (const auto& Row : AttackRows)
				{
					const TCHAR* Skill = Event == Row.OneHand ? Row.OneHandName : (Event == Row.TwoHand ? Row.TwoHandName : nullptr);
					if (Skill) { Caption = FString(Skill) + TEXT("\n"); break; }
				}
				Caption += PatternName(Entry.Pattern).ToString();
				Caption += IsChargeImpact(Event) ? FString::Printf(TEXT("  %.2f–%.2f"), Entry.MinStrength, Entry.Strength) : FString::Printf(TEXT("  %.2f"), Entry.Strength);
				return FText::FromString(Caption + FString::Printf(TEXT(" · %.2f초"), Entry.Duration));
			})]]
		+ SHorizontalBox::Slot().AutoWidth()[SNew(SButton).Tag(FName(*FString::Printf(TEXT("Preview_%d"), static_cast<int32>(Event)))).Text(FText::FromString(TEXT("▶")))
			.ToolTipText(FText::Format(FText::FromString(TEXT("{0} 진동 재생")), Title(Event)))
			.OnClicked_Lambda([this, Event] { Select(Event); return Preview(Event); })];
}

TSharedRef<SWidget> SKnightCombatHaptics::BuildInspector()
{
	return SNew(SBorder).Padding(12)[SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[SNew(STextBlock).Text_Lambda([this] { return Title(Selected); })]
		+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock)
			.Visibility_Lambda([this] { return FKnightCombatHaptics::IsChargeHold(Selected) ? EVisibility::Collapsed : EVisibility::Visible; })
			.Text(FText::FromString(TEXT("진동 패턴")))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0,2,0,8)[
			SNew(SComboButton).Tag("Pattern").IsEnabled_Lambda([this] { return Profile.IsValid(); })
			.Visibility_Lambda([this] { return FKnightCombatHaptics::IsChargeHold(Selected) ? EVisibility::Collapsed : EVisibility::Visible; })
			.ButtonContent()[SNew(STextBlock).Text_Lambda([this] { return PatternName(Current().Pattern); })]
			.OnGetMenuContent_Lambda([this] {
				FMenuBuilder Menu(true, nullptr);
				const UEnum* Enum = StaticEnum<EKnightHapticPattern>();
				for (int32 I = 0; I < Enum->NumEnums(); ++I)
				{
					const int64 Value = Enum->GetValueByIndex(I);
					if (Value == Enum->GetMaxEnumValue() || Enum->HasMetaData(TEXT("Hidden"), I)) continue;
					const auto Pattern = static_cast<EKnightHapticPattern>(Value);
					Menu.AddMenuEntry(PatternName(Pattern), FText(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([this, Pattern] {
						StopPreview();
						Draft[static_cast<int32>(Selected)].Pattern = Pattern;
						SaveStatus = FText();
					})));
				}
				return Menu.MakeWidget();
			})]
		+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,6)[SNew(STextBlock).AutoWrapText(true)
			.Visibility_Lambda([this] { return FKnightCombatHaptics::IsChargeHold(Selected) ? EVisibility::Visible : EVisibility::Collapsed; })
			.Text(FText::FromString(TEXT("전투에서는 이 자세의 풀차지 시간에 맞춰 강도가 올라갑니다.")))]
		+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).Tag("MinimumStrength")
			.Visibility_Lambda([this] { return IsChargeImpact(Selected) || FKnightCombatHaptics::IsChargeHold(Selected) ? EVisibility::Visible : EVisibility::Collapsed; })
			[NumberField(TEXT("짧은 해방 강도"), &FKnightHapticSettings::MinStrength, 0.f, 1.f, TEXT("충전 시작 강도"))]]
		+ SVerticalBox::Slot().AutoHeight()[NumberField(TEXT("진동 강도"), &FKnightHapticSettings::Strength, 0.f, 1.f, TEXT("풀차지 직전 강도"))]
		+ SVerticalBox::Slot().AutoHeight()[NumberField(TEXT("지속 시간 (초)"), &FKnightHapticSettings::Duration, 0.f, TNumericLimits<float>::Max(), TEXT("미리보기 시간 (초)"))]
		+ SVerticalBox::Slot().AutoHeight()[SNew(SVerticalBox).Tag("RockDistanceFalloff")
			.Visibility_Lambda([this] { return FKnightCombatHaptics::UsesDistanceFalloff(Selected) ? EVisibility::Visible : EVisibility::Collapsed; })
			+ SVerticalBox::Slot().AutoHeight()[NumberField(TEXT("최대 강도 거리 (m)"), &FKnightHapticSettings::FullStrengthDistanceMeters, 0.f, TNumericLimits<float>::Max(), nullptr, 30.f)]
			+ SVerticalBox::Slot().AutoHeight()[NumberField(TEXT("진동 종료 거리 (m)"), &FKnightHapticSettings::CutoffDistanceMeters, 0.01f, TNumericLimits<float>::Max(), nullptr, 30.f)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)[SNew(STextBlock).Tag("RockDistanceExamples").AutoWrapText(true)
				.Text_Lambda([this] {
					const FKnightHapticSettings& Entry = Current();
					const auto At = [&Entry](float Interval) {
						return FText::AsNumber(FMath::Lerp(Entry.FullStrengthDistanceMeters, Entry.CutoffDistanceMeters, Interval));
					};
					return FText::Format(FText::FromString(TEXT("{0}m · 75%    {1}m · 50%    {2}m · 25%")), At(.25f), At(.5f), At(.75f));
				})]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0,4)[SNew(SVerticalBox).Tag("ImpactChargePreview")
			.Visibility_Lambda([this] { return IsChargeImpact(Selected) ? EVisibility::Visible : EVisibility::Collapsed; })
			+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text_Lambda([this] {
				return FText::Format(FText::FromString(TEXT("미리보기 차지량  {0}%")), FMath::RoundToInt(ChargeAlpha * 100)); })]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SSlider).Value_Lambda([this] { return ChargeAlpha; })
				.OnValueChanged_Lambda([this](float Value) { ChargeAlpha = Value; StopPreview(); })]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0,8)[SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[SNew(SButton).Text(FText::FromString(TEXT("패드로 재생")))
				.IsEnabled_Lambda([this] { return Profile.IsValid(); }).OnClicked_Lambda([this] { return Preview(Selected); })]
			+ SHorizontalBox::Slot().AutoWidth().Padding(4,0)[SNew(SButton).Tag("StopPreview").Text(FText::FromString(TEXT("정지")))
				.IsEnabled_Lambda([this] { return Playback.IsValid(); }).OnClicked_Lambda([this] { StopPreview(); return FReply::Handled(); })]]
		+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).AutoWrapText(true).Text_Lambda([this] { return PreviewStatus; })]
	];
}

TSharedRef<SWidget> SKnightCombatHaptics::NumberField(const TCHAR* Label, float FKnightHapticSettings::* Field, float Minimum, float Maximum, const TCHAR* HoldLabel, float SliderMaximum)
{
	return SNew(SVerticalBox).IsEnabled_Lambda([this] { return Profile.IsValid(); })
		+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text_Lambda([this, Label, HoldLabel] {
			return FText::FromString(HoldLabel && FKnightCombatHaptics::IsChargeHold(Selected) ? HoldLabel : Label);
		})]
		+ SVerticalBox::Slot().AutoHeight().Padding(0,2,0,8)[SNew(SSpinBox<float>).Tag(FName(Label))
			.MinValue(Minimum).MaxValue(Maximum).MinSliderValue(Minimum).MaxSliderValue(FMath::Min(SliderMaximum, Maximum))
			.Delta(0.01f).MaxFractionalDigits(3).Value_Lambda([this, Field] { return Current().*Field; })
			.OnValueChanged_Lambda([this, Field, Minimum, Maximum](float Value) {
				if (!Draft.IsValidIndex(static_cast<int32>(Selected)) || !FMath::IsFinite(Value)) return;
				auto& Entry = Draft[static_cast<int32>(Selected)];
				float NewValue = FMath::Clamp(Value, Minimum, Maximum);
				if (Field == &FKnightHapticSettings::MinStrength) NewValue = FMath::Min(NewValue, Entry.Strength);
				if (Field == &FKnightHapticSettings::FullStrengthDistanceMeters) NewValue = FMath::Min(NewValue, Entry.CutoffDistanceMeters - .01f);
				if (Field == &FKnightHapticSettings::CutoffDistanceMeters) NewValue = FMath::Max(NewValue, Entry.FullStrengthDistanceMeters + .01f);
				if (Entry.*Field == NewValue) return;
				StopPreview();
				Entry.*Field = NewValue;
				if (Field == &FKnightHapticSettings::Strength && (IsChargeImpact(Selected) || FKnightCombatHaptics::IsChargeHold(Selected)))
					Entry.MinStrength = FMath::Min(Entry.MinStrength, NewValue);
				SaveStatus = FText();
			})];
}

const FKnightHapticSettings& SKnightCombatHaptics::Current() const
{
	static const FKnightHapticSettings Empty;
	const int32 Index = static_cast<int32>(Selected);
	return Draft.IsValidIndex(Index) ? Draft[Index] : Empty;
}

void SKnightCombatHaptics::Select(EEvent Event)
{
	if (Selected != Event)
	{
		StopPreview();
		Selected = Event;
	}
}

bool SKnightCombatHaptics::Load()
{
	StopPreview();
	UKnightHapticProfile* Loaded = EditingProfile.IsValid() ? EditingProfile.Get() : FKnightCombatHaptics::LoadProfile();
	if (!Loaded || Loaded->Entries.Num() < static_cast<int32>(EEvent::Count))
	{
		SaveStatus = FText::FromString(TEXT("DA_CombatHaptics 프로필을 읽지 못했습니다. 에셋 경로와 항목 수를 확인하세요."));
		return false;
	}
	Profile.Reset(Loaded);
	Baseline = Loaded->Entries;
	Draft = Baseline;
	SaveStatus = FText();
	return true;
}

bool SKnightCombatHaptics::IsDirty() const
{
	return Profile.IsValid() && !AreEqual(Baseline, Draft);
}

bool SKnightCombatHaptics::Save()
{
	if (!IsDirty()) return true;
	if (!AreEqual(Baseline, Profile->Entries))
	{
		SaveStatus = FText::FromString(TEXT("다른 편집기에서 프로필을 변경했습니다. 다시 읽기를 눌러 현재 값을 확인하세요."));
		return false;
	}
	UPackage* Package = Profile->GetOutermost();
	const bool bWasDirty = Package->IsDirty();
	Profile->Modify();
	Profile->Entries = Draft;
	Profile->MarkPackageDirty();
	if (!UEditorLoadingAndSavingUtils::SavePackages({Package}, false) || Package->IsDirty())
	{
		Profile->Entries = Baseline;
		Package->SetDirtyFlag(bWasDirty);
		SaveStatus = FText::FromString(TEXT("디스크에 저장하지 못했습니다. 파일 권한을 확인하고 다시 저장하세요. 편집값은 이 탭에 남아 있습니다."));
		return false;
	}
	Baseline = Draft;
	SaveStatus = FText::FromString(TEXT("DA_CombatHaptics에 저장했습니다."));
	return true;
}

bool SKnightCombatHaptics::CanCloseTab()
{
	StopPreview();
	if (!IsDirty()) return true;
	const EAppReturnType::Type Answer = FMessageDialog::Open(EAppMsgType::YesNoCancel,
		FText::FromString(TEXT("편집한 전투 진동을 저장한 뒤 닫을까요?")));
	return Answer == EAppReturnType::No || (Answer == EAppReturnType::Yes && Save());
}

void SKnightCombatHaptics::AttachTab(const TSharedRef<SDockTab>& Tab)
{
	OwnerTab = Tab;
	Tab->SetCanCloseTab(SDockTab::FCanCloseTab::CreateSP(this, &SKnightCombatHaptics::CanCloseTab));
	const TWeakPtr<SKnightCombatHaptics> Weak = SharedThis(this);
	Tab->SetOnTabClosed(SDockTab::FOnTabClosedCallback::CreateLambda([Weak](TSharedRef<SDockTab>) {
		if (const auto Editor = Weak.Pin()) Editor->StopPreview();
	}));
}

SKnightCombatHaptics::~SKnightCombatHaptics()
{
	StopPreview();
}

FReply SKnightCombatHaptics::Preview(EEvent Event)
{
	StopPreview();
	if (GEditor && GEditor->PlayWorld)
	{
		PreviewStatus = FText::FromString(TEXT("플레이 세션을 종료하면 편집기에서 패드 미리보기를 사용할 수 있습니다."));
		return FReply::Handled();
	}
	FGamepadRoute Route;
	if (!FindGamepad(Route) || !FSlateApplication::Get().GetInputInterface())
	{
		PreviewStatus = FText::FromString(TEXT("미리보기 패드를 찾지 못했습니다. 연결한 패드의 버튼을 누른 뒤 다시 재생하세요."));
		return FReply::Handled();
	}
	PreviewEffect.Reset(FKnightCombatHaptics::MakeEffect(GetTransientPackage(), Draft[static_cast<int32>(Event)], Event,
		IsChargeImpact(Event) ? ChargeAlpha : 1.f));
	if (!PreviewEffect.IsValid())
	{
		PreviewStatus = FText::FromString(TEXT("진동 강도 또는 재생 시간이 0이어서 미리보기를 재생할 수 없습니다."));
		return FReply::Handled();
	}
	PreviewDevice = Route.Device;
	PreviewController = Route.Controller;
	Playback = MakeUnique<FActiveForceFeedbackEffect>(PreviewEffect.Get(), FForceFeedbackParameters(), Route.User);
	StartedAt = FPlatformTime::Seconds();
	PreviewStatus = FText::Format(FText::FromString(TEXT("패드 {0} · {1} 재생 중")), PreviewController + 1, Title(Event));
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &SKnightCombatHaptics::TickPreview));
	return FReply::Handled();
}

bool SKnightCombatHaptics::TickPreview(float)
{
	const auto Tab = OwnerTab.Pin();
	const bool bSlate = FSlateApplication::IsInitialized();
	IInputInterface* Input = bSlate ? FSlateApplication::Get().GetInputInterface() : nullptr;
	const auto* Devices = UInputDeviceSubsystem::Get();
	const FInputDeviceId Routed = Devices ? Devices->GetLatestDeviceOfType(Playback->PlatformUser, EHardwareDevicePrimaryType::Gamepad) : INPUTDEVICEID_NONE;
	const bool bConnected = bSlate && FSlateApplication::Get().IsGamepadAttached() &&
		IPlatformInputDeviceMapper::Get().GetInputDeviceConnectionState(PreviewDevice) == EInputDeviceConnectionState::Connected &&
		IPlatformInputDeviceMapper::Get().GetUserForInputDevice(PreviewDevice) == Playback->PlatformUser &&
		Routed == PreviewDevice;
	// Floating nomad tabs can be visualized as major tabs, which the global active-tab tracker deliberately excludes.
	const bool bActiveTab = bSlate && Tab && Tab->IsForeground() && (Tab->IsActive() ||
		(Tab->GetVisualTabRole() == ETabRole::MajorTab && FSlateApplication::Get().FindWidgetWindow(Tab.ToSharedRef()) == FSlateApplication::Get().GetActiveTopLevelWindow()));
	const float Time = static_cast<float>(FPlatformTime::Seconds() - StartedAt);
	if (!Input || !bConnected || !bActiveTab || !FSlateApplication::Get().IsActive() ||
		(GEditor && GEditor->PlayWorld) || !PreviewEffect.IsValid() || Time >= PreviewEffect->Duration)
	{
		// This ticker returns false below. Do not synchronously remove a ticker from its own callback.
		Ticker.Reset();
		StopPreview();
		if (!bConnected) PreviewStatus = FText::FromString(TEXT("패드 연결이 끊겨 재생을 멈췄습니다."));
		return false;
	}
	FForceFeedbackValues Values;
	Playback->PlayTime = Time;
	Playback->GetValues(Values);
	Input->SetForceFeedbackChannelValues(PreviewController, Values);
	return true;
}

void SKnightCombatHaptics::StopPreview()
{
	if (Ticker.IsValid())
	{
		FTSTicker::RemoveTicker(Ticker);
		Ticker.Reset();
	}
	if (Playback)
	{
		if (FSlateApplication::IsInitialized())
		{
			if (IInputInterface* Input = FSlateApplication::Get().GetInputInterface())
				Input->SetForceFeedbackChannelValues(PreviewController, FForceFeedbackValues());
		}
		PreviewStatus = FText();
		Playback.Reset();
	}
	PreviewDevice = INPUTDEVICEID_NONE;
	PreviewController = INDEX_NONE;
	PreviewEffect.Reset();
}
