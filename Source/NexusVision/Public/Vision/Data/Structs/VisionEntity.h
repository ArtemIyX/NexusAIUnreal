#pragma once

#include <compare>
#include <cstdint>

namespace Nexus::Vision
{
struct FVisionEntity
{
	std::uint64_t Id = 0;
	std::uint32_t Generation = 0;
	[[nodiscard]] bool IsValid() const noexcept { return Id != 0 && Generation != 0; }
	[[nodiscard]] std::strong_ordering operator<=>(const FVisionEntity&) const noexcept = default;
};
}
