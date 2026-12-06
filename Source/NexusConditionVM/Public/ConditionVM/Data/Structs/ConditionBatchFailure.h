#pragma once

#include "ConditionVM/Data/Structs/ConditionEvalDiagnostic.h"

#include <cstddef>

namespace Nexus::ConditionVM
{
struct FConditionBatchFailure
{
	std::size_t Lane = 0;
	FConditionEvalDiagnostic Diagnostic;
};
}
