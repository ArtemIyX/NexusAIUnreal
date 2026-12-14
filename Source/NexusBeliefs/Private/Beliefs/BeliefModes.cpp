#include "BeliefStorage.h"

#include "BeliefTrace.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace Nexus::Beliefs
{
void FBeliefStorage::PublishModes(FBeliefState& Candidate, const FBeliefState& Previous) const noexcept
{
	NEXUS_BELIEFS_SCOPE(NexusBeliefs_ModeReduction);
	const FBeliefTimer Modes(Candidate.bMeasuresTiming ? &Candidate.Timing.ModeNs : nullptr);
	for (const FBeliefTrack& Track : Candidate.Published)
	{
		FBeliefTrackRecord& Record = Candidate.Slots[Track.Handle.Slot];
		if (Track.State != EBeliefTrackState::Lost)
		{
			Record.ModeCount = 0;
			continue;
		}
		const std::size_t Offset = Record.Filtered.Handle.Slot * FBeliefState::MaxModes;
		const std::span<FBeliefMode> Out(Candidate.Modes.data() + Offset, FBeliefState::MaxModes);
		const std::span<const FBeliefParticle> Particles = GetParticles(Candidate, Record);
		if (Particles.empty())
		{
			Out.front() = {Track.Position.MeanM, Track.Position.SigmaM, 1.0};
			Record.ModeCount = 1;
			continue;
		}
		if (Record.bAreParticleModesDirty)
		{
			Record.ModeCount = 0;
			GroupModes(Particles, Out, Record);
			Record.bAreParticleModesDirty = false;
			Candidate.Counters.ModeGroupingVisits += Particles.size();
		}
		else
		{
			std::copy_n(Previous.Modes.data() + Offset, Record.ModeCount, Out.data());
		}
		++Candidate.Counters.ParticleTracks;
	}
}

void FBeliefStorage::GroupModes(const std::span<const FBeliefParticle> Particles, const std::span<FBeliefMode> Out,
	FBeliefTrackRecord& Record) const noexcept
{
	std::array<FBeliefMode, MaxParticlesPerTrack> Groups{};
	constexpr std::size_t BucketCount = 2 * MaxParticlesPerTrack;
	std::array<std::uint8_t, BucketCount> Buckets{};
	std::size_t Used = 0;
	for (const FBeliefParticle& Particle : Particles)
	{
		if (Particle.Weight <= 0.0)
		{
			continue;
		}
		const std::uint64_t Node = Particle.Location.Node;
		const std::uint64_t Region = Particle.Location.Region;
		std::size_t Bucket = static_cast<std::size_t>(Node ^ (Region * 0x9e3779b97f4a7c15ULL)) % BucketCount;
		while (Buckets[Bucket] != 0)
		{
			const FBeliefMode& Entry = Groups[Buckets[Bucket] - 1];
			if (Entry.Node == Node && Entry.Region == Region)
			{
				break;
			}
			Bucket = (Bucket + 1) % BucketCount;
		}
		if (Buckets[Bucket] == 0)
		{
			Groups[Used] = {Particle.Location.PositionM, 0.0, 0.0, Node, Region};
			Buckets[Bucket] = static_cast<std::uint8_t>(++Used);
		}
		FBeliefMode& Group = Groups[Buckets[Bucket] - 1];
		Group.SigmaM += Particle.Weight * DistanceSquared(Group.PositionM, Particle.Location.PositionM);
		Group.Weight += Particle.Weight;
	}
	if (Used <= Out.size())
	{
		std::sort(Groups.begin(), Groups.begin() + Used, GreaterModeWeight);
		for (std::size_t Index = 0; Index < Used; ++Index)
		{
			Out[Index] = Groups[Index];
			Out[Index].SigmaM = std::sqrt(Out[Index].SigmaM / Out[Index].Weight);
		}
		Record.ModeCount = Used;
		return;
	}
	bool bSelectByRegion = true;
	while (Record.ModeCount < Out.size() && Record.ModeCount < Used)
	{
		const FBeliefMode* Best = nullptr;
		for (const FBeliefMode& Group : std::span(Groups.data(), Used))
		{
			if ((Best == nullptr || GreaterModeWeight(Group, *Best))
				&& !HasRepresentedGroup(Out.first(Record.ModeCount), Group, bSelectByRegion))
			{
				Best = &Group;
			}
		}
		if (Best == nullptr)
		{
			bSelectByRegion = false;
			continue;
		}
		Out[Record.ModeCount] = *Best;
		Out[Record.ModeCount].SigmaM = std::sqrt(Best->SigmaM / Best->Weight);
		++Record.ModeCount;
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
