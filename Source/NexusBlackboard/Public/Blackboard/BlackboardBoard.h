#pragma once

#include "Blackboard/BlackboardApi.h"
#include "Blackboard/BlackboardView.h"
#include "Blackboard/Data/BlackboardTypes.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace Nexus::Blackboard
{
class FBlackboardLayout;

// The caller keeps each writable board span and its prepared layout alive while any board or view borrows them.
// Writable boards need non-overlapping storage. The host serializes all access to each board against writes and resets.
class FBlackboardBoard
{
public:
	// Copies defaults before publishing the stride-sized prefix. Failure preserves the binding and storage.
	// Previously obtained read-only views retain their original layout and span.
	[[nodiscard]] NEXUSBLACKBOARD_API EBlackboardAccessError Initialize(
		const FBlackboardLayout& InLayout, std::span<std::byte> Storage) noexcept;
	[[nodiscard]] NEXUSBLACKBOARD_API EBlackboardAccessError Reset() noexcept;
	[[nodiscard]] FBlackboardView GetView() const noexcept { return FBlackboardView{Layout, Bytes}; }

	[[nodiscard]] NEXUSBLACKBOARD_API EBlackboardAccessError Write(
		const TBlackboardKey<bool>& Key, FBlackboardWriterId Writer, bool Value) noexcept;
	[[nodiscard]] NEXUSBLACKBOARD_API EBlackboardAccessError Write(
		const TBlackboardKey<std::int32_t>& Key, FBlackboardWriterId Writer, std::int32_t Value) noexcept;
	// Float values must be finite. Use a separate Boolean key to indicate unavailable data.
	[[nodiscard]] NEXUSBLACKBOARD_API EBlackboardAccessError Write(
		const TBlackboardKey<float>& Key, FBlackboardWriterId Writer, float Value) noexcept;

	template <typename T, typename U>
	EBlackboardAccessError Write(const TBlackboardKey<T>& Key, FBlackboardWriterId Writer, U Value) noexcept = delete;

private:
	template <typename T>
	[[nodiscard]] EBlackboardAccessError WriteValue(
		const TBlackboardKey<T>& Key, FBlackboardWriterId Writer, T Value) noexcept;

	static void CopyDefaults(const FBlackboardLayout& Source, std::span<std::byte> Destination) noexcept;

	const FBlackboardLayout* Layout = nullptr;
	std::span<std::byte> Bytes{};
};
}
