#include "BeliefStorage.h"

#include "BeliefTrace.h"

#include "Beliefs/BeliefNavigation.h"

#include <array>

namespace Nexus::Beliefs
{
void FBeliefStorage::PublishReappearance(
	FBeliefState& Candidate, const IBeliefNavigation* const Navigation) const noexcept
{
	NEXUS_BELIEFS_SCOPE(NexusBeliefs_Reappearance);
	const FBeliefTimer Coverage(Candidate.bMeasuresTiming ? &Candidate.Timing.CoverageNs : nullptr);
	Candidate.bPublishesReappearance =
		Navigation != nullptr && Candidate.NavigationRevision != 0 && HasEligibleCoverageView(Candidate);
	if (!Candidate.bPublishesReappearance)
	{
		return;
	}
	for (FBeliefTrackRecord& Record : Candidate.Slots)
	{
		Record.ReappearanceCount = 0;
		if (Record.ParticleBlock && Record.Filtered.State == EBeliefTrackState::Lost
			&& Candidate.NowUs - Record.ParticleTimeUs < Settings.Particles.IntervalUs)
		{
			CollectReappearance(Candidate, Record, *Navigation);
		}
	}
}

bool FBeliefStorage::HasEligibleCoverageView(const FBeliefState& Candidate) const noexcept
{
	FBeliefEvidenceKey View{};
	bool bHasOccluded = false;
	bool bHasObserved = false;
	for (const FBeliefCoverageSample& Sample : CoverageInput)
	{
		if (!IsCurrentCoverage(Candidate, Sample))
		{
			continue;
		}
		if (Sample.Key.Stream != View.Stream || Sample.Key.Epoch != View.Epoch)
		{
			View = Sample.Key;
			bHasOccluded = false;
			bHasObserved = false;
		}
		bHasOccluded |= Sample.Kind == EBeliefCoverageKind::Occluded;
		bHasObserved |=
			Sample.Strength > 0.0
			&& (Sample.Kind == EBeliefCoverageKind::Observed || Sample.Kind == EBeliefCoverageKind::ConfirmedEmpty);
		if (bHasOccluded && bHasObserved)
		{
			return true;
		}
	}
	return false;
}

void FBeliefStorage::CollectReappearance(
	FBeliefState& Candidate, FBeliefTrackRecord& Record, const IBeliefNavigation& Navigation) const noexcept
{
	const std::size_t Offset = Record.Filtered.Handle.Slot * FBeliefState::MaxModes;
	const std::span<FBeliefReappearance> Out(Candidate.Reappearance.data() + Offset, FBeliefState::MaxModes);
	for (const FBeliefParticle& Particle : GetParticles(Candidate, Record))
	{
		const FBeliefNavLocation& From = Particle.Location;
		if (From.Destination == 0 || Particle.Weight <= 0.0)
		{
			continue;
		}
		FBeliefNavLocation Exit;
		if (FindExit(Candidate, Navigation, From, Exit) && HasBoundary(Candidate, From, Exit))
		{
			AddReappearance(Out, Record, Exit, Particle.Weight);
		}
	}
}

bool FBeliefStorage::HasBoundary(
	FBeliefState& Candidate, const FBeliefNavLocation& From, const FBeliefNavLocation& Exit) const noexcept
{
	for (const FBeliefCoverageSample& Sample : CoverageInput)
	{
		if (Candidate.Counters.CoverageChecks == Settings.Coverage.MaxParticleChecks)
		{
			return false;
		}
		++Candidate.Counters.CoverageChecks;
		if (Sample.Kind == EBeliefCoverageKind::Occluded && IsCurrentCoverage(Candidate, Sample) && Covers(Sample, From)
			&& SupportsBoundary(Candidate, Sample, From, Exit))
		{
			return true;
		}
	}
	return false;
}

bool FBeliefStorage::SupportsBoundary(FBeliefState& Candidate, const FBeliefCoverageSample& Origin,
	const FBeliefNavLocation& From, const FBeliefNavLocation& Exit) const noexcept
{
	bool bHasObservedExit = false;
	for (const FBeliefCoverageSample& Sample : CoverageInput)
	{
		if (Candidate.Counters.CoverageChecks == Settings.Coverage.MaxParticleChecks)
		{
			return false;
		}
		++Candidate.Counters.CoverageChecks;
		if (Sample.Key.Stream != Origin.Key.Stream || Sample.Key.Epoch != Origin.Key.Epoch
			|| !IsCurrentCoverage(Candidate, Sample))
		{
			continue;
		}
		const bool bIsObserved =
			Sample.Strength > 0.0
			&& (Sample.Kind == EBeliefCoverageKind::Observed || Sample.Kind == EBeliefCoverageKind::ConfirmedEmpty);
		const bool bCoversExit = Covers(Sample, Exit);
		if ((bIsObserved && Covers(Sample, From)) || (Sample.Kind == EBeliefCoverageKind::Occluded && bCoversExit))
		{
			return false;
		}
		bHasObservedExit |= bIsObserved && bCoversExit;
	}
	return bHasObservedExit;
}

bool FBeliefStorage::IsCurrentCoverage(const FBeliefState& Candidate, const FBeliefCoverageSample& Sample) noexcept
{
	return Sample.SampleUs == Candidate.NowUs && Sample.NavigationRevision == Candidate.NavigationRevision;
}

bool FBeliefStorage::FindExit(FBeliefState& Candidate, const IBeliefNavigation& Navigation,
	const FBeliefNavLocation& From, FBeliefNavLocation& Exit) const noexcept
{
	constexpr std::size_t ExitQueries = 2;
	if (Settings.Particles.MaxNavQueries - Candidate.Counters.NavQueries < ExitQueries)
	{
		return false;
	}
	++Candidate.Counters.NavQueries;
	std::array<FBeliefNavLocation, MaxNavNeighbours> Adjacent{};
	const FBeliefNavNeighbours Neighbours = Navigation.Neighbours(From, Adjacent);
	if (Neighbours.Status != EBeliefNavigationStatus::Available || Neighbours.Count > Adjacent.size())
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Neighbours.Count; ++Index)
	{
		const FBeliefNavLocation& Point = Adjacent[Index];
		if (Point.Node == From.Destination && Point.Region == From.Region && Point.Destination == 0
			&& IsNavLocationValid(Point))
		{
			++Candidate.Counters.NavQueries;
			const double MaxDistanceM = Settings.Filter.MaxSpeedMps * Seconds(Settings.Particles.IntervalUs);
			constexpr double StepToleranceM = 1.0e-6;
			return Navigation.Step(From, Point, MaxDistanceM, Exit) == EBeliefNavigationStatus::Available
				&& IsNavLocationValid(Exit) && Exit.Region == From.Region && Exit.Node == Point.Node
				&& Exit.Destination == 0
				&& DistanceSquared(From.PositionM, Exit.PositionM)
					   <= (MaxDistanceM + StepToleranceM) * (MaxDistanceM + StepToleranceM);
		}
	}
	return false;
}

void FBeliefStorage::AddReappearance(const std::span<FBeliefReappearance> Out, FBeliefTrackRecord& Record,
	const FBeliefNavLocation& Exit, const double Weight) noexcept
{
	for (std::size_t Index = 0; Index < Record.ReappearanceCount; ++Index)
	{
		if (Out[Index].Node == Exit.Node)
		{
			Out[Index].Weight += Weight;
			return;
		}
	}
	if (Record.ReappearanceCount < Out.size())
	{
		Out[Record.ReappearanceCount++] = {Exit.PositionM, Weight, Exit.Node};
	}
}
}
