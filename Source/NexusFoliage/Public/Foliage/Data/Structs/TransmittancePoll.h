#pragma once

#include "Foliage/Data/Enums/TransmittancePollStatus.h"
#include <cstddef>

namespace Nexus::Foliage
{
struct FTransmittancePoll
{
	ETransmittancePollStatus Status = ETransmittancePollStatus::Pending;
	std::size_t Count = 0;
};
}
