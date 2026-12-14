#include "BeliefStorage.h"

#include <algorithm>
#include <cmath>

namespace Nexus::Beliefs
{
void FBeliefStorage::ApplyParticleMeasurement(
	FBeliefState& Candidate, FBeliefTrackRecord& Record, const FBeliefEvidence& Evidence) noexcept
{
	const std::optional<double> TravelM = ParticleTravelTolerance(Candidate, Record, Evidence);
	if (Record.Filtered.State != EBeliefTrackState::Lost || !TravelM)
	{
		return;
	}
	const std::span<FBeliefParticle> Particles = GetParticles(Candidate, Record);
	const FBeliefParticleSettings& Limits = Settings.Particles;
	if (Particles.size() > Limits.MaxParticleWork - Candidate.Counters.ParticleWork)
	{
		return;
	}

	const FBeliefPosition Estimate = SeedPosition(Evidence);
	const double Weight = WeightEvidence(Evidence, Candidate.NowUs);
	for (FBeliefParticle& Particle : Particles)
	{
		Particle.Weight *= 1.0 - Weight + Weight * ParticleLikelihood(Particle, Evidence, Estimate, *TravelM);
	}
	Record.bAreParticleModesDirty = true;
	Candidate.Counters.ParticleWork += Particles.size();
	Candidate.Counters.NormalizationVisits += 2 * Particles.size();
	const double Effective = Normalize(Particles);
	if (Effective <= 0.0)
	{
		ReleaseParticles(Candidate, Record);
		return;
	}
	if (Effective < Limits.ResampleFraction * static_cast<double>(Particles.size())
		&& Particles.size() <= Limits.MaxParticleWork - Candidate.Counters.ParticleWork)
	{
		Resample(Particles, Record);
		Candidate.Counters.ParticleWork += Particles.size();
		++Candidate.Counters.ResampledTracks;
	}
}

std::optional<double> FBeliefStorage::ParticleTravelTolerance(
	const FBeliefState& Candidate, const FBeliefTrackRecord& Record, const FBeliefEvidence& Evidence) const noexcept
{
	const FBeliefTimeUs Limit = (std::min)(Settings.Particles.IntervalUs, Settings.MaxLatenessUs);
	if (!Record.ParticleBlock || Candidate.NowUs - Record.ParticleTimeUs > Limit)
	{
		return {};
	}
	const FBeliefTimeUs Earlier = (std::min)(Evidence.SampleUs, Record.ParticleTimeUs);
	const FBeliefTimeUs Later = (std::max)(Evidence.SampleUs, Record.ParticleTimeUs);
	if (Later - Earlier > Limit)
	{
		return {};
	}
	return Settings.Filter.MaxSpeedMps * Seconds(Later - Earlier);
}

double FBeliefStorage::ParticleLikelihood(const FBeliefParticle& Particle, const FBeliefEvidence& Evidence,
	const FBeliefPosition& Estimate, const double TravelM) noexcept
{
	const FBeliefWedge* Wedge = std::get_if<FBeliefWedge>(&Evidence.Estimate);
	if (Wedge != nullptr)
	{
		return WedgeLikelihood(*Wedge, Particle.Location.PositionM, TravelM);
	}
	const double Variance = Estimate.SigmaM * Estimate.SigmaM + TravelM * TravelM;
	return std::exp(-0.5 * DistanceSquared(Particle.Location.PositionM, Estimate.MeanM) / Variance);
}

double FBeliefStorage::WedgeLikelihood(
	const FBeliefWedge& Wedge, const FBeliefVector& PositionM, const double TravelM) noexcept
{
	const FBeliefVector Delta{
		PositionM.X - Wedge.OriginM.X, PositionM.Y - Wedge.OriginM.Y, PositionM.Z - Wedge.OriginM.Z};
	const double Distance = std::hypot(Delta.X, Delta.Y, Delta.Z);
	if (Distance == 0.0)
	{
		return 0.0;
	}
	const FBeliefVector& D = Wedge.Direction;
	const double Cosine = (Delta.X * D.X + Delta.Y * D.Y + Delta.Z * D.Z) / Distance;
	constexpr double MinLogSigma = 0.01;
	const double LogMin = std::log(Wedge.MinRangeM);
	const double LogMax = std::log(Wedge.MaxRangeM);
	const double TravelRatio = TravelM / (std::max)(MinSigmaM, Distance);
	const double LogSigma = (std::max)(MinLogSigma, 0.5 * (LogMax - LogMin)) + std::log1p(TravelRatio);
	const double RangeError = (std::log(Distance) - 0.5 * (LogMin + LogMax)) / LogSigma;
	const double AngleSigma = Wedge.AngularSigmaRad + std::atan(TravelRatio);
	const double AngleError = std::acos(std::clamp(Cosine, -1.0, 1.0)) / AngleSigma;
	return std::exp(-0.5 * (AngleError * AngleError + RangeError * RangeError));
}

double FBeliefStorage::Normalize(const std::span<FBeliefParticle> Particles) noexcept
{
	double Total = 0.0;
	for (const FBeliefParticle& Particle : Particles)
	{
		Total += Particle.Weight;
	}
	constexpr double MinPositiveMass = 1.0e-12;
	if (!(Total > MinPositiveMass) || !std::isfinite(Total))
	{
		return 0.0;
	}
	double SumSquares = 0.0;
	for (FBeliefParticle& Particle : Particles)
	{
		Particle.Weight /= Total;
		SumSquares += Particle.Weight * Particle.Weight;
	}
	return 1.0 / SumSquares;
}

void FBeliefStorage::Resample(const std::span<FBeliefParticle> Particles, FBeliefTrackRecord& Record) noexcept
{
	const double Share = 1.0 / static_cast<double>(Particles.size());
	const double Offset = RandomUnit(Record) * Share;
	std::size_t Index = 0;
	double Cumulative = Particles.front().Weight;
	for (std::size_t Sample = 0; Sample < Particles.size(); ++Sample)
	{
		const double Target = Offset + static_cast<double>(Sample) * Share;
		while (Index + 1 < Particles.size() && Target >= Cumulative)
		{
			Cumulative += Particles[++Index].Weight;
		}
		ResampleScratch[Sample] = {Particles[Index].Location, Share};
	}
	std::copy_n(ResampleScratch.begin(), Particles.size(), Particles.begin());
}
}
