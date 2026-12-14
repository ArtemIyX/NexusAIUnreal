#pragma once

#include "Htn/HtnTypes.h"

#include <cstddef>
#include <span>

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
	[[nodiscard]] static FHtnDiagnostic ValidateSizes(const FHtnDomainDefinition& Definition) noexcept;
	[[nodiscard]] static FHtnDiagnostic ValidateEnvelope(const FHtnDomainDefinition& Definition) noexcept;
	[[nodiscard]] static FHtnDiagnostic ValidateTables(const FHtnDomainDefinition& Definition) noexcept;
	[[nodiscard]] static FHtnDiagnostic ValidateGraph(const FHtnDomainDefinition& Definition, FHtnDepth& MaxDepth) noexcept;
	[[nodiscard]] static EHtnValidationError ValidateTask(const FHtnTaskRef& Task, std::size_t PrimitiveCount,
														  std::size_t CompoundCount) noexcept;

private:
	[[nodiscard]] static FHtnDiagnostic ValidatePrimitives(const FHtnDomainDefinition& Definition) noexcept;
	[[nodiscard]] static FHtnDiagnostic ValidateMethods(const FHtnDomainDefinition& Definition, std::span<FHtnTaskId> Owners) noexcept;
	[[nodiscard]] static EHtnValidationError ValidateCondition(const FHtnCondition& Condition, FHtnFactMask AllowedFacts) noexcept;
	[[nodiscard]] static bool IsRangeValid(FHtnIndex First, FHtnIndex Count, std::size_t Size) noexcept;
	[[nodiscard]] static FHtnDiagnostic VisitGraph(const FHtnDomainDefinition& Definition, FHtnDepth& MaxDepth, std::span<FHtnDepth> Depths,
												   std::span<FHtnGraphFrame> Stack, std::size_t& StackSize) noexcept;
	[[nodiscard]] static FHtnGraphFrame MakeGraphFrame(const FHtnDomainDefinition& Definition, FHtnTaskId Compound) noexcept;
	[[nodiscard]] static bool HasNextSubtask(const FHtnDomainDefinition& Definition, FHtnGraphFrame& Frame) noexcept;
};
} // namespace Nexus::HTN
