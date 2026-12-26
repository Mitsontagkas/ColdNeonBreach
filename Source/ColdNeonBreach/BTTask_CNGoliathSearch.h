// Cold Neon: Breach - Goliath Behavior Tree (vertical slice build order, S7, GDD 4.3).

#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTTaskNode.h"
#include "BTTask_CNGoliathSearch.generated.h"

class AStateAIController;

/**
 * Walks to the last noise, pulse or known position, then searches random points around it for SearchSeconds.
 * Anything heard in the meantime sends it to the new source and restarts the time. When the time runs out it
 * clears SearchLocation, so the tree falls back to the patrol.
 */
UCLASS()
class COLDNEONBREACH_API UBTTask_CNGoliathSearch : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UBTTask_CNGoliathSearch();

	/** Counts from the arrival at the source. */
	UPROPERTY(EditAnywhere, Category = "Goliath", meta = (ClampMin = "0.0", Units = "s"))
	float SearchSeconds = 20.0f;

	UPROPERTY(EditAnywhere, Category = "Goliath", meta = (ClampMin = "100.0", Units = "cm"))
	float SearchRadius = 600.0f;

	/** Stands and scans this long at every point. */
	UPROPERTY(EditAnywhere, Category = "Goliath", meta = (ClampMin = "0.1", Units = "s"))
	float PauseSeconds = 2.0f;

	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual uint16 GetInstanceMemorySize() const override;
	virtual FString GetStaticDescription() const override;

protected:
	virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;

private:
	void GoToSource(AStateAIController& Controller, uint8* NodeMemory) const;
	void GoToRandomPoint(AStateAIController& Controller, uint8* NodeMemory) const;
	void SetScanning(AStateAIController& Controller, uint8* NodeMemory, bool bScan) const;
};
