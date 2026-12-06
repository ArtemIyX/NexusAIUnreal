#pragma once

#include "Data/Structs/HtnAgendaNode.h"
#include "Htn/Data/Structs/HtnLimits.h"
#include "Htn/Data/Structs/HtnResult.h"
#include "Htn/HtnTypes.h"

#include <cstddef>

namespace Nexus::HTN
{
class FHtnDomain;
class FHtnWorkspace;
struct FHtnChoice;
struct FHtnCondition;
struct FHtnPlanOutput;
struct FHtnRequest;

class FHtnPlannerSearch
{
public:
	FHtnPlannerSearch(const FHtnDomain& InDomain, const FHtnRequest& Request, FHtnWorkspace& InWorkspace) noexcept;
	[[nodiscard]] FHtnResult Run(const FHtnTaskRef& Root, const FHtnPlanOutput& Output) noexcept;

private:
	[[nodiscard]] bool TakeOperation() noexcept;
	[[nodiscard]] bool DispatchPrimitive(FHtnTaskId Primitive) noexcept;
	[[nodiscard]] bool DispatchCompound(FHtnTaskId Compound, FHtnDepth Depth) noexcept;
	[[nodiscard]] bool AdvanceChoice() noexcept;
	[[nodiscard]] bool ExpandMethod(const FHtnChoice& Choice, FHtnMethodId Id) noexcept;
	[[nodiscard]] static bool Matches(const FHtnCondition& Condition, FHtnFactMask Facts) noexcept;
	[[nodiscard]] bool Exhaust(EHtnStatus Status, EHtnLimitKind Limit) noexcept;
	void Restore(const FHtnChoice& Choice) noexcept;
	void Push(const FHtnTaskRef& Task, FHtnDepth Depth) noexcept;
	void Publish(const FHtnPlanOutput& Output) noexcept;

	const FHtnDomain& Domain;
	FHtnWorkspace& Workspace;
	FHtnLimits Limits;
	FHtnFactMask Facts;
	FHtnResult Result;
	std::size_t AgendaCursor = FHtnAgendaNode::NoNode;
	std::size_t ArenaCount = 0;
	std::size_t ChoiceCount = 0;
	std::size_t StepCount = 0;
	std::size_t TraceCount = 0;
};
}
