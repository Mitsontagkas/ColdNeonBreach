// Cold Neon: Breach - magnetic gate and scripted blackout of the Zone A service tunnel (A4).

#include "CNBlackoutGate.h"
#include "CNMessageSubsystem.h"
#include "CNSyncCycleSubsystem.h"
#include "ColdNeonBreach.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/ConstructorHelpers.h"

#define LOCTEXT_NAMESPACE "ColdNeonBlackoutGate"

namespace CNBlackoutGateUtil
{
	/** The HUD shows the countdown at this second, and at each of the last ones. */
	constexpr int32 HUDReminderSecond = 10;
	constexpr int32 HUDLastSeconds = 5;

	/** Three, two, one before the power comes back. */
	constexpr int32 ReturnSeconds = 3;

	/** The open gate ends this far under the floor. */
	constexpr float HiddenDepth = 10.0f;

	/** Side of the engine cube, cm. */
	constexpr float CubeSize = 100.0f;
}

ACNBlackoutGate::ACNBlackoutGate()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	// The west end of the greybox tunnel, 500 long and 600 wide, up to the gate.
	Trigger = CreateDefaultSubobject<UBoxComponent>(TEXT("Trigger"));
	Trigger->SetupAttachment(Root);
	Trigger->SetRelativeLocation(FVector(-250.0f, 0.0f, 100.0f));
	Trigger->SetBoxExtent(FVector(240.0f, 290.0f, 90.0f));
	Trigger->SetCollisionProfileName(TEXT("Trigger"));
	Trigger->SetGenerateOverlapEvents(true);
	Trigger->SetCanEverAffectNavigation(false);
	Trigger->ShapeColor = FColor(160, 60, 255);

	Blocker = CreateDefaultSubobject<UBoxComponent>(TEXT("Blocker"));
	Blocker->SetupAttachment(Root);
	Blocker->SetRelativeLocation(FVector(0.0f, 0.0f, GateHeight * 0.5f));
	Blocker->SetBoxExtent(FVector(10.0f, GateWidth * 0.5f, GateHeight * 0.5f));
	// Only pawns: the camera sees through the grille.
	Blocker->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Blocker->SetCollisionObjectType(ECC_WorldDynamic);
	Blocker->SetCollisionResponseToAllChannels(ECR_Ignore);
	Blocker->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	Blocker->SetGenerateOverlapEvents(false);
	Blocker->SetCanEverAffectNavigation(false);
	Blocker->ShapeColor = FColor(255, 40, 40);

	Bars = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Bars"));
	Bars->SetupAttachment(Root);
	Bars->SetMobility(EComponentMobility::Movable);
	Bars->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Bars->SetCanEverAffectNavigation(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeMesh.Succeeded())
	{
		Bars->SetStaticMesh(CubeMesh.Object);
	}
}

void ACNBlackoutGate::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	Blocker->SetRelativeLocation(FVector(0.0f, 0.0f, GateHeight * 0.5f));
	Blocker->SetBoxExtent(FVector(10.0f, GateWidth * 0.5f, GateHeight * 0.5f));

	Bars->ClearInstances();
	const float Thickness = BarThickness / CNBlackoutGateUtil::CubeSize;

	// Upright bars from wall to wall, and three across them.
	const int32 NumGaps = FMath::Max(FMath::RoundToInt32(GateWidth / FMath::Max(BarSpacing, 1.0f)), 1);
	const float Step = (GateWidth - BarThickness) / static_cast<float>(NumGaps);
	for (int32 i = 0; i <= NumGaps; ++i)
	{
		const float Y = (BarThickness - GateWidth) * 0.5f + Step * static_cast<float>(i);
		Bars->AddInstance(FTransform(FRotator::ZeroRotator, FVector(0.0f, Y, GateHeight * 0.5f),
			FVector(Thickness, Thickness, GateHeight / CNBlackoutGateUtil::CubeSize)));
	}
	for (const float Z : { BarThickness * 0.5f, GateHeight * 0.5f, GateHeight - BarThickness * 0.5f })
	{
		Bars->AddInstance(FTransform(FRotator::ZeroRotator, FVector(0.0f, 0.0f, Z),
			FVector(Thickness * 1.5f, GateWidth / CNBlackoutGateUtil::CubeSize, Thickness)));
	}
}

void ACNBlackoutGate::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Zone A streams out while the player goes on: no blackout, and no countdown, in the next zone.
	if (EndPlayReason == EEndPlayReason::RemovedFromWorld && (State == EState::Countdown || State == EState::Dark))
	{
		if (UCNSyncCycleSubsystem* Grid = UCNSyncCycleSubsystem::Get(this))
		{
			Grid->EndBlackout();
		}
	}
	Super::EndPlay(EndPlayReason);
}

bool ACNBlackoutGate::IsPlayerInTrigger() const
{
	const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	return Player && Trigger->IsOverlappingActor(Player);
}

void ACNBlackoutGate::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	switch (State)
	{
	case EState::Idle:
		if (IsPlayerInTrigger())
		{
			UCNSyncCycleSubsystem* Grid = UCNSyncCycleSubsystem::Get(this);
			if (!Grid) break;

			State = EState::Countdown;
			LastSecond = 0;
			// false: the power is already cut (console), and UpdateCountdown opens the gate.
			if (Grid->StartBlackoutCountdown(CountdownSeconds, BlackoutSeconds, LightsOutSeconds, GetActorLocation(), LightsOutRadius))
			{
				UE_LOG(LogCNGame, Log, TEXT("%s: countdown %.0f s, then %.0f s of blackout"), *GetName(), CountdownSeconds, BlackoutSeconds);
				UCNMessageSubsystem::SendHUD(this,
					LOCTEXT("Interrupt", "SYNC_CYCLE_INTERRUPT: 04:00. THE GATE OPENS WHEN THE POWER GOES"), ECNMessageSeverity::Warning, 5.0f);
				OnCountdownStarted();
			}
		}
		break;

	case EState::Countdown:
		UpdateCountdown();
		break;

	case EState::Dark:
		UpdateDark();
		break;

	default:
		break;
	}

	if (IsOpen())
	{
		const FVector Target(0.0f, 0.0f, -(GateHeight + CNBlackoutGateUtil::HiddenDepth));
		const FVector Current = Bars->GetRelativeLocation();
		if (!Current.Equals(Target, 0.1))
		{
			Bars->SetRelativeLocation(FMath::VInterpConstantTo(Current, Target, DeltaTime, OpenSpeed));
		}
	}
}

void ACNBlackoutGate::UpdateCountdown()
{
	const UCNSyncCycleSubsystem* Grid = UCNSyncCycleSubsystem::Get(this);
	if (!Grid) return;

	if (Grid->GetGridState() == ECNGridState::Blackout)
	{
		OpenGate();
		return;
	}
	if (Grid->GetGridState() != ECNGridState::Interrupt)
	{
		// Cancelled (CN.Grid.Blackout 0): start again while the player is here.
		State = EState::Idle;
		return;
	}

	const int32 Second = FMath::CeilToInt32(Grid->GetSecondsToDip());
	if (Second == LastSecond || Second <= 0) return;

	LastSecond = Second;
	OnCountdownTick(Second);
	if (Second == CNBlackoutGateUtil::HUDReminderSecond || Second <= CNBlackoutGateUtil::HUDLastSeconds)
	{
		UCNMessageSubsystem::SendHUD(this, FText::Format(LOCTEXT("CutIn", "POWER CUT IN {0}"), Second), ECNMessageSeverity::Warning, 1.0f);
	}
}

void ACNBlackoutGate::OpenGate()
{
	State = EState::Dark;
	LastSecond = 0;
	Blocker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	UE_LOG(LogCNGame, Log, TEXT("%s: power cut, gate open"), *GetName());
	UCNMessageSubsystem::SendHUD(this, LOCTEXT("Open", "GRID DOWN. MAGNETIC LOCK RELEASED"), ECNMessageSeverity::Success, 3.0f);
	OnPowerCut();
}

void ACNBlackoutGate::UpdateDark()
{
	const UCNSyncCycleSubsystem* Grid = UCNSyncCycleSubsystem::Get(this);
	if (!Grid) return;

	if (Grid->IsPowered())
	{
		State = EState::Done;
		UE_LOG(LogCNGame, Log, TEXT("%s: power back"), *GetName());
		OnPowerBack();
		return;
	}

	// 0 = a blackout without a time limit (console).
	const int32 Second = FMath::CeilToInt32(Grid->GetOutageSecondsLeft());
	if (Second == LastSecond || Second <= 0 || Second > CNBlackoutGateUtil::ReturnSeconds) return;

	LastSecond = Second;
	UCNMessageSubsystem::SendHUD(this, FText::Format(LOCTEXT("BackIn", "POWER BACK IN {0}"), Second), ECNMessageSeverity::Alert, 1.0f);
	OnPowerReturning(Second);
}

#undef LOCTEXT_NAMESPACE
