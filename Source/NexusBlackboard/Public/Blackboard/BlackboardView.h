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
struct FBlackboardKeyMetadata;
struct FBlackboardKeyReference;
template <typename T> class TBlackboardKey;

// Views borrow their layout and storage. The host excludes reads while a producer writes, initializes, or resets that storage.
class FBlackboardView
{
public:
	FBlackboardView() noexcept = default;

	[[nodiscard]] NEXUSBLACKBOARD_API EBlackboardAccessError Read(
		const TBlackboardKey<bool>& Key, bool& OutValue) const noexcept;
	[[nodiscard]] NEXUSBLACKBOARD_API EBlackboardAccessError Read(
		const TBlackboardKey<std::int32_t>& Key, std::int32_t& OutValue) const noexcept;
	[[nodiscard]] NEXUSBLACKBOARD_API EBlackboardAccessError Read(
		const TBlackboardKey<float>& Key, float& OutValue) const noexcept;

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
