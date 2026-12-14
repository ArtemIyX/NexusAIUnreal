#pragma once

#include <cstdint>

namespace Nexus::AIRuntime
{
enum class ERuntimeWorkerStatus : std::uint8_t
{
	Ready,
	NotStarted,
	Closed,
	InvalidTransition,
	Busy,
	AllocationFailure,
	PlatformFailure,
	ThreadStartFailure,
	ClockFailure,
	WaitFailure,
	SelfJoin,
	RuntimeFailure,
	CounterOverflow,
	UnsupportedPlatform
};
}
