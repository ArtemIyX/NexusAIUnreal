#pragma once

#include <atomic>
#include <cstddef>

namespace Nexus::Attention::Tests
{
class FAttentionAllocationProbe
{
public:
	[[nodiscard]] static std::size_t GetCount() noexcept;
	[[nodiscard]] static bool Calibrate();
	[[nodiscard]] static void* Allocate(std::size_t Bytes);
	[[nodiscard]] static void* AllocateAligned(std::size_t Bytes, std::size_t Alignment);
	static void FreeAligned(void* Pointer) noexcept;

private:
	static std::atomic<std::size_t> Count;
};
}
