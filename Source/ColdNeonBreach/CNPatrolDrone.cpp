// Cold Neon: Breach - searchlight drones of the Zone B streets (vertical slice build order, S4).

#include "CNPatrolDrone.h"
#include "BiometricsComponent.h"
#include "CNMessageSubsystem.h"
#include "CNPatrolRoute.h"
#include "CNSyncCycleSubsystem.h"
#include "ColdNeonBreach.h"
#include "Components/SceneComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "HealthComponent.h"
#include "Kismet/GameplayStatics.h"
#include "StateAIController.h"

#define LOCTEXT_NAMESPACE "ColdNeonPatrolDrone"

namespace CNPatrolDroneUtil
{
	/** Speed at which the detection meter empties, as a fraction of the speed at which it fills. */
	constexpr float DetectionDecay = 0.5f;

	/** Head height above the player's centre: a crate that hides the legs does not hide him. */
	constexpr float HeadOffset = 55.0f;
}

ACNPatrolDrone::ACNPatrolDrone()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Root->SetMobility(EComponentMobility::Movable);

	Hover = CreateDefaultSubobject<USceneComponent>(TEXT("Hover"));
	Hover->SetupAttachment(Root);
	Hover->SetMobility(EComponentMobility::Movable);

	BodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyMesh"));
	BodyMesh->SetupAttachment(Hover);
	BodyMesh->SetMobility(EComponentMobility::Movable);
	BodyMesh->SetCanEverAffectNavigation(false);

	LightPivot = CreateDefaultSubobject<USceneComponent>(TEXT("LightPivot"));
	LightPivot->SetupAttachment(Hover);
	LightPivot->SetMobility(EComponentMobility::Movable);

	SearchLight = CreateDefaultSubobject<USpotLightComponent>(TEXT("SearchLight"));
	SearchLight->SetupAttachment(LightPivot);
	SearchLight->SetMobility(EComponentMobility::Movable);
	SearchLight->IntensityUnits = ELightUnits::Unitless;
	SearchLight->CastShadows = true;

	Health = CreateDefaultSubobject<UHealthComponent>(TEXT("Health"));
	Health->bInvulnerable = true;
	Health->MaxEMPStunSeconds = 5.0f;  // GDD 4.1
}

void ACNPatrolDrone::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	Hover->SetRelativeLocation(FVector(0.0f, 0.0f, FlightHeight));

	// Editor preview: the light shows the real view cone.
	LightPivot->SetRelativeRotation(FRotator(LightPitch, 0.0f, 0.0f));
	SearchLight->SetOuterConeAngle(ViewHalfAngle);
	SearchLight->SetInnerConeAngle(ViewHalfAngle * 0.75f);
	SearchLight->SetAttenuationRadius(ViewDistance);
	UpdateLight();
}

void ACNPatrolDrone::BeginPlay()
{
	Super::BeginPlay();

	HomeYaw = static_cast<float>(GetActorRotation().Yaw);
	if (!IsValid(Route) || Route->GetNumPoints() == 0)
	{
		UE_LOG(LogCNAI, Warning, TEXT("%s has no Route: it hovers in place"), *GetName());
		return;
	}

	const bool bHasStart = StartPoint >= 0 && StartPoint < Route->GetNumPoints();
	CurrentPoint = bHasStart ? StartPoint : Route->FindNearestPoint(GetActorLocation());
	SetActorLocation(Route->GetPointLocation(CurrentPoint));
}

void ACNPatrolDrone::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Never leave the player in the danger zone because the level was unloaded.
	SetDangerTarget(nullptr);
	Super::EndPlay(EndPlayReason);
}

void ACNPatrolDrone::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	const UCNSyncCycleSubsystem* Grid = UCNSyncCycleSubsystem::Get(this);
	const bool bStunned = Health->bIsStunned;
	if (bStunned || (Grid && !Grid->IsPowered()))
	{
		SetState(ECNDroneState::Offline);
		if (!bStunned)
		{
			UpdatePatrol(DeltaTime);
		}
		return;
	}
	if (State == ECNDroneState::Offline)
	{
		SetState(ECNDroneState::Patrol);
	}

	APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	const bool bSees = CanSeePlayer(Player);
	if (State == ECNDroneState::Locked)
	{
		UpdateLocked(DeltaTime, Player, bSees);
		return;
	}

	UpdatePatrol(DeltaTime);
	UpdateDetection(DeltaTime, bSees);
	if (Detection >= 1.0f)
	{
		SetState(ECNDroneState::Locked);
		SetDangerTarget(Player->FindComponentByClass<UBiometricsComponent>());
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("Locked", "DRONE SEARCHLIGHT LOCKED ON YOU"), ECNMessageSeverity::Alert, 3.0f);
		RaiseAlarm(Player);
	}
}

// -------------------------------------------------------------------------------------------------
// Flight
// -------------------------------------------------------------------------------------------------

void ACNPatrolDrone::UpdatePatrol(float DeltaTime)
{
	// The route can stream out before the drone does.
	if (CurrentPoint == INDEX_NONE || !IsValid(Route) || Route->GetNumPoints() < 2)
	{
		TurnTo(HomeYaw, LightPitch, DeltaTime);
		return;
	}

	if (bAtPoint)
	{
		FVector Facing;
		if (Route->GetFacing(CurrentPoint, Facing))
		{
			TurnTo(static_cast<float>(Facing.Rotation().Yaw), LightPitch, DeltaTime);
		}

		WaitTimeLeft -= DeltaTime;
		if (WaitTimeLeft > 0.0f) return;

		CurrentPoint = Route->GetNextPoint(CurrentPoint, RouteDirection);
		bAtPoint = false;
	}

	const FVector Location = GetActorLocation();
	const FVector Target = Route->GetPointLocation(CurrentPoint);
	const FVector ToTarget = Target - Location;
	if (ToTarget.SizeSquared2D() > 1.0 && !TurnTo(static_cast<float>(ToTarget.Rotation().Yaw), LightPitch, DeltaTime)) return;

	const FVector NewLocation = FMath::VInterpConstantTo(Location, Target, DeltaTime, FlightSpeed);
	SetActorLocation(NewLocation);
	if (NewLocation.Equals(Target, 1.0))
	{
		bAtPoint = true;
		WaitTimeLeft = Route->GetWaitSeconds(CurrentPoint);
	}
}

bool ACNPatrolDrone::TurnTo(float WorldYaw, float Pitch, float DeltaTime)
{
	const float Step = TurnSpeed * DeltaTime;
	const float Yaw = FMath::FixedTurn(static_cast<float>(GetActorRotation().Yaw), WorldYaw, Step);
	const float NewPitch = FMath::FixedTurn(static_cast<float>(LightPivot->GetRelativeRotation().Pitch), Pitch, Step);

	SetActorRotation(FRotator(0.0f, Yaw, 0.0f));
	LightPivot->SetRelativeRotation(FRotator(NewPitch, 0.0f, 0.0f));

	return FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw, WorldYaw)) < 1.0f
		&& FMath::Abs(FMath::FindDeltaAngleDegrees(NewPitch, Pitch)) < 1.0f;
}

// -------------------------------------------------------------------------------------------------
// Sight
// -------------------------------------------------------------------------------------------------

bool ACNPatrolDrone::CanSeePlayer(const APawn* Player) const
{
	if (!Player || Player->IsHidden()) return false;

	const UBiometricsComponent* Bio = Player->FindComponentByClass<UBiometricsComponent>();
	// S3: a player who is being questioned cannot move away, so the drone leaves him to the Enforcer.
	if (Bio && (Bio->bIsHiding || Bio->bHasPassedOut || Bio->bIsInterrogated)) return false;

	const FVector Eye = LightPivot->GetComponentLocation();
	const FVector Forward = LightPivot->GetForwardVector();
	const double MinDot = FMath::Cos(FMath::DegreesToRadians(ViewHalfAngle));

	FCollisionQueryParams Params(SCENE_QUERY_STAT(CNDroneSight), false, this);

	const FVector Center = Player->GetActorLocation();
	const FVector Points[] = { Center, Center + FVector(0.0f, 0.0f, CNPatrolDroneUtil::HeadOffset) };
	for (const FVector& Point : Points)
	{
		const FVector ToPoint = Point - Eye;
		const double Distance = ToPoint.Size();
		if (Distance > ViewDistance || FVector::DotProduct(Forward, ToPoint.GetSafeNormal()) < MinDot) continue;

		FHitResult Hit;
		if (!GetWorld()->LineTraceSingleByChannel(Hit, Eye, Point, ECC_Visibility, Params) || Hit.GetActor() == Player)
		{
			return true;
		}
	}
	return false;
}

void ACNPatrolDrone::GetLitGround(float& OutNear, float& OutFar, float& OutHalfAngle) const
{
	// Degrees below the horizon. Live, because a locked drone aims at the player.
	const float Down = FMath::Clamp(-static_cast<float>(FRotator::NormalizeAxis(LightPivot->GetRelativeRotation().Pitch)), 0.0f, 90.0f);
	const float NearAngle = Down + ViewHalfAngle;
	const float FarAngle = Down - ViewHalfAngle;

	OutFar = FMath::Sqrt(FMath::Max(0.0f, FMath::Square(ViewDistance) - FMath::Square(FlightHeight)));
	if (FarAngle > 0.0f)
	{
		OutFar = FMath::Min(OutFar, FlightHeight / FMath::Tan(FMath::DegreesToRadians(FarAngle)));
	}
	OutNear = NearAngle < 90.0f ? FMath::Min(OutFar, FlightHeight / FMath::Tan(FMath::DegreesToRadians(NearAngle))) : 0.0f;

	// Seen from above, a cone that points down looks wider.
	const float Flat = FMath::Max(0.01f, FMath::Cos(FMath::DegreesToRadians(Down)));
	OutHalfAngle = FMath::RadiansToDegrees(FMath::Atan(FMath::Tan(FMath::DegreesToRadians(ViewHalfAngle)) / Flat));
}

void ACNPatrolDrone::UpdateDetection(float DeltaTime, bool bSees)
{
	const float OldDetection = Detection;
	const float Fill = DeltaTime / FMath::Max(DetectionTime, 0.05f);
	Detection = FMath::Clamp(Detection + (bSees ? Fill : -Fill * CNPatrolDroneUtil::DetectionDecay), 0.0f, 1.0f);
	if (Detection != OldDetection)
	{
		UpdateLight();
	}
}

void ACNPatrolDrone::UpdateLocked(float DeltaTime, APawn* Player, bool bSees)
{
	if (bSees)
	{
		UnseenTime = 0.0f;
		LastSeenLocation = Player->GetActorLocation();

		AlarmCooldown -= DeltaTime;
		if (AlarmCooldown <= 0.0f)
		{
			RaiseAlarm(Player);
		}
	}
	else
	{
		UnseenTime += DeltaTime;
		if (UnseenTime >= LoseTime)
		{
			SetState(ECNDroneState::Patrol);
			UCNMessageSubsystem::SendHUD(this, LOCTEXT("Lost", "DRONE LOST YOU"), ECNMessageSeverity::Success, 2.0f);
			return;
		}
	}

	const FRotator Aim = (LastSeenLocation - LightPivot->GetComponentLocation()).Rotation();
	TurnTo(static_cast<float>(Aim.Yaw), static_cast<float>(Aim.Pitch), DeltaTime);
}

void ACNPatrolDrone::RaiseAlarm(APawn* Player)
{
	AlarmCooldown = AlarmRepeatInterval;
	LastSeenLocation = Player->GetActorLocation();

	int32 NumCalled = 0;
	for (TActorIterator<AStateAIController> It(GetWorld()); It; ++It)
	{
		const APawn* EnemyPawn = It->GetPawn();
		if (!EnemyPawn || It->EnemyArchetype != EEnemyArchetype::HumanEnforcer || It->IsPawnIncapacitated()) continue;
		if (FVector::DistSquared(EnemyPawn->GetActorLocation(), LastSeenLocation) > FMath::Square(static_cast<double>(AlarmRadius))) continue;

		// An Enforcer that is already chasing the player ignores it.
		It->ReceiveAllyAlert(Player, LastSeenLocation);
		++NumCalled;
	}
	UE_LOG(LogCNAI, Log, TEXT("%s: alarm at %s, %d Enforcers called"), *GetName(), *LastSeenLocation.ToCompactString(), NumCalled);
}

// -------------------------------------------------------------------------------------------------
// State
// -------------------------------------------------------------------------------------------------

void ACNPatrolDrone::SetState(ECNDroneState NewState)
{
	if (State == NewState) return;

	const ECNDroneState OldState = State;
	State = NewState;
	Detection = 0.0f;
	UnseenTime = 0.0f;
	if (OldState == ECNDroneState::Locked)
	{
		SetDangerTarget(nullptr);
	}
	UpdateLight();

	UE_LOG(LogCNAI, Log, TEXT("%s: %s"), *GetName(), *UEnum::GetValueAsString(NewState));
	OnDroneStateChanged(OldState, NewState);
}

void ACNPatrolDrone::SetDangerTarget(UBiometricsComponent* NewTarget)
{
	if (UBiometricsComponent* OldTarget = DangerTarget.Get())
	{
		OldTarget->RemoveDangerSource(this);
	}
	DangerTarget = NewTarget;
	if (NewTarget)
	{
		NewTarget->AddDangerSource(this);
	}
}

void ACNPatrolDrone::UpdateLight()
{
	const float LockAmount = State == ECNDroneState::Locked ? 1.0f : Detection;
	SearchLight->SetLightColor(FMath::Lerp(PatrolColor, LockedColor, LockAmount));
	SearchLight->SetIntensity(State == ECNDroneState::Offline ? 0.0f : LightIntensity);
}

#undef LOCTEXT_NAMESPACE
