#include "BeliefStorage.h"

#include "BeliefTrace.h"

#include "Beliefs/BeliefNavigation.h"
#include "Beliefs/BeliefUpdate.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <tuple>

namespace Nexus::Beliefs
{
std::uint64_t FBeliefCoverageMembership::Bit(const std::uint64_t Key) noexcept
{
	constexpr std::uint64_t Multiplier = 0x9e3779b97f4a7c15ULL;
	constexpr int BucketBits = 6;
	return std::uint64_t{1} << (((Key ^ (Key >> 32)) * Multiplier) >> (64 - BucketBits));
}

std::uint64_t FBeliefCoverageMembership::PairKey(const std::uint64_t Node, const std::uint64_t Region) noexcept
{
	return Node ^ std::rotl(Region, 17);
}

void FBeliefCoverageMembership::Add(const std::uint64_t Node, const std::uint64_t Region) noexcept
{
	Bits |= Bit(Node) | Bit(~Region) | Bit(PairKey(Node, Region));
}

bool FBeliefCoverageMembership::MayContain(const std::uint64_t Node, const std::uint64_t Region) const noexcept
{
	return (Node == 0 || (Bits & Bit(Node)) != 0) && (Region == 0 || (Bits & Bit(~Region)) != 0)
		&& (Node == 0 || Region == 0 || (Bits & Bit(PairKey(Node, Region))) != 0);
}

bool FBeliefStorage::ValidateCoverageLimits(const FBeliefCoverageSettings& Limits) noexcept
{
	constexpr std::size_t MaxBatch = 4096;
	constexpr std::size_t MaxHistory = 65536;
	constexpr std::size_t MaxChecks = 1'048'576;
	constexpr std::size_t MaxResetBudget = 8;
	return Limits.MaxSamplesPerUpdate <= MaxBatch && Limits.MaxRetainedSamples <= MaxHistory
		&& (Limits.MaxSamplesPerUpdate == 0) == (Limits.MaxRetainedSamples == 0) && Limits.MaxParticleChecks > 0
		&& Limits.MaxParticleChecks <= MaxChecks && Limits.MaxReinjections <= MaxResetBudget
		&& Limits.CollapseThreshold > 0.0 && Limits.CollapseThreshold <= 1.0;
}

EBeliefStatus FBeliefStorage::StageCoverage(const FBeliefUpdate& Update) noexcept
{
	NEXUS_BELIEFS_SCOPE(NexusBeliefs_StageCoverage);
	if (Update.Coverage.size() > CoverageInput.capacity())
	{
		return EBeliefStatus::CapacityExceeded;
	}
	CoverageInput.clear();
	for (FBeliefCoverageSample Sample : Update.Coverage)
	{
		if (Sample.Kind == EBeliefCoverageKind::Unknown)
		{
			continue;
		}
		if (Sample.Audience != Audience || Sample.Key.Stream == 0 || Sample.Key.Epoch == 0
			|| Sample.NavigationRevision == 0 || Sample.SampleUs > Update.NowUs
			|| Sample.Kind > EBeliefCoverageKind::ConfirmedEmpty || !IsPositionValid(Sample.CentreM)
			|| !(Sample.RadiusM >= 0.0 && Sample.RadiusM <= MaxPositionM) || !std::isfinite(Sample.Strength))
		{
			return EBeliefStatus::InvalidEvidence;
		}
		Sample.CentreM = CanonicalizeZero(Sample.CentreM);
		Sample.Strength = std::clamp(Sample.Strength, 0.0, 1.0);
		CoverageInput.push_back(Sample);
	}
	if (!CoverageInput.empty())
	{
		std::sort(CoverageInput.begin(), CoverageInput.end(), LessCoverage);
		for (std::size_t Index = 1; Index < CoverageInput.size(); ++Index)
		{
			const FBeliefCoverageSample& Previous = CoverageInput[Index - 1];
			const FBeliefCoverageSample& Sample = CoverageInput[Index];
			if (Previous.Key == Sample.Key && Previous != Sample)
			{
				return EBeliefStatus::InvalidEvidence;
			}
		}
	}
	return EBeliefStatus::Ok;
}

bool FBeliefStorage::LessCoverage(const FBeliefCoverageSample& A, const FBeliefCoverageSample& B) noexcept
{
	return std::tie(A.Key, A.SampleUs) < std::tie(B.Key, B.SampleUs);
}

EBeliefStatus FBeliefStorage::ApplyCoverage(FBeliefState& Candidate, const IBeliefNavigation* Navigation) noexcept
{
	NEXUS_BELIEFS_SCOPE(NexusBeliefs_NegativeCoverage);
	const FBeliefTimer Coverage(Candidate.bMeasuresTiming ? &Candidate.Timing.CoverageNs : nullptr);
	PruneCoverage(Candidate);
	if (Navigation == nullptr || Candidate.NavigationRevision == 0)
	{
		return EBeliefStatus::Ok;
	}
	for (const FBeliefCoverageSample& Sample : CoverageInput)
	{
		if (Sample.Kind != EBeliefCoverageKind::ConfirmedEmpty)
		{
			continue;
		}
		const EBeliefStatus Status = AdmitCoverage(Candidate, Sample, *Navigation);
		if (Status != EBeliefStatus::Ok)
		{
			return Status;
		}
	}
	return EBeliefStatus::Ok;
}

void FBeliefStorage::PruneCoverage(FBeliefState& Candidate) const noexcept
{
	std::size_t Retained = 0;
	for (const FBeliefCoverageSample& Sample : Candidate.SeenCoverage)
	{
		if (Candidate.NowUs - Sample.SampleUs <= Settings.MaxLatenessUs)
		{
			Candidate.SeenCoverage[Retained++] = Sample;
		}
	}
	Candidate.SeenCoverage.resize(Retained);
}

EBeliefStatus FBeliefStorage::AdmitCoverage(
	FBeliefState& Candidate, const FBeliefCoverageSample& Sample, const IBeliefNavigation& Navigation) noexcept
{
	for (const FBeliefCoverageSample& Seen : Candidate.SeenCoverage)
	{
		if (Seen.Key == Sample.Key)
		{
			++Candidate.Counters.CoverageDuplicates;
			return Seen == Sample ? EBeliefStatus::Ok : EBeliefStatus::InvalidEvidence;
		}
	}
	// The runtime cannot apply an old observation to particles that have since moved.
	if (Sample.SampleUs != Candidate.NowUs || Sample.NavigationRevision != Candidate.NavigationRevision)
	{
		return EBeliefStatus::Ok;
	}
	if (Candidate.SeenCoverage.size() == Candidate.SeenCoverage.capacity())
	{
		return EBeliefStatus::CapacityExceeded;
	}
	for (FBeliefTrackRecord& Record : Candidate.Slots)
	{
		if (Record.ParticleBlock && Record.Filtered.State == EBeliefTrackState::Lost
			&& Record.Filtered.LatestSampleUs < Sample.SampleUs
			&& Sample.SampleUs - Record.ParticleTimeUs < Settings.Particles.IntervalUs
			&& !ApplyCoverageToTrack(Candidate, Record, Sample, Navigation))
		{
			return EBeliefStatus::CapacityExceeded;
		}
	}
	Candidate.SeenCoverage.push_back(Sample);
	++Candidate.Counters.CoverageApplied;
	return EBeliefStatus::Ok;
}

bool FBeliefStorage::ApplyCoverageToTrack(FBeliefState& Candidate, FBeliefTrackRecord& Record,
	const FBeliefCoverageSample& Sample, const IBeliefNavigation& Navigation) noexcept
{
	const std::span<FBeliefParticle> Particles = GetParticles(Candidate, Record);
	const FBeliefCoverageSettings& Limits = Settings.Coverage;
	if (Particles.size() > Limits.MaxParticleChecks - Candidate.Counters.CoverageChecks)
	{
		return false;
	}
	Candidate.Counters.CoverageChecks += Particles.size();
	if (Sample.Strength == 0.0)
	{
		return true;
	}
	if (Sample.NavNode != 0 || Sample.NavRegion != 0)
	{
		if (Record.bIsCoverageMembershipDirty)
		{
			Record.CoverageMembership = {};
			for (const FBeliefParticle& Particle : Particles)
			{
				Record.CoverageMembership.Add(Particle.Location.Node, Particle.Location.Region);
			}
			Record.bIsCoverageMembershipDirty = false;
		}
		if (!Record.CoverageMembership.MayContain(Sample.NavNode, Sample.NavRegion))
		{
			return true;
		}
	}
	double Remaining = 0.0;
	bool bIsDiscounted = false;
	for (FBeliefParticle& Particle : Particles)
	{
		if (Covers(Sample, Particle.Location) && Particle.Weight > 0.0)
		{
			Particle.Weight *= 1.0 - Sample.Strength;
			bIsDiscounted = true;
		}
		Remaining += Particle.Weight;
	}
	if (!bIsDiscounted)
	{
		return true;
	}
	Record.bAreParticleModesDirty = true;
	if (Remaining < Limits.CollapseThreshold)
	{
		ReinjectOrExhaust(Candidate, Record, Navigation);
		return true;
	}
	const FBeliefParticleSettings& ParticleLimits = Settings.Particles;
	Candidate.Counters.NormalizationVisits += 2 * Particles.size();
	const double Effective = Normalize(Particles);
	if (Effective < ParticleLimits.ResampleFraction * static_cast<double>(Particles.size())
		&& Particles.size() <= ParticleLimits.MaxParticleWork - Candidate.Counters.ParticleWork)
	{
		Resample(Particles, Record);
		Candidate.Counters.ParticleWork += Particles.size();
		++Candidate.Counters.ResampledTracks;
	}
	return true;
}

void FBeliefStorage::ReinjectOrExhaust(
	FBeliefState& Candidate, FBeliefTrackRecord& Record, const IBeliefNavigation& Navigation) const noexcept
{
	ReleaseParticles(Candidate, Record);
	if (Record.ReinjectionCount >= Settings.Coverage.MaxReinjections)
	{
		SetState(Candidate, Record, EBeliefTrackState::Stale, EBeliefTransitionReason::SearchExhausted);
		++Candidate.Counters.Exhaustions;
		return;
	}
	constexpr double SpreadScale = 1.5;
	++Record.ReinjectionCount;
	SeedParticles(Candidate, Record, Navigation, SpreadScale);
	if (Record.ParticleBlock)
	{
		++Candidate.Counters.Reinjections;
	}
	else
	{
		--Record.ReinjectionCount;
	}
}

bool FBeliefStorage::Covers(const FBeliefCoverageSample& Sample, const FBeliefNavLocation& Location) noexcept
{
	return (Sample.NavNode == 0 || Sample.NavNode == Location.Node)
		&& (Sample.NavRegion == 0 || Sample.NavRegion == Location.Region)
		&& DistanceSquared(Sample.CentreM, Location.PositionM) <= Sample.RadiusM * Sample.RadiusM;
}
}
