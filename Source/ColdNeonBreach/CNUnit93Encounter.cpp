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
			Erase();
		}
		break;

	case EState::Staggered:
	case EState::Rebooting:
		if (IsPlayerIn(*EscapeTrigger))
		{
			Escape();
		}
		else if (State == EState::Rebooting)
		{
			if (UpdateCountdown(DeltaTime, CNUnit93Util::HUDSeconds))
			{
				Erase();
			}
		}
		else if ((TimeLeft -= DeltaTime) <= 0.0f)
		{
			State = EState::Rebooting;
			TimeLeft = RebootSeconds;
			LastSecond = 0;
			Optic->SetIntensity(OpticIntensity);
			UE_LOG(LogCNGame, Log, TEXT("%s: back up, %.0f s to get out"), *GetName(), RebootSeconds);
			OnReboot();
		}
		break;

	default:
		break;
	}

	// Free of the crawlspace since the stagger. It never steps back in the way.
	if (Blocker->GetCollisionEnabled() == ECollisionEnabled::NoCollision)
	{
		const FVector Current = BodyPivot->GetRelativeLocation();
		if (!Current.Equals(StaggerOffset, 0.1))
		{
			BodyPivot->SetRelativeLocation(FMath::VInterpConstantTo(Current, StaggerOffset, DeltaTime, StaggerMoveSpeed));
		}
	}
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
	if (State != EState::Erasing) return;

	State = EState::Staggered;
	TimeLeft = StaggerSeconds;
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
		return LOCTEXT("PromptFire", "FIRE MAGNETIC DAMPENER");
	default:
		return LOCTEXT("PromptSpent", "MAGNETIC DAMPENER: SPENT");
	}
}

void ACNUnit93Encounter::Erase()
{
	State = EState::Done;
	DampenerLight->SetIntensity(0.0f);

	UCNCheckpointSubsystem* Checkpoints = UCNCheckpointSubsystem::Get(this);
	if (Checkpoints && Checkpoints->TriggerFail(ECNFailState::Terminated, this))
	{
		OnErase();
		return;
	}

	// God mode, or another fail screen is already up. Nobody gets stuck in front of the crawlspace.
	Blocker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	UE_LOG(LogCNGame, Log, TEXT("%s: the player cannot be terminated now, crawlspace free"), *GetName());
}

void ACNUnit93Encounter::Escape()
{
	State = EState::Done;
	UE_LOG(LogCNGame, Log, TEXT("%s: the player escaped"), *GetName());
	OnPlayerEscaped();
}

#undef LOCTEXT_NAMESPACE
