#include "BeliefHostStorage.h"

#include "BeliefHostTrace.h"

#include "Perception/Beliefs/BeliefHostFrame.h"
#include "Vision/Data/Structs/VisionObservation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <tuple>

namespace Nexus::Perception
{
using Beliefs::EBeliefEvidenceKind;
using Beliefs::EBeliefStatus;
using Beliefs::FBeliefEvidence;
using Beliefs::FBeliefPosition;
using Beliefs::FBeliefTimeUs;

EBeliefStatus FBeliefHostStorage::StageVision(const FBeliefHostFrame& Frame) noexcept
{
	NEXUS_BELIEFS_HOST_SCOPE(NexusBeliefsHost_StageVision);
	const std::size_t PreviouslyIgnored = Counters.VisionIgnored;
	VisualInput.clear();
	for (const Vision::FVisionObservation& Observation : Frame.Observations)
	{
		if (!StageObservation(Observation, Frame.NowUs))
		{
			return EBeliefStatus::CapacityExceeded;
		}
	}
	std::sort(VisualInput.begin(), VisualInput.end(), LessVisual);
	if (!ValidateVisualSamples())
	{
		Counters.VisionIgnored = PreviouslyIgnored;
		return EBeliefStatus::InvalidEvidence;
	}
	CandidateVision.clear();
	for (const FBeliefPendingVision& Record : VisionRoutes)
	{
		if (Record.ExpiresUs > Frame.NowUs && !Expired(Record.Evidence.SampleUs, Frame.NowUs))
		{
			CandidateVision.push_back(Record);
		}
	}

	std::uint64_t NextOrdinal = NextVisionOrdinal;
	for (const FBeliefPendingVision& Entry : VisualInput)
	{
		if (Entry.bIsEligible && !RetainObservation(Entry, NextOrdinal))
		{
			return EBeliefStatus::CapacityExceeded;
		}
	}
	std::sort(CandidateVision.begin(), CandidateVision.end(), LessPendingVision);
	VisionRoutes.swap(CandidateVision);
	NextVisionOrdinal = NextOrdinal;
	return EBeliefStatus::Ok;
}

bool FBeliefHostStorage::ValidateVisualSamples() const noexcept
{
	const FBeliefPendingVision* Previous = nullptr;
	for (const FBeliefPendingVision& Entry : VisualInput)
	{
		if (Previous != nullptr && IsSameVisualSource(*Previous, Entry) && !IsSameVisualGeometry(*Previous, Entry))
		{
			return false;
		}
		for (const FBeliefPendingVision& Retained : VisionRoutes)
		{
			if (IsSameVisualSource(Retained, Entry) && !IsSameVisualGeometry(Retained, Entry))
			{
				return false;
			}
		}
		Previous = &Entry;
	}
	return true;
}

bool FBeliefHostStorage::IsSameVisualSource(const FBeliefPendingVision& A, const FBeliefPendingVision& B) noexcept
{
	return A.Evidence.VisualSample == B.Evidence.VisualSample;
}

bool FBeliefHostStorage::IsSameVisualGeometry(const FBeliefPendingVision& A, const FBeliefPendingVision& B) noexcept
{
	return A.Evidence.SampleUs == B.Evidence.SampleUs && A.ExpiresUs == B.ExpiresUs
		&& std::get<FBeliefPosition>(A.Evidence.Estimate).MeanM == std::get<FBeliefPosition>(B.Evidence.Estimate).MeanM;
}

bool FBeliefHostStorage::StageObservation(
	const Vision::FVisionObservation& Observation, const FBeliefTimeUs NowUs) noexcept
{
	if (Observation.Audience != Settings.Audience)
	{
		return true;
	}
	if (!Observation.PositionEstimate || Observation.Id == 0 || Observation.PositionEstimate->Sequence == 0)
	{
		++Counters.VisionIgnored;
		return true;
	}

	const Vision::FVisionPositionEstimate& Position = *Observation.PositionEstimate;
	const std::size_t Index = static_cast<std::size_t>(Observation.Stage);
	constexpr std::array<EBeliefEvidenceKind, 4> Kinds{EBeliefEvidenceKind::Glimpse, EBeliefEvidenceKind::Noticed,
		EBeliefEvidenceKind::Identified, EBeliefEvidenceKind::Recognized};
	constexpr std::array<double, Kinds.size()> SigmasM{3.0, 1.5, 0.5, 0.35};
	constexpr std::array<double, Kinds.size()> Confidences{0.25, 0.45, 0.85, 0.95};
	constexpr double MaxCoordinateM = 1.0e9;
	const bool bIsValidStage = Index > 0 && Index <= Kinds.size();
	const bool bIsEligible =
		bIsValidStage && Observation.bHasFreshVisibility && Position.SampleUs <= NowUs && Position.ExpiresUs > NowUs
		&& !Expired(Position.SampleUs, NowUs) && std::abs(Position.PositionM.X) <= MaxCoordinateM
		&& std::abs(Position.PositionM.Y) <= MaxCoordinateM && std::abs(Position.PositionM.Z) <= MaxCoordinateM;
	if (!bIsEligible)
	{
		++Counters.VisionIgnored;
	}
	if (VisualInput.size() == VisualInput.capacity())
	{
		return false;
	}

	constexpr std::uint64_t VisionStream = 1;
	const std::size_t TuningIndex = bIsValidStage ? Index - 1 : 0;
	FBeliefEvidence Evidence{Settings.Audience, {VisionStream, Settings.VisionEpoch, 0}, Position.SampleUs, NowUs,
		Kinds[TuningIndex],
		FBeliefPosition{{Position.PositionM.X, Position.PositionM.Y, Position.PositionM.Z}, SigmasM[TuningIndex]},
		Confidences[TuningIndex]};
	Evidence.VisualSample = {Observation.Id, Position.Sequence};
	VisualInput.push_back({Evidence, Position.ExpiresUs, false, bIsEligible});
	return true;
}

bool FBeliefHostStorage::RetainObservation(FBeliefPendingVision Observation, std::uint64_t& NextOrdinal) noexcept
{
	for (FBeliefPendingVision& Record : CandidateVision)
	{
		if (Record.Evidence.VisualSample.Observation != Observation.Evidence.VisualSample.Observation)
		{
			continue;
		}
		const std::uint64_t Sequence = Observation.Evidence.VisualSample.RaySequence;
		const std::uint64_t Previous = Record.Evidence.VisualSample.RaySequence;
		const bool bIsPromotion = Record.Evidence.Kind < EBeliefEvidenceKind::Identified
							   && Observation.Evidence.Kind >= EBeliefEvidenceKind::Identified;
		if (Sequence < Previous || (Sequence == Previous && !bIsPromotion))
		{
			return true;
		}
		if (NextOrdinal == (std::numeric_limits<std::uint64_t>::max)())
		{
			return false;
		}
		Observation.Evidence.Key.Sequence = ++NextOrdinal;
		Record = Observation;
		return true;
	}
	if (CandidateVision.size() == CandidateVision.capacity()
		|| NextOrdinal == (std::numeric_limits<std::uint64_t>::max)())
	{
		return false;
	}
	Observation.Evidence.Key.Sequence = ++NextOrdinal;
	CandidateVision.push_back(Observation);
	return true;
}

void FBeliefHostStorage::AppendReadyVision() noexcept
{
	for (const FBeliefPendingVision& Pending : VisionRoutes)
	{
		if (Pending.bIsDelivered)
		{
			continue;
		}
		if (Batch.size() == Batch.capacity())
		{
			++Counters.DeferredEvidenceRows;
			continue;
		}
		Batch.push_back(Pending.Evidence);
	}
}

bool FBeliefHostStorage::LessVisual(const FBeliefPendingVision& A, const FBeliefPendingVision& B) noexcept
{
	return std::tie(A.Evidence.VisualSample.Observation, A.Evidence.VisualSample.RaySequence, A.Evidence.Kind)
		 < std::tie(B.Evidence.VisualSample.Observation, B.Evidence.VisualSample.RaySequence, B.Evidence.Kind);
}

bool FBeliefHostStorage::LessPendingVision(const FBeliefPendingVision& A, const FBeliefPendingVision& B) noexcept
{
	return std::tie(A.Evidence.SampleUs, A.Evidence.Key.Sequence)
		 < std::tie(B.Evidence.SampleUs, B.Evidence.Key.Sequence);
}
}
