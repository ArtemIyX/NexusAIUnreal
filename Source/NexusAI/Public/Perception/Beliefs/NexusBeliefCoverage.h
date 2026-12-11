#pragma once

#include "Beliefs/BeliefCoverageSample.h"
#include "HAL/Platform.h"

namespace Nexus::Foliage
{
class FFoliageSnapshot;
}

namespace Nexus::Perception
{
struct FBeliefSearchSample;

class FNexusBeliefCoverage final
{
public:
	// Synchronous physical check at SampleUs. Keep the requested foliage snapshot pinned for this call.
	[[nodiscard]] static NEXUSAI_API Beliefs::FBeliefCoverageSample Capture(
		const FBeliefSearchSample& Search, const Foliage::FFoliageSnapshot* FoliageSnapshot) noexcept;
};
}
