#pragma once

#include "Blackboard/BlackboardKey.h"
#include "ConditionVM/Data/Structs/ConditionContext.h"
#include "ConditionVM/Data/Structs/ConditionLayoutBindings.h"

namespace Nexus::ConditionVM::Tests
{
struct FConditionVMBenchmarkInputs
{
	FConditionContext Context;
	FConditionLayoutBindings Layouts;
	Blackboard::TBlackboardKey<bool> AgentFlag;
	Blackboard::TBlackboardKey<bool> SquadFlag;
	Blackboard::TBlackboardKey<float> AgentWeight;
	Blackboard::TBlackboardKey<float> SquadWeight;
};
}
