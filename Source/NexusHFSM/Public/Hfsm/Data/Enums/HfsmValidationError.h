#pragma once

#include <cstdint>

namespace Nexus::HFSM
{
enum class EHfsmValidationError : std::uint8_t
{
	None,
	AlreadyPrepared,
	TableTooLarge,
	InvalidRootCount,
	InvalidParent,
	HierarchyCycle,
	DepthExceeded,
	InvalidInitialChild,
	LeafWithoutTasks,
	InvalidBindingRange,
	InvalidCompletionPolicy,
	DuplicateBinding,
	UnownedBinding,
	InvalidTask,
	MissingCallback,
	InvalidSource,
	InvalidTarget,
	InvalidGuard,
	InvalidTrigger,
	InvalidEventMask,
	InvalidSettings,
	CapacityExceeded,
	AllocationFailure
};
}
