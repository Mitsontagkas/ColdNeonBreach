// Fill out your copyright notice in the Description page of Project Settings.

#include "CNCompanionSubsystem.h"
#include "CNCompanionPage.h"
#include "CNIdentifyComponent.h"
#include "CNMessageSubsystem.h"
#include "CNPatrolDrone.h"
#include "CNSyncCycleSubsystem.h"
#include "CNWhisperOpsComponent.h"
#include "CNLogSubsystem.h"
#include "ColdNeonBreach.h"
#include "TacticalComponent.h"
#include "BiometricsComponent.h"
#include "StateAIController.h"
#include "BlastDoor.h"
#include "HidingSpot.h"
#include "CNSecurityCamera.h"
#include "CNCameraFeed.h"
#include "Perception/AISenseConfig_Sight.h"
#include "EngineUtils.h"
#include "HttpServerModule.h"
#include "IHttpRouter.h"
#include "HttpPath.h"
#include "SocketSubsystem.h"
#include "IPAddress.h"
#include "Sockets.h"
#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "ColdNeonCompanion"

namespace CNCompanion
{
	/** Path of the phone page. The phone opens http://<pc-ip>:<port>/hack */
	static const TCHAR* PagePath = TEXT("/hack");

	static TAutoConsoleVariable<int32> CVarEnable(
		TEXT("CN.Companion.Enable"), 1,
		TEXT("1 = host the phone companion web server for the hacking minigame (read when the game starts)."),
		ECVF_Default);

	static TAutoConsoleVariable<int32> CVarPort(
		TEXT("CN.Companion.Port"), 8080,
		TEXT("TCP port of the phone companion web server (read when the game starts)."),
		ECVF_Default);

	/** The phone polls every ~150 ms; no request for this long means it is gone. */
	constexpr double PhoneTimeoutSeconds = 2.0;

	/** Ticker period. Real time, not game time. */
	constexpr float TickPeriod = 0.1f;

	/** Events kept for the phone. It polls every ~150 ms, so this covers several seconds of bursts. */
	constexpr int32 MaxQueuedEvents = 64;

	/** The phone polls /map at ~5 Hz; rebuild it at most this often (several phones / retries share it). */
	constexpr double MapCacheSeconds = 0.15;

	/** Minimum time between two POST /ability calls (double taps, retries). */
	constexpr double AbilityMinIntervalSeconds = 0.25;

	/** Margin around everything seen on the map, in cm. */
	constexpr double MapBoundsPadding = 500.0;

	/** Static meshes with this actor tag are drawn as walls. The greybox scripts set it (TAG in greybox_common.py). */
	static const TCHAR* MapWallTag = TEXT("CN_Greybox");

	/** A wall is at least this tall (leaves out floors, ceilings and steps) and this long (leaves out masts), in cm. */
	constexpr double MapWallMinHeight = 100.0;
	constexpr double MapWallMinLength = 60.0;

	/** The most walls one /map answer carries. */
	constexpr int32 MapMaxWalls = 400;

	/** Ability names: lower-case letters, digits and '_', 1-24 chars. */
	static bool IsValidAbilityName(const FString& Name)
	{
		if (Name.IsEmpty() || Name.Len() > 24) return false;
		for (const TCHAR Char : Name)
		{
			if (!FChar::IsLower(Char) && !FChar::IsDigit(Char) && Char != TEXT('_')) return false;
		}
		return true;
	}

	/** Ability argument: letters and digits only, max 32 chars (may be empty). */
	static bool IsValidAbilityArg(const FString& Arg)
	{
		if (Arg.Len() > 32) return false;
		for (const TCHAR Char : Arg)
		{
			if (!FChar::IsAlnum(Char)) return false;
		}
		return true;
	}

	/** Map name without the PIE prefix ("UEDPIE_0_Lvl_ThirdPerson" -> "Lvl_ThirdPerson"). */
	static FString CleanMapName(const UWorld* World)
	{
		return World ? UWorld::RemovePIEPrefix(World->GetMapName()) : FString();
	}

	/**
	 * Walls that cross height Z, seen from above: [x, y, half size x, half size y, yaw] each, in cm and degrees.
	 * Only Kaelen's floor goes out, so the zones above and below him do not cover each other.
	 */
	static TArray<TSharedPtr<FJsonValue>> BuildMapWalls(UWorld* World, double Z)
	{
		TArray<TSharedPtr<FJsonValue>> Walls;
		const FName WallTag(MapWallTag);
		for (TActorIterator<AStaticMeshActor> It(World); It && Walls.Num() < MapMaxWalls; ++It)
		{
			if (!It->ActorHasTag(WallTag)) continue;

			const UStaticMeshComponent* MeshComponent = It->GetStaticMeshComponent();
			const UStaticMesh* Mesh = MeshComponent ? MeshComponent->GetStaticMesh() : nullptr;
			if (!Mesh) continue;

			const FTransform& Transform = MeshComponent->GetComponentTransform();
			const FRotator Rotation = Transform.Rotator();
			if (FMath::Abs(Rotation.Pitch) > 1.0 || FMath::Abs(Rotation.Roll) > 1.0) continue; // ramps and stairs

			const FBoxSphereBounds Bounds = Mesh->GetBounds();
			const FVector Half = Bounds.BoxExtent * Transform.GetScale3D().GetAbs();
			const FVector Center = Transform.TransformPosition(Bounds.Origin);
			if (Half.Z * 2.0 < MapWallMinHeight || FMath::Max(Half.X, Half.Y) * 2.0 < MapWallMinLength) continue;
			if (FMath::Abs(Center.Z - Z) > Half.Z) continue;

			TArray<TSharedPtr<FJsonValue>> Wall;
			for (const double Value : { Center.X, Center.Y, Half.X, Half.Y, Rotation.Yaw })
			{
				Wall.Add(MakeShared<FJsonValueNumber>(FMath::RoundToDouble(Value)));
			}
			Walls.Add(MakeShared<FJsonValueArray>(Wall));
		}
		return Walls;
	}

	/** Strict integer parse for query values ("12", "-340"). */
	static bool ParseInt(const FString* Text, int32& Out)
	{
		if (!Text || Text->IsEmpty() || !Text->IsNumeric() || Text->Contains(TEXT("."))) return false;
		Out = FCString::Atoi(**Text);
		return true;
	}

	static bool ParseDouble(const FString* Text, double& Out)
	{
		if (!Text || Text->IsEmpty() || !Text->IsNumeric()) return false;
		Out = FCString::Atod(**Text);
		return true;
	}

	static const TCHAR* ArchetypeCode(EEnemyArchetype Archetype)
	{
		switch (Archetype)
		{
		case EEnemyArchetype::HumanEnforcer: return TEXT("enforcer");
		case EEnemyArchetype::HeavyGoliath:  return TEXT("goliath");
		default:                             return TEXT("drone");
		}
	}

	/** Round to whole cm / degrees: keeps the 5 Hz map small. */
	static void SetInt(const TSharedRef<FJsonObject>& Object, const TCHAR* Field, double Value)
	{
		Object->SetNumberField(Field, FMath::RoundToDouble(Value));
	}

	static UCNCompanionSubsystem* FromWorld(UWorld* World)
	{
		UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<UCNCompanionSubsystem>() : nullptr;
	}

	static FAutoConsoleCommandWithWorld CmdStatus(
		TEXT("CN.Companion.Status"),
		TEXT("Logs the phone companion URL, pairing code and puzzle state."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (const UCNCompanionSubsystem* Companion = FromWorld(World))
			{
				Companion->LogStatus();
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdEvent(
		TEXT("CN.Companion.Event"),
		TEXT("Queues a test event for the phone: CN.Companion.Event <type> [text...]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UCNCompanionSubsystem* Companion = FromWorld(World);
			if (!Companion || Args.Num() == 0) return;

			TArray<FString> TextParts(Args);
			const FString Type = TextParts[0];
			TextParts.RemoveAt(0);
			Companion->PushEvent(FName(*Type), FString::Join(TextParts, TEXT(" ")));
		}));

#if !UE_BUILD_SHIPPING
	static FAutoConsoleCommandWithWorld CmdSolveRoute(
		TEXT("CN.Companion.SolveRoute"),
		TEXT("Cheat: solves the active Signal Route puzzle (non-Shipping builds only)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UCNCompanionSubsystem* Companion = FromWorld(World))
			{
				Companion->CheatSolveRoute();
			}
		}));
#endif

	/** Camera feed (step 6): at most one new frame per interval (~3 fps), JPEG quality 0-100. [TUNE] */
	static constexpr double CamFrameInterval = 0.3;
	static constexpr int32 CamJpegQuality = 70;
	/** Longest gap between two frames that is charged as Trace. */
	static constexpr double CamTraceMaxGap = 0.5;

	static TUniquePtr<FHttpServerResponse> MakeJson(const FString& Json, EHttpServerResponseCodes Code = EHttpServerResponseCodes::Ok)
	{
		TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(Json, TEXT("application/json"));
		Response->Code = Code;
		Response->Headers.Add(TEXT("Cache-Control"), TArray<FString>{ TEXT("no-store") });
		return Response;
	}

	static TUniquePtr<FHttpServerResponse> MakeError(const FString& Error, EHttpServerResponseCodes Code)
	{
		return MakeJson(FString::Printf(TEXT("{\"error\":\"%s\"}"), *Error), Code);
	}

	/**
	 * Phone voice files are plain MP3 files, not Content assets, so the phone gets the bytes as they are.
	 * Looked up in <Project>/CompanionAudio/ (next to the .uproject; in a packaged build next to the
	 * game's Content folder), then in Content/CompanionAudio/ (for "Additional Non-Asset Directories to Copy").
	 */
	static const TCHAR* AudioFolder = TEXT("CompanionAudio");
	static constexpr int64 MaxAudioFileBytes = 4 * 1024 * 1024;
	static constexpr int64 MaxAudioCacheBytes = 32 * 1024 * 1024;

	static FString GetAudioDir()
	{
		const FString ProjectAudio = FPaths::Combine(FPaths::ProjectDir(), AudioFolder);
		if (IFileManager::Get().DirectoryExists(*ProjectAudio))
		{
			return ProjectAudio;
		}
		const FString ContentAudio = FPaths::Combine(FPaths::ProjectContentDir(), AudioFolder);
		return IFileManager::Get().DirectoryExists(*ContentAudio) ? ContentAudio : ProjectAudio;
	}

	/**
	 * The phone may only ask for a bare file name: ASCII letters, digits, '_' and '-', one dot and a
	 * known audio extension. No slashes, no "..", so nothing outside CompanionAudio/ can be read.
	 * Returns the Content-Type, or nullptr when the name is refused.
	 */
	static const TCHAR* AudioContentType(const FString& FileName)
	{
		if (FileName.Len() < 5 || FileName.Len() > 80) return nullptr;

		int32 Dots = 0;
		for (const TCHAR C : FileName)
		{
			if (C == TEXT('.')) { ++Dots; continue; }
			const bool bAllowed = (C >= TEXT('a') && C <= TEXT('z')) || (C >= TEXT('A') && C <= TEXT('Z'))
				|| (C >= TEXT('0') && C <= TEXT('9')) || C == TEXT('_') || C == TEXT('-');
			if (!bAllowed) return nullptr;
		}
		if (Dots != 1) return nullptr;

		if (FileName.EndsWith(TEXT(".mp3"))) return TEXT("audio/mpeg");
		if (FileName.EndsWith(TEXT(".ogg"))) return TEXT("audio/ogg");
		if (FileName.EndsWith(TEXT(".wav"))) return TEXT("audio/wav");
		return nullptr;
	}

	static const TCHAR* TileTypeCode(ECNRouteTileType Type)
	{
		switch (Type)
		{
		case ECNRouteTileType::Straight: return TEXT("S");
		case ECNRouteTileType::Corner:   return TEXT("C");
		case ECNRouteTileType::Tee:      return TEXT("T");
		default:                         return TEXT("X");
		}
	}

	static TAutoConsoleVariable<FString> CVarAddress(
		TEXT("CN.Companion.Address"), TEXT(""),
		TEXT("Optional LAN IP shown to the player for the phone URL. Empty = detect automatically (read when the game starts)."),
		ECVF_Default);

	/** Local IPv4 of the adapter that holds the default route, or empty. Sends no traffic. */
	static FString FindDefaultRouteAddress(ISocketSubsystem& Sockets)
	{
		FString Result;
		FSocket* Probe = Sockets.CreateSocket(NAME_DGram, TEXT("CNCompanionRouteProbe"), false);
		if (!Probe)
		{
			return Result;
		}

		bool bIpValid = false;
		TSharedRef<FInternetAddr> Remote = Sockets.CreateInternetAddr();
		Remote->SetIp(TEXT("8.8.8.8"), bIpValid);
		Remote->SetPort(53);

		if (bIpValid && Probe->Connect(*Remote))
		{
			TSharedRef<FInternetAddr> Local = Sockets.CreateInternetAddr();
			Probe->GetAddress(*Local);
			Result = Local->ToString(false);
			if (Result == TEXT("0.0.0.0"))
			{
				Result.Reset();
			}
		}

		Sockets.DestroySocket(Probe);
		return Result;
	}

	static bool IsPrivateIPv4(const FString& Ip)
	{
		return Ip.StartsWith(TEXT("192.168.")) || Ip.StartsWith(TEXT("10.")) ||
			(Ip.StartsWith(TEXT("172.")) && [&Ip]()
			{
				TArray<FString> Parts;
				Ip.ParseIntoArray(Parts, TEXT("."));
				const int32 Second = Parts.Num() > 1 ? FCString::Atoi(*Parts[1]) : 0;
				return Second >= 16 && Second <= 31;
			}());
	}
}

// -------------------------------------------------------------------------------------------------
// Lifetime
// -------------------------------------------------------------------------------------------------

void UCNCompanionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	GlitchStream.Initialize(FPlatformTime::Cycles());
	PairCode = FString::Printf(TEXT("%04d"), FMath::RandRange(0, 9999));
	Epoch = FMath::RandRange(1, MAX_int32 - 1);
	StartTime = FPlatformTime::Seconds();

	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &UCNCompanionSubsystem::TickCompanion), CNCompanion::TickPeriod);

	if (CNCompanion::CVarEnable.GetValueOnGameThread() != 0)
	{
		StartServer();
	}
	else
	{
		UE_LOG(LogCNHacking, Log, TEXT("Companion: disabled (CN.Companion.Enable 0)"));
	}
}

void UCNCompanionSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
	TickerHandle.Reset();

	if (UTacticalComponent* Tactical = GetTactical())
	{
		Tactical->OnHackMinigameUpdated.RemoveDynamic(this, &UCNCompanionSubsystem::HandleHackMinigameUpdated);
	}
	BoundTactical.Reset();
	WhisperAbilityHandler.Unbind();
	WhisperOps.Reset();
	OnRemoteRouteIce.Clear();
	OnRemoteRouteEnded.Clear();

	StopServer();
	Super::Deinitialize();
}

UCNCompanionSubsystem* UCNCompanionSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject || !GEngine) return nullptr;

	if (const UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull))
	{
		if (const UGameInstance* GameInstance = World->GetGameInstance())
		{
			return GameInstance->GetSubsystem<UCNCompanionSubsystem>();
		}
	}
	return nullptr;
}

// -------------------------------------------------------------------------------------------------
// HTTP server
// -------------------------------------------------------------------------------------------------

bool UCNCompanionSubsystem::StartServer()
{
	Port = FMath::Clamp(CNCompanion::CVarPort.GetValueOnGameThread(), 1024, 65535);

	FHttpServerModule& HttpServer = FHttpServerModule::Get();
	Router = HttpServer.GetHttpRouter(Port);
	if (!Router.IsValid())
	{
		UE_LOG(LogCNHacking, Warning, TEXT("Companion: could not create an HTTP router on port %d"), Port);
		return false;
	}

	struct FRouteDef
	{
		const TCHAR* Path;
		EHttpServerRequestVerbs Verb;
		ECNCompanionRoute RouteId;
	};
	const FRouteDef Routes[] =
	{
		// The page cannot live on "/": UE 5.8's HttpRouter asserts IsValidPath() for the root path.
		{ CNCompanion::PagePath, EHttpServerRequestVerbs::VERB_GET,  ECNCompanionRoute::Page },
		{ TEXT("/state"),  EHttpServerRequestVerbs::VERB_GET,  ECNCompanionRoute::State },
		{ TEXT("/input"),  EHttpServerRequestVerbs::VERB_POST, ECNCompanionRoute::Input },
		{ TEXT("/rotate"), EHttpServerRequestVerbs::VERB_POST, ECNCompanionRoute::Rotate },
		{ TEXT("/ability"), EHttpServerRequestVerbs::VERB_POST, ECNCompanionRoute::Ability },
		{ TEXT("/map"),    EHttpServerRequestVerbs::VERB_GET,  ECNCompanionRoute::Map },
		{ TEXT("/audio"),  EHttpServerRequestVerbs::VERB_GET,  ECNCompanionRoute::Audio },
		{ TEXT("/logs"),   EHttpServerRequestVerbs::VERB_GET,  ECNCompanionRoute::Logs },
		{ TEXT("/decrypt"), EHttpServerRequestVerbs::VERB_POST, ECNCompanionRoute::Decrypt },
		{ TEXT("/codex"),  EHttpServerRequestVerbs::VERB_POST, ECNCompanionRoute::Codex },
		{ TEXT("/cam"),    EHttpServerRequestVerbs::VERB_GET,  ECNCompanionRoute::Cam },
	};

	for (const FRouteDef& Def : Routes)
	{
		const FHttpPath RoutePath(Def.Path);
		if (!RoutePath.IsValidPath())
		{
			// BindRoute check()s this and would take the Editor down with it.
			UE_LOG(LogCNHacking, Error, TEXT("Companion: route %s is not a valid HTTP path, skipped"), Def.Path);
			continue;
		}

		FHttpRouteHandle Handle = Router->BindRoute(RoutePath, Def.Verb,
			FHttpRequestHandler::CreateUObject(this, &UCNCompanionSubsystem::HandleRequest, Def.RouteId));

		if (Handle.IsValid())
		{
			RouteHandles.Add(Handle);
		}
		else
		{
			// Typical in multi-client PIE: the first game instance already owns the routes.
			UE_LOG(LogCNHacking, Warning, TEXT("Companion: route %s already bound on port %d (another game instance?)"), Def.Path, Port);
		}
	}

	if (RouteHandles.Num() == 0)
	{
		Router.Reset();
		return false;
	}

	// Listeners that are already running are left alone. Never call StopAllListeners() here:
	// other systems may share the HTTP server module.
	HttpServer.StartAllListeners();

	bListening = true;
	CompanionUrl = FString::Printf(TEXT("http://%s:%d%s"), *FindLanAddress(), Port, CNCompanion::PagePath);

	UE_LOG(LogCNHacking, Log, TEXT("Companion: open %s on the phone, pairing code %s"), *CompanionUrl, *PairCode);

	{
		// Helps when the phone stays silent: the folder is easy to put in the wrong place.
		const FString AudioDir = FPaths::ConvertRelativePathToFull(CNCompanion::GetAudioDir());
		TArray<FString> AudioFiles;
		IFileManager::Get().FindFiles(AudioFiles, *FPaths::Combine(AudioDir, TEXT("*.mp3")), true, false);
		UE_LOG(LogCNHacking, Log, TEXT("Companion: %d phone voice file(s) (.mp3) in %s"), AudioFiles.Num(), *AudioDir);
	}
	BroadcastStatus();
	return true;
}

void UCNCompanionSubsystem::StopServer()
{
	if (Router.IsValid())
	{
		for (const FHttpRouteHandle& Handle : RouteHandles)
		{
			Router->UnbindRoute(Handle);
		}
	}
	RouteHandles.Reset();
	Router.Reset();
	bListening = false;
	bPhoneConnected = false;
}

FString UCNCompanionSubsystem::FindLanAddress() const
{
	// 1) Manual override for venues with odd networks: [ConsoleVariables] CN.Companion.Address=192.168.1.23
	const FString Override = CNCompanion::CVarAddress.GetValueOnGameThread().TrimStartAndEnd();
	if (!Override.IsEmpty())
	{
		return Override;
	}

	ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	if (!Sockets) return TEXT("127.0.0.1");

	// 2) Ask the OS which adapter carries the default route: "connect" a UDP socket to a public
	// address (no packet is sent) and read back its local address. This skips VMware / VirtualBox /
	// Hyper-V host-only adapters (e.g. 192.168.x.1), which have no gateway.
	{
		const FString RouteIp = CNCompanion::FindDefaultRouteAddress(*Sockets);
		UE_LOG(LogCNHacking, Verbose, TEXT("Companion: default route adapter %s"), RouteIp.IsEmpty() ? TEXT("(none)") : *RouteIp);
		if (CNCompanion::IsPrivateIPv4(RouteIp))
		{
			return RouteIp;
		}
	}

	// 3) Fallback (offline network): best private IPv4 adapter address. Virtual host-only adapters
	// usually end in .1, so those only win when nothing else exists.
	TArray<TSharedPtr<FInternetAddr>> Addresses;
	FString Best;
	int32 BestScore = -1;
	if (Sockets->GetLocalAdapterAddresses(Addresses))
	{
		for (const TSharedPtr<FInternetAddr>& Address : Addresses)
		{
			if (!Address.IsValid()) continue;
			const FString Ip = Address->ToString(false);
			if (Ip.Contains(TEXT(":"))) continue; // IPv6

			UE_LOG(LogCNHacking, Verbose, TEXT("Companion: adapter address %s"), *Ip);
			if (!CNCompanion::IsPrivateIPv4(Ip)) continue;

			int32 Score = 1;
			if (Ip.StartsWith(TEXT("192.168.")) || Ip.StartsWith(TEXT("172.20.10."))) Score += 1; // home routers, iPhone hotspot
			if (Ip.EndsWith(TEXT(".1"))) Score -= 2; // typical virtual host-only adapter
			if (Score > BestScore)
			{
				Best = Ip;
				BestScore = Score;
			}
		}
	}

	if (Best.IsEmpty())
	{
		bool bCanBindAll = false;
		const TSharedRef<FInternetAddr> HostAddress = Sockets->GetLocalHostAddr(*GLog, bCanBindAll);
		Best = HostAddress->ToString(false);
	}
	return Best;
}

bool UCNCompanionSubsystem::HandleRequest(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete, ECNCompanionRoute InRoute)
{
	// The HTTP server ticks on the game thread, but gameplay must never be touched from another
	// thread, so route through the game thread if that ever changes.
	TMap<FString, FString> Query = Request.QueryParams;
	TWeakObjectPtr<UCNCompanionSubsystem> WeakThis(this);

	auto Work = [WeakThis, QueryParams = MoveTemp(Query), OnComplete, InRoute]()
	{
		UCNCompanionSubsystem* Self = WeakThis.Get();
		TUniquePtr<FHttpServerResponse> Response = Self
			? Self->ProcessRoute(InRoute, QueryParams)
			: CNCompanion::MakeError(TEXT("shutdown"), EHttpServerResponseCodes::ServerError);
		OnComplete(MoveTemp(Response));
	};

	if (IsInGameThread())
	{
		Work();
	}
	else
	{
		AsyncTask(ENamedThreads::GameThread, MoveTemp(Work));
	}
	return true;
}

TUniquePtr<FHttpServerResponse> UCNCompanionSubsystem::ProcessRoute(ECNCompanionRoute InRoute, const TMap<FString, FString>& Query)
{
	if (InRoute == ECNCompanionRoute::Page)
	{
		TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(CNCompanionPage::GetHtml(), TEXT("text/html; charset=utf-8"));
		Response->Headers.Add(TEXT("Cache-Control"), TArray<FString>{ TEXT("no-store") });
		return Response;
	}

	// Everything else needs the pairing code shown on the PC HUD.
	const FString* Code = Query.Find(TEXT("code"));
	if (!Code || *Code != PairCode)
	{
		return CNCompanion::MakeError(TEXT("pair"), EHttpServerResponseCodes::Forbidden);
	}

	LastPhoneRequestTime = FPlatformTime::Seconds();
	if (!bPhoneConnected)
	{
		// Connect right away instead of waiting for the next tick.
		TickCompanion(0.0f);
	}

	if (InRoute == ECNCompanionRoute::Ability)
	{
		return ProcessAbility(Query);
	}
	if (InRoute == ECNCompanionRoute::Map)
	{
		return MakeMapResponse();
	}
	if (InRoute == ECNCompanionRoute::Audio)
	{
		return ProcessAudio(Query);
	}
	if (InRoute == ECNCompanionRoute::Cam)
	{
		return ProcessCam(Query);
	}
	if (InRoute == ECNCompanionRoute::Logs || InRoute == ECNCompanionRoute::Decrypt || InRoute == ECNCompanionRoute::Codex)
	{
		return ProcessLogs(InRoute, Query);
	}

	UTacticalComponent* Tactical = GetTactical();

	if (InRoute == ECNCompanionRoute::Input)
	{
		const FString* DigitText = Query.Find(TEXT("digit"));
		const int32 Digit = DigitText ? FCString::Atoi(**DigitText) : 0;
		if (Digit < 1 || Digit > 4)
		{
			return CNCompanion::MakeError(TEXT("digit"), EHttpServerResponseCodes::BadRequest);
		}

		// In a two-step hack the code is Kaelen's to type.
		if (Tactical && Tactical->IsCurrentlyHacking() && !bCodeRelay)
		{
			const bool bWrong = !HackSequence.IsValidIndex(HackStep) || HackSequence[HackStep] != Digit;
			if (bWrong)
			{
				++AlertSerial;
				PushEvent(FName("hack_error"), FString(), HackTerminal.Get());
			}
			UE_LOG(LogCNHacking, Verbose, TEXT("Companion: input %d"), Digit);
			Tactical->SubmitHackInput(Digit);
		}
	}
	else if (InRoute == ECNCompanionRoute::Rotate)
	{
		const FString* XText = Query.Find(TEXT("x"));
		const FString* YText = Query.Find(TEXT("y"));
		if (!XText || !YText)
		{
			return CNCompanion::MakeError(TEXT("xy"), EHttpServerResponseCodes::BadRequest);
		}

		if (bRouteActive && Route.Rotate(FCString::Atoi(**XText), FCString::Atoi(**YText)))
		{
			OnRouteChanged(true);
		}
	}

	return MakeStateResponse(Query);
}

TUniquePtr<FHttpServerResponse> UCNCompanionSubsystem::MakeStateResponse(const TMap<FString, FString>& Query)
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("rev"), Revision);
	Root->SetBoolField(TEXT("active"), bHackActive);
	Root->SetStringField(TEXT("mode"), bRouteActive ? TEXT("route") : (bCodeRelay ? TEXT("relay") : TEXT("sequence")));
	Root->SetStringField(TEXT("title"), HackTitle.ToString());
	Root->SetNumberField(TEXT("step"), HackStep);

	TArray<TSharedPtr<FJsonValue>> SequenceJson;
	for (const int32 Digit : HackSequence)
	{
		SequenceJson.Add(MakeShared<FJsonValueNumber>(Digit));
	}
	Root->SetArrayField(TEXT("sequence"), SequenceJson);

	const UBiometricsComponent* Biometrics = GetBiometrics();
	Root->SetNumberField(TEXT("bpm"), Biometrics ? FMath::RoundToInt(Biometrics->CurrentBPM) : 0);
	Root->SetNumberField(TEXT("maxBpm"), Biometrics ? FMath::RoundToInt(Biometrics->MaxBPM) : 180);
	Root->SetNumberField(TEXT("glitchBpm"), FMath::RoundToInt(GlitchBPMThreshold));
	Root->SetNumberField(TEXT("alert"), AlertSerial);
	Root->SetNumberField(TEXT("glitch"), GlitchSerial);
	Root->SetStringField(TEXT("result"), LastResult);
	Root->SetNumberField(TEXT("resultSerial"), ResultSerial);

	// Whisper Ops: remote route flag + gameplay block (link, Trace, abilities, counter-hack).
	Root->SetBoolField(TEXT("remote"), bRemoteRoute);
	if (const UCNWhisperOpsComponent* Ops = WhisperOps.Get())
	{
		const TSharedRef<FJsonObject> WhisperJson = MakeShared<FJsonObject>();
		Ops->WriteStateJson(WhisperJson);
		Root->SetObjectField(TEXT("whisper"), WhisperJson);
	}

	// Step 5b: the phone re-reads GET /logs when this changes.
	if (const UCNLogSubsystem* Logs = GetGameInstance() ? GetGameInstance()->GetSubsystem<UCNLogSubsystem>() : nullptr)
	{
		Root->SetNumberField(TEXT("logRev"), Logs->GetRevision());
	}

	// Event queue. Without ?since= only the cursor is sent (first poll / old page).
	Root->SetNumberField(TEXT("epoch"), Epoch);
	Root->SetNumberField(TEXT("seq"), GetLatestEventSeq());
	int32 Since = 0;
	if (CNCompanion::ParseInt(Query.Find(TEXT("since")), Since))
	{
		TArray<TSharedPtr<FJsonValue>> EventsJson;
		for (const FCNCompanionEvent& Event : Events)
		{
			if (Event.Seq <= Since) continue;

			const TSharedRef<FJsonObject> EventJson = MakeShared<FJsonObject>();
			EventJson->SetNumberField(TEXT("seq"), Event.Seq);
			EventJson->SetNumberField(TEXT("t"), FMath::RoundToDouble(Event.Time * 10.0) / 10.0);
			EventJson->SetStringField(TEXT("type"), Event.Type.ToString());
			if (!Event.Text.IsEmpty())
			{
				EventJson->SetStringField(TEXT("text"), Event.Text);
			}
			if (Event.SubjectId != INDEX_NONE)
			{
				EventJson->SetNumberField(TEXT("id"), Event.SubjectId);
			}
			EventsJson.Add(MakeShared<FJsonValueObject>(EventJson));
		}
		Root->SetArrayField(TEXT("events"), EventsJson);

		// The phone fell behind further than the queue reaches: it missed events and should resync.
		const bool bDropped = Events.Num() > 0 && Events[0].Seq > Since + 1 && Since < GetLatestEventSeq();
		Root->SetBoolField(TEXT("dropped"), bDropped);
	}

	if (bRouteActive && Route.IsValid())
	{
		const TSharedRef<FJsonObject> PuzzleJson = MakeShared<FJsonObject>();
		PuzzleJson->SetNumberField(TEXT("size"), Route.GetSize());
		PuzzleJson->SetNumberField(TEXT("source"), Route.GetSourceRow());
		PuzzleJson->SetNumberField(TEXT("target"), Route.GetTargetRow());
		PuzzleJson->SetBoolField(TEXT("solved"), Route.IsSolved());
		PuzzleJson->SetBoolField(TEXT("ice"), Route.IsTouchingIce());

		// Compact rows: "C1" = corner at rotation 1, "X0" = ICE. Powered as a 0/1 string.
		TArray<TSharedPtr<FJsonValue>> TilesJson;
		FString PoweredString;
		const TArray<FCNRouteTile>& Tiles = Route.GetTiles();
		const TArray<bool>& Powered = Route.GetPowered();
		for (int32 Index = 0; Index < Tiles.Num(); ++Index)
		{
			TilesJson.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("%s%d"), CNCompanion::TileTypeCode(Tiles[Index].Type), Tiles[Index].Rotation)));
			PoweredString.AppendChar(Powered.IsValidIndex(Index) && Powered[Index] ? TEXT('1') : TEXT('0'));
		}
		PuzzleJson->SetArrayField(TEXT("tiles"), TilesJson);
		PuzzleJson->SetStringField(TEXT("powered"), PoweredString);
		Root->SetObjectField(TEXT("puzzle"), PuzzleJson);
	}

	FString Json;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
	FJsonSerializer::Serialize(Root, Writer);

	return CNCompanion::MakeJson(Json);
}

// -------------------------------------------------------------------------------------------------
// Ticker: player binding, phone link, glitches
// -------------------------------------------------------------------------------------------------

bool UCNCompanionSubsystem::TickCompanion(float DeltaTime)
{
	RefreshPlayerBinding();

	// Phone link status.
	const bool bNowConnected = bListening && (FPlatformTime::Seconds() - LastPhoneRequestTime) < CNCompanion::PhoneTimeoutSeconds;
	if (bNowConnected != bPhoneConnected)
	{
		bPhoneConnected = bNowConnected;
		UE_LOG(LogCNHacking, Log, TEXT("Companion: phone %s"), bPhoneConnected ? TEXT("connected") : TEXT("disconnected"));
		UCNMessageSubsystem::SendHUD(GetGameInstance(),
			bPhoneConnected ? LOCTEXT("PhoneLinked", "COMPANION LINKED") : LOCTEXT("PhoneLost", "COMPANION LINK LOST"),
			bPhoneConnected ? ECNMessageSeverity::Success : ECNMessageSeverity::Warning, 2.5f);
		BroadcastStatus();
	}

	// Kaelen waits for a code that nobody will send: phone lost, blackout, or no puzzle. Give him the digits.
	if (UTacticalComponent* Tactical = GetTactical())
	{
		if (Tactical->IsHackSequenceLocked() && (!bRouteActive || !CanWhisperSolve()))
		{
			ClearRoutePuzzle();
			++Revision;
			Tactical->UnlockHackSequence(false);
		}
	}

	// High-BPM glitches (paused game = no glitches).
	const UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	const UBiometricsComponent* Biometrics = GetBiometrics();
	if (bRouteActive && World && !World->IsPaused() && Biometrics && Biometrics->CurrentBPM > GlitchBPMThreshold)
	{
		GlitchAccumulator += DeltaTime;
		if (GlitchAccumulator >= GlitchInterval)
		{
			GlitchAccumulator = 0.0f;
			if (Route.GlitchRandomTile(GlitchStream) != INDEX_NONE)
			{
				++GlitchSerial;
				PushEvent(FName("glitch"));
				UE_LOG(LogCNHacking, Verbose, TEXT("Companion: glitch at %.0f BPM"), Biometrics->CurrentBPM);
				OnRouteChanged(false);
			}
		}
	}
	else
	{
		GlitchAccumulator = 0.0f;
	}

	return true; // keep ticking
}

bool UCNCompanionSubsystem::CanWhisperSolve() const
{
	const UCNWhisperOpsComponent* Ops = WhisperOps.Get();
	return bPhoneConnected && !(Ops && Ops->GetLinkState() == ECNWhisperLinkState::Blackout);
}

void UCNCompanionSubsystem::RefreshPlayerBinding()
{
	UTacticalComponent* Current = nullptr;
	if (const UGameInstance* GameInstance = GetGameInstance())
	{
		if (const APlayerController* PC = GameInstance->GetFirstLocalPlayerController())
		{
			if (const APawn* Pawn = PC->GetPawn())
			{
				Current = Pawn->FindComponentByClass<UTacticalComponent>();
			}
		}
	}

	if (Current == BoundTactical.Get()) return;

	if (UTacticalComponent* Old = BoundTactical.Get())
	{
		Old->OnHackMinigameUpdated.RemoveDynamic(this, &UCNCompanionSubsystem::HandleHackMinigameUpdated);
	}

	// New pawn or level: start clean.
	BoundTactical = Current;
	bRemoteRoute = false;
	bHackActive = false;
	bCodeRelay = false;
	HackSequence.Reset();
	HackStep = 0;
	HackTerminal.Reset();
	ClearRoutePuzzle();
	++Revision;

	if (Current)
	{
		Current->OnHackMinigameUpdated.AddUniqueDynamic(this, &UCNCompanionSubsystem::HandleHackMinigameUpdated);

		// New level: the phone drops its map and ids when it sees this event.
		UWorld* World = Current->GetWorld();
		if (World != AnnouncedWorld.Get())
		{
			AnnouncedWorld = World;
			if (World != MapWorld.Get())
			{
				ResetMapIds(World);
			}
			PushEvent(FName("level"), CNCompanion::CleanMapName(World));
		}
	}
}

UTacticalComponent* UCNCompanionSubsystem::GetTactical() const
{
	return BoundTactical.Get();
}

UBiometricsComponent* UCNCompanionSubsystem::GetBiometrics() const
{
	const UTacticalComponent* Tactical = GetTactical();
	const AActor* Owner = Tactical ? Tactical->GetOwner() : nullptr;
	return Owner ? Owner->FindComponentByClass<UBiometricsComponent>() : nullptr;
}

void UCNCompanionSubsystem::HandleHackMinigameUpdated(bool bIsActive, FText ProtocolTitle, const TArray<int32>& TargetSequence, int32 CurrentStepIndex)
{
	UTacticalComponent* Tactical = GetTactical();
	++Revision;

	if (bRemoteRoute)
	{
		// Whisper's remote route owns the puzzle. Kaelen's own "inactive" broadcasts don't touch it;
		// Kaelen starting a terminal hack takes the phone over.
		if (!bIsActive) return;
		EndRemoteRoute(false);
	}

	if (!bIsActive)
	{
		if (bHackActive)
		{
			// Ended: breached if the terminal we were hacking is now hacked, otherwise aborted.
			const ATerminal* Terminal = HackTerminal.Get();
			LastResult = (Terminal && Terminal->bIsHacked) ? TEXT("breached") : TEXT("aborted");
			++ResultSerial;
			PushEvent(FName("hack_result"), LastResult, HackTerminal.Get());
		}

		bHackActive = false;
		bCodeRelay = false;
		HackSequence.Reset();
		HackStep = 0;
		HackTerminal.Reset();
		ClearRoutePuzzle();
		return;
	}

	ATerminal* Terminal = Tactical ? Tactical->GetActiveTerminal() : nullptr;
	const bool bNewHack = !bHackActive || HackTerminal.Get() != Terminal;

	// Kaelen typed a wrong key: the same code starts over.
	if (!bNewHack && bCodeRelay && HackSequence.Num() > 0 && CurrentStepIndex == 0)
	{
		++AlertSerial;
		PushEvent(FName("hack_error"), FString(), Terminal);
	}

	// While the code is locked the HUD gets a "wait" title and no digits, so the real title comes from the protocol.
	FHackingProtocolRow Protocol;
	const bool bHasProtocol = Tactical && Tactical->GetActiveHackProtocol(Protocol);

	bHackActive = true;
	HackTitle = bHasProtocol ? Protocol.ProtocolTitle : ProtocolTitle;
	HackSequence = TargetSequence;
	HackStep = CurrentStepIndex;
	HackTerminal = Terminal;

	if (bNewHack)
	{
		LastResult = TEXT("none");
		ClearRoutePuzzle();
		PushEvent(FName("hack_start"), HackTitle.ToString(), Terminal);

		// No puzzle when Kaelen already has the digits (no phone when the hack began).
		bCodeRelay = bHasProtocol && Protocol.PuzzleType == ECNHackPuzzleType::SignalRoute;
		if (bCodeRelay && Tactical->IsHackSequenceLocked())
		{
			StartRoutePuzzle(Protocol);
		}
	}
}

// -------------------------------------------------------------------------------------------------
// Signal Route
// -------------------------------------------------------------------------------------------------

void UCNCompanionSubsystem::StartRoutePuzzle(const FHackingProtocolRow& Protocol)
{
	Route.Generate(Protocol.GridSize, Protocol.IceTiles, FMath::Rand());
	bRouteActive = Route.IsValid();
	bRouteTouchingIce = Route.IsTouchingIce();
	GlitchBPMThreshold = Protocol.GlitchBPMThreshold;
	GlitchInterval = FMath::Max(0.25f, Protocol.GlitchInterval);
	GlitchAccumulator = 0.0f;
	++Revision;

	UE_LOG(LogCNHacking, Log, TEXT("Companion: Signal Route %dx%d, %d ICE, glitch above %.0f BPM"),
		Route.GetSize(), Route.GetSize(), Protocol.IceTiles, GlitchBPMThreshold);

	if (bPhoneConnected && !bRemoteRoute)
	{
		UCNMessageSubsystem::SendHUD(GetGameInstance(), LOCTEXT("RouteOnPhone", "SIGNAL ROUTE OPEN ON COMPANION"), ECNMessageSeverity::Info, 3.0f);
	}
}

void UCNCompanionSubsystem::ClearRoutePuzzle()
{
	Route.Reset();
	bRouteActive = false;
	bRouteTouchingIce = false;
	GlitchAccumulator = 0.0f;
}

void UCNCompanionSubsystem::OnRouteChanged(bool bPlayerMove)
{
	++Revision;

	if (bRemoteRoute)
	{
		// Whisper's route: ICE raises her Trace (the component listens), success breaches the terminal.
		const bool bTouching = Route.IsTouchingIce();
		if (bTouching && !bRouteTouchingIce && bPlayerMove)
		{
			++AlertSerial;
			PushEvent(FName("ice_trace"), TEXT("whisper"), HackTerminal.Get());
			OnRemoteRouteIce.Broadcast();
		}
		bRouteTouchingIce = bTouching;

		if (Route.IsSolved())
		{
			UE_LOG(LogCNHacking, Log, TEXT("Companion: remote Signal Route solved"));
			ATerminal* Terminal = HackTerminal.Get();
			EndRemoteRoute(true);
			if (Terminal)
			{
				Terminal->CompleteTerminalHack();
			}
		}
		return;
	}

	UTacticalComponent* Tactical = GetTactical();
	if (!Tactical || !Tactical->IsCurrentlyHacking()) return;

	// A trace fires once per new ICE contact, and only for the player's own move: a glitch that
	// happens to touch ICE is not punished, but the contact must be broken before it can trace again.
	const bool bTouching = Route.IsTouchingIce();
	if (bTouching && !bRouteTouchingIce && bPlayerMove)
	{
		++AlertSerial;
		PushEvent(FName("ice_trace"), FString(), HackTerminal.Get());
		Tactical->ApplyHackError(
			LOCTEXT("IceTrace", "ICE TRACE! ALARM TRIGGERED. REROUTE THE SIGNAL."),
			FName("HackIceTrace"));
	}
	bRouteTouchingIce = bTouching;

	if (Route.IsSolved())
	{
		UE_LOG(LogCNHacking, Log, TEXT("Companion: Signal Route solved, code sent to Kaelen"));
		ClearRoutePuzzle();
		PushEvent(FName("hack_code"), FString(), HackTerminal.Get());
		Tactical->UnlockHackSequence(true); // Broadcasts the digits: the phone switches to the relay view.
	}
}

// -------------------------------------------------------------------------------------------------
// Status, debug
// -------------------------------------------------------------------------------------------------

void UCNCompanionSubsystem::BroadcastStatus()
{
	OnCompanionStatusChanged.Broadcast(bListening, GetCompanionUrl(), GetPairCode(), bPhoneConnected);
}

void UCNCompanionSubsystem::LogStatus() const
{
	UE_LOG(LogCNHacking, Display, TEXT("Companion: listening=%d url=%s code=%s phone=%d hack=%d route=%d solved=%d ice=%d"),
		bListening ? 1 : 0, *CompanionUrl, *PairCode, bPhoneConnected ? 1 : 0, bHackActive ? 1 : 0, bRouteActive ? 1 : 0,
		(bRouteActive && Route.IsSolved()) ? 1 : 0, (bRouteActive && Route.IsTouchingIce()) ? 1 : 0);
	UE_LOG(LogCNHacking, Display, TEXT("Companion: epoch=%d seq=%d queued=%d mapIds=%d abilityHandler=%d remoteRoute=%d"),
		Epoch, GetLatestEventSeq(), Events.Num(), MapIdToActor.Num(), WhisperAbilityHandler.IsBound() ? 1 : 0, bRemoteRoute ? 1 : 0);
}

void UCNCompanionSubsystem::CheatSolveRoute()
{
	if (!bRouteActive)
	{
		UE_LOG(LogCNHacking, Warning, TEXT("Companion: no active Signal Route puzzle"));
		return;
	}
	UE_LOG(LogCNHacking, Log, TEXT("Companion: cheat solve"));
	Route.ForceSolve();
	OnRouteChanged(false);
}

// -------------------------------------------------------------------------------------------------
// Whisper Ops: event queue
// -------------------------------------------------------------------------------------------------

int32 UCNCompanionSubsystem::PushEvent(FName Type, const FString& Text, AActor* Subject)
{
	FCNCompanionEvent Event;
	Event.Seq = NextEventSeq++;
	Event.Time = FPlatformTime::Seconds() - StartTime;
	Event.Type = Type;
	// Dialogue lines ("say") carry speaker, duration, audio file and subtitle, so they get more room.
	Event.Text = Text.Left(Type == FName("say") ? 400 : 160);
	Event.SubjectId = GetMapId(Subject);

	if (Events.Num() >= CNCompanion::MaxQueuedEvents)
	{
		Events.RemoveAt(0, Events.Num() - CNCompanion::MaxQueuedEvents + 1);
	}
	Events.Add(MoveTemp(Event));

	const int32 Seq = Events.Last().Seq;
	UE_LOG(LogCNHacking, Verbose, TEXT("Companion: event %d %s \"%s\""), Seq, *Type.ToString(), *Events.Last().Text);

	// Listeners may push events of their own (dialogue -> "say"), so nothing below may touch Events.
	OnEventPushed.Broadcast(Type, Text, Subject);
	return Seq;
}

// -------------------------------------------------------------------------------------------------
// Whisper Ops: camera feed (step 6)
// -------------------------------------------------------------------------------------------------

TUniquePtr<FHttpServerResponse> UCNCompanionSubsystem::ProcessCam(const TMap<FString, FString>& Query)
{
	int32 Id = INDEX_NONE;
	if (!CNCompanion::ParseInt(Query.Find(TEXT("id")), Id))
	{
		return CNCompanion::MakeError(TEXT("id"), EHttpServerResponseCodes::BadRequest);
	}
	ACNSecurityCamera* Camera = Cast<ACNSecurityCamera>(FindMapActor(Id));
	UWorld* World = Camera ? Camera->GetWorld() : nullptr;
	if (!Camera || !World)
	{
		return CNCompanion::MakeError(TEXT("camera"), EHttpServerResponseCodes::NotFound);
	}

	// No picture: the phone shows NO SIGNAL with the reason. 409 = "try again later".
	UCNWhisperOpsComponent* Ops = WhisperOps.Get();
	const TCHAR* NoSignal = nullptr;
	if (Ops && Ops->GetLinkState() == ECNWhisperLinkState::Blackout) NoSignal = TEXT("blackout");
	else if (Ops && Ops->GetLinkState() == ECNWhisperLinkState::ReverseHack) NoSignal = TEXT("reverse");
	else if (Camera->GetCameraState() == ECNCameraState::Looped) NoSignal = TEXT("looped");
	else if (Camera->GetCameraState() == ECNCameraState::Disabled) NoSignal = TEXT("off");
	if (NoSignal)
	{
		return CNCompanion::MakeError(NoSignal, EHttpServerResponseCodes::Conflict);
	}

	const double Now = FPlatformTime::Seconds();
	if (CamJpeg.Num() == 0 || CamJpegId != Id || Now - CamJpegTime >= CNCompanion::CamFrameInterval)
	{
		ACNCameraFeed* Feed = CameraFeed.Get();
		if (!Feed || Feed->GetWorld() != World)
		{
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			SpawnParams.ObjectFlags |= RF_Transient;
			Feed = World->SpawnActor<ACNCameraFeed>(ACNCameraFeed::StaticClass(), FTransform::Identity, SpawnParams);
			CameraFeed = Feed;
		}

		TArray<uint8> Jpeg;
		if (!Feed || !Feed->CaptureJpeg(Camera, CNCompanion::CamJpegQuality, Jpeg))
		{
			return CNCompanion::MakeError(TEXT("capture"), EHttpServerResponseCodes::ServerError);
		}

		// Watching costs Trace (GO 6: B1): charged per new frame for the time since the previous one,
		// capped so reopening the feed after a pause does not charge the gap.
		if (Ops && !World->IsPaused() && CamJpegTime > 0.0)
		{
			Ops->AddTrace(CamTracePerSecond * static_cast<float>(FMath::Min(Now - CamJpegTime, CNCompanion::CamTraceMaxGap)));
		}

		CamJpeg = MoveTemp(Jpeg);
		CamJpegId = Id;
		CamJpegTime = Now;
	}

	TArray<uint8> Body = CamJpeg;
	TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(MoveTemp(Body), FString(TEXT("image/jpeg")));
	Response->Headers.Add(TEXT("Cache-Control"), TArray<FString>{ TEXT("no-store") });
	return Response;
}

// -------------------------------------------------------------------------------------------------
// Whisper Ops: encrypted logs (step 5b)
// -------------------------------------------------------------------------------------------------

TUniquePtr<FHttpServerResponse> UCNCompanionSubsystem::ProcessLogs(ECNCompanionRoute InRoute, const TMap<FString, FString>& Query)
{
	UCNLogSubsystem* Logs = GetGameInstance() ? GetGameInstance()->GetSubsystem<UCNLogSubsystem>() : nullptr;
	if (!Logs)
	{
		return CNCompanion::MakeError(TEXT("unavailable"), EHttpServerResponseCodes::ServerError);
	}

	if (InRoute == ECNCompanionRoute::Logs)
	{
		return CNCompanion::MakeJson(Logs->BuildPhoneJson());
	}

	int32 Id = INDEX_NONE;
	if (!CNCompanion::ParseInt(Query.Find(TEXT("id")), Id))
	{
		return CNCompanion::MakeError(TEXT("id"), EHttpServerResponseCodes::BadRequest);
	}

	bool bOk = false;
	FString Reason;
	const UWorld* World = GetGameInstance()->GetWorld();
	if (World && World->IsPaused())
	{
		Reason = TEXT("paused");
	}
	else if (InRoute == ECNCompanionRoute::Decrypt)
	{
		// Answer = fragment indices in bar order, e.g. "3,0,5". Only digits and commas.
		const FString* AnswerText = Query.Find(TEXT("answer"));
		bool bValidAnswer = AnswerText && !AnswerText->IsEmpty() && AnswerText->Len() <= 64;
		for (int32 I = 0; bValidAnswer && I < AnswerText->Len(); ++I)
		{
			const TCHAR Char = (*AnswerText)[I];
			bValidAnswer = FChar::IsDigit(Char) || Char == TEXT(',');
		}
		if (!bValidAnswer)
		{
			return CNCompanion::MakeError(TEXT("answer"), EHttpServerResponseCodes::BadRequest);
		}
		bOk = Logs->TryDecrypt(Id, *AnswerText, Reason);
	}
	else
	{
		bOk = Logs->TrySendToCodex(Id, Reason);
	}

	UE_LOG(LogCNLogs, Log, TEXT("Companion: %s id=%d -> %s %s"),
		InRoute == ECNCompanionRoute::Decrypt ? TEXT("decrypt") : TEXT("codex"), Id, bOk ? TEXT("ok") : TEXT("denied"), *Reason);

	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetBoolField(TEXT("ok"), bOk);
	Root->SetNumberField(TEXT("id"), Id);
	Root->SetStringField(TEXT("reason"), Reason);
	Root->SetNumberField(TEXT("logRev"), Logs->GetRevision());
	Root->SetNumberField(TEXT("seq"), GetLatestEventSeq());

	FString Json;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
	FJsonSerializer::Serialize(Root, Writer);
	return CNCompanion::MakeJson(Json);
}

// -------------------------------------------------------------------------------------------------
// Whisper Ops: abilities
// -------------------------------------------------------------------------------------------------

TUniquePtr<FHttpServerResponse> UCNCompanionSubsystem::ProcessAbility(const TMap<FString, FString>& Query)
{
	const FString* NameText = Query.Find(TEXT("name"));
	if (!NameText || !CNCompanion::IsValidAbilityName(*NameText))
	{
		return CNCompanion::MakeError(TEXT("name"), EHttpServerResponseCodes::BadRequest);
	}

	FCNWhisperAbilityRequest Request;
	Request.Ability = FName(**NameText);

	if (const FString* ArgText = Query.Find(TEXT("arg")))
	{
		if (!CNCompanion::IsValidAbilityArg(*ArgText))
		{
			return CNCompanion::MakeError(TEXT("arg"), EHttpServerResponseCodes::BadRequest);
		}
		Request.Arg = *ArgText;
	}

	// Optional target (map id from GET /map).
	if (const FString* TargetText = Query.Find(TEXT("target")))
	{
		if (!CNCompanion::ParseInt(TargetText, Request.TargetId))
		{
			return CNCompanion::MakeError(TEXT("target"), EHttpServerResponseCodes::BadRequest);
		}
		Request.Target = FindMapActor(Request.TargetId);
	}

	// Optional map point; x and y come together.
	const FString* XText = Query.Find(TEXT("x"));
	const FString* YText = Query.Find(TEXT("y"));
	if (XText || YText)
	{
		double X = 0.0;
		double Y = 0.0;
		if (!CNCompanion::ParseDouble(XText, X) || !CNCompanion::ParseDouble(YText, Y))
		{
			return CNCompanion::MakeError(TEXT("xy"), EHttpServerResponseCodes::BadRequest);
		}
		const UTacticalComponent* Tactical = GetTactical();
		const AActor* Player = Tactical ? Tactical->GetOwner() : nullptr;
		Request.Location = FVector(X, Y, Player ? Player->GetActorLocation().Z : 0.0);
		Request.bHasLocation = true;
	}

	// Gameplay-independent refusals. Everything else (cooldowns, Trace, valid targets) is the handler's call.
	FCNWhisperAbilityResult Result;
	const double Now = FPlatformTime::Seconds();
	const UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;

	if (Now - LastAbilityTime < CNCompanion::AbilityMinIntervalSeconds)
	{
		Result.Reason = TEXT("busy");
	}
	else if (!GetTactical())
	{
		Result.Reason = TEXT("noplayer");
	}
	else if (World && World->IsPaused())
	{
		Result.Reason = TEXT("paused");
	}
	else if (Request.TargetId != INDEX_NONE && !Request.Target)
	{
		Result.Reason = TEXT("target");
	}
	else
	{
		LastAbilityTime = Now;
		if (WhisperAbilityHandler.IsBound())
		{
			Result = WhisperAbilityHandler.Execute(Request);
		}
		else if (OnWhisperAbilityRequested.IsBound())
		{
			OnWhisperAbilityRequested.Broadcast(Request);
			Result.bAccepted = true;
		}
		else
		{
			Result.Reason = TEXT("unavailable");
		}
	}

	if (Result.Reason != TEXT("busy"))
	{
		PushEvent(Result.bAccepted ? FName("ability") : FName("ability_denied"), Request.Ability.ToString(), Request.Target);
	}

	UE_LOG(LogCNHacking, Log, TEXT("Companion: ability %s target=%d -> %s %s"),
		*Request.Ability.ToString(), Request.TargetId, Result.bAccepted ? TEXT("ok") : TEXT("denied"), *Result.Reason);

	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetBoolField(TEXT("ok"), Result.bAccepted);
	Root->SetStringField(TEXT("name"), Request.Ability.ToString());
	Root->SetStringField(TEXT("reason"), Result.Reason);
	Root->SetNumberField(TEXT("seq"), GetLatestEventSeq());

	FString Json;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
	FJsonSerializer::Serialize(Root, Writer);
	return CNCompanion::MakeJson(Json);
}

// -------------------------------------------------------------------------------------------------
// Whisper Ops: schematic map
// -------------------------------------------------------------------------------------------------

void UCNCompanionSubsystem::ResetMapIds(UWorld* World)
{
	MapWorld = World;
	ActorToMapId.Reset();
	MapIdToActor.Reset();
	NextMapId = 1;
	MapBounds = FBox2D(ForceInit);
	CachedMapJson.Reset();
	CachedMapTime = -1000.0;
}

int32 UCNCompanionSubsystem::GetMapId(AActor* Actor)
{
	if (!Actor) return INDEX_NONE;

	UWorld* World = Actor->GetWorld();
	if (World != MapWorld.Get())
	{
		ResetMapIds(World);
	}

	if (const int32* Existing = ActorToMapId.Find(FObjectKey(Actor)))
	{
		return *Existing;
	}

	const int32 NewId = NextMapId++;
	ActorToMapId.Add(FObjectKey(Actor), NewId);
	MapIdToActor.Add(NewId, Actor);
	return NewId;
}

AActor* UCNCompanionSubsystem::FindMapActor(int32 MapId) const
{
	const TWeakObjectPtr<AActor>* Found = MapIdToActor.Find(MapId);
	return Found ? Found->Get() : nullptr;
}

TUniquePtr<FHttpServerResponse> UCNCompanionSubsystem::ProcessAudio(const TMap<FString, FString>& Query)
{
	const FString* FileParam = Query.Find(TEXT("f"));
	const FString FileName = FileParam ? *FileParam : FString();
	const TCHAR* ContentType = CNCompanion::AudioContentType(FileName);
	if (!ContentType)
	{
		return CNCompanion::MakeError(TEXT("file"), EHttpServerResponseCodes::BadRequest);
	}

	const FString Key = FileName.ToLower();
	const TArray<uint8>* Cached = AudioCache.Find(Key);
	if (!Cached)
	{
		const FString Path = FPaths::Combine(CNCompanion::GetAudioDir(), FileName);
		const int64 Size = IFileManager::Get().FileSize(*Path);
		if (Size <= 0)
		{
			UE_LOG(LogCNHacking, Warning, TEXT("Companion: phone audio %s not found (%s)"), *FileName, *FPaths::ConvertRelativePathToFull(Path));
			return CNCompanion::MakeError(TEXT("notfound"), EHttpServerResponseCodes::NotFound);
		}
		if (Size > CNCompanion::MaxAudioFileBytes)
		{
			UE_LOG(LogCNHacking, Warning, TEXT("Companion: phone audio %s is %lld bytes, the limit is %lld"), *FileName, Size, CNCompanion::MaxAudioFileBytes);
			return CNCompanion::MakeError(TEXT("toolarge"), EHttpServerResponseCodes::BadRequest);
		}

		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *Path))
		{
			UE_LOG(LogCNHacking, Warning, TEXT("Companion: could not read phone audio %s"), *FileName);
			return CNCompanion::MakeError(TEXT("read"), EHttpServerResponseCodes::ServerError);
		}

		if (AudioCacheBytes + Bytes.Num() > CNCompanion::MaxAudioCacheBytes)
		{
			AudioCache.Reset();
			AudioCacheBytes = 0;
		}
		AudioCacheBytes += Bytes.Num();
		Cached = &AudioCache.Add(Key, MoveTemp(Bytes));
	}

	TArray<uint8> Body = *Cached;
	TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(MoveTemp(Body), FString(ContentType));
	// The file does not change during a run; let the phone keep it instead of fetching it per line.
	Response->Headers.Add(TEXT("Cache-Control"), TArray<FString>{ TEXT("private, max-age=600") });
	return Response;
}

TUniquePtr<FHttpServerResponse> UCNCompanionSubsystem::MakeMapResponse()
{
	const double Now = FPlatformTime::Seconds();
	const UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (CachedMapJson.IsEmpty() || World != MapWorld.Get() || Now - CachedMapTime >= CNCompanion::MapCacheSeconds)
	{
		CachedMapJson = BuildMapJson();
		CachedMapTime = Now;
	}
	return CNCompanion::MakeJson(CachedMapJson);
}

FString UCNCompanionSubsystem::BuildMapJson()
{
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (World != MapWorld.Get())
	{
		ResetMapIds(World);
	}

	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("t"), FMath::RoundToDouble((FPlatformTime::Seconds() - StartTime) * 10.0) / 10.0);
	Root->SetStringField(TEXT("level"), CNCompanion::CleanMapName(World));

	auto AddPoint = [this](const FVector& Location)
	{
		MapBounds += FVector2D(Location.X, Location.Y);
	};

	// Player.
	const UTacticalComponent* Tactical = GetTactical();
	AActor* Player = Tactical ? Tactical->GetOwner() : nullptr;
	TSharedPtr<FJsonObject> PlayerJson;
	if (Player)
	{
		const FVector Location = Player->GetActorLocation();
		const TSharedRef<FJsonObject> PlayerObject = MakeShared<FJsonObject>();
		PlayerObject->SetNumberField(TEXT("id"), GetMapId(Player));
		CNCompanion::SetInt(PlayerObject, TEXT("x"), Location.X);
		CNCompanion::SetInt(PlayerObject, TEXT("y"), Location.Y);
		CNCompanion::SetInt(PlayerObject, TEXT("z"), Location.Z);
		CNCompanion::SetInt(PlayerObject, TEXT("yaw"), Player->GetActorRotation().Yaw);
		Root->SetObjectField(TEXT("player"), PlayerObject);
		PlayerJson = PlayerObject;
		AddPoint(Location);
	}

	TArray<TSharedPtr<FJsonValue>> EnemiesJson;
	TArray<TSharedPtr<FJsonValue>> DoorsJson;
	TArray<TSharedPtr<FJsonValue>> TerminalsJson;
	TArray<TSharedPtr<FJsonValue>> HidesJson;
	TArray<TSharedPtr<FJsonValue>> CamerasJson;
	bool bPlayerHidden = false;

	if (World)
	{
		// Enemies: one entry per possessed AI pawn, with its vision cone.
		for (TActorIterator<AStateAIController> It(World); It; ++It)
		{
			AStateAIController* Controller = *It;
			APawn* EnemyPawn = Controller ? Controller->GetPawn() : nullptr;
			if (!EnemyPawn) continue;

			const FVector Location = EnemyPawn->GetActorLocation();
			const TCHAR* State = TEXT("patrol");
			if (Controller->IsPawnIncapacitated())      State = TEXT("down");
			else if (Controller->TargetPlayer)          State = TEXT("alert");
			else if (Controller->bSuspectAttention)     State = TEXT("suspicious");
			else if (Controller->bIsInvestigating)      State = TEXT("search");

			const TSharedRef<FJsonObject> EnemyJson = MakeShared<FJsonObject>();
			EnemyJson->SetNumberField(TEXT("id"), GetMapId(EnemyPawn));
			EnemyJson->SetStringField(TEXT("type"), CNCompanion::ArchetypeCode(Controller->EnemyArchetype));
			CNCompanion::SetInt(EnemyJson, TEXT("x"), Location.X);
			CNCompanion::SetInt(EnemyJson, TEXT("y"), Location.Y);
			CNCompanion::SetInt(EnemyJson, TEXT("z"), Location.Z);
			CNCompanion::SetInt(EnemyJson, TEXT("yaw"), EnemyPawn->GetActorRotation().Yaw);
			EnemyJson->SetStringField(TEXT("state"), State);
			CNCompanion::SetInt(EnemyJson, TEXT("cone"), Controller->VisionConeHalfAngleDegrees);
			CNCompanion::SetInt(EnemyJson, TEXT("range"), Controller->SightConfig ? Controller->SightConfig->SightRadius : 0.0);
			const UCNWhisperOpsComponent* Ops = WhisperOps.Get();
			EnemyJson->SetBoolField(TEXT("pinged"), Ops && Ops->IsEnemyPinged(EnemyPawn));
			EnemiesJson.Add(MakeShared<FJsonValueObject>(EnemyJson));
			AddPoint(Location);
		}

		// Searchlight drones (S4): not AI pawns. "near" leaves out the dark ground under the drone.
		bool bAnyDrone = false;
		for (TActorIterator<ACNPatrolDrone> It(World); It; ++It)
		{
			ACNPatrolDrone* Drone = *It;
			const FVector Location = Drone->GetActorLocation();
			const ECNDroneState DroneState = Drone->GetDroneState();
			const TCHAR* State = TEXT("patrol");
			if (DroneState == ECNDroneState::Locked)       State = TEXT("alert");
			else if (DroneState == ECNDroneState::Offline) State = TEXT("off");

			float Near = 0.0f;
			float Far = 0.0f;
			float HalfAngle = 0.0f;
			Drone->GetLitGround(Near, Far, HalfAngle);

			const TSharedRef<FJsonObject> DroneJson = MakeShared<FJsonObject>();
			DroneJson->SetNumberField(TEXT("id"), GetMapId(Drone));
			DroneJson->SetStringField(TEXT("type"), TEXT("searchlight"));
			CNCompanion::SetInt(DroneJson, TEXT("x"), Location.X);
			CNCompanion::SetInt(DroneJson, TEXT("y"), Location.Y);
			CNCompanion::SetInt(DroneJson, TEXT("z"), Location.Z);
			CNCompanion::SetInt(DroneJson, TEXT("yaw"), Drone->GetActorRotation().Yaw);
			DroneJson->SetStringField(TEXT("state"), State);
			CNCompanion::SetInt(DroneJson, TEXT("cone"), HalfAngle);
			CNCompanion::SetInt(DroneJson, TEXT("near"), Near);
			CNCompanion::SetInt(DroneJson, TEXT("range"), Far);
			const UCNWhisperOpsComponent* Ops = WhisperOps.Get();
			DroneJson->SetBoolField(TEXT("pinged"), Ops && Ops->IsEnemyPinged(Drone));
			EnemiesJson.Add(MakeShared<FJsonValueObject>(DroneJson));
			AddPoint(Location);
			bAnyDrone = true;
		}

		// Grid dip: only where there are drones that it blinds. dip = seconds until it starts, out = seconds left (0 = no limit).
		const UCNSyncCycleSubsystem* Grid = bAnyDrone ? UCNSyncCycleSubsystem::Get(World) : nullptr;
		if (Grid && (!Grid->IsPowered() || Grid->GetSecondsToDip() >= 0.0f))
		{
			const bool bPowered = Grid->IsPowered();
			const double Seconds = bPowered ? Grid->GetSecondsToDip() : Grid->GetOutageSecondsLeft();
			const TCHAR* Field = bPowered ? TEXT("dip") : TEXT("out");
			const TSharedRef<FJsonObject> GridJson = MakeShared<FJsonObject>();
			GridJson->SetNumberField(Field, FMath::RoundToDouble(Seconds * 10.0) / 10.0);
			Root->SetObjectField(TEXT("grid"), GridJson);
		}

		for (TActorIterator<ABlastDoor> It(World); It; ++It)
		{
			ABlastDoor* Door = *It;
			const FVector Location = Door->GetActorLocation();
			const TSharedRef<FJsonObject> DoorJson = MakeShared<FJsonObject>();
			DoorJson->SetNumberField(TEXT("id"), GetMapId(Door));
			CNCompanion::SetInt(DoorJson, TEXT("x"), Location.X);
			CNCompanion::SetInt(DoorJson, TEXT("y"), Location.Y);
			CNCompanion::SetInt(DoorJson, TEXT("z"), Location.Z);
			CNCompanion::SetInt(DoorJson, TEXT("yaw"), Door->GetActorRotation().Yaw);
			DoorJson->SetBoolField(TEXT("open"), Door->bIsUnlocked);
			DoorsJson.Add(MakeShared<FJsonValueObject>(DoorJson));
			AddPoint(Location);
		}

		for (TActorIterator<ATerminal> It(World); It; ++It)
		{
			ATerminal* Terminal = *It;
			const FVector Location = Terminal->GetActorLocation();
			const TSharedRef<FJsonObject> TerminalJson = MakeShared<FJsonObject>();
			TerminalJson->SetNumberField(TEXT("id"), GetMapId(Terminal));
			CNCompanion::SetInt(TerminalJson, TEXT("x"), Location.X);
			CNCompanion::SetInt(TerminalJson, TEXT("y"), Location.Y);
			CNCompanion::SetInt(TerminalJson, TEXT("z"), Location.Z);
			TerminalJson->SetBoolField(TEXT("hacked"), Terminal->bIsHacked);
			TerminalJson->SetNumberField(TEXT("door"), GetMapId(Terminal->LinkedDoor));
			TerminalsJson.Add(MakeShared<FJsonValueObject>(TerminalJson));
			AddPoint(Location);
		}

		for (TActorIterator<AHidingSpot> It(World); It; ++It)
		{
			AHidingSpot* Spot = *It;
			const FVector Location = Spot->GetActorLocation();
			const bool bBusy = Spot->OccupantActor != nullptr;
			bPlayerHidden |= (Player && Spot->OccupantActor == Player);

			const TSharedRef<FJsonObject> HideJson = MakeShared<FJsonObject>();
			HideJson->SetNumberField(TEXT("id"), GetMapId(Spot));
			CNCompanion::SetInt(HideJson, TEXT("x"), Location.X);
			CNCompanion::SetInt(HideJson, TEXT("y"), Location.Y);
			CNCompanion::SetInt(HideJson, TEXT("z"), Location.Z);
			HideJson->SetBoolField(TEXT("busy"), bBusy);
			HidesJson.Add(MakeShared<FJsonValueObject>(HideJson));
			AddPoint(Location);
		}

		// Security cameras (Whisper Ops step 3): live view direction and state for the phone map.
		for (TActorIterator<ACNSecurityCamera> It(World); It; ++It)
		{
			ACNSecurityCamera* Camera = *It;
			const FVector Location = Camera->GetActorLocation();
			const TSharedRef<FJsonObject> CameraJson = MakeShared<FJsonObject>();
			const int32 CameraId = GetMapId(Camera);
			CameraJson->SetNumberField(TEXT("id"), CameraId);
			CameraJson->SetStringField(TEXT("name"), Camera->CameraName.IsEmpty() ? FString::Printf(TEXT("CAM-%d"), CameraId) : Camera->CameraName);
			CNCompanion::SetInt(CameraJson, TEXT("x"), Location.X);
			CNCompanion::SetInt(CameraJson, TEXT("y"), Location.Y);
			CNCompanion::SetInt(CameraJson, TEXT("z"), Location.Z);
			CNCompanion::SetInt(CameraJson, TEXT("yaw"), Camera->GetViewYaw());
			CNCompanion::SetInt(CameraJson, TEXT("cone"), Camera->ViewHalfAngle);
			CNCompanion::SetInt(CameraJson, TEXT("range"), Camera->ViewDistance);
			CameraJson->SetStringField(TEXT("state"), ACNSecurityCamera::StateCode(Camera->GetCameraState()));
			CNCompanion::SetInt(CameraJson, TEXT("det"), Camera->GetDetection() * 100.0f);
			CameraJson->SetNumberField(TEXT("left"), FMath::RoundToDouble(Camera->GetLoopTimeLeft() * 10.0) / 10.0);
			CamerasJson.Add(MakeShared<FJsonValueObject>(CameraJson));
			AddPoint(Location);
		}
	}

	if (PlayerJson.IsValid())
	{
		PlayerJson->SetBoolField(TEXT("hidden"), bPlayerHidden);
	}

	Root->SetArrayField(TEXT("enemies"), EnemiesJson);
	Root->SetArrayField(TEXT("doors"), DoorsJson);
	Root->SetArrayField(TEXT("terminals"), TerminalsJson);
	Root->SetArrayField(TEXT("hides"), HidesJson);
	Root->SetArrayField(TEXT("cameras"), CamerasJson);

	Root->SetArrayField(TEXT("walls"), World && Player
		? CNCompanion::BuildMapWalls(World, Player->GetActorLocation().Z)
		: TArray<TSharedPtr<FJsonValue>>());

	// Grow-only bounds (padded) so the phone can scale the map without it jumping around.
	TArray<TSharedPtr<FJsonValue>> BoundsJson;
	if (MapBounds.bIsValid)
	{
		BoundsJson.Add(MakeShared<FJsonValueNumber>(FMath::RoundToDouble(MapBounds.Min.X - CNCompanion::MapBoundsPadding)));
		BoundsJson.Add(MakeShared<FJsonValueNumber>(FMath::RoundToDouble(MapBounds.Min.Y - CNCompanion::MapBoundsPadding)));
		BoundsJson.Add(MakeShared<FJsonValueNumber>(FMath::RoundToDouble(MapBounds.Max.X + CNCompanion::MapBoundsPadding)));
		BoundsJson.Add(MakeShared<FJsonValueNumber>(FMath::RoundToDouble(MapBounds.Max.Y + CNCompanion::MapBoundsPadding)));
	}
	Root->SetArrayField(TEXT("bounds"), BoundsJson);

	FString Json;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
	FJsonSerializer::Serialize(Root, Writer);
	return Json;
}

// -------------------------------------------------------------------------------------------------
// Whisper Ops: gameplay component + remote Signal Route
// -------------------------------------------------------------------------------------------------

void UCNCompanionSubsystem::RegisterWhisperOps(UCNWhisperOpsComponent* Component)
{
	if (!Component) return;

	WhisperOps = Component;
	WhisperAbilityHandler.BindUObject(Component, &UCNWhisperOpsComponent::HandleAbility);
	UE_LOG(LogCNHacking, Log, TEXT("Companion: Whisper Ops bound to %s"), *GetNameSafe(Component->GetOwner()));
}

void UCNCompanionSubsystem::UnregisterWhisperOps(UCNWhisperOpsComponent* Component)
{
	if (!Component || WhisperOps.Get() != Component) return;

	WhisperOps.Reset();
	WhisperAbilityHandler.Unbind();
}

bool UCNCompanionSubsystem::StartRemoteRoute(ATerminal* Terminal, FString& OutReason)
{
	if (!Terminal)
	{
		OutReason = TEXT("target");
		return false;
	}
	if (Terminal->bIsHacked)
	{
		OutReason = TEXT("hacked");
		return false;
	}
	const UCNIdentifyComponent* Identify = Terminal->FindComponentByClass<UCNIdentifyComponent>();
	if (Identify && Identify->HasQuestions())
	{
		// S8: this one asks who is standing in front of it, so only Kaelen can hack it.
		OutReason = TEXT("unavailable");
		return false;
	}
	if (bHackActive)
	{
		// Kaelen is on a terminal, or Whisper already runs a route.
		OutReason = TEXT("busy");
		return false;
	}

	const FHackingProtocolRow Protocol = Terminal->GetProtocolData();

	bRemoteRoute = true;
	bHackActive = true;
	HackTitle = Protocol.ProtocolTitle;
	HackSequence.Reset();
	HackStep = 0;
	HackTerminal = Terminal;
	LastResult = TEXT("none");
	ClearRoutePuzzle();
	StartRoutePuzzle(Protocol); // Remote hacks always use Signal Route, whatever PuzzleType says.

	if (!bRouteActive)
	{
		bRemoteRoute = false;
		bHackActive = false;
		HackTerminal.Reset();
		OutReason = TEXT("error");
		return false;
	}

	PushEvent(FName("hack_start"), Protocol.ProtocolTitle.ToString(), Terminal);
	UE_LOG(LogCNHacking, Log, TEXT("Companion: Whisper remote route on %s"), *GetNameSafe(Terminal));
	return true;
}

void UCNCompanionSubsystem::CancelRemoteRoute()
{
	if (bRemoteRoute)
	{
		EndRemoteRoute(false);
	}
}

void UCNCompanionSubsystem::EndRemoteRoute(bool bBreached)
{
	if (!bRemoteRoute) return;

	LastResult = bBreached ? TEXT("breached") : TEXT("aborted");
	++ResultSerial;
	PushEvent(FName("hack_result"), LastResult, HackTerminal.Get());

	bRemoteRoute = false;
	bHackActive = false;
	HackSequence.Reset();
	HackStep = 0;
	HackTerminal.Reset();
	ClearRoutePuzzle();
	++Revision;

	UE_LOG(LogCNHacking, Log, TEXT("Companion: remote route %s"), *LastResult);
	OnRemoteRouteEnded.Broadcast(bBreached);
}

#undef LOCTEXT_NAMESPACE
