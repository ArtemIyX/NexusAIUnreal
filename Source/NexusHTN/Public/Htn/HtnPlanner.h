#pragma once

#include "Htn/Data/Structs/HtnPlanOutput.h"
#include "Htn/Data/Structs/HtnRequest.h"
#include "Htn/Data/Structs/HtnResult.h"
#include "Htn/HtnApi.h"

namespace Nexus::HTN
{
class FHtnDomain;
class FHtnWorkspace;

class FHtnPlanner
{
public:
	// Synchronous and allocation-free. Use an exclusively owned workspace and disjoint input
	// and output storage. Both output spans are written only after a complete plan is found.
	[[nodiscard]] static NEXUSHTN_API FHtnResult Plan(const FHtnDomain& Domain, const FHtnRequest& Request,
		FHtnWorkspace& Workspace, const FHtnPlanOutput& Output) noexcept;
};
}
