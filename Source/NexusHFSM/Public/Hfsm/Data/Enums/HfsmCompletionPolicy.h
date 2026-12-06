#pragma once

#include <cstdint>

namespace Nexus::HFSM
{
enum class EHfsmCompletionPolicy : std::uint8_t
{
	All,
	Any
};
}
