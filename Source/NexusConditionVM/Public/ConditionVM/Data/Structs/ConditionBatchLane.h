#pragma once

#include "ConditionVM/Data/Structs/ConditionEvalDiagnostic.h"

namespace Nexus::ConditionVM
{
template <typename T> struct FConditionBatchLane
{
	T Value{};
	FConditionEvalDiagnostic Diagnostic;
};
}
