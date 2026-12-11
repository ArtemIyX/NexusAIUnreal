#include "BeliefStorage.h"

#include "BeliefTrace.h"

#include "Beliefs/BeliefNavigation.h"
#include "Beliefs/BeliefUpdate.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <tuple>

namespace Nexus::Beliefs
{
EBeliefStatus FBeliefStorage::Update(const FBeliefUpdate& Update) noexcept
{
	NEXUS_BELIEFS_SCOPE(NexusBeliefs_Update);
	std::uint64_t WholeNs = 0;
	FBeliefTimer Whole(Update.Timing != nullptr ? &WholeNs : nullptr);
	const FBeliefState& Current = GetActive();
	if (Current.bHasUpdated && Update.NowUs < Current.NowUs)
	{
		return EBeliefStatus::ClockRewind;
	}
	const EBeliefStatus StageStatus = StageEvidence(Update);
	if (StageStatus != EBeliefStatus::Ok)
	{
		return StageStatus;
	}
	const EBeliefStatus CoverageStatus = StageCoverage(Update);
	if (CoverageStatus != EBeliefStatus::Ok)
	{
		return CoverageStatus;
	}
	const std::size_t CandidateIndex = 1 - Active;
	FBeliefState& Candidate = States[CandidateIndex];
	if (!Candidate.Stage(Current))
	{
		return EBeliefStatus::CapacityExceeded;
	}

	Candidate.bMeasuresTiming = Update.Timing != nullptr;
	Candidate.Timing = {};
	Candidate.NowUs = Update.NowUs;
	Candidate.bHasUpdated = true;
	Candidate.Counters.EvidenceRows = Input.size();
	PruneSeen(Candidate);
	AdvanceLifecycle(Candidate);
	BeginParticles(Candidate, Update.Navigation);
	for (const FBeliefEvidence& Evidence : Input)
	{
		const EBeliefStatus Status = Admit(Candidate, Evidence);
		if (Status != EBeliefStatus::Ok)
		{
			return Status;
		}
	}
	MergeRecognized(Candidate);
	AdvanceLifecycle(Candidate);
	FinishParticles(Candidate, Update.Navigation);
	const EBeliefStatus AppliedCoverage = ApplyCoverage(Candidate, Update.Navigation);
	if (AppliedCoverage != EBeliefStatus::Ok)
	{
		return AppliedCoverage;
	}
	PublishReappearance(Candidate, Update.Navigation);
	if (Candidate.NavigationRevision != 0
		&& (Update.Navigation == nullptr || Candidate.NavigationRevision != Update.Navigation->Revision()))
	{
		return EBeliefStatus::InvalidEvidence;
	}
	PublishModes(Candidate);
	PublishTracks(Candidate);
	Active = CandidateIndex;
	Whole.Stop();
	if (Update.Timing != nullptr)
	{
		Candidate.Timing.UpdateNs = WholeNs;
		*Update.Timing = Candidate.Timing;
	}
	return EBeliefStatus::Ok;
}

EBeliefStatus FBeliefStorage::StageEvidence(const FBeliefUpdate& Update) noexcept
{
	NEXUS_BELIEFS_SCOPE(NexusBeliefs_StageEvidence);
	if (Update.Evidence.size() > Input.capacity())
	{
		return EBeliefStatus::CapacityExceeded;
	}
	Input.clear();
	for (const FBeliefEvidence& Evidence : Update.Evidence)
	{
		if (!ValidateEvidence(Evidence, Update.NowUs))
		{
			return EBeliefStatus::InvalidEvidence;
		}
		Input.push_back(Evidence);
		CanonicalizeCoordinates(Input.back());
	}
	std::sort(Input.begin(), Input.end(), LessEvidence);
	return EBeliefStatus::Ok;
}

bool FBeliefStorage::ValidateEvidence(const FBeliefEvidence& Evidence, const FBeliefTimeUs NowUs) const noexcept
{
	if (Evidence.Audience != Audience || Evidence.Key.Stream == 0 || Evidence.Key.Epoch == 0
		|| Evidence.SampleUs > Evidence.DeliveryUs || Evidence.DeliveryUs > NowUs
		|| !(Evidence.Confidence > 0.0 && Evidence.Confidence <= 1.0)
		|| (Evidence.AuthorizedIdentity != 0 && Evidence.Kind != EBeliefEvidenceKind::Recognized)
		|| (Evidence.VisualSample.Observation == 0) != (Evidence.VisualSample.RaySequence == 0)
		|| (Evidence.VisualSample.Observation != 0 && !IsVisual(Evidence.Kind)))
	{
		return false;
	}
	switch (Evidence.Kind)
	{
		case EBeliefEvidenceKind::Glimpse:
		case EBeliefEvidenceKind::Noticed:
		case EBeliefEvidenceKind::Identified:
		case EBeliefEvidenceKind::Recognized:
		case EBeliefEvidenceKind::Report:
		{
			const FBeliefPosition* const Position = std::get_if<FBeliefPosition>(&Evidence.Estimate);
			return Position != nullptr && IsPositionValid(Position->MeanM) && Position->SigmaM >= MinSigmaM
				&& Position->SigmaM <= MaxSigmaM;
		}
		case EBeliefEvidenceKind::Hearing:
		{
			const FBeliefWedge* const Wedge = std::get_if<FBeliefWedge>(&Evidence.Estimate);
			return Wedge != nullptr && IsWedgeValid(*Wedge);
		}
	}
	return false;
}

void FBeliefStorage::CanonicalizeCoordinates(FBeliefEvidence& Evidence) noexcept
{
	FBeliefPosition* const Position = std::get_if<FBeliefPosition>(&Evidence.Estimate);
	if (Position != nullptr)
	{
		Position->MeanM = CanonicalizeZero(Position->MeanM);
		return;
	}
	FBeliefWedge* const Wedge = std::get_if<FBeliefWedge>(&Evidence.Estimate);
	if (Wedge != nullptr)
	{
		Wedge->OriginM = CanonicalizeZero(Wedge->OriginM);
		Wedge->Direction = CanonicalizeZero(Wedge->Direction);
	}
}

FBeliefVector FBeliefStorage::CanonicalizeZero(const FBeliefVector& Position) noexcept
{
	return {Position.X == 0.0 ? 0.0 : Position.X, Position.Y == 0.0 ? 0.0 : Position.Y,
		Position.Z == 0.0 ? 0.0 : Position.Z};
}

bool FBeliefStorage::IsPositionValid(const FBeliefVector& Position) noexcept
{
	return std::abs(Position.X) <= MaxPositionM && std::abs(Position.Y) <= MaxPositionM
		&& std::abs(Position.Z) <= MaxPositionM;
}

bool FBeliefStorage::IsWedgeValid(const FBeliefWedge& Wedge) noexcept
{
	constexpr double DirectionTolerance = 1.0e-6;
	const FBeliefVector& Direction = Wedge.Direction;
	const double LengthSquared = Direction.X * Direction.X + Direction.Y * Direction.Y + Direction.Z * Direction.Z;
	return IsPositionValid(Wedge.OriginM) && std::abs(LengthSquared - 1.0) <= DirectionTolerance
		&& Wedge.AngularSigmaRad > 0.0 && Wedge.AngularSigmaRad <= std::numbers::pi_v<double> && Wedge.MinRangeM > 0.0
		&& Wedge.MinRangeM < Wedge.MaxRangeM && Wedge.MaxRangeM <= MaxPositionM;
}

bool FBeliefStorage::LessEvidence(const FBeliefEvidence& A, const FBeliefEvidence& B) noexcept
{
	return std::tie(A.SampleUs, A.Key, A.DeliveryUs) < std::tie(B.SampleUs, B.Key, B.DeliveryUs);
}

bool FBeliefStorage::IsSameSample(const FBeliefEvidence& A, const FBeliefEvidence& B) noexcept
{
	return A.SampleUs == B.SampleUs && A.Kind == B.Kind && A.Estimate == B.Estimate && A.Confidence == B.Confidence
		&& A.AuthorizedIdentity == B.AuthorizedIdentity && A.Descriptor == B.Descriptor
		&& A.VisualSample == B.VisualSample;
}

void FBeliefStorage::PruneSeen(FBeliefState& Candidate) const noexcept
{
	NEXUS_BELIEFS_SCOPE(NexusBeliefs_PruneEvidenceHistory);
	std::size_t Retained = 0;
	for (const FBeliefEvidence& Row : Candidate.Seen)
	{
		if (Candidate.NowUs - Row.SampleUs <= Settings.MaxLatenessUs)
		{
			Candidate.Seen[Retained++] = Row;
		}
	}
	Candidate.Seen.resize(Retained);
}

EBeliefStatus FBeliefStorage::Admit(FBeliefState& Candidate, const FBeliefEvidence& Evidence) noexcept
{
	NEXUS_BELIEFS_SCOPE(NexusBeliefs_AdmitEvidence);
	if (Candidate.NowUs - Evidence.SampleUs > Settings.MaxLatenessUs
		|| (bHasSampleFloor && Evidence.SampleUs <= SampleFloorUs))
	{
		++Candidate.Counters.ExpiredRows;
		return EBeliefStatus::Ok;
	}
	bool bIsRepeatedVisual = false;
	for (const FBeliefEvidence& Seen : Candidate.Seen)
	{
		if (Seen.Key == Evidence.Key)
		{
			++Candidate.Counters.DuplicateRows;
			return IsSameSample(Seen, Evidence) ? EBeliefStatus::Ok : EBeliefStatus::InvalidEvidence;
		}
		if (Evidence.VisualSample.Observation != 0 && Seen.VisualSample == Evidence.VisualSample
			&& Seen.Key.Stream == Evidence.Key.Stream && Seen.Key.Epoch == Evidence.Key.Epoch)
		{
			const FBeliefPosition* const Prior = std::get_if<FBeliefPosition>(&Seen.Estimate);
			const FBeliefPosition* const Next = std::get_if<FBeliefPosition>(&Evidence.Estimate);
			if (Seen.SampleUs != Evidence.SampleUs || Prior == nullptr || Next == nullptr
				|| Prior->MeanM != Next->MeanM)
			{
				return EBeliefStatus::InvalidEvidence;
			}
			bIsRepeatedVisual = true;
		}
	}
	if (Candidate.Seen.size() == Candidate.Seen.capacity())
	{
		return EBeliefStatus::CapacityExceeded;
	}
	if (bIsRepeatedVisual)
	{
		ApplyRepeatedVisual(Candidate, Evidence);
	}
	else
	{
		const EBeliefStatus Status = Associate(Candidate, Evidence);
		if (Status != EBeliefStatus::Ok)
		{
			return Status;
		}
	}
	Candidate.Seen.push_back(Evidence);
	Candidate.Counters.DedupHighWater = (std::max)(Candidate.Counters.DedupHighWater, Candidate.Seen.size());
	return EBeliefStatus::Ok;
}
}
