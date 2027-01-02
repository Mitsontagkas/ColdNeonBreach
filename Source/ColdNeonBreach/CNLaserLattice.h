// Cold Neon: Breach - facecrime laser lattice of the Zone A maintenance turnstile (A4).

#pragma once

#include "CoreMinimal.h"
#include "CNEnforcerCall.h"
#include "GameFramework/Actor.h"
#include "CNLaserLattice.generated.h"

class APawn;
class UBiometricsComponent;
class UBoxComponent;
class UInstancedStaticMeshComponent;
class UPointLightComponent;
class USceneComponent;

/**
 * Red beams across the turnstile, with two ways through:
 *  - Scan: stand still in front of them for ScanSeconds, breathing, with a pulse under MaxBPM. They go out for good.
 *  - Stutter: with every holo stutter of the grid (UCNSyncCycleSubsystem::OnHoloStutter) they go out for
 *    StutterSeconds. Whoever is past the middle when they return is through.
 *
 * Touching lit beams, or standing in front of them for PatienceSeconds without a clean scan, raises the facecrime alarm:
 * no more stutter, and the player has to wait for the nearest Enforcer with Questions (FCNEnforcerCall). If the player passes that
 * interrogation the beams go out for good. If nobody asks in AlarmSeconds, the scan starts over, so the player can never
 * get stuck.
 *
 * The actors with the tag "Holo" (the hologram and its light) disappear together with the beams in a stutter.
 *
 * Place the actor on the floor in the middle of the opening, with its arrow (X) in the walking direction. Only the side
 * the arrow comes from is checked. The beams block only pawns: Enforcers see and talk through them.
 */
UCLASS()
class COLDNEONBREACH_API ACNLaserLattice : public AActor
{
	GENERATED_BODY()

public:
	ACNLaserLattice();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void Tick(float DeltaTime) override;

	// --- Components ---

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Lattice|Components")
	TObjectPtr<USceneComponent> Root;

	/** The scan runs while the player is in here, in front of the beams. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Lattice|Components")
	TObjectPtr<UBoxComponent> Trigger;

	/** Invisible, stops pawns while the beams are lit. Its size follows LatticeWidth and LatticeHeight. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Lattice|Components")
	TObjectPtr<UBoxComponent> Blocker;

	/** The look. Give it a glowing material. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Lattice|Components")
	TObjectPtr<UInstancedStaticMeshComponent> Beams;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Lattice|Components")
	TObjectPtr<UPointLightComponent> LatticeLight;

	// --- Scan ---

	/** At this BPM or above the scan does not run. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lattice|Scan", meta = (ClampMin = "60"))
	float MaxBPM = 80.0f;

	/** How long the player stands still. Any movement starts it over. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lattice|Scan", meta = (ClampMin = "0.1", Units = "s"))
	float ScanSeconds = 2.0f;

	/** Slower than this counts as standing still. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lattice|Scan", meta = (ClampMin = "1", Units = "cm/s"))
	float StillSpeed = 15.0f;

	/** Time in front of the beams without a clean scan before the alarm. A scan that is running may finish. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lattice|Scan", meta = (ClampMin = "3", Units = "s"))
	float PatienceSeconds = 10.0f;

	// --- Stutter ---

	/** 0 = the beams never stutter. The interval is the console variable CN.Grid.HoloStutter. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lattice|Stutter", meta = (ClampMin = "0", Units = "s"))
	float StutterSeconds = 0.5f;

	// --- Alarm ---

	/** The suspicion meter goes up to this, so the Enforcer comes to ask. Keep it between 50 and 99. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lattice|Alarm", meta = (ClampMin = "50", ClampMax = "99"))
	float AlarmSuspicion = 60.0f;

	/** After this long without an interrogation the scan starts over. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lattice|Alarm", meta = (ClampMin = "5", Units = "s"))
	float AlarmSeconds = 40.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lattice|Alarm", meta = (ClampMin = "0", Units = "cm"))
	float ResponderRadius = 8000.0f;

	// --- Beams ---

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lattice|Beams", meta = (ClampMin = "50", Units = "cm"))
	float LatticeWidth = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lattice|Beams", meta = (ClampMin = "100", Units = "cm"))
	float LatticeHeight = 300.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lattice|Beams", meta = (ClampMin = "10", Units = "cm"))
	float BeamSpacing = 25.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lattice|Beams", meta = (ClampMin = "0.5", Units = "cm"))
	float BeamThickness = 1.5f;

	/** The beams also go out for an Enforcer this close, unless the player is in front of the beams. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lattice|Beams", meta = (ClampMin = "60", Units = "cm"))
	float EnforcerOpenDistance = 120.0f;

	// --- API ---

	UFUNCTION(BlueprintPure, Category = "Lattice")
	bool IsOpen() const { return State == EState::Open; }

	/** The beams go out for good (scripted beats, cheats). */
	UFUNCTION(BlueprintCallable, Category = "Lattice")
	void OpenLattice();

	// --- Events for the Blueprint child (sound) ---

	/** The player stepped in front of the beams. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Lattice")
	void OnScanStarted();

	/** The hitch sound goes here. Also after the beams are out for good, because the hologram still stutters. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Lattice")
	void OnStutter();

	UFUNCTION(BlueprintImplementableEvent, Category = "Lattice")
	void OnAlarmRaised();

	UFUNCTION(BlueprintImplementableEvent, Category = "Lattice")
	void OnLatticeOpened();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	enum class EState : uint8
	{
		Active,
		/** An Enforcer is on the way, the player waits for him. */
		Alarm,
		Open
	};

	/** Why the scan does not run. */
	enum class EScanIssue : uint8
	{
		None,
		Moving,
		Pulse,
		Breath
	};

	UFUNCTION()
	void HandleHoloStutter();

	UFUNCTION()
	void HandleInterrogationFinished(bool bPassed);

	/** The player can be judged: not dead, not in a conversation and not already hunted. */
	static bool CanJudge(const UBiometricsComponent* Bio);

	void UpdateScan(float DeltaTime, const APawn* Player, const UBiometricsComponent& Bio);
	void EndScan();
	void UpdateAlarm(float DeltaTime);
	void RaiseAlarm(const FText& HUDReason, const TCHAR* LogReason);

	/** Decides if the beams are lit. */
	void UpdateBeams(const APawn* Player);
	void SetBeamsLit(bool bLit);
	void UpdateLight() const;

	/** Relative to the middle of the beams. X < 0 = in front of them. */
	FVector GetPlayerOffset(const APawn& Player) const;

	/** The player's capsule reaches the beams, or comes closer than Margin. */
	bool IsPlayerInBeams(const APawn& Player, double Margin) const;

	void SetHoloHidden(bool bHide);

	EState State = EState::Active;
	bool bBeamsLit = true;

	bool bScanning = false;
	EScanIssue ScanIssue = EScanIssue::None;
	float ScanTime = 0.0f;
	float PatienceLeft = 0.0f;

	float StutterTimeLeft = 0.0f;
	float AlarmTimeLeft = 0.0f;
	FCNEnforcerCall EnforcerCall;
	bool bIgnoreTouch = false;

	/** Hidden by the running stutter, so an actor that was already hidden stays hidden. */
	TArray<TWeakObjectPtr<AActor>> HiddenHolo;

	float LightIntensity = 0.0f;
};
