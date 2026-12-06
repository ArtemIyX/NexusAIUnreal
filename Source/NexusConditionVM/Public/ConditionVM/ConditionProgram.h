#pragma once

#include "ConditionVM/ConditionApi.h"
#include "ConditionVM/Data/Structs/ConditionBatchLane.h"
#include "ConditionVM/Data/Structs/ConditionContext.h"
#include "ConditionVM/Data/Structs/ConditionInstructionInfo.h"
#include "ConditionVM/Data/Structs/ConditionLayoutBindings.h"
#include "ConditionVM/Data/Structs/ConditionPrepareDiagnostic.h"
#include "ConditionVM/Data/Structs/ConditionProgramDefinition.h"
#include "ConditionVM/Data/Structs/ConditionTraceEntry.h"
#include "ConditionVM/Data/Structs/ConditionTraceResult.h"

#include <cstddef>
#include <span>
#include <vector>

namespace Nexus::ConditionVM
{
struct FConditionInstruction;

// Bound layouts must outlive the prepared program and views used with it.
class FConditionProgram
{
public:
	NEXUSCONDITIONVM_API FConditionProgram();
	NEXUSCONDITIONVM_API ~FConditionProgram();
	FConditionProgram(const FConditionProgram&) = delete;
	FConditionProgram& operator=(const FConditionProgram&) = delete;

	// Preparation owns the decoded stream. Failure preserves the current program.
	[[nodiscard]] NEXUSCONDITIONVM_API FConditionPrepareDiagnostic Prepare(
		const FConditionProgramDefinition& Definition, const FConditionLayoutBindings& Bindings = {});

	[[nodiscard]] bool IsPrepared() const noexcept { return bIsPrepared; }
	[[nodiscard]] EConditionResultKind GetResultKind() const noexcept { return ResultKind; }
	[[nodiscard]] FConditionStackDepth GetMaxStackDepth() const noexcept { return MaxStackDepth; }
	[[nodiscard]] FConditionLayoutBindings GetLayoutBindings() const noexcept { return Layouts; }
	[[nodiscard]] NEXUSCONDITIONVM_API FConditionInstructionIndex GetInstructionCount() const noexcept;
	[[nodiscard]] NEXUSCONDITIONVM_API bool GetInstructionInfo(
		FConditionInstructionIndex Index, FConditionInstructionInfo& OutInfo) const noexcept;
	// Includes reserved instruction storage and excludes allocator overhead and borrowed Blackboard layouts.
	[[nodiscard]] NEXUSCONDITIONVM_API std::size_t GetPreparedStorageBytes() const noexcept;

	// Float evaluation requires binary32 round-to-nearest/even, masked exceptions, and gradual underflow.
	// The host keeps borrowed views alive, excludes Blackboard producers, and retains its floating-point settings.
	// A failure preserves the caller's result.
	[[nodiscard]] NEXUSCONDITIONVM_API FConditionEvalDiagnostic Evaluate(
		const FConditionContext& Context, bool& OutResult) const noexcept;
	[[nodiscard]] NEXUSCONDITIONVM_API FConditionEvalDiagnostic Evaluate(
		const FConditionContext& Context, float& OutResult) const noexcept;

	// Trace and result storage must be disjoint from each other and the borrowed Blackboard bytes.
	// A preflight failure writes no entries. Execution failures can retain the executed prefix and failure entry.
	[[nodiscard]] NEXUSCONDITIONVM_API FConditionTraceResult EvaluateTraced(
		const FConditionContext& Context, bool& OutResult, std::span<FConditionTraceEntry> Trace) const noexcept;
	[[nodiscard]] NEXUSCONDITIONVM_API FConditionTraceResult EvaluateTraced(
		const FConditionContext& Context, float& OutResult, std::span<FConditionTraceEntry> Trace) const noexcept;

	// False indicates insufficient output capacity and leaves all lanes unchanged.
	// Each evaluated lane receives a diagnostic. Failed lanes retain their previous value.
	// All input views must remain valid during the call, with disjoint output and Blackboard storage.
	[[nodiscard]] NEXUSCONDITIONVM_API bool EvaluateBatch(
		std::span<const FConditionContext> Contexts, std::span<FConditionBatchLane<bool>> OutLanes) const noexcept;
	[[nodiscard]] NEXUSCONDITIONVM_API bool EvaluateBatch(
		std::span<const FConditionContext> Contexts, std::span<FConditionBatchLane<float>> OutLanes) const noexcept;

	// Reports SIMD eligibility on this build and host. Individual packets may use scalar evaluation.
	[[nodiscard]] NEXUSCONDITIONVM_API bool CanUseBatchSimd() const noexcept;

	// Reports recognized branchless fusion groups independently of the selected backend.
	[[nodiscard]] FConditionInstructionIndex GetBatchFusionCount() const noexcept { return BatchFusionCount; }

private:
	template <typename T>
	[[nodiscard]] bool EvaluateBatchTyped(
		std::span<const FConditionContext> Contexts, std::span<FConditionBatchLane<T>> OutLanes) const noexcept;
	template <typename T>
	void EvaluateBatchScalar(
		std::span<const FConditionContext> Contexts, std::span<FConditionBatchLane<T>> OutLanes) const noexcept;
	[[nodiscard]] bool CheckPacketInputs(
		std::span<const FConditionContext> Contexts, EConditionResultKind Kind) const noexcept;

	[[nodiscard]] FConditionEvalDiagnostic CheckInputs(
		const FConditionContext& Context, EConditionResultKind Kind) const noexcept;

	template <typename T>
	[[nodiscard]] FConditionEvalDiagnostic EvaluateTyped(const FConditionContext& Context, T& OutResult) const noexcept;
	template <typename T>
	[[nodiscard]] FConditionTraceResult EvaluateTracedTyped(
		const FConditionContext& Context, T& OutResult, std::span<FConditionTraceEntry> Trace) const noexcept;

	std::vector<FConditionInstruction> Instructions;
	FConditionLayoutBindings Layouts;
	FConditionInstructionIndex BatchFusionCount = 0;
	EConditionResultKind ResultKind = EConditionResultKind::Bool;
	FConditionStackDepth MaxStackDepth = 0;
	bool bIsPrepared = false;
	bool bIsBranchless = false;
};
}
