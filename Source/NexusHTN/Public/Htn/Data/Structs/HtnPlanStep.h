#pragma once

#include "Htn/HtnTypes.h"

namespace Nexus::HTN
{
struct FHtnPlanStep
{
	FHtnTaskId Primitive = InvalidHtnIndex;
	FHtnOperatorId OperatorId = InvalidHtnIndex;
	FHtnPayloadId PayloadId = 0;

	[[nodiscard]] bool operator==(const FHtnPlanStep&) const = default;
};
}
