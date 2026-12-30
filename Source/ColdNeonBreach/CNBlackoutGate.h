// Cold Neon: Breach - magnetic gate and scripted blackout of the Zone A service tunnel (A4).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CNBlackoutGate.generated.h"

class UBoxComponent;
class UInstancedStaticMeshComponent;
class USceneComponent;

/**
 * SYNC_CYCLE_INTERRUPT: the player steps into the trigger, the grid counts down and the lights of the tunnel go out one
 * by one, the farthest first. The gate is held by a magnetic lock, so it drops the moment the power is cut and stays
 * open. The dark lasts BlackoutSeconds.
 *
 * The lights are the actors with the tag "Grid" (UCNSyncCycleSubsystem), which also does the counting. When the level
 * of the gate unloads, the blackout ends, so it never follows the player into Zone B.
 *
 * Place the actor on the floor in the middle of the tunnel, with its arrow (X) in the walking direction.
 */
UCLASS()
class COLDNEONBREACH_API ACNBlackoutGate : public AActor
{
	GENERATED_BODY()

public:
	ACNBlackoutGate();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void Tick(float DeltaTime) override;

	// --- Components ---

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Blackout|Components")
	TObjectPtr<USceneComponent> Root;

	/** The countdown starts when the player is in here. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Blackout|Components")
	TObjectPtr<UBoxComponent> Trigger;

	/** Invisible, stops the player. Its size follows GateWidth and GateHeight. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Blackout|Components")
	TObjectPtr<UBoxComponent> Blocker;

	/** The look: a grille, so the player sees the lights of the tunnel go out behind it. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Blackout|Components")
	TObjectPtr<UInstancedStaticMeshComponent> Bars;

	// --- Blackout ---

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blackout", meta = (ClampMin = "1", Units = "s"))
	float CountdownSeconds = 20.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blackout", meta = (ClampMin = "5", Units = "s"))
	float BlackoutSeconds = 60.0f;

	/** The lights go out one by one in the last seconds of the countdown. 0 = all together at the end. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blackout", meta = (ClampMin = "0", Units = "s"))
	float LightsOutSeconds = 10.0f;

	/** Grid lights this far from the gate take part in that. Any others go out with the power. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blackout", meta = (ClampMin = "0", Units = "cm"))
	float LightsOutRadius = 6000.0f;

	// --- Gate ---

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blackout|Gate", meta = (ClampMin = "100", Units = "cm"))
	float GateWidth = 600.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blackout|Gate", meta = (ClampMin = "100", Units = "cm"))
	float GateHeight = 350.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blackout|Gate", meta = (ClampMin = "10", Units = "cm"))
	float BarSpacing = 30.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blackout|Gate", meta = (ClampMin = "1", Units = "cm"))
	float BarThickness = 5.0f;

	/** The gate drops this fast into the floor. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blackout|Gate", meta = (ClampMin = "10"))
	float OpenSpeed = 700.0f;

	UFUNCTION(BlueprintPure, Category = "Blackout")
	bool IsOpen() const { return State == EState::Dark || State == EState::Done; }

	// --- Events for the Blueprint child (sound) ---

	UFUNCTION(BlueprintImplementableEvent, Category = "Blackout")
	void OnCountdownStarted();

	/** Every second, from CountdownSeconds down to 1. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Blackout")
	void OnCountdownTick(int32 SecondsLeft);

	/** Dark, and the gate drops. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Blackout")
	void OnPowerCut();

	/** 3, 2, 1 before the lights come back. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Blackout")
	void OnPowerReturning(int32 SecondsLeft);

	UFUNCTION(BlueprintImplementableEvent, Category = "Blackout")
	void OnPowerBack();

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	enum class EState : uint8
	{
		Idle,
		Countdown,
		Dark,
		/** The power is back. The gate stays open, so nobody gets stuck behind it. */
		Done
	};

	bool IsPlayerInTrigger() const;
	void UpdateCountdown();
	void OpenGate();
	void UpdateDark();

	EState State = EState::Idle;
	/** Last whole second that was announced. */
	int32 LastSecond = 0;
};
