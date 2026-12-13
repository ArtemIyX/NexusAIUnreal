#pragma once

#include "Goap/Data/Structs/GoapRequest.h"
#include "Goap/Data/Structs/GoapResult.h"
#include "Goap/GoapWorkspace.h"

#include <span>

namespace Nexus::GOAP
{
class FGoapActionFilter;
class FGoapActionGroups;
class FGoapTransitionGroups;

class FGoapPlanner
{
public:
	// Plan is synchronous and allocation-free. Each concurrent call needs its own workspace
	// and output. Output must be disjoint from request inputs and workspace storage.
	// Found writes exactly StepCount IDs in execution order. All other statuses leave output intact.
	[[nodiscard]] static NEXUSGOAP_API FGoapResult Plan(
		const FGoapRequest& Request, FGoapWorkspace& Workspace, std::span<FGoapActionId> Output) noexcept;

private:
	friend class FGoapActionSet;
	[[nodiscard]] static FGoapResult Validate(
		const FGoapRequest& Request, bool& bHasUniformCost, FGoapFactMask& WrittenFacts) noexcept;
	[[nodiscard]] static EGoapValidationReason ValidateAction(
		const FGoapRequest& Request, std::size_t ActionIndex, FGoapFactMask& WrittenFacts) noexcept;
	[[nodiscard]] static bool Matches(const FGoapFactMask State, const FGoapCondition& Condition) noexcept
	{
		return (State & Condition.RequiredTrue) == Condition.RequiredTrue && (State & Condition.RequiredFalse) == 0;
	}
	struct FExpansion;
	static void Search(const FGoapRequest& Request, FGoapWorkspace& Workspace, std::span<FGoapActionId> Output,
		FGoapResult& Result, const FGoapActionFilter* Filter) noexcept;
	template <typename FActionMatcher>
	static void RunSearch(const FGoapRequest& Request, FGoapWorkspace& Workspace, std::span<FGoapActionId> Output,
		FGoapResult& Result, FActionMatcher* Matcher) noexcept;
	static void SearchWide(const FGoapRequest& Request, FGoapWorkspace& Workspace, std::span<FGoapActionId> Output,
		FGoapResult& Result) noexcept;
	static void SearchWithActionGroups(const FGoapRequest& Request, FGoapWorkspace& Workspace,
		std::span<FGoapActionId> Output, FGoapResult& Result) noexcept;
	static void SearchCoalesced(const FGoapRequest& Request, FGoapWorkspace& Workspace, std::span<FGoapActionId> Output,
		FGoapResult& Result, const FGoapActionGroups& Groups) noexcept;
	static void SearchWithTransitionGroups(const FGoapRequest& Request, FGoapWorkspace& Workspace,
		std::span<FGoapActionId> Output, FGoapResult& Result) noexcept;
	[[nodiscard]] static bool Expand(const FExpansion& Expansion, const FGoapActionFilter* Filter) noexcept;
	[[nodiscard]] static bool ExpandTransitions(const FExpansion& Expansion, FGoapTransitionGroups& Groups) noexcept;
	[[nodiscard]] static bool AdmitMatchingActions(
		const FExpansion& Expansion, std::span<const std::uint64_t> Matches) noexcept;
	[[nodiscard]] static bool ExpandCoalesced(const FExpansion& Expansion, const FGoapActionGroups& Groups) noexcept;
	[[nodiscard]] static bool ExpandFiltered(const FExpansion& Expansion, const FGoapActionFilter& Filter) noexcept;
	[[nodiscard]] static bool TryAdmit(const FExpansion& Expansion, const FGoapAction& Action) noexcept;
	static void Publish(const FGoapWorkspace& Workspace, std::size_t GoalIndex, std::span<FGoapActionId> Output,
		FGoapResult& Result) noexcept;
};
}
