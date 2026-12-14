#pragma once

#include "Spatial/SpatialQueryServiceLimits.h"
#include <cstdint>

namespace Nexus::Spatial
{
// Valid only for the issuing service instance. Each reused public slot advances its generation.
struct FSpatialQueryServiceTicket
{
	std::uint32_t Slot = 0;
	std::uint32_t Generation = 0;

	[[nodiscard]] bool IsValid() const noexcept { return Slot < FSpatialQueryServiceLimits::MaxSlots && Generation != 0; }
	[[nodiscard]] bool operator==(const FSpatialQueryServiceTicket&) const noexcept = default;
};
}
