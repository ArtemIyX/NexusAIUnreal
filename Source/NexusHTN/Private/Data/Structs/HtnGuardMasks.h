#pragma once

#include "Htn/HtnTypes.h"

#include <vector>

namespace Nexus::HTN
{
struct FHtnGuardMasks
{
	std::vector<FHtnFactMask> Care;
	std::vector<FHtnFactMask> Expected;
	bool bHasAvx2 = false;
};
}
