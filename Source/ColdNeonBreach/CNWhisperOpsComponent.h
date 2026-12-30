// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/DataTable.h"
#include "CNCompanionSubsystem.h"
#include "CNWhisperOpsComponent.generated.h"

class FJsonObject;
class ATerminal;
class UCNCompanionSubsystem;
class USoundBase;

/** State of the radio link between Kaelen (PC) and Whisper (phone). */
UENUM(BlueprintType)
enum class ECNWhisperLinkState : uint8
{
	/** No phone polling. Trace decays. With solo mode on (CN.Whisper.AI 1) the AI Whisper acts (step 7). */
	Offline,
	/** Phone linked, abilities available. */
	Online,
	/** Trace hit 100: the system is tracing Whisper back. She has a short window to counter-hack. */
	ReverseHack,
	/** Counter-hack failed: phone dark, radio cut, Kaelen alone until it ends. */
	Blackout
};

/** What an ability needs from the phone. */
UENUM(BlueprintType)
enum class ECNWhisperTarget : uint8
{
	None,
	/** An enemy from GET /map (?target=<id>). */
	Enemy,
	/** A terminal from GET /map (?target=<id>). */
	Terminal,
	/** A world point (?x=&y=), or any map actor's position (?target=<id>). */
	Point,
	/** A security camera from GET /map (?target=<id>). */
	Camera
};

/**
 * Tuning of one Whisper ability. Row name = ability name sent by the phone ("ping", "distract", "door", "loop").
 * "loop" always targets a camera (a row left on Target None is read as Camera).
 * Rows missing from the DataTable fall back to the built-in defaults. Rows with a name C++ does not know are
 * still validated (cooldown, Trace, target) and then handed to Blueprint through OnWhisperAbilityUsed.
 */
USTRUCT(BlueprintType)
struct FCNWhisperAbilityRow : public FTableRowBase
{
	GENERATED_BODY()

	/** Button text on the phone. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper")
	FText Label;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper")
	ECNWhisperTarget Target = ECNWhisperTarget::None;

	/** Seconds before the ability can be used again (game time). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper", meta = (ClampMin = "0"))
	float Cooldown = 10.0f;

	/** Trace added on use (0-100 scale). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper", meta = (ClampMin = "0"))
	float TraceCost = 10.0f;

	/** Effect length in seconds (ping mark, camera loop). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper", meta = (ClampMin = "0"))
	float Duration = 0.0f;

	/** Effect radius in cm (distract: how far the noise carries). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper", meta = (ClampMin = "0"))
	float Range = 0.0f;

	/** Off = shown greyed out on the phone and refused. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper")
	bool bEnabled = true;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCNWhisperLinkStateChanged, ECNWhisperLinkState, OldState, ECNWhisperLinkState, NewState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCNWhisperTraceChanged, float, Trace);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnCNWhisperAbilityUsed, FName, Ability, AActor*, Target, FVector, Location);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCNWhisperEnemyPinged, AActor*, Enemy, float, Duration);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCNWhisperAIChanged, bool, bActive);

/**
 * Whisper Ops gameplay (GDD 12, step 2). Add to the player pawn (SandboxCharacter_Mover).
 *
 * Owns the abilities the phone player (Whisper) can run through POST /ability, their cooldowns, and
 * the Trace meter: every ability raises Trace, a slow or ICE-hitting remote hack raises it more.
 * At 100 the system reverse-hacks her: the phone gets a short counter-hack (enter the shown code).
 * Success drops Trace to TraceAfterCounter; failure (timeout) is a Blackout: phone dark, radio cut,
 * remote hack aborted. Kaelen can lower Trace with ReduceTrace (junction box splice, relay node).
 *
 * The companion subsystem stays the transport: this component binds its WhisperAbilityHandler and
 * adds the "whisper" block to GET /state.
 *
 * Solo mode (step 7, GO A2/B1): switched on by hand only (console CN.Whisper.AI 1, a menu calling
 * SetAIWhisperEnabled, or [ConsoleVariables] CN.Whisper.AI=1). While no phone is linked, the AI Whisper
 * loops a camera whose detection meter on Kaelen passes AILoopDetection and pings the nearest enemy that
 * is suspicious of or hunting him within AIPingRange. It uses the same abilities, events and dialogue as
 * the phone, with cooldowns x AICooldownMultiplier and no Trace. A linked phone always takes over.
 * Gameplay Debugger: category "Whisper" (apostrophe key, then its number).
 */
UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class COLDNEONBREACH_API UCNWhisperOpsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCNWhisperOpsComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// --- Tuning ---

	/** Optional DT_WhisperAbilities (row struct FCNWhisperAbilityRow). Missing rows use the built-in defaults. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Whisper|Abilities")
	TObjectPtr<UDataTable> AbilityTable = nullptr;

	/** DT_Dialogue (row struct FCNDialogueRow): Kaelen / Whisper lines for UCNDialogueSubsystem (step 4). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Whisper|Dialogue")
	TObjectPtr<UDataTable> DialogueTable = nullptr;

	/** MS_RadioVoice: MetaSound Source with inputs Voice (WaveAsset), Static, Interference (Float), Cut (Bool). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Whisper|Dialogue")
	TObjectPtr<USoundBase> RadioVoiceSound = nullptr;

	/** Trace lost per second while no remote hack runs. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper|Trace", meta = (ClampMin = "0"))
	float TraceDecayPerSecond = 1.0f;

	/** Trace gained per second while Whisper runs a remote Signal Route (slow hacks get found). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper|Trace", meta = (ClampMin = "0"))
	float RemoteHackTracePerSecond = 2.0f;

	/** Trace gained when her remote Signal Route touches ICE. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper|Trace", meta = (ClampMin = "0"))
	float RemoteIceTrace = 15.0f;

	/** Seconds Whisper has to counter-hack once Trace hits 100. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper|Trace", meta = (ClampMin = "2"))
	float ReverseHackWindow = 9.0f;

	/** Digits (1-4) in the counter-hack code. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper|Trace", meta = (ClampMin = "3", ClampMax = "8"))
	int32 CounterCodeLength = 5;

	/** Seconds taken off the counter-hack window for a wrong code. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper|Trace", meta = (ClampMin = "0"))
	float CounterFailPenalty = 1.5f;

	/** Trace after a successful counter-hack. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper|Trace", meta = (ClampMin = "0", ClampMax = "99"))
	float TraceAfterCounter = 50.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper|Trace", meta = (ClampMin = "1"))
	float BlackoutDuration = 20.0f;

	/** S8: digits (1-4) of the code she enters while a terminal scans Kaelen (IDENTIFY). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper|Trace", meta = (ClampMin = "3", ClampMax = "8"))
	int32 ScanCodeLength = 4;

	/** S8: the right code stops the Trace of the scan for this long. Then comes a new code. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper|Trace", meta = (ClampMin = "0.5", Units = "s"))
	float ScanHoldSeconds = 5.0f;

	/** S8: Trace added by a wrong code during the scan. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper|Trace", meta = (ClampMin = "0"))
	float ScanFailTrace = 5.0f;

	/** Trace when the link comes back after a blackout. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper|Trace", meta = (ClampMin = "0", ClampMax = "99"))
	float TraceAfterBlackout = 30.0f;

	/** Custom depth stencil written on pinged enemies (for an outline post-process material). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper|Abilities", meta = (ClampMin = "0", ClampMax = "255"))
	int32 PingStencilValue = 2;

	// --- AI Whisper (solo mode, step 7) ---

	/** Seconds between AI Whisper decisions. [TUNE] */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper|AI", meta = (ClampMin = "0.1"))
	float AIThinkInterval = 0.5f;

	/** The AI loops a camera once its detection meter on Kaelen reaches this (0-1). [TUNE] */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper|AI", meta = (ClampMin = "0", ClampMax = "1"))
	float AILoopDetection = 0.4f;

	/** The AI pings the nearest enemy suspicious of or hunting Kaelen within this distance (cm). [TUNE] */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper|AI", meta = (ClampMin = "0"))
	float AIPingRange = 2000.0f;

	/** AI cooldowns are the ability's cooldown times this. [TUNE] */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Whisper|AI", meta = (ClampMin = "1"))
	float AICooldownMultiplier = 1.5f;

	// --- Events (Blueprint: HUD, radio, VFX) ---

	UPROPERTY(BlueprintAssignable, Category = "Whisper")
	FOnCNWhisperLinkStateChanged OnLinkStateChanged;

	/** Fired when the whole-number Trace changes. */
	UPROPERTY(BlueprintAssignable, Category = "Whisper")
	FOnCNWhisperTraceChanged OnTraceChanged;

	/** Fired after any accepted ability. Abilities C++ does not implement (custom DataTable rows) only do this. */
	UPROPERTY(BlueprintAssignable, Category = "Whisper")
	FOnCNWhisperAbilityUsed OnWhisperAbilityUsed;

	/** Fired when Whisper marks an enemy (HUD marker). The outline uses PingStencilValue. */
	UPROPERTY(BlueprintAssignable, Category = "Whisper")
	FOnCNWhisperEnemyPinged OnEnemyPinged;

	/** Fired when the AI Whisper starts or stops acting (HUD: "WHISPER (AUTO)"). */
	UPROPERTY(BlueprintAssignable, Category = "Whisper|AI")
	FOnCNWhisperAIChanged OnAIWhisperChanged;

	// --- Queries / co-op ---

	UFUNCTION(BlueprintPure, Category = "Whisper")
	ECNWhisperLinkState GetLinkState() const { return LinkState; }

	/** 0-100. */
	UFUNCTION(BlueprintPure, Category = "Whisper")
	float GetTrace() const { return Trace; }

	/** Kaelen helps: junction box splice, relay node. */
	UFUNCTION(BlueprintCallable, Category = "Whisper")
	void ReduceTrace(float Amount);

	/** Raises Trace (ignored during reverse hack and blackout). Reaching 100 starts the reverse hack. */
	UFUNCTION(BlueprintCallable, Category = "Whisper")
	void AddTrace(float Amount);

	/** Trace does not decay below this. ReduceTrace lowers it too. */
	UFUNCTION(BlueprintPure, Category = "Whisper")
	float GetTraceFloor() const { return TraceFloor; }

	void SetTraceFloor(float NewFloor) { TraceFloor = FMath::Clamp(NewFloor, 0.0f, 99.0f); }

	/** S10: Kaelen's prints on a terminal of this zone, set by ACNPrintWipe. 0 = wiped. */
	void SetPendingPrints(float TraceAmount) { PendingPrints = FMath::Max(0.0f, TraceAmount); }

	/** S8: a terminal raised the alarm on Kaelen. Wiping the prints does not help against it. */
	void SetPendingAlarmTrace(float TraceAmount) { PendingAlarmTrace = FMath::Max(0.0f, TraceAmount); }

	/** At the next checkpoint the prints or the alarm, whichever is higher, become Trace and raise the floor. Returns the amount. */
	float ApplyPendingTrace();

	/** S8: no decay for this long. Repeated while a terminal scans Kaelen. */
	void HoldTraceDecay(float Seconds) { TraceHoldLeft = FMath::Max(TraceHoldLeft, Seconds); }

	/** S8: a terminal starts to scan Kaelen. The phone shows his pulse against MaxBPM and a code that holds the Trace. */
	void BeginScan(float MaxBPM);

	/** S8: every tick of the scan. TraceAmount is dropped while a right code holds the Trace. */
	void UpdateScan(int32 Percent, float TraceAmount);

	/** S8: Result (passed, failed, cut) goes to the phone. */
	void EndScan(const TCHAR* Result);

	UFUNCTION(BlueprintPure, Category = "Whisper")
	bool IsEnemyPinged(const AActor* Enemy) const;

	/** Solo mode switch for the whole session (same as console CN.Whisper.AI 0/1). For a menu toggle. */
	UFUNCTION(BlueprintCallable, Category = "Whisper|AI")
	static void SetAIWhisperEnabled(bool bEnabled);

	UFUNCTION(BlueprintPure, Category = "Whisper|AI")
	static bool IsAIWhisperEnabled();

	/** True while the AI Whisper is acting: solo mode on and no phone linked (not in reverse hack / blackout). */
	UFUNCTION(BlueprintPure, Category = "Whisper|AI")
	bool IsAIWhisperActive() const;

	/** POST /ability handler (bound by RegisterWhisperOps). */
	FCNWhisperAbilityResult HandleAbility(const FCNWhisperAbilityRequest& Request);

	/** Writes the "whisper" block of GET /state. */
	void WriteStateJson(const TSharedRef<FJsonObject>& Out) const;

	/** Debug (console CN.Whisper.Trace / Reverse / Blackout / Ability / ResetCooldowns / Status). */
	void DebugSetTrace(float NewTrace);
	void DebugForceReverseHack();
	void DebugForceBlackout();
	/** Runs an ability as if the phone sent it, on the target nearest to Kaelen. Arg = counter-hack code. */
	FCNWhisperAbilityResult DebugRunAbility(FName Ability, const FString& Arg);
	void DebugResetCooldowns();
	/** Multi-line status for the Output Log. */
	FString DebugDescribe() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** Row for an ability: DataTable first, then built-in defaults. Null if unknown. */
	const FCNWhisperAbilityRow* FindAbility(FName Ability) const;
	/** Abilities shown on the phone, in display order. */
	TArray<FName> GetPhoneAbilities() const;
	float GetCooldownLeft(FName Ability) const;

	FCNWhisperAbilityResult HandleCounter(const FString& Code);
	FCNWhisperAbilityResult HandleScanCounter(const FString& Code);
	void NewScanCode();
	FCNWhisperAbilityResult Accept() const;
	FCNWhisperAbilityResult Deny(const TCHAR* Reason) const;

	void SetLinkState(ECNWhisperLinkState NewState);
	void SetTrace(float NewTrace);
	void DecayTrace(float DeltaTime);
	void StartReverseHack();
	void StartBlackout();
	void EndBlackout();

	void PingEnemy(AActor* Enemy, float Duration);
	void SetPingHighlight(AActor* Enemy, bool bOn) const;
	void ClearAllPings();

	void HandleRemoteRouteIce();
	void HandleRemoteRouteEnded(bool bBreached);

	// --- AI Whisper ---
	void TickAI(float DeltaTime);
	bool AITryLoop();
	bool AITryPing();
	FCNWhisperAbilityResult RunAIAbility(FName Ability, AActor* Target);
	/** Nearest valid target of that kind to Kaelen, or null. */
	AActor* FindNearestTarget(ECNWhisperTarget Kind) const;

	UCNCompanionSubsystem* GetCompanion() const;
	bool IsPhoneLinked() const;
	void Push(const TCHAR* Type, const FString& Text = FString(), AActor* Subject = nullptr) const;

	ECNWhisperLinkState LinkState = ECNWhisperLinkState::Offline;
	float Trace = 0.0f;
	float TraceFloor = 0.0f;
	float PendingPrints = 0.0f;
	float PendingAlarmTrace = 0.0f;
	float TraceHoldLeft = 0.0f;
	int32 LastBroadcastTrace = -1;
	/** Seconds left in the reverse hack or blackout. */
	float StateTimer = 0.0f;
	FString CounterCode;

	/** S8: a terminal is scanning Kaelen. ScanCode is empty while the Trace is held. */
	bool bScanActive = false;
	int32 ScanPercent = 0;
	float ScanMaxBPM = 0.0f;
	float ScanHoldLeft = 0.0f;
	FString ScanCode;

	/** World time at which each ability is ready again. */
	TMap<FName, double> ReadyAt;
	/** Pinged enemies and the world time their mark ends. */
	TMap<TWeakObjectPtr<AActor>, double> PingedUntil;

	TWeakObjectPtr<UCNCompanionSubsystem> Companion;
	FDelegateHandle RemoteIceHandle;
	FDelegateHandle RemoteEndedHandle;

	/** Set while the AI Whisper runs an ability: longer cooldown, no Trace. */
	bool bRunningAI = false;
	bool bAIWasActive = false;
	float AIThinkLeft = 0.0f;
	FName AILastAbility;
	TWeakObjectPtr<AActor> AILastTarget;
	double AILastTime = -1000.0;

	friend class FCNGameplayDebuggerCategory_Whisper;
};
