// Cold Neon: Breach - spline patrol routes (vertical slice build order, S2).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CNPatrolComponent.generated.h"

class ACNPatrolRoute;
class UBehaviorTree;

/**
 * Goes on an enemy pawn: which route it patrols, and where on it it is right now. The progress lives here and
 * not in the Behavior Tree, so the patrol continues from the same point after a chase or an investigation.
 * Without a route the enemy keeps the old random patrol.
 */
UCLASS(ClassGroup = (ColdNeon), meta = (BlueprintSpawnableComponent, DisplayName = "CN Patrol"))
class COLDNEONBREACH_API UCNPatrolComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCNPatrolComponent();

	/** Route in the same level as the enemy. Set it on the placed enemy. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Patrol")
	TObjectPtr<ACNPatrolRoute> Route;

	/** First point to walk to. -1 = the closest one. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Patrol", meta = (ClampMin = "-1"))
	int32 StartPoint = -1;

	/** BT_Patrol. Set it once in the enemy Blueprint. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Patrol")
	TObjectPtr<UBehaviorTree> PatrolTree;

	/** Full Behavior Tree (BT_Goliath): runs all the time in place of the controller's FSM, patrol included.
	 *  Leave it empty for enemies that only patrol with a tree. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Patrol")
	TObjectPtr<UBehaviorTree> BrainTree;

	UFUNCTION(BlueprintPure, Category = "Patrol")
	bool HasRoute() const;

	/** The point the enemy is walking to or standing at. Only valid while HasRoute(). */
	int32 GetCurrentPoint();

	/** Done with the current point: target the next one. */
	void AdvancePoint();

	/** The current point could not be reached. After MaxMoveFailures in a row it is skipped. */
	void NotifyMoveFailed();

private:
	int32 CurrentPoint = INDEX_NONE;
	int32 Direction = 1;
	int32 MoveFailures = 0;
};
