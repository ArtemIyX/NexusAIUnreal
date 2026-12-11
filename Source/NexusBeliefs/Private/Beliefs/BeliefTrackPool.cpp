#include "BeliefStorage.h"

#include "NexusRuntimeSupport/NexusDiagnostics.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Nexus::Beliefs
{
EBeliefStatus FBeliefStorage::AddTrack(FBeliefState& Candidate, const FBeliefEvidence& Evidence) const noexcept
{
	const std::size_t Slot = SelectSlot(Candidate);
	if (Slot == Candidate.Slots.size())
	{
		++Candidate.Counters.TrackDrops;
		return EBeliefStatus::Ok;
	}
	if (Candidate.LastGeneration == (std::numeric_limits<FBeliefGeneration>::max)())
	{
		return EBeliefStatus::GenerationExhausted;
	}

	FBeliefTrack& Track = Candidate.Slots[Slot];
	if (Track.Handle.Generation != 0)
	{
		Emit(Candidate,
			{Track.Handle, Track.State, EBeliefTrackState::None, EBeliefTransitionReason::Evicted, Candidate.NowUs});
	}
	const bool bIsVisible =
		IsStrongVisual(Evidence.Kind) && Candidate.NowUs - Evidence.SampleUs <= Settings.FreshVisionUs;
	const EBeliefTrackState State = bIsVisible ? EBeliefTrackState::Visible : EBeliefTrackState::Recent;
	Track = {{static_cast<std::uint32_t>(Slot), ++Candidate.LastGeneration}, State, SeedPosition(Evidence),
		Evidence.Confidence, Evidence.SampleUs, Evidence.Key, Evidence.AuthorizedIdentity, Evidence.Descriptor};
	Emit(Candidate, {Track.Handle, EBeliefTrackState::None, State, EBeliefTransitionReason::Created, Candidate.NowUs});
	return EBeliefStatus::Ok;
}

FBeliefPosition FBeliefStorage::SeedPosition(const FBeliefEvidence& Evidence) noexcept
{
	const FBeliefPosition* const Position = std::get_if<FBeliefPosition>(&Evidence.Estimate);
	if (Position != nullptr)
	{
		return *Position;
	}
	const FBeliefWedge* const Wedge = std::get_if<FBeliefWedge>(&Evidence.Estimate);
	NEXUS_CHECKF(Wedge != nullptr, "Admitted location must be a point estimate or a wedge");
	const double Mid = std::sqrt(Wedge->MinRangeM * Wedge->MaxRangeM);
	const double RadialSigma = (Wedge->MaxRangeM - Wedge->MinRangeM) * 0.5;
	const double LateralSigma = Mid * (std::min)(1.0, Wedge->AngularSigmaRad);
	return {{std::clamp(Wedge->OriginM.X + Wedge->Direction.X * Mid, -MaxPositionM, MaxPositionM),
				std::clamp(Wedge->OriginM.Y + Wedge->Direction.Y * Mid, -MaxPositionM, MaxPositionM),
				std::clamp(Wedge->OriginM.Z + Wedge->Direction.Z * Mid, -MaxPositionM, MaxPositionM)},
		std::clamp((std::max)(RadialSigma, LateralSigma), MinSigmaM, MaxSigmaM)};
}

bool FBeliefStorage::IsStrongVisual(const EBeliefEvidenceKind Kind) noexcept
{
	return Kind == EBeliefEvidenceKind::Identified || Kind == EBeliefEvidenceKind::Recognized;
}

std::size_t FBeliefStorage::SelectSlot(const FBeliefState& Candidate) noexcept
{
	std::size_t Selected = Candidate.Slots.size();
	for (std::size_t Index = 0; Index < Candidate.Slots.size(); ++Index)
	{
		const FBeliefTrack& Track = Candidate.Slots[Index];
		if (Track.Handle.Generation == 0)
		{
			return Index;
		}
		if (Track.State == EBeliefTrackState::Visible)
		{
			continue;
		}
		if (Selected == Candidate.Slots.size() || Track.State > Candidate.Slots[Selected].State
			|| (Track.State == Candidate.Slots[Selected].State
				&& Track.Confidence < Candidate.Slots[Selected].Confidence))
		{
			Selected = Index;
		}
	}
	return Selected;
}

void FBeliefStorage::PublishTracks(FBeliefState& Candidate) noexcept
{
	NEXUS_CHECKF(Candidate.Published.capacity() == Candidate.Slots.size(), "Track slots exceed publication capacity");
	for (const FBeliefTrack& Track : Candidate.Slots)
	{
		if (Track.Handle.Generation != 0)
		{
			Candidate.Published.push_back(Track);
		}
	}
	Candidate.Counters.TrackHighWater = (std::max)(Candidate.Counters.TrackHighWater, Candidate.Published.size());
}

void FBeliefStorage::Emit(FBeliefState& Candidate, const FBeliefTransition& Transition) noexcept
{
	if (Candidate.Transitions.size() == Candidate.Transitions.capacity())
	{
		++Candidate.Counters.TransitionDrops;
		return;
	}
	Candidate.Transitions.push_back(Transition);
}
}
