#pragma once

#include <cstddef>

namespace Nexus::Scheduler
{
struct FSchedulerRequest;

struct FSchedulerCandidate
{
	const FSchedulerRequest* Request = nullptr;
	std::size_t DecisionIndex = 0;
	std::size_t SliceIndex = 0;
	bool bIsProtected = false;
	bool bIsAged = false;
};
}
