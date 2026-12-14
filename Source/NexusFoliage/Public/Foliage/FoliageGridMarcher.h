#pragma once

#include "Foliage/Data/Structs/FoliageMarchConfig.h"
#include "Foliage/Data/Structs/TransmittanceQuery.h"
#include "Foliage/Data/Structs/TransmittanceResult.h"
#include "Foliage/FoliageApi.h"

namespace Nexus::Foliage
{
class FFoliageSnapshot;

class FFoliageGridMarcher
{
public:
	[[nodiscard]] static NEXUSFOLIAGE_API FTransmittanceResult March(
		const FFoliageSnapshot& Snapshot, const FTransmittanceQuery& Query,
		const FFoliageMarchConfig& Config = {}) noexcept;
};
}
