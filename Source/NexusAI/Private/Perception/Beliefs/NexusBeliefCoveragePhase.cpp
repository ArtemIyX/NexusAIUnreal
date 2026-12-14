#include "Perception/Beliefs/NexusBeliefCoveragePhase.h"

#include "Foliage/FoliageSnapshot.h"
#include "Perception/Beliefs/BeliefSearchSample.h"

#include <bit>

namespace Nexus::Perception
{
FNexusBeliefCoveragePhase::FNexusBeliefCoveragePhase(UWorld& InWorld, const Beliefs::FBeliefTimeUs InSampleUs,
	const std::uint64_t InNavigationRevision, const Foliage::FFoliageSnapshot* const InFoliageSnapshot) noexcept
	: World(&InWorld)
	, SampleUs(InSampleUs)
	, NavigationRevision(InNavigationRevision)
	, FoliageSnapshot(InFoliageSnapshot)
{
}

Beliefs::FBeliefCoverageSample FNexusBeliefCoveragePhase::Capture(const FBeliefSearchSample& Search) noexcept
{
	return FNexusBeliefCoverage::CaptureInternal(Search, FoliageSnapshot, this);
}

FBeliefCoverageProbe* FNexusBeliefCoveragePhase::GetSlot(
	const FBeliefSearchSample& Search, const FVector& Origin, const FVector& End) noexcept
{
	if (Search.World != World || Search.SampleUs != SampleUs || Search.NavigationRevision != NavigationRevision
		|| Search.Key.Sequence == 0 || FoliageSnapshot == nullptr || Search.FoliageRevision == 0
		|| Search.FoliageRevision != FoliageSnapshot->GetRevision())
	{
		return nullptr;
	}
	const std::uint64_t Hash = HashPosition(Origin) ^ std::rotl(HashPosition(End), 31);
	return &Probes[(Hash ^ (Hash >> 32)) % CacheSlots];
}

std::uint64_t FNexusBeliefCoveragePhase::HashPosition(const FVector& Position) noexcept
{
	constexpr std::uint64_t Mix = 0x9e3779b97f4a7c15ULL;
	const std::uint64_t X = std::bit_cast<std::uint64_t>(Position.X);
	const std::uint64_t Y = std::bit_cast<std::uint64_t>(Position.Y);
	const std::uint64_t Z = std::bit_cast<std::uint64_t>(Position.Z);
	return (X ^ std::rotl(Y, 19) ^ std::rotl(Z, 42)) * Mix;
}
}
