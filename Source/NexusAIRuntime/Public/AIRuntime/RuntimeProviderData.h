#pragma once

#include "AIRuntime/RuntimeApi.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

#include <array>
#include <span>

namespace Nexus::AIRuntime
{
enum class EProviderStatus : std::uint8_t
{
	Ready, Pending, Unsupported, Unavailable, Full, Expired, Cancelled, Replaced, Stopped,
	StaleBinding, StaleTicket, StaleRevision, Invalid, Busy, AllocationFailure, CapacityExceeded,
	IdentityExhausted, Failed, Empty
};
inline constexpr std::size_t MaxProviderRevisionBytes = 64;
inline constexpr std::size_t DefaultProviderDataBytes = 1024 * 1024;
struct FProviderCapacity
{
	std::uint64_t ReservedBytes = 0;
	std::uint64_t AllocationCount = 0;
	bool operator==(const FProviderCapacity&) const = default;
};
class FProviderData;
using FProviderDataLease = RuntimeSupport::TShared<const FProviderData>;

// Factory-owned bytes only. Acquired caller leases have independent lifetime and caller-side memory accounting.
class NEXUSAIRUNTIME_API FProviderData final
{
	struct FConstructionToken { private: friend class FProviderData; FConstructionToken() noexcept = default; };
public:
	explicit FProviderData(FConstructionToken) noexcept {}
	[[nodiscard]] static EProviderStatus Measure(std::uint32_t InSchema, std::span<const std::byte> InRevision,
		std::span<const std::byte> InBytes, FProviderCapacity& Out, std::uint64_t MaxBytes = DefaultProviderDataBytes) noexcept;
	[[nodiscard]] static EProviderStatus Prepare(std::uint32_t InSchema, std::span<const std::byte> InRevision,
		std::span<const std::byte> InBytes, FProviderDataLease& Out, std::uint64_t MaxBytes = DefaultProviderDataBytes) noexcept;
	[[nodiscard]] std::uint32_t GetSchema() const noexcept { return Schema; }
	[[nodiscard]] std::span<const std::byte> GetRevision() const noexcept { return std::span{Revision}.first(RevisionBytes); }
	[[nodiscard]] std::span<const std::byte> GetBytes() const noexcept { return {Bytes.data(), Bytes.size()}; }
	[[nodiscard]] std::uint64_t GetRetainedBytes() const noexcept;
private:
	std::uint32_t Schema = 0;
	std::array<std::byte, MaxProviderRevisionBytes> Revision{};
	std::size_t RevisionBytes = 0;
	RuntimeSupport::FBuffer<std::byte> Bytes;
};
}
