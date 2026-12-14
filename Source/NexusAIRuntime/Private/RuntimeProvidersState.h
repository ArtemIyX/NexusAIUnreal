#pragma once

#include "AIRuntime/RuntimeProviders.h"

namespace Nexus::AIRuntime
{
inline constexpr std::uint32_t NoProviderIndex = UINT32_MAX;
enum class EProviderSlotState : std::uint8_t { Free, Reserved, Pending, Terminal, Retired };
struct FProviderBindingSlot
{
	FProviderDescriptor Descriptor;
	std::uint64_t Generation = 1;
	std::uint64_t Incarnation = 0;
	std::uint64_t NextSequence = 1;
	std::uint32_t Data = NoProviderIndex;
	std::uint32_t Reservation = NoProviderIndex;
	bool bActive = false;
	bool bRetired = false;
};
struct FProviderTicketSlot
{
	EProviderSlotState State = EProviderSlotState::Free;
	std::uint64_t Generation = 1;
	std::uint64_t Nonce = 0;
	FProviderWireKey Key;
	FProviderPeerKey Peer;
	std::uint64_t Capability = 0;
	std::uint32_t RequestSchema = 0;
	std::uint32_t ResultSchema = 0;
	std::uint64_t Expiry = 0;
	std::uint32_t Data = NoProviderIndex;
	std::uint32_t InputBytes = 0;
	FProviderResult Result;
};
struct FProviderRetainedData
{
	FProviderDataLease Lease;
	std::uint64_t References = 0;
};
struct FProviderLedgerState
{
	FProviderLedgerConfig Config;
	FProviderCapacity Capacity;
	RuntimeSupport::FBuffer<FProviderBindingSlot> Bindings;
	RuntimeSupport::FBuffer<FProviderTicketSlot> Tickets;
	RuntimeSupport::FBuffer<FProviderRetainedData> Data;
	RuntimeSupport::FBuffer<std::byte> Inputs;
	RuntimeSupport::FBuffer<std::byte> Results;
	std::uint64_t Issuer = 0;
	std::uint64_t OwnerTick = 0;
	std::uint64_t NextNonce = 1;
	std::uint64_t RetainedBytes = 0;
	bool bStopped = false;

	[[nodiscard]] bool Outstanding() const noexcept;
	[[nodiscard]] bool ValidDescriptor(const FProviderDescriptor& Descriptor, const FProviderDataLease& LocalData) const noexcept;
	[[nodiscard]] EProviderStatus PlanData(const FProviderDataLease& Lease, std::uint32_t Releasing, std::uint32_t& Out) const noexcept;
	void AddData(std::uint32_t Index, const FProviderDataLease& Lease) noexcept;
	void DropData(std::uint32_t Index) noexcept;
	void FreeTicket(std::uint32_t Index, bool bAdvanceGeneration) noexcept;
	void AbortBinding(std::uint32_t Binding) noexcept;
	void Terminal(std::uint32_t Index, EProviderStatus Outcome, std::uint64_t Tick) noexcept;
	void RetireBinding(std::uint32_t Index, EProviderStatus Outcome) noexcept;
	[[nodiscard]] std::span<std::byte> Input(std::uint32_t Index) noexcept;
	[[nodiscard]] std::span<std::byte> Output(std::uint32_t Index) noexcept;
};
}
