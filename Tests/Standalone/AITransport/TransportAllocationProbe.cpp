#include "TransportAllocationProbe.h"

#include <cstdlib>
#include <cstdint>
#include <limits>
#include <new>

#if defined(_WIN32)
#include <malloc.h>
#endif

namespace
{
thread_local bool bTracking = false;
thread_local std::size_t Count = 0;

[[nodiscard]] void* Allocate(std::size_t Bytes)
{
	Count += bTracking ? 1 : 0;
	void* Memory = std::malloc(Bytes == 0 ? 1 : Bytes);
	if (!Memory)
	{
		std::abort();
	}
	return Memory;
}

[[nodiscard]] void* AllocateAligned(std::size_t Bytes, std::size_t Alignment)
{
	Count += bTracking ? 1 : 0;
#if defined(_WIN32)
	void* Memory = _aligned_malloc(Bytes == 0 ? 1 : Bytes, Alignment);
#else
	if (Bytes > std::numeric_limits<std::size_t>::max() - Alignment)
	{
		std::abort();
	}
	const std::size_t Rounded = ((Bytes == 0 ? 1 : Bytes) + Alignment - 1) / Alignment * Alignment;
	void* Memory = std::aligned_alloc(Alignment, Rounded);
#endif
	if (!Memory)
	{
		std::abort();
	}
	return Memory;
}

void FreeAligned(void* Memory) noexcept
{
#if defined(_WIN32)
	_aligned_free(Memory);
#else
	std::free(Memory);
#endif
}
}

void* operator new(std::size_t Bytes) { return Allocate(Bytes); }
void* operator new[](std::size_t Bytes) { return Allocate(Bytes); }
void operator delete(void* Memory) noexcept { std::free(Memory); }
void operator delete[](void* Memory) noexcept { std::free(Memory); }
void operator delete(void* Memory, std::size_t) noexcept { std::free(Memory); }
void operator delete[](void* Memory, std::size_t) noexcept { std::free(Memory); }
void* operator new(std::size_t Bytes, std::align_val_t Alignment) { return AllocateAligned(Bytes, static_cast<std::size_t>(Alignment)); }
void* operator new[](std::size_t Bytes, std::align_val_t Alignment) { return AllocateAligned(Bytes, static_cast<std::size_t>(Alignment)); }
void operator delete(void* Memory, std::align_val_t) noexcept { FreeAligned(Memory); }
void operator delete[](void* Memory, std::align_val_t) noexcept { FreeAligned(Memory); }
void operator delete(void* Memory, std::size_t, std::align_val_t) noexcept { FreeAligned(Memory); }
void operator delete[](void* Memory, std::size_t, std::align_val_t) noexcept { FreeAligned(Memory); }
void* operator new(std::size_t Bytes, const std::nothrow_t&) noexcept { return Allocate(Bytes); }
void* operator new[](std::size_t Bytes, const std::nothrow_t&) noexcept { return Allocate(Bytes); }
void operator delete(void* Memory, const std::nothrow_t&) noexcept { std::free(Memory); }
void operator delete[](void* Memory, const std::nothrow_t&) noexcept { std::free(Memory); }
void* operator new(std::size_t Bytes, std::align_val_t Alignment, const std::nothrow_t&) noexcept
{
	return AllocateAligned(Bytes, static_cast<std::size_t>(Alignment));
}
void* operator new[](std::size_t Bytes, std::align_val_t Alignment, const std::nothrow_t&) noexcept
{
	return AllocateAligned(Bytes, static_cast<std::size_t>(Alignment));
}
void operator delete(void* Memory, std::align_val_t, const std::nothrow_t&) noexcept { FreeAligned(Memory); }
void operator delete[](void* Memory, std::align_val_t, const std::nothrow_t&) noexcept { FreeAligned(Memory); }

namespace Nexus::AITransport::Tests::AllocationProbe
{
void Begin() noexcept { Count = 0; bTracking = true; }
std::size_t End() noexcept { bTracking = false; return Count; }
bool Calibrate() noexcept
{
	Begin();
	void* Ordinary = ::operator new(sizeof(std::uint64_t));
	void* Aligned = ::operator new(64, std::align_val_t{64});
	::operator delete(Ordinary);
	::operator delete(Aligned, std::align_val_t{64});
	return End() == 2;
}
}
