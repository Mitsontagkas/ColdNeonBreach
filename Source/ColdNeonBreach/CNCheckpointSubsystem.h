// Cold Neon: Breach - checkpoints and fail states (vertical slice build order, S0).

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Engine/World.h"
#include "CNCheckpointSubsystem.generated.h"

class ACNCheckpoint;
class AController;
class AGameModeBase;
class APawn;

/** How a run ended. GDD: Arrest (Enforcer grab), Terminated (Goliath), Blackout (cardiac overload). */
UENUM(BlueprintType)
enum class ECNFailState : uint8
{
	None,
	Arrest,
	Terminated,
	Blackout
};

/** Player inventory/meters captured when a checkpoint activates and restored on respawn. -1 = not captured. */
USTRUCT(BlueprintType)
struct FCNCheckpointSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Checkpoint")
	int32 Ammo = -1;

	UPROPERTY(BlueprintReadOnly, Category = "Checkpoint")
	int32 EMPChips = -1;

	/** Whisper Trace (0-100). */
	UPROPERTY(BlueprintReadOnly, Category = "Checkpoint")
	float Trace = -1.0f;

	/** Trace does not decay below this (prints left in the previous zone). */
	UPROPERTY(BlueprintReadOnly, Category = "Checkpoint")
	float TraceFloor = 0.0f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FOnCNFailStateSignature, ECNFailState, Cause, FText, Title, FText, Subtitle, int32, FailCount);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCNCheckpointActivatedSignature, FName, CheckpointId);

/**
 * Remembers the last checkpoint across level reloads and owns the three fail states.
 *
 * Respawn (option A, chosen 20 Dec): a fail reloads the persistent map. AColdNeonBreachGameMode::RestartPlayer
 * asks this subsystem first; it loads the checkpoint's sublevels, spawns the pawn at the stored transform and
 * restores the snapshot (ammo, EMP, Trace) one tick later. Nothing from the old run (hacks, hiding, AI timers)
 * survives the reload.
 *
 * The checkpoint is cleared when a front-end map (L_MainMenu) loads, or when a different map loads.
 */
UCLASS()
class COLDNEONBREACH_API UCNCheckpointSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	static UCNCheckpointSubsystem* Get(const UObject* WorldContextObject);

	// --- Checkpoints ---

	/**
	 * Makes this the respawn point. Ignored while a fail is active, and (unless bForce) when the checkpoint's
	 * Order is not higher than the current one, so walking back over an old checkpoint changes nothing.
	 */
	UFUNCTION(BlueprintCallable, Category = "Checkpoint")
	bool ActivateCheckpoint(ACNCheckpoint* Checkpoint, bool bForce = false);

	UFUNCTION(BlueprintCallable, Category = "Checkpoint")
	void ClearCheckpoint();

	UFUNCTION(BlueprintPure, Category = "Checkpoint")
	bool HasCheckpoint() const { return !CurrentId.IsNone(); }

	UFUNCTION(BlueprintPure, Category = "Checkpoint")
	FName GetCurrentCheckpointId() const { return CurrentId; }

	UFUNCTION(BlueprintPure, Category = "Checkpoint")
	int32 GetCurrentCheckpointOrder() const { return CurrentOrder; }

	// --- C7 extraction ---

	/** 0-1. Survives the reload after a fail, resets with the checkpoint. ACNExtractionPoint decides how much is kept. */
	float GetExtractionProgress() const { return ExtractionProgress; }
	void SetExtractionProgress(float NewProgress) { ExtractionProgress = NewProgress; }

	// --- Fail states ---

	/**
	 * Ends the run: the player is taken out of play (bHasPassedOut) and OnFailStateTriggered fires so the HUD
	 * shows the fail screen. Only the first fail counts until the level reloads. Arrest/Terminated are ignored
	 * in god mode.
	 */
	UFUNCTION(BlueprintCallable, Category = "Checkpoint|Fail")
	bool TriggerFail(ECNFailState Cause, AActor* FailInstigator);

	UFUNCTION(BlueprintPure, Category = "Checkpoint|Fail")
	bool IsFailActive() const { return ActiveFail != ECNFailState::None; }

	UFUNCTION(BlueprintPure, Category = "Checkpoint|Fail")
	ECNFailState GetActiveFail() const { return ActiveFail; }

	/** Fails of this cause since the current checkpoint (None = all causes). Drives hints, e.g. Zone A5 after the first Terminated. */
	UFUNCTION(BlueprintPure, Category = "Checkpoint|Fail")
	int32 GetFailCount(ECNFailState Cause) const;

	/** Game Only input, hidden cursor, reload the persistent map. The player respawns at the last checkpoint. */
	UFUNCTION(BlueprintCallable, Category = "Checkpoint|Fail")
	void RetryFromCheckpoint();

	// --- Ending ---

	/**
	 * The slice is won: takes the player out of play (bHasPassedOut) without a fail screen, and from now on
	 * TriggerFail is ignored, so nothing can fail the run during the ending cinematic. Call it from
	 * ACNExtractionPoint::OnExtractionCompleted, right before the Level Sequence plays. Any map load resets it.
	 * Returns false when a fail screen is already open: do not play the ending then.
	 */
	UFUNCTION(BlueprintCallable, Category = "Checkpoint|Ending")
	bool BeginEnding();

	UFUNCTION(BlueprintPure, Category = "Checkpoint|Ending")
	bool IsEnding() const { return bEnding; }

	UPROPERTY(BlueprintAssignable, Category = "Checkpoint|Events")
	FOnCNFailStateSignature OnFailStateTriggered;

	UPROPERTY(BlueprintAssignable, Category = "Checkpoint|Events")
	FOnCNCheckpointActivatedSignature OnCheckpointActivated;

	// --- GameMode hook ---

	/**
	 * Called from AColdNeonBreachGameMode::RestartPlayer. Returns true when it handles the spawn (now, or once the
	 * checkpoint's sublevels are visible); false means "no checkpoint here, use the normal PlayerStart".
	 */
	bool TryRestartPlayerAtCheckpoint(AGameModeBase* GameMode, AController* Player);

	// --- Debug (console CN.Checkpoint.*, CN.Fail) ---

	void DebugList(UWorld* World) const;
	void DebugGoto(UWorld* World, FName CheckpointId);

private:
	void HandlePostWorldInit(UWorld* World, const UWorld::InitializationValues IVS);
	void SpawnAtCheckpoint(TWeakObjectPtr<AGameModeBase> GameMode, TWeakObjectPtr<AController> Player);
	void ApplySnapshot(APawn* Pawn) const;
	bool RequestCheckpointLevels(UWorld* World) const;
	static FString MakeFailKey(FName CheckpointId, ECNFailState Cause);
	static FText GetFailTitle(ECNFailState Cause);
	static FText GetFailSubtitle(ECNFailState Cause);

	/** Maps that reset progress when they load (main menu). */
	TArray<FString> FrontEndMaps = { TEXT("L_MainMenu") };

	FName CurrentId = NAME_None;
	int32 CurrentOrder = TNumericLimits<int32>::Lowest();
	FString CurrentMap;
	FTransform CurrentTransform = FTransform::Identity;
	TArray<FString> CurrentLevels;
	FCNCheckpointSnapshot CurrentSnapshot;
	/** Trace at the last fail since this checkpoint. A respawn keeps it, so dying never lowers the Trace. */
	float FailTrace = -1.0f;
	float ExtractionProgress = 0.0f;

	ECNFailState ActiveFail = ECNFailState::None;
	bool bEnding = false;
	TMap<FString, int32> FailCounts;

	FDelegateHandle PostWorldInitHandle;
	FTimerHandle SpawnWaitTimer;
	float SpawnWaitElapsed = 0.0f;
};
