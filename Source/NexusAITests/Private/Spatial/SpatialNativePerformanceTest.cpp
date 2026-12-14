#include "SpatialNativePerformance.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "SpatialNativeFactoryLookup.h"
#include "SpatialPerformanceSamples.h"
#include "Spatial/NexusSpatialNavFactory.h"
#include "Spatial/NexusSpatialPhysicsFactory.h"
#include "Spatial/NexusSpatialWorldSubsystem.h"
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
bool FSpatialNativePerformance::Prepare()
{
	constexpr double LowWallHeight = 90.0;
	if (!World.Start(LowWallHeight) || !World.FindWallTile(WallXY))
	{
		return false;
	}
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	WallRevision = {{1, World.GetTileId(WallXY)}, 1, 1, 1};
	if (Host.RegisterTile(WallRevision.Key, WallTile) != ESpatialStatus::Ready
		|| Host.RequestTile(WallTile, WallRevision) != ESpatialStatus::Pending)
	{
		return false;
	}
	Host.EnableAutomationTiming(true);
	FSpatialPerformanceSamples Warmup(TickLimit);
	return WaitForCover(Warmup, WallTile, WallRevision, WallCover) && PrepareQueries() && RunQueryWave(Warmup);
}

bool FSpatialNativePerformance::WaitForCover(FSpatialPerformanceSamples& Samples, const FSpatialTileHandle& Tile,
	const FSpatialRevision& Revision, FSpatialCoverLease& Out)
{
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	for (int32 Tick = 0; Tick < TickLimit; ++Tick)
	{
		Samples.Step(World);
		FSpatialTileObservation Observation;
		if (Host.ObserveTile(Tile, Observation) != ESpatialStatus::Ready)
		{
			return false;
		}
		if (Observation.Status == ESpatialStatus::Pending)
		{
			continue;
		}
		if ((Observation.Status != ESpatialStatus::Ready && Observation.Status != ESpatialStatus::Empty)
			|| !Observation.Active || Observation.Active->GetRevision() != Revision)
		{
			return false;
		}
		Out = MoveTemp(Observation.Active);
		return true;
	}
	return false;
}

bool FSpatialNativePerformance::MeasureCover()
{
#if defined(NEXUSSPATIAL_INSIGHTS) && NEXUSSPATIAL_INSIGHTS
	TRACE_BOOKMARK(TEXT("NexusSpatial performance: cover start"));
#endif
	FSpatialPerformanceSamples Samples(CoverRebuilds * TickLimit);
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	for (int32 Rebuild = 0; Rebuild < CoverRebuilds; ++Rebuild)
	{
		const std::uint64_t Before = Samples.Timing.CoverPrepareCycles + Samples.Timing.CoverBeginCycles + Samples.Timing.CoverAdvanceCycles;
		const std::size_t Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		const int32 FirstTick = Samples.Ticks;
		const std::uint64_t Started = FPlatformTime::Cycles64();
		++WallRevision.Collision;
		const ESpatialStatus Requested = Host.RequestTile(WallTile, WallRevision);
		Samples.IngressAllocationAttempts += RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Attempts;
		if (Requested != ESpatialStatus::Pending || !WaitForCover(Samples, WallTile, WallRevision, WallCover))
		{
			return false;
		}
		Samples.RecordResponse(Started, FirstTick);
		Samples.RecordCoverSlices(Before);
		Samples.TilePoints += WallCover->GetPoints().size();
		Samples.TileBytes += WallCover->GetBytes().size();
	}
	Samples.Log(TEXT("cover"));
	return Samples.Timing.CoverBegins == CoverRebuilds && Samples.TilePoints >= CoverRebuilds;
}


bool FSpatialNativePerformance::MeasureBurst()
{
#if defined(NEXUSSPATIAL_INSIGHTS) && NEXUSSPATIAL_INSIGHTS
	TRACE_BOOKMARK(TEXT("NexusSpatial performance: tile burst start"));
#endif
	FSpatialPerformanceSamples Samples(TickLimit);
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	std::array<FSpatialTileHandle, BurstTiles> Tiles;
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
				Revision = {{WallRevision.Key.World, Key}, 1, 1, 1};
				if (Host.RegisterTile(Revision.Key, Tiles[Found]) == ESpatialStatus::Ready)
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
	const std::size_t Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	const std::uint64_t Started = FPlatformTime::Cycles64();
	for (std::size_t Index = 0; Index < Tiles.size(); ++Index)
	{
		if (Host.RequestTile(Tiles[Index], Revisions[Index]) != ESpatialStatus::Pending)
		{
			return false;
		}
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
			FSpatialTileObservation Seen;
			if (Host.ObserveTile(Tiles[Index], Seen) != ESpatialStatus::Ready)
			{
				return false;
			}
			if (Seen.Status == ESpatialStatus::Pending)
			{
				continue;
			}
			if (!Seen.Active || Seen.Active->GetRevision() != Revisions[Index])
			{
				return false;
			}
			Samples.TileBytes += Seen.Active->GetBytes().size();
			Samples.TilePoints += Seen.Active->GetPoints().size();
			Samples.RecordResponse(Started, 0);
			Finished[Index] = true;
			--Pending;
			if (Index == 0)
			{
				WallCover = MoveTemp(Seen.Active);
				WallRevision = Revisions[Index];
			}
		}
	}
	Samples.RecordCoverSlices(0);
	Samples.Log(TEXT("tile_burst"));
	return Pending == 0 && Samples.Timing.CoverBegins == BurstTiles;
}

bool FSpatialNativePerformance::MeasureRetire()
{
#if defined(NEXUSSPATIAL_INSIGHTS) && NEXUSSPATIAL_INSIGHTS
	TRACE_BOOKMARK(TEXT("NexusSpatial performance: retire start"));
#endif
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	FSpatialRevision Next = WallRevision;
	++Next.Collision;
	if (Host.RequestTile(WallTile, Next) != ESpatialStatus::Pending)
	{
		return false;
	}
	World.Step(3);

	FSpatialPerformanceSamples Samples(TickLimit);
	const std::size_t Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	const std::uint64_t Started = FPlatformTime::Cycles64();
	const ESpatialStatus Retired = Host.RetireTile(WallTile);
	Samples.RecordOperation(Started);
	Samples.IngressAllocationAttempts += RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Attempts;
	FSpatialTileHandle Reopened;
	FSpatialTileObservation Untouched;
	Untouched.Active = WallCover;
	if (Retired != ESpatialStatus::Pending
		|| Host.RegisterTile(WallRevision.Key, Reopened) != ESpatialStatus::Capacity
		|| Host.ObserveTile(WallTile, Untouched) != ESpatialStatus::StaleRevision
		|| Untouched.Active.get() != WallCover.get() || WallCover->GetRevision() != WallRevision)
	{
		return false;
	}
	for (int32 Tick = 0; Tick < TickLimit; ++Tick)
	{
		Samples.Step(World);
		const ESpatialStatus Registered = Host.RegisterTile(WallRevision.Key, Reopened);
		if (Registered == ESpatialStatus::Ready)
		{
			Samples.RecordResponse(Started, 0);
			Samples.Log(TEXT("retire"));
			return Reopened.Generation != WallTile.Generation && Samples.Timing.CoverAdvances > 0;
		}
		if (Registered != ESpatialStatus::Capacity)
		{
			return false;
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
