#pragma once

#include <cstdint>

namespace Nexus::Scheduler
{
enum class ESchedulerWorkClass : std::uint8_t
{
	Emergency,
	Engaged,
	Normal,
	Background,
};
}
