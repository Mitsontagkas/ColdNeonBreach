// Cold Neon: Breach - checkpoints and fail states (vertical slice build order, S0).

#include "CNCheckpointSubsystem.h"
#include "CNCheckpoint.h"
#include "CNMessageSubsystem.h"
#include "CNWhisperOpsComponent.h"
#include "BiometricsComponent.h"
#include "TacticalComponent.h"
#include "ColdNeonBreach.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LevelStreaming.h"
#include "EngineUtils.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "ColdNeonCheckpoint"

namespace CNCheckpointUtil
{
	/** Seconds to wait for the checkpoint's sublevels before spawning anyway. */
	constexpr float SpawnWaitInterval = 0.1f;
	constexpr float SpawnWaitTimeout = 10.0f;

	/** Highest Trace after a respawn. */
	constexpr float MaxRespawnTrace = 90.0f;

	const TCHAR* FailStateName(ECNFailState Cause)
	{
		switch (Cause)
		{
		case ECNFailState::Arrest:     return TEXT("Arrest");
		case ECNFailState::Terminated: return TEXT("Terminated");
		case ECNFailState::Blackout:   return TEXT("Blackout");
		default:                       return TEXT("None");
		}
	}

	FString CheckpointMapName(const UWorld* World)
	{
		return World ? UWorld::RemovePIEPrefix(World->GetMapName()) : FString();
	}

	UCNCheckpointSubsystem* CheckpointsFromWorld(UWorld* World)
	{
		UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<UCNCheckpointSubsystem>() : nullptr;
	}

#if !UE_BUILD_SHIPPING
	static FAutoConsoleCommandWithWorld CmdCheckpointList(
		TEXT("CN.Checkpoint.List"),
		TEXT("Logs the current checkpoint and every checkpoint in the loaded levels."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (const UCNCheckpointSubsystem* Checkpoints = CheckpointsFromWorld(World))
			{
				Checkpoints->DebugList(World);
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdCheckpointGoto(
		TEXT("CN.Checkpoint.Goto"),
		TEXT("Loads every sublevel, makes <Id> the checkpoint and reloads there: CN.Checkpoint.Goto C-CP1"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UCNCheckpointSubsystem* Checkpoints = CheckpointsFromWorld(World);
			if (!Checkpoints || Args.Num() == 0) return;
			Checkpoints->DebugGoto(World, FName(*Args[0]));
		}));

	static FAutoConsoleCommandWithWorld CmdCheckpointClear(
		TEXT("CN.Checkpoint.Clear"),
		TEXT("Forgets the current checkpoint (next reload starts at the PlayerStart)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UCNCheckpointSubsystem* Checkpoints = CheckpointsFromWorld(World))
			{
				Checkpoints->ClearCheckpoint();
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdCheckpointFail(
		TEXT("CN.Fail"),
		TEXT("Ends the run with a fail state: CN.Fail Arrest | Terminated | Blackout"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UCNCheckpointSubsystem* Checkpoints = CheckpointsFromWorld(World);
			if (!Checkpoints || Args.Num() == 0) return;

			const FString Cause = Args[0];
			if (Cause.Equals(TEXT("Blackout"), ESearchCase::IgnoreCase))
			{
				// The real path: BPM overload -> PassOut -> Blackout.
				const APawn* Pawn = UGameplayStatics::GetPlayerPawn(World, 0);
				if (UBiometricsComponent* Bio = Pawn ? Pawn->FindComponentByClass<UBiometricsComponent>() : nullptr)
				{
					Bio->PassOut();
				}
			}
			else if (Cause.Equals(TEXT("Arrest"), ESearchCase::IgnoreCase))
			{
				Checkpoints->TriggerFail(ECNFailState::Arrest, nullptr);
			}
			else if (Cause.Equals(TEXT("Terminated"), ESearchCase::IgnoreCase))
			{
				Checkpoints->TriggerFail(ECNFailState::Terminated, nullptr);
			}
			else
			{
				UE_LOG(LogCNGame, Warning, TEXT("CN.Fail: unknown cause '%s' (Arrest, Terminated, Blackout)"), *Cause);
			}
		}));
#endif
}

void UCNCheckpointSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	PostWorldInitHandle = FWorldDelegates::OnPostWorldInitialization.AddUObject(this, &UCNCheckpointSubsystem::HandlePostWorldInit);
}

void UCNCheckpointSubsystem::Deinitialize()
{
	FWorldDelegates::OnPostWorldInitialization.Remove(PostWorldInitHandle);
	Super::Deinitialize();
}

UCNCheckpointSubsystem* UCNCheckpointSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject || !GEngine) return nullptr;

	if (const UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull))
	{
		if (const UGameInstance* GameInstance = World->GetGameInstance())
		{
			return GameInstance->GetSubsystem<UCNCheckpointSubsystem>();
		}
	}
	return nullptr;
}

void UCNCheckpointSubsystem::HandlePostWorldInit(UWorld* World, const UWorld::InitializationValues IVS)
{
	// Only real game worlds with their own world context (skips editor previews and streamed sublevel packages).
	if (!World || !World->IsGameWorld() || !GEngine || !GEngine->GetWorldContextFromWorld(World)) return;

	// Every map load is a fresh run: no fail and no ending is active any more.
	ActiveFail = ECNFailState::None;
	bEnding = false;
	SpawnWaitElapsed = 0.0f;

	const FString MapName = CNCheckpointUtil::CheckpointMapName(World);
	if (FrontEndMaps.Contains(MapName))
	{
		if (HasCheckpoint())
		{
			UE_LOG(LogCNGame, Log, TEXT("Checkpoint: front-end map %s loaded, progress reset"), *MapName);
		}
		ClearCheckpoint();
	}
	else if (HasCheckpoint() && MapName != CurrentMap)
	{
		UE_LOG(LogCNGame, Log, TEXT("Checkpoint: %s belongs to %s, not %s. Cleared."), *CurrentId.ToString(), *CurrentMap, *MapName);
		ClearCheckpoint();
	}
}

// -------------------------------------------------------------------------------------------------
// Checkpoints
// -------------------------------------------------------------------------------------------------

bool UCNCheckpointSubsystem::ActivateCheckpoint(ACNCheckpoint* Checkpoint, bool bForce)
{
	if (!IsValid(Checkpoint) || Checkpoint->CheckpointId.IsNone())
	{
		UE_LOG(LogCNGame, Warning, TEXT("Checkpoint: %s has no CheckpointId, ignored"), *GetNameSafe(Checkpoint));
		return false;
	}
	if (IsFailActive()) return false;

	UWorld* World = Checkpoint->GetWorld();
	const FString MapName = CNCheckpointUtil::CheckpointMapName(World);
	const bool bSameMap = (MapName == CurrentMap);

	if (!bForce && HasCheckpoint() && bSameMap && Checkpoint->Order <= CurrentOrder)
	{
		return false;
	}

	const bool bNewId = (Checkpoint->CheckpointId != CurrentId);
	CurrentId = Checkpoint->CheckpointId;
	CurrentOrder = Checkpoint->Order;
	CurrentMap = MapName;
	CurrentTransform = Checkpoint->GetSpawnTransform();
	CurrentLevels = Checkpoint->GetLevelPackageNames();

	// Snapshot what the player carries right now.
	CurrentSnapshot = FCNCheckpointSnapshot();
	FailTrace = -1.0f;
	float PendingTrace = 0.0f;
	if (const APawn* Pawn = UGameplayStatics::GetPlayerPawn(World, 0))
	{
		if (const UTacticalComponent* Tactical = Pawn->FindComponentByClass<UTacticalComponent>())
		{
			CurrentSnapshot.Ammo = Tactical->CurrentAmmo;
			CurrentSnapshot.EMPChips = Tactical->EMPChips;
		}
		if (UCNWhisperOpsComponent* Ops = Pawn->FindComponentByClass<UCNWhisperOpsComponent>())
		{
			// S10, S8: before the snapshot, so a respawn here keeps the prints or the alarm.
			PendingTrace = Ops->ApplyPendingTrace();
			CurrentSnapshot.Trace = Ops->GetTrace();
			CurrentSnapshot.TraceFloor = Ops->GetTraceFloor();
		}
	}

	// Fail counters belong to one checkpoint: a new checkpoint starts clean (hints show again).
	if (bNewId)
	{
		FailCounts.Reset();
	}

	UE_LOG(LogCNGame, Log, TEXT("Checkpoint: %s (order %d) active in %s, %d sublevel(s), ammo %d, EMP %d, Trace %.0f"),
		*CurrentId.ToString(), CurrentOrder, *CurrentMap, CurrentLevels.Num(),
		CurrentSnapshot.Ammo, CurrentSnapshot.EMPChips, CurrentSnapshot.Trace);

	if (Checkpoint->bShowHUDMessage)
	{
		UCNMessageSubsystem::SendHUD(Checkpoint, LOCTEXT("CheckpointReached", "CHECKPOINT"), ECNMessageSeverity::Success, 2.0f);
	}

	if (PendingTrace > 0.0f)
	{
		// After the checkpoint message, so this one stays on the HUD.
		UCNMessageSubsystem::SendHUD(Checkpoint,
			FText::Format(LOCTEXT("TrailFound", "THEY ARE ON YOUR TRAIL: TRACE +{0}. CUT IT AT A JUNCTION BOX"), FMath::RoundToInt(PendingTrace)),
			ECNMessageSeverity::Warning, 5.0f);
	}

	OnCheckpointActivated.Broadcast(CurrentId);
	return true;
}

void UCNCheckpointSubsystem::ClearCheckpoint()
{
	CurrentId = NAME_None;
	CurrentOrder = TNumericLimits<int32>::Lowest();
	CurrentMap.Reset();
	CurrentTransform = FTransform::Identity;
	CurrentLevels.Reset();
	CurrentSnapshot = FCNCheckpointSnapshot();
	FailTrace = -1.0f;
	ExtractionProgress = 0.0f;
	FailCounts.Reset();
}

// -------------------------------------------------------------------------------------------------
// Fail states
// -------------------------------------------------------------------------------------------------

FString UCNCheckpointSubsystem::MakeFailKey(FName CheckpointId, ECNFailState Cause)
{
	return FString::Printf(TEXT("%s|%d"), *CheckpointId.ToString(), static_cast<int32>(Cause));
}

FText UCNCheckpointSubsystem::GetFailTitle(ECNFailState Cause)
{
	switch (Cause)
	{
	case ECNFailState::Arrest:     return LOCTEXT("FailArrestTitle", "DETAINED");
	case ECNFailState::Terminated: return LOCTEXT("FailTerminatedTitle", "TERMINATED");
	case ECNFailState::Blackout:   return LOCTEXT("FailBlackoutTitle", "CARDIAC BLACKOUT");
	default:                       return FText::GetEmpty();
	}
}

FText UCNCheckpointSubsystem::GetFailSubtitle(ECNFailState Cause)
{
	switch (Cause)
	{
	case ECNFailState::Arrest:     return LOCTEXT("FailArrestSub", "Compliance Division has taken Citizen Kaelen-7 into custody.");
	case ECNFailState::Terminated: return LOCTEXT("FailTerminatedSub", "Unit-93 has resolved the anomaly.");
	case ECNFailState::Blackout:   return LOCTEXT("FailBlackoutSub", "Heart rate exceeded safe limits. Subject collapsed.");
	default:                       return FText::GetEmpty();
	}
}

bool UCNCheckpointSubsystem::TriggerFail(ECNFailState Cause, AActor* FailInstigator)
{
	if (Cause == ECNFailState::None || IsFailActive()) return false;

	if (bEnding)
	{
		UE_LOG(LogCNGame, Log, TEXT("Fail %s by %s ignored (ending)"), CNCheckpointUtil::FailStateName(Cause), *GetNameSafe(FailInstigator));
		return false;
	}

	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	const APawn* PlayerPawn = World ? UGameplayStatics::GetPlayerPawn(World, 0) : nullptr;
	UBiometricsComponent* Bio = PlayerPawn ? PlayerPawn->FindComponentByClass<UBiometricsComponent>() : nullptr;

	if (Bio && Bio->bGodMode && Cause != ECNFailState::Blackout)
	{
		UE_LOG(LogCNGame, Verbose, TEXT("Fail %s by %s ignored (god mode)"), CNCheckpointUtil::FailStateName(Cause), *GetNameSafe(FailInstigator));
		return false;
	}

	ActiveFail = Cause;
	const int32 Count = ++FailCounts.FindOrAdd(MakeFailKey(CurrentId, Cause));

	if (const UCNWhisperOpsComponent* Ops = PlayerPawn ? PlayerPawn->FindComponentByClass<UCNWhisperOpsComponent>() : nullptr)
	{
		FailTrace = Ops->GetTrace();
	}

	// Out of play: every system already stops on bHasPassedOut (input, hacking, AI targeting).
	if (Bio)
	{
		Bio->Incapacitate();
	}

	UE_LOG(LogCNGame, Log, TEXT("Fail: %s by %s at checkpoint %s (%d time(s) here)"),
		CNCheckpointUtil::FailStateName(Cause), *GetNameSafe(FailInstigator), *CurrentId.ToString(), Count);

	OnFailStateTriggered.Broadcast(Cause, GetFailTitle(Cause), GetFailSubtitle(Cause), Count);
	return true;
}

int32 UCNCheckpointSubsystem::GetFailCount(ECNFailState Cause) const
{
	if (Cause != ECNFailState::None)
	{
		const int32* Found = FailCounts.Find(MakeFailKey(CurrentId, Cause));
		return Found ? *Found : 0;
	}

	int32 Total = 0;
	for (const ECNFailState Each : { ECNFailState::Arrest, ECNFailState::Terminated, ECNFailState::Blackout })
	{
		if (const int32* Found = FailCounts.Find(MakeFailKey(CurrentId, Each)))
		{
			Total += *Found;
		}
	}
	return Total;
}

void UCNCheckpointSubsystem::RetryFromCheckpoint()
{
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (!World) return;

	if (APlayerController* PC = World->GetFirstPlayerController())
	{
		PC->bShowMouseCursor = false;
		PC->SetInputMode(FInputModeGameOnly());
	}

	const FString LevelName = UGameplayStatics::GetCurrentLevelName(World, true);
	UE_LOG(LogCNGame, Log, TEXT("Retry: reloading %s at checkpoint %s"), *LevelName, *CurrentId.ToString());
	UGameplayStatics::OpenLevel(World, FName(*LevelName));
}

// -------------------------------------------------------------------------------------------------
// Ending
// -------------------------------------------------------------------------------------------------

bool UCNCheckpointSubsystem::BeginEnding()
{
	if (IsFailActive())
	{
		UE_LOG(LogCNGame, Warning, TEXT("Ending: not started, the run already failed (%s)"), CNCheckpointUtil::FailStateName(ActiveFail));
		return false;
	}
	if (bEnding) return true;

	bEnding = true;

	// Same as a fail: input, hacking, the Codex and AI targeting already stop on bHasPassedOut.
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	const APawn* PlayerPawn = World ? UGameplayStatics::GetPlayerPawn(World, 0) : nullptr;
	if (UBiometricsComponent* Bio = PlayerPawn ? PlayerPawn->FindComponentByClass<UBiometricsComponent>() : nullptr)
	{
		Bio->Incapacitate();
	}

	UE_LOG(LogCNGame, Log, TEXT("Ending: started, fails are ignored until the next map load"));
	return true;
}

// -------------------------------------------------------------------------------------------------
// Respawn
// -------------------------------------------------------------------------------------------------

bool UCNCheckpointSubsystem::TryRestartPlayerAtCheckpoint(AGameModeBase* GameMode, AController* Player)
{
	if (!GameMode || !Player || !Player->IsA<APlayerController>() || !HasCheckpoint()) return false;

	UWorld* World = GameMode->GetWorld();
	if (!World) return false;

	if (CNCheckpointUtil::CheckpointMapName(World) != CurrentMap)
	{
		ClearCheckpoint();
		return false;
	}

	const TWeakObjectPtr<AGameModeBase> WeakGameMode(GameMode);
	const TWeakObjectPtr<AController> WeakPlayer(Player);

	if (RequestCheckpointLevels(World))
	{
		SpawnAtCheckpoint(WeakGameMode, WeakPlayer);
		return true;
	}

	// Sublevels are streaming in: spawn once they are visible, so the player never lands on missing floor.
	SpawnWaitElapsed = 0.0f;
	World->GetTimerManager().SetTimer(SpawnWaitTimer, FTimerDelegate::CreateWeakLambda(this, [this, WeakGameMode, WeakPlayer]()
	{
		UWorld* TimerWorld = WeakGameMode.IsValid() ? WeakGameMode->GetWorld() : nullptr;
		if (!TimerWorld) return;

		SpawnWaitElapsed += CNCheckpointUtil::SpawnWaitInterval;
		const bool bReady = RequestCheckpointLevels(TimerWorld);
		if (!bReady && SpawnWaitElapsed < CNCheckpointUtil::SpawnWaitTimeout) return;

		TimerWorld->GetTimerManager().ClearTimer(SpawnWaitTimer);
		if (!bReady)
		{
			UE_LOG(LogCNGame, Warning, TEXT("Checkpoint %s: sublevels not visible after %.0f s, spawning anyway"), *CurrentId.ToString(), CNCheckpointUtil::SpawnWaitTimeout);
		}
		SpawnAtCheckpoint(WeakGameMode, WeakPlayer);
	}), CNCheckpointUtil::SpawnWaitInterval, true);

	return true;
}

bool UCNCheckpointSubsystem::RequestCheckpointLevels(UWorld* World) const
{
	if (!World || CurrentLevels.Num() == 0) return true;

	bool bAllVisible = true;
	int32 Found = 0;
	for (ULevelStreaming* Streaming : World->GetStreamingLevels())
	{
		if (!Streaming) continue;

		const FString PackageName = UWorld::RemovePIEPrefix(Streaming->GetWorldAssetPackageName());
		if (!CurrentLevels.Contains(PackageName)) continue;

		++Found;
		Streaming->SetShouldBeLoaded(true);
		Streaming->SetShouldBeVisible(true);
		if (!Streaming->IsLevelVisible())
		{
			bAllVisible = false;
		}
	}

	if (Found < CurrentLevels.Num())
	{
		UE_LOG(LogCNGame, Warning, TEXT("Checkpoint %s: %d of %d LevelsToLoad are not sublevels of %s"),
			*CurrentId.ToString(), CurrentLevels.Num() - Found, CurrentLevels.Num(), *CNCheckpointUtil::CheckpointMapName(World));
	}
	return bAllVisible;
}

void UCNCheckpointSubsystem::SpawnAtCheckpoint(TWeakObjectPtr<AGameModeBase> GameMode, TWeakObjectPtr<AController> Player)
{
	if (!GameMode.IsValid() || !Player.IsValid()) return;

	GameMode->RestartPlayerAtTransform(Player.Get(), CurrentTransform);

	APawn* Pawn = Player->GetPawn();
	if (!Pawn)
	{
		UE_LOG(LogCNGame, Warning, TEXT("Checkpoint %s: pawn failed to spawn at %s"), *CurrentId.ToString(), *CurrentTransform.GetLocation().ToCompactString());
		return;
	}

	UE_LOG(LogCNGame, Log, TEXT("Respawned at checkpoint %s"), *CurrentId.ToString());

	// Next tick: after the pawn's components ran BeginPlay and set their defaults.
	const TWeakObjectPtr<APawn> WeakPawn(Pawn);
	Pawn->GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, WeakPawn]()
	{
		if (WeakPawn.IsValid())
		{
			ApplySnapshot(WeakPawn.Get());
		}
	}));
}

void UCNCheckpointSubsystem::ApplySnapshot(APawn* Pawn) const
{
	if (!Pawn) return;

	if (UTacticalComponent* Tactical = Pawn->FindComponentByClass<UTacticalComponent>())
	{
		if (CurrentSnapshot.Ammo >= 0)
		{
			Tactical->CurrentAmmo = FMath::Clamp(CurrentSnapshot.Ammo, 0, Tactical->MaxAmmo);
			Tactical->OnAmmoChanged.Broadcast(Tactical->CurrentAmmo, Tactical->MaxAmmo);
		}
		if (CurrentSnapshot.EMPChips >= 0)
		{
			Tactical->EMPChips = FMath::Max(0, CurrentSnapshot.EMPChips);
			Tactical->OnEMPCountChanged.Broadcast(Tactical->EMPChips);
		}
	}

	if (UCNWhisperOpsComponent* Ops = Pawn->FindComponentByClass<UCNWhisperOpsComponent>())
	{
		const float RespawnTrace = FMath::Max(CurrentSnapshot.Trace, FailTrace);
		if (RespawnTrace >= 0.0f)
		{
			// Below 100, so a respawn does not start a reverse hack at once.
			const float Delta = FMath::Min(RespawnTrace, CNCheckpointUtil::MaxRespawnTrace) - Ops->GetTrace();
			if (Delta > 0.0f)
			{
				Ops->AddTrace(Delta);
			}
			else if (Delta < 0.0f)
			{
				Ops->ReduceTrace(-Delta);
			}
		}

		// Last, because ReduceTrace lowers the floor too.
		Ops->SetTraceFloor(CurrentSnapshot.TraceFloor);
	}
}

// -------------------------------------------------------------------------------------------------
// Debug
// -------------------------------------------------------------------------------------------------

void UCNCheckpointSubsystem::DebugList(UWorld* World) const
{
	UE_LOG(LogCNGame, Display, TEXT("Checkpoint: current %s (order %d, map %s), fail %s"),
		*CurrentId.ToString(), CurrentOrder, *CurrentMap, CNCheckpointUtil::FailStateName(ActiveFail));

	if (!World) return;
	for (TActorIterator<ACNCheckpoint> It(World); It; ++It)
	{
		// Every ULevel object is called "PersistentLevel"; the package name tells which sublevel it is.
		const FString LevelName = FPackageName::GetShortName(UWorld::RemovePIEPrefix(It->GetLevel()->GetPackage()->GetName()));
		UE_LOG(LogCNGame, Display, TEXT("  %s  order %d  at %s  (%s)"),
			*It->CheckpointId.ToString(), It->Order, *It->GetActorLocation().ToCompactString(), *LevelName);
	}
}

void UCNCheckpointSubsystem::DebugGoto(UWorld* World, FName CheckpointId)
{
	if (!World) return;

	// Checkpoints in unloaded zones are not in the world yet: load every sublevel first.
	for (ULevelStreaming* Streaming : World->GetStreamingLevels())
	{
		if (Streaming)
		{
			Streaming->SetShouldBeLoaded(true);
			Streaming->SetShouldBeVisible(true);
		}
	}
	World->FlushLevelStreaming(EFlushLevelStreamingType::Full);

	for (TActorIterator<ACNCheckpoint> It(World); It; ++It)
	{
		if (It->CheckpointId == CheckpointId)
		{
			ActiveFail = ECNFailState::None;
			if (ActivateCheckpoint(*It, /*bForce*/ true))
			{
				RetryFromCheckpoint();
			}
			return;
		}
	}

	UE_LOG(LogCNGame, Warning, TEXT("CN.Checkpoint.Goto: no checkpoint '%s' (CN.Checkpoint.List shows them)"), *CheckpointId.ToString());
}

#undef LOCTEXT_NAMESPACE
