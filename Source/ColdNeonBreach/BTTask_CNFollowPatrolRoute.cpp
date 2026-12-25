// Cold Neon: Breach - spline patrol routes (vertical slice build order, S2).

#include "BTTask_CNFollowPatrolRoute.h"
#include "CNPatrolComponent.h"
#include "CNPatrolRoute.h"
#include "StateAIController.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "GameFramework/Pawn.h"
#include "Navigation/PathFollowingComponent.h"

namespace CNPatrolTask
{
	enum class EPhase : uint8
	{
		Moving,
		Waiting,
		Retrying
	};

	/** Set in ExecuteTask on every run, so it needs no InitializeMemory. */
	struct FLegMemory
	{
		EPhase Phase;
		float TimeLeft;
	};

	constexpr float RetrySeconds = 1.0f;

	/** A move that ends further than this from its point (capsule radius included) was blocked, not finished. */
	constexpr float ArrivedTolerance = 150.0f;

	/** Shortest stop on a one-point route (a static guard), so the tree does not restart every frame. */
	constexpr float StaticGuardWait = 1.0f;
}

UBTTask_CNFollowPatrolRoute::UBTTask_CNFollowPatrolRoute()
{
	NodeName = TEXT("CN Follow Patrol Route");
	bNotifyTick = true;
}

uint16 UBTTask_CNFollowPatrolRoute::GetInstanceMemorySize() const
{
	return sizeof(CNPatrolTask::FLegMemory);
}

FString UBTTask_CNFollowPatrolRoute::GetStaticDescription() const
{
	return TEXT("Walk to the next point of the pawn's CN Patrol route and wait there");
}

EBTNodeResult::Type UBTTask_CNFollowPatrolRoute::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	AStateAIController* Controller = Cast<AStateAIController>(OwnerComp.GetAIOwner());
	APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	UCNPatrolComponent* Patrol = Pawn ? Pawn->FindComponentByClass<UCNPatrolComponent>() : nullptr;
	if (!Patrol || !Patrol->HasRoute()) return EBTNodeResult::Failed;

	const FVector PointLocation = Patrol->Route->GetPointLocation(Patrol->GetCurrentPoint());

	// No partial paths: an unreachable point must show up as a failure, not as a walk to the nearest wall.
	const EPathFollowingRequestResult::Type Result = Controller->MoveToLocation(PointLocation, AcceptanceRadius,
		/*bStopOnOverlap*/ true, /*bUsePathfinding*/ true, /*bProjectDestinationToNavigation*/ true,
		/*bCanStrafe*/ true, TSubclassOf<UNavigationQueryFilter>(), /*bAllowPartialPath*/ false);

	switch (Result)
	{
	case EPathFollowingRequestResult::RequestSuccessful:
		// Leaving the last stop: drop its facing and its scanner.
		Controller->ClearFocus(EAIFocusPriority::Gameplay);
		Controller->TriggerDroneScanner(false);
		reinterpret_cast<CNPatrolTask::FLegMemory*>(NodeMemory)->Phase = CNPatrolTask::EPhase::Moving;
		break;

	case EPathFollowingRequestResult::AlreadyAtGoal:
		BeginWait(*Controller, *Patrol, NodeMemory);
		break;

	default:
		BeginRetry(*Patrol, NodeMemory);
		break;
	}

	return EBTNodeResult::InProgress;
}

void UBTTask_CNFollowPatrolRoute::BeginWait(AStateAIController& Controller, UCNPatrolComponent& Patrol, uint8* NodeMemory) const
{
	const ACNPatrolRoute& Route = *Patrol.Route;
	const int32 Point = Patrol.GetCurrentPoint();

	CNPatrolTask::FLegMemory* Memory = reinterpret_cast<CNPatrolTask::FLegMemory*>(NodeMemory);
	Memory->Phase = CNPatrolTask::EPhase::Waiting;
	Memory->TimeLeft = Route.GetWaitSeconds(Point);
	if (Route.GetNumPoints() == 1)
	{
		Memory->TimeLeft = FMath::Max(Memory->TimeLeft, CNPatrolTask::StaticGuardWait);
	}

	if (Memory->TimeLeft <= 0.0f) return;

	Controller.TriggerDroneScanner(true);

	FVector Facing;
	if (Route.GetFacing(Point, Facing))
	{
		Controller.SetFocalPoint(Controller.GetPawn()->GetPawnViewLocation() + Facing * 1000.0f, EAIFocusPriority::Gameplay);
	}
}

void UBTTask_CNFollowPatrolRoute::BeginRetry(UCNPatrolComponent& Patrol, uint8* NodeMemory) const
{
	Patrol.NotifyMoveFailed();

	CNPatrolTask::FLegMemory* Memory = reinterpret_cast<CNPatrolTask::FLegMemory*>(NodeMemory);
	Memory->Phase = CNPatrolTask::EPhase::Retrying;
	Memory->TimeLeft = CNPatrolTask::RetrySeconds;
}

void UBTTask_CNFollowPatrolRoute::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
	AStateAIController* Controller = Cast<AStateAIController>(OwnerComp.GetAIOwner());
	APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	UCNPatrolComponent* Patrol = Pawn ? Pawn->FindComponentByClass<UCNPatrolComponent>() : nullptr;
	if (!Patrol || !Patrol->HasRoute())
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Failed);
		return;
	}

	CNPatrolTask::FLegMemory* Memory = reinterpret_cast<CNPatrolTask::FLegMemory*>(NodeMemory);

	if (Memory->Phase == CNPatrolTask::EPhase::Moving)
	{
		if (Controller->GetMoveStatus() != EPathFollowingStatus::Idle) return;

		const FVector PointLocation = Patrol->Route->GetPointLocation(Patrol->GetCurrentPoint());
		const float Tolerance = AcceptanceRadius + CNPatrolTask::ArrivedTolerance;
		if (FVector::DistSquared2D(Pawn->GetActorLocation(), PointLocation) > FMath::Square(Tolerance))
		{
			BeginRetry(*Patrol, NodeMemory);
			return;
		}
		BeginWait(*Controller, *Patrol, NodeMemory);
	}

	Memory->TimeLeft -= DeltaSeconds;
	if (Memory->TimeLeft > 0.0f) return;

	if (Memory->Phase == CNPatrolTask::EPhase::Waiting)
	{
		Patrol->AdvancePoint();
	}
	FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
}
