#pragma once

#include "AITransport/SnapshotTypes.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

namespace Nexus::AITransport
{
struct FSnapshotSlot
{
	std::atomic_uint64_t Pins{0};
	std::uint64_t Revision = 0;
	std::uint32_t Schema = 0;
	std::size_t ByteCount = 0;
};

struct FSnapshotState
{
	static constexpr std::uint64_t ClosedBit = std::uint64_t{1} << 63;
	static constexpr std::uint64_t Writing = std::numeric_limits<std::uint64_t>::max();
	static constexpr std::uint32_t MaxCasAttempts = 8;

	[[nodiscard]] ETransportStatus ReserveLease() noexcept;
	void ReleaseLease() noexcept;
	[[nodiscard]] ETransportStatus Pin(std::uint32_t Index) noexcept;
	void Unpin(std::uint32_t Index) noexcept;
	[[nodiscard]] std::span<const std::byte> ReadBytes(std::uint32_t Index) const noexcept;
	[[nodiscard]] static std::uint64_t AcquirePoolIdentity() noexcept;

	FSnapshotConfig Config;
	RuntimeSupport::FBuffer<FSnapshotSlot> Slots;
	RuntimeSupport::FBuffer<std::byte> Bytes;
	std::atomic_uint64_t LatestState{0};
	std::atomic_uint64_t LeaseCount{0};
	std::uint64_t PoolIdentity = 0;
	std::uint64_t LastRevision = 0;
};
}
