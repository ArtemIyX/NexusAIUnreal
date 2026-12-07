#pragma once

#include "SchedulerSimdTypes.h"

namespace Nexus::Scheduler
{
struct FSchedulerEligibilityMasks
{
	FSchedulerLaneMask Due = 0;
	FSchedulerLaneMask Fits = 0;
};
}
