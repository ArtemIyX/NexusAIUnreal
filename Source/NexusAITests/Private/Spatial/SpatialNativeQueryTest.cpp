#include "SpatialNativeWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "SpatialNativeFactoryLookup.h"
#include "Spatial/NexusSpatialNavFactory.h"
#include "Spatial/NexusSpatialPhysicsFactory.h"
#include "Spatial/NexusSpatialWorldSubsystem.h"
#include "Spatial/SpatialCoverPeek.h"
#include "Spatial/SpatialQueryResult.h"
#include "Spatial/SpatialQueryServiceStats.h"
#include "Spatial/SpatialWorldQueryRequest.h"
#include "Misc/AutomationTest.h"
#include <array>

namespace Nexus::Spatial::Tests
{
class FSpatialNativeQuerySteps
{
public:
	[[nodiscard]] static ESpatialStatus WaitForCover(FSpatialNativeWorld& World, FSpatialTileHandle Tile,
		FSpatialTileObservation& Out);
	[[nodiscard]] static ESpatialStatus WaitForQuery(FSpatialNativeWorld& World, const FSpatialWorldQueryTicket& Ticket,
		FSpatialQueryResult& Out, FSpatialQueryServiceStats& Total);
	[[nodiscard]] static const FSpatialCoverPoint* PickAnchor(const FSpatialCoverTile& Tile);

private:
	static constexpr int32 TickLimit = 96;
};

ESpatialStatus FSpatialNativeQuerySteps::WaitForCover(FSpatialNativeWorld& World, FSpatialTileHandle Tile,
	FSpatialTileObservation& Out)
{
	for (int32 Tick = 0; Tick < TickLimit; ++Tick)
	{
		World.Step();
		const ESpatialStatus Observed = World.GetHost()->ObserveTile(Tile, Out);
		if (Observed != ESpatialStatus::Ready)
		{
			return Observed;
		}
		if (Out.Status != ESpatialStatus::Pending)
		{
			return Out.Status;
		}
	}
	return ESpatialStatus::Pending;
}

ESpatialStatus FSpatialNativeQuerySteps::WaitForQuery(FSpatialNativeWorld& World, const FSpatialWorldQueryTicket& Ticket,
	FSpatialQueryResult& Out, FSpatialQueryServiceStats& Total)
{
	for (int32 Tick = 0; Tick <= TickLimit; ++Tick)
	{
		const ESpatialStatus Status = World.GetHost()->PollQuery(Ticket, Out);
		if (Status != ESpatialStatus::Pending)
		{
			return Status;
		}
		if (Tick == TickLimit)
		{
			break;
		}
		World.Step();
		FSpatialQueryServiceStats Frame;
		if (World.GetHost()->GetQueryTickStats(Frame) == ESpatialStatus::Ready)
		{
			Total.Admissions += Frame.Admissions;
			Total.NavigationSearches += Frame.NavigationSearches;
			Total.NavigationDestinations += Frame.NavigationDestinations;
			Total.NavigationMembers += Frame.NavigationMembers;
			Total.RaysDispatched += Frame.RaysDispatched;
			Total.PhysicsBatches += Frame.PhysicsBatches;
			Total.PhysicsMembers += Frame.PhysicsMembers;
		}
	}
	return ESpatialStatus::Pending;
}

const FSpatialCoverPoint* FSpatialNativeQuerySteps::PickAnchor(const FSpatialCoverTile& Tile)
{
	constexpr std::uint8_t Over = static_cast<std::uint8_t>(ESpatialCoverPeek::Over);
	for (const FSpatialCoverPoint& Point : Tile.GetPoints())
	{
		if (Point.Peeks == Over && Point.CoveredDirections != 0)
		{
			return &Point;
		}
	}
	return nullptr;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialNativeQueryTest, "NexusAI.Spatial.Native.StreamedQueries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialNativeQueryTest::RunTest(const FString&)
{
	using FSteps = FSpatialNativeQuerySteps;
	if (!FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>()
		|| !FSpatialNativeFactoryLookup::Find<INexusSpatialPhysicsFactory>())
	{
		if (FSpatialNativeFactoryLookup::AreRequired())
		{
			AddError(TEXT("Required native spatial factory registration is missing or ambiguous."));
			return false;
		}
		AddInfo(TEXT("Enable both Unreal companions to run the streamed query fixture."));
		return true;
	}
	FSpatialNativeWorld World;
	FIntPoint XY;
	constexpr double LowWallHeightCm = 90.0;
	if (!TestTrue(TEXT("Start native query world with a low wall"), World.Start(LowWallHeightCm) && World.FindWallTile(XY)))
	{
		return false;
	}
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	const FSpatialRevision Initial{{1, World.GetTileId(XY)}, 1, 1, 1};
	FSpatialTileHandle Tile;
	FSpatialTileObservation Observation;
	if (!TestTrue(TEXT("Publish native cover revision"),
		Host.RegisterTile(Initial.Key, Tile) == ESpatialStatus::Ready
			&& Host.RequestTile(Tile, Initial) == ESpatialStatus::Pending
			&& FSteps::WaitForCover(World, Tile, Observation) == ESpatialStatus::Ready && Observation.Active))
	{
		return false;
	}

	const FSpatialCoverLease Original = Observation.Active;
	const FSpatialCoverPoint* Anchor = FSteps::PickAnchor(*Original);
	if (!TestNotNull(TEXT("Low wall offers an actual over-peek"), Anchor))
	{
		return false;
	}
	std::array<FSpatialCoverKey, FSpatialQueryLimits::MaxExcluded> Excluded;
	std::size_t ExclusionCount = 0;
	for (const FSpatialCoverPoint& Candidate : Original->GetPoints())
	{
		if (Candidate.Key != Anchor->Key)
		{
			Excluded[ExclusionCount++] = Candidate.Key;
		}
	}
	constexpr std::uint64_t CoverDefinition = 701;
	constexpr std::uint64_t FiringDefinition = 702;
	constexpr double TargetDistance = 3.0;
	constexpr double TargetHeight = 0.65;
	FSpatialWorldQueryRequest Request;
	Request.Tile = Tile;
	Request.Revision = Initial;
	Request.Definition.Id = CoverDefinition;
	Request.Definition.ResultLimit = 1;
	Request.Origin = Anchor->Location.Position;
	Request.Target = {Request.Origin.X - Anchor->WalkableNormal.X * TargetDistance,
		Request.Origin.Y - Anchor->WalkableNormal.Y * TargetDistance, Request.Origin.Z + TargetHeight};
	Request.ExcludedCover = std::span{Excluded}.first(ExclusionCount);
	Request.Requester = 1;
	Request.Sequence = 1;

	FSpatialWorldQueryTicket CoverTicket;
	FSpatialWorldQueryTicket FiringTicket;
	if (!TestTrue(TEXT("Submit native FindCover without accessing concrete providers"),
		Host.SubmitQuery(Request, CoverTicket) == ESpatialStatus::Pending))
	{
		return false;
	}
	++Request.Sequence;
	Request.Definition.Id = FiringDefinition;
	Request.Definition.Kind = ESpatialQueryKind::FindFiringPosition;
	if (!TestTrue(TEXT("Submit native FindFiringPosition for the same observed origin"),
		Host.SubmitQuery(Request, FiringTicket) == ESpatialStatus::Pending))
	{
		return false;
	}

	FSpatialQueryServiceStats Total;
	FSpatialQueryResult Cover;
	FSpatialQueryResult Firing;
	const ESpatialStatus CoverStatus = FSteps::WaitForQuery(World, CoverTicket, Cover, Total);
	const ESpatialStatus FiringStatus = FSteps::WaitForQuery(World, FiringTicket, Firing, Total);
	TestTrue(TEXT("Real native physics confirms cover and an elevated firing pose"),
		CoverStatus == ESpatialStatus::Ready && FiringStatus == ESpatialStatus::Ready
			&& Cover.DefinitionId == CoverDefinition && Firing.DefinitionId == FiringDefinition
			&& Cover.Revision == Initial && Firing.Revision == Initial && Cover.Count == 1 && Firing.Count == 1
			&& Cover.Rows[0].Key.Point == Anchor->Key && Firing.Rows[0].Key.Point == Anchor->Key
			&& Cover.Rows[0].Pose == ESpatialQueryPose::Crouch && Firing.Rows[0].Pose == ESpatialQueryPose::PeekOver
			&& Firing.Rows[0].Eye.Z > Cover.Rows[0].Eye.Z);
	AddInfo(FString::Printf(TEXT("Native query statuses cover=%d firing=%d. Shared searches=%llu destinations=%llu members=%llu rays=%llu batches=%llu."),
		static_cast<int32>(CoverStatus), static_cast<int32>(FiringStatus), static_cast<uint64>(Total.NavigationSearches),
		static_cast<uint64>(Total.NavigationDestinations), static_cast<uint64>(Total.NavigationMembers),
		static_cast<uint64>(Total.RaysDispatched), static_cast<uint64>(Total.PhysicsBatches)));
	TestTrue(TEXT("Both world queries share one nav destination and produce real native rays"),
		Total.Admissions == 2 && Total.NavigationSearches == 1 && Total.NavigationMembers == 2
			&& Total.NavigationDestinations == 1 && Total.RaysDispatched >= 4
			&& Total.PhysicsBatches >= 1 && Total.PhysicsMembers >= 2);

	++Request.Sequence;
	FSpatialWorldQueryTicket Cancelled;
	TestTrue(TEXT("Queue a firing query for native cancellation"), Host.SubmitQuery(Request, Cancelled) == ESpatialStatus::Pending);
	World.Step(2);
	constexpr std::uint64_t Sentinel = 777;
	FSpatialQueryResult Preserved;
	Preserved.DefinitionId = Sentinel;
	TestTrue(TEXT("Cancel drains without replacing caller output"), Host.CancelQuery(Cancelled) == ESpatialStatus::Ready
		&& FSteps::WaitForQuery(World, Cancelled, Preserved, Total) == ESpatialStatus::Cancelled
		&& Preserved.DefinitionId == Sentinel);

	++Request.Sequence;
	FSpatialWorldQueryTicket Older;
	TestTrue(TEXT("Queue another query before advancing the collision revision"),
		Host.SubmitQuery(Request, Older) == ESpatialStatus::Pending);
	World.Step(2);
	FSpatialRevision Updated = Initial;
	++Updated.Collision;
	TestTrue(TEXT("New collision revision retains the old published cover for existing readers"),
		Host.RequestTile(Tile, Updated) == ESpatialStatus::Pending && Host.ObserveTile(Tile, Observation) == ESpatialStatus::Ready
			&& Observation.Active.get() == Original.get());
	FSpatialWorldQueryTicket Untouched = Older;
	TestTrue(TEXT("Reject old submissions without changing the caller ticket"),
		Host.SubmitQuery(Request, Untouched) == ESpatialStatus::StaleRevision && Untouched == Older);
	Request.Revision = Updated;
	TestTrue(TEXT("A newer query cannot silently reuse the older tactical lease"),
		Host.SubmitQuery(Request, Untouched) == ESpatialStatus::Unavailable && Untouched == Older);
	Request.Definition.bAllowsNavFallback = true;
	Request.Definition.MinCoverage = 0.0;
	Request.Definition.Radius = 0.5;
	Request.Definition.Weights.Coverage = 0.0;
	Request.ExcludedCover = {};
	constexpr double InteriorOffset = 0.65;
	constexpr double UprightHeight = 1.55;
	Request.Origin.X += Anchor->WalkableNormal.X * InteriorOffset;
	Request.Origin.Y += Anchor->WalkableNormal.Y * InteriorOffset;
	Request.Target = {Request.Origin.X + Anchor->WalkableNormal.X * TargetDistance,
		Request.Origin.Y + Anchor->WalkableNormal.Y * TargetDistance, Request.Origin.Z + UprightHeight};
	++Request.Sequence;
	FSpatialWorldQueryTicket Fallback;
	if (!TestTrue(TEXT("Opt-in fallback acquires the exact announced navigation revision"),
		Host.SubmitQuery(Request, Fallback) == ESpatialStatus::Pending))
	{
		return false;
	}
	TestTrue(TEXT("Retiring the revision fences the old in-flight query before any output publication"),
		FSteps::WaitForQuery(World, Older, Preserved, Total) == ESpatialStatus::StaleRevision && Preserved.DefinitionId == Sentinel);
	FSpatialQueryResult Ring;
	const ESpatialStatus RingStatus = FSteps::WaitForQuery(World, Fallback, Ring, Total);
	TestTrue(TEXT("Fallback completes using a ray-validated upright ring point on the new revision"),
		RingStatus == ESpatialStatus::Ready && Ring.Revision == Updated && Ring.Count == 1
			&& Ring.Rows[0].Key.Source == ESpatialQuerySource::NavRing && Ring.Rows[0].Pose == ESpatialQueryPose::Upright
			&& Ring.Stats.NavSearches == 1 && Ring.Stats.RaysSubmitted > 0);
	AddInfo(FString::Printf(TEXT("Native fallback status=%d rows=%llu rays=%llu."),
		static_cast<int32>(RingStatus), static_cast<uint64>(Ring.Count), static_cast<uint64>(Ring.Stats.RaysSubmitted)));
	World.Stop();
	TestTrue(TEXT("The previously acquired cover lease survives world teardown"), Original->GetRevision() == Initial);
	return true;
}
}
#endif
