#include "BeliefStorage.h"

#include "BeliefTrace.h"

#include <algorithm>

namespace Nexus::Beliefs
{
bool FBeliefStorage::IsVisual(const EBeliefEvidenceKind Kind) noexcept
{
	return Kind == EBeliefEvidenceKind::Glimpse || Kind == EBeliefEvidenceKind::Noticed || IsStrongVisual(Kind);
}

EBeliefProvenance FBeliefStorage::GetProvenance(const EBeliefEvidenceKind Kind) noexcept
{
	if (IsVisual(Kind))
	{
		return EBeliefProvenance::Vision;
	}
	return Kind == EBeliefEvidenceKind::Hearing ? EBeliefProvenance::Hearing : EBeliefProvenance::Report;
}

EBeliefProvenance FBeliefStorage::Combine(const EBeliefProvenance A, const EBeliefProvenance B) noexcept
{
	return static_cast<EBeliefProvenance>(static_cast<std::uint8_t>(A) | static_cast<std::uint8_t>(B));
}

void FBeliefStorage::ApplyVisual(
	FBeliefState& Candidate, FBeliefTrackRecord& Record, const FBeliefEvidence& Evidence) const noexcept
{
	if (!IsVisual(Evidence.Kind) || Record.LatestVisualUs > Evidence.SampleUs)
	{
		return;
	}
	Record.LatestVisualUs = Evidence.SampleUs;
	Record.LatestVisualKey = Evidence.Key;
	Record.LatestVisual = Evidence.VisualSample;
	if (Evidence.AuthorizedIdentity != 0)
	{
		Record.Filtered.Identity = Evidence.AuthorizedIdentity;
	}
	if (IsStrongVisual(Evidence.Kind) && Candidate.NowUs - Evidence.SampleUs <= Settings.FreshVisionUs)
	{
		Record.StrongVisualUs = Evidence.SampleUs;
		Record.bHasFreshRecognition |= Evidence.AuthorizedIdentity != 0;
		SetState(Candidate, Record, EBeliefTrackState::Visible, EBeliefTransitionReason::FreshVision);
	}
}

void FBeliefStorage::AdvanceLifecycle(FBeliefState& Candidate) const noexcept
{
	NEXUS_BELIEFS_SCOPE(NexusBeliefs_AdvanceLifecycle);
	for (FBeliefTrackRecord& Record : Candidate.Slots)
	{
		if (Record.Filtered.Handle.Generation != 0)
		{
			AgeTrack(Candidate, Record);
		}
	}
}

void FBeliefStorage::AgeTrack(FBeliefState& Candidate, FBeliefTrackRecord& Record) const noexcept
{
	const FBeliefTimeUs AgeUs = Candidate.NowUs - Record.Filtered.LatestSampleUs;
	const FBeliefFilterSettings& Filter = Settings.Filter;
	constexpr EBeliefTransitionReason Aged = EBeliefTransitionReason::Aged;
	if (Record.Filtered.State == EBeliefTrackState::Visible
		&& (!Record.StrongVisualUs || Candidate.NowUs - *Record.StrongVisualUs > Settings.FreshVisionUs))
	{
		SetState(Candidate, Record, EBeliefTrackState::Recent, Aged);
	}
	if (Record.Filtered.State == EBeliefTrackState::Recent
		&& (AgeUs >= Filter.LostAfterUs || PredictPosition(Record, Candidate.NowUs).SigmaM >= Filter.LostSigmaM))
	{
		SetState(Candidate, Record, EBeliefTrackState::Lost, Aged);
	}
	if (Record.Filtered.State == EBeliefTrackState::Lost && AgeUs >= Filter.StaleAfterUs)
	{
		SetState(Candidate, Record, EBeliefTrackState::Stale, Aged);
	}
	if (Record.Filtered.State == EBeliefTrackState::Stale && AgeUs >= Filter.RetireAfterUs)
	{
		SetState(Candidate, Record, EBeliefTrackState::None, EBeliefTransitionReason::Retired);
		ReleaseParticles(Candidate, Record);
		Record = {};
	}
}

void FBeliefStorage::SetState(FBeliefState& Candidate, FBeliefTrackRecord& Record, const EBeliefTrackState State,
	const EBeliefTransitionReason Reason) noexcept
{
	FBeliefTrack& Track = Record.Filtered;
	if (Track.State != State)
	{
		Emit(Candidate, {Track.Handle, Track.State, State, Reason, Candidate.NowUs});
		Track.State = State;
		if (State == EBeliefTrackState::Visible || State == EBeliefTrackState::Lost)
		{
			Record.NavMissRevision = 0;
		}
		if (State == EBeliefTrackState::Visible)
		{
			Record.ReinjectionCount = 0;
		}
	}
}

void FBeliefStorage::MergeRecognized(FBeliefState& Candidate) const noexcept
{
	NEXUS_BELIEFS_SCOPE(NexusBeliefs_MergeRecognized);
	for (FBeliefTrackRecord& Record : Candidate.Slots)
	{
		if (Record.bHasFreshRecognition)
		{
			MergeRecognizedTrack(Candidate, Record);
		}
	}
}

void FBeliefStorage::MergeRecognizedTrack(FBeliefState& Candidate, FBeliefTrackRecord& Matched) const noexcept
{
	FBeliefTrackRecord* Survivor = &Matched;
	for (FBeliefTrackRecord& Other : Candidate.Slots)
	{
		if (PreferMergeSurvivor(Other, *Survivor) && CanMerge(Matched, Other, Candidate.NowUs))
		{
			Survivor = &Other;
		}
	}
	for (FBeliefTrackRecord& Other : Candidate.Slots)
	{
		if (!PreferMergeSurvivor(Other, *Survivor) && CanMerge(*Survivor, Other, Candidate.NowUs))
		{
			CombineRecognizedTracks(Candidate, *Survivor, Other);
		}
	}
}

bool FBeliefStorage::CanMerge(
	const FBeliefTrackRecord& A, const FBeliefTrackRecord& B, const FBeliefTimeUs NowUs) const noexcept
{
	if (&A == &B || B.Filtered.Identity == 0 || A.Filtered.Identity != B.Filtered.Identity)
	{
		return false;
	}
	if (A.LatestVisualUs == B.LatestVisualUs && A.LatestVisualKey.Stream == B.LatestVisualKey.Stream
		&& A.LatestVisualKey.Epoch == B.LatestVisualKey.Epoch
		&& (A.LatestVisual.Observation == 0 || A.LatestVisual.Observation != B.LatestVisual.Observation))
	{
		return false;
	}
	const double Limit = Settings.Filter.RecognizedMergeDistanceM;
	return DistanceSquared(PredictPosition(A, NowUs).MeanM, PredictPosition(B, NowUs).MeanM) <= Limit * Limit;
}

bool FBeliefStorage::PreferMergeSurvivor(const FBeliefTrackRecord& A, const FBeliefTrackRecord& B) noexcept
{
	if (A.Filtered.LatestSampleUs != B.Filtered.LatestSampleUs)
	{
		return A.Filtered.LatestSampleUs > B.Filtered.LatestSampleUs;
	}
	if (A.StrongVisualUs != B.StrongVisualUs)
	{
		return A.StrongVisualUs > B.StrongVisualUs;
	}
	return A.Filtered.Handle.Slot < B.Filtered.Handle.Slot;
}

void FBeliefStorage::CombineRecognizedTracks(
	FBeliefState& Candidate, FBeliefTrackRecord& Survivor, FBeliefTrackRecord& Other) const noexcept
{
	Survivor.Filtered.Provenance = Combine(Survivor.Filtered.Provenance, Other.Filtered.Provenance);
	if (Other.StrongVisualUs > Survivor.StrongVisualUs)
	{
		Survivor.StrongVisualUs = Other.StrongVisualUs;
		if (Candidate.NowUs - *Survivor.StrongVisualUs <= Settings.FreshVisionUs)
		{
			SetState(Candidate, Survivor, EBeliefTrackState::Visible, EBeliefTransitionReason::FreshVision);
		}
	}
	SetState(Candidate, Other, EBeliefTrackState::None, EBeliefTransitionReason::Merged);
	ReleaseParticles(Candidate, Other);
	Other = {};
}
}
