#pragma once

#include "Htn/HtnTypes.h"

#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::HTN
{
struct FHtnGuardMasks
{
	RuntimeSupport::FBuffer<FHtnFactMask> Care;
	RuntimeSupport::FBuffer<FHtnFactMask> Expected;
	bool bHasAvx2 = false;
};
} // namespace Nexus::HTN
