// Fill out your copyright notice in the Description page of Project Settings.

#include "CNWhisperOpsComponent.h"
#include "CNDialogueSubsystem.h"
#include "CNCompanionSubsystem.h"
#include "CNMessageSubsystem.h"
#include "CNPatrolDrone.h"
#include "ColdNeonBreach.h"
#include "StateAIController.h"
#include "Terminal.h"
#include "CNSecurityCamera.h"
#include "Components/PrimitiveComponent.h"
#include "GameFramework/Pawn.h"
#include "Perception/AISense_Hearing.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "EngineUtils.h"
#include "Templates/UnrealTemplate.h"

#define LOCTEXT_NAMESPACE "ColdNeonWhisperOps"

namespace CNWhisper
{
	static const FName Ping(TEXT("ping"));
	static const FName Distract(TEXT("distract"));
	static const FName Door(TEXT("door"));
	static const FName Loop(TEXT("loop"));
	static const FName Counter(TEXT("counter"));
	static const FName Abort(TEXT("abort"));

	/** Random digits 1-4, the keys on the phone. */
	static FString MakeCode(int32 Length)
	{
		FString Code;
		for (int32 Index = 0; Index < Length; ++Index)
		{
			Code.AppendChar(TCHAR('1' + FMath::RandRange(0, 3)));
		}
		return Code;
	}

	static FCNWhisperAbilityRow MakeRow(const FText& Label, ECNWhisperTarget Target, float Cooldown, float TraceCost, float Duration, float Range, bool bEnabled = true)
	{
		FCNWhisperAbilityRow Row;
		Row.Label = Label;
		Row.Target = Target;
		Row.Cooldown = Cooldown;
		Row.TraceCost = TraceCost;
		Row.Duration = Duration;
		Row.Range = Range;
		Row.bEnabled = bEnabled;
		return Row;
	}

	/** Built-in tuning [TUNE]. DT_WhisperAbilities rows with the same name override these. */
	static const TMap<FName, FCNWhisperAbilityRow>& Defaults()
	{
		static const TMap<FName, FCNWhisperAbilityRow> Rows = []()
		{
			TMap<FName, FCNWhisperAbilityRow> Result;
			Result.Add(Ping,     MakeRow(LOCTEXT("Ping", "PING"),         ECNWhisperTarget::Enemy,    6.0f,  8.0f, 8.0f, 0.0f));
			Result.Add(Distract, MakeRow(LOCTEXT("Distract", "DISTRACT"), ECNWhisperTarget::Point,    12.0f, 12.0f, 0.0f, 1500.0f));
			Result.Add(Door,     MakeRow(LOCTEXT("Door", "BREACH DOOR"),  ECNWhisperTarget::Terminal, 20.0f, 15.0f, 0.0f, 0.0f));
			Result.Add(Loop,     MakeRow(LOCTEXT("Loop", "LOOP CAMERA"),  ECNWhisperTarget::Camera,   15.0f, 10.0f, 10.0f, 0.0f));
			// Not shown as buttons: the counter-hack and the remote-route abort.
			Result.Add(Counter,  MakeRow(LOCTEXT("Counter", "COUNTER"),   ECNWhisperTarget::None,     0.0f,  0.0f, 0.0f, 0.0f));
			Result.Add(Abort,    MakeRow(LOCTEXT("Abort", "ABORT"),       ECNWhisperTarget::None,     0.0f,  0.0f, 0.0f, 0.0f));
			return Result;
		}();
		return Rows;
	}

	static bool IsHiddenAbility(FName Ability)
	{
		return Ability == Counter || Ability == Abort;
	}

	static const TCHAR* LinkStateCode(ECNWhisperLinkState State)
	{
		switch (State)
		{
		case ECNWhisperLinkState::Online:      return TEXT("online");
		case ECNWhisperLinkState::ReverseHack: return TEXT("reverse");
		case ECNWhisperLinkState::Blackout:    return TEXT("blackout");
		default:                               return TEXT("offline");
		}
	}

	static const TCHAR* TargetCode(ECNWhisperTarget Target)
	{
		switch (Target)
		{
		case ECNWhisperTarget::Enemy:    return TEXT("enemy");
		case ECNWhisperTarget::Terminal: return TEXT("terminal");
		case ECNWhisperTarget::Point:    return TEXT("point");
		case ECNWhisperTarget::Camera:   return TEXT("camera");
		default:                         return TEXT("none");
		}
	}

	/** The loop always needs a camera, even from a DataTable row made before cameras existed (Target None). */
	static ECNWhisperTarget EffectiveTarget(FName Ability, const FCNWhisperAbilityRow& Row)
	{
		return (Ability == Loop && Row.Target == ECNWhisperTarget::None) ? ECNWhisperTarget::Camera : Row.Target;
	}

	static AStateAIController* GetEnemyController(AActor* Actor)
	{
		const APawn* Pawn = Cast<APawn>(Actor);
		return Pawn ? Cast<AStateAIController>(Pawn->GetController()) : nullptr;
	}

	/** What she can mark: an enemy that still walks, or a searchlight drone (not an AI pawn, and it cannot be shot down). */
	static bool IsLiveEnemy(AActor* Actor)
	{
		if (Cast<ACNPatrolDrone>(Actor)) return true;

		const AStateAIController* Controller = GetEnemyController(Actor);
		return Controller && !Controller->IsPawnIncapacitated();
	}

	static double Round1(double Value)
	{
		return FMath::RoundToDouble(Value * 10.0) / 10.0;
	}

	static UCNWhisperOpsComponent* FindOnPlayer(UWorld* World)
	{
		const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		const APlayerController* PC = GameInstance ? GameInstance->GetFirstLocalPlayerController() : nullptr;
		const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		UCNWhisperOpsComponent* Ops = Pawn ? Pawn->FindComponentByClass<UCNWhisperOpsComponent>() : nullptr;
		if (!Ops)
		{
			UE_LOG(LogCNHacking, Warning, TEXT("WhisperOps: the player pawn has no CNWhisperOps component"));
		}
		return Ops;
	}

	/** Solo mode switch (GO 7: A2 = by hand only). Shared by every level of the session. */
	static TAutoConsoleVariable<int32> CVarAIWhisper(
		TEXT("CN.Whisper.AI"),
		0,
		TEXT("Solo mode. 1 = while no phone is linked, the AI Whisper loops cameras that are spotting Kaelen and pings enemies hunting him. 0 = off."),
		ECVF_Default);

#if !UE_BUILD_SHIPPING
	static FAutoConsoleCommandWithWorldAndArgs CmdTrace(
		TEXT("CN.Whisper.Trace"),
		TEXT("Sets Whisper's Trace (0-100). 100 starts the reverse hack."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UCNWhisperOpsComponent* Ops = FindOnPlayer(World))
			{
				Ops->DebugSetTrace(Args.Num() > 0 ? FCString::Atof(*Args[0]) : 0.0f);
			}
		}));

	static FAutoConsoleCommandWithWorld CmdReverse(
		TEXT("CN.Whisper.Reverse"),
		TEXT("Starts the reverse hack (counter-hack on the phone)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UCNWhisperOpsComponent* Ops = FindOnPlayer(World))
			{
				Ops->DebugForceReverseHack();
			}
		}));

	static FAutoConsoleCommandWithWorld CmdBlackout(
		TEXT("CN.Whisper.Blackout"),
		TEXT("Starts a blackout right away."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UCNWhisperOpsComponent* Ops = FindOnPlayer(World))
			{
				Ops->DebugForceBlackout();
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdAbility(
		TEXT("CN.Whisper.Ability"),
		TEXT("Runs a Whisper ability as if the phone sent it, on the target nearest to Kaelen: CN.Whisper.Ability <ping|distract|door|loop|abort|counter> [code]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() == 0)
			{
				UE_LOG(LogCNHacking, Warning, TEXT("Usage: CN.Whisper.Ability <ping|distract|door|loop|abort|counter> [code]"));
				return;
			}
			if (UCNWhisperOpsComponent* Ops = FindOnPlayer(World))
			{
				const FCNWhisperAbilityResult Result = Ops->DebugRunAbility(FName(*Args[0]), Args.Num() > 1 ? Args[1] : FString());
				UE_LOG(LogCNHacking, Log, TEXT("WhisperOps: CN.Whisper.Ability %s -> %s %s"),
					*Args[0], Result.bAccepted ? TEXT("ok") : TEXT("denied"), *Result.Reason);
			}
		}));

	static FAutoConsoleCommandWithWorld CmdResetCooldowns(
		TEXT("CN.Whisper.ResetCooldowns"),
		TEXT("Makes every Whisper ability ready now."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UCNWhisperOpsComponent* Ops = FindOnPlayer(World))
			{
				Ops->DebugResetCooldowns();
			}
		}));

	static FAutoConsoleCommandWithWorld CmdStatus(
		TEXT("CN.Whisper.Status"),
		TEXT("Prints link, Trace, solo mode, cooldowns and pings to the Output Log."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UCNWhisperOpsComponent* Ops = FindOnPlayer(World))
			{
				TArray<FString> Lines;
				Ops->DebugDescribe().ParseIntoArrayLines(Lines);
				for (const FString& Line : Lines)
				{
					UE_LOG(LogCNHacking, Display, TEXT("%s"), *Line);
				}
			}
		}));
#endif
}

UCNWhisperOpsComponent::UCNWhisperOpsComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.1f;
}

// -------------------------------------------------------------------------------------------------
// Lifetime
// -------------------------------------------------------------------------------------------------

void UCNWhisperOpsComponent::BeginPlay()
{
	Super::BeginPlay();

	// Dialogue (step 4) works without the phone too.
	if (UCNDialogueSubsystem* Dialogue = UCNDialogueSubsystem::Get(this))
	{
		Dialogue->Configure(DialogueTable, RadioVoiceSound);
	}

	UCNCompanionSubsystem* Subsystem = UCNCompanionSubsystem::Get(this);
	Companion = Subsystem;
	if (!Subsystem)
	{
		UE_LOG(LogCNHacking, Warning, TEXT("WhisperOps: no companion subsystem, abilities disabled"));
		return;
	}

	Subsystem->RegisterWhisperOps(this);
	RemoteIceHandle = Subsystem->OnRemoteRouteIce.AddUObject(this, &UCNWhisperOpsComponent::HandleRemoteRouteIce);
	RemoteEndedHandle = Subsystem->OnRemoteRouteEnded.AddUObject(this, &UCNWhisperOpsComponent::HandleRemoteRouteEnded);

	LinkState = IsPhoneLinked() ? ECNWhisperLinkState::Online : ECNWhisperLinkState::Offline;
	SetTrace(0.0f);
}

void UCNWhisperOpsComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearAllPings();

	if (UCNCompanionSubsystem* Subsystem = GetCompanion())
	{
		Subsystem->OnRemoteRouteIce.Remove(RemoteIceHandle);
		Subsystem->OnRemoteRouteEnded.Remove(RemoteEndedHandle);
		Subsystem->UnregisterWhisperOps(this);
	}
	RemoteIceHandle.Reset();
	RemoteEndedHandle.Reset();
	Companion.Reset();

	Super::EndPlay(EndPlayReason);
}

UCNCompanionSubsystem* UCNWhisperOpsComponent::GetCompanion() const
{
	return Companion.Get();
}

bool UCNWhisperOpsComponent::IsPhoneLinked() const
{
	const UCNCompanionSubsystem* Subsystem = GetCompanion();
	return Subsystem && Subsystem->IsPhoneConnected();
}

void UCNWhisperOpsComponent::Push(const TCHAR* Type, const FString& Text, AActor* Subject) const
{
	if (UCNCompanionSubsystem* Subsystem = GetCompanion())
	{
		Subsystem->PushEvent(FName(Type), Text, Subject);
	}
}

// -------------------------------------------------------------------------------------------------
// Tick: link, Trace, timers, pings
// -------------------------------------------------------------------------------------------------

void UCNWhisperOpsComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const bool bLinked = IsPhoneLinked();
	const UCNCompanionSubsystem* Subsystem = GetCompanion();

	switch (LinkState)
	{
	case ECNWhisperLinkState::Offline:
		if (bLinked)
		{
			SetLinkState(ECNWhisperLinkState::Online);
		}
		DecayTrace(DeltaTime);
		break;

	case ECNWhisperLinkState::Online:
		if (!bLinked)
		{
			SetLinkState(ECNWhisperLinkState::Offline);
		}
		else if (Subsystem && Subsystem->IsRemoteRouteActive())
		{
			AddTrace(RemoteHackTracePerSecond * DeltaTime); // slow hacks get found
		}
		else
		{
			DecayTrace(DeltaTime);
		}
		break;

	case ECNWhisperLinkState::ReverseHack:
		// The trace-back keeps running even if the phone drops: losing the link is not an escape.
		StateTimer -= DeltaTime;
		if (StateTimer <= 0.0f)
		{
			Push(TEXT("counter_timeout"));
			StartBlackout();
		}
		break;

	case ECNWhisperLinkState::Blackout:
		StateTimer -= DeltaTime;
		if (StateTimer <= 0.0f)
		{
			EndBlackout();
		}
		break;
	}

	if (bScanActive && ScanHoldLeft > 0.0f)
	{
		ScanHoldLeft -= DeltaTime;
		if (ScanHoldLeft <= 0.0f)
		{
			NewScanCode();
		}
	}

	TickAI(DeltaTime);

	// Expire pings.
	if (PingedUntil.Num() > 0)
	{
		const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		for (auto It = PingedUntil.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid() || Now >= It.Value())
			{
				SetPingHighlight(It.Key().Get(), false);
				It.RemoveCurrent();
			}
		}
	}
}

void UCNWhisperOpsComponent::SetLinkState(ECNWhisperLinkState NewState)
{
	if (NewState == LinkState) return;

	const ECNWhisperLinkState OldState = LinkState;
	LinkState = NewState;

	UE_LOG(LogCNHacking, Log, TEXT("WhisperOps: link %s -> %s (Trace %.0f)"),
		CNWhisper::LinkStateCode(OldState), CNWhisper::LinkStateCode(NewState), Trace);
	Push(TEXT("link"), CNWhisper::LinkStateCode(NewState));
	OnLinkStateChanged.Broadcast(OldState, NewState);
}

void UCNWhisperOpsComponent::SetTrace(float NewTrace)
{
	Trace = FMath::Clamp(NewTrace, 0.0f, 100.0f);

	const int32 Whole = FMath::FloorToInt(Trace);
	if (Whole != LastBroadcastTrace)
	{
		LastBroadcastTrace = Whole;
		OnTraceChanged.Broadcast(Trace);
	}
}

void UCNWhisperOpsComponent::DecayTrace(float DeltaTime)
{
	if (TraceHoldLeft > 0.0f)
	{
		TraceHoldLeft -= DeltaTime;
		return;
	}

	// Already under the floor (debug command, end of a blackout): stay there, do not climb.
	const float Lowest = FMath::Min(Trace, TraceFloor);
	SetTrace(FMath::Max(Lowest, Trace - TraceDecayPerSecond * DeltaTime));
}

float UCNWhisperOpsComponent::ApplyPendingTrace()
{
	const float Amount = FMath::Max(PendingPrints, PendingAlarmTrace);
	const bool bAlarm = PendingAlarmTrace > PendingPrints;
	PendingPrints = 0.0f;
	PendingAlarmTrace = 0.0f;
	if (Amount <= 0.0f) return 0.0f;

	SetTraceFloor(TraceFloor + Amount);
	AddTrace(Amount);
	UE_LOG(LogCNHacking, Log, TEXT("WhisperOps: %s, Trace +%.0f -> %.0f, floor %.0f"),
		bAlarm ? TEXT("terminal alarm") : TEXT("prints left behind"), Amount, Trace, TraceFloor);
	return Amount;
}

void UCNWhisperOpsComponent::AddTrace(float Amount)
{
	if (Amount <= 0.0f) return;
	if (LinkState == ECNWhisperLinkState::ReverseHack || LinkState == ECNWhisperLinkState::Blackout) return;

	SetTrace(Trace + Amount);
	if (Trace >= 100.0f)
	{
		StartReverseHack();
	}
}

void UCNWhisperOpsComponent::ReduceTrace(float Amount)
{
	if (Amount <= 0.0f) return;
	if (LinkState == ECNWhisperLinkState::ReverseHack || LinkState == ECNWhisperLinkState::Blackout) return;

	SetTraceFloor(TraceFloor - Amount);
	SetTrace(Trace - Amount);
	Push(TEXT("trace_down"), FString::Printf(TEXT("%d"), FMath::RoundToInt(Amount)));
	UE_LOG(LogCNHacking, Log, TEXT("WhisperOps: Kaelen lowered Trace by %.0f -> %.0f"), Amount, Trace);
}

// S8: a terminal scans Kaelen (UCNIdentifyComponent). Whisper cannot stop it, only hold the Trace.

void UCNWhisperOpsComponent::BeginScan(float MaxBPM)
{
	bScanActive = true;
	ScanPercent = 0;
	ScanMaxBPM = MaxBPM;
	NewScanCode();
	Push(TEXT("scan_start"));
}

void UCNWhisperOpsComponent::UpdateScan(int32 Percent, float TraceAmount)
{
	if (!bScanActive) return;

	ScanPercent = Percent;
	if (ScanHoldLeft <= 0.0f)
	{
		AddTrace(TraceAmount);
	}
}

void UCNWhisperOpsComponent::EndScan(const TCHAR* Result)
{
	if (!bScanActive) return;

	bScanActive = false;
	ScanHoldLeft = 0.0f;
	ScanCode.Reset();
	Push(TEXT("scan_end"), Result);
}

void UCNWhisperOpsComponent::NewScanCode()
{
	ScanHoldLeft = 0.0f;
	ScanCode = CNWhisper::MakeCode(ScanCodeLength);
	UE_LOG(LogCNHacking, Log, TEXT("WhisperOps: scan code %s, Trace %.0f"), *ScanCode, Trace);
}

FCNWhisperAbilityResult UCNWhisperOpsComponent::HandleScanCounter(const FString& Code)
{
	if (ScanCode.IsEmpty()) return Deny(TEXT("held"));

	if (Code == ScanCode)
	{
		ScanCode.Reset();
		ScanHoldLeft = ScanHoldSeconds;
		Push(TEXT("scan_hold"), FString::Printf(TEXT("%d"), FMath::RoundToInt(ScanHoldSeconds)));
		UE_LOG(LogCNHacking, Log, TEXT("WhisperOps: scan code right, Trace held at %.0f for %.1f s"), Trace, ScanHoldSeconds);
		return Accept();
	}

	Push(TEXT("counter_fail"));
	AddTrace(ScanFailTrace);
	return Deny(TEXT("wrong"));
}

void UCNWhisperOpsComponent::StartReverseHack()
{
	if (LinkState == ECNWhisperLinkState::ReverseHack || LinkState == ECNWhisperLinkState::Blackout) return;

	SetTrace(100.0f);
	StateTimer = ReverseHackWindow;

	CounterCode = CNWhisper::MakeCode(CounterCodeLength);

	SetLinkState(ECNWhisperLinkState::ReverseHack);
	Push(TEXT("reverse_start"));
	UCNMessageSubsystem::SendHUD(this, LOCTEXT("ReverseHack", "WHISPER: THEY ARE TRACING ME. HOLD ON."), ECNMessageSeverity::Warning, 4.0f);
}

void UCNWhisperOpsComponent::StartBlackout()
{
	CounterCode.Reset();
	StateTimer = BlackoutDuration;

	if (UCNCompanionSubsystem* Subsystem = GetCompanion())
	{
		Subsystem->CancelRemoteRoute();
	}
	ClearAllPings();

	SetLinkState(ECNWhisperLinkState::Blackout);
	Push(TEXT("blackout_start"), FString::Printf(TEXT("%d"), FMath::RoundToInt(BlackoutDuration)));
	UCNMessageSubsystem::SendHUD(this, LOCTEXT("Blackout", "LINK SEVERED. YOU ARE ALONE."), ECNMessageSeverity::Alert, 4.0f);
}

void UCNWhisperOpsComponent::EndBlackout()
{
	StateTimer = 0.0f;
	SetTrace(TraceAfterBlackout);
	SetLinkState(IsPhoneLinked() ? ECNWhisperLinkState::Online : ECNWhisperLinkState::Offline);
	Push(TEXT("blackout_end"));
	UCNMessageSubsystem::SendHUD(this, LOCTEXT("LinkRestored", "WHISPER: LINK RESTORED"), ECNMessageSeverity::Success, 3.0f);
}

void UCNWhisperOpsComponent::DebugSetTrace(float NewTrace)
{
	if (LinkState == ECNWhisperLinkState::ReverseHack || LinkState == ECNWhisperLinkState::Blackout) return;
	SetTrace(NewTrace);
	if (Trace >= 100.0f)
	{
		StartReverseHack();
	}
}

void UCNWhisperOpsComponent::DebugForceReverseHack()
{
	if (LinkState == ECNWhisperLinkState::Blackout) return;
	StartReverseHack();
}

void UCNWhisperOpsComponent::DebugForceBlackout()
{
	if (LinkState == ECNWhisperLinkState::Blackout) return;
	StartBlackout();
}

// -------------------------------------------------------------------------------------------------
// Remote Signal Route feedback
// -------------------------------------------------------------------------------------------------

void UCNWhisperOpsComponent::HandleRemoteRouteIce()
{
	AddTrace(RemoteIceTrace);
}

void UCNWhisperOpsComponent::HandleRemoteRouteEnded(bool bBreached)
{
	UCNMessageSubsystem::SendHUD(this,
		bBreached ? LOCTEXT("RemoteBreached", "WHISPER: DOOR IS OPEN. MOVE.") : LOCTEXT("RemoteAborted", "WHISPER: I LOST THE DOOR."),
		bBreached ? ECNMessageSeverity::Success : ECNMessageSeverity::Warning, 3.0f);
}

// -------------------------------------------------------------------------------------------------
// Abilities
// -------------------------------------------------------------------------------------------------

const FCNWhisperAbilityRow* UCNWhisperOpsComponent::FindAbility(FName Ability) const
{
	if (AbilityTable)
	{
		if (const FCNWhisperAbilityRow* Row = AbilityTable->FindRow<FCNWhisperAbilityRow>(Ability, TEXT("WhisperOps"), false))
		{
			return Row;
		}
	}
	return CNWhisper::Defaults().Find(Ability);
}

TArray<FName> UCNWhisperOpsComponent::GetPhoneAbilities() const
{
	TArray<FName> Names;
	for (const TPair<FName, FCNWhisperAbilityRow>& Pair : CNWhisper::Defaults())
	{
		if (!CNWhisper::IsHiddenAbility(Pair.Key))
		{
			Names.Add(Pair.Key);
		}
	}
	if (AbilityTable)
	{
		for (const FName& RowName : AbilityTable->GetRowNames())
		{
			if (!CNWhisper::IsHiddenAbility(RowName))
			{
				Names.AddUnique(RowName);
			}
		}
	}
	return Names;
}

float UCNWhisperOpsComponent::GetCooldownLeft(FName Ability) const
{
	const double* Ready = ReadyAt.Find(Ability);
	const UWorld* World = GetWorld();
	if (!Ready || !World) return 0.0f;
	return FMath::Max(0.0f, static_cast<float>(*Ready - World->GetTimeSeconds()));
}

FCNWhisperAbilityResult UCNWhisperOpsComponent::Accept() const
{
	FCNWhisperAbilityResult Result;
	Result.bAccepted = true;
	return Result;
}

FCNWhisperAbilityResult UCNWhisperOpsComponent::Deny(const TCHAR* Reason) const
{
	FCNWhisperAbilityResult Result;
	Result.Reason = Reason;
	return Result;
}

FCNWhisperAbilityResult UCNWhisperOpsComponent::HandleAbility(const FCNWhisperAbilityRequest& Request)
{
	const FCNWhisperAbilityRow* Row = FindAbility(Request.Ability);
	if (!Row) return Deny(TEXT("unknown"));
	if (!Row->bEnabled) return Deny(TEXT("unavailable"));
	if (LinkState == ECNWhisperLinkState::Blackout) return Deny(TEXT("blackout"));

	// Counter-hack: only meaningful while being traced, or while a terminal scans Kaelen.
	if (Request.Ability == CNWhisper::Counter)
	{
		return HandleCounter(Request.Arg);
	}

	if (LinkState == ECNWhisperLinkState::ReverseHack) return Deny(TEXT("reverse"));

	UCNCompanionSubsystem* Subsystem = GetCompanion();

	// Abort her own remote route.
	if (Request.Ability == CNWhisper::Abort)
	{
		if (!Subsystem || !Subsystem->IsRemoteRouteActive()) return Deny(TEXT("nohack"));
		Subsystem->CancelRemoteRoute();
		return Accept();
	}

	if (GetCooldownLeft(Request.Ability) > 0.0f) return Deny(TEXT("cooldown"));

	// Resolve and validate the target.
	AActor* Target = Request.Target;
	FVector Location = Request.Location;
	switch (CNWhisper::EffectiveTarget(Request.Ability, *Row))
	{
	case ECNWhisperTarget::Enemy:
	{
		if (!CNWhisper::IsLiveEnemy(Target)) return Deny(TEXT("target"));
		Location = Target->GetActorLocation();
		break;
	}
	case ECNWhisperTarget::Terminal:
	{
		const ATerminal* Terminal = Cast<ATerminal>(Target);
		if (!Terminal) return Deny(TEXT("target"));
		if (Terminal->bIsHacked) return Deny(TEXT("hacked"));
		Location = Target->GetActorLocation();
		break;
	}
	case ECNWhisperTarget::Camera:
	{
		const ACNSecurityCamera* Camera = Cast<ACNSecurityCamera>(Target);
		if (!Camera || Camera->GetCameraState() == ECNCameraState::Disabled) return Deny(TEXT("target"));
		if (Camera->IsLooped()) return Deny(TEXT("looped"));
		Location = Target->GetActorLocation();
		break;
	}
	case ECNWhisperTarget::Point:
		if (Target)
		{
			Location = Target->GetActorLocation();
		}
		else if (!Request.bHasLocation)
		{
			return Deny(TEXT("target"));
		}
		break;
	default:
		break;
	}

	// Run it.
	if (Request.Ability == CNWhisper::Ping)
	{
		PingEnemy(Target, Row->Duration);
	}
	else if (Request.Ability == CNWhisper::Distract)
	{
		// The noise is attributed to Kaelen's pawn: AI perception drops stimuli without a source actor.
		// The AI investigates the stimulus location, not the instigator.
		UAISense_Hearing::ReportNoiseEvent(GetWorld(), Location, 1.0f, GetOwner(), Row->Range, FName("WhisperDistract"));
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("Distract", "WHISPER: MAKING SOME NOISE FOR YOU."), ECNMessageSeverity::Info, 2.5f);
	}
	else if (Request.Ability == CNWhisper::Door)
	{
		FString Reason;
		if (!Subsystem || !Subsystem->StartRemoteRoute(Cast<ATerminal>(Target), Reason))
		{
			return Deny(Subsystem ? *Reason : TEXT("unavailable"));
		}
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("Door", "WHISPER: WORKING ON THAT DOOR. KEEP YOUR HEAD DOWN."), ECNMessageSeverity::Info, 3.0f);
	}
	else if (Request.Ability == CNWhisper::Loop)
	{
		ACNSecurityCamera* Camera = Cast<ACNSecurityCamera>(Target);
		if (!Camera || !Camera->StartLoop(Row->Duration)) return Deny(TEXT("target"));
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("LoopStarted", "WHISPER: CAMERA IS ON A LOOP. GO."), ECNMessageSeverity::Info, 3.0f);
	}
	// Any other row: validated here, implemented in Blueprint through OnWhisperAbilityUsed.

	// The AI Whisper (solo mode) waits longer and is never traced.
	if (const UWorld* World = GetWorld())
	{
		ReadyAt.Add(Request.Ability, World->GetTimeSeconds() + Row->Cooldown * (bRunningAI ? AICooldownMultiplier : 1.0f));
	}
	if (!bRunningAI)
	{
		AddTrace(Row->TraceCost);
	}

	OnWhisperAbilityUsed.Broadcast(Request.Ability, Target, Location);
	return Accept();
}

FCNWhisperAbilityResult UCNWhisperOpsComponent::HandleCounter(const FString& Code)
{
	if (LinkState != ECNWhisperLinkState::ReverseHack)
	{
		return bScanActive ? HandleScanCounter(Code) : Deny(TEXT("noreverse"));
	}

	if (Code == CounterCode)
	{
		CounterCode.Reset();
		StateTimer = 0.0f;
		SetTrace(TraceAfterCounter);
		SetLinkState(IsPhoneLinked() ? ECNWhisperLinkState::Online : ECNWhisperLinkState::Offline);
		Push(TEXT("counter_ok"));
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("CounterOk", "WHISPER: SHOOK THEM OFF."), ECNMessageSeverity::Success, 3.0f);
		return Accept();
	}

	StateTimer -= CounterFailPenalty;
	Push(TEXT("counter_fail"));
	return Deny(TEXT("wrong"));
}

// -------------------------------------------------------------------------------------------------
// AI Whisper (solo mode, step 7)
// -------------------------------------------------------------------------------------------------

void UCNWhisperOpsComponent::SetAIWhisperEnabled(bool bEnabled)
{
	// SetByConsole, not SetByCode: a menu toggle must still work after someone typed CN.Whisper.AI.
	CNWhisper::CVarAIWhisper->Set(bEnabled ? 1 : 0, ECVF_SetByConsole);
}

bool UCNWhisperOpsComponent::IsAIWhisperEnabled()
{
	return CNWhisper::CVarAIWhisper.GetValueOnGameThread() != 0;
}

bool UCNWhisperOpsComponent::IsAIWhisperActive() const
{
	// Offline = no phone polling (Online, ReverseHack and Blackout all leave the AI quiet).
	return IsAIWhisperEnabled() && LinkState == ECNWhisperLinkState::Offline;
}

void UCNWhisperOpsComponent::TickAI(float DeltaTime)
{
	const bool bActive = IsAIWhisperActive();
	if (bActive != bAIWasActive)
	{
		bAIWasActive = bActive;
		AIThinkLeft = AIThinkInterval;
		UE_LOG(LogCNHacking, Log, TEXT("WhisperOps: AI Whisper %s"), bActive ? TEXT("active (solo mode, no phone)") : TEXT("idle"));
		if (bActive)
		{
			UCNMessageSubsystem::SendHUD(this, LOCTEXT("AIOn", "WHISPER: NO PHONE ON THIS LINE. I'LL WATCH THE FEEDS MYSELF."), ECNMessageSeverity::Info, 3.0f);
		}
		OnAIWhisperChanged.Broadcast(bActive);
	}
	if (!bActive) return;

	AIThinkLeft -= DeltaTime;
	if (AIThinkLeft > 0.0f) return;
	AIThinkLeft = AIThinkInterval;

	// A camera about to raise the alarm matters more than a mark on a guard.
	if (!AITryLoop())
	{
		AITryPing();
	}
}

bool UCNWhisperOpsComponent::AITryLoop()
{
	const FCNWhisperAbilityRow* Row = FindAbility(CNWhisper::Loop);
	if (!Row || !Row->bEnabled || GetCooldownLeft(CNWhisper::Loop) > 0.0f) return false;

	ACNSecurityCamera* Best = nullptr;
	float BestDetection = AILoopDetection;
	for (TActorIterator<ACNSecurityCamera> It(GetWorld()); It; ++It)
	{
		ACNSecurityCamera* Camera = *It;
		if (!Camera || !Camera->bAllowAILoop) continue;
		const ECNCameraState State = Camera->GetCameraState();
		if (State != ECNCameraState::Suspicious && State != ECNCameraState::Alert) continue;
		if (Camera->GetDetection() >= BestDetection)
		{
			Best = Camera;
			BestDetection = Camera->GetDetection();
		}
	}
	return Best && RunAIAbility(CNWhisper::Loop, Best).bAccepted;
}

bool UCNWhisperOpsComponent::AITryPing()
{
	const FCNWhisperAbilityRow* Row = FindAbility(CNWhisper::Ping);
	const AActor* Owner = GetOwner();
	if (!Row || !Row->bEnabled || !Owner || GetCooldownLeft(CNWhisper::Ping) > 0.0f) return false;

	APawn* Best = nullptr;
	double BestDistSq = FMath::Square(static_cast<double>(AIPingRange));
	for (TActorIterator<AStateAIController> It(GetWorld()); It; ++It)
	{
		AStateAIController* Controller = *It;
		APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
		if (!Pawn || Controller->IsPawnIncapacitated() || IsEnemyPinged(Pawn)) continue;
		if (!Controller->TargetPlayer && !Controller->bSuspectAttention) continue;
		const double DistSq = FVector::DistSquared(Pawn->GetActorLocation(), Owner->GetActorLocation());
		if (DistSq <= BestDistSq)
		{
			Best = Pawn;
			BestDistSq = DistSq;
		}
	}
	return Best && RunAIAbility(CNWhisper::Ping, Best).bAccepted;
}

FCNWhisperAbilityResult UCNWhisperOpsComponent::RunAIAbility(FName Ability, AActor* Target)
{
	FCNWhisperAbilityRequest Request;
	Request.Ability = Ability;
	Request.Target = Target;
	UCNCompanionSubsystem* Subsystem = GetCompanion();
	Request.TargetId = Subsystem ? Subsystem->GetMapId(Target) : INDEX_NONE;

	FCNWhisperAbilityResult Result;
	{
		TGuardValue<bool> AIGuard(bRunningAI, true);
		Result = HandleAbility(Request);
	}

	if (Result.bAccepted)
	{
		AILastAbility = Ability;
		AILastTarget = Target;
		AILastTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		// Same event as a phone ability, so the same Dialogue.Event.ability.<name> lines play.
		Push(TEXT("ability"), Ability.ToString(), Target);
	}
	UE_LOG(LogCNHacking, Log, TEXT("WhisperOps: AI %s on %s -> %s %s"),
		*Ability.ToString(), *GetNameSafe(Target), Result.bAccepted ? TEXT("ok") : TEXT("denied"), *Result.Reason);
	return Result;
}

AActor* UCNWhisperOpsComponent::FindNearestTarget(ECNWhisperTarget Kind) const
{
	const AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!Owner || !World) return nullptr;

	const FVector From = Owner->GetActorLocation();
	AActor* Best = nullptr;
	double BestDistSq = TNumericLimits<double>::Max();
	auto Consider = [&](AActor* Candidate)
	{
		const double DistSq = FVector::DistSquared(Candidate->GetActorLocation(), From);
		if (DistSq < BestDistSq)
		{
			Best = Candidate;
			BestDistSq = DistSq;
		}
	};

	switch (Kind)
	{
	case ECNWhisperTarget::Enemy:
		for (TActorIterator<AStateAIController> It(World); It; ++It)
		{
			APawn* Pawn = It->GetPawn();
			if (Pawn && !It->IsPawnIncapacitated()) Consider(Pawn);
		}
		for (TActorIterator<ACNPatrolDrone> It(World); It; ++It)
		{
			Consider(*It);
		}
		break;
	case ECNWhisperTarget::Terminal:
		for (TActorIterator<ATerminal> It(World); It; ++It)
		{
			if (!It->bIsHacked) Consider(*It);
		}
		break;
	case ECNWhisperTarget::Camera:
		for (TActorIterator<ACNSecurityCamera> It(World); It; ++It)
		{
			if (It->GetCameraState() != ECNCameraState::Disabled && !It->IsLooped()) Consider(*It);
		}
		break;
	default:
		break;
	}
	return Best;
}

FCNWhisperAbilityResult UCNWhisperOpsComponent::DebugRunAbility(FName Ability, const FString& Arg)
{
	const FCNWhisperAbilityRow* Row = FindAbility(Ability);
	if (!Row) return Deny(TEXT("unknown"));

	FCNWhisperAbilityRequest Request;
	Request.Ability = Ability;
	Request.Arg = Arg;
	const ECNWhisperTarget Kind = CNWhisper::EffectiveTarget(Ability, *Row);
	if (Kind == ECNWhisperTarget::Point)
	{
		// A spot six metres in front of Kaelen.
		if (const AActor* Owner = GetOwner())
		{
			Request.Location = Owner->GetActorLocation() + Owner->GetActorForwardVector() * 600.0f;
			Request.bHasLocation = true;
		}
	}
	else if (Kind != ECNWhisperTarget::None)
	{
		Request.Target = FindNearestTarget(Kind);
		if (!Request.Target) return Deny(TEXT("target"));
	}
	UCNCompanionSubsystem* Subsystem = GetCompanion();
	Request.TargetId = (Subsystem && Request.Target) ? Subsystem->GetMapId(Request.Target) : INDEX_NONE;

	const FCNWhisperAbilityResult Result = HandleAbility(Request);
	Push(Result.bAccepted ? TEXT("ability") : TEXT("ability_denied"), Ability.ToString(), Request.Target);
	return Result;
}

void UCNWhisperOpsComponent::DebugResetCooldowns()
{
	ReadyAt.Reset();
	UE_LOG(LogCNHacking, Log, TEXT("WhisperOps: cooldowns reset"));
}

FString UCNWhisperOpsComponent::DebugDescribe() const
{
	FString Out = FString::Printf(TEXT("WhisperOps: link %s, Trace %.1f (floor %.0f), phone %s\n"),
		CNWhisper::LinkStateCode(LinkState), Trace, TraceFloor, IsPhoneLinked() ? TEXT("linked") : TEXT("none"));
	Out += FString::Printf(TEXT("  Solo mode (CN.Whisper.AI): %s, AI %s\n"),
		IsAIWhisperEnabled() ? TEXT("on") : TEXT("off"), IsAIWhisperActive() ? TEXT("acting") : TEXT("idle"));
	for (const FName& Name : GetPhoneAbilities())
	{
		const float Left = GetCooldownLeft(Name);
		Out += Left > 0.0f
			? FString::Printf(TEXT("  %s: %.1f s\n"), *Name.ToString(), Left)
			: FString::Printf(TEXT("  %s: ready\n"), *Name.ToString());
	}
	Out += FString::Printf(TEXT("  Pinged enemies: %d"), PingedUntil.Num());
	if (!AILastAbility.IsNone())
	{
		const UWorld* World = GetWorld();
		Out += FString::Printf(TEXT("\n  Last AI action: %s on %s, %.1f s ago"), *AILastAbility.ToString(),
			*GetNameSafe(AILastTarget.Get()), World ? World->GetTimeSeconds() - AILastTime : 0.0);
	}
	return Out;
}

// -------------------------------------------------------------------------------------------------
// Ping
// -------------------------------------------------------------------------------------------------

void UCNWhisperOpsComponent::PingEnemy(AActor* Enemy, float Duration)
{
	const UWorld* World = GetWorld();
	if (!Enemy || !World) return;

	const float Seconds = FMath::Max(0.5f, Duration);
	PingedUntil.Add(Enemy, World->GetTimeSeconds() + Seconds);
	SetPingHighlight(Enemy, true);

	OnEnemyPinged.Broadcast(Enemy, Seconds);
	UCNMessageSubsystem::SendHUD(this, LOCTEXT("Pinged", "WHISPER: TARGET MARKED"), ECNMessageSeverity::Info, 2.0f);
}

void UCNWhisperOpsComponent::SetPingHighlight(AActor* Enemy, bool bOn) const
{
	if (!Enemy) return;

	TArray<UPrimitiveComponent*> Primitives;
	Enemy->GetComponents<UPrimitiveComponent>(Primitives);
	for (UPrimitiveComponent* Primitive : Primitives)
	{
		Primitive->SetRenderCustomDepth(bOn);
		if (bOn)
		{
			Primitive->SetCustomDepthStencilValue(PingStencilValue);
		}
	}
}

void UCNWhisperOpsComponent::ClearAllPings()
{
	for (const TPair<TWeakObjectPtr<AActor>, double>& Pair : PingedUntil)
	{
		SetPingHighlight(Pair.Key.Get(), false);
	}
	PingedUntil.Reset();
}

bool UCNWhisperOpsComponent::IsEnemyPinged(const AActor* Enemy) const
{
	if (!Enemy) return false;
	const double* Until = PingedUntil.Find(TWeakObjectPtr<AActor>(const_cast<AActor*>(Enemy)));
	const UWorld* World = GetWorld();
	return Until && World && World->GetTimeSeconds() < *Until;
}

// -------------------------------------------------------------------------------------------------
// /state
// -------------------------------------------------------------------------------------------------

void UCNWhisperOpsComponent::WriteStateJson(const TSharedRef<FJsonObject>& Out) const
{
	Out->SetStringField(TEXT("link"), CNWhisper::LinkStateCode(LinkState));
	Out->SetNumberField(TEXT("trace"), FMath::FloorToInt(Trace));

	const bool bTimed = LinkState == ECNWhisperLinkState::ReverseHack || LinkState == ECNWhisperLinkState::Blackout;
	Out->SetNumberField(TEXT("timer"), bTimed ? CNWhisper::Round1(FMath::Max(0.0f, StateTimer)) : 0.0);
	Out->SetNumberField(TEXT("window"), LinkState == ECNWhisperLinkState::Blackout ? BlackoutDuration : ReverseHackWindow);
	if (LinkState == ECNWhisperLinkState::ReverseHack)
	{
		Out->SetStringField(TEXT("code"), CounterCode);
	}
	else if (bScanActive && LinkState != ECNWhisperLinkState::Blackout)
	{
		const TSharedRef<FJsonObject> ScanJson = MakeShared<FJsonObject>();
		ScanJson->SetNumberField(TEXT("pct"), ScanPercent);
		ScanJson->SetNumberField(TEXT("limit"), FMath::RoundToInt(ScanMaxBPM));
		ScanJson->SetNumberField(TEXT("hold"), CNWhisper::Round1(FMath::Max(0.0f, ScanHoldLeft)));
		ScanJson->SetStringField(TEXT("code"), ScanCode);
		Out->SetObjectField(TEXT("scan"), ScanJson);
	}

	TArray<TSharedPtr<FJsonValue>> AbilitiesJson;
	for (const FName& Name : GetPhoneAbilities())
	{
		const FCNWhisperAbilityRow* Row = FindAbility(Name);
		if (!Row) continue;

		const TSharedRef<FJsonObject> AbilityJson = MakeShared<FJsonObject>();
		AbilityJson->SetStringField(TEXT("name"), Name.ToString());
		AbilityJson->SetStringField(TEXT("label"), Row->Label.IsEmpty() ? Name.ToString().ToUpper() : Row->Label.ToString());
		AbilityJson->SetStringField(TEXT("target"), CNWhisper::TargetCode(CNWhisper::EffectiveTarget(Name, *Row)));
		AbilityJson->SetNumberField(TEXT("cost"), FMath::RoundToInt(Row->TraceCost));
		AbilityJson->SetNumberField(TEXT("cd"), CNWhisper::Round1(Row->Cooldown));
		AbilityJson->SetNumberField(TEXT("left"), CNWhisper::Round1(GetCooldownLeft(Name)));
		AbilityJson->SetBoolField(TEXT("on"), Row->bEnabled);
		AbilitiesJson.Add(MakeShared<FJsonValueObject>(AbilityJson));
	}
	Out->SetArrayField(TEXT("abilities"), AbilitiesJson);
}

#undef LOCTEXT_NAMESPACE
