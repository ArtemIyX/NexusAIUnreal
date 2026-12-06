#pragma once

#include "Goap/GoapRequest.h"
#include "Goap/GoapResult.h"
#include "Goap/GoapWorkspace.h"

#include <span>

class FGoapPlanner
{
public:
	// Plan is synchronous and allocation-free. Each concurrent call needs its own workspace
	// and output. Output must be disjoint from request inputs and workspace storage.
	// Found writes exactly StepCount IDs in execution order. All other statuses leave output intact.
	[[nodiscard]] static NEXUSGOAP_API FGoapResult Plan(
		const FGoapRequest& Request, FGoapWorkspace& Workspace, std::span<FGoapActionId> Output) noexcept;

private:
	[[nodiscard]] static FGoapResult Validate(const FGoapRequest& Request) noexcept;
	[[nodiscard]] static EGoapValidationReason ValidateAction(
		const FGoapRequest& Request, std::size_t ActionIndex) noexcept;
	[[nodiscard]] static bool Matches(FGoapFactMask State, const FGoapCondition& Condition) noexcept;
	[[nodiscard]] static bool Expand(const FGoapRequest& Request, FGoapWorkspace& Workspace, std::size_t NodeIndex,
		FGoapCounters& Counters) noexcept;
	static void Publish(const FGoapWorkspace& Workspace, std::size_t GoalIndex, std::span<FGoapActionId> Output,
		FGoapResult& Result) noexcept;
};
