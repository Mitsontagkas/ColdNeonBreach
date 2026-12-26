// Cold Neon: Breach - Goliath Behavior Tree (vertical slice build order, S7, GDD 4.3).

#include "BTTask_CNGoliathSearch.h"
#include "StateAIController.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "GameFramework/Pawn.h"
#include "NavigationSystem.h"
#include "Navigation/PathFollowingComponent.h"

namespace CNGoliathSearch
{
	struct FSearchMemory
	{
		/** AStateAIController::LastHeardTime this search already answered. */
		double HandledHeardTime;
		float SearchLeft;
		float PauseLeft;
		bool bReachedSource;
		bool bScanning;
	};
}

UBTTask_CNGoliathSearch::UBTTask_CNGoliathSearch()
{
	NodeName = TEXT("CN Goliath Search");
	bNotifyTick = true;
}

uint16 UBTTask_CNGoliathSearch::GetInstanceMemorySize() const
{
	return sizeof(CNGoliathSearch::FSearchMemory);
}

FString UBTTask_CNGoliathSearch::GetStaticDescription() const
{
	return FString::Printf(TEXT("Walk to SearchLocation, then search %.0f cm around it for %.0f s"), SearchRadius, SearchSeconds);
}

void UBTTask_CNGoliathSearch::GoToSource(AStateAIController& Controller, uint8* NodeMemory) const
{
	CNGoliathSearch::FSearchMemory* Memory = reinterpret_cast<CNGoliathSearch::FSearchMemory*>(NodeMemory);
	Memory->HandledHeardTime = Controller.LastHeardTime;
	Memory->SearchLeft = SearchSeconds;
	Memory->PauseLeft = PauseSeconds;

	// Already there (the player's pulse keeps coming from the same spot): keep scanning.
	Memory->bReachedSource = Controller.MoveToLocation(Controller.InvestigateLocation) == EPathFollowingRequestResult::AlreadyAtGoal;
	if (!Memory->bReachedSource)
	{
		SetScanning(Controller, NodeMemory, false);
	}
}

void UBTTask_CNGoliathSearch::SetScanning(AStateAIController& Controller, uint8* NodeMemory, bool bScan) const
{
	CNGoliathSearch::FSearchMemory* Memory = reinterpret_cast<CNGoliathSearch::FSearchMemory*>(NodeMemory);
	if (Memory->bScanning == bScan) return;
	Memory->bScanning = bScan;
	Controller.TriggerDroneScanner(bScan);
}

void UBTTask_CNGoliathSearch::GoToRandomPoint(AStateAIController& Controller, uint8* NodeMemory) const
{
	const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Controller.GetWorld());
	FNavLocation Point;
	// From where it stands, not from the source: the source can be off the NavMesh (a hiding spot, a catwalk).
	if (NavSys && NavSys->GetRandomReachablePointInRadius(Controller.GetPawn()->GetNavAgentLocation(), SearchRadius, Point)
		&& FVector::Dist2D(Point.Location, Controller.InvestigateLocation) <= SearchRadius)
	{
		SetScanning(Controller, NodeMemory, false);
		Controller.MoveToLocation(Point.Location);
	}
	// Otherwise it scans here for another pause and tries again.
}

EBTNodeResult::Type UBTTask_CNGoliathSearch::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	AStateAIController* Controller = Cast<AStateAIController>(OwnerComp.GetAIOwner());
	if (!Controller || !Controller->GetPawn()) return EBTNodeResult::Failed;

	Controller->TriggerDroneScanner(false);
	reinterpret_cast<CNGoliathSearch::FSearchMemory*>(NodeMemory)->bScanning = false;
	GoToSource(*Controller, NodeMemory);
	return EBTNodeResult::InProgress;
}

void UBTTask_CNGoliathSearch::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
	AStateAIController* Controller = Cast<AStateAIController>(OwnerComp.GetAIOwner());
	if (!Controller || !Controller->GetPawn())
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Failed);
		return;
	}

	CNGoliathSearch::FSearchMemory* Memory = reinterpret_cast<CNGoliathSearch::FSearchMemory*>(NodeMemory);
	if (Controller->LastHeardTime > Memory->HandledHeardTime)
	{
		GoToSource(*Controller, NodeMemory);
		return;
	}

	if (Memory->bReachedSource)
	{
		Memory->SearchLeft -= DeltaSeconds;
		if (Memory->SearchLeft <= 0.0f)
		{
			Controller->FinishBrainSearch();
			FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
			return;
		}
	}

	if (Controller->GetMoveStatus() != EPathFollowingStatus::Idle) return;

	// Standing at the source or at a random point.
	SetScanning(*Controller, NodeMemory, true);
	Memory->bReachedSource = true;

	Memory->PauseLeft -= DeltaSeconds;
	if (Memory->PauseLeft <= 0.0f)
	{
		Memory->PauseLeft = PauseSeconds;
		GoToRandomPoint(*Controller, NodeMemory);
	}
}
