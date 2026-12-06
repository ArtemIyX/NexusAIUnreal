#pragma once

#include "ConditionVM/ConditionApi.h"
#include "ConditionVM/Data/Structs/ConditionInstructionInfo.h"
#include "ConditionVM/Data/Structs/ConditionLayoutBindings.h"
#include "ConditionVM/Data/Structs/ConditionPrepareDiagnostic.h"
#include "ConditionVM/Data/Structs/ConditionProgramDefinition.h"

#include <cstddef>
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

private:
	std::vector<FConditionInstruction> Instructions;
	FConditionLayoutBindings Layouts;
	EConditionResultKind ResultKind = EConditionResultKind::Bool;
	FConditionStackDepth MaxStackDepth = 0;
	bool bIsPrepared = false;
};
}
