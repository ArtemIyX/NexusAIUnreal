#include "BeliefStorage.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Nexus::Beliefs
{
EBeliefStatus FBeliefStorage::Associate(FBeliefState& Candidate, const FBeliefEvidence& Evidence) const noexcept
{
	const FBeliefPosition Measurement = SeedPosition(Evidence);
	FBeliefTrackRecord* Best = nullptr;
	double BestScore = Settings.Filter.MinimumLogLikelihood;
	double SecondScore = -(std::numeric_limits<double>::infinity)();
	for (FBeliefTrackRecord& Record : Candidate.Slots)
	{
		if (Record.Filtered.Handle.Generation == 0)
		{
			continue;
		}
		++Candidate.Counters.AssociationCandidates;
		const double Value = Score(Record, Evidence, Measurement);
		if (Value > BestScore)
		{
			if (Best != nullptr)
			{
				SecondScore = BestScore;
			}
			BestScore = Value;
			Best = &Record;
		}
		else if (Value > Settings.Filter.MinimumLogLikelihood)
		{
			SecondScore = (std::max)(Value, SecondScore);
		}
	}
	if (Best == nullptr)
	{
		return AddTrack(Candidate, Evidence);
	}
	if (BestScore - SecondScore <= Settings.Filter.AmbiguityMargin)
	{
		++Candidate.Counters.AmbiguousRows;
		FBeliefEvidence Anonymous = Evidence;
		Anonymous.AuthorizedIdentity = 0;
		return AddTrack(Candidate, Anonymous);
	}

	++Candidate.Counters.AssociatedRows;
	ApplyMeasurement(*Best, Evidence, Candidate.NowUs);
	ApplyVisual(Candidate, *Best, Evidence);
	return EBeliefStatus::Ok;
}

void FBeliefStorage::ApplyRepeatedVisual(FBeliefState& Candidate, const FBeliefEvidence& Evidence) const noexcept
{
	++Candidate.Counters.DuplicateRows;
	for (FBeliefTrackRecord& Record : Candidate.Slots)
	{
		const FBeliefIdentityCue Identity = Record.Filtered.Identity;
		if (IsSameVisualSample(Record, Evidence)
			&& (Identity == 0 || Evidence.AuthorizedIdentity == 0 || Identity == Evidence.AuthorizedIdentity))
		{
			ApplyVisual(Candidate, Record, Evidence);
			return;
		}
	}
}

double FBeliefStorage::Score(const FBeliefTrackRecord& Record, const FBeliefEvidence& Evidence,
	const FBeliefPosition& Measurement) const noexcept
{
	const FBeliefTrack& Track = Record.Filtered;
	const double Ineligible = -(std::numeric_limits<double>::infinity)();
	const bool bIsSameIdentity = Evidence.AuthorizedIdentity != 0 && Track.Identity == Evidence.AuthorizedIdentity;
	if ((Track.Identity != 0 && Evidence.AuthorizedIdentity != 0 && !bIsSameIdentity)
		|| (Track.State == EBeliefTrackState::Stale && !IsStrongVisual(Evidence.Kind)))
	{
		return Ineligible;
	}

	const bool bIsSameRoute = IsSameVisualRoute(Record, Evidence);
	if (IsVisual(Evidence.Kind) && Record.LatestVisualUs == Evidence.SampleUs && !bIsSameRoute
		&& Record.LatestVisualKey.Stream == Evidence.Key.Stream && Record.LatestVisualKey.Epoch == Evidence.Key.Epoch)
	{
		return Ineligible;
	}
	const FBeliefTimeUs CompareUs = (std::max)(Record.FilterUs, Evidence.SampleUs);
	const FBeliefPosition Prediction = PredictPosition(Record, CompareUs);
	const double TravelSeconds = Seconds(CompareUs - (std::min)(Record.FilterUs, Evidence.SampleUs));
	const double DistanceSq = DistanceSquared(Prediction.MeanM, Measurement.MeanM);
	const double Gate = Settings.Filter.MaxSpeedMps * TravelSeconds
					  + Settings.Filter.TravelSigmas * (Track.Position.SigmaM + Measurement.SigmaM);
	if (DistanceSq > Gate * Gate)
	{
		return Ineligible;
	}

	const double Variance = Prediction.SigmaM * Prediction.SigmaM + Measurement.SigmaM * Measurement.SigmaM;
	double Likelihood = -0.5 * (DistanceSq / Variance + std::log1p(Variance));
	if (bIsSameIdentity)
	{
		Likelihood += Settings.Filter.IdentityBonus;
	}
	if (Evidence.Descriptor != 0 && Track.Descriptor == Evidence.Descriptor)
	{
		Likelihood += Settings.Filter.DescriptorBonus;
	}
	if (bIsSameRoute)
	{
		Likelihood += Settings.Filter.VisualContinuityBonus;
	}
	return Likelihood;
}

bool FBeliefStorage::IsSameVisualRoute(const FBeliefTrackRecord& Record, const FBeliefEvidence& Evidence) noexcept
{
	return Evidence.VisualSample.Observation != 0
		&& Record.LatestVisual.Observation == Evidence.VisualSample.Observation
		&& Record.LatestVisualKey.Stream == Evidence.Key.Stream && Record.LatestVisualKey.Epoch == Evidence.Key.Epoch;
}

bool FBeliefStorage::IsSameVisualSample(const FBeliefTrackRecord& Record, const FBeliefEvidence& Evidence) noexcept
{
	return IsSameVisualRoute(Record, Evidence) && Record.LatestVisual.RaySequence == Evidence.VisualSample.RaySequence
		&& Record.LatestVisualUs == Evidence.SampleUs;
}
}
