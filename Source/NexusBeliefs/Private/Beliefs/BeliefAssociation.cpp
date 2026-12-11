#include "BeliefStorage.h"

#include "BeliefTrace.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Nexus::Beliefs
{
EBeliefStatus FBeliefStorage::Associate(FBeliefState& Candidate, const FBeliefEvidence& Evidence) noexcept
{
	const FBeliefPosition Measurement = SeedPosition(Evidence);
	FBeliefTrackRecord* Best = nullptr;
	double BestScore = Settings.Filter.MinimumLogLikelihood;
	double SecondScore = -(std::numeric_limits<double>::infinity)();
	{
		NEXUS_BELIEFS_SCOPE(NexusBeliefs_Association);
		const FBeliefTimer Association(Candidate.bMeasuresTiming ? &Candidate.Timing.AssociationNs : nullptr);
		const bool bUseGrid = AssociationGrid.bIsEnabled && Evidence.Kind != EBeliefEvidenceKind::Hearing;
		const std::uint64_t Eligible = bUseGrid ? AssociationGrid.Bins[AssociationBin(Measurement.MeanM.X)] : 0;
		for (std::size_t Slot = 0; Slot < Candidate.Slots.size(); ++Slot)
		{
			FBeliefTrackRecord& Record = Candidate.Slots[Slot];
			if ((bUseGrid && (Eligible & (std::uint64_t{1} << Slot)) == 0) || Record.Filtered.Handle.Generation == 0)
			{
				continue;
			}
			++Candidate.Counters.AssociationCandidates;
			const double Value = Score(Candidate, Record, Evidence, Measurement);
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
	const bool bIsReacquisition = Best->Filtered.State == EBeliefTrackState::Lost && IsStrongVisual(Evidence.Kind)
							   && Evidence.SampleUs >= Best->FilterUs
							   && Candidate.NowUs - Evidence.SampleUs <= Settings.FreshVisionUs;
	{
		NEXUS_BELIEFS_SCOPE(NexusBeliefs_GaussianUpdate);
		const FBeliefTimer Gaussian(Candidate.bMeasuresTiming ? &Candidate.Timing.GaussianNs : nullptr);
		ApplyMeasurement(*Best, Evidence, Candidate.NowUs);
	}
	if (bIsReacquisition)
	{
		// Once the target is localized again, the old forward prediction no longer pulls the visible estimate.
		Best->Filtered.Position = Measurement;
	}
	ApplyVisual(Candidate, *Best, Evidence);
	ApplyParticleMeasurement(Candidate, *Best, Evidence);
	IndexAssociationTrack(*Best);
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

double FBeliefStorage::Score(FBeliefState& Candidate, const FBeliefTrackRecord& Record, const FBeliefEvidence& Evidence,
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
	double Likelihood = ParticleScore(Candidate, Record, Evidence, Measurement);
	if (DistanceSq <= Gate * Gate)
	{
		const double Variance = Prediction.SigmaM * Prediction.SigmaM + Measurement.SigmaM * Measurement.SigmaM;
		Likelihood = (std::max)(Likelihood, -0.5 * (DistanceSq / Variance + std::log1p(Variance)));
	}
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

double FBeliefStorage::ParticleScore(FBeliefState& Candidate, const FBeliefTrackRecord& Record,
	const FBeliefEvidence& Evidence, const FBeliefPosition& Measurement) const noexcept
{
	const double Ineligible = -(std::numeric_limits<double>::infinity)();
	const FBeliefParticleSettings& Limits = Settings.Particles;
	const std::optional<double> TravelM = ParticleTravelTolerance(Candidate, Record, Evidence);
	if (!TravelM || Limits.PerTrack > Limits.MaxParticleWork - Candidate.Counters.ParticleWork)
	{
		return Ineligible;
	}
	const double Gate = Settings.Filter.TravelSigmas * Measurement.SigmaM + *TravelM;
	double Mass = 0.0;
	const std::span<const FBeliefParticle> Particles = GetParticles(Candidate, Record);
	for (const FBeliefParticle& Particle : Particles)
	{
		if (DistanceSquared(Particle.Location.PositionM, Measurement.MeanM) <= Gate * Gate)
		{
			Mass += Particle.Weight * ParticleLikelihood(Particle, Evidence, Measurement, *TravelM);
		}
	}
	Candidate.Counters.ParticleWork += Particles.size();
	return Mass > 0.0 ? std::log(Mass) : Ineligible;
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
