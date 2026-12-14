#include "VisionStorage.h"

#include "VisionMath.h"

#include <algorithm>
#include "NexusRuntimeSupport/NexusDiagnostics.h"

#include "VisionTrace.h"

namespace Nexus::Vision
{
void FVisionStorage::Select(const FVisionFrame& Frame) noexcept
{
	NEXUS_VISION_SCOPE(NexusVision_SelectCandidates);
	const FVisionTimer Timer(FVisionTimer::Field(Frame.Timing, &FVisionTiming::SelectionNs));
	Selected.clear();
	std::fill_n(TopCounts.begin(), Frame.Observers.size(), 0);
	for (const FCandidate& Candidate : Gathered)
	{
		InsertCandidate(Candidate);
	}
	for (std::size_t Index = 0; Index < Frame.Observers.size(); ++Index)
	{
		const FCandidate* const Row = Top.data() + Index * CandidateStride;
		Selected.insert(Selected.end(), Row, Row + TopCounts[Index]);
	}
	if (Selected.size() > Profile.Limits.MaxPairs)
	{
		std::sort(Selected.begin(), Selected.end(), CandidateIsBetter);
		Selected.resize(Profile.Limits.MaxPairs);
	}
	std::sort(Selected.begin(), Selected.end(), CandidateKeyLess);
	Reconcile(Frame);
	Counters.CandidateSelected = Selected.size();
	Counters.ActivePairs = Active.size();
}

void FVisionStorage::InsertCandidate(const FCandidate& Candidate) noexcept
{
	const std::size_t TierCap = Candidate.Tier == EVisionTier::Near ? Profile.NearCandidates : Profile.FarCandidates;
	const std::size_t Capacity = std::min(TierCap, CandidateStride);
	std::size_t& Count = TopCounts[Candidate.ObserverIndex];
	FCandidate* const Row = Top.data() + Candidate.ObserverIndex * CandidateStride;
	std::size_t Position = 0;
	while (Position < Count && CandidateIsBetter(Row[Position], Candidate))
	{
		if (Row[Position].Key == Candidate.Key)
		{
			return;
		}
		++Position;
	}
	if (Position >= Capacity || (Position < Count && Row[Position].Key == Candidate.Key))
	{
		return;
	}
	if (Count < Capacity)
	{
		++Count;
	}
	std::move_backward(Row + Position, Row + Count - 1, Row + Count);
	Row[Position] = Candidate;
}

void FVisionStorage::Reconcile(const FVisionFrame& Frame) noexcept
{
	const std::size_t NoSlot = Pairs.size();
	for (FCandidate& Candidate : Selected)
	{
		Candidate.Slot = NoSlot;
	}
	std::size_t Next = 0;
	for (const std::size_t Slot : Active)
	{
		const FPairKey Key = Pairs[Slot].Candidate.Key;
		while (Next < Selected.size() && Selected[Next].Key < Key)
		{
			++Next;
		}
		if (Next < Selected.size() && Selected[Next].Key == Key)
		{
			Selected[Next].Slot = Slot;
			++Next;
		}
		else
		{
			RetirePair(Slot, Frame.NowUs);
		}
	}
	Active.clear();
	for (FCandidate& Candidate : Selected)
	{
		if (Candidate.Slot == NoSlot)
		{
			AttachPair(Candidate, Frame);
		}
		else
		{
			UpdatePair(Candidate, Frame.NowUs);
		}
		Active.push_back(Candidate.Slot);
	}
}

void FVisionStorage::RetirePair(const std::size_t Slot, const FVisionTimeUs NowUs) noexcept
{
	FVisPair& Pair = Pairs[Slot];
	if (Pair.Stage != EVisionStage::None)
	{
		const EVisionStage Previous = Pair.Stage;
		Pair.Stage = EVisionStage::None;
		Transitions.push_back({{Pair.ObservationId, Pair.Candidate.Key.Audience, Pair.Stage, Pair.LastVisibleUs, false},
			Previous, NowUs});
	}
	Pair = {};
	Free.push_back(Slot);
}

void FVisionStorage::AttachPair(FCandidate& Candidate, const FVisionFrame& Frame) noexcept
{
	NEXUS_CHECKF(!Free.empty(), "A selected pair slot must have been freed before reuse.");
	Candidate.Slot = Free.back();
	Free.pop_back();
	FVisPair& Pair = Pairs[Candidate.Slot];
	Pair.Candidate = Candidate;
	Pair.Generation = Frame.Id;
	Pair.DeadlinePeriodUs = GetRefresh(Pair);
	Pair.NextDueUs = Frame.NowUs + GetInitialRefreshDelay(Pair);
}

void FVisionStorage::UpdatePair(const FCandidate& Candidate, const FVisionTimeUs NowUs) noexcept
{
	FVisPair& Pair = Pairs[Candidate.Slot];
	const bool bIsEngagementChanged = Candidate.bIsEngaged != Pair.Candidate.bIsEngaged;
	const bool bIsPromoted = Candidate.Tier == EVisionTier::Near && Pair.Candidate.Tier == EVisionTier::Far;
	const FVisionPointMask Removed = Pair.Candidate.Available & ~Candidate.Available;
	for (std::size_t Point = 0; Point < Profile.Limits.MaxBodyPoints; ++Point)
	{
		if ((Removed & FVisionMath::PointBit(Point)) != 0)
		{
			Pair.Points[Point] = {};
		}
	}
	Pair.Candidate = Candidate;
	if (bIsEngagementChanged || bIsPromoted)
	{
		Pair.NextDueUs = NowUs;
		Pair.DeadlinePeriodUs = GetRefresh(Pair);
		Pair.MissedPeriods = 0;
	}
}
}
