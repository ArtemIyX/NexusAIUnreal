#include "ConditionVM/ConditionProgram.h"

#include "ConditionVM/Bytecode/ConditionInstruction.h"
#include "ConditionVM/Scalar/ConditionInterpreter.h"

#include <type_traits>
#include <variant>

namespace Nexus::ConditionVM
{
FConditionEvalDiagnostic FConditionProgram::CheckInputs(
	const FConditionContext& Context, const EConditionResultKind Kind) const noexcept
{
	if (!IsPrepared())
	{
		return {EConditionEvalError::UnpreparedProgram};
	}
	if (ResultKind != Kind)
	{
		return {EConditionEvalError::ResultKindMismatch};
	}
	if (Layouts.Agent != nullptr && Context.Agent.GetLayout() != Layouts.Agent)
	{
		return {Context.Agent.GetLayout() == nullptr ? EConditionEvalError::MissingAgentView
													 : EConditionEvalError::AgentLayoutMismatch};
	}
	if (Layouts.Squad != nullptr && Context.Squad.GetLayout() != Layouts.Squad)
	{
		return {Context.Squad.GetLayout() == nullptr ? EConditionEvalError::MissingSquadView
													 : EConditionEvalError::SquadLayoutMismatch};
	}
	return {};
}

template <typename T>
FConditionEvalDiagnostic FConditionProgram::EvaluateTyped(const FConditionContext& Context, T& OutResult) const noexcept
{
	constexpr EConditionResultKind Kind =
		std::is_same_v<T, bool> ? EConditionResultKind::Bool : EConditionResultKind::Float32;
	const FConditionEvalDiagnostic Preflight = CheckInputs(Context, Kind);
	if (Preflight.Error != EConditionEvalError::None)
	{
		return Preflight;
	}
	FConditionInterpreter Interpreter(Context);
	FConditionValue Value;
	const FConditionEvalDiagnostic Diagnostic = Interpreter.Evaluate(Instructions, Value);
	if (Diagnostic.Error == EConditionEvalError::None)
	{
		OutResult = std::get<T>(Value);
	}
	return Diagnostic;
}

template <typename T>
FConditionTraceResult FConditionProgram::EvaluateTracedTyped(
	const FConditionContext& Context, T& OutResult, const std::span<FConditionTraceEntry> Trace) const noexcept
{
	constexpr EConditionResultKind Kind =
		std::is_same_v<T, bool> ? EConditionResultKind::Bool : EConditionResultKind::Float32;
	const FConditionEvalDiagnostic Preflight = CheckInputs(Context, Kind);
	if (Preflight.Error != EConditionEvalError::None)
	{
		return {Preflight};
	}
	FConditionInterpreter Interpreter(Context);
	FConditionValue Value;
	const FConditionTraceResult Result = Interpreter.EvaluateTraced(Instructions, Value, Trace);
	if (Result.Diagnostic.Error == EConditionEvalError::None)
	{
		OutResult = std::get<T>(Value);
	}
	return Result;
}

FConditionEvalDiagnostic FConditionProgram::Evaluate(const FConditionContext& Context, bool& OutResult) const noexcept
{
	return EvaluateTyped(Context, OutResult);
}

FConditionEvalDiagnostic FConditionProgram::Evaluate(const FConditionContext& Context, float& OutResult) const noexcept
{
	return EvaluateTyped(Context, OutResult);
}

FConditionTraceResult FConditionProgram::EvaluateTraced(
	const FConditionContext& Context, bool& OutResult, const std::span<FConditionTraceEntry> Trace) const noexcept
{
	return EvaluateTracedTyped(Context, OutResult, Trace);
}

FConditionTraceResult FConditionProgram::EvaluateTraced(
	const FConditionContext& Context, float& OutResult, const std::span<FConditionTraceEntry> Trace) const noexcept
{
	return EvaluateTracedTyped(Context, OutResult, Trace);
}
}
