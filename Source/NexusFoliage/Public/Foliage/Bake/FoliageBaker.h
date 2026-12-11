#pragma once

#include "Foliage/Bake/FoliageBakeInput.h"
#include "Foliage/Bake/FoliageBakeResult.h"
#include "Foliage/Data/Enums/FoliageBuildStatus.h"
#include "Foliage/FoliageApi.h"

namespace Nexus::Foliage
{
class FFoliageBaker
{
public:
	[[nodiscard]] static NEXUSFOLIAGE_API EFoliageBuildStatus Fit(
		const FFoliageBakeInput& Input, FFoliageBakeResult& Output) noexcept;
};
}
