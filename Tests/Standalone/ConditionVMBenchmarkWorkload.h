#pragma once

#include "ConditionVM/Data/Structs/ConditionLayoutBindings.h"
#include "ConditionVM/Data/Structs/ConditionProgramDefinition.h"

namespace Nexus::ConditionVM::Tests
{
struct FConditionVMBenchmarkWorkload
{
	const char* Name;
	FConditionProgramDefinition Definition;
	FConditionLayoutBindings Bindings;
	FConditionEventMask PendingEvents;
	FConditionInstructionIndex ExpectedSteps;
};
}
