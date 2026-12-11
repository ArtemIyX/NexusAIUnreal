#include "VisionStorage.h"

#include "VisionMath.h"
#include "Vision/VisionRayPort.h"

#include <algorithm>

#include "VisionTrace.h"

namespace Nexus::Vision
{
void FVisionStorage::Poll(const FVisionTimeUs NowUs, IVisionRayPort& Port, FVisionTiming* const Timing) noexcept
{
	NEXUS_VISION_SCOPE(NexusVision_ApplyResults);
	const FVisionTimer Timer(FVisionTimer::Field(Timing, &FVisionTiming::ResultsNs));
	std::size_t Retained = 0;
	for (const std::size_t Slot : BatchOrder)
	{
		if (!PollBatch(Slot, NowUs, Port, Timing))
		{
			BatchOrder[Retained++] = Slot;
		}
		else
		{
			FreeBatches.push_back(Slot);
		}
	}
	BatchOrder.resize(Retained);
	if (BatchOrder.empty())
	{
		BoundPort = nullptr;
	}
	Counters.InFlight = Retained;
	Counters.InFlightHighWater = InFlightHighWater;
}

bool FVisionStorage::PollBatch(
	const std::size_t Slot, const FVisionTimeUs NowUs, IVisionRayPort& Port, FVisionTiming* const Timing) noexcept
{
	FBatchSlot& Batch = Batches[Slot];
	const std::span<FVisionRayResult> Results(ResultScratch.data(), Batch.Count);
	FVisionPoll PollResult;
	{
		NEXUS_VISION_SCOPE(NexusVision_AdapterPoll);
		const FVisionTimer AdapterTimer(FVisionTimer::Field(Timing, &FVisionTiming::AdapterNs));
		if (!Batch.bIsCancelling && (bIsShuttingDown || NowUs >= Batch.ExpiresUs))
		{
			Port.RequestCancel(Batch.Ticket);
			Batch.bIsCancelling = true;
		}
		PollResult = Port.Poll(Batch.Ticket, Results);
		if (PollResult.Status != EVisionPollStatus::Pending && PollResult.Status != EVisionPollStatus::Complete
			&& PollResult.Status != EVisionPollStatus::Cancelled)
		{
			if (!Batch.bIsCancelling)
			{
				Port.RequestCancel(Batch.Ticket);
				Batch.bIsCancelling = true;
			}
			return false;
		}
	}
	if (PollResult.Status == EVisionPollStatus::Pending)
	{
		return false;
	}
	if (Batch.bIsCancelling || PollResult.Status == EVisionPollStatus::Cancelled)
	{
		Counters.CancelledResults += Batch.Count;
		return true;
	}
	if (PollResult.Status != EVisionPollStatus::Complete || PollResult.Count > Batch.Count)
	{
		Counters.FailedResults += Batch.Count;
		return true;
	}
	const std::span<const FVisionRayRequest> BatchRequests(
		Requests.data() + Slot * Profile.Limits.MaxRaysPerFrame, Batch.Count);
	{
		NEXUS_VISION_SCOPE(NexusVision_EvidenceApplication);
		ApplyBatch(BatchRequests, Results.first(PollResult.Count), NowUs);
	}
	return true;
}

bool FVisionStorage::ResultSequenceLess(const FVisionRayResult& Lhs, const FVisionRayResult& Rhs) noexcept
{
	return Lhs.Sequence < Rhs.Sequence;
}

void FVisionStorage::ApplyBatch(const std::span<const FVisionRayRequest> BatchRequests,
	const std::span<FVisionRayResult> Results, const FVisionTimeUs NowUs) noexcept
{
	std::sort(Results.begin(), Results.end(), ResultSequenceLess);
	std::size_t Next = 0;
	for (const FVisionRayRequest& Request : BatchRequests)
	{
		while (Next < Results.size() && Results[Next].Sequence < Request.Sequence)
		{
			++Counters.StaleResults;
			++Next;
		}
		if (Next == Results.size() || Results[Next].Sequence != Request.Sequence)
		{
			++Counters.FailedResults;
			continue;
		}
		const FVisionRayResult Result = Results[Next++];
		if (Next == Results.size() || Results[Next].Sequence != Request.Sequence)
		{
			ApplyResult(Request, Result, NowUs);
			continue;
		}
		++Counters.FailedResults;
		while (Next < Results.size() && Results[Next].Sequence == Request.Sequence)
		{
			++Counters.StaleResults;
			++Next;
		}
	}
	Counters.StaleResults += Results.size() - Next;
}

void FVisionStorage::ApplyResult(
	const FVisionRayRequest& Request, const FVisionRayResult& Result, const FVisionTimeUs NowUs) noexcept
{
	const EVisionRayOutcome Outcome = Result.Outcome;
	if (Outcome == EVisionRayOutcome::Cancelled)
	{
		++Counters.CancelledResults;
		return;
	}
	if ((Outcome != EVisionRayOutcome::Clear && Outcome != EVisionRayOutcome::Blocked)
		|| (Outcome == EVisionRayOutcome::Clear
			&& !(Result.MediaTransmittance >= 0.0 && Result.MediaTransmittance <= 1.0)))
	{
		++Counters.FailedResults;
		return;
	}
	FVisPair& Pair = Pairs[Request.PairSlot];
	const std::size_t Point = static_cast<std::size_t>(Request.Point);
	FPointEvidence& Evidence = Pair.Points[Point];
	const FVisionTimeUs ExpiresUs = Request.SampleUs + Profile.EvidenceTtlUs[Point];
	if (Pair.Generation != Request.PairGeneration || Pair.Candidate.Key.Observer != Request.Observer
		|| Pair.Candidate.Key.Target != Request.Target || Evidence.LatestAccepted != Request.Sequence
		|| (Pair.Candidate.Available & FVisionMath::PointBit(Point)) == 0 || NowUs >= ExpiresUs)
	{
		++Counters.StaleResults;
		return;
	}
	Counters.OldestAppliedResultAgeUs = std::max(Counters.OldestAppliedResultAgeUs, NowUs - Request.SampleUs);
	Evidence.Sample = {Request.To, Request.Sequence, Request.SampleUs, ExpiresUs};
	Evidence.Transmittance = Outcome == EVisionRayOutcome::Clear ? Result.MediaTransmittance : 0.0;
	if (Evidence.Transmittance > 0.0)
	{
		Pair.LastVisibleUs = std::max(Pair.LastVisibleUs, Request.SampleUs);
	}
}
}
