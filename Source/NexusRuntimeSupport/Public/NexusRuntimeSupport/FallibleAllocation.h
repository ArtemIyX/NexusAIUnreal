#pragma once

#if defined(NEXUS_RUNTIME_SUPPORT_UNREAL) && NEXUS_RUNTIME_SUPPORT_UNREAL
#include "HAL/Platform.h"
#else
#define NEXUSRUNTIMESUPPORT_API
#endif

#include <cstddef>

namespace Nexus::RuntimeSupport
{
class FFallibleAllocation
{
public:
	[[nodiscard]] static NEXUSRUNTIMESUPPORT_API void* TryAllocate(std::size_t Bytes, std::size_t Alignment) noexcept;
	static NEXUSRUNTIMESUPPORT_API void Free(void* Address, std::size_t Alignment) noexcept;
	[[nodiscard]] static NEXUSRUNTIMESUPPORT_API std::size_t AllocationAttempts() noexcept;

private:
	friend class FAllocationFailureScope;

	[[nodiscard]] static NEXUSRUNTIMESUPPORT_API std::size_t SetFailureCountdown(std::size_t Count) noexcept;
	[[nodiscard]] static bool ConsumeAllocation() noexcept;
	[[nodiscard]] static void* TryAllocateAligned(std::size_t Bytes, std::size_t Alignment) noexcept;

	static const std::size_t NoFailure;
	static thread_local std::size_t AllocationsBeforeFailure;
	static thread_local std::size_t Attempts;
};
}
