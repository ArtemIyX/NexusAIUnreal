#pragma once

#include "NexusRuntimeSupport/FallibleAllocation.h"

namespace Nexus::RuntimeSupport
{
class FAllocationFailureScope
{
public:
	explicit FAllocationFailureScope(const std::size_t AllocationsBeforeFailure) noexcept
		: Previous(FFallibleAllocation::SetFailureCountdown(AllocationsBeforeFailure))
	{
	}

	~FAllocationFailureScope() { static_cast<void>(FFallibleAllocation::SetFailureCountdown(Previous)); }

	FAllocationFailureScope(const FAllocationFailureScope&) = delete;
	FAllocationFailureScope& operator=(const FAllocationFailureScope&) = delete;

private:
	const std::size_t Previous;
};
}
