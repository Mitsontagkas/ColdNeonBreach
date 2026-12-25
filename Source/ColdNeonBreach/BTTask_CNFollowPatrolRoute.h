// Cold Neon: Breach - spline patrol routes (vertical slice build order, S2).

#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTTaskNode.h"
#include "BTTask_CNFollowPatrolRoute.generated.h"

class AStateAIController;
class UCNPatrolComponent;

/**
 * One leg of the pawn's patrol route: walk to the current point, wait there (optionally facing a direction),
 * then target the next point and succeed. The tree loops, so BT_Patrol only needs this task.
 */
UCLASS()
class COLDNEONBREACH_API UBTTask_CNFollowPatrolRoute : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UBTTask_CNFollowPatrolRoute();

	/** How close to the point counts as arrived (cm, on top of the capsule radius). */
	UPROPERTY(EditAnywhere, Category = "Patrol", meta = (ClampMin = "5.0", Units = "cm"))
	float AcceptanceRadius = 30.0f;

	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual uint16 GetInstanceMemorySize() const override;
	virtual FString GetStaticDescription() const override;

protected:
	virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;

private:
	void BeginWait(AStateAIController& Controller, UCNPatrolComponent& Patrol, uint8* NodeMemory) const;
	void BeginRetry(UCNPatrolComponent& Patrol, uint8* NodeMemory) const;
};
