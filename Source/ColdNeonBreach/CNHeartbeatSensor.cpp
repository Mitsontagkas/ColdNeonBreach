// Cold Neon: Breach - heartbeat sensors of the Zone C sensory junction (C5).

#include "CNHeartbeatSensor.h"
#include "BiometricsComponent.h"
#include "CNMessageSubsystem.h"
#include "ColdNeonBreach.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "StateAIController.h"

#define LOCTEXT_NAMESPACE "ColdNeonHeartbeatSensor"

ACNHeartbeatSensor::ACNHeartbeatSensor()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	WaveRoot = CreateDefaultSubobject<USceneComponent>(TEXT("WaveRoot"));
	WaveRoot->SetupAttachment(Root);
	WaveRoot->SetMobility(EComponentMobility::Movable);

	WaveMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WaveMesh"));
	WaveMesh->SetupAttachment(WaveRoot);
	WaveMesh->SetMobility(EComponentMobility::Movable);
	WaveMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	WaveMesh->SetCanEverAffectNavigation(false);
	WaveMesh->CastShadow = false;

	WaveLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("WaveLight"));
	WaveLight->SetupAttachment(WaveRoot);
	WaveLight->SetMobility(EComponentMobility::Movable);
	WaveLight->IntensityUnits = ELightUnits::Candelas;
	WaveLight->Intensity = 20.0f;
	WaveLight->AttenuationRadius = 500.0f;
	WaveLight->LightColor = FColor(255, 30, 20);
	WaveLight->CastShadows = false;
}

void ACNHeartbeatSensor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	// Editor preview: the wave stands at the emitter, in the size it has in the game.
	WaveRoot->SetRelativeLocation(FVector(0.0f, 0.0f, Height * 0.5f));
	WaveMesh->SetRelativeScale3D(FVector(0.05f, Width / 100.0f, Height / 100.0f));
}

void ACNHeartbeatSensor::BeginPlay()
{
	Super::BeginPlay();

	// The first wave comes half an interval after the level starts.
	TimeToWave = WaveInterval * 0.5f;
	SetWaveRunning(false);
}

void ACNHeartbeatSensor::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (BlindTimeLeft > 0.0f)
	{
		BlindTimeLeft -= DeltaTime;
		if (BlindTimeLeft <= 0.0f)
		{
			UE_LOG(LogCNGame, Log, TEXT("%s: sensors back online"), *GetName());
			OnBlindChanged(false);
		}
		return;
	}

	UpdateWave(DeltaTime);
	UpdateAlarm(DeltaTime);
}

void ACNHeartbeatSensor::UpdateWave(float DeltaTime)
{
	TimeToWave -= DeltaTime;
	if (!bWarned && TimeToWave <= WarningSeconds)
	{
		bWarned = true;
		OnWaveWarning();
	}

	if (TimeToWave <= 0.0f)
	{
		TimeToWave = WaveInterval;
		bWarned = false;
		bScannedThisWave = false;
		WaveDistance = 0.0f;
		SetWaveRunning(true);
	}
	else if (bWaveRunning)
	{
		WaveDistance = FMath::Min(WaveDistance + WaveSpeed * DeltaTime, Length);
	}
	if (!bWaveRunning) return;

	WaveRoot->SetRelativeLocation(FVector(WaveDistance, 0.0f, Height * 0.5f));
	if (!bScannedThisWave)
	{
		ScanPlayer();
	}
	if (WaveDistance >= Length)
	{
		SetWaveRunning(false);
	}
}

void ACNHeartbeatSensor::SetWaveRunning(bool bRunning)
{
	bWaveRunning = bRunning;
	WaveRoot->SetVisibility(bRunning, true);
}

void ACNHeartbeatSensor::ScanPlayer()
{
	const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	const UBiometricsComponent* Bio = Player ? Player->FindComponentByClass<UBiometricsComponent>() : nullptr;
	if (!Bio || Bio->bHasPassedOut) return;

	const FVector Local = GetActorTransform().InverseTransformPosition(Player->GetActorLocation());
	const bool bInside = Local.X >= 0.0f && Local.X <= Length
		&& FMath::Abs(Local.Y) <= Width * 0.5f + SideReach
		&& Local.Z >= -50.0f && Local.Z <= Height;
	if (!bInside || WaveDistance < Local.X) return;

	bScannedThisWave = true;
	const bool bDetected = Bio->CurrentBPM > ThresholdBPM;
	UE_LOG(LogCNGame, Log, TEXT("%s: read %.0f BPM, %s"), *GetName(), Bio->CurrentBPM, bDetected ? TEXT("DETECTED") : TEXT("clear"));

	if (bDetected)
	{
		// A second detection only updates the position of a running alarm.
		AlarmLocation = Player->GetActorLocation();
		if (!bAlarmRunning)
		{
			AlarmTimeLeft = AlarmDelay;
			UCNMessageSubsystem::SendHUD(this, LOCTEXT("Detected", "HEARTBEAT ANOMALY DETECTED: SECURITY ALERTED"), ECNMessageSeverity::Alert, 3.0f);
			SetAlarmRunning(true);
		}
	}
	OnPlayerScanned(bDetected);
}

void ACNHeartbeatSensor::UpdateAlarm(float DeltaTime)
{
	if (!bAlarmRunning) return;

	AlarmTimeLeft -= DeltaTime;
	if (AlarmTimeLeft > 0.0f) return;

	SendResponder();
	SetAlarmRunning(false);
}

void ACNHeartbeatSensor::SetAlarmRunning(bool bRunning)
{
	if (bAlarmRunning == bRunning) return;

	bAlarmRunning = bRunning;
	OnAlarmChanged(bRunning);
}

void ACNHeartbeatSensor::SendResponder() const
{
	AStateAIController* Nearest = nullptr;
	double NearestDistSq = FMath::Square(static_cast<double>(ResponderRadius));
	for (TActorIterator<AStateAIController> It(GetWorld()); It; ++It)
	{
		const APawn* EnemyPawn = It->GetPawn();
		if (!EnemyPawn || It->EnemyArchetype != EEnemyArchetype::HumanEnforcer || It->IsPawnIncapacitated()) continue;

		const double DistSq = FVector::DistSquared(EnemyPawn->GetActorLocation(), GetActorLocation());
		if (DistSq < NearestDistSq)
		{
			NearestDistSq = DistSq;
			Nearest = *It;
		}
	}

	if (!Nearest)
	{
		UE_LOG(LogCNGame, Warning, TEXT("%s: alarm, but no Enforcer within %.0f cm"), *GetName(), ResponderRadius);
		return;
	}

	// Same reaction as an ally's alert. An Enforcer that is already chasing the player ignores it.
	Nearest->ReceiveAllyAlert(UGameplayStatics::GetPlayerPawn(this, 0), AlarmLocation);
	UE_LOG(LogCNGame, Log, TEXT("%s: alarm, %s sent to %s"), *GetName(), *GetNameSafe(Nearest->GetPawn()), *AlarmLocation.ToCompactString());
	UCNMessageSubsystem::SendHUD(this, LOCTEXT("ResponderSent", "ENFORCER ON THE WAY"), ECNMessageSeverity::Warning, 3.0f);
}

void ACNHeartbeatSensor::Blind(float Seconds)
{
	if (Seconds <= 0.0f) return;

	const bool bCancelled = bAlarmRunning;
	BlindTimeLeft = Seconds;
	SetAlarmRunning(false);

	// The next wave starts as soon as the sensors are back, warning first.
	TimeToWave = WarningSeconds;
	bWarned = false;
	SetWaveRunning(false);

	UE_LOG(LogCNGame, Log, TEXT("%s: blind for %.0f s%s"), *GetName(), Seconds, bCancelled ? TEXT(", alarm cancelled") : TEXT(""));
	OnBlindChanged(true);
}

#undef LOCTEXT_NAMESPACE
