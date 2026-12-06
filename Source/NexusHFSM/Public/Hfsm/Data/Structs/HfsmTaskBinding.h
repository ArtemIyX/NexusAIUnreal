#pragma once

#include "Hfsm/Data/Structs/HfsmLimits.h"

namespace Nexus::HFSM
{
struct FHfsmTaskBinding
{
	FHfsmTaskId Task = FHfsmLimits::InvalidId;
};
}
