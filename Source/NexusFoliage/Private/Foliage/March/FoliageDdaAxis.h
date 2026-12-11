#pragma once

#include <cstdint>
#include <limits>

namespace Nexus::Foliage
{
struct FFoliageDdaAxis
{
	double Start = 0.0;
	double Delta = 0.0;
	std::int32_t Step = 0;
	double Next = std::numeric_limits<double>::infinity();
};
}
