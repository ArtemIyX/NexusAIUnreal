#include "BeliefStorage.h"

#include "Beliefs/BeliefNavigation.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace Nexus::Beliefs
{
bool FBeliefStorage::PredictParticles(
	FBeliefState& Candidate, FBeliefTrackRecord& Record, const IBeliefNavigation& Navigation) const noexcept
{
	const FBeliefParticleSettings& Limits = Settings.Particles;
	const FBeliefTimeUs Elapsed = Candidate.NowUs - Record.ParticleTimeUs;
	const FBeliefTimeUs Steps =
		(std::min)(Elapsed / Limits.IntervalUs, static_cast<FBeliefTimeUs>(Limits.MaxCatchupSteps));
	const std::span<FBeliefParticle> Particles = GetParticles(Candidate, Record);
	constexpr std::size_t MaxQueriesPerParticle = 2;
	for (FBeliefTimeUs Index = 0; Index < Steps; ++Index)
	{
		if (Particles.size() > Limits.MaxParticleWork - Candidate.Counters.ParticleWork
			|| Particles.size() * MaxQueriesPerParticle > Limits.MaxNavQueries - Candidate.Counters.NavQueries)
		{
			return true;
		}
		for (FBeliefParticle& Particle : Particles)
		{
			++Candidate.Counters.ParticleWork;
			if (!StepParticle(Candidate, Record, Particle, Navigation))
			{
				++Candidate.Counters.NavFallbacks;
				return false;
			}
		}
		Record.ParticleTimeUs += Limits.IntervalUs;
	}
	if (Steps != 0)
	{
		// Cap catch-up after a long pause without advancing a point farther than the simulated steps.
		Record.ParticleTimeUs = Candidate.NowUs - Elapsed % Limits.IntervalUs;
	}
	return true;
}

bool FBeliefStorage::StepParticle(FBeliefState& Candidate, FBeliefTrackRecord& Record, FBeliefParticle& Particle,
	const IBeliefNavigation& Navigation) const noexcept
{
	if (RandomUnit(Record) < Settings.Particles.StayProbability)
	{
		return true;
	}
	std::array<FBeliefNavLocation, MaxNavNeighbours> Adjacent{};
	++Candidate.Counters.NavQueries;
	std::span<const FBeliefNavLocation> Locations;
	if (!Navigation.TryGetOrderedNeighbours(Particle.Location, Locations)
		&& !ReadNeighbours(Navigation, Particle.Location, Adjacent, Locations))
	{
		return false;
	}
	if (Locations.empty())
	{
		return true;
	}
	if (Locations.size() > MaxNavNeighbours)
	{
		return false;
	}
	const FBeliefNavLocation Target = ChooseNeighbour(Record, Locations, RandomUnit(Record), Particle.Location);
	const double Distance = Settings.Filter.MaxSpeedMps * Seconds(Settings.Particles.IntervalUs);
	FBeliefNavLocation Stepped;
	++Candidate.Counters.NavQueries;
	const EBeliefNavigationStatus Status = Navigation.Step(Particle.Location, Target, Distance, Stepped);
	if (Status == EBeliefNavigationStatus::Blocked)
	{
		return true;
	}
	constexpr double StepToleranceM = 1.0e-6;
	if (Status != EBeliefNavigationStatus::Available || !IsNavLocationValid(Stepped)
		|| Stepped.Region != Particle.Location.Region
		|| (Stepped.Node != Particle.Location.Node && Stepped.Node != Target.Node)
		|| (Stepped.Destination != 0 && Stepped.Destination != Target.Node)
		|| DistanceSquared(Stepped.PositionM, Particle.Location.PositionM)
			   > (Distance + StepToleranceM) * (Distance + StepToleranceM))
	{
		return false;
	}
	Record.bAreParticleModesDirty = true;
	Record.bIsCoverageMembershipDirty |= Stepped.Node != Particle.Location.Node;
	Particle.Location = Stepped;
	return true;
}

bool FBeliefStorage::ReadNeighbours(const IBeliefNavigation& Navigation, const FBeliefNavLocation& From,
	const std::span<FBeliefNavLocation> Buffer, std::span<const FBeliefNavLocation>& Out) noexcept
{
	const FBeliefNavNeighbours Neighbours = Navigation.Neighbours(From, Buffer);
	if ((Neighbours.Status != EBeliefNavigationStatus::Available
			&& Neighbours.Status != EBeliefNavigationStatus::Blocked)
		|| Neighbours.Count > Buffer.size())
	{
		return false;
	}
	if (Neighbours.Status == EBeliefNavigationStatus::Blocked)
	{
		Out = {};
		return true;
	}
	const std::span<FBeliefNavLocation> Locations = Buffer.first(Neighbours.Count);
	for (const FBeliefNavLocation& Location : Locations)
	{
		if (!IsNavLocationValid(Location) || Location.Region != From.Region || Location.Destination != 0
			|| (From.Destination != 0 && Location.Node != From.Destination))
		{
			return false;
		}
	}
	std::sort(Locations.begin(), Locations.end(), LessNavNode);
	for (std::size_t Index = 1; Index < Locations.size(); ++Index)
	{
		if (Locations[Index - 1].Node == Locations[Index].Node)
		{
			return false;
		}
	}
	Out = Locations;
	return true;
}

FBeliefNavLocation FBeliefStorage::ChooseNeighbour(const FBeliefTrackRecord& Record,
	const std::span<const FBeliefNavLocation> Neighbours, const double Draw, const FBeliefNavLocation& From) noexcept
{
	constexpr double ContinueProbability = 0.7;
	constexpr double MinimumMovingSpeedMps = 0.05;
	const FBeliefVector& V = Record.Filtered.VelocityMps;
	const bool bIsMoving = std::hypot(V.X, V.Y, V.Z) >= MinimumMovingSpeedMps;
	if (!bIsMoving || Draw >= ContinueProbability)
	{
		const double Uniform = bIsMoving ? (Draw - ContinueProbability) / (1.0 - ContinueProbability) : Draw;
		const std::size_t Index = static_cast<std::size_t>(Uniform * static_cast<double>(Neighbours.size()));
		return Neighbours[(std::min)(Index, Neighbours.size() - 1)];
	}
	std::size_t Best = 0;
	double BestAlignment = -2.0 * MaxPositionM;
	for (std::size_t Index = 0; Index < Neighbours.size(); ++Index)
	{
		const FBeliefVector& To = Neighbours[Index].PositionM;
		const FBeliefVector& Start = From.PositionM;
		const FBeliefVector Delta{To.X - Start.X, To.Y - Start.Y, To.Z - Start.Z};
		const double Length = std::hypot(Delta.X, Delta.Y, Delta.Z);
		if (Length == 0.0)
		{
			continue;
		}
		const double Alignment = (Delta.X * V.X + Delta.Y * V.Y + Delta.Z * V.Z) / Length;
		if (Alignment > BestAlignment)
		{
			Best = Index;
			BestAlignment = Alignment;
		}
	}
	return Neighbours[Best];
}

bool FBeliefStorage::LessNavNode(const FBeliefNavLocation& A, const FBeliefNavLocation& B) noexcept
{
	return A.Node < B.Node;
}
}
