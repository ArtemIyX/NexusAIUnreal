#include "Htn/HtnPlanner.h"
#include "Htn/HtnDomain.h"
#include "HtnInsights.h"
#include "HtnPlannerSearch.h"

namespace Nexus::HTN
{
FHtnResult FHtnPlanner::Plan(const FHtnDomain& Domain, const FHtnRequest& Request, FHtnWorkspace& Workspace,
	const FHtnPlanOutput& Output) noexcept
{
	NEXUSHTN_CPU_SCOPE(NexusHTN_Plan);

	if (!Domain.IsPrepared() || !Domain.IsValidTask(Request.Root)
		|| (Request.InitialFacts & ~Domain.GetAllowedFacts()) != 0 || Request.Limits.MaxDepth == 0
		|| Request.Limits.MaxDepth > HtnHardMaxDepth)
	{
		FHtnResult Result;
		Result.Status = EHtnStatus::InvalidRequest;
		return Result;
	}
	FHtnPlannerSearch Search(Domain, Request, Workspace);
	return Search.Run(Request.Root, Output);
}
}
