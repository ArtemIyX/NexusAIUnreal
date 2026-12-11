#pragma once

#include <cstdint>
#include <optional>

namespace Nexus::Foliage
{
struct FFoliageTile
{
	std::int32_t X = 0;
	std::int32_t Y = 0;
	bool bIsLoaded = false;
	std::optional<double> RegionalSigma{};
};
}
