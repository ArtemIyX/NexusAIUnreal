#pragma once

#include "Foliage/Data/Structs/FoliageMarchConfig.h"
#include <cstddef>

namespace Nexus::Foliage
{
struct FGridTransmittanceConfig
{
	std::size_t MaxOutstandingBatches = 8;
	std::size_t MaxQueriesPerBatch = 2048;
	std::size_t MaxRetainedRevisions = 3;
	std::size_t MaxProviderBytes = 2 * 1024 * 1024;
	std::size_t MaxRetainedSnapshotBytes = 64 * 1024 * 1024;
	FFoliageMarchConfig March{};
	FFoliageWork BatchBudget{65536, 131072, 16384};
	bool bHasBatchReuse = true;
};
}
