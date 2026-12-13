#pragma once

#include <cstdint>

namespace Nexus::HFSM
{
enum class EHfsmStatus : std::uint8_t
{
	Idle,
	Running,
	// No runnable work, pending completion or polling transition. The caller can park until an event.
	Waiting,
	NotPrepared,
	InsufficientStorage,
	AlreadyRunning,
	InvalidStopReason,
	Ready,
	InvalidConfiguration,
	CapacityExceeded,
	AllocationFailure
};
}
