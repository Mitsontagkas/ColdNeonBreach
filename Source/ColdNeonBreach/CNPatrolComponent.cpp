// Cold Neon: Breach - spline patrol routes (vertical slice build order, S2).

#include "CNPatrolComponent.h"
#include "CNPatrolRoute.h"
#include "ColdNeonBreach.h"

namespace CNPatrolUtil
{
	/** Tries per point, one second apart: enough for a runtime NavMesh to finish building after a level streams in. */
	constexpr int32 MaxMoveFailures = 3;
}

UCNPatrolComponent::UCNPatrolComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

bool UCNPatrolComponent::HasRoute() const
{
	return IsValid(Route) && Route->GetNumPoints() > 0;
}

int32 UCNPatrolComponent::GetCurrentPoint()
{
	if (!HasRoute()) return INDEX_NONE;

	if (CurrentPoint < 0 || CurrentPoint >= Route->GetNumPoints())
	{
		const bool bHasStart = StartPoint >= 0 && StartPoint < Route->GetNumPoints();
		CurrentPoint = bHasStart ? StartPoint : Route->FindNearestPoint(GetOwner()->GetActorLocation());
	}
	return CurrentPoint;
}

void UCNPatrolComponent::AdvancePoint()
{
	const int32 Point = GetCurrentPoint();
	if (Point == INDEX_NONE) return;

	CurrentPoint = Route->GetNextPoint(Point, Direction);
	MoveFailures = 0;
}

void UCNPatrolComponent::NotifyMoveFailed()
{
	if (++MoveFailures < CNPatrolUtil::MaxMoveFailures) return;

	UE_LOG(LogCNAI, Warning, TEXT("%s cannot reach point %d of %s, skipping it (is it on the NavMesh?)"),
		*GetNameSafe(GetOwner()), GetCurrentPoint(), *GetNameSafe(Route.Get()));
	AdvancePoint();
}
