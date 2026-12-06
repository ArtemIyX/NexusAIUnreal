#pragma once

#include <cstdint>

namespace Nexus::HFSM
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
