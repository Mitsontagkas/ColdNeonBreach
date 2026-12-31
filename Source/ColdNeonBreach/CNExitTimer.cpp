// Cold Neon: Breach - time limit for leaving the Data-Hub (vertical slice build order, Zone B, B6).

#include "CNExitTimer.h"
#include "CNCheckpointSubsystem.h"
#include "CNIdentifyComponent.h"
#include "CNMessageSubsystem.h"
#include "ColdNeonBreach.h"
#include "Components/ArrowComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "StateAIController.h"
#include "Terminal.h"

#define LOCTEXT_NAMESPACE "ColdNeonExitTimer"

namespace CNExitTimerUtil
{
	/** NO ANOMALIES DETECTED or RUN stays on the HUD for this long. */
	constexpr float FirstMessageDelay = 5.0f;

	/** The HUD shows the time left at these seconds. */
	constexpr int32 HUDSeconds[] = { 60, 30, 10 };

	/** After the controller took over and before its first patrol move (1 s). */
	constexpr float OrderDelay = 0.5f;

	/** Enforcers of the zones above and below do not come. */
	constexpr double CallHeight = 1000.0;

	/** Between two Enforcers that appear side by side, cm. */
	constexpr double TeamSpacing = 150.0;

#if !UE_BUILD_SHIPPING
	static FAutoConsoleCommandWithWorldAndArgs CmdExitTimerStart(
		TEXT("CN.ExitTimer.Start"),
		TEXT("Starts the exit timer of the loaded levels without the terminal: CN.ExitTimer.Start [seconds]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!World) return;

			int32 NumFound = 0;
			for (TActorIterator<ACNExitTimer> It(World); It; ++It)
			{
				It->StartExitTimer(Args.Num() > 0 ? FCString::Atof(*Args[0]) : 0.0f);
				++NumFound;
			}
			if (NumFound == 0)
			{
				UE_LOG(LogCNGame, Warning, TEXT("CN.ExitTimer.Start: no exit timer in the loaded levels"));
			}
		}));
#endif
}

ACNExitTimer::ACNExitTimer()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.1f;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	TeamArrow = CreateDefaultSubobject<UArrowComponent>(TEXT("TeamArrow"));
	TeamArrow->SetupAttachment(Root);
	TeamArrow->SetRelativeLocation(FVector(0.0f, 0.0f, 50.0f));
	TeamArrow->ArrowColor = FColor(255, 40, 40);
	TeamArrow->ArrowSize = 2.0f;
}

void ACNExitTimer::BeginPlay()
{
	Super::BeginPlay();

	if (!Terminal)
	{
		UE_LOG(LogCNGame, Warning, TEXT("%s: Terminal not set, the exit timer never starts"), *GetName());
		return;
	}
	if (!EnforcerClass)
	{
		UE_LOG(LogCNGame, Warning, TEXT("%s: Enforcer Class not set, only living Enforcers will come"), *GetName());
	}

	UCNIdentifyComponent* Identify = Terminal->FindComponentByClass<UCNIdentifyComponent>();
	bWaitForScan = Identify && Identify->HasQuestions();
	if (bWaitForScan)
	{
		Identify->OnIdentifyFinished.AddUniqueDynamic(this, &ACNExitTimer::HandleIdentifyFinished);
	}
}

void ACNExitTimer::HandleIdentifyFinished(bool bPassed)
{
	StartExitTimer();
}

void ACNExitTimer::StartExitTimer(float Seconds)
{
	if (State != EState::Idle) return;

	const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	const UCNCheckpointSubsystem* Checkpoints = UCNCheckpointSubsystem::Get(this);
	if (!Player || !Checkpoints) return;

	State = EState::Running;
	SecondsLeft = Seconds > 0.0f ? Seconds : ExitSeconds;
	LastSecond = FMath::CeilToInt32(SecondsLeft);
	FirstMessageLeft = CNExitTimerUtil::FirstMessageDelay;
	StartCheckpointOrder = Checkpoints->GetCurrentCheckpointOrder();
	TeamTarget = Player->GetActorLocation();

	UE_LOG(LogCNGame, Log, TEXT("%s: %.0f s to get out"), *GetName(), SecondsLeft);
	OnExitTimerStarted();
}

void ACNExitTimer::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (State == EState::Idle)
	{
		if (Terminal && !bWaitForScan && Terminal->bIsHacked) StartExitTimer();
		return;
	}
	if (State == EState::GotOut) return;

	const UCNCheckpointSubsystem* Checkpoints = UCNCheckpointSubsystem::Get(this);
	if (!Checkpoints || Checkpoints->IsFailActive()) return;

	if (Checkpoints->GetCurrentCheckpointOrder() > StartCheckpointOrder)
	{
		UE_LOG(LogCNGame, Log, TEXT("%s: the player got out"), *GetName());
		State = EState::GotOut;
		OnPlayerGotOut();
		return;
	}

	if (State == EState::Running)
	{
		UpdateCountdown(DeltaTime);
	}
	else if (OrderLeft > 0.0f)
	{
		OrderLeft -= DeltaTime;
		if (OrderLeft <= 0.0f)
		{
			const int32 NumCalled = CallTeam();
			UE_LOG(LogCNGame, Log, TEXT("%s: %d Enforcers sent to the terminal"), *GetName(), NumCalled);
		}
	}
}

void ACNExitTimer::UpdateCountdown(float DeltaTime)
{
	SecondsLeft -= DeltaTime;
	if (SecondsLeft <= 0.0f)
	{
		TeamArrives();
		return;
	}

	const int32 Second = FMath::CeilToInt32(SecondsLeft);

	if (FirstMessageLeft > 0.0f)
	{
		FirstMessageLeft -= DeltaTime;
		if (FirstMessageLeft <= 0.0f)
		{
			UCNMessageSubsystem::SendHUD(this,
				FText::Format(LOCTEXT("Dispatched", "DIAGNOSTIC TEAM DISPATCHED: {0} S. GET OUT"), Second), ECNMessageSeverity::Warning, 4.0f);
		}
	}

	if (Second == LastSecond) return;
	LastSecond = Second;

	for (const int32 HUDSecond : CNExitTimerUtil::HUDSeconds)
	{
		if (Second == HUDSecond)
		{
			UCNMessageSubsystem::SendHUD(this,
				FText::Format(LOCTEXT("TimeLeft", "DIAGNOSTIC TEAM IN {0} S"), Second), ECNMessageSeverity::Warning, 2.5f);
		}
	}
	OnExitTimerTick(Second);
}

void ACNExitTimer::TeamArrives()
{
	State = EState::Arrived;
	OrderLeft = CNExitTimerUtil::OrderDelay;

	const int32 NumMissing = EnforcerClass ? FMath::Max(TeamSize - CallTeam(), 0) : 0;
	const APawn* ClassDefaults = EnforcerClass ? EnforcerClass->GetDefaultObject<APawn>() : nullptr;
	const double HalfHeight = ClassDefaults ? ClassDefaults->GetDefaultHalfHeight() : 0.0;

	int32 NumSpawned = 0;
	for (int32 i = 0; i < NumMissing; ++i)
	{
		const double Side = (static_cast<double>(i) - static_cast<double>(NumMissing - 1) * 0.5) * CNExitTimerUtil::TeamSpacing;
		const FVector Location = GetActorLocation() + GetActorRightVector() * Side + FVector(0.0, 0.0, HalfHeight + 2.0);
		const FRotator Rotation(0.0, GetActorRotation().Yaw, 0.0);

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
		// They unload with the zone.
		SpawnParams.OverrideLevel = GetLevel();

		APawn* Enforcer = GetWorld()->SpawnActor<APawn>(EnforcerClass, Location, Rotation, SpawnParams);
		if (!Enforcer) continue;
		if (!Enforcer->GetController()) Enforcer->SpawnDefaultController();
		++NumSpawned;
	}

	UE_LOG(LogCNGame, Log, TEXT("%s: time is up, %d new Enforcers"), *GetName(), NumSpawned);
	UCNMessageSubsystem::SendHUD(this, LOCTEXT("OnSite", "DIAGNOSTIC TEAM ON SITE"), ECNMessageSeverity::Alert, 4.0f);
	OnTeamArrived();
}

int32 ACNExitTimer::CallTeam() const
{
	APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);

	int32 NumCalled = 0;
	for (TActorIterator<AStateAIController> It(GetWorld()); It; ++It)
	{
		const APawn* EnemyPawn = It->GetPawn();
		if (!EnemyPawn || It->EnemyArchetype != EEnemyArchetype::HumanEnforcer || It->IsPawnIncapacitated()) continue;

		const FVector ToEnemy = EnemyPawn->GetActorLocation() - TeamTarget;
		if (FMath::Abs(ToEnemy.Z) > CNExitTimerUtil::CallHeight || ToEnemy.Size2D() > CallRadius) continue;

		// An Enforcer that is already chasing the player ignores it.
		It->ReceiveAllyAlert(Player, TeamTarget);
		++NumCalled;
	}
	return NumCalled;
}

#undef LOCTEXT_NAMESPACE
