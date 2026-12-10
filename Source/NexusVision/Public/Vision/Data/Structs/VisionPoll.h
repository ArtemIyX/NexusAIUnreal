#pragma once

#include "Vision/Data/Enums/VisionPollStatus.h"
#include <cstddef>

namespace Nexus::Vision
{
struct FVisionPoll
{
	EVisionPollStatus Status = EVisionPollStatus::Pending;
	std::size_t Count = 0;
};
}
