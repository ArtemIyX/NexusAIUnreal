#include "Integration/VisionTransmittanceState.h"
#include "VisionTrace.h"
#include <algorithm>

namespace Nexus::Vision
{
bool FVisionTransmittanceState::SolidLess(const FVisionRayResult& A, const FVisionRayResult& B) noexcept
{
	return A.Sequence < B.Sequence;
}

bool FVisionTransmittanceState::MediaLess(
	const Foliage::FTransmittanceResult& A, const Foliage::FTransmittanceResult& B) noexcept
{
	return A.Sequence < B.Sequence;
}

FVisionRayResult FVisionTransmittanceState::JoinRay(const std::size_t Slot, const FVisionSequence Sequence,
	const std::span<const FVisionRayResult> SolidResults,
	const std::span<const Foliage::FTransmittanceResult> MediaResults) noexcept
{
	const FVisionTransmittanceBatch& Batch = Batches[Slot];
	if (Batch.bIsSolidCancelled)
	{
		return {Sequence, EVisionRayOutcome::Cancelled};
	}
	const FVisionRayResult SolidKey{Sequence};
	const std::span<const FVisionRayResult>::iterator S =
		std::lower_bound(SolidResults.begin(), SolidResults.end(), SolidKey, SolidLess);
	if (S == SolidResults.end() || S->Sequence != Sequence
		|| (S + 1 != SolidResults.end() && (S + 1)->Sequence == Sequence))
	{
		Count(Stats.SolidFailed);
		return SolidKey;
	}
	if (S->Outcome == EVisionRayOutcome::Blocked || S->Outcome == EVisionRayOutcome::Cancelled)
	{
		return {Sequence, S->Outcome, 0.0};
	}
	if (S->Outcome != EVisionRayOutcome::Clear)
	{
		Count(Stats.SolidFailed);
		return SolidKey;
	}

	const Foliage::FTransmittanceResult MediaKey{Sequence};
	const std::span<const Foliage::FTransmittanceResult>::iterator M =
		std::lower_bound(MediaResults.begin(), MediaResults.end(), MediaKey, MediaLess);
	if (M == MediaResults.end() || M->Sequence != Sequence || M->Revision != Batch.Revision
		|| (M + 1 != MediaResults.end() && (M + 1)->Sequence == Sequence))
	{
		Count(Batch.bIsMediaSaturated ? Stats.MediaBudgetExhausted : Stats.MediaFailed);
		return SolidKey;
	}
	if (M->Status == Foliage::ETransmittanceStatus::Capacity)
	{
		Count(Stats.MediaBudgetExhausted);
		return SolidKey;
	}
	if ((M->Status != Foliage::ETransmittanceStatus::Exact && M->Status != Foliage::ETransmittanceStatus::RegionalFallback)
		|| !(M->Transmittance >= 0.0 && M->Transmittance <= 1.0))
	{
		Count(Stats.MediaFailed);
		return SolidKey;
	}
	if (M->Status == Foliage::ETransmittanceStatus::RegionalFallback)
	{
		Count(Stats.Fallback);
	}
	return {Sequence, EVisionRayOutcome::Clear, M->Transmittance};
}

void FVisionTransmittanceState::Join(const std::size_t Slot, const std::span<FVisionRayResult> Results) noexcept
{
	NEXUS_VISION_SCOPE(NexusFoliage_ResultJoin);
	const FVisionTransmittanceBatch& Batch = Batches[Slot];
	const std::size_t Offset = Slot * Limits.MaxRaysPerBatch;
	const std::span<FVisionRayResult> SolidResults(SolidScratch.data() + Offset, Batch.SolidCount);
	const std::span<Foliage::FTransmittanceResult> MediaResults(MediaScratch.data() + Offset, Batch.MediaCount);
	std::sort(MediaResults.begin(), MediaResults.end(), MediaLess);
	for (std::size_t Index = 0; Index < Batch.Count; ++Index)
	{
		Results[Index] = JoinRay(Slot, Sequences[Offset + Index], SolidResults, MediaResults);
	}
}
}
