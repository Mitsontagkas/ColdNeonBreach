// Cold Neon: Breach - scripted Unit-93 encounter at the end of the Zone A service tunnel (A5).

#include "CNUnit93Encounter.h"
#include "CNCheckpointSubsystem.h"
#include "CNMessageSubsystem.h"
#include "CNSyncCycleSubsystem.h"
#include "ColdNeonBreach.h"
#include "Components/BoxComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "UObject/ConstructorHelpers.h"

#define LOCTEXT_NAMESPACE "ColdNeonUnit93"

namespace CNUnit93Util
{
	/** The HUD counts these last seconds. Fewer with the hint, so it stays readable. */
	constexpr int32 HUDSeconds = 5;
	constexpr int32 HUDSecondsWithHint = 3;

	/** Hint: the light of the dampener pulses this often, between these two brightnesses. */
	constexpr float HintPulseHz = 1.5f;
	constexpr float HintLow = 0.3f;
	constexpr float HintHigh = 3.0f;

	/** The charge looks for a new path to the player this often. */
	constexpr float PathInterval = 0.2f;
	constexpr float ChargeTurnSpeed = 540.0f;
	/** The player this much higher or lower is out of reach. */
	constexpr double GrabHeight = 150.0;
	/** Closer to its post than this, the body is in front of the crawlspace. */
	constexpr double PostRadius = 200.0;

	static void SetUpTrigger(UBoxComponent& Box, const FVector& Location, const FVector& Extent, const FColor& Color)
	{
		Box.SetRelativeLocation(Location);
		Box.SetBoxExtent(Extent);
		Box.SetCollisionProfileName(TEXT("Trigger"));
		Box.SetGenerateOverlapEvents(true);
		Box.SetCanEverAffectNavigation(false);
		Box.ShapeColor = Color;
	}

	static void SetUpLight(UPointLightComponent& Light, const FColor& Color, float Candelas, float Radius)
	{
		Light.SetMobility(EComponentMobility::Movable);
		Light.IntensityUnits = ELightUnits::Candelas;
		Light.Intensity = Candelas;
		Light.AttenuationRadius = Radius;
		Light.LightColor = Color;
		Light.CastShadows = false;
	}
}

ACNUnit93Encounter::ACNUnit93Encounter()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	BodyPivot = CreateDefaultSubobject<USceneComponent>(TEXT("BodyPivot"));
	BodyPivot->SetupAttachment(Root);

	// Same yaw as the mesh of a Character: it looks along +Y, the actor along +X.
	Body = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(BodyPivot);
	Body->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetCanEverAffectNavigation(false);

	Optic = CreateDefaultSubobject<UPointLightComponent>(TEXT("Optic"));
	Optic->SetupAttachment(BodyPivot);
	Optic->SetRelativeLocation(FVector(70.0f, 0.0f, 200.0f));
	CNUnit93Util::SetUpLight(*Optic, FColor(255, 20, 10), 4.0f, 500.0f);

	// The mouth of the greybox crawlspace is 150 wide, behind the actor to its left (world south).
	Blocker = CreateDefaultSubobject<UBoxComponent>(TEXT("Blocker"));
	Blocker->SetupAttachment(Root);
	Blocker->SetRelativeLocation(FVector(0.0f, -10.0f, 125.0f));
	Blocker->SetBoxExtent(FVector(95.0f, 90.0f, 125.0f));
	Blocker->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Blocker->SetCollisionObjectType(ECC_WorldDynamic);
	Blocker->SetCollisionResponseToAllChannels(ECR_Ignore);
	Blocker->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	Blocker->SetGenerateOverlapEvents(false);
	Blocker->SetCanEverAffectNavigation(false);
	Blocker->ShapeColor = FColor(255, 40, 40);

	// The last 19 m of the tunnel, wall to wall.
	WakeTrigger = CreateDefaultSubobject<UBoxComponent>(TEXT("WakeTrigger"));
	WakeTrigger->SetupAttachment(Root);
	CNUnit93Util::SetUpTrigger(*WakeTrigger, FVector(825.0f, 200.0f, 100.0f), FVector(950.0f, 290.0f, 90.0f), FColor(160, 60, 255));

	EscapeTrigger = CreateDefaultSubobject<UBoxComponent>(TEXT("EscapeTrigger"));
	EscapeTrigger->SetupAttachment(Root);
	CNUnit93Util::SetUpTrigger(*EscapeTrigger, FVector(0.0f, -200.0f, 75.0f), FVector(70.0f, 40.0f, 65.0f), FColor(60, 255, 120));

	// Only the interaction trace hits it.
	Dampener = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Dampener"));
	Dampener->SetupAttachment(Root);
	Dampener->SetRelativeLocation(FVector(475.0f, 434.0f, 120.0f));
	Dampener->SetRelativeScale3D(FVector(0.4f, 0.14f, 0.4f));
	Dampener->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Dampener->SetCollisionObjectType(ECC_WorldDynamic);
	Dampener->SetCollisionResponseToAllChannels(ECR_Ignore);
	Dampener->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	Dampener->SetGenerateOverlapEvents(false);
	Dampener->SetCanEverAffectNavigation(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeMesh.Succeeded())
	{
		Dampener->SetStaticMesh(CubeMesh.Object);
	}

	DampenerLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("DampenerLight"));
	DampenerLight->SetupAttachment(Root);
	DampenerLight->SetRelativeLocation(FVector(475.0f, 400.0f, 120.0f));
	CNUnit93Util::SetUpLight(*DampenerLight, FColor(80, 140, 255), 3.0f, 400.0f);
}

void ACNUnit93Encounter::BeginPlay()
{
	Super::BeginPlay();

	OpticIntensity = Optic->Intensity;
	DampenerIntensity = DampenerLight->Intensity;
	Optic->SetIntensity(0.0f);
	DampenerLight->SetIntensity(0.0f);
}

bool ACNUnit93Encounter::IsPlayerIn(const UBoxComponent& Box) const
{
	const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	return Player && Box.IsOverlappingActor(Player);
}

void ACNUnit93Encounter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	switch (State)
	{
	case EState::Waiting:
		if (IsPlayerIn(*WakeTrigger))
		{
			CallPowerBack();
		}
		break;

	case EState::PowerReturning:
	{
		const UCNSyncCycleSubsystem* Grid = UCNSyncCycleSubsystem::Get(this);
		if (!Grid || Grid->IsPowered())
		{
			Wake();
		}
		break;
	}

	case EState::Erasing:
		UpdateDampenerLight();
		if (UpdateCountdown(DeltaTime, bShowHint ? CNUnit93Util::HUDSecondsWithHint : CNUnit93Util::HUDSeconds))
		{
			StartCharge();
		}
		break;

	case EState::Charging:
		if (IsPlayerIn(*EscapeTrigger))
		{
			Escape();
		}
		else
		{
			UpdateCharge(DeltaTime);
		}
		break;

	case EState::Staggered:
		if (IsPlayerIn(*EscapeTrigger))
		{
			Escape();
		}
		else if (!bIsDown)
		{
			StartReboot();
		}
		break;

	case EState::Rebooting:
		if (IsPlayerIn(*EscapeTrigger))
		{
			Escape();
		}
		else if (UpdateCountdown(DeltaTime, CNUnit93Util::HUDSeconds))
		{
			StartCharge();
		}
		break;

	case EState::Escaped:
		UpdateEscaped();
		break;

	default:
		break;
	}

	UpdateStagger(DeltaTime);
}

bool ACNUnit93Encounter::IsCrawlspaceFree() const
{
	return Blocker->GetCollisionEnabled() == ECollisionEnabled::NoCollision;
}

void ACNUnit93Encounter::UpdateStagger(float DeltaTime)
{
	// Goes on while the player is in the crawlspace, so it is up again for whoever comes back.
	if (bIsDown && (DownTimeLeft -= DeltaTime) <= 0.0f)
	{
		bIsDown = false;
		Optic->SetIntensity(OpticIntensity);
		UE_LOG(LogCNGame, Log, TEXT("%s: back up"), *GetName());
		OnReboot();
	}

	if (bStepsAside)
	{
		const FVector Next = FMath::VInterpConstantTo(BodyPivot->GetRelativeLocation(), StaggerOffset, DeltaTime, StaggerMoveSpeed);
		BodyPivot->SetRelativeLocation(Next);
		bStepsAside = !Next.Equals(StaggerOffset, 0.1);
	}
}

void ACNUnit93Encounter::StartReboot()
{
	State = EState::Rebooting;
	TimeLeft = RebootSeconds;
	LastSecond = 0;
	UE_LOG(LogCNGame, Log, TEXT("%s: the player is in the tunnel, %.0f s to get out"), *GetName(), RebootSeconds);
}

void ACNUnit93Encounter::UpdateEscaped()
{
	if (!IsPlayerIn(*WakeTrigger) || IsPlayerIn(*EscapeTrigger)) return;

	UE_LOG(LogCNGame, Log, TEXT("%s: the player came back to the tunnel"), *GetName());
	if (bIsDown)
	{
		State = EState::Staggered;
	}
	else
	{
		StartReboot();
	}
}

void ACNUnit93Encounter::StartCharge()
{
	State = EState::Charging;
	CurrentChargeSpeed = ChargeSpeed;
	PathAge = CNUnit93Util::PathInterval;
	ChargePath.Reset();
	bStepsAside = false;

	UE_LOG(LogCNGame, Log, TEXT("%s: charging"), *GetName());
	UCNMessageSubsystem::SendHUD(this, IsCrawlspaceFree()
		? LOCTEXT("ChargeCrawl", "UNIT-93 IS CHARGING. GET INTO THE CRAWLSPACE")
		: LOCTEXT("ChargeDampener", "UNIT-93 IS CHARGING. FIRE THE DAMPENER"), ECNMessageSeverity::Alert, 2.0f);
	OnCharge();
}

void ACNUnit93Encounter::UpdateCharge(float DeltaTime)
{
	const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Player) return;

	if (!IsCrawlspaceFree())
	{
		UpdateDampenerLight();
	}

	const FVector PlayerFeet = Player->GetActorLocation() - FVector(0.0, 0.0, Player->GetSimpleCollisionHalfHeight());
	PathAge += DeltaTime;
	if (PathAge >= CNUnit93Util::PathInterval)
	{
		PathAge = 0.0f;
		UpdateChargePath(PlayerFeet);
	}

	CurrentChargeSpeed += ChargeAcceleration * DeltaTime;
	FVector Location = BodyPivot->GetComponentLocation();
	FRotator Rotation = BodyPivot->GetComponentRotation();
	double Budget = CurrentChargeSpeed * DeltaTime;
	while (Budget > 0.0 && ChargePath.Num() > 0)
	{
		const FVector ToPlayer = PlayerFeet - Location;
		if (ToPlayer.SizeSquared2D() <= FMath::Square(GrabReach) && FMath::Abs(ToPlayer.Z) <= CNUnit93Util::GrabHeight) break;

		const FVector ToPoint = ChargePath[0] - Location;
		const double Distance = ToPoint.Size();
		if (Distance <= Budget)
		{
			Location = ChargePath[0];
			ChargePath.RemoveAt(0);
			Budget -= Distance;
			continue;
		}
		Location += ToPoint * (Budget / Distance);
		Budget = 0.0;
	}

	const FVector ToPlayer = PlayerFeet - Location;
	const FVector Ahead = ChargePath.Num() > 0 ? ChargePath[0] - Location : ToPlayer;
	if (Ahead.SizeSquared2D() > 1.0)
	{
		Rotation = FMath::RInterpConstantTo(Rotation, FRotator(0.0, Ahead.Rotation().Yaw, 0.0), DeltaTime, CNUnit93Util::ChargeTurnSpeed);
	}
	BodyPivot->SetWorldLocationAndRotation(Location, Rotation);

	if (ToPlayer.SizeSquared2D() <= FMath::Square(GrabReach) && FMath::Abs(ToPlayer.Z) <= CNUnit93Util::GrabHeight)
	{
		Erase();
	}
}

void ACNUnit93Encounter::UpdateChargePath(const FVector& PlayerFeet)
{
	ChargePath.Reset();
	const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(this, BodyPivot->GetComponentLocation(), PlayerFeet);
	if (Path && Path->IsValid() && !Path->IsPartial())
	{
		// The first point is where the body already is.
		for (int32 Index = 1; Index < Path->PathPoints.Num(); ++Index)
		{
			ChargePath.Add(Path->PathPoints[Index]);
		}
	}
	// The NavMesh ends short of the walls, the player does not. Without a path, this is a straight line.
	ChargePath.Add(PlayerFeet);
}

void ACNUnit93Encounter::CallPowerBack()
{
	State = EState::PowerReturning;
	if (UCNSyncCycleSubsystem* Grid = UCNSyncCycleSubsystem::Get(this))
	{
		// Does nothing if the power is already back: then it wakes at once.
		Grid->ShortenBlackout(PowerReturnSeconds);
	}
}

void ACNUnit93Encounter::Wake()
{
	const UCNCheckpointSubsystem* Checkpoints = UCNCheckpointSubsystem::Get(this);
	bShowHint = Checkpoints && Checkpoints->GetFailCount(ECNFailState::Terminated) > 0;

	State = EState::Erasing;
	TimeLeft = EraseSeconds;
	LastSecond = 0;
	Optic->SetIntensity(OpticIntensity);
	UpdateDampenerLight();

	UE_LOG(LogCNGame, Log, TEXT("%s: awake, %.0f s to use the dampener%s"), *GetName(), EraseSeconds, bShowHint ? TEXT(", with hint") : TEXT(""));
	if (bShowHint)
	{
		UCNMessageSubsystem::SendHUD(this,
			LOCTEXT("Hint", "THE LAST POWER CONDUIT: FIRE ITS MAGNETIC DAMPENER"), ECNMessageSeverity::Warning, EraseSeconds);
	}
	else
	{
		UCNMessageSubsystem::SendHUD(this,
			LOCTEXT("Wake", "THOUGHT-CRIME DETECTED. DIRECTIVE: ERASURE"), ECNMessageSeverity::Alert, 3.0f);
	}
	OnWake();
}

bool ACNUnit93Encounter::UpdateCountdown(float DeltaTime, int32 HUDSeconds)
{
	TimeLeft -= DeltaTime;
	if (TimeLeft <= 0.0f) return true;

	const int32 Second = FMath::CeilToInt32(TimeLeft);
	if (Second != LastSecond)
	{
		LastSecond = Second;
		if (Second <= HUDSeconds)
		{
			UCNMessageSubsystem::SendHUD(this, FText::Format(LOCTEXT("EraseIn", "ERASURE IN {0}"), Second), ECNMessageSeverity::Alert, 1.0f);
		}
		OnEraseTick(Second);
	}
	return false;
}

void ACNUnit93Encounter::UpdateDampenerLight() const
{
	float Scale = 1.0f;
	if (bShowHint)
	{
		const float Wave = 0.5f + 0.5f * FMath::Sin(static_cast<float>(GetWorld()->GetTimeSeconds()) * CNUnit93Util::HintPulseHz * UE_TWO_PI);
		Scale = FMath::Lerp(CNUnit93Util::HintLow, CNUnit93Util::HintHigh, Wave);
	}
	DampenerLight->SetIntensity(DampenerIntensity * Scale);
}

void ACNUnit93Encounter::Interact_Implementation(AActor* Caller)
{
	if (IsCrawlspaceFree() || (State != EState::Erasing && State != EState::Charging)) return;

	State = EState::Staggered;
	bIsDown = true;
	DownTimeLeft = StaggerSeconds;
	// In the middle of the tunnel it just goes down where it is.
	bStepsAside = BodyPivot->GetRelativeLocation().SizeSquared2D() <= FMath::Square(CNUnit93Util::PostRadius);
	Blocker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Optic->SetIntensity(0.0f);
	DampenerLight->SetIntensity(0.0f);

	UE_LOG(LogCNGame, Log, TEXT("%s: dampener fired, staggered for %.0f s, crawlspace free"), *GetName(), StaggerSeconds);
	UCNMessageSubsystem::SendHUD(this,
		LOCTEXT("Staggered", "UNIT-93 IS DOWN. GET INTO THE CRAWLSPACE"), ECNMessageSeverity::Success, StaggerSeconds);
	OnStaggered();
}

FText ACNUnit93Encounter::GetInteractionPrompt_Implementation() const
{
	switch (State)
	{
	case EState::Waiting:
	case EState::PowerReturning:
		return LOCTEXT("PromptNoPower", "MAGNETIC DAMPENER: NO POWER");
	case EState::Erasing:
	case EState::Charging:
		if (!IsCrawlspaceFree()) return LOCTEXT("PromptFire", "FIRE MAGNETIC DAMPENER");
		break;
	default:
		break;
	}
	return LOCTEXT("PromptSpent", "MAGNETIC DAMPENER: SPENT");
}

void ACNUnit93Encounter::Erase()
{
	State = EState::Done;
	DampenerLight->SetIntensity(0.0f);

	UCNCheckpointSubsystem* Checkpoints = UCNCheckpointSubsystem::Get(this);
	if (!Checkpoints || !Checkpoints->TriggerFail(ECNFailState::Terminated, this))
	{
		// God mode, or another fail screen is already up. Nobody gets stuck in front of the crawlspace.
		Blocker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		UE_LOG(LogCNGame, Log, TEXT("%s: the player cannot be terminated now, crawlspace free"), *GetName());
	}
	OnErase();
}

void ACNUnit93Encounter::Escape()
{
	State = EState::Escaped;
	UE_LOG(LogCNGame, Log, TEXT("%s: the player escaped"), *GetName());
	OnPlayerEscaped();
}

#undef LOCTEXT_NAMESPACE
