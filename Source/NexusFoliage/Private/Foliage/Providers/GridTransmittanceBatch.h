#pragma once

#include "Foliage/FoliageTypes.h"
#include <cstddef>
#include <memory>

namespace Nexus::Foliage
{
class FFoliageSnapshot;

struct FGridTransmittanceBatch
{
	FFoliageSequence Ticket = 0;
	std::size_t Count = 0;
	std::shared_ptr<const FFoliageSnapshot> Snapshot;
	bool bIsCancelling = false;
};
}
