#pragma once

#include <cstdint>

namespace Nexus::Spatial
{
struct FSpatialCoverKey
{
	std::uint64_t Edge = 0;
	std::uint32_t Sample = 0;

	[[nodiscard]] bool operator==(const FSpatialCoverKey&) const noexcept = default;
};
}
