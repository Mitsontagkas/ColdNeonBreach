#pragma once

#include "BiometricsComponent.h"
#include "GameFramework/Actor.h"
#include "Perception/AISense_Hearing.h"
#include "CNCheckpointSubsystem.h"
#include "CNColdVolume.h"
#include "CNSuspicionComponent.h"
#include "ColdNeonBreach.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"

const FName UBiometricsComponent::NoiseTagPulse(TEXT("Heartbeat"));
const FName UBiometricsComponent::NoiseTagBreathing(TEXT("HeavyBreathing"));
const FName UBiometricsComponent::NoiseTagSprint(TEXT("Sprint"));

namespace CNPulseUtil
{
	static TAutoConsoleVariable<int32> CVarPulseDebug(
		TEXT("CN.Pulse.Debug"), 0,
		TEXT("1 = draw how far the player's pulse is heard, and log every pulse noise"));

#if !UE_BUILD_SHIPPING
	static FAutoConsoleCommandWithWorldAndArgs CmdPulseSetBPM(
		TEXT("CN.Pulse.SetBPM"),
		TEXT("Sets the player's BPM (it keeps rising or falling from there): CN.Pulse.SetBPM 130"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const APawn* Pawn = World ? UGameplayStatics::GetPlayerPawn(World, 0) : nullptr;
			UBiometricsComponent* Bio = Pawn ? Pawn->FindComponentByClass<UBiometricsComponent>() : nullptr;
			if (!Bio || Args.Num() == 0)
			{
				UE_LOG(LogCNAI, Warning, TEXT("CN.Pulse.SetBPM: needs a BPM value and a player pawn with a BiometricsComponent"));
				return;
			}
			// Through IncreaseBPM, so the HUD updates and MaxBPM still means a blackout.
			Bio->IncreaseBPM(FCString::Atof(*Args[0]) - Bio->CurrentBPM);
		}));
#endif
}

namespace CNBreathUtil
{
	/** Share of a breath spent breathing in. */
	constexpr float InhaleShare = 0.4f;
	constexpr float ShiverHz = 8.0f;
	/** Below this cold the breath is not visible. */
	constexpr float MinVaporCold = 0.2f;

	static TAutoConsoleVariable<float> CVarBreathCold(
		TEXT("CN.Breath.Cold"), -1.0f,
		TEXT("0 to 1 = use this cold instead of the cold volumes, -1 = off"));

	static TAutoConsoleVariable<int32> CVarBreathDebug(
		TEXT("CN.Breath.Debug"), 0,
		TEXT("1 = show breathing rate, lungs and cold on screen"));
}

UBiometricsComponent::UBiometricsComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UBiometricsComponent::BeginPlay()
{
	Super::BeginPlay();
	CurrentBPM = BaseBPM;
	OnBPMChanged.Broadcast(CurrentBPM, bIsExhausted);
}

void UBiometricsComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	UpdateCold(DeltaTime);
	UpdateBreath(DeltaTime);

	if (bGodMode)
	{
		CurrentBPM = BaseBPM;
		bIsExhausted = false;
		OnBPMChanged.Broadcast(CurrentBPM, bIsExhausted);
		return;
	}
	if (bHasPassedOut) return;

	AActor* Owner = GetOwner();
	if (!Owner) return;

	const float CurrentSpeed = Owner->GetVelocity().Size2D();
	const float PreviousBPM = CurrentBPM;

	if (!bIsHoldingBreath)
	{
		HoldBreathTime = 0.0f;
	}
	if (bIsHoldingBreath)
	{
		HoldBreathTime += DeltaTime;
		if (HoldBreathTime <= 3.0f)
		{
			CurrentBPM = FMath::FInterpConstantTo(CurrentBPM, BaseBPM, DeltaTime, 6.0f);
		}
		else
		{
			CurrentBPM += 35.0f * DeltaTime;
		}
	}
	else if (bIsCalibrating)
	{
		CurrentBPM = FMath::FInterpConstantTo(CurrentBPM, BaseBPM, DeltaTime, 15.0f);
	}
	else if (bIsHiding)
	{
		HidingTime += DeltaTime;
		if (HidingTime <= 3.0f)
		{
			CurrentBPM = FMath::FInterpConstantTo(CurrentBPM, BaseBPM, DeltaTime, 10.0f);
		}
		else
		{
			CurrentBPM += 8.0f * DeltaTime;
		}
	}
	else if (CurrentSpeed >= SprintSpeedThreshold)
	{
		HidingTime = 0.0f;
		CurrentBPM += 12.0f * DeltaTime;
	}
	else if (bIsInDangerZone)
	{
		HidingTime = 0.0f;
		const float TargetStressBPM = FMath::Max(CurrentBPM, 110.0f);
		CurrentBPM = FMath::FInterpConstantTo(CurrentBPM, TargetStressBPM, DeltaTime, 5.0f);
	}
	else
	{
		HidingTime = 0.0f;
		CurrentBPM = FMath::FInterpConstantTo(CurrentBPM, BaseBPM, DeltaTime, 4.0f);
	}

	CurrentBPM = FMath::Clamp(CurrentBPM, BaseBPM, MaxBPM);

	if (CurrentBPM >= 120.0f && !bIsHoldingBreath)
	{
		BreathingNoiseTimer += DeltaTime;
		if (BreathingNoiseTimer >= 1.0f) 
		{
			BreathingNoiseTimer = 0.0f;
			UAISense_Hearing::ReportNoiseEvent(
				GetWorld(),
				Owner->GetActorLocation(),
				0.8f,
				Owner,
				1200.0f,
				NoiseTagBreathing
			);
		}
	}
	else
	{
		BreathingNoiseTimer = 0.0f;
	}

	UpdatePulseNoise(DeltaTime);
	UpdateSprintNoise(DeltaTime, CurrentSpeed);

	//  (Exhaustion Hysteresis)
	if (CurrentBPM >= ExhaustionBPMThreshold && !bIsExhausted)
	{
		bIsExhausted = true;
	}
	else if (bIsExhausted && CurrentBPM <= (ExhaustionBPMThreshold - 20.0f))
	{
		bIsExhausted = false;
	}

	//  (PassOut)
	if (CurrentBPM >= MaxBPM && !bHasPassedOut)
	{
		PassOut();
		return;
	}

	//  UI
	if (!FMath::IsNearlyEqual(PreviousBPM, CurrentBPM, 0.05f))
	{
		OnBPMChanged.Broadcast(CurrentBPM, bIsExhausted);
	}
}

float UBiometricsComponent::GetPulseRadius() const
{
	if (bHasPassedOut || CurrentBPM <= PulseThresholdBPM) return 0.0f;

	// Watched: a high BPM is suspicious to look at (S1), not a sound.
	const UCNSuspicionComponent* Suspicion = UCNSuspicionComponent::FindOn(GetOwner());
	if (Suspicion && Suspicion->IsWatched()) return 0.0f;

	return FMath::GetMappedRangeValueClamped(
		FVector2f(PulseThresholdBPM, PulseFullBPM), FVector2f(PulseMinRadius, PulseMaxRadius), CurrentBPM);
}

void UBiometricsComponent::UpdatePulseNoise(float DeltaTime)
{
	const float Radius = GetPulseRadius();
	if (Radius <= 0.0f)
	{
		PulseNoiseTimer = 0.0f;
		return;
	}

	AActor* Owner = GetOwner();
	const bool bDebug = CNPulseUtil::CVarPulseDebug.GetValueOnGameThread() != 0;

#if ENABLE_DRAW_DEBUG
	if (bDebug)
	{
		DrawDebugCircle(GetWorld(), Owner->GetActorLocation(), Radius, 48, FColor::Red, false, -1.0f, 0, 4.0f,
			FVector::ForwardVector, FVector::RightVector, false);
	}
#endif

	PulseNoiseTimer += DeltaTime;
	if (PulseNoiseTimer < PulseInterval) return;
	PulseNoiseTimer = 0.0f;

	UAISense_Hearing::ReportNoiseEvent(GetWorld(), Owner->GetActorLocation(), 1.0f, Owner, Radius, NoiseTagPulse);

	if (bDebug)
	{
		UE_LOG(LogCNAI, Log, TEXT("Pulse audible at %.0f BPM, radius %.0f cm"), CurrentBPM, Radius);
	}
}

void UBiometricsComponent::AddColdVolume(const ACNColdVolume* Volume)
{
	if (Volume) ColdVolumes.AddUnique(TWeakObjectPtr<const ACNColdVolume>(Volume));
}

void UBiometricsComponent::RemoveColdVolume(const ACNColdVolume* Volume)
{
	ColdVolumes.Remove(TWeakObjectPtr<const ACNColdVolume>(Volume));
}

void UBiometricsComponent::UpdateCold(float DeltaTime)
{
	float Target = 0.0f;
	for (const TWeakObjectPtr<const ACNColdVolume>& Volume : ColdVolumes)
	{
		if (Volume.IsValid()) Target = FMath::Max(Target, Volume->Coldness);
	}

	const float Forced = CNBreathUtil::CVarBreathCold.GetValueOnGameThread();
	if (Forced >= 0.0f) Target = Forced;

	// The cold comes in about 3 s and takes 5 s to leave.
	Target = FMath::Clamp(Target, 0.0f, 1.0f);
	ColdAmount = FMath::FInterpConstantTo(ColdAmount, Target, DeltaTime, Target > ColdAmount ? 0.33f : 0.2f);
}

void UBiometricsComponent::UpdateBreath(float DeltaTime)
{
	using namespace CNBreathUtil;

	BreathWeight = FMath::FInterpConstantTo(BreathWeight, bHasPassedOut ? 0.0f : 1.0f, DeltaTime, 2.0f);
	ShiverTime += DeltaTime;

	const float Effort = FMath::Clamp((CurrentBPM - BaseBPM) / FMath::Max(MaxBPM - BaseBPM, 1.0f), 0.0f, 1.0f);
	const float TargetDepth = bIsCalibrating ? FMath::Max(Effort, 0.6f) : Effort;
	BreathDepth = FMath::FInterpTo(BreathDepth, TargetDepth, DeltaTime, 2.0f);

	if (bIsHoldingBreath)
	{
		LungFill = FMath::FInterpTo(LungFill, 1.0f, DeltaTime, 6.0f);
		// On release he breathes out from exactly this fill.
		BreathPhase = InhaleShare + (1.0f - InhaleShare) * FMath::Acos(FMath::Clamp(2.0f * LungFill - 1.0f, -1.0f, 1.0f)) / UE_PI;
		bBreathHeld = true;
		return;
	}

	const float Rate = (bIsCalibrating ? BreathsPerMinuteCalibrating : FMath::Lerp(BreathsPerMinuteAtRest, BreathsPerMinuteAtMax, Effort))
		+ ColdExtraBreathsPerMinute * ColdAmount;

	const bool bWasBreathingIn = BreathPhase < InhaleShare || bBreathHeld;
	bBreathHeld = false;
	BreathPhase = FMath::Fmod(BreathPhase + Rate / 60.0f * DeltaTime, 1.0f);

	const bool bBreathingIn = BreathPhase < InhaleShare;
	LungFill = bBreathingIn
		? 0.5f - 0.5f * FMath::Cos(UE_PI * BreathPhase / InhaleShare)
		: 0.5f + 0.5f * FMath::Cos(UE_PI * (BreathPhase - InhaleShare) / (1.0f - InhaleShare));

	if (bWasBreathingIn && !bBreathingIn && ColdAmount >= MinVaporCold && !bHasPassedOut)
	{
		OnColdBreath.Broadcast(ColdAmount);
	}

#if ENABLE_DRAW_DEBUG
	if (CVarBreathDebug.GetValueOnGameThread() != 0 && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()), 0.0f, FColor::Cyan,
			FString::Printf(TEXT("BREATH %.0f BPM = %.0f/min  depth %.2f  lungs %.2f  cold %.2f"), CurrentBPM, Rate, BreathDepth, LungFill, ColdAmount));
	}
#endif
}

void UBiometricsComponent::GetBreathPose(FRotator& Chest, FRotator& Neck, FVector& Shoulders) const
{
	const float Shallow = 1.0f - 0.4f * ColdAmount;
	const float Tilt = FMath::Lerp(ChestTiltAtRest, ChestTiltAtMax, BreathDepth) * Shallow * (LungFill - 0.5f) * BreathWeight;
	const float Lift = FMath::Lerp(ShoulderLiftAtRest, ShoulderLiftAtMax, BreathDepth) * Shallow * LungFill;

	// Bursts of shivering, never a constant buzz.
	const float Burst = FMath::Clamp(0.4f + FMath::PerlinNoise1D(ShiverTime * 0.7f), 0.0f, 1.0f);
	const float Shiver = ColdAmount * Burst * FMath::Sin(UE_TWO_PI * CNBreathUtil::ShiverHz * ShiverTime) * BreathWeight;

	// Mannequin spine and neck bones: X runs up the spine, Y forward, Z to the right. Negative yaw leans back.
	Chest = FRotator(0.0f, -Tilt, ShiverAngle * Shiver);
	Neck = FRotator(0.0f, 0.7f * Tilt, -0.5f * ShiverAngle * Shiver);
	Shoulders = FVector(0.0f, 0.0f, (Lift + ColdShoulderLift * ColdAmount) * BreathWeight + 0.2f * Shiver);
}

void UBiometricsComponent::UpdateSprintNoise(float DeltaTime, float Speed)
{
	if (Speed < SprintSpeedThreshold || SprintNoiseRadius <= 0.0f || bIsHiding)
	{
		// The first step of the next run is heard at once.
		SprintNoiseTimer = SprintNoiseInterval;
		return;
	}

	SprintNoiseTimer += DeltaTime;
	if (SprintNoiseTimer < SprintNoiseInterval) return;
	SprintNoiseTimer = 0.0f;

	// Perception keeps one noise per source, the louder one: a step must never replace a shot of the same frame.
	// The loudness also scales the range, so it is divided out again.
	constexpr float Loudness = 0.5f;
	AActor* Owner = GetOwner();
	UAISense_Hearing::ReportNoiseEvent(GetWorld(), Owner->GetActorLocation(), Loudness, Owner, SprintNoiseRadius / Loudness, NoiseTagSprint);
}

bool UBiometricsComponent::CanPlayerMove() const
{
	return !bHasPassedOut && !bIsCalibrating && !bIsHacking && !bIsHiding && !bIsInterrogated;
}

bool UBiometricsComponent::CanPlayerSprint() const
{
	return CanPlayerMove() && !bIsExhausted && !bIsHoldingBreath;
}

void UBiometricsComponent::IncreaseBPM(float Amount)
{
	if (bHasPassedOut || bGodMode) return;
	if (bHasPassedOut) return;
	CurrentBPM = FMath::Clamp(CurrentBPM + Amount, BaseBPM, MaxBPM);
	OnBPMChanged.Broadcast(CurrentBPM, bIsExhausted);

	if (CurrentBPM >= MaxBPM)
	{
		PassOut();
	}
}

void UBiometricsComponent::DecreaseBPM(float Amount)
{
	if (bHasPassedOut) return;
	CurrentBPM = FMath::Clamp(CurrentBPM - Amount, BaseBPM, MaxBPM);
	OnBPMChanged.Broadcast(CurrentBPM, bIsExhausted);
}

void UBiometricsComponent::StartCalibration()
{
	if (bHasPassedOut || bIsHacking) return;
	bIsCalibrating = true;
}

void UBiometricsComponent::StopCalibration()
{
	bIsCalibrating = false;
}

void UBiometricsComponent::StartHoldingBreath()
{
	if (bHasPassedOut || bIsExhausted) return;
	bIsHoldingBreath = true;
}

void UBiometricsComponent::StopHoldingBreath()
{
	bIsHoldingBreath = false;
}

void UBiometricsComponent::SetInDangerZone(bool bInDanger)
{
	if (bInDanger)
	{
		AddDangerSource(this);
	}
	else
	{
		RemoveDangerSource(this);
	}
}

void UBiometricsComponent::AddDangerSource(UObject* Source)
{
	if (!Source) return;
	DangerSources.AddUnique(TWeakObjectPtr<UObject>(Source));
	RefreshDangerZone();
}

void UBiometricsComponent::RemoveDangerSource(UObject* Source)
{
	if (Source)
	{
		DangerSources.Remove(TWeakObjectPtr<UObject>(Source));
	}
	RefreshDangerZone();
}

void UBiometricsComponent::RefreshDangerZone()
{
	DangerSources.RemoveAll([](const TWeakObjectPtr<UObject>& Entry) { return !Entry.IsValid(); });
	bIsInDangerZone = DangerSources.Num() > 0;
}

void UBiometricsComponent::PassOut()
{
	if (bHasPassedOut) return;
	Incapacitate();

	OnPlayerPassedOut.Broadcast();

	// Fail state + fail screen + respawn at the last checkpoint (S0).
	if (UCNCheckpointSubsystem* Checkpoints = UCNCheckpointSubsystem::Get(this))
	{
		Checkpoints->TriggerFail(ECNFailState::Blackout, GetOwner());
	}
}

void UBiometricsComponent::Incapacitate()
{
	if (bHasPassedOut) return;
	bHasPassedOut = true;
	bIsCalibrating = false;
	bIsHoldingBreath = false;
}