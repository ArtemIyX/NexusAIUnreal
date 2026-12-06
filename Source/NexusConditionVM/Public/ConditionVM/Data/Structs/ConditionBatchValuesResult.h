#pragma once

#include <cstddef>

namespace Nexus::ConditionVM
{
struct FConditionBatchValuesResult
{
	bool bHasValueCapacity = false;
	std::size_t FailureCount = 0;
};
}
