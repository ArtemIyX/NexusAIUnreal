#pragma once

#include "Hfsm/Data/Structs/HfsmLimits.h"

namespace NexusHFSM
{
struct FHfsmTaskBinding
{
	FHfsmTaskId Task = FHfsmLimits::InvalidId;
};
}
