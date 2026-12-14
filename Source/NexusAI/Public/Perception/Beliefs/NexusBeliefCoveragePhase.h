#pragma once

#include "Perception/Beliefs/BeliefCoverageProbe.h"
#include "Perception/Beliefs/NexusBeliefCoverage.h"

#include <array>
#include <cstddef>

class UWorld;

namespace Nexus::Perception
{
// Scope to one synchronous observation phase with stable collision and pinned foliage.
// Query sequence remains part of cache identity so physical result provenance is never retagged.
class FNexusBeliefCoveragePhase final
{
public:
	NEXUSAI_API FNexusBeliefCoveragePhase(UWorld& World, Beliefs::FBeliefTimeUs SampleUs,
		Beliefs::FBeliefNavigationKey Navigation, const Foliage::FFoliageSnapshot* FoliageSnapshot) noexcept;
	FNexusBeliefCoveragePhase(const FNexusBeliefCoveragePhase&) = delete;
	FNexusBeliefCoveragePhase& operator=(const FNexusBeliefCoveragePhase&) = delete;

	[[nodiscard]] NEXUSAI_API AIRuntime::FRuntimeBeliefCoverageFact Capture(const FBeliefSearchSample& Search) noexcept;
	[[nodiscard]] std::size_t GetReusedProbes() const noexcept { return ReusedProbes; }

private:
	friend class FNexusBeliefCoverage;
	static constexpr std::size_t CacheSlots = 32;
	[[nodiscard]] FBeliefCoverageProbe* GetSlot(
		const FBeliefSearchSample& Search, const FVector& Origin, const FVector& End) noexcept;
	[[nodiscard]] static std::uint64_t HashPosition(const FVector& Position) noexcept;

	std::array<FBeliefCoverageProbe, CacheSlots> Probes{};
	UWorld* const World;
	const Beliefs::FBeliefTimeUs SampleUs;
	const Beliefs::FBeliefNavigationKey Navigation;
	const Foliage::FFoliageSnapshot* const FoliageSnapshot;
	std::size_t ReusedProbes = 0;
};
}
