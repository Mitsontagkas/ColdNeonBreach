// Cold Neon: Breach - time limit for leaving the Data-Hub (vertical slice build order, Zone B, B6).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CNExitTimer.generated.h"

class APawn;
class ATerminal;
class UArrowComponent;
class USceneComponent;

/**
 * Starts when the interrogator-bot of the Terminal is done with Kaelen, whether he passed or not. A terminal without a
 * bot starts it with the hack. At zero the diagnostic team arrives: TeamSize Enforcers go to the terminal. Living ones
 * near the terminal count, the missing ones appear at this actor. It is not a fail, the player can still hide and leave.
 *
 * The next checkpoint (C-CP1), or this level unloading, means that the player got out.
 *
 * Place the actor on the floor where the team comes in, out of the player's sight, with its arrow (X) in the walking
 * direction.
 */
UCLASS()
class COLDNEONBREACH_API ACNExitTimer : public AActor
{
	GENERATED_BODY()

public:
	ACNExitTimer();

	virtual void Tick(float DeltaTime) override;

	// --- Components ---

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Exit Timer|Components")
	TObjectPtr<USceneComponent> Root;

	/** The team appears here, side by side, and looks along the arrow. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Exit Timer|Components")
	TObjectPtr<UArrowComponent> TeamArrow;

	// --- Exit timer ---

	/** The team comes to look at this one. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Exit Timer")
	TObjectPtr<ATerminal> Terminal;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Exit Timer", meta = (ClampMin = "5", Units = "s"))
	float ExitSeconds = 90.0f;

	/** BP_HumanEnforcer. Empty = only the living Enforcers come. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Exit Timer|Team")
	TSubclassOf<APawn> EnforcerClass;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Exit Timer|Team", meta = (ClampMin = "0", ClampMax = "4"))
	int32 TeamSize = 2;

	/** Living Enforcers this close to the terminal, on the same level, are part of the team. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Exit Timer|Team", meta = (ClampMin = "0", Units = "cm"))
	float CallRadius = 4000.0f;

	UFUNCTION(BlueprintPure, Category = "Exit Timer")
	bool IsRunning() const { return State == EState::Running; }

	/** 0 when it does not run. */
	UFUNCTION(BlueprintPure, Category = "Exit Timer")
	float GetSecondsLeft() const { return IsRunning() ? FMath::Max(SecondsLeft, 0.0f) : 0.0f; }

	/** Ignored once it has started. Seconds <= 0 = ExitSeconds. Also console CN.ExitTimer.Start. */
	UFUNCTION(BlueprintCallable, Category = "Exit Timer")
	void StartExitTimer(float Seconds = 0.0f);

	// --- Events for the Blueprint child (siren, red light) ---

	UFUNCTION(BlueprintImplementableEvent, Category = "Exit Timer")
	void OnExitTimerStarted();

	/** Every second, down to 1. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Exit Timer")
	void OnExitTimerTick(int32 WholeSecondsLeft);

	UFUNCTION(BlueprintImplementableEvent, Category = "Exit Timer")
	void OnTeamArrived();

	/** The player reached the next checkpoint, before or after the team arrived. Not fired when the level unloads first. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Exit Timer")
	void OnPlayerGotOut();

protected:
	virtual void BeginPlay() override;

private:
	enum class EState : uint8
	{
		Idle,
		Running,
		/** The team is here. */
		Arrived,
		GotOut
	};

	UFUNCTION()
	void HandleIdentifyFinished(bool bPassed);

	void UpdateCountdown(float DeltaTime);
	void TeamArrives();
	/** Sends the living Enforcers near the terminal to it. Returns how many. */
	int32 CallTeam() const;

	EState State = EState::Idle;
	/** The bot of the terminal starts the timer, not the hack. */
	bool bWaitForScan = false;
	float SecondsLeft = 0.0f;
	/** Last whole second that was announced. */
	int32 LastSecond = 0;
	/** The first HUD line waits until the result of the scan was on screen. */
	float FirstMessageLeft = 0.0f;
	/** New Enforcers get their orders a moment after they appear. */
	float OrderLeft = 0.0f;
	int32 StartCheckpointOrder = 0;
	/** Where the player stood at the terminal, so the team can get there. */
	FVector TeamTarget = FVector::ZeroVector;
};
