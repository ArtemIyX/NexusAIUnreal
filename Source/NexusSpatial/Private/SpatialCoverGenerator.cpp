#include "Spatial/SpatialCoverGenerator.h"
#include "SpatialTrace.h"

#include <utility>

namespace Nexus::Spatial
{
ESpatialStatus FSpatialCoverGenerator::Prepare(const FSpatialCoverSettings& Settings) noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_CoverPrepare);
	if (IsBusy())
	{
		return ESpatialStatus::Capacity;
	}
	FSpatialCoverWork Replacement;
	const auto Result = Replacement.Prepare(Settings);
	if (Result != ESpatialStatus::Ready)
	{
		return Result;
	}
	auto Tile = RuntimeSupport::TryMakeShared<FSpatialCoverTile>(FSpatialCoverTile::FConstructionToken{});
	if (!Tile)
	{
		return ESpatialStatus::AllocationFailure;
	}
	Work = std::move(Replacement);
	PreparedTile = std::move(Tile);
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialCoverGenerator::Begin(INavQuery& Nav, IPhysicsQuery& Physics,
	const FSpatialRevision& Revision) noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_CoverBegin);
	if (IsBusy())
	{
		return ESpatialStatus::Capacity;
	}
	if (!PreparedTile || !Revision.IsValid())
	{
		return ESpatialStatus::InvalidInput;
	}
	const auto Acquired = Nav.AcquireTile(Revision, Navigation);
	if (Acquired != ESpatialStatus::Ready)
	{
		return Finish(Acquired == ESpatialStatus::Empty || Acquired == ESpatialStatus::Pending
			? ESpatialStatus::Unavailable : Acquired);
	}
	if (!Navigation || Navigation->GetRevision() != Revision)
	{
		return Finish(ESpatialStatus::StaleRevision);
	}
	const auto Started = Work.BeginUnpooled(PreparedTile, Revision, Navigation->GetBoundaries());
	if (Started != ESpatialStatus::Pending)
	{
		return Finish(Started);
	}
	PreparedTile.reset();
	StopReason = ESpatialStatus::Pending;
	while (Work.ReadPhase() == ESpatialCoverWorkPhase::ProjectBase || Work.ReadPhase() == ESpatialCoverWorkPhase::ProjectLeft
		|| Work.ReadPhase() == ESpatialCoverWorkPhase::ProjectRight)
	{
		FSpatialCoverProjectionWork Request;
		(void)Work.GetNextProjection(Request);
		FSpatialNavLocation Location;
		auto Result = Nav.Project(Revision, Request.Projection, Location);
		if (Result == ESpatialStatus::Capacity)
		{
			return Finish(Result);
		}
		if (Result == ESpatialStatus::Pending)
		{
			Result = ESpatialStatus::Failed;
		}
		Result = Work.AcceptProjectionResult(Request.Token, Revision, Result, Location);
		if (Result != ESpatialStatus::Ready)
		{
			return Finish(Result);
		}
	}
	if (Work.ReadPhase() == ESpatialCoverWorkPhase::Terminal)
	{
		return Finish(Work.ReadStatus());
	}
	PhysicsProvider = &Physics;
	return ESpatialStatus::Pending;
}
ESpatialStatus FSpatialCoverGenerator::Advance(const FSpatialRevision& Current, FSpatialCoverLease& Out) noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_CoverAdvance);
	if (!IsBusy())
	{
		return ESpatialStatus::InvalidInput;
	}
	if (Current != Work.Candidate->Revision)
	{
		Stop(ESpatialStatus::StaleRevision);
	}
	if (Pending.IsValid())
	{
		const auto Polled = PollBatch();
		if (Polled != ESpatialStatus::Ready)
		{
			return Polled;
		}
	}
	if (StopReason != ESpatialStatus::Pending)
	{
		return Finish(StopReason);
	}
	if (Work.ReadPhase() == ESpatialCoverWorkPhase::Complete)
	{
		return Finish(Work.Finish(Current, Out));
	}
	const auto Next = Work.GetNextRayBatch(FSpatialLimits::MaxRays, Offered);
	if (Next != ESpatialStatus::Ready)
	{
		return Finish(Next);
	}
	const FSpatialRayBatch Batch{Offered.Revision, Offered.Rays};
	const auto Submitted = PhysicsProvider->SubmitRays(Batch, Pending);
	if (Submitted == ESpatialStatus::Capacity)
	{
		return ESpatialStatus::Pending;
	}
	if (Submitted != ESpatialStatus::Pending)
	{
		return Finish(Submitted == ESpatialStatus::Ready || Submitted == ESpatialStatus::Empty
			? ESpatialStatus::Failed : Submitted);
	}
	return Pending.IsValid() ? ESpatialStatus::Pending : Finish(ESpatialStatus::Failed);
}
ESpatialStatus FSpatialCoverGenerator::PollBatch() noexcept
{
	const auto Polled = PhysicsProvider->PollRays(Pending, std::span{Hits}.first(Offered.Rays.size()));
	if (Polled.Status == ESpatialStatus::Pending)
	{
		return ESpatialStatus::Pending;
	}
	if (Polled.Status == ESpatialStatus::Capacity)
	{
		Stop(ESpatialStatus::Failed);
		return ESpatialStatus::Pending;
	}
	Pending = {};
	if (StopReason != ESpatialStatus::Pending)
	{
		return Finish(StopReason);
	}
	if (Polled.Status != ESpatialStatus::Ready)
	{
		return Finish(Polled.Status == ESpatialStatus::Empty ? ESpatialStatus::Failed : Polled.Status);
	}
	if (Polled.Count != Offered.Rays.size())
	{
		return Finish(ESpatialStatus::Failed);
	}
	const auto Accepted = Work.AcceptRayResults(Offered.Token, Offered.Revision, ESpatialStatus::Ready,
		std::span{Hits}.first(Polled.Count));
	return Accepted == ESpatialStatus::Ready ? Accepted : Finish(ESpatialStatus::Failed);
}
void FSpatialCoverGenerator::RequestCancel() noexcept
{
	if (IsBusy())
	{
		Stop(ESpatialStatus::Cancelled);
	}
}
void FSpatialCoverGenerator::Stop(ESpatialStatus Reason) noexcept
{
	if (StopReason != ESpatialStatus::Pending)
	{
		return;
	}
	StopReason = Reason;
	if (Pending.IsValid())
	{
		PhysicsProvider->RequestCancel(Pending);
	}
}
ESpatialStatus FSpatialCoverGenerator::Finish(ESpatialStatus Result) noexcept
{
	if (Work.IsBusy())
	{
		(void)Work.Abort(Result);
	}
	PreparedTile.reset();
	Navigation.reset();
	PhysicsProvider = nullptr;
	Pending = {};
	Offered = {};
	return Result;
}
}
