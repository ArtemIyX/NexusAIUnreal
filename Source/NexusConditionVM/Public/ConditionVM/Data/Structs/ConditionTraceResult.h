#pragma once

#include "ConditionVM/Data/Structs/ConditionEvalDiagnostic.h"

namespace Nexus::ConditionVM
{
struct FConditionTraceResult
{
	FConditionEvalDiagnostic Diagnostic;
	FConditionInstructionIndex Written = 0;
	FConditionInstructionIndex Executed = 0;
	bool bIsTruncated = false;
};
}
