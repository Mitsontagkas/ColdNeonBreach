// Cold Neon: Breach - searchlight drones of the Zone B streets (vertical slice build order, S4).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CNPatrolDrone.generated.h"

class ACNPatrolRoute;
class UBiometricsComponent;
class UHealthComponent;
class USceneComponent;
class USpotLightComponent;
class UStaticMeshComponent;

UENUM(BlueprintType)
enum class ECNDroneState : uint8
{
	/** Flies its route with the searchlight ahead of it. */
	Patrol,
	/** Holds position and keeps the light on the player (or on where it last saw him). */
	Locked,
	/** Light off and blind: grid dip, blackout or EMP. */
	Offline
};

/**
 * A drone that flies a CN Patrol Route at FlightHeight and searches the street with a spotlight. The spotlight is its
 * sight: what is lit and not behind cover is seen.
 *
 * Seeing the player for DetectionTime seconds locks the light on him, raises his BPM (danger source) and calls every
 * Enforcer within AlarmRadius. It never attacks or chases. Breaking line of sight for LoseTime seconds shakes it off.
 *
 * In a grid dip (UCNSyncCycleSubsystem) it flies on without light and sees nothing. An EMP also stops it in place.
 *
 * The actor itself moves on the ground, under the visible drone. That is where an EMP decoy lands, so EMPRadius is
 * measured from there and not from FlightHeight above it.
 */
UCLASS()
class COLDNEONBREACH_API ACNPatrolDrone : public AActor
{
	GENERATED_BODY()

public:
	ACNPatrolDrone();

	virtual void Tick(float DeltaTime) override;
	virtual void OnConstruction(const FTransform& Transform) override;

	// --- Components ---

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Drone|Components")
	TObjectPtr<USceneComponent> Root;

	/** FlightHeight above the root. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Drone|Components")
	TObjectPtr<USceneComponent> Hover;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Drone|Components")
	TObjectPtr<UStaticMeshComponent> BodyMesh;

	/** Pitches the searchlight. Its rotation comes from LightPitch. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Drone|Components")
	TObjectPtr<USceneComponent> LightPivot;

	/** Cone and radius follow ViewHalfAngle / ViewDistance. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Drone|Components")
	TObjectPtr<USpotLightComponent> SearchLight;

	/** Takes the EMP. The drone cannot be shot down. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Drone|Components")
	TObjectPtr<UHealthComponent> Health;

	// --- Flight ---

	/** Draw it on the ground, like the route of an Enforcer. Empty = the drone hovers where it is placed. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Drone|Flight")
	TObjectPtr<ACNPatrolRoute> Route;

	/** Route point to start from. -1 = the nearest one. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Drone|Flight", meta = (ClampMin = "-1"))
	int32 StartPoint = -1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drone|Flight", meta = (ClampMin = "0", Units = "cm"))
	float FlightHeight = 600.0f;

	/** cm/s [TUNE] */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight", meta = (ClampMin = "0"))
	float FlightSpeed = 250.0f;

	/** Degrees per second. It turns on the spot before it flies on. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight", meta = (ClampMin = "1"))
	float TurnSpeed = 90.0f;

	// --- Searchlight [TUNE] ---

	/** Degrees from the horizon. -90 = straight down, less = further ahead. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Searchlight", meta = (ClampMin = "-90", ClampMax = "0"))
	float LightPitch = -35.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Searchlight", meta = (ClampMin = "5", ClampMax = "80"))
	float ViewHalfAngle = 25.0f;

	/** Along the light, not along the ground. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Searchlight", meta = (ClampMin = "100", Units = "cm"))
	float ViewDistance = 2000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Searchlight", meta = (ClampMin = "0"))
	float LightIntensity = 12000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Searchlight")
	FLinearColor PatrolColor = FLinearColor(0.75f, 0.85f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Searchlight")
	FLinearColor LockedColor = FLinearColor(1.0f, 0.06f, 0.04f);

	// --- Detection [TUNE] ---

	/** Seconds in the light before it locks on. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Detection", meta = (ClampMin = "0.05", Units = "s"))
	float DetectionTime = 0.5f;

	/** Seconds without line of sight before a locked drone gives up. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Detection", meta = (ClampMin = "0", Units = "s"))
	float LoseTime = 8.0f;

	/** Enforcers this close to the player answer the alarm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Detection", meta = (ClampMin = "0", Units = "cm"))
	float AlarmRadius = 4000.0f;

	/** Seconds between two position updates to the Enforcers while it still sees the player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Detection", meta = (ClampMin = "0.5", Units = "s"))
	float AlarmRepeatInterval = 3.0f;

	// --- API ---

	UFUNCTION(BlueprintPure, Category = "Drone")
	ECNDroneState GetDroneState() const { return State; }

	/** The lit ground as the phone map draws it: a ring segment around the drone, from near to far (cm). */
	void GetLitGround(float& OutNear, float& OutFar, float& OutHalfAngle) const;

	/** For the Blueprint child: siren on Locked, engine sound down on Offline. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Drone")
	void OnDroneStateChanged(ECNDroneState OldState, ECNDroneState NewState);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void UpdatePatrol(float DeltaTime);
	void UpdateDetection(float DeltaTime, bool bSees);
	void UpdateLocked(float DeltaTime, APawn* Player, bool bSees);

	/** Yaw of the body and pitch of the light. True when both have arrived. */
	bool TurnTo(float WorldYaw, float Pitch, float DeltaTime);

	bool CanSeePlayer(const APawn* Player) const;
	void RaiseAlarm(APawn* Player);
	void SetState(ECNDroneState NewState);
	void SetDangerTarget(UBiometricsComponent* NewTarget);
	void UpdateLight();

	ECNDroneState State = ECNDroneState::Patrol;

	/** Where a drone without a route looks: the yaw it was placed with. */
	float HomeYaw = 0.0f;

	int32 CurrentPoint = INDEX_NONE;
	int32 RouteDirection = 1;
	bool bAtPoint = false;
	float WaitTimeLeft = 0.0f;

	/** 0-1, full = locked. */
	float Detection = 0.0f;
	float UnseenTime = 0.0f;
	float AlarmCooldown = 0.0f;
	FVector LastSeenLocation = FVector::ZeroVector;

	TWeakObjectPtr<UBiometricsComponent> DangerTarget;
};
