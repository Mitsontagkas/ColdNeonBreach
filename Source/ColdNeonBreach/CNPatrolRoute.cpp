// Cold Neon: Breach - spline patrol routes (vertical slice build order, S2).

#include "CNPatrolRoute.h"
#include "Components/SplineComponent.h"

ACNPatrolRoute::ACNPatrolRoute()
{
	PrimaryActorTick.bCanEverTick = false;

	Spline = CreateDefaultSubobject<USplineComponent>(TEXT("Spline"));
	SetRootComponent(Spline);
	Spline->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Spline->SetCanEverAffectNavigation(false);
}

void ACNPatrolRoute::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	const int32 NumPoints = Spline->GetNumberOfSplinePoints();
	for (int32 Index = 0; Index < NumPoints; ++Index)
	{
		Spline->SetSplinePointType(Index, ESplinePointType::Linear, false);
	}
	Spline->SetClosedLoop(Mode == ECNPatrolMode::Loop, false);
	Spline->UpdateSpline();
}

int32 ACNPatrolRoute::GetNumPoints() const
{
	return Spline->GetNumberOfSplinePoints();
}

FVector ACNPatrolRoute::GetPointLocation(int32 PointIndex) const
{
	return Spline->GetLocationAtSplinePoint(PointIndex, ESplineCoordinateSpace::World);
}

const FCNPatrolStop* ACNPatrolRoute::FindStop(int32 PointIndex) const
{
	return Stops.FindByPredicate([PointIndex](const FCNPatrolStop& Stop)
	{
		return Stop.PointIndex == PointIndex;
	});
}

float ACNPatrolRoute::GetWaitSeconds(int32 PointIndex) const
{
	const FCNPatrolStop* Stop = FindStop(PointIndex);
	return Stop ? Stop->WaitSeconds : DefaultWaitSeconds;
}

bool ACNPatrolRoute::GetFacing(int32 PointIndex, FVector& OutDirection) const
{
	const FCNPatrolStop* Stop = FindStop(PointIndex);
	if (!Stop || !Stop->bFaceDirection) return false;

	OutDirection = FRotator(0.0f, Stop->FacingYaw, 0.0f).Vector();
	return true;
}

int32 ACNPatrolRoute::FindNearestPoint(const FVector& Location) const
{
	int32 Nearest = INDEX_NONE;
	double NearestDistSq = TNumericLimits<double>::Max();

	const int32 NumPoints = GetNumPoints();
	for (int32 Index = 0; Index < NumPoints; ++Index)
	{
		const double DistSq = FVector::DistSquared(Location, GetPointLocation(Index));
		if (DistSq < NearestDistSq)
		{
			NearestDistSq = DistSq;
			Nearest = Index;
		}
	}
	return Nearest;
}

int32 ACNPatrolRoute::GetNextPoint(int32 PointIndex, int32& InOutDirection) const
{
	const int32 NumPoints = GetNumPoints();
	if (NumPoints < 2) return 0;

	if (Mode == ECNPatrolMode::Loop)
	{
		return (PointIndex + 1) % NumPoints;
	}

	if (PointIndex >= NumPoints - 1)
	{
		InOutDirection = -1;
	}
	else if (PointIndex <= 0)
	{
		InOutDirection = 1;
	}
	return FMath::Clamp(PointIndex + InOutDirection, 0, NumPoints - 1);
}
