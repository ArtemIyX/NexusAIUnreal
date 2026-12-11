#include "BeliefStorage.h"

#include "BeliefTrace.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace Nexus::Beliefs
{
void FBeliefStorage::PublishModes(FBeliefState& Candidate) const noexcept
{
	NEXUS_BELIEFS_SCOPE(NexusBeliefs_ModeReduction);
	const FBeliefTimer Modes(Candidate.bMeasuresTiming ? &Candidate.Timing.ModeNs : nullptr);
	for (FBeliefTrackRecord& Record : Candidate.Slots)
	{
		Record.ModeCount = 0;
		if (Record.Filtered.State != EBeliefTrackState::Lost)
		{
			continue;
		}
		const std::size_t Offset = Record.Filtered.Handle.Slot * FBeliefState::MaxModes;
		const std::span<FBeliefMode> Out(Candidate.Modes.data() + Offset, FBeliefState::MaxModes);
		const std::span<const FBeliefParticle> Particles = GetParticles(Candidate, Record);
		if (Particles.empty())
		{
			const FBeliefPosition Prior = PredictPosition(Record, Candidate.NowUs);
			Out.front() = {Prior.MeanM, Prior.SigmaM, 1.0};
			Record.ModeCount = 1;
			continue;
		}
		GroupModes(Particles, Out, Record);
		Candidate.Counters.ModeGroupingVisits += Particles.size();
		++Candidate.Counters.ParticleTracks;
	}
}

void FBeliefStorage::GroupModes(const std::span<const FBeliefParticle> Particles, const std::span<FBeliefMode> Out,
	FBeliefTrackRecord& Record) const noexcept
{
	std::array<FBeliefMode, MaxParticlesPerTrack> Groups{};
	std::size_t Used = 0;
	for (const FBeliefParticle& Particle : Particles)
	{
		if (Particle.Weight <= 0.0)
		{
			continue;
		}
		std::size_t Index = 0;
		while (Index < Used
			   && (Groups[Index].Node != Particle.Location.Node || Groups[Index].Region != Particle.Location.Region))
		{
			++Index;
		}
		FBeliefMode& Group = Groups[Index];
		if (Index == Used)
		{
			Group = {Particle.Location.PositionM, 0.0, 0.0, Particle.Location.Node, Particle.Location.Region};
			++Used;
		}
		Group.SigmaM += Particle.Weight * DistanceSquared(Group.PositionM, Particle.Location.PositionM);
		Group.Weight += Particle.Weight;
	}
	std::sort(Groups.begin(), Groups.begin() + Used, GreaterModeWeight);
	for (std::size_t Pass = 0; Pass < 2; ++Pass)
	{
		for (std::size_t Index = 0; Index < Used && Record.ModeCount < Out.size(); ++Index)
		{
			const FBeliefMode& Group = Groups[Index];
			if (HasRepresentedGroup(Out.first(Record.ModeCount), Group, Pass == 0))
			{
				continue;
			}
			Out[Record.ModeCount] = Group;
			Out[Record.ModeCount].SigmaM = std::sqrt(Group.SigmaM / Group.Weight);
			++Record.ModeCount;
		}
	}
	std::sort(Out.begin(), Out.begin() + Record.ModeCount, GreaterModeWeight);
}

bool FBeliefStorage::HasRepresentedGroup(
	const std::span<const FBeliefMode> Selected, const FBeliefMode& Group, const bool bByRegion) noexcept
{
	for (const FBeliefMode& Existing : Selected)
	{
		if (Existing.Region == Group.Region && (bByRegion || Existing.Node == Group.Node))
		{
			return true;
		}
	}
	return false;
}

bool FBeliefStorage::GreaterModeWeight(const FBeliefMode& A, const FBeliefMode& B) noexcept
{
	if (A.Weight != B.Weight)
	{
		return A.Weight > B.Weight;
	}
	return A.Region == B.Region ? A.Node < B.Node : A.Region < B.Region;
}
}
