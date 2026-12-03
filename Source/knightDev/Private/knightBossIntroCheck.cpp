// Opt-in real-map cinematic probe. Seeds prerequisite records only in an explicitly isolated profile.
#if WITH_EDITOR
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "Raid/knightRaidGameMode.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidIntroDirector.h"
#include "Raid/knightRaidIntroTrigger.h"
#include "knightCharacter.h"
#include "Components/SphereComponent.h"
#include "Components/CapsuleComponent.h"
#include "CineCameraActor.h"
#include "CineCameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "knightLandingRecording.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Foundation/knightUISubsystem.h"
#include "ViewModels/knightVM_BossStatus.h"
#include "Raid/knightRaidIntroLetterbox.h"
#include "Raid/knightRaidDefinition.h"
#include "Raid/knightRaidIntroDefinition.h"
#include "Components/AudioComponent.h"
#include "UObject/UObjectIterator.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDefinition.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystemComponent.h"
#include "GameplayEffect.h"
#include "AbilitySystemGlobals.h"
#include "AIController.h"
#include "BrainComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "HUD/knightHUDLayout.h"
#include "Screens/knightPauseMenu.h"
#include "InputKeyEventArgs.h"
#include "System/knightGameplayTags.h"
#include "knightPlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Tutorial/KnightTutorialGameMode.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/App.h"
#include "LoadingScreenManager.h"
#include "UnrealClient.h"

namespace KnightBossIntroCheck
{
struct FRun
{
	TWeakObjectPtr<UGameInstance> GI;
	FString Out, BaseOut, Quest, Mode, Report, FrameTimes;
	int32 MatrixIndex=0;
	bool bTutorialPrepared=false;
	int32 Step=0, Round=0, Checks=0, Failures=0, ShotIndex=0, Frame=0;
	double Deadline=0, Next=0;
	float LastCapture=-1.f, InitialHealth=0.f;
	bool bCheckedAudio=false;
	TWeakObjectPtr<AknightMonsterCharacterBase> Boss;
	TWeakObjectPtr<AknightRaidIntroTrigger> Trigger;
	FVector PlayerStart, WaitingBossLocation;
	bool bCheckedFlight = false;
	bool bCheckedRise = false, bCheckedLanding = false;
	bool bSentSkip = false;
	bool bSampledBeforeIntro = false;
	int32 InputStep = 0;
	double InputAt = 0.;
	FVector ReturnedLocation;
	bool bCapturedHold = false;
	bool IsInputCheck() const { return Mode == TEXT("InputCheck"); }

	static void SendKey(UGameInstance& Instance, FKey Key, EInputEvent Event)
	{
		UGameViewportClient* Viewport = Instance.GetGameViewportClient();
		const FInputDeviceId Device = FInputDeviceId::CreateFromInternalId(0);
		Viewport->InputKey(FInputKeyEventArgs::CreateSimulated(Key, Event, Event == IE_Released ? 0.f : 1.f,
			-1, Device, Key.IsGamepadKey(), Viewport->Viewport));
	}

	bool CheckEntranceInput(UWorld& World, AknightPlayerController& Player, AknightRaidGameMode& Raid, AknightRaidGameState& State)
	{
		auto Send = [this](FKey Key, EInputEvent Event) { SendKey(*GI.Get(), Key, Event); };
		const double Now = FPlatformTime::Seconds();
		const FKey SkipKey = Round == 3 ? EKeys::Gamepad_Special_Right : EKeys::Escape;
		const bool bSkip = Round >= 2;
		const bool bHoldW = Round % 2 != 0;
		const bool bIntro = Raid.IsBossEntranceBlocking();
		APawn* Pawn = Player.GetPawn();
		if (InputStep == 0)
		{
			bCapturedHold = false;
			Report += FString::Printf(TEXT("INPUT round %d skip=%d holdW=%d\n"), Round, bSkip, bHoldW);
			Check(bIntro && Player.IsMoveInputIgnored() && Player.IsLookInputIgnored(), TEXT("real approach entered cinematic with input blocked"));
			if (!bHoldW) Send(EKeys::W, IE_Released);
			InputAt = Now;
			InputStep = 1;
		}
		if (bIntro && InputStep == 1 && Now - InputAt >= .30)
		{
			Send(SkipKey, IE_Pressed);
			Send(SkipKey, IE_Released);
			InputAt = Now;
			InputStep = 2;
		}
		else if (bIntro && InputStep == 2 && Now - InputAt >= .20)
		{
			Check(bIntro && State.IsIntroPlaying() && !World.IsPaused(), TEXT("short skip key tap left cinematic playing"));
			Send(SkipKey, IE_Pressed);
			InputAt = Now;
			InputStep = 3;
		}
		else if (bIntro && InputStep == 3 && Now - InputAt >= .5)
		{
			const float Progress = Player.GetBossEntranceSkipProgress();
			Check(Progress >= .4f && Progress < .85f, TEXT("partial hold builds progress without completing"));
			Send(SkipKey, IE_Released);
			Check(Player.GetBossEntranceSkipProgress() == 0.f, TEXT("skip key release resets hold progress"));
			InputAt = Now;
			InputStep = 4;
		}
		else if (bIntro && InputStep == 4 && Now - InputAt >= 1.05)
		{
			Check(State.IsIntroPlaying() && State.GetElapsedRaidTime() == 0.f, TEXT("half hold released and did not skip"));
			if (bSkip)
			{
				UE_LOG(LogTemp, Display, TEXT("BossIntroCheck full skip key hold begins round=%d"), Round);
				Send(SkipKey, IE_Pressed);
				InputAt = Now;
			}
			InputStep = 5;
		}
		if (bIntro)
		{
			if (bHoldW) Send(EKeys::W, IE_Repeat);
			if (bSkip && InputStep == 5)
			{
				Send(SkipKey, IE_Repeat);
				if (!bCapturedHold && Now - InputAt >= .44)
				{
					bCapturedHold = true;
					if (Round == 2) FScreenshotRequest::RequestScreenshot(Out / TEXT("skip keyHold.png"), true, false);
				}
			}
			return true;
		}
		if (InputStep < 6)
		{
			const double HoldToReturn = Now - InputAt;
			Check(InputStep == 5 && (!bSkip || (HoldToReturn >= 1. && HoldToReturn < 3.)),
				TEXT("returned only after normal ending or full one-second hold"));
			if (bSkip) Report += FString::Printf(TEXT("Hold to camera return: %.3fs\n"), HoldToReturn);
			TArray<UUserWidget*> HUD, Bars;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(&World, HUD, UknightHUDLayout::StaticClass(), false);
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(&World, Bars, UknightRaidIntroLetterbox::StaticClass(), true);
			const auto* AI = Cast<AAIController>(Boss->GetController());
			Check(!State.IsIntroPlaying() && Player.GetViewTarget() == Pawn && !Player.IsMoveInputIgnored() && !Player.IsLookInputIgnored()
				&& !World.IsPaused() && HUD.Num() && HUD[0]->IsVisible() && Bars.IsEmpty() && AI && AI->GetBrainComponent()->IsRunning(),
				TEXT("camera HUD input and combat AI restored"));
			ReturnedLocation = Pawn->GetActorLocation();
			Send(EKeys::RightShift, IE_Pressed);
			Send(EKeys::RightShift, IE_Released);
			InputAt = Now;
			InputStep = 6;
			return true;
		}
		if (InputStep == 6)
		{
			if (bHoldW) Send(EKeys::W, IE_Repeat);
			if (bSkip) Send(SkipKey, IE_Repeat);
			if (Now - InputAt < .32) return true;
			const double Distance = FVector::Dist2D(ReturnedLocation, Pawn->GetActorLocation());
			Report += FString::Printf(TEXT("After unrelated key: displacement %.2f cm, W down=%d\n"), Distance, Player.IsInputKeyDown(EKeys::W));
			Check(Distance < 3. && !Player.IsInputKeyDown(EKeys::W) && !World.IsPaused(), TEXT("neutral after return and unrelated key, including held repeats"));
			Check(State.GetElapsedRaidTime() > 0.f && !Raid.TryStartBossEntrance(Trigger.Get(), Cast<AknightCharacter>(Pawn)),
				TEXT("raid clock starts and approach cannot restart intro"));
			if (bHoldW) Send(EKeys::W, IE_Released);
			if (bSkip) Send(SkipKey, IE_Released);
			Send(EKeys::W, IE_Pressed);
			InputAt = Now;
			InputStep = 7;
			return true;
		}
		if (InputStep == 7 && Now - InputAt >= .3)
		{
			Check(FVector::Dist2D(ReturnedLocation, Pawn->GetActorLocation()) > 20., TEXT("new W press restored movement"));
			Send(EKeys::W, IE_Released);
			Send(SkipKey, IE_Pressed);
			Send(SkipKey, IE_Released);
			InputAt = Now;
			InputStep = 8;
		}
		if (InputStep == 8 && Now - InputAt >= .3)
		{
			Check(World.IsPaused(), TEXT("fresh skip key press opens normal pause"));
			if (++Round == 4) return Finish();
			InputStep = 0;
			Raid.RequestReturnToLobby();
			Step = 5;
		}
		return true;
	}
	bool ExpectsAutomaticEntrance() const
	{
		return Quest == TEXT("Quest_0001") || Quest == TEXT("Quest_Janyeol_Hard")
			|| Quest == TEXT("Quest_0002") || Quest == TEXT("Quest_Janhyang_Hard");
	}
	bool IsBossPresented() const
	{
		if (!Boss.IsValid()) return false;
		const auto* Mesh = Boss->GetMesh();
		bool bVisible = !Boss->IsHidden() && Mesh->GetVisibleFlag() && !Mesh->bHiddenInGame;
		UE_LOG(LogTemp, Display, TEXT("BossIntroCheck presentation %s hidden=%d meshVisible=%d meshHidden=%d targetable=%d collision=%d"),
			*Boss->GetName(), Boss->IsHidden(), Mesh->GetVisibleFlag(), Mesh->bHiddenInGame, Boss->IsTargetable(), Boss->GetActorEnableCollision());
		TArray<AActor*> AttachedActors;
		Boss->GetAttachedActors(AttachedActors, true, true);
		for (const AActor* Actor : AttachedActors)
			if (Actor->IsHidden()) UE_LOG(LogTemp, Display, TEXT("BossIntroCheck hidden attached actor: %s"), *Actor->GetClass()->GetName());
		TArray<USceneComponent*> Children;
		Boss->GetRootComponent()->GetChildrenComponents(true, Children);
		for (const auto* Child : Children)
		{
			const auto* Attachment = Cast<UMeshComponent>(Child);
			if (!Attachment || Attachment == Mesh || !Attachment->GetVisibleFlag()) continue;
			const auto* Defaults = CastChecked<UMeshComponent>(Attachment->GetArchetype());
			if (Defaults->bHiddenInGame) continue;
			bVisible &= !Attachment->bHiddenInGame && !Attachment->GetOwner()->IsHidden();
			UE_LOG(LogTemp, Display, TEXT("BossIntroCheck attached mesh %s hidden=%d owner=%s hidden=%d"),
				*Attachment->GetName(), Attachment->bHiddenInGame, *Attachment->GetOwner()->GetName(), Attachment->GetOwner()->IsHidden());
		}
		return bVisible;
	}
	FString Trajectory;
	TWeakObjectPtr<ACineCameraActor> SideCamera;
	FTransform Final;
	FKnightLandingRecording Recording;
	bool bMovie = false;
	TSet<TWeakObjectPtr<UAudioComponent>> LandingVoices;
	TSet<TWeakObjectPtr<UNiagaraComponent>> DustBursts;
	float LastShotTime = 0.f;
	int32 LandingShot = 0;
	bool bObservedShoulder = false;
	FVector ApproachPosition, ApproachForward, FirstApproachEndpoint;
	double OpeningYaw = 0., PreviousYaw = 0., PreviousHeight = 0., DescentAngle = 0., MaxYawRate = 0., SettledYawError = 0., SettledDrift = 0., MinMeshDot = 1.;
	double MinMuzzleAim = 1., WorstAimTime = 0., WorstHeadTime = 0.;
	double CameraBaseline = 0., MaxDip = 0., RecoveredHeightError = 0.;
	int32 Downbeats = 0;
	int32 RoarFrames = 0, CroppedRoarFrames = 0, SettledRoarFrames = 0;
	double MinRoarPitch = 90., MaxRoarPitch = -90., MaxRoarAimError = 0.;
	float FirstCroppedRoar = -1.f;
	bool bDeepInDip = false, bObservedCameraRecovery = false;
	int32 TurningFrames = 0, SettledSamples = 0;
	struct FFlightSample { double Time; FVector Position; };
	TArray<FFlightSample> AirSamples;
	TWeakObjectPtr<UAnimationAsset> PreviousPose;
	int32 OpeningStarts = 0, OpeningRewinds = 0;
	float PreviousOpeningTime = -1.f, FirstOpeningTime = -1.f, LastOpeningTime = -1.f;
	bool bObservedFlightClip = false, bObservedRoarClip = false;
	int32 ReturningPoseFrames = 0, ReturningCoiledFrames = 0, BattleReadyFrames = 0;
	double HandoffMinHeadTailDistance = BIG_NUMBER;
	int32 TakeoffFrames = 0, CroppedTakeoffFrames = 0;
	double TopTakeoffUV = 1., BottomTakeoffUV = 0.;
	FName HighestTakeoffBone, LowestTakeoffBone;
	float HighestTakeoffTime = 0.f, LowestTakeoffTime = 0.f;
	FString PoseWitness = TEXT("round,world_s,intro_s,phase,asset,clip_s,capsule_x,capsule_y,capsule_z,pelvis_z,head_forward,head_side,head_z,tail_side,hind_l_z,hind_r_z,front_l_z,front_r_z,hind_l_floor,hind_r_floor,front_l_floor,front_r_floor\n");
	FString BattleLog = TEXT("round,world_s,combat_s,source,asset\n");
	double BattleStart = 0.;
	TSet<FString> PreviousBattleAssets, CombatAttackClasses;
	int32 CombatSamples = 0, EquipCombatSamples = 0;

	void ObserveIntroPose(const UknightRaidIntroDefinition& Track)
	{
		auto* Anim = Cast<UAnimSingleNodeInstance>(Boss->GetMesh()->GetAnimInstance());
		if (!Anim) return;
		UAnimationAsset* Asset = Anim->GetCurrentAsset();
		if (Track.Opening && Asset == Track.Opening)
		{
			const float PoseTime = Anim->GetCurrentTime();
			if (Asset != PreviousPose.Get()) ++OpeningStarts;
			else if (PoseTime + .01f < PreviousOpeningTime) ++OpeningRewinds;
			if (FirstOpeningTime < 0.f) FirstOpeningTime = PoseTime;
			PreviousOpeningTime = LastOpeningTime = PoseTime;
		}
		bObservedFlightClip |= Asset == Track.Flight;
		bObservedRoarClip |= Asset == Track.Roar;
		PreviousPose = Asset;
	}

	void SamplePoseWitness(float IntroTime, const TCHAR* Phase, bool bProbeStairs)
	{
		auto* Mesh = Boss->GetMesh();
		const FVector Capsule = Boss->GetActorLocation();
		const FVector Forward = Boss->GetActorForwardVector(), Right = Boss->GetActorRightVector();
		const FVector Pelvis = Mesh->GetSocketLocation(TEXT("pelvis"));
		const FVector Head = Mesh->GetSocketLocation(TEXT("head")) - Pelvis;
		const FVector Tail = Mesh->GetSocketLocation(TEXT("tail_05")) - Pelvis;
		// The known perched Stand brings these sockets within 15 cm; the zero-speed combat
		// pose separates them by over 14 m. Measure the visible shape as well as the asset.
		if (FCString::Strcmp(Phase, TEXT("return")) == 0 || (IntroTime < 0.f && Boss->GetWorld()->GetTimeSeconds() - BattleStart < .20))
			HandoffMinHeadTailDistance = FMath::Min(HandoffMinHeadTailDistance, FVector::Dist2D(Head, Tail));
		auto* Single = Cast<UAnimSingleNodeInstance>(Mesh->GetAnimInstance());
		PoseWitness += FString::Printf(TEXT("%d,%.6f,%.6f,%s,%s,%.4f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f"),
			Round, Boss->GetWorld()->GetTimeSeconds(), IntroTime, Phase,
			Single ? *GetNameSafe(Single->GetCurrentAsset()) : *GetNameSafe(Mesh->GetAnimClass()),
			Single ? Single->GetCurrentTime() : -1.f, Capsule.X, Capsule.Y, Capsule.Z, Pelvis.Z,
			Head.Dot(Forward), Head.Dot(Right), Head.Z, Tail.Dot(Right));
		const FName Toes[] = {TEXT("hind_toe_01_02_L"), TEXT("hind_toe_01_02_R"), TEXT("front_toe_01_02_L"), TEXT("front_toe_01_02_R")};
		FString Floors;
		for (FName Bone : Toes)
		{
			const FVector Toe = Mesh->GetSocketLocation(Bone);
			PoseWitness += FString::Printf(TEXT(",%.2f"), Toe.Z);
			FHitResult Hit;
			FCollisionQueryParams Query(SCENE_QUERY_STAT(IntroStairContact), true, Boss.Get());
			bool bFloor = false;
			if (bProbeStairs)
			{
				const FVector Start = Toe + FVector(0,0,120.), End = Toe - FVector(0,0,3000.);
				const FCollisionObjectQueryParams GroundObjects(ECC_WorldStatic);
				bFloor = Boss->GetWorld()->LineTraceSingleByObjectType(Hit, Start, End, GroundObjects, Query);
				if (!bFloor)
				{
					Query.bTraceComplex = false;
					bFloor = Boss->GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Pawn, Query);
				}
			}
			Floors += bFloor ? FString::Printf(TEXT(",%.2f"), Hit.ImpactPoint.Z) : TEXT(",");
		}
		PoseWitness += Floors + TEXT("\n");
	}

	void SampleTakeoffFraming(APlayerController& Player, float Time)
	{
		int32 Width, Height;
		Player.GetViewportSize(Width, Height);
		const double Matte = FMath::Max(0., .5 * (1. - Width / (2.39 * Height)));
		bool bCropped = false;
		const auto* Mesh = Boss->GetMesh();
		const FName Anchors[] = {
			TEXT("head"), TEXT("front_toe_01_02_L"), TEXT("front_toe_01_02_R"), TEXT("hind_toe_01_02_L"), TEXT("hind_toe_01_02_R"),
			TEXT("wing_hook_02_L"), TEXT("wing_hook_02_R"), TEXT("wing_finger_01_04_L"), TEXT("wing_finger_01_04_R"),
			TEXT("wing_finger_02_03_L"), TEXT("wing_finger_02_03_R"), TEXT("wing_finger_03_03_L"), TEXT("wing_finger_03_03_R"),
			TEXT("wing_finger_04_03_L"), TEXT("wing_finger_04_03_R") };
		for (const FName Bone : Anchors)
		{
			if (Mesh->GetBoneIndex(Bone) == INDEX_NONE) continue;
			FVector2D Point;
			if (!Player.ProjectWorldLocationToScreen(Mesh->GetSocketLocation(Bone), Point)) { bCropped = true; continue; }
			Point /= FVector2D(Width, Height);
			if (Point.Y < TopTakeoffUV) { TopTakeoffUV = Point.Y; HighestTakeoffBone = Bone; HighestTakeoffTime = Time; }
			if (Point.Y > BottomTakeoffUV) { BottomTakeoffUV = Point.Y; LowestTakeoffBone = Bone; LowestTakeoffTime = Time; }
			bCropped |= Point.X < 0. || Point.X > 1. || Point.Y < Matte || Point.Y > 1. - Matte;
		}
		++TakeoffFrames;
		if (bCropped) ++CroppedTakeoffFrames;
	}

	void CheckAirPath(const UknightRaidIntroDefinition& Track)
	{
		if (AirSamples.Num() < 6) { Check(false, TEXT("flight sampled across takeoff, apex and descent")); return; }
		int32 Apex = 0;
		for (int32 I = 1; I < AirSamples.Num(); ++I)
			if (AirSamples[I].Position.Z > AirSamples[Apex].Position.Z) Apex = I;
		if (Apex < 2 || Apex + 2 >= AirSamples.Num()) { Check(false, TEXT("sampled airborne apex between both endpoints")); return; }
		const FVector Along = (Final.GetLocation() - WaitingBossLocation).GetSafeNormal2D();
		const double Rise = AirSamples[Apex].Position.Z - WaitingBossLocation.Z;
		double EarlyXY = 0., DownReverseXY = 0., DownRise = 0., MinCrestSpeed = BIG_NUMBER, WorstTurn = 0.;
		int32 EarlySamples = 0, DescentSamples = 0;
		FVector PriorVelocity = FVector::ZeroVector;
		for (int32 I = 1; I < AirSamples.Num(); ++I)
		{
			const auto& Here = AirSamples[I];
			const auto& Before = AirSamples[I-1];
			const FVector Delta = Here.Position - Before.Position;
			const FVector Velocity = Delta / (Here.Time - Before.Time);
			if (I < Apex && Here.Position.Z - WaitingBossLocation.Z <= Rise * Track.VerticalRiseFraction)
			{
				EarlyXY = FMath::Max(EarlyXY, FVector::Dist2D(Here.Position, WaitingBossLocation));
				++EarlySamples;
			}
			if (FMath::Abs(I - Apex) <= 2 && !PriorVelocity.IsNearlyZero())
			{
				MinCrestSpeed = FMath::Min(MinCrestSpeed, Velocity.Size());
				WorstTurn = FMath::Max(WorstTurn, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(
					PriorVelocity.GetSafeNormal().Dot(Velocity.GetSafeNormal()), -1., 1.))));
			}
			if (I > Apex)
			{
				DownReverseXY = FMath::Max(DownReverseXY, -Delta.Dot(Along));
				DownRise = FMath::Max(DownRise, Delta.Z);
				++DescentSamples;
			}
			PriorVelocity = Velocity;
		}
		const double ApexXY = FVector::Dist2D(AirSamples[Apex].Position, WaitingBossLocation);
		Report += FString::Printf(TEXT("Flight round=%d measured_apex_air_s=%.3f rise_cm=%.1f early_samples=%d early_xy_max_cm=%.2f apex_xy_cm=%.2f crest_min_cm_s=%.2f crest_max_frame_turn_deg=%.2f descent_samples=%d descent_reverse_xy_cm=%.2f descent_reascent_cm=%.2f\n"),
			Round, AirSamples[Apex].Time, Rise, EarlySamples, EarlyXY, ApexXY, MinCrestSpeed, WorstTurn, DescentSamples, DownReverseXY, DownRise);
		Check(EarlySamples >= 2 && EarlyXY < 3. && FMath::Abs(Rise - Track.JumpHeight) < .03 * Track.JumpHeight,
			TEXT("actual capsule climbs vertically to the configured release height and attains the authored apex"));
		Check(ApexXY > 20. && MinCrestSpeed > 50. && WorstTurn < 50.,
			TEXT("capsule has forward displacement at the apex and measured velocity turns continuously through it"));
		Check(DescentSamples >= 3 && DownReverseXY < 2. && DownRise < 2.,
			TEXT("capsule descends toward the battle zone without backward steps or upward rebounds"));
	}


	void ObserveBattle(const UknightRaidIntroDefinition& Track, double WorldTime)
	{
		UAnimInstance* Anim = Boss->GetMesh()->GetAnimInstance();
		if (!Anim) return;
		TSet<FString> Current;
		bool bEquip = false;
		auto Observe = [&](const TCHAR* Source, const UObject* Object)
		{
			if (!Object) return;
			const FString Name = Object->GetName();
			const FString Entry = FString(Source) + TEXT(",") + Object->GetPathName();
			if (!Current.Contains(Entry) && !PreviousBattleAssets.Contains(Entry))
				BattleLog += FString::Printf(TEXT("%d,%.6f,%.6f,%s\n"), Round, WorldTime, WorldTime - BattleStart, *Entry);
			Current.Add(Entry);
			bEquip |= Object == Track.Opening || Name.Contains(TEXT("Heukgwan_Equip"));
		};
		for (const auto* Playback : Anim->MontageInstances)
		{
			if (!Playback || !Playback->IsActive() || !Playback->Montage) continue;
			Observe(TEXT("montage"), Playback->Montage);
			for (const auto& Slot : Playback->Montage->SlotAnimTracks)
				if (const FAnimSegment* Segment = Slot.AnimTrack.GetSegmentAtTime(Playback->GetPosition()))
					Observe(TEXT("montage_sequence"), Segment->GetAnimReference());
		}
		auto ReadPlayers = [&](const TArray<FAnimTickRecord>& Players)
		{
			for (const auto& Tick : Players)
				if (Tick.EffectiveBlendWeight > .001f) Observe(TEXT("graph"), Tick.SourceAsset);
		};
		ReadPlayers(Anim->GetUngroupedActivePlayersRead());
		for (const auto& Group : Anim->GetSyncGroupMapRead()) ReadPlayers(Group.Value.ActivePlayers);
		if (auto* Single = Cast<UAnimSingleNodeInstance>(Anim)) Observe(TEXT("single"), Single->GetCurrentAsset());
		for (const auto& Spec : Boss->GetAbilitySystemComponent()->GetActivatableAbilities())
		{
			if (!Spec.IsActive() || !Spec.Ability) continue;
			Observe(TEXT("ability"), Spec.Ability->GetClass());
			if (Spec.Ability->IsA<UknightGameplayAbility_MonsterAttack>())
				CombatAttackClasses.Add(Spec.Ability->GetClass()->GetName());
		}
		++CombatSamples;
		EquipCombatSamples += bEquip;
		PreviousBattleAssets = MoveTemp(Current);
	}

	void MeasureApproach(const ACharacter& Player, const UknightRaidIntroDefinition& Track)
	{
		ApproachPosition = Player.GetActorLocation();
		ApproachForward = Player.GetActorForwardVector().GetSafeNormal2D();
		const FVector End = Final.GetLocation();
		const FVector Offset = End - ApproachPosition;
		const double Ahead = FVector::DotProduct(Offset, ApproachForward);
		const double Side = FVector::DotProduct(Offset, FVector::CrossProduct(FVector::UpVector, ApproachForward));
		const auto* Capsule = Boss->GetCapsuleComponent();
		const double Gap = Offset.Size2D() - Capsule->GetScaledCapsuleRadius() - Player.GetCapsuleComponent()->GetScaledCapsuleRadius();
		const double FacingError = FMath::Abs(FMath::FindDeltaAngleDegrees(Final.Rotator().Yaw, (-Offset).Rotation().Yaw));
		FHitResult Floor;
		FCollisionQueryParams Query(SCENE_QUERY_STAT(BossIntroTargetFloor), true, Boss.Get());
		Query.AddIgnoredActor(&Player);
		const bool bHit = Player.GetWorld()->LineTraceSingleByChannel(Floor, End + FVector::UpVector * 200.,
			End - FVector::UpVector * (Capsule->GetScaledCapsuleHalfHeight() + 200.), ECC_Visibility, Query);
		const double Clearance = End.Z - Capsule->GetScaledCapsuleHalfHeight() - Floor.ImpactPoint.Z;
		Report += FString::Printf(TEXT("Player landing round=%d pawn=%s forward=%s endpoint=%s ahead=%.2f side=%.2f capsule_gap=%.2f floor_clearance=%.2f target_yaw=%.2f facing_error=%.2f\n"),
			Round, *ApproachPosition.ToString(), *ApproachForward.ToString(), *End.ToString(), Ahead, Side, Gap, Clearance, Final.Rotator().Yaw, FacingError);
		Check(FMath::Abs(Ahead - Track.LandingPlayerDistance) < 100. && FMath::Abs(Side) < 100. && Gap > 0.,
			TEXT("landing at the configured distance in the entry pawn's forward direction leaves clearance between both capsules"));
		Check(bHit && Boss->GetCharacterMovement()->IsWalkable(Floor) && FMath::Abs(Clearance) < 35.,
			TEXT("planned boss capsule rests on the actual walkable arena floor"));
		Check(FacingError <= 2., TEXT("planned combat yaw faces the player"));
		if (Round == 0) FirstApproachEndpoint = End;
		else if (Round == 1) Check(FVector::Dist2D(End, FirstApproachEndpoint) > 100., TEXT("changing approach direction resolves a new landing for this attempt"));
		else Check(FVector::Dist2D(End, FirstApproachEndpoint) <= 50., TEXT("repeating the first approach resolves its original landing on the skipped attempt"));
		OpeningYaw = PreviousYaw = Boss->GetActorRotation().Yaw;
		PreviousHeight = Boss->GetActorLocation().Z;
		DescentAngle = MaxYawRate = SettledYawError = SettledDrift = 0.;
		MinMeshDot = 1.;
		MinMuzzleAim = 1.;
		WorstAimTime = WorstHeadTime = CameraBaseline = MaxDip = RecoveredHeightError = 0.;
		Downbeats = 0;
		RoarFrames = CroppedRoarFrames = SettledRoarFrames = 0;
		MinRoarPitch = 90.; MaxRoarPitch = -90.; MaxRoarAimError = 0.;
		FirstCroppedRoar = -1.f;
		bDeepInDip = bObservedCameraRecovery = false;
		TurningFrames = SettledSamples = 0;
	}

	void ObserveLanding(AknightPlayerController& Player, const UknightRaidIntroDefinition& Track, const AknightRaidIntroDirector& Intro)
	{
		const float Time = Intro.GetPresentationTime();
		const float Impact = Track.CloseDuration + Track.LandingTime();
		const float Roar = Track.CloseDuration + Track.TravelDuration();
		const double Yaw = Boss->GetActorRotation().Yaw;
		const double DeltaYaw = FMath::Abs(FMath::FindDeltaAngleDegrees(PreviousYaw, Yaw));
		if (!bSentSkip && Time > LastShotTime && Time <= Impact)
		{
			if (Boss->GetActorLocation().Z < PreviousHeight && DeltaYaw > .02)
			{
				++TurningFrames;
				DescentAngle += DeltaYaw;
			}
			MaxYawRate = FMath::Max(MaxYawRate, DeltaYaw / (Time - LastShotTime));
		}
		PreviousYaw = Yaw;
		PreviousHeight = Boss->GetActorLocation().Z;
		const auto* Character = CastChecked<ACharacter>(Player.GetPawn());
		const double HalfHeight = Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		const double EyeZ = Player.GetViewTarget()->GetActorLocation().Z;
		if (Time < Impact) CameraBaseline = EyeZ;
		else if (!bSentSkip && Time < Roar)
		{
			const double Dip = CameraBaseline - EyeZ;
			MaxDip = FMath::Max(MaxDip, Dip);
			const bool bNowDeep = Dip > .5 * Track.LandingShake;
			if (bNowDeep && !bDeepInDip) ++Downbeats;
			bDeepInDip = bNowDeep;
			if (Time > Impact + Track.LandingShakeDuration + .025 && Intro.IsLandingCameraWide())
			{
				const double Unshaken = Character->GetActorLocation().Z - HalfHeight + Track.ShoulderOffset.Z;
				RecoveredHeightError = FMath::Max(RecoveredHeightError, FMath::Abs(EyeZ - Unshaken));
				bObservedCameraRecovery = true;
			}
		}
		if (!bSentSkip && Time >= Impact && Time < Roar + Track.RoarDuration)
		{
			const FTransform Head = Boss->GetMesh()->GetSocketTransform(Track.HeadBone);
			const FVector Body = (Head.GetLocation() - Boss->GetMesh()->GetSocketLocation(TEXT("pelvis"))).GetSafeNormal2D();
			const FVector ToPlayer = (Player.GetPawn()->GetActorLocation() - Boss->GetActorLocation()).GetSafeNormal2D();
			const double BodyDot = FVector::DotProduct(Body, ToPlayer);
			if (BodyDot < MinMeshDot) { MinMeshDot = BodyDot; WorstHeadTime = Time; }
			// Centroid of the 25 foremost midline upper-jaw vertices weighted >=80% to head in SK_Heukgwan LOD0, in head bind space.
			const FVector Muzzle = Head.TransformPosition(FVector(.153791, -.239060, 24.094702));
			const FVector UpperTorso = Character->GetActorLocation() + FVector::UpVector * (.65 * HalfHeight);
			const double AimDot = FVector::DotProduct((Muzzle - Head.GetLocation()).GetSafeNormal(), (UpperTorso - Head.GetLocation()).GetSafeNormal());
			if (AimDot < MinMuzzleAim) { MinMuzzleAim = AimDot; WorstAimTime = Time; }
			if (Time >= Roar)
			{
				const auto* View = Player.GetViewTarget();
				if (Intro.IsRoarCameraSettled())
				{
					++SettledRoarFrames;
					const FVector ToMark = (Final.TransformPositionNoScale(Track.RoarAimOffset) - View->GetActorLocation()).GetSafeNormal();
					const double Pitch = View->GetActorRotation().Pitch;
					MinRoarPitch = FMath::Min(MinRoarPitch, Pitch);
					MaxRoarPitch = FMath::Max(MaxRoarPitch, Pitch);
					MaxRoarAimError = FMath::Max(MaxRoarAimError, FMath::RadiansToDegrees(FMath::Acos(
						FMath::Clamp(ToMark.Dot(View->GetActorForwardVector()), -1., 1.))));
				}
				int32 Width, Height;
				Player.GetViewportSize(Width, Height);
				const double Matte = FMath::Max(0., (Height - Width / 2.39) * .5);
				auto InsideFrame = [&](const FVector& Target)
				{
					FVector2D P;
					return Player.ProjectWorldLocationToScreen(Target, P) && P.X >= 0. && P.X <= Width
						&& P.Y >= Matte && P.Y <= Height - Matte;
				};
				++RoarFrames;
				if (!InsideFrame(UpperTorso) || !InsideFrame(Head.GetLocation()))
				{
					if (CroppedRoarFrames == 0) FirstCroppedRoar = Time;
					++CroppedRoarFrames;
				}
			}
			SettledDrift = FMath::Max(SettledDrift, FVector::Dist(Final.GetLocation(), Boss->GetActorLocation()));
			SettledYawError = FMath::Max(SettledYawError, FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw, Final.Rotator().Yaw)));
			++SettledSamples;
		}
		const int32 PreviousSounds = LandingVoices.Num(), PreviousBursts = DustBursts.Num();
		for (TObjectIterator<UAudioComponent> It; It; ++It)
			if (It->GetWorld() == Player.GetWorld() && It->Sound && It->Sound == Track.LandingSound)
				LandingVoices.Add(*It);
		UNiagaraComponent* Dust = Intro.GetLandingDust();
		if (Dust && Dust->IsActive() && Dust->GetAsset() == Track.LandingDust) DustBursts.Add(Dust);
		const bool bNewSound = PreviousSounds != LandingVoices.Num(), bNewDust = PreviousBursts != DustBursts.Num();
		if (bNewSound || bNewDust)
		{
			Report += FString::Printf(TEXT("Impact observation at %.4fs after %.4fs: allocated voices %d, dust %d, contact %.4fs\n"),
				Time, LastShotTime, LandingVoices.Num(), DustBursts.Num(), Impact);
			if (bNewSound)
				Check(Time < Impact, TEXT("landing voice prepared before its audible impact (onset checked in recorded master)"));
			if (bNewDust)
			{
				const FVector Origin = Dust->GetComponentLocation();
				const FVector Toe = Boss->GetMesh()->GetSocketTransform(Track.LandingContactBone).TransformPosition(Track.LandingSoleOffset);
				FHitResult Floor;
				const bool bFloor = Player.GetWorld()->LineTraceSingleByChannel(Floor, Toe + FVector(0,0,200), Toe - FVector(0,0,300),
					ECC_Visibility, FCollisionQueryParams(SCENE_QUERY_STAT(IntroImpactDust), true, Boss.Get()));
				Report += FString::Printf(TEXT("Toe %s, floor %s, dust %s\n"), *Toe.ToString(), *Floor.ImpactPoint.ToString(), *Origin.ToString());
				Check(bFloor && (Toe.Z <= Floor.ImpactPoint.Z + 1. || (LastShotTime < Impact && Time >= Impact)), TEXT("first dust frame coincides with the planted sole"));
				Check(bFloor && FVector::Dist2D(Origin, Toe) < 80. && FMath::Abs(Origin.Z - Floor.ImpactPoint.Z) < 30.,
					TEXT("dust originates near the first planted foot on the actual arena floor"));
			}
		}
		const float Duration = Track.FlightDuration;
		const float Launch = Impact - Duration;
		const float ShotTimes[] = { Track.CloseDuration * .5f, Launch + Duration * .15f, Launch + Duration * .6f,
			Impact - Duration * .13f, Impact, Impact + .19f, Roar + .9f, Roar + Track.RoarDuration - .15f };
		const TCHAR* Names[] = { TEXT("Perch"), TEXT("Takeoff"), TEXT("Descent"), TEXT("Arrival"), TEXT("Contact"), TEXT("Dust"), TEXT("Roar"), TEXT("RoarEnd") };
		if (Round == 0 && LandingShot < UE_ARRAY_COUNT(ShotTimes) && Time >= ShotTimes[LandingShot])
		{
			const FVector Shoulder = Character->GetActorLocation() + FVector::UpVector * HalfHeight * .65;
			const FVector Landing = Final.GetLocation() - FVector::UpVector * Boss->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
			const FVector Head = Boss->GetMesh()->GetSocketLocation(Track.HeadBone);
			const FVector Camera = Player.PlayerCameraManager->GetCameraLocation();
			int32 Width, Height;
			Player.GetViewportSize(Width, Height);
			const double Top = FMath::Max(0., .5 * (1. - Width / (2.39 * FMath::Max(Height, 1))));
			auto Project = [&](const FVector& Position, FVector2D& Point)
			{
				const bool bInFront = Player.ProjectWorldLocationToScreen(Position, Point);
				Point /= FVector2D(FMath::Max(Width, 1), FMath::Max(Height, 1));
				return bInFront && Point.X >= 0. && Point.X <= 1. && Point.Y >= Top && Point.Y <= 1. - Top;
			};
			FVector2D BodyUV = FVector2D::ZeroVector, FloorUV = FVector2D::ZeroVector, HeadUV = FVector2D::ZeroVector;
			const bool bSeePlayer = Project(Shoulder, BodyUV), bSeeFloor = Project(Landing, FloorUV);
			const bool bSeeHead = Project(Head, HeadUV);
			Report += FString::Printf(TEXT("SHOT %s %.4fs camera=%s pawn=%s shoulder=%s floor=%s head=%s visible=%d/%d/%d\n"),
				Names[LandingShot], Time, *Camera.ToString(), *Character->GetActorLocation().ToString(),
				*BodyUV.ToString(), *FloorUV.ToString(), *HeadUV.ToString(), bSeePlayer, bSeeFloor, bSeeHead);
			UE_LOG(LogTemp,Display,TEXT("BossIntroCheck %s(t=%.3f) shoulder=%s floor=%s head=%s"),
				Names[LandingShot],Time,*BodyUV.ToString(),*FloorUV.ToString(),*HeadUV.ToString());
			if (LandingShot == 2 || LandingShot == 3)
			{
				FCollisionQueryParams Query(SCENE_QUERY_STAT(BossIntroDescentVisibility), true, Boss.Get());
				Query.AddIgnoredActor(Character);
				Query.AddIgnoredActor(Player.GetViewTarget());
				for (const FVector& Target : {Head, Boss->GetMesh()->Bounds.Origin})
				{
					FHitResult Hit;
					const bool bBlocked = Player.GetWorld()->LineTraceSingleByChannel(Hit, Camera, Target, ECC_Visibility, Query);
					const FString Sight = FString::Printf(TEXT("%s sight %s -> %s, hit=%s/%s at %.0f of %.0f cm"),
						Names[LandingShot], *Camera.ToCompactString(), *Target.ToCompactString(),
						bBlocked ? *GetNameSafe(Hit.GetActor()) : TEXT("clear"), *GetNameSafe(Hit.GetComponent()),
						Hit.Distance, FVector::Dist(Camera, Target));
					Report += Sight + TEXT("\n");
					UE_LOG(LogTemp, Display, TEXT("BossIntroCheck %s"), *Sight);
				}
			}
			if (Time >= Impact - Duration * .13f && Time < Roar && bSeePlayer && bSeeFloor)
				bObservedShoulder = true;
			if (LandingShot == 4 || LandingShot == 5)
				Check(bSeeHead && bSeeFloor && bSeePlayer, TEXT("real boss head, touchdown and player shoulder share the landing frame inside the matte"));
			if (LandingShot == 6)
				Check(bSeeHead, TEXT("roar camera keeps the animated head on screen"));
			if (!bMovie)
				FScreenshotRequest::RequestScreenshot(Out / FString::Printf(TEXT("Landing_%02d_%s.png"), LandingShot, Names[LandingShot]), true, false);
			++LandingShot;
		}
		LastShotTime = Time;
	}
	double WorstFloat = 0., DeepestContact = 0.;
	void SampleGround(float Time, const TCHAR* Phase)
	{
		const auto* Mesh = Boss->GetMesh();
		const auto* Capsule = Boss->GetCapsuleComponent();
		auto FloorZ = [this](const FVector& Point)
		{
			FHitResult Hit;
			FCollisionQueryParams Query(SCENE_QUERY_STAT(IntroFeetCheck), true, Boss.Get());
			const FVector Up(0., 0., 2500.);
			return Boss->GetWorld()->LineTraceSingleByChannel(Hit, Point + Up, Point - Up, ECC_Visibility, Query)
				? Hit.ImpactPoint.Z : -99999.;
		};
		const FVector Center = Boss->GetActorLocation();
		static const FName Toes[] = {TEXT("front_digit_02_tip_L"), TEXT("front_digit_02_tip_R"), TEXT("hind_digit_02_tip_L"), TEXT("hind_digit_02_tip_R")};
		FString Row = FString::Printf(TEXT("%d,%s,%.4f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f"),
			Round, Phase, Time, Center.X, Center.Y, Center.Z, FloorZ(Center), Capsule->GetScaledCapsuleHalfHeight(),
			Mesh->GetComponentLocation().Z, Mesh->GetSocketLocation(TEXT("root")).Z);
		const auto& Skeleton = Mesh->GetSkeletalMeshAsset()->GetRefSkeleton();
		double Support = BIG_NUMBER;
		for (FName Toe : Toes)
		{
			const FVector P = Mesh->GetSocketLocation(Toe);
			Row += FString::Printf(TEXT(",%.2f"), P.Z - FloorZ(P));
		}
		static const FName Paws[] = {TEXT("front_paw_L"), TEXT("front_paw_R"), TEXT("hind_paw_L"), TEXT("hind_paw_R")};
		for (FName Paw : Paws)
		{
			const int32 Ankle = Skeleton.FindBoneIndex(Paw);
			if (Ankle == INDEX_NONE) { Check(false, TEXT("grounding witness paw exists")); return; }
			double Lowest = BIG_NUMBER;
			for (int32 Index = Ankle + 1; Index < Skeleton.GetNum(); ++Index)
			{
				if (!Skeleton.BoneIsChildOf(Index, Ankle)) continue;
				const FVector Tip = Mesh->GetBoneTransform(Index).GetLocation();
				Lowest = FMath::Min(Lowest, Tip.Z - FloorZ(Tip));
			}
			Row += FString::Printf(TEXT(",%.2f"), Lowest);
			Support = FMath::Min(Support, Lowest);
		}
		WorstFloat = FMath::Max(WorstFloat, Support);
		DeepestContact = FMath::Min(DeepestContact, Support);
		Trajectory += Row + TEXT("\n");
	}
	bool IsRecording() const { return Mode==TEXT("Video")||(Mode==TEXT("SideVideo")&&!bMovie)||(Mode==TEXT("Matrix")&&(Quest==TEXT("Quest_0003") || Quest==TEXT("Quest_Janyeol_Hard"))); }
	void Check(bool OK, const TCHAR* Label)
	{
		++Checks; Failures += !OK;
		Report += FString::Printf(TEXT("%s %s\n"),OK?TEXT("PASS"):TEXT("FAIL"),Label);
		UE_LOG(LogTemp,Display,TEXT("BossIntroCheck %s %s"),OK?TEXT("PASS"):TEXT("FAIL"),Label);
	}
	bool Finish()
	{
		if (bMovie && GI.IsValid()) Recording.Stop(GI->GetWorld());
		Report+=FString::Printf(TEXT("COMPLETE checks=%d failures=%d; real map/actor; seeded prerequisites; injected keys, no physical device\n"),Checks,Failures);
		FFileHelper::SaveStringToFile(Report,*(BaseOut/TEXT("Report.txt")));
		if(!FrameTimes.IsEmpty()) FFileHelper::SaveStringToFile(FrameTimes,*(Out/TEXT("FrameTimes.csv")));
		if (Mode == TEXT("LandingCheck")) FFileHelper::SaveStringToFile(BattleLog, *(BaseOut / TEXT("BattleActions.csv")));
		if (Mode == TEXT("LandingCheck") || Mode == TEXT("SideVideo"))
			FFileHelper::SaveStringToFile(PoseWitness, *(BaseOut / TEXT("PoseWitness.csv")));
		if(!Trajectory.IsEmpty()) FFileHelper::SaveStringToFile(Trajectory,*(BaseOut/TEXT("Trajectory.csv")));
		UE_LOG(LogTemp,Display,TEXT("BossIntroCheck COMPLETE checks=%d failures=%d"),Checks,Failures);
		FPlatformMisc::RequestExit(false); return false;
	}
	bool Tick(float)
	{
		if (!GI.IsValid()) return false;
		if (FPlatformTime::Seconds()>Deadline) {Check(false,TEXT("bounded runtime timeout"));return Finish();}
		UWorld* W=GI->GetWorld(); if(!W)return true;
		auto* S=GI->GetSubsystem<UknightSaveSubsystem>();
		auto* F=GI->GetSubsystem<UKnightGameFlowSubsystem>();
		auto* GM=W->GetAuthGameMode<AknightRaidGameMode>();
		auto* GS=W->GetGameState<AknightRaidGameState>();
		auto* PC=Cast<AknightPlayerController>(W->GetFirstPlayerController());
		if(!S||!F)return true;
		if(IsRecording()&&Round==0&&(Step>=20||Step==3||Step==4)
			&&W->GetTimeSeconds()-LastCapture>=1.f/(Mode==TEXT("Matrix")?15.f:30.f)-.001f)
		{
			LastCapture=W->GetTimeSeconds();
			FrameTimes+=FString::Printf(TEXT("Frame_%04d.png,%.6f\n"),Frame,LastCapture);
			FScreenshotRequest::RequestScreenshot(Out/FString::Printf(TEXT("Frame_%04d.png"),Frame++),true,false);
		}
		if(Step==0)
		{
			Check(S->SelectSlot(TEXT("Intro")),TEXT("isolated test slot selected"));
			auto* Save=S->GetSaveGame();
			Save->bHasTutorialProgressData=true; Save->TutorialProgress=EKnightTutorialProgress::Completed;
			Save->CompletedQuestIds={TEXT("Quest_0001"),TEXT("Quest_0002"),TEXT("Quest_0003"),TEXT("Quest_0004")};
			Save->UnlockedStages={TEXT("Stage_0001"),TEXT("Stage_0002"),TEXT("Stage_0003")};
			S->RequestSave(); Step=1;return true;
		}
		if(Step==1)
		{
			if(S->IsSaveInFlight()||F->GetCurrentFlowState()!=EKnightFlowState::MainMenu)return true;
			if(Quest==TEXT("Quest_0004")&&!bTutorialPrepared)
			{
				Check(S->SelectSlot(TEXT("ApproachTutorial")),TEXT("separate isolated tutorial slot selected"));
				auto* Save=S->GetSaveGame();Save->bHasTutorialProgressData=true;Save->TutorialProgress=EKnightTutorialProgress::Incomplete;Save->CompletedQuestIds.Reset();
				S->RequestSave();bTutorialPrepared=true;return true;
			}
			FText Reason; const bool OK=F->RequestStartQuest(FName(*Quest),Reason);
			Check(OK,TEXT("actual quest navigation accepted"));
			if(!OK){UE_LOG(LogTemp,Error,TEXT("BossIntroCheck launch: %s"),*Reason.ToString());return Finish();}
			bSampledBeforeIntro = false;
			bSentSkip = false;
			Step=Quest==TEXT("Quest_0004")?30:2;return true;
		}
		if(Step==30)
		{
			if(!W->GetAuthGameMode<AKnightTutorialGameMode>()||!PC||!PC->GetPawn())return true;
			if(auto* Loading=GI->GetSubsystem<ULoadingScreenManager>();Loading&&Loading->GetLoadingScreenDisplayStatus())return true;
			Next=FPlatformTime::Seconds()+3.;Step=31;return true;
		}
		if(Step==31)
		{
			if(FPlatformTime::Seconds()<Next)return true;
			Check(!GM&&!GS&&!PC->IsMoveInputIgnored()&&!W->IsPaused(),TEXT("actual tutorial entry has no raid entrance or player block"));
			int Intros=0;for(TActorIterator<AknightRaidIntroDirector> It(W);It;++It)++Intros;
			Check(Intros==0&&S->GetSaveGame()->TutorialProgress==EKnightTutorialProgress::Incomplete,TEXT("tutorial stays incomplete with no intro actor"));
			FScreenshotRequest::RequestScreenshot(Out/TEXT("Tutorial.png"),true,false);
			Next=FPlatformTime::Seconds()+1.;Step=32;return true;
		}
		if(Step==32){if(FPlatformTime::Seconds()<Next)return true;return Finish();}
		if (Step == 2 && ExpectsAutomaticEntrance())
		{
			if (!GM || !GS || !PC || !PC->GetPawn() || GM->GetTargetMonsters().IsEmpty()) return true;
			Boss = GM->GetTargetMonsters()[0];
			if (GS->GetRaidPhase() == EknightRaidPhase::None)
			{
				if (!bSampledBeforeIntro)
				{
					bSampledBeforeIntro = true;
					PlayerStart = PC->GetPawn()->GetActorLocation();
					Check(IsBossPresented() && !Boss->GetActorEnableCollision() && !Boss->IsTargetable(),
						TEXT("real boss and attachments visible at map entry with combat gated"));
				}
				return true;
			}
			Check(GS->GetRaidPhase() == EknightRaidPhase::Deploy && GM->GetBossEntrance(),
				TEXT("real quest starts director immediately after preparation without an approach phase"));
			if (!GM->GetBossEntrance()) return Finish();
			Check(bSampledBeforeIntro && FVector::Dist2D(PlayerStart, PC->GetPawn()->GetActorLocation()) < 1.f
				&& PC->GetPawn()->GetPendingMovementInputVector().IsNearlyZero(), TEXT("player stayed at spawn without movement input"));
			Trigger.Reset();
			for (TActorIterator<AknightRaidIntroTrigger> It(W); It; ++It) { Trigger = *It; break; }
			Check(GM->GetRaidDefinition()->Entrance->bStartOnRaidReady && IsBossPresented() && !Boss->GetActorEnableCollision()
				&& !Boss->IsTargetable() && PC->GetViewTarget() != PC->GetPawn(), TEXT("cinematic camera and visible boss with combat gated"));
			Check(!GM->TryStartBossEntrance(Trigger.Get(), Cast<AknightCharacter>(PC->GetPawn())), TEXT("old approach request cannot restart automatic director"));
			if (Mode == TEXT("GroundCheck"))
			{
				WorstFloat = DeepestContact = 0.;
				SampleGround(GM->GetBossEntrance()->GetPresentationTime(), TEXT("initial_pose"));
			}
			Step = 22;
		}
		if(Step==2)
		{
			if(!PC||!GM||!GS||GS->GetRaidPhase()!=EknightRaidPhase::Approach)return true;
			if(auto* Loading=GI->GetSubsystem<ULoadingScreenManager>();Loading&&Loading->GetLoadingScreenDisplayStatus())return true;
			Boss=GM->GetTargetMonsters()[0]; Final=Boss->GetActorTransform();
			for(TActorIterator<AknightRaidIntroTrigger> It(W);It;++It){Trigger=*It;break;}
			Check(Trigger.IsValid(),TEXT("authored independent approach trigger exists"));
			if(!Trigger.IsValid())return Finish();
			PlayerStart=PC->GetPawn()->GetActorLocation();
			WaitingBossLocation = Boss->GetActorLocation();
			bCheckedFlight = false;
			bCheckedRise = bCheckedLanding = false;
			AirSamples.Reset();
			PreviousPose.Reset();
			OpeningStarts = OpeningRewinds = 0;
			FirstOpeningTime = LastOpeningTime = PreviousOpeningTime = -1.f;
			bObservedFlightClip = bObservedRoarClip = false;
			ReturningPoseFrames = ReturningCoiledFrames = BattleReadyFrames = 0;
			HandoffMinHeadTailDistance = BIG_NUMBER;
			bSentSkip = false;
			if (Mode == TEXT("LandingCheck"))
			{
				// Set the isolated observer's health before recording so the HUD is stable at handoff.
				auto* ObserverASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PC->GetPawn());
				ObserverASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetMaxHealthAttribute(), 20000.f);
				ObserverASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetHealthAttribute(), 20000.f);
			}
			if (GM->GetRaidDefinition()->Entrance->Flight)
			{
				FVector2D PerchScreen;
				int32 Width, Height;
				PC->GetViewportSize(Width, Height);
				Check(PC->ProjectWorldLocationToScreen(Boss->GetActorLocation(), PerchScreen) &&
					PerchScreen.X > 0 && PerchScreen.X < Width && PerchScreen.Y > 0 && PerchScreen.Y < Height,
					TEXT("visible perch is inside initial gameplay view"));
			}
			if(IsRecording()&&Round==0){FApp::SetFixedDeltaTime(1./30.);FApp::SetUseFixedTimeStep(true);}
			Check(!Trigger->ContainsPlayer(Cast<AknightCharacter>(PC->GetPawn()))&&FVector::Dist(PlayerStart,Trigger->GetActorLocation())>Trigger->GetDetectionRadius(),TEXT("actual player spawn outside detection volume"));
			Check(!W->IsPaused()&&!PC->IsMoveInputIgnored()&&!PC->IsLookInputIgnored()&&!GM->IsBossEntranceBlocking(),TEXT("approach allows unpaused player movement and camera"));
			Check(UknightPauseMenu::CanOpen(W)&&!GM->SkipBossEntrance()&&!GM->RequestStartRaid(),TEXT("waiting allows pause but skip/direct start cannot bypass proximity"));
			Check(!GM->TryStartBossEntrance(Trigger.Get(),Cast<AknightCharacter>(PC->GetPawn())),TEXT("direct entrance request outside range rejected"));
			TArray<AActor*> Hidden;Boss->GetAttachedActors(Hidden,true,true);Hidden.Add(Boss.Get());
			const bool Visible = Quest == TEXT("Quest_0001") || Quest == TEXT("Quest_Janyeol_Hard") || Quest == TEXT("Quest_0003") || Quest == TEXT("Quest_Heukgwan_Hard");
			bool Concealed = Boss->IsHidden() != Visible;
			for(AActor* A:Hidden)
			{
				Concealed &= (Visible || A->IsHidden()) && !A->GetActorEnableCollision();
				TInlineComponentArray<UPrimitiveComponent*> Primitives(A);
				for(auto* P:Primitives)Concealed&=!P->bCastHiddenShadow;
			}
			Check(Concealed&&!Boss->IsTargetable()&&!Boss->CanReceiveHit(PC->GetPawn()),TEXT("expected per-boss visibility, no combat collision, targeting, or hidden shadows"));
			auto* ASC=Boss->GetAbilitySystemComponent();
			float Health=ASC->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute());
			UGameplayEffect* Damage=NewObject<UGameplayEffect>();Damage->DurationPolicy=EGameplayEffectDurationType::Instant;
			auto& Mod=Damage->Modifiers.AddDefaulted_GetRef();Mod.Attribute=UknightCoreAttributeSet::GetDamageAttribute();Mod.ModifierOp=EGameplayModOp::Additive;Mod.ModifierMagnitude=FScalableFloat(100000.f);
			ASC->ApplyGameplayEffectToSelf(Damage,1.f,ASC->MakeEffectContext());
			Check(Health==ASC->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute()),TEXT("direct GAS damage cannot hit waiting boss"));
			// Real overlaps from a non-player pawn and a projectile-like primitive must not consume the volume.
			FActorSpawnParameters Spawn;Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			auto* OtherPawn=W->SpawnActor<ACharacter>(Trigger->GetActorLocation(),FRotator::ZeroRotator,Spawn);
			OtherPawn->GetCapsuleComponent()->UpdateOverlaps();
			AActor* Projectile=W->SpawnActor<AActor>(Spawn);
			auto* Shape=NewObject<USphereComponent>(Projectile);Projectile->SetRootComponent(Shape);
			Shape->InitSphereRadius(50.f);Shape->SetCollisionEnabled(ECollisionEnabled::QueryOnly);Shape->SetCollisionObjectType(ECC_Pawn);Shape->SetCollisionResponseToAllChannels(ECR_Overlap);Shape->RegisterComponent();
			Projectile->SetActorLocation(Trigger->GetActorLocation());Shape->UpdateOverlaps();
			Check(!GM->GetBossEntrance()&&GS->GetRaidPhase()==EknightRaidPhase::Approach,TEXT("non-player pawn and projectile overlaps ignored"));
			OtherPawn->Destroy();Projectile->Destroy();
			Next=FPlatformTime::Seconds()+2.;Step=20;return true;
		}
		if(Step==20)
		{
			if(FPlatformTime::Seconds()<Next)return true;
			const auto* AI=Cast<AAIController>(Boss->GetController());
			Check(!GM->GetBossEntrance()&&GS->GetElapsedRaidTime()==0.f&&Boss->GetActorTransform().Equals(Final)&&AI&&!AI->GetBrainComponent()->IsRunning(),TEXT("waiting remains stationary with AI and timer stopped"));
			auto* UI=PC->GetLocalPlayer()->GetSubsystem<UknightUISubsystem>();
			Check(UI&&!UI->GetBossStatusViewModel()->HasMonster(),TEXT("boss HUD view model absent during approach"));
			UE_LOG(LogTemp,Display,TEXT("BossIntroCheck waiting mesh predicted LOD=%d forced=%d pendingPSO=%d"),Boss->GetMesh()->GetPredictedLODLevel(),Boss->GetMesh()->GetForcedLOD(),Boss->GetMesh()->IsPSOPrecaching());
			if (bMovie)
			{
				const FString Directory = Round == 0 ? Out : Out / (Round == 1 ? TEXT("AirSkip") : TEXT("SameApproachSkip"));
				IFileManager::Get().MakeDirectory(*Directory, true);
				Recording.Start(W, Directory);
			}
			else FScreenshotRequest::RequestScreenshot(Out/FString::Printf(TEXT("Waiting_%d.png"),Round),true,false);
			if (Mode == TEXT("LandingCheck") && Round == 1)
				PC->SetControlRotation(PC->GetControlRotation() + FRotator(0, 12, 0));
			// Optional repeatable camera mark, independent of the route from a level designer's PlayerStart.
			if (Mode == TEXT("LandingCheck") && FParse::Param(FCommandLine::Get(), TEXT("BossIntroCameraMark")))
			{
				auto* Pawn = CastChecked<ACharacter>(PC->GetPawn());
				const FVector Center = Trigger->GetActorLocation();
				const FVector Facing = (Boss->GetActorLocation() - Center).GetSafeNormal2D();
				const FVector Mark = Center - Facing * 375. + FVector::CrossProduct(FVector::UpVector, Facing) * (Round == 1 ? 75. : 0.);
				const FRotator Rotation = Facing.Rotation() + FRotator(0., Round == 1 ? 12. : 0., 0.);
				FCollisionQueryParams Query(SCENE_QUERY_STAT(BossIntroCameraMark), false, Pawn);
				Query.AddIgnoredActor(Boss.Get());
				FHitResult Floor;
				if (!W->LineTraceSingleByChannel(Floor, Mark + FVector(0,0,180), Mark - FVector(0,0,750), ECC_Visibility, Query))
				{
					Check(false, TEXT("camera test mark has a walkable arena floor"));
					return Finish();
				}
				Pawn->SetActorRotation(Rotation); PC->SetControlRotation(Rotation);
				Pawn->SetActorLocation(Floor.ImpactPoint + FVector::UpVector * (Pawn->GetSimpleCollisionHalfHeight() + 2.));
				Pawn->GetCapsuleComponent()->UpdateOverlaps();
				Report += TEXT("Camera fixture placed real pawn at measured arena mark; production overlap starts entrance.\n");
			}
			if(Mode==TEXT("Regression")&&Round==4){GM->RequestReturnToLobby();++Round;Step=5;return true;}
			Next=FPlatformTime::Seconds()+45.;Step=21;return true;
		}
		if(Step==21)
		{
			if(GM->GetBossEntrance())
			{
				Check(FVector::Dist2D(PlayerStart,PC->GetPawn()->GetActorLocation())>250.f,TEXT("player capsule entered the real entrance trigger"));
				Check(!Boss->IsHidden()&&!Boss->GetActorEnableCollision()&&!Boss->IsTargetable()&&PC->GetViewTarget()!=PC->GetPawn(),TEXT("boss visible from cinematic camera while combat remains disabled"));
				Check(!GM->TryStartBossEntrance(Trigger.Get(),Cast<AknightCharacter>(PC->GetPawn())),TEXT("duplicate entry cannot restart active intro"));
				Step=22;
			}
			else
			{
				if(FPlatformTime::Seconds()>Next){UE_LOG(LogTemp,Error,TEXT("BossIntroCheck stalled approach player=%s trigger=%s velocity=%s"),*PC->GetPawn()->GetActorLocation().ToString(),*Trigger->GetActorLocation().ToString(),*PC->GetPawn()->GetVelocity().ToString());Check(false,TEXT("natural approach reached volume within 45 seconds"));return Finish();}
				FVector Direction=Trigger->GetActorLocation()-PC->GetPawn()->GetActorLocation();Direction.Z=0;
				if (GM->GetRaidDefinition()->Entrance->Flight)
				{
					Direction = PC->GetControlRotation().Vector();
					Direction.Z = 0;
				}
				else PC->SetControlRotation(Direction.Rotation());
				if (IsInputCheck())
				{
					if (!PC->IsInputKeyDown(EKeys::W)) SendKey(*GI.Get(), EKeys::W, IE_Pressed);
				}
				else PC->GetPawn()->AddMovementInput(Direction.GetSafeNormal());
				return true;
			}
		}
		if(Step==22)
		{
			if(!PC||!GM||!GM->GetBossEntrance()||!GS||!GS->IsIntroPlaying())return true;
			if(auto* Loading=GI->GetSubsystem<ULoadingScreenManager>(); Loading&&Loading->GetLoadingScreenDisplayStatus())return true;
			Boss=GM->GetTargetMonsters()[0]; Final=GM->GetBossEntrance()->GetCombatTransform();
			if (IsInputCheck())
			{
				Step=40;
				return CheckEntranceInput(*W, *PC, *GM, *GS);
			}
			if (Mode == TEXT("LandingCheck"))
			{
				LandingVoices.Reset();
				DustBursts.Reset();
				LastShotTime = 0.f;
				LandingShot = 0;
				bObservedShoulder = false;
				MeasureApproach(*CastChecked<ACharacter>(PC->GetPawn()), *GM->GetRaidDefinition()->Entrance);
			}
			if (Round == 0 && ExpectsAutomaticEntrance())
				FScreenshotRequest::RequestScreenshot(Out/TEXT("Entry.png"),true,false);
			InitialHealth=Boss->GetAbilitySystemComponent()->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute());
			Check(!W->IsPaused()&&GS->GetRaidPhase()==EknightRaidPhase::Deploy&&GS->GetElapsedRaidTime()==0.f,TEXT("intro animates unpaused while raid clock remains zero"));
			Check(!GM->RequestStartRaid()&&!UknightPauseMenu::CanOpen(W),TEXT("direct start and pause cannot bypass entrance"));
			Check(!PC->OpenSettingsFromMenu(),TEXT("direct settings cannot cover the entrance"));
			for (AActor* Actor : {static_cast<AActor*>(Boss.Get()),static_cast<AActor*>(PC->GetPawn())})
			{
				auto* ASC=UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Actor);
				float Health=ASC->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute());
				UGameplayEffect* Damage=NewObject<UGameplayEffect>();Damage->DurationPolicy=EGameplayEffectDurationType::Instant;
				auto& Mod=Damage->Modifiers.AddDefaulted_GetRef();Mod.Attribute=UknightCoreAttributeSet::GetDamageAttribute();Mod.ModifierOp=EGameplayModOp::Additive;Mod.ModifierMagnitude=FScalableFloat(100000.f);
				ASC->ApplyGameplayEffectToSelf(Damage,1.f,ASC->MakeEffectContext());
				Check(Health>0.f&&Health==ASC->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute()),TEXT("real GAS damage rejected during entrance"));
			}
			Check(PC->IsMoveInputIgnored()&&PC->IsLookInputIgnored(),TEXT("player movement and look blocked"));
			const auto* AI=Cast<AAIController>(Boss->GetController());
			Check(AI&&AI->GetBrainComponent()&&!AI->GetBrainComponent()->IsRunning(),TEXT("real boss AI stopped"));
			TArray<UUserWidget*> HUD;UWidgetBlueprintLibrary::GetAllWidgetsOfClass(W,HUD,UknightHUDLayout::StaticClass(),false);
			Check(HUD.Num()>0&&!HUD[0]->IsVisible(),TEXT("entire combat HUD hidden"));
			int Count=0;for(TActorIterator<AknightMonsterCharacterBase> It(W);It;++It)if(It->GetMonsterDefinition()==Boss->GetMonsterDefinition())++Count;
			Check(Count==1,TEXT("one real combat boss, no presentation duplicate"));
			if(IsRecording()&&Round==0){FApp::SetFixedDeltaTime(1./30.);FApp::SetUseFixedTimeStep(true);}
			UE_LOG(LogTemp,Display,TEXT("BossIntroCheck %s initial health %.1f root=%s head=%s"),*Quest,InitialHealth,*Boss->GetActorLocation().ToString(),*Boss->GetMesh()->GetSocketLocation(TEXT("head")).ToString());
			UE_LOG(LogTemp,Display,TEXT("BossIntroCheck mesh=%s followers=%d cloth=%d"),*Boss->GetMesh()->GetName(),Boss->GetMesh()->GetFollowerPoseComponents().Num(),Boss->GetMesh()->GetClothingSimulationInstances().Num());
			if (Mode == TEXT("GroundCheck"))
			{
				const FVector Mid = (Boss->GetActorLocation() + Final.GetLocation()) * .5;
				const FVector Eye = Mid + Boss->GetActorRightVector() * 3200.f + FVector(0,0,160);
				SideCamera = W->SpawnActor<ACineCameraActor>(Eye, (Mid - Eye).Rotation());
				if (!SideCamera.IsValid()) return Finish();
				auto* Lens = SideCamera->GetCineCameraComponent();
				Lens->SetFieldOfView(55.f);
				Lens->FocusSettings.FocusMethod = ECameraFocusMethod::Disable;
				Lens->bConstrainAspectRatio = false;
				PC->SetViewTarget(SideCamera.Get());
				PC->PlayerCameraManager->UpdateCamera(0.f);
				PC->PlayerCameraManager->SetGameCameraCutThisFrame();
				SampleGround(GM->GetBossEntrance()->GetPresentationTime(), TEXT("entry"));
			}
			else if (Mode==TEXT("SideVideo") && Round==0)
			{
				const FVector Path = (Final.GetLocation() - WaitingBossLocation).GetSafeNormal2D();
				FVector Aim = (Final.GetLocation() + WaitingBossLocation) * .5;
				// Frame both elevations and the moving dragon's head/wings in the uncropped 2.39:1 image.
				const double Top = FMath::Max(WaitingBossLocation.Z, Final.GetLocation().Z) + GM->GetRaidDefinition()->Entrance->JumpHeight + 2350.;
				const double Bottom = FMath::Min(WaitingBossLocation.Z, Final.GetLocation().Z) - 850.;
				Aim.Z = .5 * (Top + Bottom);
				const bool bTakeoffDetail = FParse::Param(FCommandLine::Get(), TEXT("BossIntroLaunchDetail"));
				if (bTakeoffDetail) Aim = WaitingBossLocation + FVector(0., 0., 1450.);
				const FVector Eye = Aim + FVector(-Path.Y, Path.X, 0) * 21000. + FVector(0, 0, 4000);
				FActorSpawnParameters Params;
				Params.ObjectFlags |= RF_Transient;
				SideCamera = W->SpawnActor<ACineCameraActor>(Eye, (Aim - Eye).Rotation(), Params);
				if (!SideCamera.IsValid()) { Check(false,TEXT("side capture camera spawned")); return Finish(); }
				auto* Lens = SideCamera->GetCineCameraComponent();
				const double FilmWidth = bTakeoffDetail ? 10400. : FMath::Max(FVector::Dist2D(WaitingBossLocation, Final.GetLocation()) + 4200., (Top - Bottom) * 2.39);
				Lens->SetFieldOfView(FMath::RadiansToDegrees(2. * FMath::Atan(.57 * FilmWidth / FVector::Distance(Eye, Aim))));
				Lens->bConstrainAspectRatio=false;
				// The arena is enclosed. Slice the foreground wall only for this side-view recording.
				Lens->bOverride_CustomNearClippingPlane = true;
				Lens->SetCustomNearClippingPlane(18200.f);
				Lens->FocusSettings.FocusMethod = ECameraFocusMethod::Disable;
				PC->SetViewTarget(SideCamera.Get());
			}
			if (GM->GetRaidDefinition()->Entrance->Flight)
				Check(GM->GetRaidDefinition()->Entrance->HasValidFlightCurve(),TEXT("authored increasing flight progress curve loaded"));
			Step=3;return true;
		}
		if(Step==3)
		{
			if(!GM||!GS)return true;
			if(auto* Intro=GM->GetBossEntrance())
			{
				float T=Intro->GetPresentationTime();
				if (Mode == TEXT("LandingCheck")) ObserveLanding(*PC, *GM->GetRaidDefinition()->Entrance, *Intro);
				if (Mode == TEXT("GroundCheck")) SampleGround(T, TEXT("intro"));
				if(Round==0&&!bCheckedAudio&&T>=GM->GetRaidDefinition()->Entrance->CloseDuration+GM->GetRaidDefinition()->Entrance->TravelDuration()+GM->GetRaidDefinition()->Entrance->SoundDelay+.1f&&FParse::Param(FCommandLine::Get(),TEXT("BossIntroAudio")))
				{
					bCheckedAudio=true; bool Playing=false;
					for(TObjectIterator<UAudioComponent> It;It;++It)
						if(It->GetWorld()==W&&It->Sound==GM->GetRaidDefinition()->Entrance->RoarSound&&It->IsPlaying()) Playing=true;
					Check(Playing,TEXT("roar audio component playing during authored roar timing"));
				}
				const float Times[]={.5f,1.5f,2.6f,4.f,5.7f,6.7f,7.3f};
				if(Mode!=TEXT("LandingCheck")&&!bMovie&&!IsRecording()&&Round==0&&ShotIndex<UE_ARRAY_COUNT(Times)&&T>=Times[ShotIndex])
				{
					FScreenshotRequest::RequestScreenshot(Out/FString::Printf(TEXT("Shot_%02d_%.1f.png"),ShotIndex,T),true,false);++ShotIndex;
					UE_LOG(LogTemp,Display,TEXT("BossIntroCheck sample %.3f head=%s camera=%s"),T,*Boss->GetMesh()->GetSocketLocation(TEXT("head")).ToString(),*PC->GetViewTarget()->GetActorLocation().ToString());
				}
				const auto& Track = *GM->GetRaidDefinition()->Entrance;
				const float FlightTime = T - Track.CloseDuration;
				if (Mode == TEXT("LandingCheck") && Round == 0 && Track.Opening && FlightTime >= 0.f
					&& T < Track.CloseDuration + Track.LandingTime() && FVector::Dist2D(PC->PlayerCameraManager->GetCameraLocation(), PC->GetPawn()->GetActorLocation()) > 2000.)
					SampleTakeoffFraming(*PC, T);
				const float AirTime = (FlightTime - Track.LiftOffTime) / Track.FlightDuration;
				if (Track.Flight && Mode == TEXT("LandingCheck")) ObserveIntroPose(Track);
				if (Track.Opening && (Mode == TEXT("LandingCheck") || Mode == TEXT("SideVideo")))
				{
					const bool bReturning = bSentSkip || T >= Track.CloseDuration + Track.TravelDuration() + Track.RoarDuration;
					SamplePoseWitness(T, bReturning ? TEXT("return") : TEXT("intro"), AirTime < .55f && FlightTime >= -.15f);
					if (bReturning)
					{
						++ReturningPoseFrames;
						auto* Single = Cast<UAnimSingleNodeInstance>(Boss->GetMesh()->GetAnimInstance());
						const auto* Asset = Single ? Single->GetCurrentAsset() : nullptr;
						if (Asset && (Asset == Track.Opening || Asset->GetFName() == TEXT("AN_Intro_Heukgwan_Idle")
							|| Asset->GetFName() == TEXT("AN_Heukgwan_Stand"))) ++ReturningCoiledFrames;
						if (Asset && Asset->GetFName() == TEXT("AN_Heukgwan_BattleReady")) ++BattleReadyFrames;
					}
				}
				if (Track.Flight && Round == 0 && AirTime >= 0.f && AirTime <= 1.f)
				{
					const double SecondsInAir = FlightTime - Track.LiftOffTime;
					if (AirSamples.IsEmpty() || SecondsInAir > AirSamples.Last().Time + .001)
						AirSamples.Add({SecondsInAir, Boss->GetActorLocation()});
				}
				const float SkipFraction = Mode==TEXT("ArcCheck") ? (Round==1 ? .12f : Round==2 ? .36f : .76f) : .65f;
				const float SkipTime = Track.Flight ? Track.CloseDuration + Track.LiftOffTime + Track.FlightDuration * SkipFraction : .8f;
				if (Track.Flight && Round==0)
				{
					const FVector P = Boss->GetActorLocation();
					const FVector Toe = Boss->GetMesh()->GetSocketLocation(TEXT("hind_toe_01_02_L"));
					Trajectory += FString::Printf(TEXT("%.6f,%.6f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f\n"),W->GetTimeSeconds(),T,P.X,P.Y,P.Z,Toe.X,Toe.Y,Toe.Z);
				}
				const float EarlyRise = Track.VerticalRiseFraction > 0.f ? .04f : .1f;
				if (Track.Flight && !bSentSkip && !bCheckedRise && AirTime >= EarlyRise)
				{
					bCheckedRise = true;
					const auto Root = Boss->GetActorLocation();
					const double XY = FVector::Dist2D(WaitingBossLocation, Root);
					Check(Root.Z > WaitingBossLocation.Z + 200. && (Track.VerticalRiseFraction > 0.f ? XY < 3. : XY > 500.),
						TEXT("takeoff altitude and horizontal displacement match the selected entrance profile"));
				}
				if (Track.Flight && !bSentSkip && !bCheckedFlight && AirTime >= .55f)
				{
					bCheckedFlight = true;
					Check(FVector::Dist2D(WaitingBossLocation, Boss->GetActorLocation()) > 1000.f &&
						FVector::Dist2D(Final.GetLocation(), Boss->GetActorLocation()) > 1000.f &&
						Boss->GetCharacterMovement()->MovementMode == MOVE_None, TEXT("real boss capsule between stair and landing during skill 11"));
				}
				if (Track.Flight && Round == 0 && !bCheckedLanding && FlightTime >= Track.LandingTime())
				{
					bCheckedLanding = true;
					Check(Boss->GetActorLocation().Equals(Final.GetLocation(), 2.f), TEXT("capsule arrives at planted hind-foot frame"));
					const FVector Toe = Boss->GetMesh()->GetSocketLocation(TEXT("hind_toe_01_02_L"));
					FHitResult Floor;
					FCollisionQueryParams FloorQuery(SCENE_QUERY_STAT(BossIntroCheckFloor), true, Boss.Get());
					const bool bHit = W->LineTraceSingleByChannel(Floor, Toe + FVector::UpVector * 220.f,
						Toe - FVector::UpVector * 300.f, ECC_Visibility, FloorQuery);
					UE_LOG(LogTemp, Display, TEXT("BossIntroCheck touchdown t=%.3f toe height above ground %.1fcm (%s)"),
						T, Toe.Z - Floor.ImpactPoint.Z, *GetNameSafe(Floor.GetActor()));
					Check(bHit && FMath::IsNearlyEqual(Toe.Z - Floor.ImpactPoint.Z, 32.f, 38.f), TEXT("hind toe at resting sole height over actual arena floor"));
				}
				const bool bSkipPendingSound = Mode == TEXT("LandingCheck") && Round == 2;
				const bool bAtSkipPoint = bSkipPendingSound ? Intro->IsLandingSoundPending() : T >= SkipTime;
				if(!bSentSkip && (Round==1||Round==3||(Round==2&&(Mode==TEXT("ArcCheck")||Mode==TEXT("LandingCheck"))))&&bAtSkipPoint)
				{
					bSentSkip=true;
					Report += FString::Printf(TEXT("SKIP round=%d actualTime=%.3f airFraction=%.4f root=%s\n"),Round,T,AirTime,*Boss->GetActorLocation().ToString());
					GM->SkipBossEntrance(); // Frame-accurate skip. InputCheck covers keyboard and controller holds.
					if (bSkipPendingSound)
						Check(!Intro->IsLandingSoundPending(), TEXT("skip cancels the contact frame's pending sound release"));
					if (Mode == TEXT("LandingCheck"))
					{
						const auto* AI = Cast<AAIController>(Boss->GetController());
						Check(Boss->GetActorTransform().GetLocation().Equals(Final.GetLocation(), 2.)
							&& FMath::Abs(FMath::FindDeltaAngleDegrees(Boss->GetActorRotation().Yaw, Final.Rotator().Yaw)) <= 1.
							&& AI && AI->GetBrainComponent() && !AI->GetBrainComponent()->IsRunning(),
							TEXT("skip commits this attempt's ground and facing before enabling combat AI"));
					}
				}
				if(Mode==TEXT("Regression")&&Round==2&&T>=1.f){GM->RequestReturnToLobby();++Round;Step=5;}
				return true;
			}
			if(GS->GetRaidPhase()!=EknightRaidPhase::Explore&&GS->GetRaidPhase()!=EknightRaidPhase::Combat)return true;
			if (GM->GetRaidDefinition()->Entrance->VerticalRiseFraction > 0.f && Round == 0)
				CheckAirPath(*GM->GetRaidDefinition()->Entrance);
			if (Mode == TEXT("LandingCheck"))
			{
				const auto& Track = *GM->GetRaidDefinition()->Entrance;
				Report += FString::Printf(TEXT("Return pose round=%d frames=%d battle_ready=%d coiled_sequence_frames=%d\n"),
					Round, ReturningPoseFrames, BattleReadyFrames, ReturningCoiledFrames);
				Check(ReturningPoseFrames > 1 && BattleReadyFrames > 1 && ReturningCoiledFrames == 0,
					TEXT("camera return reaches the live locomotion neutral without sampling the coiled perch idle or Equip"));
				Report += FString::Printf(TEXT("Opening actual asset=%s starts=%d rewind=%d clip_s=%.3f..%.3f length=%.3f flight=%d roar=%d\n"),
					*GetPathNameSafe(Track.Opening), OpeningStarts, OpeningRewinds, FirstOpeningTime, LastOpeningTime,
					Track.Opening ? Track.Opening->GetPlayLength() : 0.f, bObservedFlightClip, bObservedRoarClip);
				Check(Track.Opening && OpeningStarts == 1 && OpeningRewinds == 0 && FirstOpeningTime < .3f
					&& LastOpeningTime >= .80f * Track.Opening->GetPlayLength() && bObservedFlightClip,
					TEXT("opening Equip sequence samples once in forward order then switches to real jump clip"));
				if (!bSentSkip)
					Check(Track.Opening != Track.Roar && bObservedRoarClip, TEXT("landing finishes into the separate authored roar sequence"));
				Report += FString::Printf(TEXT("Combat round %d %s: capsule %s, expected %s, AI home %s\n"),
					Round, bSentSkip ? TEXT("skipped") : TEXT("full"), *Boss->GetActorLocation().ToString(),
					*Final.GetLocation().ToString(), *Boss->GetHomeLocation().ToString());
				if (Round == 0)
				{
					Report += FString::Printf(TEXT("Takeoff composition frames=%d cropped=%d top=%.4f (%s at %.3fs) bottom=%.4f (%s at %.3fs)\n"),
						TakeoffFrames, CroppedTakeoffFrames, TopTakeoffUV, *HighestTakeoffBone.ToString(), HighestTakeoffTime,
						BottomTakeoffUV, *LowestTakeoffBone.ToString(), LowestTakeoffTime);
					Check(TakeoffFrames > 4 && CroppedTakeoffFrames == 0, TEXT("takeoff camera keeps head, four feet and wing endpoints inside the letterbox until the shoulder cut"));
					const double RequiredTurn = FMath::Abs(FMath::FindDeltaAngleDegrees(OpeningYaw, Final.Rotator().Yaw));
					Report += FString::Printf(TEXT("Landing orientation start=%.2f end=%.2f descent_turn_frames=%d descent_turn_deg=%.2f max_deg_per_s=%.2f settled_frames=%d max_drift=%.2f max_yaw_error=%.2f min_pelvis_to_head_dot=%.3f\n"),
						OpeningYaw, Final.Rotator().Yaw, TurningFrames, DescentAngle, MaxYawRate, SettledSamples, SettledDrift, SettledYawError, MinMeshDot);
					Check((RequiredTurn < 1. || (TurningFrames >= 3 && DescentAngle >= .5 * RequiredTurn)) && MaxYawRate < 360.,
						TEXT("actual character turns gradually while descending without a single-frame facing snap"));
					Check(SettledSamples > 1 && SettledDrift <= 2. && SettledYawError <= 1. && MinMeshDot >= .65,
						TEXT("grounded root and actual pelvis-to-head pose face the player throughout settling and roar"));
					Report += FString::Printf(TEXT("Muzzle worst aim %.2f deg at %.3fs toward player upper torso; minimum pelvis-to-head at %.3fs. Camera downbeats %d peak dip %.2fcm recovery %.2fcm\n"),
						FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(MinMuzzleAim, -1., 1.))), WorstAimTime, WorstHeadTime, Downbeats, MaxDip, RecoveredHeightError);
					Check(MinMuzzleAim >= FMath::Cos(FMath::DegreesToRadians(30.)), TEXT("posed upper muzzle aims within 30 degrees of the player while planting and roaring"));
					Report += FString::Printf(TEXT("Roar composition frames=%d cropped=%d first_cropped_time=%.3fs\n"), RoarFrames, CroppedRoarFrames, FirstCroppedRoar);
					Report += FString::Printf(TEXT("Settled roar frames=%d, pitch range %.4f to %.4f deg, maximum upper-body sightline error %.4f deg\n"), SettledRoarFrames, MinRoarPitch, MaxRoarPitch, MaxRoarAimError);
					Check(PC->GetPawn<ACharacter>()->GetMesh()->DoesSocketExist(Track.PlayerRoarSocket) &&
						SettledRoarFrames > 1 && MaxRoarPitch - MinRoarPitch < .1 && MaxRoarAimError < .1,
						TEXT("roar uses available player head socket and holds the landed upper-body sightline"));
					Check(RoarFrames > 1 && CroppedRoarFrames == 0, TEXT("player upper torso and animated head stay together inside the matte throughout the roar"));
					Check(Downbeats == 1 && FMath::Abs(MaxDip - GM->GetRaidDefinition()->Entrance->LandingShake) <= 2. && bObservedCameraRecovery && RecoveredHeightError < 2.,
						TEXT("landing camera makes one measured dip then recovers its shoulder height"));
					Check(LandingVoices.Num() == 1 && DustBursts.Num() == 1, TEXT("one allocated landing voice and one dust burst on uninterrupted playback"));
					Check(bObservedShoulder, TEXT("foreground player and arena landing point framed together before the roar"));
					Check(LandingShot == 8 && bCheckedLanding && bCheckedAudio, TEXT("observed all eight authored shots, physical landing and roar sound"));
				}
				else
				{
					bool bVoiceActive = false;
					for (const auto& Voice : LandingVoices)
						bVoiceActive |= Voice.IsValid() && Voice->IsPlaying();
					if (Round == 2)
						Check(bSentSkip && LandingVoices.Num() == 1 && !bVoiceActive && DustBursts.Num() == 1,
							TEXT("contact skip preserves the single impact and leaves its pending voice silent"));
					else
						Check(LandingVoices.Num() == 1 && !bVoiceActive && DustBursts.IsEmpty(),
							TEXT("midair skip stops the queued landing voice and creates no contact dust"));
				}
				Check(FMath::Abs(FMath::FindDeltaAngleDegrees(Boss->GetActorRotation().Yaw, Final.Rotator().Yaw)) <= 2.,
					TEXT("first observed combat frame preserves the resolved landing yaw"));
			}
			if(IsRecording())FApp::SetUseFixedTimeStep(false);
			if (Mode == TEXT("GroundCheck")) SampleGround(0.f, TEXT("combat"));
			if (Mode != TEXT("GroundCheck") && SideCamera.IsValid()) { SideCamera->Destroy(); SideCamera.Reset(); }
			if (((Mode==TEXT("ArcCheck") || Mode==TEXT("LandingCheck")) && Round>0) || Round==1)
				Check(bSentSkip,TEXT("skip input dispatched during the cinematic"));
			Check(!GS->IsIntroPlaying()&&!PC->IsMoveInputIgnored()&&!PC->IsLookInputIgnored()&&!W->IsPaused(),TEXT("end/skip restores input and unpaused combat"));
			Check(PC->GetViewTarget()==PC->GetPawn(),TEXT("player camera restored"));
			Check(!Boss->IsHidden()&&Boss->GetActorEnableCollision()&&Boss->IsTargetable(),TEXT("combat restores boss visibility/collision/targetability"));
			Check(Boss->GetHomeLocation().Equals(Final.GetLocation(), 5.f), TEXT("AI reposition home anchored to combat landing"));
			Check(!GM->TryStartBossEntrance(Trigger.Get(),Cast<AknightCharacter>(PC->GetPawn())),TEXT("consumed approach cannot replay this attempt"));
			Check(FMath::Abs(Final.GetLocation().Z - Boss->GetActorLocation().Z) < 100.f && Boss->GetCharacterMovement()->MovementMode != MOVE_None && Boss->GetMesh()->GetAnimationMode() == EAnimationMode::AnimationBlueprint,TEXT("ground elevation, movement and combat animation restored"));
			Check(FVector::Dist2D(Final.GetLocation(),Boss->GetActorLocation())<25.f,TEXT("normal end/skip uses the authored combat location"));
			Check(Boss.IsValid()&&Boss->GetAbilitySystemComponent()->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute())==InitialHealth,TEXT("same boss health preserved"));
			const auto* AI=Cast<AAIController>(Boss->GetController());
			Check(AI&&AI->GetBrainComponent()->IsRunning(),TEXT("combat AI resumed"));
			TArray<UUserWidget*> HUD;UWidgetBlueprintLibrary::GetAllWidgetsOfClass(W,HUD,UknightHUDLayout::StaticClass(),false);
			Check(HUD.Num()>0&&HUD[0]->IsVisible(),TEXT("combat HUD restored"));
			TArray<UUserWidget*> Bars;UWidgetBlueprintLibrary::GetAllWidgetsOfClass(W,Bars,UknightRaidIntroLetterbox::StaticClass(),true);
			Check(Bars.IsEmpty(),TEXT("letterbox removed"));
			if (Mode == TEXT("GroundCheck"))
			{
				Report += FString::Printf(TEXT("Contact round %d: maximum support gap %.2f cm, deepest tip %.2f cm\n"), Round, WorstFloat, DeepestContact);
				const double Tolerance = .04 * Boss->GetCapsuleComponent()->GetScaledCapsuleRadius();
				Check(WorstFloat <= Tolerance && -DeepestContact <= Tolerance, TEXT("sampled support toe remains within 4% of capsule radius from terrain"));
				// Verify the returned gameplay camera above, then obtain a side witness of the actual combat pose.
				PC->SetViewTarget(SideCamera.Get());
				PC->PlayerCameraManager->UpdateCamera(0.f);
				PC->PlayerCameraManager->SetGameCameraCutThisFrame();
			}
			if (!bMovie)
				FScreenshotRequest::RequestScreenshot(Out/FString::Printf(TEXT("Combat_%d.png"),Round),true,false);
			if (Mode == TEXT("LandingCheck"))
			{
				BattleStart = W->GetTimeSeconds();
				SamplePoseWitness(-1.f, TEXT("combat"), false);
				CombatSamples = EquipCombatSamples = 0;
				PreviousBattleAssets.Reset();
				CombatAttackClasses.Reset();
				ObserveBattle(*GM->GetRaidDefinition()->Entrance, BattleStart);
			}
			// Cover the original touchdown deadline even after skipping during flight.
			Next=FPlatformTime::Seconds()+(bMovie && Round > 0 ? 3. : 1.);Step=4;return true;
		}
		if(Step==4)
		{
			if (Mode == TEXT("LandingCheck"))
			{
				if (!GM || !Boss.IsValid() || !GS) { Check(false, TEXT("raid survived for post-intro observation")); return Finish(); }
				const double Now = W->GetTimeSeconds();
				ObserveBattle(*GM->GetRaidDefinition()->Entrance, Now);
				const double Span = Now - BattleStart;
				if (Span < 1.5f) SamplePoseWitness(-1.f, TEXT("combat"), false);
				if (Span < 15. || (CombatAttackClasses.Num() < 2 && Span < 25.)) return true;
				Report += FString::Printf(TEXT("Handoff round=%d minimum horizontal head-to-tail_05=%.2f cm through first 200ms of live combat\n"),
					Round, HandoffMinHeadTailDistance);
				Check(HandoffMinHeadTailDistance > 400. && HandoffMinHeadTailDistance < BIG_NUMBER,
					TEXT("visible head and tail stay separated across camera return and AnimBP handoff"));
				Report += FString::Printf(TEXT("Battle round=%d start_world_s=%.6f duration=%.3f anim_frames=%d opening_equip_frames=%d attack_classes=%s\n"),
					Round, BattleStart, Span, CombatSamples, EquipCombatSamples, *FString::Join(CombatAttackClasses.Array(), TEXT("|")));
				Check(CombatSamples >= 30 && EquipCombatSamples == 0,
					TEXT("opening Equip never appears in active combat abilities, montage segments or evaluated AnimBP players"));
				Check(GS->GetRaidPhase() == EknightRaidPhase::Combat && CombatAttackClasses.Num() >= 1,
					TEXT("live AI proceeds to a regular combat attack and continues after full or skipped intro"));
			}
			if(FPlatformTime::Seconds()<Next)return true;
			if (bMovie) Recording.Stop(W);
			if (SideCamera.IsValid()) { PC->SetViewTarget(PC->GetPawn()); SideCamera->Destroy(); SideCamera.Reset(); }
			Check(GS->GetElapsedRaidTime()>0.f&&!GM->GetBossEntrance(),TEXT("raid clock advances only after normal end or skip"));
			if (Trigger.IsValid())
			{
				const FVector Outward=(PlayerStart-Trigger->GetActorLocation()).GetSafeNormal();
				PC->GetPawn()->SetActorLocation(Trigger->GetActorLocation()+Outward*(Trigger->GetDetectionRadius()+300.f));
				PC->GetPawn()->SetActorLocation(Trigger->GetActorLocation()+Outward*(Trigger->GetDetectionRadius()-100.f));
				Check(!GM->GetBossEntrance() && !GS->IsIntroPlaying() && !Trigger->ContainsPlayer(Cast<AknightCharacter>(PC->GetPawn())),
					TEXT("test relocation outside/back inside original volume cannot replay"));
			}
			if(++Round>=(Mode==TEXT("Regression")?6:Mode==TEXT("ArcCheck")?4:Mode==TEXT("LandingCheck")?3:Mode==TEXT("SideVideo")?1:2))
			{
				if(Mode!=TEXT("Matrix"))return Finish();
				if(!FrameTimes.IsEmpty()){FFileHelper::SaveStringToFile(FrameTimes,*(Out/TEXT("FrameTimes.csv")));FrameTimes.Reset();}
				Frame=0;LastCapture=-1.f;
				const TCHAR* Quests[]={TEXT("Quest_0001"),TEXT("Quest_0002"),TEXT("Quest_0003"),TEXT("Quest_Janyeol_Hard"),TEXT("Quest_Janhyang_Hard"),TEXT("Quest_Heukgwan_Hard"),TEXT("Quest_0004")};
				if(++MatrixIndex>=UE_ARRAY_COUNT(Quests))return Finish();
				Quest=Quests[MatrixIndex];Out=BaseOut/Quest;IFileManager::Get().MakeDirectory(*Out,true);
				Report+=TEXT("QUEST ")+Quest+TEXT("\n");Round=0;ShotIndex=0;bCheckedAudio=false;
				if(MatrixIndex==3)PC->ConsoleCommand(TEXT("r.SetRes 2560x1440w"));
			}
			GM->RequestReturnToLobby();Step=5;return true;
		}
		if(Step==40 && PC && PC->GetPawn() && GM && GS) return CheckEntranceInput(*W, *PC, *GM, *GS);
		if(Step==5)
		{
			if(GM||F->GetCurrentFlowState()!=EKnightFlowState::MainMenu)return true;
			TArray<UUserWidget*> Bars;UWidgetBlueprintLibrary::GetAllWidgetsOfClass(W,Bars,UknightRaidIntroLetterbox::StaticClass(),true);
			Check(Bars.IsEmpty()&&!W->IsPaused(),TEXT("travel leaves no cinematic overlay or global pause"));
			Check(true,TEXT("retry returns through existing lobby path"));Step=1;return true;
		}
		return true;
	}
};
void Start(const TArray<FString>& Args,UWorld* W)
{
	FString Namespace,UserDir,Out;
	if(!W||Args.Num()<1||!FParse::Value(FCommandLine::Get(),TEXT("KnightSaveTestNamespace="),Namespace)||!Namespace.StartsWith(TEXT("BossIntro"))
		||!FParse::Value(FCommandLine::Get(),TEXT("UserDir="),UserDir)||!UserDir.Contains(TEXT("BossIntroTest"))
		||!FParse::Value(FCommandLine::Get(),TEXT("BossIntroOut="),Out))return;
	auto R=MakeShared<FRun>();R->GI=W->GetGameInstance();R->Quest=Args[0];R->Mode=Args.Num()>1?Args[1]:TEXT("Check");R->Out=Out;R->BaseOut=Out;R->Deadline=FPlatformTime::Seconds()+850.;
	R->bMovie = (R->Mode == TEXT("LandingCheck") || R->Mode == TEXT("SideVideo")) && FParse::Param(FCommandLine::Get(), TEXT("KnightLandingRecord"));
	if(R->Mode==TEXT("Matrix")){R->Quest=TEXT("Quest_0001");R->Out=Out/R->Quest;IFileManager::Get().MakeDirectory(*R->Out,true);R->Report+=TEXT("QUEST ")+R->Quest+TEXT("\n");}
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([R](float D){return R->Tick(D);}), (R->Mode == TEXT("LandingCheck") || R->bMovie) ? 0.f : .02f);
}
FAutoConsoleCommandWithWorldAndArgs Command(TEXT("knight.BossIntroCheck"),TEXT("Isolated real raid entrance check: QuestId [Video]."),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Start),ECVF_Cheat);
}
#endif
