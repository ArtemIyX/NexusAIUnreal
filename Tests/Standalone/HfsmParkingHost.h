#pragma once

#include "Hfsm/Data/Structs/HfsmTaskResult.h"

#include <cstddef>

namespace Nexus::HFSM::Tests
{
struct FHfsmParkingHost
{
	FHfsmTaskResult TickResult;
	std::size_t Ticks = 0;
};
}
