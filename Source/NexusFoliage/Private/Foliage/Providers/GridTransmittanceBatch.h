#pragma once

#include "Foliage/FoliageSnapshotHandle.h"
#include "Foliage/FoliageTypes.h"
#include <cstddef>

namespace Nexus::Foliage
{
struct FGridTransmittanceBatch
{
	FFoliageSequence Ticket = 0;
	std::size_t Count = 0;
	FFoliageSnapshotHandle Snapshot;
	bool bIsCancelling = false;
};
}
