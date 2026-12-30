// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "HttpRouteHandle.h"
#include "HttpResultCallback.h"
#include "HttpServerRequest.h"
#include "HttpServerResponse.h"
#include "CNSignalRoutePuzzle.h"
#include "Terminal.h"
#include "UObject/ObjectKey.h"
#include "CNCompanionSubsystem.generated.h"

class IHttpRouter;
class UTacticalComponent;
class UBiometricsComponent;
class UCNWhisperOpsComponent;
class ACNCameraFeed;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FOnCNCompanionStatusChanged, bool, bListening, FText, Url, FText, PairCode, bool, bPhoneConnected);

/** HTTP routes served to the phone. */
enum class ECNCompanionRoute : uint8
{
	Page,
	State,
	Input,
	Rotate,
	Ability,
	Map,
	Audio,
	Logs,
	Decrypt,
	Codex,
	Cam
};

/**
 * One entry of the event queue the phone reads from GET /state?since=<seq>.
 * Seq grows by one per event and never repeats within one run (see "epoch" in /state).
 */
struct FCNCompanionEvent
{
	int32 Seq = 0;
	double Time = 0.0;
	FName Type;
	FString Text;
	/** Map id of the actor the event is about (same ids as GET /map), or INDEX_NONE. */
	int32 SubjectId = INDEX_NONE;
};

/** What the phone (Whisper) asked for on POST /ability. */
USTRUCT(BlueprintType)
struct FCNWhisperAbilityRequest
{
	GENERATED_BODY()

	/** Ability name sent by the phone, e.g. "ping", "loop", "door", "distract", "counter". */
	UPROPERTY(BlueprintReadOnly, Category = "ColdNeon|Companion")
	FName Ability;

	/** Map id from GET /map (?target=), or INDEX_NONE. */
	UPROPERTY(BlueprintReadOnly, Category = "ColdNeon|Companion")
	int32 TargetId = INDEX_NONE;

	/** The actor behind TargetId. Null when no target was sent. */
	UPROPERTY(BlueprintReadOnly, Category = "ColdNeon|Companion")
	TObjectPtr<AActor> Target = nullptr;

	/** World position picked on the schematic map (?x=&y=). Z is the player's Z. */
	UPROPERTY(BlueprintReadOnly, Category = "ColdNeon|Companion")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "ColdNeon|Companion")
	bool bHasLocation = false;

	/** Free argument (?arg=, letters/digits, max 32), e.g. the counter-hack code. */
	UPROPERTY(BlueprintReadOnly, Category = "ColdNeon|Companion")
	FString Arg;
};

/** Answer of the gameplay side to an ability request. Reason is a short code for the phone ("cooldown", "trace", ...). */
struct FCNWhisperAbilityResult
{
	bool bAccepted = false;
	FString Reason;
};

/** Native handler for POST /ability. Bound by the Whisper Ops gameplay component (step 2). */
DECLARE_DELEGATE_RetVal_OneParam(FCNWhisperAbilityResult, FCNWhisperAbilityHandler, const FCNWhisperAbilityRequest& /*Request*/);

/** Whisper's remote Signal Route ended: true = terminal breached, false = aborted. */
DECLARE_MULTICAST_DELEGATE_OneParam(FOnCNRemoteRouteEnded, bool /*bBreached*/);

/** Every queued phone event, after it is queued (dialogue triggers listen to this). */
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnCNCompanionEventPushed, FName /*Type*/, const FString& /*Text*/, AActor* /*Subject*/);

/** Blueprint hook for POST /ability, used only while no native handler is bound (prototyping). */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCNWhisperAbilityRequested, const FCNWhisperAbilityRequest&, Request);

/**
 * Phone companion for the hacking minigame.
 *
 * The game hosts a tiny web server on the LAN (built-in HTTPServer module). A phone on the same
 * Wi-Fi opens http://<PC IP>:<port>, enters the pairing code shown on the HUD and plays the hack
 * on its touchscreen. The phone polls GET /state and sends POST /input (key 1-4) or POST /rotate
 * (Signal Route tile).
 *
 * Whisper Ops protocol (GDD 12.5 step 1):
 *  - GET /state?since=<seq> also returns "epoch", "seq" and the queued events newer than <seq>.
 *  - POST /ability?name=<ability>[&target=<map id>][&x=<cm>&y=<cm>] asks the game to run a Whisper ability.
 *  - GET /map returns the schematic map (player, enemies + vision cones, doors, terminals, hiding spots, security cameras).
 *    The phone polls it at ~5 Hz; the server rebuilds it at most every MapCacheSeconds. The game stays the authority: it generates the puzzle, validates every move
 * and completes or penalises the hack through UTacticalComponent. The keyboard key sequence keeps
 * working in parallel, so the game never depends on the phone.
 *
 * GameInstance subsystem so the port is opened once and survives level changes.
 * Console: CN.Companion.Enable, CN.Companion.Port (read at startup), CN.Companion.Status,
 * CN.Companion.SolveRoute (non-Shipping cheat).
 */
UCLASS()
class COLDNEONBREACH_API UCNCompanionSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Null-safe lookup from any world object. */
	static UCNCompanionSubsystem* Get(const UObject* WorldContextObject);

	/** Fired when the server starts or the phone connects / disconnects. The HUD binds to this. */
	UPROPERTY(BlueprintAssignable, Category = "ColdNeon|Companion")
	FOnCNCompanionStatusChanged OnCompanionStatusChanged;

	UFUNCTION(BlueprintPure, Category = "ColdNeon|Companion")
	bool IsListening() const { return bListening; }

	UFUNCTION(BlueprintPure, Category = "ColdNeon|Companion")
	bool IsPhoneConnected() const { return bPhoneConnected; }

	/** A phone is connected and Whisper is not in a blackout, so a terminal can wait for her puzzle. */
	bool CanWhisperSolve() const;

	/** e.g. "http://192.168.1.23:8080". Empty when not listening. */
	UFUNCTION(BlueprintPure, Category = "ColdNeon|Companion")
	FText GetCompanionUrl() const { return FText::FromString(CompanionUrl); }

	UFUNCTION(BlueprintPure, Category = "ColdNeon|Companion")
	FText GetPairCode() const { return FText::FromString(PairCode); }

	/** Re-broadcasts the current status (used by the HUD right after binding). */
	void BroadcastStatus();

	/** Logs URL, pairing code and puzzle state (console: CN.Companion.Status). */
	void LogStatus() const;

	/** Debug cheat: solves the active Signal Route puzzle (console: CN.Companion.SolveRoute). */
	void CheatSolveRoute();

	// --- Whisper Ops: event queue ---

	/**
	 * Queues an event for the phone (read through GET /state?since=). Returns its seq.
	 * Type is a short snake_case code ("hack_start", "ice_trace", "spotted"...), Text is optional.
	 */
	int32 PushEvent(FName Type, const FString& Text = FString(), AActor* Subject = nullptr);

	/** Blueprint version of PushEvent. */
	UFUNCTION(BlueprintCallable, Category = "ColdNeon|Companion", meta = (AdvancedDisplay = "Subject"))
	void PushCompanionEvent(FName Type, const FString& Text, AActor* Subject = nullptr) { PushEvent(Type, Text, Subject); }

	/** Seq of the newest queued event (0 = none yet). */
	int32 GetLatestEventSeq() const { return NextEventSeq - 1; }

	/** Fired by PushEvent after the event is queued (UCNDialogueSubsystem: Dialogue.Event.<type>). */
	FOnCNCompanionEventPushed OnEventPushed;

	// --- Whisper Ops: abilities ---

	/** Native handler of POST /ability. Bind with BindUObject; unbind on EndPlay. */
	FCNWhisperAbilityHandler WhisperAbilityHandler;

	/** Trace per second while Whisper watches a camera feed on the phone (GO 6: B1). [TUNE] */
	float CamTracePerSecond = 0.5f;

	/** Fired for POST /ability only while WhisperAbilityHandler is unbound (Blueprint prototyping). */
	UPROPERTY(BlueprintAssignable, Category = "ColdNeon|Companion")
	FOnCNWhisperAbilityRequested OnWhisperAbilityRequested;

	// --- Whisper Ops: map ids ---

	/** Stable id of an actor on the phone map for the current level (assigned on first use). INDEX_NONE for null. */
	int32 GetMapId(AActor* Actor);

	/** Actor behind a map id, or null if unknown / destroyed. */
	AActor* FindMapActor(int32 MapId) const;

	// --- Whisper Ops: gameplay component link ---

	/** Binds WhisperAbilityHandler to the component and adds its "whisper" block to /state. */
	void RegisterWhisperOps(UCNWhisperOpsComponent* Component);
	void UnregisterWhisperOps(UCNWhisperOpsComponent* Component);

	// --- Whisper Ops: remote Signal Route (Whisper opens a door without Kaelen at the terminal) ---

	/** Starts a Signal Route on the phone for Terminal. False + OutReason ("hacked", "busy") if it cannot. */
	bool StartRemoteRoute(ATerminal* Terminal, FString& OutReason);

	/** Aborts the remote Signal Route, if any (blackout, phone abort). */
	void CancelRemoteRoute();

	bool IsRemoteRouteActive() const { return bRemoteRoute; }

	/** Whisper's own route touched ICE (Trace, not Kaelen's BPM). */
	FSimpleMulticastDelegate OnRemoteRouteIce;

	FOnCNRemoteRouteEnded OnRemoteRouteEnded;

private:
	// --- HTTP ---
	bool HandleRequest(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete, ECNCompanionRoute Route);
	TUniquePtr<FHttpServerResponse> ProcessRoute(ECNCompanionRoute Route, const TMap<FString, FString>& Query);
	TUniquePtr<FHttpServerResponse> MakeStateResponse(const TMap<FString, FString>& Query);
	TUniquePtr<FHttpServerResponse> ProcessAbility(const TMap<FString, FString>& Query);
	TUniquePtr<FHttpServerResponse> MakeMapResponse();
	/** GET /audio?f=<file>: serves a voice file from <Project>/CompanionAudio/ to the phone (step 5). */
	TUniquePtr<FHttpServerResponse> ProcessAudio(const TMap<FString, FString>& Query);

	/** Step 5b: GET /logs, POST /decrypt?id=&answer=, POST /codex?id= (UCNLogSubsystem). */
	TUniquePtr<FHttpServerResponse> ProcessLogs(ECNCompanionRoute InRoute, const TMap<FString, FString>& Query);

	/** Step 6: GET /cam?id=<camera map id>: JPEG of what the camera sees (ACNCameraFeed). */
	TUniquePtr<FHttpServerResponse> ProcessCam(const TMap<FString, FString>& Query);
	FString BuildMapJson();
	bool StartServer();
	void StopServer();
	FString FindLanAddress() const;

	TSharedPtr<IHttpRouter> Router;
	TArray<FHttpRouteHandle> RouteHandles;
	int32 Port = 8080;
	bool bListening = false;
	FString PairCode;
	FString CompanionUrl;

	// --- Phone audio (step 5): files read once per run, keyed by lower-case file name ---
	TMap<FString, TArray<uint8>> AudioCache;
	int64 AudioCacheBytes = 0;

	// --- Phone link ---
	double LastPhoneRequestTime = -1000.0;
	bool bPhoneConnected = false;

	// --- Game binding ---
	FTSTicker::FDelegateHandle TickerHandle;
	bool TickCompanion(float DeltaTime);
	void RefreshPlayerBinding();
	UTacticalComponent* GetTactical() const;
	UBiometricsComponent* GetBiometrics() const;

	UFUNCTION()
	void HandleHackMinigameUpdated(bool bIsActive, FText ProtocolTitle, const TArray<int32>& TargetSequence, int32 CurrentStepIndex);

	TWeakObjectPtr<UTacticalComponent> BoundTactical;

	// Cached hack state (from UTacticalComponent::OnHackMinigameUpdated).
	bool bHackActive = false;
	FText HackTitle;
	TArray<int32> HackSequence;
	int32 HackStep = 0;
	TWeakObjectPtr<ATerminal> HackTerminal;

	// --- Signal Route ---
	void StartRoutePuzzle(const FHackingProtocolRow& Protocol);
	void ClearRoutePuzzle();
	void OnRouteChanged(bool bPlayerMove);

	/** Kaelen's hack is a two-step one (SignalRoute): once the puzzle is gone, only he types the code. */
	bool bCodeRelay = false;

	FCNSignalRoutePuzzle Route;
	bool bRouteActive = false;
	bool bRouteTouchingIce = false;
	float GlitchBPMThreshold = 110.0f;
	float GlitchInterval = 2.5f;
	float GlitchAccumulator = 0.0f;
	FRandomStream GlitchStream;

	// Counters the phone watches to play feedback (flash, shake, result screen).
	int32 Revision = 0;
	int32 AlertSerial = 0;
	int32 GlitchSerial = 0;
	int32 ResultSerial = 0;
	FString LastResult = TEXT("none");

	// --- Whisper Ops: event queue ---
	TArray<FCNCompanionEvent> Events;
	int32 NextEventSeq = 1;
	/** Random per run: the phone resets its "since" when this changes (PIE restart, new game). */
	int32 Epoch = 0;
	double StartTime = 0.0;

	// --- Whisper Ops: abilities ---
	double LastAbilityTime = -1000.0;

	// --- Whisper Ops: map ---
	void ResetMapIds(UWorld* World);
	TWeakObjectPtr<UWorld> MapWorld;
	/** World for which the "level" event was last queued. */
	TWeakObjectPtr<UWorld> AnnouncedWorld;
	TMap<FObjectKey, int32> ActorToMapId;
	TMap<int32, TWeakObjectPtr<AActor>> MapIdToActor;
	int32 NextMapId = 1;
	/** Grows as actors are seen, so the phone's map scale stays stable. Reset per level. */
	FBox2D MapBounds = FBox2D(ForceInit);
	FString CachedMapJson;
	double CachedMapTime = -1000.0;

	// --- Whisper Ops: gameplay ---
	TWeakObjectPtr<UCNWhisperOpsComponent> WhisperOps;

	// --- Camera feed (step 6) ---
	TWeakObjectPtr<ACNCameraFeed> CameraFeed;
	/** Last frame sent; reused for requests within CamFrameInterval (max 3 fps, whatever the phone asks). */
	TArray<uint8> CamJpeg;
	int32 CamJpegId = INDEX_NONE;
	double CamJpegTime = 0.0;

	friend class FCNGameplayDebuggerCategory_Whisper;

	/** The active Signal Route belongs to Whisper (remote), not to Kaelen's terminal hack. */
	bool bRemoteRoute = false;
	void EndRemoteRoute(bool bBreached);
};
