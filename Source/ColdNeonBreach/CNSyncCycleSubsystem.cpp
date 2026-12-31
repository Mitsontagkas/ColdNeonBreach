// Cold Neon: Breach - Sync-Cycle of the Ministry power grid (vertical slice build order, S4).

#include "CNSyncCycleSubsystem.h"
#include "ColdNeonBreach.h"
#include "Components/LightComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"

namespace CNGridUtil
{
	static const FName GridTag(TEXT("Grid"));

	/** Two short blinks at the start of each countdown second (seconds into that second). */
	constexpr float BlinkSeconds = 0.12f;
	constexpr float SecondBlinkStart = 0.24f;
	constexpr float BlinkScale = 0.2f;

	/** The least time the lights stay on between two dips, whatever the CVars say. */
	constexpr float MinOnlineSeconds = 1.0f;

	static TAutoConsoleVariable<float> CVarGridPeriod(
		TEXT("CN.Grid.Period"), 60.0f,
		TEXT("Seconds from the start of one grid dip to the next. 0 = no automatic dips. Read when a dip ends."));

	static TAutoConsoleVariable<float> CVarGridDipSeconds(
		TEXT("CN.Grid.DipSeconds"), 4.0f,
		TEXT("How long a grid dip keeps the lights and drones dark."));

	static TAutoConsoleVariable<float> CVarGridTelegraph(
		TEXT("CN.Grid.Telegraph"), 3.0f,
		TEXT("Seconds of countdown (flicker) before a grid dip."));

	static TAutoConsoleVariable<float> CVarGridHoloStutter(
		TEXT("CN.Grid.HoloStutter"), 4.2f,
		TEXT("Seconds between two holo stutters. 0 = off."));

	static float TelegraphSeconds()
	{
		return FMath::Max(CVarGridTelegraph.GetValueOnGameThread(), 0.1f);
	}

	static float DipSeconds()
	{
		return FMath::Max(CVarGridDipSeconds.GetValueOnGameThread(), 0.1f);
	}

	static bool IsCycleOn()
	{
		return CVarGridPeriod.GetValueOnGameThread() > 0.0f;
	}

	/** From power-up to the next dip: at least the countdown and a moment of light. */
	static float OnlineSeconds(float SecondsAlreadySpent)
	{
		return FMath::Max(CVarGridPeriod.GetValueOnGameThread() - SecondsAlreadySpent, TelegraphSeconds() + MinOnlineSeconds);
	}

#if !UE_BUILD_SHIPPING
	static FAutoConsoleCommandWithWorld CmdGridDip(
		TEXT("CN.Grid.Dip"),
		TEXT("Starts the countdown to a grid dip now."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UCNSyncCycleSubsystem* Grid = UCNSyncCycleSubsystem::Get(World))
			{
				Grid->TriggerDip();
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdGridBlackout(
		TEXT("CN.Grid.Blackout"),
		TEXT("Cuts the grid: CN.Grid.Blackout <seconds>. 0 or no number ends a running blackout."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UCNSyncCycleSubsystem* Grid = UCNSyncCycleSubsystem::Get(World);
			if (!Grid) return;

			const float Seconds = Args.Num() > 0 ? FCString::Atof(*Args[0]) : 0.0f;
			if (Seconds > 0.0f)
			{
				Grid->StartBlackout(Seconds);
			}
			else
			{
				Grid->EndBlackout();
			}
		}));

	static FAutoConsoleCommandWithWorld CmdGridStatus(
		TEXT("CN.Grid.Status"),
		TEXT("Logs the grid state, the time to the next dip and every light with the Grid tag."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (const UCNSyncCycleSubsystem* Grid = UCNSyncCycleSubsystem::Get(World))
			{
				Grid->DebugStatus();
			}
		}));
#endif
}

UCNSyncCycleSubsystem* UCNSyncCycleSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject || !GEngine) return nullptr;

	if (const UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull))
	{
		return World->GetSubsystem<UCNSyncCycleSubsystem>();
	}
	return nullptr;
}

bool UCNSyncCycleSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UCNSyncCycleSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UCNSyncCycleSubsystem, STATGROUP_Tickables);
}

void UCNSyncCycleSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	TimeToDip = CNGridUtil::OnlineSeconds(0.0f);
	TimeToStutter = CNGridUtil::CVarGridHoloStutter.GetValueOnGameThread();
}

float UCNSyncCycleSubsystem::GetSecondsToDip() const
{
	if (!IsPowered()) return 0.0f;
	if (State == ECNGridState::Online && !CNGridUtil::IsCycleOn()) return -1.0f;
	return FMath::Max(TimeToDip, 0.0f);
}

void UCNSyncCycleSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	const UWorld* World = GetWorld();
	if (!World || !World->HasBegunPlay()) return;

	UpdateHolo(DeltaTime);

	switch (State)
	{
	case ECNGridState::Online:
		if (!CNGridUtil::IsCycleOn()) break;

		TimeToDip -= DeltaTime;
		if (TimeToDip <= CNGridUtil::TelegraphSeconds())
		{
			StartTelegraph(TimeToDip);
		}
		break;

	case ECNGridState::Telegraph:
		UpdateTelegraph(DeltaTime);
		break;

	case ECNGridState::Interrupt:
		UpdateInterrupt(DeltaTime);
		break;

	case ECNGridState::Dip:
	case ECNGridState::Blackout:
		if (OutageTimeLeft > 0.0f)
		{
			OutageTimeLeft -= DeltaTime;
			if (OutageTimeLeft <= 0.0f)
			{
				RestorePower();
			}
		}
		break;
	}
}

void UCNSyncCycleSubsystem::UpdateHolo(float DeltaTime)
{
	const float Interval = CNGridUtil::CVarGridHoloStutter.GetValueOnGameThread();
	if (Interval <= 0.0f || State == ECNGridState::Blackout) return;

	TimeToStutter -= DeltaTime;
	if (TimeToStutter <= 0.0f)
	{
		TimeToStutter = Interval;
		OnHoloStutter.Broadcast();
	}
}

void UCNSyncCycleSubsystem::TriggerDip()
{
	if (State == ECNGridState::Online)
	{
		StartTelegraph(CNGridUtil::TelegraphSeconds());
	}
}

void UCNSyncCycleSubsystem::StartTelegraph(float Seconds)
{
	GatherLights();
	State = ECNGridState::Telegraph;
	TimeToDip = Seconds;
	LastCountdown = 0;
	UE_LOG(LogCNGame, Log, TEXT("Grid: dip in %.1f s, %d lights"), Seconds, GridLights.Num());
}

void UCNSyncCycleSubsystem::UpdateTelegraph(float DeltaTime)
{
	TimeToDip -= DeltaTime;
	if (TimeToDip <= 0.0f)
	{
		CutPower(ECNGridState::Dip, CNGridUtil::DipSeconds());
		return;
	}

	const int32 Countdown = FMath::CeilToInt32(TimeToDip);
	const float IntoSecond = static_cast<float>(Countdown) - TimeToDip;
	const bool bBlink = IntoSecond < CNGridUtil::BlinkSeconds
		|| (IntoSecond >= CNGridUtil::SecondBlinkStart && IntoSecond < CNGridUtil::SecondBlinkStart + CNGridUtil::BlinkSeconds);
	SetLightScale(bBlink ? CNGridUtil::BlinkScale : 1.0f);

	if (Countdown != LastCountdown)
	{
		LastCountdown = Countdown;
		OnGridCountdown.Broadcast(Countdown);
	}
}

void UCNSyncCycleSubsystem::CutPower(ECNGridState NewState, float Seconds)
{
	const bool bWasPowered = IsPowered();
	State = NewState;
	OutageTimeLeft = Seconds;
	SetLightScale(0.0f);
	UE_LOG(LogCNGame, Log, TEXT("Grid: %s, %.1f s"), NewState == ECNGridState::Dip ? TEXT("DIP") : TEXT("BLACKOUT"), Seconds);

	if (bWasPowered)
	{
		OnGridPowerChanged.Broadcast(false);
	}
}

void UCNSyncCycleSubsystem::RestorePower()
{
	// The period counts from the start of a dip. A blackout starts a fresh cycle.
	const float Spent = State == ECNGridState::Dip ? CNGridUtil::DipSeconds() : 0.0f;
	const bool bWasPowered = IsPowered();
	State = ECNGridState::Online;
	OutageTimeLeft = 0.0f;
	TimeToDip = CNGridUtil::OnlineSeconds(Spent);
	// Not SetLightScale: a cancelled countdown leaves single lights out while the scale is still 1.
	LightScale = 1.0f;
	ApplyLightScale();
	UE_LOG(LogCNGame, Log, TEXT("Grid: power back, next dip in %.0f s"), GetSecondsToDip());
	if (!bWasPowered)
	{
		OnGridPowerChanged.Broadcast(true);
	}
}

void UCNSyncCycleSubsystem::StartBlackout(float Seconds)
{
	if (State == ECNGridState::Online)
	{
		GatherLights();
	}
	CutPower(ECNGridState::Blackout, FMath::Max(Seconds, 0.0f));
}

bool UCNSyncCycleSubsystem::StartBlackoutCountdown(float Countdown, float BlackoutSeconds, float LightsOutSeconds, FVector Location,
	float Radius)
{
	if (State == ECNGridState::Blackout || State == ECNGridState::Interrupt) return false;

	// A dip ends early, and its flicker too: GatherLights needs the lights at full brightness.
	if (State == ECNGridState::Dip)
	{
		RestorePower();
	}
	SetLightScale(1.0f);
	GatherLights();
	GridLights.Sort([&Location](const FGridLight& A, const FGridLight& B)
	{
		return FVector::DistSquared(A.Light->GetComponentLocation(), Location) > FVector::DistSquared(B.Light->GetComponentLocation(), Location);
	});

	State = ECNGridState::Interrupt;
	TimeToDip = FMath::Max(Countdown, 0.1f);
	LastCountdown = 0;
	NextBlackoutSeconds = FMath::Max(BlackoutSeconds, 0.0f);
	InterruptLightsOutSeconds = FMath::Clamp(LightsOutSeconds, 0.0f, TimeToDip);
	FirstNearLight = 0;
	while (FirstNearLight < GridLights.Num()
		&& FVector::Dist(GridLights[FirstNearLight].Light->GetComponentLocation(), Location) > Radius)
	{
		++FirstNearLight;
	}
	NextLightOut = FirstNearLight;
	UE_LOG(LogCNGame, Log, TEXT("Grid: blackout in %.0f s, %d lights, %d of them one by one"),
		TimeToDip, GridLights.Num(), GridLights.Num() - FirstNearLight);
	return true;
}

void UCNSyncCycleSubsystem::UpdateInterrupt(float DeltaTime)
{
	TimeToDip -= DeltaTime;
	if (TimeToDip <= 0.0f)
	{
		CutPower(ECNGridState::Blackout, NextBlackoutSeconds);
		return;
	}

	if (TimeToDip < InterruptLightsOutSeconds)
	{
		const float Passed = 1.0f - TimeToDip / InterruptLightsOutSeconds;
		const int32 End = FirstNearLight + FMath::FloorToInt32(Passed * (GridLights.Num() - FirstNearLight));
		for (; NextLightOut < End; ++NextLightOut)
		{
			if (ULightComponent* Light = GridLights[NextLightOut].Light.Get())
			{
				Light->SetIntensity(0.0f);
			}
		}
	}

	const int32 Countdown = FMath::CeilToInt32(TimeToDip);
	if (Countdown != LastCountdown)
	{
		LastCountdown = Countdown;
		OnGridCountdown.Broadcast(Countdown);
	}
}

void UCNSyncCycleSubsystem::ShortenBlackout(float Seconds)
{
	if (State != ECNGridState::Blackout) return;

	Seconds = FMath::Max(Seconds, 0.1f);
	// 0 = a blackout without a time limit.
	if (OutageTimeLeft <= 0.0f || OutageTimeLeft > Seconds)
	{
		OutageTimeLeft = Seconds;
		UE_LOG(LogCNGame, Log, TEXT("Grid: blackout cut short, power back in %.1f s"), Seconds);
	}
}

void UCNSyncCycleSubsystem::EndBlackout()
{
	if (State == ECNGridState::Blackout || State == ECNGridState::Interrupt)
	{
		RestorePower();
	}
}

void UCNSyncCycleSubsystem::GatherLights()
{
	// Only called while the lights are at full brightness, so Intensity is the designer's value.
	GridLights.Reset();
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (!It->ActorHasTag(CNGridUtil::GridTag)) continue;

		TInlineComponentArray<ULightComponent*> Lights(*It);
		for (ULightComponent* Light : Lights)
		{
			if (Light->Mobility == EComponentMobility::Static)
			{
				UE_LOG(LogCNGame, Warning, TEXT("Grid: %s is Static, set its Mobility to Movable"), *GetNameSafe(*It));
				continue;
			}
			FGridLight& Entry = GridLights.AddDefaulted_GetRef();
			Entry.Light = Light;
			Entry.Intensity = Light->Intensity;
		}
	}
}

void UCNSyncCycleSubsystem::SetLightScale(float NewScale)
{
	if (LightScale == NewScale) return;

	LightScale = NewScale;
	ApplyLightScale();
}

void UCNSyncCycleSubsystem::ApplyLightScale()
{
	for (const FGridLight& Entry : GridLights)
	{
		if (ULightComponent* Light = Entry.Light.Get())
		{
			Light->SetIntensity(Entry.Intensity * LightScale);
		}
	}
}

void UCNSyncCycleSubsystem::DebugStatus() const
{
	UE_LOG(LogCNGame, Log, TEXT("Grid: %s, next dip in %.1f s, outage left %.1f s"),
		*UEnum::GetValueAsString(State), GetSecondsToDip(), OutageTimeLeft);

	int32 NumActors = 0;
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(CNGridUtil::GridTag))
		{
			++NumActors;
			UE_LOG(LogCNGame, Log, TEXT("  %s"), *GetNameSafe(*It));
		}
	}
	UE_LOG(LogCNGame, Log, TEXT("Grid: %d actors with the tag '%s'"), NumActors, *CNGridUtil::GridTag.ToString());
}
