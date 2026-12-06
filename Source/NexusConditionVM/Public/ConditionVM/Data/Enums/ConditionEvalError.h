#pragma once

#include <cstdint>

namespace Nexus::ConditionVM
{
enum class EConditionEvalError : std::uint8_t
{
	None,
	UnpreparedProgram,
	ResultKindMismatch,
	MissingAgentView,
	AgentLayoutMismatch,
	MissingSquadView,
	SquadLayoutMismatch,
	BlackboardReadFailed,
	NonFiniteInput,
	DivisionByZero,
	NonFiniteResult,
};
}
