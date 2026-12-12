#pragma once

#include <cstdint>

namespace Nexus::Blackboard
{
enum class EBlackboardLayoutError : std::uint8_t
{
	None,
	AlreadyPrepared,
	InvalidKind,
	TooManyKeys,
	EmptyName,
	NameContainsNull,
	NameTooLong,
	DuplicateName,
	InvalidType,
	DefaultTypeMismatch,
	NonFiniteDefault,
	InvalidWriter,
	StrideTooLarge,
	AllocationFailure,
	CapacityExceeded,
};
}
