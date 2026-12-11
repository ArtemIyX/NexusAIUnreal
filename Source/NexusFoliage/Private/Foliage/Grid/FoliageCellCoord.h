#pragma once

#include <cstdint>

namespace Nexus::Foliage
{
struct FFoliageCellCoord
{
	std::int32_t X = 0;
	std::int32_t Y = 0;
	std::int32_t Z = 0;

	[[nodiscard]] bool operator==(const FFoliageCellCoord&) const noexcept = default;
};
}
