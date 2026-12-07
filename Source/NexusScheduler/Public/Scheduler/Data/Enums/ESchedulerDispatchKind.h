#pragma once

#include <cstdint>

namespace Nexus::Scheduler
{
enum class ESchedulerDispatchKind : std::uint8_t
{
	Periodic,
	ExplicitEvent,
};
}
