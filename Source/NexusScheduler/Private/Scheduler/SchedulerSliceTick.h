#pragma once

#include "SchedulerCadenceParams.h"

namespace Nexus::Scheduler
{
struct FSchedulerSliceTick
{
	FSchedulerCadenceParams Base;
	FSchedulerCadenceParams Optional;
	FSchedulerOwnerId Salt = 0;
	bool bIsProtected = false;
	bool bIsOptionalEnabled = true;
};
}
