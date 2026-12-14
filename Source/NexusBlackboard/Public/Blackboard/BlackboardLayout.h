#pragma once

#include "Blackboard/BlackboardApi.h"
#include "Blackboard/BlackboardKey.h"
#include "Blackboard/Data/Enums/BlackboardAccessError.h"
#include "Blackboard/Data/Structs/BlackboardKeyMetadata.h"
#include "Blackboard/Data/Structs/BlackboardLayoutDefinition.h"
#include "Blackboard/Data/Structs/BlackboardLayoutDiagnostic.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

#include <cstddef>
#include <span>
#include <string_view>

namespace Nexus::Blackboard
{
struct FBlackboardPreparation
{
	std::size_t ReservedBytes = 0;
	std::size_t AllocationCount = 0;
};

// Keep the sealed layout alive at a stable address for all boards, views, and resolved keys that use it.
class FBlackboardLayout
{
public:
	NEXUSBLACKBOARD_API FBlackboardLayout();
	NEXUSBLACKBOARD_API ~FBlackboardLayout();
	FBlackboardLayout(const FBlackboardLayout&) = delete;
	FBlackboardLayout& operator=(const FBlackboardLayout&) = delete;
	FBlackboardLayout(FBlackboardLayout&&) = delete;
	FBlackboardLayout& operator=(FBlackboardLayout&&) = delete;

	[[nodiscard]] static NEXUSBLACKBOARD_API FBlackboardLayoutDiagnostic MeasurePreparation(
		const FBlackboardLayoutDefinition& Definition, FBlackboardPreparation& OutPreparation) noexcept;
	[[nodiscard]] NEXUSBLACKBOARD_API std::size_t GetPreparedStorageBytes() const noexcept;

	// May allocate. Failure leaves the layout unprepared, or preserves the existing sealed layout.
	[[nodiscard]] NEXUSBLACKBOARD_API FBlackboardLayoutDiagnostic Prepare(
		const FBlackboardLayoutDefinition& Definition) noexcept;
	[[nodiscard]] bool IsPrepared() const noexcept { return bIsPrepared; }
	[[nodiscard]] EBlackboardKind GetKind() const noexcept { return Kind; }
	[[nodiscard]] FBlackboardSize GetStride() const noexcept { return Stride; }
	[[nodiscard]] FBlackboardLayoutHash GetHash() const noexcept { return Hash; }
	[[nodiscard]] std::span<const FBlackboardKeyMetadata> GetKeys() const noexcept { return Keys; }
	[[nodiscard]] std::span<const std::byte> GetDefaultBytes() const noexcept { return DefaultBytes; }
	[[nodiscard]] NEXUSBLACKBOARD_API const FBlackboardKeyMetadata* GetKey(FBlackboardKeyId Id) const noexcept;
	[[nodiscard]] NEXUSBLACKBOARD_API const FBlackboardKeyMetadata* FindKey(std::string_view Name) const noexcept;

	// Failed resolution preserves the caller's previous key.
	[[nodiscard]] NEXUSBLACKBOARD_API EBlackboardAccessError Resolve(
		std::string_view Name, TBlackboardKey<bool>& OutKey) const noexcept;
	[[nodiscard]] NEXUSBLACKBOARD_API EBlackboardAccessError Resolve(
		std::string_view Name, TBlackboardKey<std::int32_t>& OutKey) const noexcept;
	[[nodiscard]] NEXUSBLACKBOARD_API EBlackboardAccessError Resolve(
		std::string_view Name, TBlackboardKey<float>& OutKey) const noexcept;

private:
	template <typename T>
	[[nodiscard]] EBlackboardAccessError ResolveKey(std::string_view Name, TBlackboardKey<T>& OutKey) const noexcept;

	[[nodiscard]] static FBlackboardLayoutDiagnostic ValidateKey(
		const FBlackboardKeyDefinition& Key, FBlackboardKeyId Index) noexcept;
	[[nodiscard]] static EBlackboardLayoutError ValidateDefault(const FBlackboardKeyDefinition& Key) noexcept;

	[[nodiscard]] static bool SortsBefore(
		const FBlackboardKeyMetadata& Left, const FBlackboardKeyMetadata& Right) noexcept;
	[[nodiscard]] static std::size_t PackKeys(
		std::span<FBlackboardKeyMetadata> PackedKeys, std::size_t StrideLimit) noexcept;
	[[nodiscard]] static FBlackboardLayoutDiagnostic BuildNameIndex(
		std::span<const FBlackboardKeyMetadata> PackedKeys, RuntimeSupport::FBuffer<FBlackboardKeyId>& OutIndex) noexcept;

	RuntimeSupport::FBuffer<FBlackboardKeyMetadata> Keys;
	RuntimeSupport::FBuffer<FBlackboardKeyId> NameIndex;
	RuntimeSupport::FBuffer<std::byte> DefaultBytes;
	RuntimeSupport::FBuffer<char> Names;
	EBlackboardKind Kind = EBlackboardKind::Agent;
	FBlackboardSize Stride = 0;
	FBlackboardLayoutHash Hash = 0;
	bool bIsPrepared = false;
};
}
