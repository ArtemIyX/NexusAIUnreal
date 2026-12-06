#pragma once

#include <cstdint>

namespace NexusHFSM
{
enum class EHfsmCompletionPolicy : std::uint8_t
{
	All,
	Any
};
}
