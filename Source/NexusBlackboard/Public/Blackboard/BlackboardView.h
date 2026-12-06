#pragma once

#include "Blackboard/BlackboardApi.h"
#include "Blackboard/Data/Enums/BlackboardAccessError.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace Nexus::Blackboard
{
class FBlackboardBoard;
class FBlackboardLayout;
enum class EBlackboardValueType : std::uint8_t;
struct FBlackboardInt32Batch;
struct FBlackboardKeyMetadata;
struct FBlackboardKeyReference;
template <typename T> class TBlackboardKey;

// Views borrow their layout and storage. The host excludes reads while a producer writes, initializes, or resets that storage.
class FBlackboardView
{
public:
	FBlackboardView() noexcept = default;
	[[nodiscard]] const FBlackboardLayout* GetLayout() const noexcept { return Layout; }

	// The bytes borrow the same storage as the view, bounded to its board stride and exact layout identity.
	[[nodiscard]] std::span<const std::byte> GetReadBytes(const FBlackboardLayout& Expected) const noexcept
	{
		return Layout == &Expected ? Bytes : std::span<const std::byte>{};
	}

	[[nodiscard]] NEXUSBLACKBOARD_API EBlackboardAccessError Read(
		const TBlackboardKey<bool>& Key, bool& OutValue) const noexcept;
	[[nodiscard]] NEXUSBLACKBOARD_API EBlackboardAccessError Read(
		const TBlackboardKey<std::int32_t>& Key, std::int32_t& OutValue) const noexcept;
	[[nodiscard]] NEXUSBLACKBOARD_API EBlackboardAccessError Read(
		const TBlackboardKey<float>& Key, float& OutValue) const noexcept;

	// Reads the same resolved key from consecutive boards that the host initialized with InLayout.
	// The output count determines how many boards to read. The output must lie outside the source pool.
	// The host keeps both buffers alive and excludes producers for the duration of the read.
	[[nodiscard]] static NEXUSBLACKBOARD_API EBlackboardAccessError ReadInt32Batch(
		const FBlackboardLayout& InLayout, const FBlackboardInt32Batch& Batch) noexcept;

private:
	friend class FBlackboardBoard;

	FBlackboardView(const FBlackboardLayout* InLayout, std::span<const std::byte> InBytes) noexcept
		: Layout(InLayout)
		, Bytes(InBytes)
	{
	}

	[[nodiscard]] EBlackboardAccessError ValidateKey(const FBlackboardKeyReference& Reference,
		EBlackboardValueType Type, const FBlackboardKeyMetadata*& OutMetadata) const noexcept;

	template <typename T>
	[[nodiscard]] EBlackboardAccessError ReadValue(const TBlackboardKey<T>& Key, T& OutValue) const noexcept;

	const FBlackboardLayout* Layout = nullptr;
	std::span<const std::byte> Bytes{};
};
}
