#pragma once

#include "ConditionVM/ConditionApi.h"
#include "ConditionVM/ConditionBatchColumns.h"
#include "ConditionVM/Data/Structs/ConditionBatchFailure.h"
#include "ConditionVM/Data/Structs/ConditionBatchLane.h"
#include "ConditionVM/Data/Structs/ConditionBatchValuesResult.h"
#include "ConditionVM/Data/Structs/ConditionContext.h"
#include "ConditionVM/Data/Structs/ConditionInstructionInfo.h"
#include "ConditionVM/Data/Structs/ConditionLayoutBindings.h"
#include "ConditionVM/Data/Structs/ConditionPrepareDiagnostic.h"
#include "ConditionVM/Data/Structs/ConditionProgramDefinition.h"
#include "ConditionVM/Data/Structs/ConditionTraceEntry.h"
#include "ConditionVM/Data/Structs/ConditionTraceResult.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

#include <cstddef>
#include <optional>
#include <span>

namespace Nexus::ConditionVM
{
struct FConditionPreparation
{
	std::size_t ReservedBytes = 0;
	std::size_t AllocationCount = 0;
};

struct FConditionInstruction;
template <typename T, bool bHasLaneDiagnostics> class TConditionBatchOutput;

// Bound layouts must outlive the prepared program and views used with it.
class FConditionProgram
{
public:
	NEXUSCONDITIONVM_API FConditionProgram();
	NEXUSCONDITIONVM_API ~FConditionProgram();
	FConditionProgram(const FConditionProgram&) = delete;
	FConditionProgram& operator=(const FConditionProgram&) = delete;

	// Bounds the reserved decoded stream after header validation; Prepare performs bytecode verification.
	[[nodiscard]] static NEXUSCONDITIONVM_API FConditionPrepareDiagnostic MeasurePreparation(
		const FConditionProgramDefinition& Definition, FConditionPreparation& OutPreparation) noexcept;

	// Preparation owns the decoded stream. Failure preserves the current program.
	[[nodiscard]] NEXUSCONDITIONVM_API FConditionPrepareDiagnostic Prepare(
		const FConditionProgramDefinition& Definition, const FConditionLayoutBindings& Bindings = {}) noexcept;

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

	// A short value span leaves both outputs untouched and returns {false, 0}.
	// Failed lanes and values beyond Contexts.size() retain their previous values.
	// FailureCount is the total number of failed lanes. OutFailures receives as many full diagnostics
	// as fit, in ascending lane order. Any unused failure entries retain their previous values.
	// The output spans must be disjoint from each other, the contexts, and their borrowed Blackboard storage.
	[[nodiscard]] NEXUSCONDITIONVM_API FConditionBatchValuesResult EvaluateBatchValues(
		std::span<const FConditionContext> Contexts, std::span<bool> OutValues,
		std::span<FConditionBatchFailure> OutFailures = {}) const noexcept;
	[[nodiscard]] NEXUSCONDITIONVM_API FConditionBatchValuesResult EvaluateBatchValues(
		std::span<const FConditionContext> Contexts, std::span<float> OutValues,
		std::span<FConditionBatchFailure> OutFailures = {}) const noexcept;

	// Reports the number of caller-owned words needed for a prepared branchless program.
	[[nodiscard]] NEXUSCONDITIONVM_API bool GetBatchColumnWordCount(
		std::size_t LaneCount, std::size_t& OutWordCount) const noexcept;
	// Stages each distinct typed key once into disjoint caller storage. Failure invalidates OutColumns.
	// Keep the program, contexts, Blackboard bytes and staged words alive and unchanged through every evaluation.
	[[nodiscard]] NEXUSCONDITIONVM_API bool PrepareBatchColumns(std::span<const FConditionContext> Contexts,
		std::span<std::uint32_t> Storage, FConditionBatchColumns& OutColumns) const noexcept;
	// Supports the same outputs and fallbacks as EvaluateBatch, using the contexts captured at preparation.
	// False indicates a foreign or invalid cache or insufficient output capacity, and leaves output unchanged.
	[[nodiscard]] NEXUSCONDITIONVM_API bool EvaluateBatchColumns(
		const FConditionBatchColumns& Columns, std::span<FConditionBatchLane<bool>> OutLanes) const noexcept;
	[[nodiscard]] NEXUSCONDITIONVM_API bool EvaluateBatchColumns(
		const FConditionBatchColumns& Columns, std::span<FConditionBatchLane<float>> OutLanes) const noexcept;

	// Reports SIMD eligibility on this build and host. Individual packets may use scalar evaluation.
	[[nodiscard]] NEXUSCONDITIONVM_API bool CanUseBatchSimd() const noexcept;

	// Reports recognized branchless fusion groups independently of the selected backend.
	[[nodiscard]] FConditionInstructionIndex GetBatchFusionCount() const noexcept { return BatchFusionCount; }

private:
	[[nodiscard]] static std::optional<bool> FoldLiteralBoolean(
		std::span<const FConditionInstruction> Pending) noexcept;

	[[nodiscard]] static FConditionInstructionIndex AssignBatchColumns(
		std::span<FConditionInstruction> Pending) noexcept;

	template <typename T, bool bHasLaneDiagnostics, bool bUseColumns = false>
	[[nodiscard]] bool EvaluateBatchTyped(std::span<const FConditionContext> Contexts,
		TConditionBatchOutput<T, bHasLaneDiagnostics>& Output,
		std::span<const std::uint32_t> ColumnWords = {}) const noexcept;
	template <typename T, bool bHasLaneDiagnostics>
	void EvaluateBatchScalar(std::span<const FConditionContext> Contexts,
		TConditionBatchOutput<T, bHasLaneDiagnostics>& Output, std::size_t FirstLane) const noexcept;
	[[nodiscard]] bool CheckPacketInputs(
		std::span<const FConditionContext> Contexts, EConditionResultKind Kind) const noexcept;

	[[nodiscard]] FConditionEvalDiagnostic CheckInputs(
		const FConditionContext& Context, EConditionResultKind Kind) const noexcept;

	template <typename T>
	[[nodiscard]] FConditionEvalDiagnostic EvaluateTyped(const FConditionContext& Context, T& OutResult) const noexcept;
	template <typename T>
	[[nodiscard]] FConditionTraceResult EvaluateTracedTyped(
		const FConditionContext& Context, T& OutResult, std::span<FConditionTraceEntry> Trace) const noexcept;

	RuntimeSupport::FBuffer<FConditionInstruction> Instructions;
	FConditionLayoutBindings Layouts;
	FConditionInstructionIndex BatchFusionCount = 0;
	FConditionInstructionIndex BatchColumnCount = 0;
	EConditionResultKind ResultKind = EConditionResultKind::Bool;
	FConditionStackDepth MaxStackDepth = 0;
	bool bIsPrepared = false;
	bool bIsBranchless = false;
	std::optional<bool> BatchLiteralResult;
};
}