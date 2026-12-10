#pragma once

#include <cstddef>

namespace Nexus::Hearing::Tests
{
enum class EHearingBenchmarkStage : std::size_t
{
	TerrainBake,
	SnapshotBake,
	TerrainIndex,
	Query,
	Propagation,
	Total,
	Count,
};
}
