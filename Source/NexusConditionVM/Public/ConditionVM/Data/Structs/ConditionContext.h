#pragma once

#include "Blackboard/BlackboardView.h"
#include "ConditionVM/Data/ConditionTypes.h"

namespace Nexus::ConditionVM
{
struct FConditionContext
{
	Blackboard::FBlackboardView Agent;
	Blackboard::FBlackboardView Squad;
	FConditionEventMask PendingEvents = 0;
};
}
