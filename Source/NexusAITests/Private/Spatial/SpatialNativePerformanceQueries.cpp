#include "SpatialNativePerformance.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "SpatialPerformanceSamples.h"
#include "Spatial/NexusSpatialWorldSubsystem.h"
#include "Spatial/SpatialCoverPeek.h"
#include "Spatial/SpatialQueryResult.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"
#include "HAL/PlatformTime.h"
#if defined(NEXUSSPATIAL_INSIGHTS) && NEXUSSPATIAL_INSIGHTS
#include "ProfilingDebugging/MiscTrace.h"
#endif

namespace Nexus::Spatial::Tests
{
bool FSpatialNativePerformance::PrepareQueries()
{
	constexpr std::uint8_t Over = static_cast<std::uint8_t>(ESpatialCoverPeek::Over);
	const FSpatialCoverPoint* Anchor = nullptr;
	for (const FSpatialCoverPoint& Candidate : WallCover->GetPoints())
	{
		if (Candidate.Peeks == Over && Candidate.CoveredDirections != 0)
		{
			Anchor = &Candidate;
			break;
		}
	}
	if (!Anchor)
	{
		return false;
	}
	std::size_t Count = 0;
	for (const FSpatialCoverPoint& Point : WallCover->GetPoints())
	{
		if (Point.Key != Anchor->Key)
		{
			Exclusions[Count++] = Point.Key;
		}
	}
	constexpr double TargetDistance = 3.0;
	constexpr double TargetHeight = 0.65;
	Query.Tile = WallTile;
	Query.Revision = WallRevision;
	Query.Definition.ResultLimit = 1;
	Query.Origin = Anchor->Location.Position;
	Query.Target = {Query.Origin.X - Anchor->WalkableNormal.X * TargetDistance,
		Query.Origin.Y - Anchor->WalkableNormal.Y * TargetDistance, Query.Origin.Z + TargetHeight};
	Query.ExcludedCover = std::span{Exclusions}.first(Count);
	Query.Requester = 1;
	AnchorKey = Anchor->Key;
	return true;
}

bool FSpatialNativePerformance::RunQueryWave(FSpatialPerformanceSamples& Samples)
{
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	std::array<FQuerySample, PairsPerWave * 2> Requests;
	const int32 FirstTick = Samples.Ticks;
	const std::size_t Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	for (std::size_t Index = 0; Index < Requests.size(); ++Index)
	{
		const bool bFiring = Index % 2 != 0;
		constexpr std::uint64_t CoverDefinition = 701;
		constexpr std::uint64_t FiringDefinition = 702;
		FQuerySample& Row = Requests[Index];
		++Query.Sequence;
		Query.Definition.Id = bFiring ? FiringDefinition : CoverDefinition;
		Query.Definition.Kind = bFiring ? ESpatialQueryKind::FindFiringPosition : ESpatialQueryKind::FindCover;
		Row.Pose = bFiring ? ESpatialQueryPose::PeekOver : ESpatialQueryPose::Crouch;
		Row.Started = FPlatformTime::Cycles64();
		if (Host.SubmitQuery(Query, Row.Ticket) != ESpatialStatus::Pending)
		{
			return false;
		}
	}
	Samples.IngressAllocationAttempts += RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Attempts;

	std::size_t Pending = Requests.size();
	const std::size_t PriorAdmitted = Samples.Query.Admissions;
	for (int32 Tick = 0; Pending != 0 && Tick < TickLimit; ++Tick)
	{
		Samples.Step(World);
		if (Samples.Query.Admissions - PriorAdmitted < Requests.size())
		{
			++Samples.AdmissionBacklogTicks;
		}
		for (FQuerySample& Row : Requests)
		{
			if (!Row.Ticket.Ticket.IsValid())
			{
				continue;
			}
			FSpatialQueryResult Result;
			const ESpatialStatus Status = Host.PollQuery(Row.Ticket, Result);
			if (Status == ESpatialStatus::Pending)
			{
				continue;
			}
			if (Status != ESpatialStatus::Ready || Result.Revision != WallRevision || Result.Count != 1
				|| Result.Rows[0].Key.Point != AnchorKey || Result.Rows[0].Pose != Row.Pose)
			{
				return false;
			}
			Samples.RecordResponse(Row.Started, FirstTick);
			Samples.Results += Result.Count;
			Samples.Candidates += Result.Stats.Generated;
			Row.Ticket = {};
			--Pending;
		}
	}
	return Pending == 0;
}

bool FSpatialNativePerformance::MeasureQueries()
{
#if defined(NEXUSSPATIAL_INSIGHTS) && NEXUSSPATIAL_INSIGHTS
	TRACE_BOOKMARK(TEXT("NexusSpatial performance: queries start"));
#endif
	FSpatialPerformanceSamples Samples((MeasuredPairs / PairsPerWave) * TickLimit);
	if (!PrepareQueries())
	{
		return false;
	}
	for (int32 Pair = 0; Pair < MeasuredPairs; Pair += PairsPerWave)
	{
		if (!RunQueryWave(Samples))
		{
			return false;
		}
	}
	Samples.Log(TEXT("queries"));
	return Samples.Results == MeasuredPairs * 2 && Samples.Query.Admissions == MeasuredPairs * 2
		&& Samples.AdmissionBacklogTicks > 0 && Samples.Query.NavigationMembers > Samples.Query.NavigationSearches
		&& Samples.Query.RaysDispatched > 0 && Samples.AllocationAttempts == 0 && Samples.IngressAllocationAttempts == 0;
}
}
#endif
