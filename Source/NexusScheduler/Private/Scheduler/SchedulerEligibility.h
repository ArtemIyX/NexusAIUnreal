#pragma once

namespace Nexus::Scheduler
{
struct FSchedulerEligibility
{
	bool bIsDue = false;
	bool bIsProtected = false;
	bool bIsEnabled = false;
	bool bCanFitInitially = false;
};
}
