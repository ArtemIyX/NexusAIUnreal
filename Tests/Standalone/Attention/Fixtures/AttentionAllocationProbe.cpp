#include "AttentionAllocationProbe.h"

#include <cstdlib>
#include <limits>
#include <new>
#if defined(_WIN32)
#include <malloc.h>
#endif

namespace Nexus::Attention::Tests
{
std::atomic<std::size_t> FAttentionAllocationProbe::Count{0};

std::size_t FAttentionAllocationProbe::GetCount() noexcept
{
	return Count.load(std::memory_order_relaxed);
}

bool FAttentionAllocationProbe::Calibrate()
{
	constexpr std::align_val_t Alignment{64};
	const std::size_t Before = GetCount();
	void* const Normal = ::operator new(sizeof(char));
	void* const Aligned = ::operator new(sizeof(char), Alignment);
	::operator delete(Normal);
	::operator delete(Aligned, Alignment);
	return GetCount() == Before + 2;
}

void* FAttentionAllocationProbe::Allocate(const std::size_t Bytes)
{
	void* const Pointer = std::malloc(Bytes == 0 ? 1 : Bytes);
	if (Pointer == nullptr)
	{
		throw std::bad_alloc();
	}
	Count.fetch_add(1, std::memory_order_relaxed);
	return Pointer;
}

void* FAttentionAllocationProbe::AllocateAligned(const std::size_t Bytes, const std::size_t Alignment)
{
#if defined(_WIN32)
	void* const Pointer = _aligned_malloc(Bytes == 0 ? 1 : Bytes, Alignment);
#else
	const std::size_t Remainder = Bytes % Alignment;
	const std::size_t Padding = Remainder == 0 ? 0 : Alignment - Remainder;
	if (Bytes > (std::numeric_limits<std::size_t>::max)() - Padding)
	{
		throw std::bad_alloc();
	}
	const std::size_t Rounded = Bytes + Padding;
	void* const Pointer = std::aligned_alloc(Alignment, Rounded == 0 ? Alignment : Rounded);
#endif
	if (Pointer == nullptr)
	{
		throw std::bad_alloc();
	}
	Count.fetch_add(1, std::memory_order_relaxed);
	return Pointer;
}

void FAttentionAllocationProbe::FreeAligned(void* const Pointer) noexcept
{
#if defined(_WIN32)
	_aligned_free(Pointer);
#else
	std::free(Pointer);
#endif
}
}

void* operator new(const std::size_t Bytes)
{
	return Nexus::Attention::Tests::FAttentionAllocationProbe::Allocate(Bytes);
}

void* operator new[](const std::size_t Bytes)
{
	return Nexus::Attention::Tests::FAttentionAllocationProbe::Allocate(Bytes);
}

void* operator new(const std::size_t Bytes, const std::align_val_t Alignment)
{
	return Nexus::Attention::Tests::FAttentionAllocationProbe::AllocateAligned(
		Bytes, static_cast<std::size_t>(Alignment));
}

void* operator new[](const std::size_t Bytes, const std::align_val_t Alignment)
{
	return Nexus::Attention::Tests::FAttentionAllocationProbe::AllocateAligned(
		Bytes, static_cast<std::size_t>(Alignment));
}

void operator delete(void* const Pointer) noexcept
{
	std::free(Pointer);
}

void operator delete[](void* const Pointer) noexcept
{
	std::free(Pointer);
}

void operator delete(void* const Pointer, const std::size_t) noexcept
{
	std::free(Pointer);
}

void operator delete[](void* const Pointer, const std::size_t) noexcept
{
	std::free(Pointer);
}

void operator delete(void* const Pointer, const std::align_val_t) noexcept
{
	Nexus::Attention::Tests::FAttentionAllocationProbe::FreeAligned(Pointer);
}

void operator delete[](void* const Pointer, const std::align_val_t) noexcept
{
	Nexus::Attention::Tests::FAttentionAllocationProbe::FreeAligned(Pointer);
}

void operator delete(void* const Pointer, const std::size_t, const std::align_val_t) noexcept
{
	Nexus::Attention::Tests::FAttentionAllocationProbe::FreeAligned(Pointer);
}

void operator delete[](void* const Pointer, const std::size_t, const std::align_val_t) noexcept
{
	Nexus::Attention::Tests::FAttentionAllocationProbe::FreeAligned(Pointer);
}
