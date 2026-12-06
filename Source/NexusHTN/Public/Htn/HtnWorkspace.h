#pragma once

#include "Htn/Data/Structs/HtnMethodTraceEntry.h"
#include "Htn/Data/Structs/HtnPlanStep.h"
#include "Htn/Data/Structs/HtnWorkspaceLimits.h"
#include "Htn/HtnApi.h"

#include <vector>

namespace Nexus::HTN
{
class FHtnPlannerSearch;
struct FHtnAgendaNode;
struct FHtnChoice;

class FHtnWorkspace
{
public:
	explicit NEXUSHTN_API FHtnWorkspace(const FHtnWorkspaceLimits& InLimits);
	NEXUSHTN_API ~FHtnWorkspace();
	FHtnWorkspace(const FHtnWorkspace&) = delete;
	FHtnWorkspace& operator=(const FHtnWorkspace&) = delete;

	[[nodiscard]] FHtnWorkspaceLimits GetLimits() const noexcept { return Limits; }

private:
	friend class FHtnPlannerSearch;

	FHtnWorkspaceLimits Limits;
	std::vector<FHtnAgendaNode> Agenda;
	std::vector<FHtnChoice> Choices;
	std::vector<FHtnPlanStep> Steps;
	std::vector<FHtnMethodTraceEntry> Trace;
};
}
