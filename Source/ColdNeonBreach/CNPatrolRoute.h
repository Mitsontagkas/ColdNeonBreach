// Cold Neon: Breach - spline patrol routes (vertical slice build order, S2).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CNPatrolRoute.generated.h"

class USplineComponent;

UENUM(BlueprintType)
enum class ECNPatrolMode : uint8
{
	Loop     UMETA(DisplayName = "Loop (last point goes to the first)"),
	PingPong UMETA(DisplayName = "Ping-pong (walks back the same way)")
};

/** What the enemy does at one spline point. Points without an entry use the route's DefaultWaitSeconds. */
USTRUCT(BlueprintType)
struct FCNPatrolStop
{
	GENERATED_BODY()

	/** Spline point this applies to (the first point is 0). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Patrol", meta = (ClampMin = "0"))
	int32 PointIndex = 0;

	/** Seconds to stand there. 0 = walk through. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Patrol", meta = (ClampMin = "0.0", Units = "s"))
	float WaitSeconds = 3.0f;

	/** Turn to FacingYaw while waiting (a guard looking down a corridor). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Patrol")
	bool bFaceDirection = false;

	/** World yaw in degrees, same as the Rotation Z of an actor in the Editor. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Patrol", meta = (EditCondition = "bFaceDirection", Units = "deg"))
	float FacingYaw = 0.0f;
};

/**
 * A patrol path. Every spline point is a waypoint: the enemy walks from point to point on the NavMesh,
 * so the segments are forced to straight lines and the Editor shows what will be walked.
 * Assign it to an enemy through its UCNPatrolComponent; several enemies can share one route.
 */
UCLASS()
class COLDNEONBREACH_API ACNPatrolRoute : public AActor
{
	GENERATED_BODY()

public:
	ACNPatrolRoute();

	virtual void OnConstruction(const FTransform& Transform) override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Patrol")
	ECNPatrolMode Mode = ECNPatrolMode::Loop;

	/** Wait at points that have no entry in Stops. 0 = walk through. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Patrol", meta = (ClampMin = "0.0", Units = "s"))
	float DefaultWaitSeconds = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Patrol", meta = (TitleProperty = "PointIndex"))
	TArray<FCNPatrolStop> Stops;

	UFUNCTION(BlueprintPure, Category = "Patrol")
	int32 GetNumPoints() const;

	UFUNCTION(BlueprintPure, Category = "Patrol")
	FVector GetPointLocation(int32 PointIndex) const;

	float GetWaitSeconds(int32 PointIndex) const;

	/** True if the enemy must face a direction at this point. OutDirection is a unit vector. */
	bool GetFacing(int32 PointIndex, FVector& OutDirection) const;

	/** Closest point to Location, INDEX_NONE for an empty route. */
	int32 FindNearestPoint(const FVector& Location) const;

	/** The point after PointIndex. InOutDirection (+1 / -1) flips at the ends of a ping-pong route. */
	int32 GetNextPoint(int32 PointIndex, int32& InOutDirection) const;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Patrol")
	TObjectPtr<USplineComponent> Spline;

private:
	const FCNPatrolStop* FindStop(int32 PointIndex) const;
};
