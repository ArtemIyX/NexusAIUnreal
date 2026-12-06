#pragma once

#include "Htn/HtnTypes.h"

#include <cstddef>
#include <vector>

namespace Nexus::HTN
{
enum class EHtnValidationError : std::uint8_t;
struct FHtnCondition;
struct FHtnDiagnostic;
struct FHtnDomainDefinition;
struct FHtnGraphFrame;
struct FHtnTaskRef;

class FHtnDomainValidation
{
public:
	[[nodiscard]] static FHtnDiagnostic ValidateTables(const FHtnDomainDefinition& Definition);
	[[nodiscard]] static FHtnDiagnostic ValidateGraph(const FHtnDomainDefinition& Definition, FHtnDepth& MaxDepth);
	[[nodiscard]] static EHtnValidationError ValidateTask(
		const FHtnTaskRef& Task, std::size_t PrimitiveCount, std::size_t CompoundCount) noexcept;

private:
	[[nodiscard]] static FHtnDiagnostic ValidateSizes(const FHtnDomainDefinition& Definition) noexcept;
	[[nodiscard]] static FHtnDiagnostic ValidatePrimitives(const FHtnDomainDefinition& Definition) noexcept;
	[[nodiscard]] static FHtnDiagnostic ValidateMethods(const FHtnDomainDefinition& Definition);
	[[nodiscard]] static EHtnValidationError ValidateCondition(
		const FHtnCondition& Condition, FHtnFactMask AllowedFacts) noexcept;
	[[nodiscard]] static bool IsRangeValid(FHtnIndex First, FHtnIndex Count, std::size_t Size) noexcept;
	[[nodiscard]] static FHtnDiagnostic VisitGraph(const FHtnDomainDefinition& Definition, FHtnDepth& MaxDepth,
		std::vector<FHtnDepth>& Depths, std::vector<FHtnGraphFrame>& Stack);
	[[nodiscard]] static FHtnGraphFrame MakeGraphFrame(
		const FHtnDomainDefinition& Definition, FHtnTaskId Compound) noexcept;
	[[nodiscard]] static bool HasNextSubtask(const FHtnDomainDefinition& Definition, FHtnGraphFrame& Frame) noexcept;
};
}
