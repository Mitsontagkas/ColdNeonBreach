// Cold Neon: Breach - facecrime laser lattice of the Zone A maintenance turnstile (A4).

#include "CNLaserLattice.h"
#include "BiometricsComponent.h"
#include "CNInterrogationSubsystem.h"
#include "CNMessageSubsystem.h"
#include "CNSyncCycleSubsystem.h"
#include "ColdNeonBreach.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/ConstructorHelpers.h"

#define LOCTEXT_NAMESPACE "ColdNeonLaserLattice"

namespace CNLaserLatticeUtil
{
	static const FName HoloTag(TEXT("Holo"));

	/** Half the thickness of the invisible wall, cm. */
	constexpr float BlockerHalfDepth = 5.0f;

	/** The wall stops the capsule just before it touches, so this close counts as a touch. */
	constexpr double TouchMargin = 4.0;

	/** Added to EnforcerOpenDistance before the beams return, so they do not flicker. */
	constexpr float CloseMargin = 80.0f;

	/** Flashes per second in the alarm, and the light between two flashes. Above 3 is a risk for photosensitive players. */
	constexpr float StrobeHz = 2.0f;
	constexpr float StrobeLow = 0.1f;

	/** Side of the engine cube, cm. */
	constexpr float CubeSize = 100.0f;
}

ACNLaserLattice::ACNLaserLattice()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	// The greybox turnstile is 200 deep: 1 m of it and 2 m of the concourse in front.
	Trigger = CreateDefaultSubobject<UBoxComponent>(TEXT("Trigger"));
	Trigger->SetupAttachment(Root);
	Trigger->SetRelativeLocation(FVector(-155.0f, 0.0f, 100.0f));
	Trigger->SetBoxExtent(FVector(145.0f, 50.0f, 90.0f));
	Trigger->SetCollisionProfileName(TEXT("Trigger"));
	Trigger->SetGenerateOverlapEvents(true);
	Trigger->SetCanEverAffectNavigation(false);
	Trigger->ShapeColor = FColor(160, 60, 255);

	Blocker = CreateDefaultSubobject<UBoxComponent>(TEXT("Blocker"));
	Blocker->SetupAttachment(Root);
	Blocker->SetRelativeLocation(FVector(0.0f, 0.0f, LatticeHeight * 0.5f));
	Blocker->SetBoxExtent(FVector(CNLaserLatticeUtil::BlockerHalfDepth, LatticeWidth * 0.5f, LatticeHeight * 0.5f));
	// Only pawns: sight, the camera and the line of sight checks of the Enforcers pass through.
	Blocker->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Blocker->SetCollisionObjectType(ECC_WorldDynamic);
	Blocker->SetCollisionResponseToAllChannels(ECR_Ignore);
	Blocker->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	Blocker->SetGenerateOverlapEvents(false);
	// The NavMesh goes through, because the beams go out for Enforcers.
	Blocker->SetCanEverAffectNavigation(false);
	Blocker->ShapeColor = FColor(255, 40, 40);

	Beams = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Beams"));
	Beams->SetupAttachment(Root);
	Beams->SetMobility(EComponentMobility::Movable);
	Beams->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Beams->SetCanEverAffectNavigation(false);
	Beams->CastShadow = false;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeMesh.Succeeded())
	{
		Beams->SetStaticMesh(CubeMesh.Object);
	}

	LatticeLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("LatticeLight"));
	LatticeLight->SetupAttachment(Root);
	LatticeLight->SetMobility(EComponentMobility::Movable);
	LatticeLight->SetRelativeLocation(FVector(-40.0f, 0.0f, 150.0f));
	LatticeLight->IntensityUnits = ELightUnits::Candelas;
	LatticeLight->Intensity = 5.0f;
	LatticeLight->AttenuationRadius = 400.0f;
	LatticeLight->LightColor = FColor(255, 30, 20);
	LatticeLight->CastShadows = false;
}

void ACNLaserLattice::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	Blocker->SetRelativeLocation(FVector(0.0f, 0.0f, LatticeHeight * 0.5f));
	Blocker->SetBoxExtent(FVector(CNLaserLatticeUtil::BlockerHalfDepth, LatticeWidth * 0.5f, LatticeHeight * 0.5f));

	Beams->ClearInstances();
	const float Thickness = BeamThickness / CNLaserLatticeUtil::CubeSize;
	const float Spacing = FMath::Max(BeamSpacing, 1.0f);

	// Evenly spaced between the edges, without a beam on the edge itself.
	const int32 NumRows = FMath::Max(FMath::RoundToInt32(LatticeHeight / Spacing), 1);
	for (int32 i = 0; i < NumRows; ++i)
	{
		const float Z = LatticeHeight * (static_cast<float>(i) + 0.5f) / static_cast<float>(NumRows);
		Beams->AddInstance(FTransform(FRotator::ZeroRotator, FVector(0.0f, 0.0f, Z),
			FVector(Thickness, LatticeWidth / CNLaserLatticeUtil::CubeSize, Thickness)));
	}
	const int32 NumColumns = FMath::Max(FMath::RoundToInt32(LatticeWidth / Spacing), 1);
	for (int32 i = 0; i < NumColumns; ++i)
	{
		const float Y = LatticeWidth * ((static_cast<float>(i) + 0.5f) / static_cast<float>(NumColumns) - 0.5f);
		Beams->AddInstance(FTransform(FRotator::ZeroRotator, FVector(0.0f, Y, LatticeHeight * 0.5f),
			FVector(Thickness, Thickness, LatticeHeight / CNLaserLatticeUtil::CubeSize)));
	}
}

void ACNLaserLattice::BeginPlay()
{
	Super::BeginPlay();

	LightIntensity = LatticeLight->Intensity;

	if (UCNSyncCycleSubsystem* Grid = UCNSyncCycleSubsystem::Get(this))
	{
		Grid->OnHoloStutter.AddUniqueDynamic(this, &ACNLaserLattice::HandleHoloStutter);
	}
	if (UCNInterrogationSubsystem* Interrogation = UCNInterrogationSubsystem::Get(this))
	{
		Interrogation->OnInterrogationFinished.AddUniqueDynamic(this, &ACNLaserLattice::HandleInterrogationFinished);
	}
}

void ACNLaserLattice::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	SetHoloHidden(false);
	EnforcerCall.Stop();
	if (UCNSyncCycleSubsystem* Grid = UCNSyncCycleSubsystem::Get(this))
	{
		Grid->OnHoloStutter.RemoveDynamic(this, &ACNLaserLattice::HandleHoloStutter);
	}
	if (UCNInterrogationSubsystem* Interrogation = UCNInterrogationSubsystem::Get(this))
	{
		Interrogation->OnInterrogationFinished.RemoveDynamic(this, &ACNLaserLattice::HandleInterrogationFinished);
	}
	Super::EndPlay(EndPlayReason);
}

FVector ACNLaserLattice::GetPlayerOffset(const APawn& Player) const
{
	return GetActorTransform().InverseTransformPosition(Player.GetActorLocation()) - Blocker->GetRelativeLocation();
}

bool ACNLaserLattice::IsPlayerInBeams(const APawn& Player, double Margin) const
{
	const FVector Offset = GetPlayerOffset(Player);
	const FVector Extent = Blocker->GetUnscaledBoxExtent();
	const double Radius = Player.GetSimpleCollisionRadius();
	return FMath::Abs(Offset.X) <= Extent.X + Radius + Margin && FMath::Abs(Offset.Y) <= Extent.Y + Radius
		&& FMath::Abs(Offset.Z) <= Extent.Z + Player.GetSimpleCollisionHalfHeight();
}

bool ACNLaserLattice::CanJudge(const UBiometricsComponent* Bio)
{
	return Bio && !Bio->bHasPassedOut && !Bio->bIsInterrogated && !Bio->bIsInDangerZone;
}

void ACNLaserLattice::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (StutterTimeLeft > 0.0f)
	{
		StutterTimeLeft -= DeltaTime;
		if (StutterTimeLeft <= 0.0f) SetHoloHidden(false);
	}

	const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	UpdateBeams(Player);

	switch (State)
	{
	case EState::Active:
	{
		if (bIgnoreTouch && (!Player || !IsPlayerInBeams(*Player, CNLaserLatticeUtil::TouchMargin))) bIgnoreTouch = false;

		const UBiometricsComponent* Bio = Player ? Player->FindComponentByClass<UBiometricsComponent>() : nullptr;
		if (!CanJudge(Bio) || GetPlayerOffset(*Player).X >= 0.0)
		{
			EndScan();
		}
		else if (bBeamsLit && IsPlayerInBeams(*Player, CNLaserLatticeUtil::TouchMargin))
		{
			// Still where the last alarm left them: no second alarm before they step back.
			if (!bIgnoreTouch) RaiseAlarm(LOCTEXT("Touched", "BEAM CONTACT"), TEXT("touched the beams"));
		}
		else if (Trigger->IsOverlappingActor(Player))
		{
			UpdateScan(DeltaTime, Player, *Bio);
		}
		else
		{
			EndScan();
		}
		break;
	}

	case EState::Alarm:
		UpdateAlarm(DeltaTime);
		break;

	default:
		break;
	}

	UpdateLight();
}

// -------------------------------------------------------------------------------------------------
// Scan
// -------------------------------------------------------------------------------------------------

void ACNLaserLattice::UpdateScan(float DeltaTime, const APawn* Player, const UBiometricsComponent& Bio)
{
	EScanIssue Issue = EScanIssue::None;
	if (Player->GetVelocity().Size2D() > StillSpeed)
	{
		Issue = EScanIssue::Moving;
	}
	else if (Bio.bIsHoldingBreath)
	{
		Issue = EScanIssue::Breath;
	}
	else if (Bio.CurrentBPM >= MaxBPM)
	{
		Issue = EScanIssue::Pulse;
	}

	if (!bScanning)
	{
		// They walk in, so the first message explains the rules instead of complaining about the movement.
		bScanning = true;
		ScanIssue = EScanIssue::Moving;
		ScanTime = 0.0f;
		PatienceLeft = PatienceSeconds;
		UE_LOG(LogCNGame, Log, TEXT("%s: scan starts at %.0f BPM, limit %.0f"), *GetName(), Bio.CurrentBPM, MaxBPM);
		UCNMessageSubsystem::SendHUD(this,
			FText::Format(LOCTEXT("Rules", "FACECRIME SCAN. STAND STILL, PULSE UNDER {0}. DO NOT TOUCH THE BEAMS"), FMath::RoundToInt(MaxBPM)),
			ECNMessageSeverity::Warning, 4.0f);
		OnScanStarted();
	}

	if (Issue != ScanIssue)
	{
		ScanIssue = Issue;
		switch (Issue)
		{
		case EScanIssue::None:
			UCNMessageSubsystem::SendHUD(this, LOCTEXT("Scanning", "SCANNING. HOLD STILL"), ECNMessageSeverity::Info, ScanSeconds);
			break;
		case EScanIssue::Moving:
			UCNMessageSubsystem::SendHUD(this, LOCTEXT("Moving", "SCAN RESET: MOVEMENT"), ECNMessageSeverity::Warning, 2.0f);
			break;
		case EScanIssue::Pulse:
			UCNMessageSubsystem::SendHUD(this,
				FText::Format(LOCTEXT("Pulse", "SCAN ON HOLD: PULSE {0} BPM"), FMath::RoundToInt(Bio.CurrentBPM)), ECNMessageSeverity::Warning, 3.0f);
			break;
		case EScanIssue::Breath:
			UCNMessageSubsystem::SendHUD(this, LOCTEXT("Breath", "SCAN ON HOLD: BREATHE NORMALLY"), ECNMessageSeverity::Warning, 3.0f);
			break;
		}
	}

	PatienceLeft -= DeltaTime;
	if (Issue != EScanIssue::None)
	{
		ScanTime = 0.0f;
		if (PatienceLeft <= 0.0f)
		{
			RaiseAlarm(LOCTEXT("NoScan", "NO CLEAN SCAN"), TEXT("no clean scan"));
		}
		return;
	}

	ScanTime += DeltaTime;
	if (ScanTime >= ScanSeconds)
	{
		UE_LOG(LogCNGame, Log, TEXT("%s: clean scan at %.0f BPM"), *GetName(), Bio.CurrentBPM);
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("Passed", "FACE ACCEPTED. PROCEED, CITIZEN"), ECNMessageSeverity::Success, 3.0f);
		OpenLattice();
	}
}

void ACNLaserLattice::EndScan()
{
	bScanning = false;
}

void ACNLaserLattice::OpenLattice()
{
	if (State == EState::Open) return;

	EndScan();
	EnforcerCall.Stop();
	State = EState::Open;
	UE_LOG(LogCNGame, Log, TEXT("%s: open"), *GetName());
	OnLatticeOpened();
}

// -------------------------------------------------------------------------------------------------
// Alarm
// -------------------------------------------------------------------------------------------------

void ACNLaserLattice::RaiseAlarm(const FText& HUDReason, const TCHAR* LogReason)
{
	EndScan();
	State = EState::Alarm;
	bIgnoreTouch = true;
	AlarmTimeLeft = AlarmSeconds;

	const APawn* Responder = EnforcerCall.Start(*this, UGameplayStatics::GetPlayerPawn(this, 0), AlarmSuspicion, ResponderRadius);

	UE_LOG(LogCNGame, Log, TEXT("%s: facecrime alarm (%s), %s comes to ask"), *GetName(), LogReason, *GetNameSafe(Responder));
	UCNMessageSubsystem::SendHUD(this,
		FText::Format(LOCTEXT("Alarm", "FACECRIME: {0}. STAY WHERE YOU ARE, AN ENFORCER IS COMING"), HUDReason), ECNMessageSeverity::Alert, 5.0f);
	OnAlarmRaised();
}

void ACNLaserLattice::UpdateAlarm(float DeltaTime)
{
	// The Enforcer arrived: he decides, not the clock.
	if (EnforcerCall.Tick(*this, DeltaTime)) return;

	AlarmTimeLeft -= DeltaTime;
	if (AlarmTimeLeft <= 0.0f)
	{
		UE_LOG(LogCNGame, Log, TEXT("%s: nobody questioned the player, ready to scan again"), *GetName());
		EnforcerCall.Stop();
		State = EState::Active;
	}
}

void ACNLaserLattice::HandleInterrogationFinished(bool bPassed)
{
	if (State != EState::Alarm) return;

	EnforcerCall.Stop();
	if (!bPassed)
	{
		// Arrested. Only with god mode does the run go on, and then the scan starts over.
		State = EState::Active;
		return;
	}
	UE_LOG(LogCNGame, Log, TEXT("%s: cleared by the Enforcer"), *GetName());
	OpenLattice();
}

// -------------------------------------------------------------------------------------------------
// Beams, light and hologram
// -------------------------------------------------------------------------------------------------

void ACNLaserLattice::HandleHoloStutter()
{
	if (StutterSeconds <= 0.0f) return;

	StutterTimeLeft = StutterSeconds;
	SetHoloHidden(true);
	OnStutter();
}

void ACNLaserLattice::UpdateBeams(const APawn* Player)
{
	bool bLit = State != EState::Open;

	// The alarm locks the turnstile, so the stutter helps only before it.
	if (bLit && State == EState::Active && StutterTimeLeft > 0.0f)
	{
		bLit = false;
	}

	const bool bPlayerInFront = Player && GetPlayerOffset(*Player).X < 0.0;
	if (bLit)
	{
		const FVector Location = Blocker->GetComponentLocation();
		const double Reach = EnforcerOpenDistance + (bBeamsLit ? 0.0f : CNLaserLatticeUtil::CloseMargin);
		if (!bPlayerInFront && FCNEnforcerCall::IsEnforcerNear(*this, Location, Reach))
		{
			bLit = false;
		}
	}

	// Past the middle when the beams return = through. They wait until the player is clear of them.
	if (bLit && !bBeamsLit && Player && !bPlayerInFront && IsPlayerInBeams(*Player, 0.0))
	{
		bLit = false;
	}
	SetBeamsLit(bLit);
}

void ACNLaserLattice::SetBeamsLit(bool bLit)
{
	if (bBeamsLit == bLit) return;

	bBeamsLit = bLit;
	Beams->SetVisibility(bLit);
	Blocker->SetCollisionEnabled(bLit ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
}

void ACNLaserLattice::UpdateLight() const
{
	const bool bLow = State == EState::Alarm && FMath::Frac(GetWorld()->GetTimeSeconds() * CNLaserLatticeUtil::StrobeHz) >= 0.5;
	// Does nothing when the value is the same.
	LatticeLight->SetIntensity(bBeamsLit ? (bLow ? LightIntensity * CNLaserLatticeUtil::StrobeLow : LightIntensity) : 0.0f);
}

void ACNLaserLattice::SetHoloHidden(bool bHide)
{
	for (const TWeakObjectPtr<AActor>& Holo : HiddenHolo)
	{
		if (AActor* Actor = Holo.Get()) Actor->SetActorHiddenInGame(false);
	}
	HiddenHolo.Reset();
	if (!bHide) return;

	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(CNLaserLatticeUtil::HoloTag) && !It->IsHidden())
		{
			It->SetActorHiddenInGame(true);
			HiddenHolo.Add(*It);
		}
	}
}

#undef LOCTEXT_NAMESPACE
