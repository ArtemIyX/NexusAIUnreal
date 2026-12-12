#pragma once

#include <cstdint>

namespace Nexus::Scheduler
{
enum class ESchedulerStatus : std::uint8_t
{
	Success,
	Uninitialized,
	InvalidLimit,
	InvalidDegradation,
	InvalidSlice,
	DuplicateSlice,
	InvalidSlicePolicy,
	TickNotIncreasing,
	RequestLimitExceeded,
	InvalidRequest,
	DuplicateWorkId,
	UnknownSlice,
	InvalidBudgets,
	InvalidPressure,
	InsufficientOutput,
	OverlappingStorage,
	UnsupportedBackend,
	AllocationFailure,
	CapacityExceeded,
};
}
