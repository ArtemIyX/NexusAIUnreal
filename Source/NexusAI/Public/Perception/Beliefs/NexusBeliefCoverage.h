#pragma once

#include "AIRuntime/RuntimeBeliefs.h"
#include "HAL/Platform.h"
#include "Math/MathFwd.h"

namespace Nexus::Foliage
{
class FFoliageSnapshot;
}

namespace Nexus::Perception
{
struct FBeliefSearchSample;
struct FBeliefCoverageProbe;
class FNexusBeliefCoveragePhase;

class FNexusBeliefCoverage final
{
public:
	// Synchronous physical check at SampleUs. Keep the requested foliage snapshot pinned for this call.
	[[nodiscard]] static NEXUSAI_API AIRuntime::FRuntimeBeliefCoverageFact Capture(
		const FBeliefSearchSample& Search, const Foliage::FFoliageSnapshot* FoliageSnapshot) noexcept;

private:
	friend class FNexusBeliefCoveragePhase;
	[[nodiscard]] static AIRuntime::FRuntimeBeliefCoverageFact CaptureInternal(const FBeliefSearchSample& Search,
		const Foliage::FFoliageSnapshot* FoliageSnapshot, FNexusBeliefCoveragePhase* Phase) noexcept;
	[[nodiscard]] static FBeliefCoverageProbe Trace(const FBeliefSearchSample& Search,
		const Foliage::FFoliageSnapshot* FoliageSnapshot, const FVector& Origin, const FVector& End) noexcept;
};
}
