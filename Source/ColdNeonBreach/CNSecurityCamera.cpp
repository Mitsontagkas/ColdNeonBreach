// Fill out your copyright notice in the Description page of Project Settings.

#include "CNSecurityCamera.h"
#include "BiometricsComponent.h"
#include "CNCompanionSubsystem.h"
#include "CNMessageSubsystem.h"
#include "ColdNeonBreach.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Perception/AISense_Hearing.h"

#define LOCTEXT_NAMESPACE "ColdNeonSecurityCamera"

ACNSecurityCamera::ACNSecurityCamera()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	BaseMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BaseMesh"));
	BaseMesh->SetupAttachment(Root);

	Pivot = CreateDefaultSubobject<USceneComponent>(TEXT("Pivot"));
	Pivot->SetupAttachment(Root);
	Pivot->SetMobility(EComponentMobility::Movable);
	Pivot->SetRelativeRotation(FRotator(-25.0f, 0.0f, 0.0f)); // look down a little by default

	HeadMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HeadMesh"));
	HeadMesh->SetupAttachment(Pivot);
	HeadMesh->SetMobility(EComponentMobility::Movable);

	ConeLight = CreateDefaultSubobject<USpotLightComponent>(TEXT("ConeLight"));
	ConeLight->SetupAttachment(Pivot);
	ConeLight->SetMobility(EComponentMobility::Movable);
	ConeLight->IntensityUnits = ELightUnits::Unitless;
	ConeLight->CastShadows = true;
}

void ACNSecurityCamera::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	// Editor preview: the light shows the real view cone.
	if (ConeLight)
	{
		ConeLight->SetOuterConeAngle(ViewHalfAngle);
		ConeLight->SetInnerConeAngle(ViewHalfAngle * 0.75f);
		ConeLight->SetAttenuationRadius(ViewDistance);
		ConeLight->SetIntensity(LightIntensity);
		ConeLight->SetLightColor(SweepColor);
	}
}

void ACNSecurityCamera::BeginPlay()
{
	Super::BeginPlay();

	PivotBaseRotation = Pivot->GetRelativeRotation();
	CurrentYaw = 0.0f;
	SweepDir = 1.0f;
	PauseLeft = 0.0f;
	Detection = 0.0f;

	if (bStartEnabled)
	{
		State = ECNCameraState::Sweep;
		ApplyLook();
	}
	else
	{
		State = ECNCameraState::Sweep;
		SetState(ECNCameraState::Disabled);
	}
}

// -------------------------------------------------------------------------------------------------
// Tick
// -------------------------------------------------------------------------------------------------

void ACNSecurityCamera::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (State == ECNCameraState::Disabled) return;

	if (State == ECNCameraState::Looped)
	{
		LoopTimeLeft -= DeltaTime;
		if (LoopTimeLeft <= 0.0f)
		{
			LoopTimeLeft = 0.0f;
			SetState(ECNCameraState::Sweep);
			PushPhoneEvent(TEXT("cam_restored"));
		}
		UpdateSweep(DeltaTime, nullptr); // still sweeps: the guards watching the feed see nothing odd
		return;
	}

	APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	const bool bSees = Player && CanSeePlayer(Player);

	Detection = bSees
		? FMath::Min(1.0f, Detection + DeltaTime / FMath::Max(0.1f, DetectionTime))
		: FMath::Max(0.0f, Detection - DeltaTime * DetectionDecayPerSecond);
	AlarmCooldown -= DeltaTime;

	if (State == ECNCameraState::Alert)
	{
		if (bSees && AlarmCooldown <= 0.0f)
		{
			RaiseAlarm(Player->GetActorLocation()); // keep the AI on his current position
		}
		if (Detection <= 0.0f)
		{
			SetState(ECNCameraState::Sweep);
		}
	}
	else if (bSees && Detection >= 1.0f)
	{
		SetState(ECNCameraState::Alert);
		RaiseAlarm(Player->GetActorLocation());
	}
	else if (Detection > 0.0f)
	{
		SetState(ECNCameraState::Suspicious);
		ApplyLook(); // colour follows the meter
	}
	else
	{
		SetState(ECNCameraState::Sweep);
	}

	UpdateSweep(DeltaTime, bSees ? Player : nullptr);
}

bool ACNSecurityCamera::CanSeePlayer(const APawn* Player) const
{
	const UWorld* World = GetWorld();
	if (!World || !Player || Player->IsHidden()) return false;

	if (const UBiometricsComponent* Bio = Player->FindComponentByClass<UBiometricsComponent>())
	{
		// S3: while an Enforcer questions him he cannot move away, so the camera leaves him to the Enforcer.
		if (Bio->bIsHiding || Bio->bIsInterrogated) return false;
	}

	const FVector Eye = Pivot->GetComponentLocation();
	const FVector Forward = Pivot->GetForwardVector();
	const float MinDot = FMath::Cos(FMath::DegreesToRadians(ViewHalfAngle));

	FCollisionQueryParams Params(SCENE_QUERY_STAT(CNCameraSight), false, this);
	Params.AddIgnoredActor(this);

	// Body centre and head height: a crate hiding his legs should not hide him.
	const FVector Base = Player->GetActorLocation();
	const FVector Points[] = { Base, Base + FVector(0.0f, 0.0f, 55.0f) };
	for (const FVector& Point : Points)
	{
		const FVector ToTarget = Point - Eye;
		const float Distance = ToTarget.Size();
		if (Distance > ViewDistance || Distance < KINDA_SMALL_NUMBER) continue;
		if (FVector::DotProduct(Forward, ToTarget / Distance) < MinDot) continue;

		FHitResult Hit;
		const bool bBlocked = World->LineTraceSingleByChannel(Hit, Eye, Point, SightChannel, Params);
		if (!bBlocked || Hit.GetActor() == Player)
		{
			return true;
		}
	}
	return false;
}

void ACNSecurityCamera::UpdateSweep(float DeltaTime, const APawn* TrackTarget)
{
	if (TrackTarget)
	{
		// Turn to follow him, a little past the sweep limits.
		const FVector ToTarget = TrackTarget->GetActorLocation() - Pivot->GetComponentLocation();
		const float BaseWorldYaw = static_cast<float>((GetActorRotation() + PivotBaseRotation).Yaw);
		const float Limit = SweepHalfAngle + 30.0f;
		const float Offset = static_cast<float>(FRotator::NormalizeAxis(ToTarget.Rotation().Yaw - BaseWorldYaw));
		const float Desired = FMath::Clamp(Offset, -Limit, Limit);
		CurrentYaw = FMath::FixedTurn(CurrentYaw, Desired, TrackSpeed * DeltaTime);
		PauseLeft = SweepPause;
	}
	else if (SweepHalfAngle > 0.0f)
	{
		if (PauseLeft > 0.0f)
		{
			PauseLeft -= DeltaTime;
		}
		else
		{
			CurrentYaw += SweepDir * SweepSpeed * DeltaTime;
			if (CurrentYaw >= SweepHalfAngle)
			{
				CurrentYaw = SweepHalfAngle;
				SweepDir = -1.0f;
				PauseLeft = SweepPause;
			}
			else if (CurrentYaw <= -SweepHalfAngle)
			{
				CurrentYaw = -SweepHalfAngle;
				SweepDir = 1.0f;
				PauseLeft = SweepPause;
			}
		}
	}
	else
	{
		CurrentYaw = FMath::FixedTurn(CurrentYaw, 0.0f, TrackSpeed * DeltaTime);
	}

	Pivot->SetRelativeRotation(FRotator(PivotBaseRotation.Pitch, PivotBaseRotation.Yaw + CurrentYaw, PivotBaseRotation.Roll));
}

// -------------------------------------------------------------------------------------------------
// State
// -------------------------------------------------------------------------------------------------

void ACNSecurityCamera::SetState(ECNCameraState NewState)
{
	if (NewState == State) return;

	const ECNCameraState OldState = State;
	State = NewState;
	ApplyLook();

	UE_LOG(LogCNAI, Log, TEXT("%s: camera %s -> %s"), *GetName(), StateCode(OldState), StateCode(NewState));

	if (NewState == ECNCameraState::Alert)
	{
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("CameraSpotted", "CAMERA: YOU HAVE BEEN SPOTTED"), ECNMessageSeverity::Alert, 3.0f);
		PushPhoneEvent(TEXT("cam_alert"));
	}

	OnCameraStateChanged.Broadcast(OldState, NewState);
}

void ACNSecurityCamera::RaiseAlarm(const FVector& SeenLocation)
{
	AlarmCooldown = AlarmRepeatInterval;

	// Instigator = the player pawn, as with Whisper's distract: perception drops stimuli without a source.
	// The AI investigates the stimulus location (where the camera saw him), not the instigator.
	APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	UAISense_Hearing::ReportNoiseEvent(GetWorld(), SeenLocation, 1.0f, Player, AlarmRadius, FName("CameraAlarm"));

	UE_LOG(LogCNAI, Log, TEXT("%s: alarm at %s"), *GetName(), *SeenLocation.ToCompactString());
	OnAlarm.Broadcast(SeenLocation);
}

bool ACNSecurityCamera::StartLoop(float Seconds)
{
	if (State == ECNCameraState::Disabled) return false;

	LoopTimeLeft = FMath::Max(1.0f, Seconds);
	Detection = 0.0f;
	AlarmCooldown = 0.0f;
	SetState(ECNCameraState::Looped);
	PushPhoneEvent(TEXT("cam_looped"));
	return true;
}

void ACNSecurityCamera::SetCameraEnabled(bool bEnabled)
{
	if (!bEnabled)
	{
		Detection = 0.0f;
		LoopTimeLeft = 0.0f;
		SetState(ECNCameraState::Disabled);
	}
	else if (State == ECNCameraState::Disabled)
	{
		SetState(ECNCameraState::Sweep);
	}
}

float ACNSecurityCamera::GetViewYaw() const
{
	return static_cast<float>(Pivot ? Pivot->GetComponentRotation().Yaw : GetActorRotation().Yaw);
}

void ACNSecurityCamera::ApplyLook() const
{
	if (!ConeLight) return;

	FLinearColor Color = SweepColor;
	float Intensity = LightIntensity;
	switch (State)
	{
	case ECNCameraState::Suspicious: Color = FLinearColor::LerpUsingHSV(SweepColor, SuspiciousColor, Detection); break;
	case ECNCameraState::Alert:      Color = AlertColor; Intensity *= 1.25f; break;
	case ECNCameraState::Looped:     Color = LoopedColor; Intensity *= 0.25f; break;
	case ECNCameraState::Disabled:   Intensity = 0.0f; break;
	default: break;
	}

	ConeLight->SetLightColor(Color);
	ConeLight->SetIntensity(Intensity);
	ConeLight->SetVisibility(State != ECNCameraState::Disabled);
}

void ACNSecurityCamera::PushPhoneEvent(const TCHAR* Type)
{
	if (UCNCompanionSubsystem* Companion = UCNCompanionSubsystem::Get(this))
	{
		Companion->PushEvent(FName(Type), FString(), this);
	}
}

const TCHAR* ACNSecurityCamera::StateCode(ECNCameraState InState)
{
	switch (InState)
	{
	case ECNCameraState::Suspicious: return TEXT("suspicious");
	case ECNCameraState::Alert:      return TEXT("alert");
	case ECNCameraState::Looped:     return TEXT("looped");
	case ECNCameraState::Disabled:   return TEXT("off");
	default:                         return TEXT("sweep");
	}
}

#undef LOCTEXT_NAMESPACE
