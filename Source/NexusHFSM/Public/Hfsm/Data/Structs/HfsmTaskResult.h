#pragma once

#include "Hfsm/Data/Enums/HfsmTaskStatus.h"
#include "Hfsm/HfsmTypes.h"

// WakeMask is nonzero only for Waiting. The runtime treats a malformed result as task failure.
struct FHfsmTaskResult
{
	EHfsmTaskStatus Status = EHfsmTaskStatus::Running;
	FHfsmEventMask WakeMask = 0;
};
