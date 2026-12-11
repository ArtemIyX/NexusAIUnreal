#include "NexusRuntimeSupport/FallibleAllocation.h"

#include <bit>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>

namespace Nexus::RuntimeSupport
{
#if !defined(UE_BUILD_SHIPPING) || !UE_BUILD_SHIPPING
const std::size_t FFallibleAllocation::NoFailure = std::numeric_limits<std::size_t>::max();
thread_local std::size_t FFallibleAllocation::AllocationsBeforeFailure = NoFailure;
thread_local std::size_t FFallibleAllocation::Attempts = 0;
#endif

void* FFallibleAllocation::TryAllocate(const std::size_t Bytes, const std::size_t Alignment) noexcept
{
	if (Bytes == 0 || !std::has_single_bit(Alignment))
	{
		return nullptr;
	}
#if !defined(UE_BUILD_SHIPPING) || !UE_BUILD_SHIPPING
	if (!ConsumeAllocation())
	{
		return nullptr;
	}
#endif
	if (Alignment <= alignof(std::max_align_t))
	{
		return std::malloc(Bytes);
	}
	return TryAllocateAligned(Bytes, Alignment);
}

void FFallibleAllocation::Free(void* const Address, const std::size_t Alignment) noexcept
{
	if (Address == nullptr || Alignment <= alignof(std::max_align_t))
	{
		std::free(Address);
		return;
	}
	void* Allocation = nullptr;
	std::memcpy(&Allocation, static_cast<std::byte*>(Address) - sizeof(void*), sizeof(Allocation));
	std::free(Allocation);
}

std::size_t FFallibleAllocation::AllocationAttempts() noexcept
{
#if !defined(UE_BUILD_SHIPPING) || !UE_BUILD_SHIPPING
	return Attempts;
#else
	return 0;
#endif
}

std::size_t FFallibleAllocation::SetFailureCountdown(const std::size_t Count) noexcept
{
#if !defined(UE_BUILD_SHIPPING) || !UE_BUILD_SHIPPING
	return std::exchange(AllocationsBeforeFailure, Count);
#else
	return Count;
#endif
}

#if !defined(UE_BUILD_SHIPPING) || !UE_BUILD_SHIPPING
bool FFallibleAllocation::ConsumeAllocation() noexcept
{
	++Attempts;
	if (AllocationsBeforeFailure == NoFailure)
	{
		return true;
	}
	if (AllocationsBeforeFailure == 0)
	{
		return false;
	}
	--AllocationsBeforeFailure;
	return true;
}
#endif

void* FFallibleAllocation::TryAllocateAligned(const std::size_t Bytes, const std::size_t Alignment) noexcept
{
	const std::size_t Padding = Alignment - 1 + sizeof(void*);
	if (Bytes > std::numeric_limits<std::size_t>::max() - Padding)
	{
		return nullptr;
	}
	void* const Allocation = std::malloc(Bytes + Padding);
	if (Allocation == nullptr)
	{
		return nullptr;
	}
	void* Address = static_cast<std::byte*>(Allocation) + sizeof(void*);
	std::size_t Space = Bytes + Padding - sizeof(void*);
	if (std::align(Alignment, Bytes, Address, Space) == nullptr)
	{
		std::free(Allocation);
		return nullptr;
	}
	std::memcpy(static_cast<std::byte*>(Address) - sizeof(void*), &Allocation, sizeof(Allocation));
	return Address;
}
}
