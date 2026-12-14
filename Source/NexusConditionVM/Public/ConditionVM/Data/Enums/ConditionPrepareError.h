#pragma once

#include <cstdint>

namespace Nexus::ConditionVM
{
enum class EConditionPrepareError : std::uint8_t
{
	None,
	AlreadyPrepared,
	UnsupportedVersion,
	InvalidResultKind,
	EmptyBytecode,
	ByteLimitExceeded,
	InstructionLimitExceeded,
	UnknownOpcode,
	TruncatedImmediate,
	InvalidBoolLiteral,
	NonFiniteLiteral,
	NonTerminalReturn,
	MissingReturn,
	InvalidBranchDisplacement,
	BranchTargetOutsideProgram,
	BranchTargetNotInstruction,
	UnreachableInstruction,
	StackUnderflow,
	StackOverflow,
	StackTypeMismatch,
	StackJoinMismatch,
	InvalidReturnStack,
	MissingExpectedLayoutHash,
	MissingLayout,
	UnpreparedLayout,
	LayoutKindMismatch,
	LayoutHashMismatch,
	InvalidLoadOffset,
	LoadTypeMismatch,
	LoadOutsideLayout,
	KeyResolutionFailed,
	AllocationFailure,
};
}
