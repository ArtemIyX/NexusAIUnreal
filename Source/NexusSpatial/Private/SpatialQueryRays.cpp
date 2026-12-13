#include "SpatialQueryJobData.h"
#include "SpatialTrace.h"
#include <algorithm>
#include <cmath>

namespace Nexus::Spatial
{
class FSpatialQueryRayValidation
{
public:
	[[nodiscard]] static bool IsValid(const FSpatialRayHit& Hit) noexcept
	{
		return !Hit.bIsBlocking || (Hit.Position.IsFinite() && Hit.Normal.IsFinite()
			&& std::isfinite(Hit.Distance) && Hit.Distance >= 0.0);
	}
};

ESpatialStatus FSpatialQueryJobData::RunRays(std::size_t DispatchRayQuota) noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_QueryRays);
	if (Ticket.IsValid())
	{
		const ESpatialStatus Status = PollPacket();
		if (Status != ESpatialStatus::Ready)
		{
			return Status;
		}
	}
	if (Stage == ESpatialQueryStage::Drain)
	{
		return StopReason;
	}
	if (ScoredBlocks == PacketCount)
	{
		const bool bCanDispatch = DispatchRayQuota != 0 || Stats.RaysSubmitted == Request.Definition.RayLimit;
		if (!Request.Overwatch && Cursor < CandidateCount && CouldRank(Candidates[Cursor]) && !bCanDispatch)
		{
			return ESpatialStatus::Pending;
		}
		const ESpatialStatus Prepared = PreparePacket();
		if (Prepared != ESpatialStatus::Ready)
		{
			return Prepared;
		}
		if (Request.Overwatch)
		{
			ResolvePacketPrefix();
			if (ScoredBlocks == PacketCount && Cursor < CandidateCount)
			{
				return ESpatialStatus::Pending;
			}
		}
	}
	return DispatchSlice(DispatchRayQuota);
}

ESpatialStatus FSpatialQueryJobData::PollPacket() noexcept
{
	const std::span<FSpatialRayHit> Results = std::span{Hits}.subspan(ReceivedRays, InFlightRays);
	const FSpatialPoll Poll = Physics->PollRays(Ticket, Results);
	if (Poll.Status == ESpatialStatus::Pending)
	{
		return ESpatialStatus::Pending;
	}
	if (Poll.Status == ESpatialStatus::Capacity)
	{
		Stop(ESpatialStatus::Failed);
		return ESpatialStatus::Pending;
	}
	Ticket = {};
	if (Stage == ESpatialQueryStage::Drain)
	{
		return StopReason;
	}
	if (Poll.Status != ESpatialStatus::Ready)
	{
		return Poll.Status == ESpatialStatus::Empty ? ESpatialStatus::Failed : Poll.Status;
	}
	if (Poll.Count != InFlightRays || !std::ranges::all_of(Results, &FSpatialQueryRayValidation::IsValid))
	{
		return ESpatialStatus::Failed;
	}

	ReceivedRays += InFlightRays;
	InFlightRays = 0;
	ResolvePacketPrefix();
	return ESpatialStatus::Ready;
}

void FSpatialQueryJobData::ResolvePacketPrefix() noexcept
{
	while (ScoredBlocks < PacketCount)
	{
		const FSpatialQueryRayBlock& Block = Blocks[ScoredBlocks];
		if (Block.Count > ReceivedRays - ScoredRays)
		{
			break;
		}
		FSpatialQueryRow Row;
		Stats.RayEvaluated += Block.Count != 0;
		const std::span<const FSpatialRayHit> Results = std::span{Hits}.subspan(ScoredRays, Block.Count);
		const ESpatialQueryDisposition Disposition = ResolveBlock(Block, Results, Row);
		RecordBlock(Block, Results, Disposition, Row);
		if (Disposition == ESpatialQueryDisposition::Ranked)
		{
			Rank(Row);
		}
		else
		{
			++Stats.RayRejected;
		}
		ScoredRays += Block.Count;
		++ScoredBlocks;
	}
}

void FSpatialQueryJobData::ResetPacket() noexcept
{
	PacketCount = 0;
	PacketRays = 0;
	InFlightRays = 0;
	ReceivedRays = 0;
	ScoredRays = 0;
	ScoredBlocks = 0;
}

ESpatialStatus FSpatialQueryJobData::PreparePacket() noexcept
{
	static_assert(FSpatialQueryLimits::MaxPacketCandidates * FSpatialQueryLimits::MaxRaysPerCandidate <= FSpatialLimits::MaxRays);
	if (!bPacketBuilding)
	{
		ResetPacket();
		bPacketBuilding = true;
	}
	while (Cursor < CandidateCount && PacketCount < Request.Definition.TopK && CouldRank(Candidates[Cursor]))
	{
		FSpatialQueryRayBlock& Block = Blocks[PacketCount];
		const ESpatialStatus Status = BuildBlock(Cursor, Block);
		if (Status == ESpatialStatus::Empty)
		{
			RecordDisposition(Candidates[Cursor].Diagnostic, ESpatialQueryDisposition::GeometryRejected);
			++Stats.RayRejected;
			++Cursor;
			continue;
		}
		if (Status != ESpatialStatus::Ready)
		{
			return Status;
		}
		std::ranges::copy(std::span{Block.Rays}.first(Block.Count), Rays.begin() + PacketRays);
		PacketRays += Block.Count;
		++PacketCount;
		++Cursor;
	}
	bPacketBuilding = false;
	return ESpatialStatus::Ready;
}

ESpatialStatus FSpatialQueryJobData::DispatchSlice(std::size_t DispatchRayQuota) noexcept
{
	if (ScoredBlocks == PacketCount || !CouldRank(Candidates[Blocks[ScoredBlocks].Candidate]))
	{
		RecordPruned();
		Stats.BoundPruned += PacketCount - ScoredBlocks + CandidateCount - Cursor;
		return Result.Count == 0 ? ESpatialStatus::Empty : ESpatialStatus::Ready;
	}
	const std::size_t Remaining = Request.Definition.RayLimit - Stats.RaysSubmitted;
	if (Remaining == 0)
	{
		return ESpatialStatus::RayBudgetExhausted;
	}
	const std::size_t Count = std::min({DispatchRayQuota, Remaining, PacketRays - ReceivedRays});
	if (Count == 0)
	{
		return ESpatialStatus::Pending;
	}
	const FSpatialRayBatch Batch{Request.Revision, std::span{Rays}.subspan(ReceivedRays, Count)};
	const ESpatialStatus Submitted = Physics->SubmitRays(Batch, Ticket);
	if (Submitted == ESpatialStatus::Capacity)
	{
		return ESpatialStatus::Pending;
	}
	if (Submitted != ESpatialStatus::Pending || !Ticket.IsValid())
	{
		return Submitted == ESpatialStatus::Ready || Submitted == ESpatialStatus::Empty || Submitted == ESpatialStatus::Pending
			? ESpatialStatus::Failed : Submitted;
	}
	InFlightRays = Count;
	Stats.RaysSubmitted += Count;
	++Stats.RayPackets;
	return ESpatialStatus::Pending;
}
}
