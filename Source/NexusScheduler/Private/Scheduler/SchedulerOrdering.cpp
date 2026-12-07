#include "Scheduler/Scheduler.h"
#include "SchedulerCandidate.h"
#include "Scheduler/Data/Structs/FSchedulerDecision.h"
#include "Scheduler/Data/Structs/FSchedulerRequest.h"

namespace Nexus::Scheduler
{
bool FScheduler::SortByAdmissionOrder(const FSchedulerCandidate& First, const FSchedulerCandidate& Second) noexcept
{
	const FSchedulerRequest& Left = *First.Request;
	const FSchedulerRequest& Right = *Second.Request;
	if (Left.WorkClass != Right.WorkClass)
	{
		return Left.WorkClass < Right.WorkClass;
	}
	if (Left.BasePriority != Right.BasePriority)
	{
		return Left.BasePriority > Right.BasePriority;
	}
	return Left.WorkId < Right.WorkId;
}

bool FScheduler::SortByWorkId(const FSchedulerDecision& First, const FSchedulerDecision& Second) noexcept
{
	return First.WorkId < Second.WorkId;
}
}
