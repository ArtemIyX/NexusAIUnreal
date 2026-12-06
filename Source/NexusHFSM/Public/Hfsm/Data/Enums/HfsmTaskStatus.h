#pragma once

#include <cstdint>

enum class EHfsmTaskStatus : std::uint8_t
{
	Inactive,
	Running,
	Waiting,
	Succeeded,
	Failed
};
