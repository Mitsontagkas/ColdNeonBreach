// Cold Neon: Breach - heartbeat sensors of the Zone C sensory junction (C5).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CNHeartbeatSensor.generated.h"

class UPointLightComponent;
class USceneComponent;
class UStaticMeshComponent;

/**
 * A red wave that runs down the corridor every WaveInterval seconds and reads the player's heartbeat.
 *
 * Place the actor on the floor at the emitter end, with its arrow (X) along the corridor. If the wave reaches the
 * player while their BPM is above ThresholdBPM, an alarm starts counting down; when it ends, the nearest Enforcer
 * is sent to where the player was read. Blind() (ACNSplicePanel) stops the waves and cancels a running alarm.
 */
UCLASS()
class COLDNEONBREACH_API ACNHeartbeatSensor : public AActor
{
	GENERATED_BODY()

public:
	ACNHeartbeatSensor();

	virtual void Tick(float DeltaTime) override;
	virtual void OnConstruction(const FTransform& Transform) override;

	// --- Components ---

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sensor|Components")
	TObjectPtr<USceneComponent> Root;

	/** Moves down the corridor. Hidden between two waves. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sensor|Components")
	TObjectPtr<USceneComponent> WaveRoot;

	/** Use the engine Cube: it is scaled to a thin wall of Width x Height. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sensor|Components")
	TObjectPtr<UStaticMeshComponent> WaveMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sensor|Components")
	TObjectPtr<UPointLightComponent> WaveLight;

	// --- Corridor ---

	/** How far the wave travels along the actor's X. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sensor|Corridor", meta = (ClampMin = "100", Units = "cm"))
	float Length = 1200.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sensor|Corridor", meta = (ClampMin = "50", Units = "cm"))
	float Width = 300.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sensor|Corridor", meta = (ClampMin = "50", Units = "cm"))
	float Height = 300.0f;

	/** Also reads the player this far outside the corridor walls, so the L6 niche is not a safe spot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sensor|Corridor", meta = (ClampMin = "0", Units = "cm"))
	float SideReach = 250.0f;

	// --- Wave [TUNE] ---

	/** Seconds from the start of one wave to the start of the next. Keep it above Length / WaveSpeed, or the wave is cut short. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sensor|Wave", meta = (ClampMin = "1", Units = "s"))
	float WaveInterval = 6.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sensor|Wave", meta = (ClampMin = "50"))
	float WaveSpeed = 600.0f;

	/** OnWaveWarning fires this long before each wave (the low thump). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sensor|Wave", meta = (ClampMin = "0", Units = "s"))
	float WarningSeconds = 0.5f;

	/** Above this BPM the wave detects the player. Same as the audible pulse threshold. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sensor|Wave")
	float ThresholdBPM = 90.0f;

	// --- Alarm [TUNE] ---

	/** Seconds between the detection and the Enforcer leaving. A splice in this time cancels the alarm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sensor|Alarm", meta = (ClampMin = "0", Units = "s"))
	float AlarmDelay = 10.0f;

	/** Only Enforcers this close to the sensor answer the alarm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sensor|Alarm", meta = (ClampMin = "0", Units = "cm"))
	float ResponderRadius = 4000.0f;

	// --- API ---

	/** Stops the waves for Seconds and cancels an alarm that has not been answered yet. */
	UFUNCTION(BlueprintCallable, Category = "Sensor")
	void Blind(float Seconds);

	UFUNCTION(BlueprintPure, Category = "Sensor")
	bool IsBlind() const { return BlindTimeLeft > 0.0f; }

	UFUNCTION(BlueprintPure, Category = "Sensor")
	bool IsAlarmRunning() const { return bAlarmRunning; }

	// --- Events for the Blueprint child (sound, lights) ---

	UFUNCTION(BlueprintImplementableEvent, Category = "Sensor")
	void OnWaveWarning();

	/** The wave passed the player. bDetected = their BPM was too high. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Sensor")
	void OnPlayerScanned(bool bDetected);

	/** true = the alarm started, false = it was cancelled or an Enforcer was sent. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Sensor")
	void OnAlarmChanged(bool bRunning);

	/** true = spliced, false = the waves are back. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Sensor")
	void OnBlindChanged(bool bBlind);

protected:
	virtual void BeginPlay() override;

private:
	void UpdateWave(float DeltaTime);
	void SetWaveRunning(bool bRunning);
	void ScanPlayer();
	void UpdateAlarm(float DeltaTime);
	void SetAlarmRunning(bool bRunning);
	void SendResponder() const;

	float TimeToWave = 0.0f;
	bool bWarned = false;

	bool bWaveRunning = false;
	/** How far the running wave has travelled (cm along X). */
	float WaveDistance = 0.0f;
	bool bScannedThisWave = false;

	float BlindTimeLeft = 0.0f;

	bool bAlarmRunning = false;
	float AlarmTimeLeft = 0.0f;
	FVector AlarmLocation = FVector::ZeroVector;
};
