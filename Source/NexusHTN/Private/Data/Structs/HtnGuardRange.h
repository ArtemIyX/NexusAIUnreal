#pragma once

#include "Htn/HtnTypes.h"

namespace Nexus::HTN
{
struct FHtnGuardRange
{
	const FHtnFactMask* Care;
	const FHtnFactMask* Expected;
	FHtnIndex Count;
};
}
