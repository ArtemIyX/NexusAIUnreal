#include "SpatialNativeWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "AI/NavigationSystemBase.h"
#include "AIRuntime/RuntimeSpatialProtocol.h"
#include "Components/BoxComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/Engine.h"
#include "GameFramework/Actor.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavMesh/RecastNavMesh.h"
#include "NavigationSystem.h"
#include "Templates/UnrealTemplate.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include <utility>

namespace Nexus::Spatial::Tests
{
FSpatialNativeWorld::~FSpatialNativeWorld()
{
	Stop();
}

bool FSpatialNativeWorld::Start(double WallHeightCm, EWorldType::Type Type)
{
	return StartWorld(WallHeightCm, Type, false);
}

bool FSpatialNativeWorld::StartOverwatch(EWorldType::Type Type)
{
	constexpr double LowWallHeightCm = 90.0;
	return StartWorld(LowWallHeightCm, Type, true);
}

bool FSpatialNativeWorld::StartWorld(double WallHeightCm, EWorldType::Type Type, bool bHasRidge)
{
	if (!GEngine || World)
	{
		return false;
	}
	const FWorldInitializationValues Init = FWorldInitializationValues()
		.CreateNavigation(false).CreateAISystem(false).AllowAudioPlayback(false).RequiresHitProxies(false)
		.ShouldSimulatePhysics(false).EnableTraceCollision(true).SetTransactional(false).CreateFXSystem(false);
	World = UWorld::CreateWorld(Type, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
	if (!World)
	{
		return false;
	}
	GEngine->CreateNewWorldContext(Type).SetCurrentWorld(World);
	if (!BuildNavigation(WallHeightCm, bHasRidge))
	{
		return false;
	}
	if (Type != EWorldType::Editor)
	{
		World->InitializeActorsForPlay(FURL{});
		World->BeginPlay();
		World->SetBegunPlay(true);
	}
	return true;
}

bool FSpatialNativeWorld::StartRuntime(AIRuntime::EUnrealRuntimeHostMode Mode)
{
	return World && Runtime.StartRuntime(*World, Mode);
}

bool FSpatialNativeWorld::BuildPackageGeometry(UWorld& InWorld)
{
	FSpatialNativeWorld Geometry;
	Geometry.World = &InWorld;
	const bool bBuilt = Geometry.BuildNavigation(90.0, false);
	Geometry.World = nullptr;
	Geometry.Mesh = nullptr;
	return bBuilt;
}

bool FSpatialNativeWorld::BuildNavigation(double WallHeightCm, bool bHasRidge)
{
	// Bootstrap transient geometry using the editor build path without changing the project's runtime generation policy.
	const TGuardValue<decltype(World->WorldType), EWorldType::Type> Building(World->WorldType, EWorldType::Editor);
	FNavigationSystem::AddNavigationSystemToWorld(*World, FNavigationSystemRunMode::EditorMode);
	UNavigationSystemV1* Navigation = UNavigationSystemV1::GetCurrent(World);
	AActor* Floor = World->SpawnActor<AActor>();
	AActor* Wall = World->SpawnActor<AActor>();
	AActor* Island = World->SpawnActor<AActor>();
	ANavMeshBoundsVolume* Volume = World->SpawnActor<ANavMeshBoundsVolume>();
	if (!Navigation || !Floor || !Wall || !Island || !Volume)
	{
		return false;
	}
	const double WallHalfHeight = WallHeightCm * 0.5;
	if (!AddBox(*Floor, FVector(0, 0, -20), FVector(900, 900, 20), true)
		|| !AddBox(*Wall, FVector(0, 0, WallHalfHeight), FVector(15, 350, WallHalfHeight), true)
		|| !AddBox(*Island, FVector(1350, 0, -20), FVector(160, 160, 20), true)
		|| !AddBox(*Volume, FVector(0), FVector(1600, 1000, 280), false)
		|| (bHasRidge && !AddRidge()))
	{
		return false;
	}
	Navigation->OnNavigationBoundsUpdated(Volume);
	constexpr float SetupDeltaSeconds = 1.0F / 60.0F;
	Navigation->Tick(SetupDeltaSeconds);
	Navigation->Build();
	Mesh = Cast<ARecastNavMesh>(Navigation->GetDefaultNavDataInstance(FNavigationSystem::DontCreate));
	return Mesh && Mesh->GetNavMeshTilesCount() != 0;
}

bool FSpatialNativeWorld::ReplaceNavigation()
{
	if (!World || !Mesh)
	{
		return false;
	}
	const TGuardValue<decltype(World->WorldType), EWorldType::Type> Building(World->WorldType, EWorldType::Editor);
	UNavigationSystemV1* Navigation = UNavigationSystemV1::GetCurrent(World);
	if (!Navigation || !World->DestroyActor(Mesh, true))
	{
		return false;
	}
	Navigation->Build();
	Mesh = Cast<ARecastNavMesh>(Navigation->GetDefaultNavDataInstance(FNavigationSystem::DontCreate));
	return IsValid(Mesh) && Mesh->GetNavMeshTilesCount() != 0;
}

bool FSpatialNativeWorld::AddRidge()
{
	constexpr double CrestXCm = -400.0;
	constexpr double CrestHeightCm = 60.0;
	constexpr double RunCm = 250.0;
	constexpr double RidgeHalfWidthCm = 260.0;
	constexpr double RampHalfThicknessCm = 8.0;
	constexpr double SeamOverlapCm = 2.0;
	const double Pitch = FMath::RadiansToDegrees(FMath::Atan2(CrestHeightCm, RunCm));
	const double RampHalfLength = FMath::Sqrt(RunCm * RunCm + CrestHeightCm * CrestHeightCm) * 0.5;
	const FVector Extent(RampHalfLength + SeamOverlapCm, RidgeHalfWidthCm, RampHalfThicknessCm);
	for (const double Face : {-1.0, 1.0})
	{
		AActor* Ramp = World->SpawnActor<AActor>();
		const FRotator Rotation(-Face * Pitch, 0.0, 0.0);
		const FVector Top(CrestXCm + Face * RunCm * 0.5, 0.0, CrestHeightCm * 0.5);
		const FVector Centre = Top - Rotation.RotateVector(FVector(0.0, 0.0, RampHalfThicknessCm));
		if (!Ramp || !AddBox(*Ramp, Centre, Extent, true, Rotation))
		{
			return false;
		}
	}
	return true;
}

bool FSpatialNativeWorld::AddBox(AActor& Actor, const FVector& Position, const FVector& Extent, bool bIsObstacle,
	const FRotator& Rotation)
{
	UBoxComponent* Box = NewObject<UBoxComponent>(&Actor);
	if (!Box)
	{
		return false;
	}
	Box->SetBoxExtent(Extent);
	Box->SetMobility(EComponentMobility::Static);
	Box->SetCanEverAffectNavigation(bIsObstacle);
	Box->SetCollisionProfileName(
		bIsObstacle ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
	if (bIsObstacle)
	{
		Actor.SetRootComponent(Box);
		Box->SetWorldLocationAndRotation(Position, Rotation);
	}
	else
	{
		Box->SetupAttachment(Actor.GetRootComponent());
	}
	Actor.AddInstanceComponent(Box);
	Box->RegisterComponent();
	FNavigationSystem::UpdateComponentData(*Box);
	return true;
}

bool FSpatialNativeWorld::FindWallTile(FIntPoint& OutXY) const
{
	const FVector NearWall(-120, 110, 30);
	return Mesh && Mesh->GetNavMeshTileXY(NearWall, OutXY.X, OutXY.Y) && GetTileId(OutXY) != 0;
}

std::uint64_t FSpatialNativeWorld::GetTileId(const FIntPoint& XY) const
{
	TArray<FNavTileRef> Tiles;
	Mesh->GetNavMeshTilesAt(XY.X, XY.Y, Tiles);
	for (FNavTileRef Tile : Tiles)
	{
		if (Tile.IsValid())
		{
			return static_cast<std::uint64_t>(Tile);
		}
	}
	return 0;
}

void FSpatialNativeWorld::Step(int32 Count)
{
	constexpr float StepSeconds = 1.0F / 60.0F;
	const ELevelTick TickKind = World->WorldType == EWorldType::Editor ? LEVELTICK_ViewportsOnly : LEVELTICK_All;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		World->Tick(TickKind, StepSeconds);
	}
}

void FSpatialNativeWorld::TrackPhysics(const RuntimeSupport::TShared<INexusSpatialPhysicsProvider>& Provider)
{
	ProbedPhysics = Provider;
	PhysicsPump = FWorldDelegates::OnWorldPreActorTick.AddRaw(this, &FSpatialNativeWorld::PumpPhysics);
}

void FSpatialNativeWorld::PumpPhysics(UWorld* TickingWorld, ELevelTick, float)
{
	if (TickingWorld == World && ProbedPhysics && !bIsPhysicsPumpPaused)
	{
		ProbedPhysics->Pump();
	}
}

void FSpatialNativeWorld::Stop()
{
	if (!World)
	{
		return;
	}
	Runtime.Stop();
	if (PhysicsPump.IsValid())
	{
		FWorldDelegates::OnWorldPreActorTick.Remove(PhysicsPump);
		PhysicsPump.Reset();
		ProbedPhysics->BeginShutdown();
		ProbedPhysics.reset();
	}
	World->EndPlay(EEndPlayReason::Quit);
	World->DestroyWorld(false);
	GEngine->DestroyWorldContext(World);
	World = nullptr;
	Mesh = nullptr;
}

bool FSpatialNativeWorld::FindSourceRevision(FSpatialTileKey Key, FSpatialRevision& Out)
{
	if (!Mesh) { return false; }
	const FBox Bounds = Mesh->GetNavMeshTileBounds(FNavTileRef(Key.Tile));
	if (!Bounds.IsValid) { return false; }
	FSpatialUnrealSourceAddress Address;
	if (FindSpatialUnrealSource(GetNativeClientHandle(), Bounds.GetCenter(), Address) != ESpatialStatus::Ready
		|| Address.Revision.Key != Key) { return false; }
	Out = Address.Revision;
	return true;
}

bool FSpatialNativeWorld::PublishSource(const FSpatialRevision& Revision)
{
	FSpatialRevision Extracted;
	if (!FindSourceRevision(Revision.Key, Extracted)) { return false; }
	AIRuntime::FSpatialSourceKey Published;
	return PublishSpatialUnrealSource(GetNativeClientHandle(), Revision, Published) == ESpatialStatus::Ready;
}

bool FSpatialNativeWorld::AdvanceRuntimeIO(FSpatialUnrealClientProgress* OutNativeProgress)
{
	if (OutNativeProgress) { *OutNativeProgress = {}; }
	const auto Pump = [&]
	{
		FSpatialUnrealClientProgress Progress;
		const bool bPumped = PumpIO(&Progress);
		if (OutNativeProgress)
		{
			OutNativeProgress->RuntimeTick = Progress.RuntimeTick;
			OutNativeProgress->Popped += Progress.Popped;
			OutNativeProgress->Sent += Progress.Sent;
			OutNativeProgress->Replies += Progress.Replies;
			OutNativeProgress->Pending = Progress.Pending;
			OutNativeProgress->Navigation = Progress.Navigation;
			OutNativeProgress->Physics = Progress.Physics;
			OutNativeProgress->bClosing = Progress.bClosing;
		}
		return bPumped;
	};
	if (!Pump())
	{
		return false;
	}
	Step();
	if (!Pump())
	{
		return false;
	}
	AIRuntime::FRuntimeAdvanceResult Advanced;
	return AdvanceAI(1, Advanced) == AIRuntime::ERuntimeStatus::Ready && Pump();
}

ESpatialStatus FSpatialNativeWorld::WaitForPublication(AIRuntime::FSpatialClientTileToken Tile,
	AIRuntime::ESpatialPublication Kind, const FSpatialRevision& Revision, AIRuntime::FSpatialClientArtifactLease& Out)
{
	const auto Client = GetClientSession();
	if (!Client)
	{
		return ESpatialStatus::Unavailable;
	}
	constexpr std::size_t ProjectionsPerCandidate = 3;
	constexpr std::size_t ProbeRayBoundPerCandidate = 64;
	constexpr std::size_t ProviderPhaseSteps = 4;
	constexpr std::size_t FairnessRounds = 2;
	constexpr std::size_t AdmissionAndSealSteps = 2;
	constexpr std::size_t PinAndReleaseOperations = 2;
	constexpr std::size_t RayPacketsPerCandidate = (ProbeRayBoundPerCandidate + AIRuntime::SpatialMaxRaysPerDispatch - 1)
		/ AIRuntime::SpatialMaxRaysPerDispatch;
	constexpr std::size_t CoverProviderOperations = FSpatialCoverLimits::MaxSamples * (ProjectionsPerCandidate + RayPacketsPerCandidate);
	const std::size_t ArtifactBytes = Kind == AIRuntime::ESpatialPublication::Cover
		? FSpatialCoverArtifactCodec::MaxEncodedBytes : FSpatialTerrainArtifactCodec::MaxEncodedBytes;
	const std::size_t ReadbackOperations = PinAndReleaseOperations
		+ (ArtifactBytes + AIRuntime::SpatialMaxChunkBytes - 1) / AIRuntime::SpatialMaxChunkBytes;
	const std::size_t BuildOperations = Kind == AIRuntime::ESpatialPublication::Cover ? CoverProviderOperations : 1;
	// Begin preflight caps all attempted boundary columns, including projection rejects, at MaxSamples.
	// Each candidate has three sequential projections and at most 64 probe rays in this fixture.
	// Reserve dispatch, ACK admission, GT completion and result admission per operation, then fairness slack.
	// Pin/chunk/release and admission/sealing also consume owner steps; world frame rate never sets this bound.
	const int32 StepLimit = static_cast<int32>((BuildOperations + ReadbackOperations) * ProviderPhaseSteps * FairnessRounds + AdmissionAndSealSteps);
	struct FWaitProgress
	{
		std::uint64_t Frames = 0;
		std::uint64_t Projections = 0;
		std::uint64_t Rays = 0;
		std::uint64_t Admissions = 0;
		std::uint64_t CoverPublications = 0;
		std::uint64_t TerrainBuilds = 0;
		std::uint64_t CoverBegins = 0;
		std::uint64_t CoverAdvances = 0;
		std::uint64_t StaleResults = 0;
		std::uint64_t DispatchFailures = 0;
		std::uint64_t NativePopped = 0;
		std::uint64_t NativeSent = 0;
		std::uint64_t NativeReplies = 0;
		FSpatialUnrealClientProgress Native;
		AIRuntime::FSpatialServiceDiagnostics Last;
	};
	FWaitProgress Progress;
	int32 Attempts = 0;
	bool bLoggedTerminal = false;
	const auto Host = GetRuntimeHost();
	const auto Accumulate = [&]
	{
		AIRuntime::FSpatialServiceDiagnostics Frame;
		if (Host && Host->ReadSpatialServiceDiagnostics(Frame) == AIRuntime::ERuntimeStatus::Ready
			&& Frame.Tick > Progress.Last.Tick)
		{
			++Progress.Frames;
			Progress.Projections += Frame.Frame.Projections;
			Progress.Rays += Frame.Frame.Rays;
			Progress.Admissions += Frame.Frame.CoverAdmissions;
			Progress.CoverPublications += Frame.Frame.CoverPublications;
			Progress.TerrainBuilds += Frame.Frame.TerrainBuilds;
			Progress.CoverBegins += Frame.CoverBeginCalls;
			Progress.CoverAdvances += Frame.CoverAdvanceCalls;
			Progress.StaleResults += Frame.Frame.StaleResults;
			Progress.DispatchFailures += Frame.Frame.DispatchFailures;
			Progress.Last = Frame;
		}
	};
	const auto LogContext = [&](const TCHAR* Reason)
	{
		AIRuntime::FSpatialClientTileMirror Mirror;
		const auto Read = Client->ReadTileMirror(Tile, Mirror);
		AIRuntime::FRuntimeWorkerObservation RuntimeObservation;
		AIRuntime::FStageObservation Stage;
		const auto Observed = Host ? Host->TryObserve(RuntimeObservation) : AIRuntime::ERuntimeWorkerStatus::NotStarted;
		const auto StageRead = Host ? Host->ReadStageObservation(AIRuntime::SpatialStageId, Stage) : AIRuntime::ERuntimeStatus::NotPrepared;
		UE_LOG(LogTemp, Display, TEXT("NEXUS_SPATIAL_WAIT reason=%s kind=%u attempts=%d bound=%d mirror=%u cover=%u terrain=%u provider=%u cover_queued=%d cover_busy=%d terrain_queued=%d registered=%d client=%u server=%u spatial=%u outcome=%u operation=%llu"),
			Reason, static_cast<uint32>(Kind), Attempts, StepLimit, static_cast<uint32>(Read.Status),
			static_cast<uint32>(Mirror.Observation.CoverStatus), static_cast<uint32>(Mirror.Observation.TerrainStatus),
			static_cast<uint32>(Mirror.Observation.LastProviderStatus), Mirror.Observation.bCoverQueued,
			Mirror.Observation.bCoverBusy, Mirror.Observation.bTerrainQueued, Mirror.bRegistered,
			static_cast<uint32>(Mirror.LastResult.Status), static_cast<uint32>(Mirror.LastResult.Server.Status),
			static_cast<uint32>(Mirror.LastResult.Server.Spatial), static_cast<uint32>(Mirror.LastResult.Outcome), Mirror.LastOperation);
		const auto LogRevision = [](const TCHAR* Label, const FSpatialRevision& Value)
		{
			UE_LOG(LogTemp, Display, TEXT("NEXUS_SPATIAL_WAIT_REVISION %s world=%llu key_tile=%llu tile=%llu navigation=%llu collision=%llu"),
				Label, Value.Key.World, Value.Key.Tile, Value.Tile, Value.Navigation, Value.Collision);
		};
		LogRevision(TEXT("expected"), Revision);
		LogRevision(TEXT("requested"), Mirror.Observation.Requested);
		LogRevision(TEXT("cover"), Mirror.Observation.CoverRevision);
		LogRevision(TEXT("terrain"), Mirror.Observation.TerrainRevision);
		UE_LOG(LogTemp, Display, TEXT("NEXUS_SPATIAL_WAIT_RUNTIME observe=%u ai_tick=%llu worker=%u joined=%d stage_read=%u executions=%llu stage_tick=%llu failures=%llu last_status=%u"),
			static_cast<uint32>(Observed), RuntimeObservation.Runtime.Clock.Tick, static_cast<uint32>(RuntimeObservation.Status),
			RuntimeObservation.bJoined, static_cast<uint32>(StageRead), Stage.ExecutionCount, Stage.LastTick,
			Stage.FailureCount, static_cast<uint32>(Stage.LastStatus));
		UE_LOG(LogTemp, Display, TEXT("NEXUS_SPATIAL_WAIT_PROGRESS frames=%llu projections=%llu rays=%llu admissions=%llu cover_publications=%llu terrain_builds=%llu cover_begins=%llu cover_advances=%llu stale_results=%llu dispatch_failures=%llu credits=%u tombstones=%u native_popped=%llu native_sent=%llu native_replies=%llu native_pending=%u native_navigation=%u native_physics=%u native_closing=%d"),
			Progress.Frames, Progress.Projections, Progress.Rays, Progress.Admissions, Progress.CoverPublications,
			Progress.TerrainBuilds, Progress.CoverBegins, Progress.CoverAdvances, Progress.StaleResults,
			Progress.DispatchFailures, Progress.Last.Frame.Credits, Progress.Last.Frame.Tombstones,
			Progress.NativePopped, Progress.NativeSent, Progress.NativeReplies, Progress.Native.Pending,
			static_cast<uint32>(Progress.Native.Navigation), static_cast<uint32>(Progress.Native.Physics), Progress.Native.bClosing);
	};
	for (int32 Index = 0; Index < StepLimit; ++Index)
	{
		AIRuntime::FSpatialClientArtifactLease Candidate;
		if (Client->AcquireOwnedPublication(Tile, Kind, Candidate).Status == AIRuntime::ESpatialClientStatus::Ready)
		{
			FSpatialCoverArtifactView Cover;
			FSpatialTerrainArtifactView Terrain;
			if ((Kind == AIRuntime::ESpatialPublication::Cover && Candidate->GetCoverView(Cover) && Cover.Revision == Revision)
				|| (Kind == AIRuntime::ESpatialPublication::Terrain && Candidate->GetTerrainView(Terrain) && Terrain.Source == Revision))
			{
				if (FParse::Param(FCommandLine::Get(), TEXT("NexusSpatialWaitTrace")))
				{
					UE_LOG(LogTemp, Display, TEXT("NEXUS_SPATIAL_WAIT_COMPLETE kind=%u attempts=%d bound=%d ai_tick=%llu elements=%llu bytes=%llu projections=%llu rays=%llu native_popped=%llu native_sent=%llu native_replies=%llu"),
						static_cast<uint32>(Kind), Attempts, StepLimit, Progress.Last.Tick,
						static_cast<std::uint64_t>(Kind == AIRuntime::ESpatialPublication::Cover ? Cover.Points.size() : Terrain.Cells.size()),
						static_cast<std::uint64_t>(Candidate->GetBytes().size()), Progress.Projections, Progress.Rays,
						Progress.NativePopped, Progress.NativeSent, Progress.NativeReplies);
				}
				Out = std::move(Candidate);
				return ESpatialStatus::Ready;
			}
		}
		static_cast<void>(Client->TryReadPublication(Tile, Kind));
		FSpatialUnrealClientProgress NativeProgress;
		const bool bAdvanced = AdvanceRuntimeIO(&NativeProgress);
		++Attempts;
		Progress.NativePopped += NativeProgress.Popped;
		Progress.NativeSent += NativeProgress.Sent;
		Progress.NativeReplies += NativeProgress.Replies;
		Progress.Native = NativeProgress;
		Accumulate();
		if (!bAdvanced)
		{
			LogContext(TEXT("io_or_advance_failure"));
			return ESpatialStatus::Failed;
		}
		AIRuntime::FSpatialClientTileMirror Mirror;
		if (!bLoggedTerminal && Client->ReadTileMirror(Tile, Mirror).Status == AIRuntime::ESpatialClientStatus::Ready
			&& Mirror.bRegistered && Mirror.Observation.Requested == Revision)
		{
			const bool bInFlight = Kind == AIRuntime::ESpatialPublication::Cover
				? Mirror.Observation.bCoverQueued || Mirror.Observation.bCoverBusy : Mirror.Observation.bTerrainQueued;
			const auto Status = Kind == AIRuntime::ESpatialPublication::Cover ? Mirror.Observation.CoverStatus : Mirror.Observation.TerrainStatus;
			if (!bInFlight && Status != ESpatialStatus::Pending && Status != ESpatialStatus::Ready && Status != ESpatialStatus::Empty
				&& Status != ESpatialStatus::Unavailable)
			{
				bLoggedTerminal = true;
				LogContext(TEXT("terminal_observed"));
			}
		}
	}
	LogContext(TEXT("timeout"));
	return ESpatialStatus::Pending;
}

bool FSpatialNativeWorld::WaitForTileOperation(AIRuntime::FSpatialClientTileToken Tile, std::uint64_t Operation,
	AIRuntime::FSpatialClientResult& Out)
{
	const auto Client = GetClientSession();
	constexpr int32 StepLimit = 96;
	for (int32 Index = 0; Client && Index < StepLimit; ++Index)
	{
		AIRuntime::FSpatialClientTileMirror Mirror;
		if (Client->ReadTileMirror(Tile, Mirror).Status == AIRuntime::ESpatialClientStatus::Ready
			&& Mirror.LastOperation >= Operation)
		{
			Out = Mirror.LastResult;
			return true;
		}
		if (!AdvanceRuntimeIO()) { return false; }
	}
	return false;
}

ESpatialStatus FSpatialNativeWorld::WaitForQuery(AIRuntime::FSpatialClientQueryToken Query,
	AIRuntime::FSpatialClientArtifactLease& Out, FSpatialQueryServiceStats* Totals)
{
	const auto Client = GetClientSession();
	if (!Client)
	{
		return ESpatialStatus::Unavailable;
	}
	constexpr int32 StepLimit = 256;
	for (int32 Index = 0; Index < StepLimit; ++Index)
	{
		AIRuntime::FSpatialClientQueryMirror Mirror;
		const auto Read = Client->ReadQueryMirror(Query, Mirror);
		if (Read.Status == AIRuntime::ESpatialClientStatus::StaleToken)
		{
			return ESpatialStatus::StaleRevision;
		}
		if (Read.Status == AIRuntime::ESpatialClientStatus::ProtocolFailure
			|| Mirror.LastResult.Status == AIRuntime::ESpatialClientStatus::ProtocolFailure)
		{
			return ESpatialStatus::Failed;
		}
		if (Read.Status == AIRuntime::ESpatialClientStatus::Ready
			&& Mirror.LastResult.Status == AIRuntime::ESpatialClientStatus::RequestFailed)
		{
			return Mirror.LastResult.Server.Spatial;
		}
		if (Read.Status == AIRuntime::ESpatialClientStatus::Ready && Mirror.bSubmitted)
		{
			const auto Status = Mirror.Observation.Status;
			if (Status != ESpatialStatus::Pending && Status != ESpatialStatus::Ready && Status != ESpatialStatus::Empty)
			{
				return Status;
			}
			if ((Status == ESpatialStatus::Ready || Status == ESpatialStatus::Empty)
				&& Client->AcquireOwnedResult(Query, Out).Status == AIRuntime::ESpatialClientStatus::Ready)
			{
				return Status;
			}
		}
		static_cast<void>(Client->TryReadQuery(Query));
		if (!AdvanceRuntimeIO())
		{
			return ESpatialStatus::Failed;
		}
		if (Totals)
		{
			AIRuntime::FSpatialServiceDiagnostics Diagnostics;
			if (GetRuntimeHost()->ReadSpatialServiceDiagnostics(Diagnostics) == AIRuntime::ERuntimeStatus::Ready)
			{
				Totals->Admissions += Diagnostics.Queries.Admissions;
				Totals->NavigationSearches += Diagnostics.Queries.NavigationSearches;
				Totals->NavigationDestinations += Diagnostics.Queries.NavigationDestinations;
				Totals->NavigationMembers += Diagnostics.Queries.NavigationMembers;
				Totals->RaysDispatched += Diagnostics.Queries.RaysDispatched;
				Totals->PhysicsBatches += Diagnostics.Queries.PhysicsBatches;
				Totals->PhysicsMembers += Diagnostics.Queries.PhysicsMembers;
			}
		}
	}
	return ESpatialStatus::Pending;
}
}
#endif
