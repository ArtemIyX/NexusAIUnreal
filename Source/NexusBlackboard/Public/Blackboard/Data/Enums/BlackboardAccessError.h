#pragma once

#include <cstdint>

namespace Nexus::Blackboard
{
enum class EBlackboardAccessError : std::uint8_t
{
	None,
	UnpreparedLayout,
	UninitializedBoard,
	InsufficientStorage,
	KeyNotFound,
	TypeMismatch,
	LayoutMismatch,
	InvalidKey,
	WriterMismatch,
	InvalidValue,
	OverlappingStorage,
};
}
