#pragma once

#include <cstdint>

namespace NexusHFSM
{
enum class EHfsmTaskStatus : std::uint8_t
{
	Inactive,
	Running,
	Waiting,
	Succeeded,
	Failed
};
}
