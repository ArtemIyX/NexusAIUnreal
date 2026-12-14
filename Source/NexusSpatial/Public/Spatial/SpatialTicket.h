#pragma once

#include "Spatial/SpatialLimits.h"
#include <cstdint>

namespace Nexus::Spatial
{
// Tickets are local to the submitting provider. Exhausted generations cannot be reused.
struct FSpatialTicket
{
	std::uint32_t Slot = 0;
	std::uint32_t Generation = 0;

	[[nodiscard]] bool IsValid() const noexcept { return Slot < FSpatialLimits::MaxPhysicsTickets && Generation != 0; }
	[[nodiscard]] bool operator==(const FSpatialTicket&) const noexcept = default;
};
}
