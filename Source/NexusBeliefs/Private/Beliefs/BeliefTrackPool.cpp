#include "BeliefStorage.h"

#include "BeliefTrace.h"

#include "NexusRuntimeSupport/NexusDiagnostics.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Nexus::Beliefs
{
EBeliefStatus FBeliefStorage::AddTrack(FBeliefState& Candidate, const FBeliefEvidence& Evidence) noexcept
{
	NEXUS_BELIEFS_SCOPE(NexusBeliefs_CreateTrack);
	const FBeliefTimer Gaussian(Candidate.bMeasuresTiming ? &Candidate.Timing.GaussianNs : nullptr);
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

	FBeliefTrackRecord& Record = Candidate.Slots[Slot];
	FBeliefTrack& Track = Record.Filtered;
	if (Track.Handle.Generation != 0)
	{
		Emit(Candidate,
			{Track.Handle, Track.State, EBeliefTrackState::None, EBeliefTransitionReason::Evicted, Candidate.NowUs});
	}
	const bool bIsVisible =
		IsStrongVisual(Evidence.Kind) && Candidate.NowUs - Evidence.SampleUs <= Settings.FreshVisionUs;
	const EBeliefTrackState State = bIsVisible ? EBeliefTrackState::Visible : EBeliefTrackState::Recent;
	ReleaseParticles(Candidate, Record);
	Record = {};
	Track = {{static_cast<std::uint32_t>(Slot), ++Candidate.LastGeneration}, State, SeedPosition(Evidence),
		WeightEvidence(Evidence, Candidate.NowUs), Evidence.SampleUs, Evidence.Key, Evidence.AuthorizedIdentity,
		Evidence.Descriptor, {}, GetProvenance(Evidence.Kind)};
	Record.FilterUs = Evidence.SampleUs;
	Emit(Candidate, {Track.Handle, EBeliefTrackState::None, State, EBeliefTransitionReason::Created, Candidate.NowUs});
	ApplyVisual(Candidate, Record, Evidence);
	IndexAssociationTrack(Record);
	return EBeliefStatus::Ok;
}

FBeliefPosition FBeliefStorage::SeedPosition(const FBeliefEvidence& Evidence) noexcept
{
	const FBeliefPosition* const Position = std::get_if<FBeliefPosition>(&Evidence.Estimate);
	if (Position != nullptr)
	{
		FBeliefPosition Result = *Position;
		constexpr double GlimpseSigmaM = 2.0;
		constexpr double NoticedSigmaM = 1.0;
		if (Evidence.Kind == EBeliefEvidenceKind::Glimpse)
		{
			Result.SigmaM = (std::max)(Result.SigmaM, GlimpseSigmaM);
		}
		if (Evidence.Kind == EBeliefEvidenceKind::Noticed)
		{
			Result.SigmaM = (std::max)(Result.SigmaM, NoticedSigmaM);
		}
		return Result;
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

std::size_t FBeliefStorage::SelectSlot(const FBeliefState& Candidate) const noexcept
{
	std::size_t Selected = Candidate.Slots.size();
	for (std::size_t Index = 0; Index < Candidate.Slots.size(); ++Index)
	{
		const FBeliefTrackRecord& Record = Candidate.Slots[Index];
		const FBeliefTrack& Track = Record.Filtered;
		if (Track.Handle.Generation == 0)
		{
			return Index;
		}
		if (Track.State == EBeliefTrackState::Visible)
		{
			continue;
		}
		if (Selected == Candidate.Slots.size() || Track.State > Candidate.Slots[Selected].Filtered.State
			|| (Track.State == Candidate.Slots[Selected].Filtered.State
				&& AgeConfidence(Record, Candidate.NowUs) < AgeConfidence(Candidate.Slots[Selected], Candidate.NowUs)))
		{
			Selected = Index;
		}
	}
	return Selected;
}

void FBeliefStorage::PublishTracks(FBeliefState& Candidate) const noexcept
{
	NEXUS_BELIEFS_SCOPE(NexusBeliefs_PublishTracks);
	NEXUS_CHECKF(Candidate.Published.capacity() == Candidate.Slots.size(), "Track slots exceed publication capacity");
	for (const FBeliefTrackRecord& Record : Candidate.Slots)
	{
		if (Record.Filtered.Handle.Generation != 0)
		{
			Candidate.Published.push_back(Predict(Record, Candidate.NowUs));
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
