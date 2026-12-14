#include "SpatialNativePerformance.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "SpatialNativeFactoryLookup.h"
#include "SpatialPerformanceSamples.h"
#include "Spatial/NexusSpatialNavFactory.h"
#include "Spatial/NexusSpatialPhysicsFactory.h"

#include "NexusRuntimeSupport/FallibleAllocation.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include <array>
#if defined(NEXUSSPATIAL_INSIGHTS) && NEXUSSPATIAL_INSIGHTS
#include "ProfilingDebugging/MiscTrace.h"
#endif

namespace Nexus::Spatial::Tests
{
using namespace AIRuntime;
bool FSpatialNativePerformance::Prepare()
{
	constexpr double LowWallHeight = 90.0;
	if (!World.Start(LowWallHeight) || !World.FindWallTile(WallXY) || !World.StartRuntime())
	{
		return false;
	}
	const auto Client = World.GetClientSession();
	if (!World.FindSourceRevision({1, World.GetTileId(WallXY)}, WallRevision)) { return false; }
	if (!World.PublishSource(WallRevision)
		|| Client->TryRegisterTile({WallRevision, World.GetCoverProviders()}, WallTile).Status != ESpatialClientStatus::Queued)
	{
		return false;
	}
	FSpatialPerformanceSamples Warmup(TickLimit);
	return WaitForCover(Warmup, WallTile, WallRevision, WallCover) && PrepareQueries() && RunQueryWave(Warmup);
}

bool FSpatialNativePerformance::WaitForCover(FSpatialPerformanceSamples& Samples, const FSpatialClientTileToken& Tile,
	const FSpatialRevision& Revision, FSpatialClientArtifactLease& Out)
{
	const auto Client = World.GetClientSession();
	for (int32 Tick = 0; Tick < TickLimit; ++Tick)
	{
		Samples.Step(World);
		FSpatialClientArtifactLease Artifact;
		FSpatialCoverArtifactView View;
		if (Client->AcquireOwnedPublication(Tile, ESpatialPublication::Cover, Artifact).Status == ESpatialClientStatus::Ready
			&& Artifact->GetCoverView(View) && View.Revision == Revision)
		{
			Out = std::move(Artifact);
			return !Samples.bFailed;
		}
		static_cast<void>(Client->TryReadPublication(Tile, ESpatialPublication::Cover));
	}
	return false;
}

bool FSpatialNativePerformance::MeasureCover()
{
#if defined(NEXUSSPATIAL_INSIGHTS) && NEXUSSPATIAL_INSIGHTS
	TRACE_BOOKMARK(TEXT("NexusSpatial performance: cover start"));
#endif
	FSpatialPerformanceSamples Samples(CoverRebuilds * TickLimit);
	const auto Client = World.GetClientSession();
	for (int32 Rebuild = 0; Rebuild < CoverRebuilds; ++Rebuild)
	{
		const std::uint64_t Before = Samples.Timing.AICycles;
		++WallRevision.Collision;
		if (!World.PublishSource(WallRevision)) { return false; }
		const std::size_t Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		const int32 FirstTick = Samples.Ticks;
		const std::uint64_t Started = FPlatformTime::Cycles64();
		const auto Requested = Client->TryRequestRevision(WallTile, WallRevision, World.GetCoverProviders());
		Samples.IngressAllocationAttempts += RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Attempts;
		if (Requested.Status != ESpatialClientStatus::Queued || !WaitForCover(Samples, WallTile, WallRevision, WallCover))
		{
			return false;
		}
		Samples.RecordResponse(Started, FirstTick);
		Samples.RecordCoverSlices(Before);
		FSpatialCoverArtifactView Cover;
		if (!WallCover->GetCoverView(Cover)) { return false; }
		Samples.TilePoints += Cover.Points.size();
		Samples.TileBytes += WallCover->GetBytes().size();
	}
	Samples.Log(TEXT("cover"));
	return !Samples.bFailed && Samples.Timing.CoverBegins == CoverRebuilds && Samples.TilePoints >= CoverRebuilds;
}


bool FSpatialNativePerformance::MeasureBurst()
{
#if defined(NEXUSSPATIAL_INSIGHTS) && NEXUSSPATIAL_INSIGHTS
	TRACE_BOOKMARK(TEXT("NexusSpatial performance: tile burst start"));
#endif
	FSpatialPerformanceSamples Samples(TickLimit);
	const auto Client = World.GetClientSession();
	std::array<FSpatialClientTileToken, BurstTiles> Tiles;
	std::array<FSpatialRevision, BurstTiles> Revisions;
	Tiles[0] = WallTile;
	Revisions[0] = WallRevision;
	++Revisions[0].Collision;
	std::size_t Found = 1;
	constexpr int32 ScanRadius = 2;
	for (int32 X = -ScanRadius; X <= ScanRadius && Found < Tiles.size(); ++X)
	{
		for (int32 Y = -ScanRadius; Y <= ScanRadius && Found < Tiles.size(); ++Y)
		{
			const std::uint64_t Key = World.GetTileId(WallXY + FIntPoint(X, Y));
			if (Key != 0 && Key != WallRevision.Key.Tile)
			{
				FSpatialRevision& Revision = Revisions[Found];
				if (!World.FindSourceRevision({WallRevision.Key.World, Key}, Revision)) { return false; }
				if (World.PublishSource(Revision)
					&& Client->TryRegisterTile({Revision, World.GetCoverProviders()}, Tiles[Found]).Status == ESpatialClientStatus::Queued)
				{
					++Found;
				}
			}
		}
	}
	if (Found != Tiles.size())
	{
		Test.AddInfo(FString::Printf(TEXT("Native tile burst found %llu of %d required tiles."), static_cast<uint64>(Found), BurstTiles));
		return false;
	}
	if (!World.PublishSource(Revisions[0])) { return false; }
	const std::size_t Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	const std::uint64_t Started = FPlatformTime::Cycles64();
	if (Client->TryRequestRevision(Tiles.front(), Revisions.front(), World.GetCoverProviders()).Status != ESpatialClientStatus::Queued)
	{
		return false;
	}
	Samples.IngressAllocationAttempts += RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Attempts;
	std::size_t Pending = Tiles.size();
	std::array<bool, BurstTiles> Finished{};
	for (int32 Tick = 0; Pending != 0 && Tick < TickLimit; ++Tick)
	{
		Samples.Step(World);
		for (std::size_t Index = 0; Index < Tiles.size(); ++Index)
		{
			if (Finished[Index])
			{
				continue;
			}
			FSpatialClientArtifactLease Artifact;
			FSpatialCoverArtifactView View;
			if (Client->AcquireOwnedPublication(Tiles[Index], ESpatialPublication::Cover, Artifact).Status != ESpatialClientStatus::Ready
				|| !Artifact->GetCoverView(View) || View.Revision != Revisions[Index])
			{
				static_cast<void>(Client->TryReadPublication(Tiles[Index], ESpatialPublication::Cover));
				continue;
			}
			Samples.TileBytes += Artifact->GetBytes().size();
			Samples.TilePoints += View.Points.size();
			Samples.RecordResponse(Started, 0);
			Finished[Index] = true;
			--Pending;
			if (Index == 0)
			{
				WallCover = std::move(Artifact);
				WallRevision = Revisions[Index];
			}
		}
	}
	Samples.RecordCoverSlices(0);
	Samples.Log(TEXT("tile_burst"));
	return !Samples.bFailed && Pending == 0 && Samples.Timing.CoverBegins == BurstTiles;
}

bool FSpatialNativePerformance::MeasureRetire()
{
#if defined(NEXUSSPATIAL_INSIGHTS) && NEXUSSPATIAL_INSIGHTS
	TRACE_BOOKMARK(TEXT("NexusSpatial performance: retire start"));
#endif
	const auto Client = World.GetClientSession();
	FSpatialRevision Next = WallRevision;
	++Next.Collision;
	if (!World.PublishSource(Next)
		|| Client->TryRequestRevision(WallTile, Next, World.GetCoverProviders()).Status != ESpatialClientStatus::Queued)
	{
		return false;
	}
	FSpatialPerformanceSamples Samples(TickLimit);
	bool bBusy = false;
	for (int32 Tick = 0; Tick < TickLimit; ++Tick)
	{
		Samples.Step(World);
		FSpatialClientTileMirror Mirror;
		if (Client->ReadTileMirror(WallTile, Mirror).Status == ESpatialClientStatus::Ready && Mirror.Observation.bCoverBusy)
		{
			bBusy = true;
			break;
		}
	}
	if (!bBusy) { return false; }
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	const auto Started = FPlatformTime::Cycles64();
	const auto Retired = Client->RequestRetireTile(WallTile);
	Samples.RecordOperation(Started);
	Samples.IngressAllocationAttempts += RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Attempts;
	FSpatialClientArtifactLease Untouched = WallCover;
	FSpatialCoverArtifactView Retained;
	if (Retired.Status != ESpatialClientStatus::Queued
		|| Client->AcquireOwnedPublication(WallTile, ESpatialPublication::Cover, Untouched).Status != ESpatialClientStatus::StaleToken
		|| Untouched.get() != WallCover.get() || !WallCover->GetCoverView(Retained) || Retained.Revision != WallRevision)
	{
		return false;
	}
	bool bDrained = false;
	for (int32 Tick = 0; Tick < TickLimit; ++Tick)
	{
		Samples.Step(World);
		FSpatialServiceDiagnostics Frame;
		if (World.GetRuntimeHost()->ReadSpatialServiceDiagnostics(Frame) == ERuntimeStatus::Ready && Frame.Frame.Tiles == BurstTiles - 1)
		{
			bDrained = true;
			break;
		}
	}
	if (!bDrained) { return false; }
	FSpatialClientTileToken Reopened;
	if (Client->TryRegisterTile({Next, World.GetCoverProviders()}, Reopened).Status != ESpatialClientStatus::Queued) { return false; }
	for (int32 Tick = 0; Tick < TickLimit; ++Tick)
	{
		Samples.Step(World);
		FSpatialClientTileMirror Mirror;
		if (Client->ReadTileMirror(Reopened, Mirror).Status == ESpatialClientStatus::Ready && Mirror.bRegistered)
		{
			Samples.RecordResponse(Started, 0);
			Samples.Log(TEXT("retire"));
			return !Samples.bFailed && Reopened.Generation != WallTile.Generation && Samples.Timing.CoverAdvances > 0
				&& Samples.IngressAllocationAttempts == 0;
		}
	}
	return false;
}

bool FSpatialNativePerformance::Run()
{
	if (!Test.TestTrue(TEXT("Warm native wall cover, navigation and physics for both query kinds"), Prepare()))
	{
		return false;
	}
#if defined(NEXUSSPATIAL_INSIGHTS) && NEXUSSPATIAL_INSIGHTS
	TRACE_BOOKMARK(TEXT("NexusSpatial performance: measurements begin"));
#endif
	const bool bSucceeded = Test.TestTrue(TEXT("Wall rebuilds publish matching revisions"), MeasureCover())
		&& Test.TestTrue(TEXT("Paired queries complete with shared work, budget backlog and zero warmed RuntimeSupport attempts"), MeasureQueries())
		&& Test.TestTrue(TEXT("Four nearby tiles complete the bounded rebuild burst"), MeasureBurst())
		&& Test.TestTrue(TEXT("Retirement fences and drains a busy native cover tile"), MeasureRetire());
#if defined(NEXUSSPATIAL_INSIGHTS) && NEXUSSPATIAL_INSIGHTS
	TRACE_BOOKMARK(TEXT("NexusSpatial performance: measurements end"));
#endif
	return bSucceeded;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialNativePerformanceTest, "NexusAI.Spatial.Native.Performance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialNativePerformanceTest::RunTest(const FString&)
{
	if (!FParse::Param(FCommandLine::Get(), TEXT("NexusSpatialMeasure")))
	{
		AddInfo(TEXT("Use -NexusSpatialMeasure to collect the native Spatial workload."));
		return true;
	}
	if (!FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>()
		|| !FSpatialNativeFactoryLookup::Find<INexusSpatialPhysicsFactory>())
	{
		AddError(TEXT("Native Spatial performance requires both companion providers."));
		return false;
	}
	FSpatialNativePerformance Workload(*this);
	return Workload.Run();
}
}
#endif
