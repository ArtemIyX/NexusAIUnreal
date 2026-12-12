#pragma once

#include "Spatial/SpatialQueryServiceTicket.h"
#include "UObject/ObjectKey.h"

namespace Nexus::Spatial
{
struct FSpatialWorldQueryTicket
{
	FObjectKey Owner;
	std::uint64_t ServiceGeneration = 0;
	FSpatialQueryServiceTicket Ticket;

	[[nodiscard]] bool operator==(const FSpatialWorldQueryTicket&) const noexcept = default;
};
}
