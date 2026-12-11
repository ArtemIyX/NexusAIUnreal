#pragma once

#include "Foliage/Data/Structs/FoliageMarchConfig.h"
#include "Foliage/Data/Structs/TransmittanceResult.h"
#include "Geometry/FoliageSegment.h"

namespace Nexus::Foliage
{
class FFoliageSnapshotStorage;

class FFoliageFieldMarch
{
public:
	FFoliageFieldMarch(const FFoliageSnapshotStorage& Storage, const FFoliageSegment& Segment,
		const FFoliageMarchConfig& Config, FTransmittanceResult& Result) noexcept;
	[[nodiscard]] bool Run() noexcept;

private:
	[[nodiscard]] bool RunFog() noexcept;
	[[nodiscard]] bool TakeSample() noexcept;

	const FFoliageSnapshotStorage& Storage;
	const FFoliageSegment& Segment;
	const FFoliageMarchConfig& Config;
	FTransmittanceResult& Result;
};
}
