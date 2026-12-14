#include "Integration/VisionTransmittanceState.h"
#include "VisionTrace.h"
#include <algorithm>

namespace Nexus::Vision
{
bool FVisionTransmittanceState::HasUsefulClear(
	const std::span<const FVisionRayResult> Results, const std::span<const FVisionSequence> Expected) noexcept
{
	for (std::size_t Index = 0; Index < Results.size(); ++Index)
	{
		const FVisionRayResult& Result = Results[Index];
		if (Result.Outcome == EVisionRayOutcome::Clear
			&& (Index == 0 || Results[Index - 1].Sequence != Result.Sequence)
			&& (Index + 1 == Results.size() || Results[Index + 1].Sequence != Result.Sequence)
			&& std::binary_search(Expected.begin(), Expected.end(), Result.Sequence))
		{
			return true;
		}
	}
	return false;
}

void FVisionTransmittanceState::CancelSolid(FVisionTransmittanceBatch& Batch) noexcept
{
	if (Batch.bIsSolidPending && !Batch.bIsSolidCancelRequested)
	{
		Solid->RequestCancel(Batch.Ticket);
		Batch.bIsSolidCancelRequested = true;
	}
}

void FVisionTransmittanceState::CancelMedia(FVisionTransmittanceBatch& Batch) noexcept
{
	if (Batch.bIsMediaPending && !Batch.bIsMediaCancelRequested)
	{
		Media->RequestCancel(Batch.Ticket);
		Batch.bIsMediaCancelRequested = true;
	}
}

void FVisionTransmittanceState::CancelChildren(FVisionTransmittanceBatch& Batch) noexcept
{
	CancelSolid(Batch);
	CancelMedia(Batch);
}

void FVisionTransmittanceState::PollSolid(
	FVisionTransmittanceBatch& Batch, const std::span<FVisionRayResult> Results,
	const std::span<const FVisionSequence> Expected) noexcept
{
	NEXUS_VISION_SCOPE(NexusFoliage_SolidPoll);
	std::fill(Results.begin(), Results.end(), FVisionRayResult{});
	const FVisionPoll P = Solid->Poll(Batch.Ticket, Results);
	switch (P.Status)
	{
	case EVisionPollStatus::Pending:
		return;
	case EVisionPollStatus::Complete:
	case EVisionPollStatus::Cancelled:
		Batch.bIsSolidPending = false;
		if (!Batch.bIsSolidCancelRequested && P.Status == EVisionPollStatus::Complete && P.Count <= Results.size())
		{
			Batch.SolidCount = P.Count;
			const std::span<FVisionRayResult> Valid = Results.first(P.Count);
			std::sort(Valid.begin(), Valid.end(), SolidLess);
			Batch.bHasClearSolid = HasUsefulClear(Valid, Expected);
		}
		Batch.bIsSolidCancelled = !Batch.bIsSolidCancelRequested && P.Status == EVisionPollStatus::Cancelled;
		return;
	}
	CancelSolid(Batch);
}

void FVisionTransmittanceState::PollMedia(
	FVisionTransmittanceBatch& Batch, const std::span<Foliage::FTransmittanceResult> Results) noexcept
{
	NEXUS_VISION_SCOPE(NexusFoliage_MediaPoll);
	std::fill(Results.begin(), Results.end(), Foliage::FTransmittanceResult{});
	const Foliage::FTransmittancePoll P = Media->Poll(Batch.Ticket, Results);
	switch (P.Status)
	{
	case Foliage::ETransmittancePollStatus::Pending:
		return;
	case Foliage::ETransmittancePollStatus::Complete:
	case Foliage::ETransmittancePollStatus::Cancelled:
		Batch.bIsMediaPending = false;
		if (!Batch.bIsMediaCancelRequested && P.Status == Foliage::ETransmittancePollStatus::Complete
			&& P.Count <= Results.size())
		{
			Batch.MediaCount = P.Count;
		}
		return;
	}
	CancelMedia(Batch);
}

void FVisionTransmittanceState::PollChildren(const std::size_t Slot) noexcept
{
	FVisionTransmittanceBatch& Batch = Batches[Slot];
	const std::size_t Offset = Slot * Limits.MaxRaysPerBatch;
	const std::span<FVisionRayResult> SolidResults(SolidScratch.data() + Offset, Batch.Count);
	if (Batch.bIsSolidPending)
	{
		PollSolid(Batch, SolidResults, std::span(Sequences.data() + Offset, Batch.Count));
	}
	if (!Batch.bIsSolidPending && !Batch.bHasClearSolid)
	{
		CancelMedia(Batch);
	}
	if (Batch.bIsMediaPending)
	{
		PollMedia(Batch, std::span(MediaScratch.data() + Offset, Batch.Count));
	}
}
}
