#pragma once

#include "AITransport/SnapshotStore.h"

#include <atomic>
#include <limits>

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
	static constexpr std::uint64_t Writing = (std::numeric_limits<std::uint64_t>::max)();
	static constexpr std::uint32_t MaxCasAttempts = 8;
	FSnapshotConfig Config;
	RuntimeSupport::FBuffer<FSnapshotSlot> Slots;
	RuntimeSupport::FBuffer<std::byte> Bytes;
	std::atomic_uint64_t LatestState{0};
	std::atomic_uint64_t LeaseCount{0};
	std::uint64_t PoolIdentity = 0;
	std::uint64_t LastRevision = 0;
	[[nodiscard]] static std::uint64_t AcquirePoolIdentity() noexcept;
	[[nodiscard]] ETransportStatus ReserveLease() noexcept;
	[[nodiscard]] ETransportStatus Pin(std::uint32_t Index) noexcept;
	void ReleaseLease() noexcept { LeaseCount.fetch_sub(1, std::memory_order_release); }
	void Unpin(std::uint32_t Index) noexcept { Slots[Index].Pins.fetch_sub(1, std::memory_order_acq_rel); }
	[[nodiscard]] std::span<const std::byte> ReadBytes(std::uint32_t Index) const noexcept
	{
		const std::size_t ByteCount = Slots[Index].ByteCount;
		if (ByteCount == 0)
		{
			return {};
		}
		return std::span<const std::byte>(Bytes.data(), Bytes.size()).subspan(Index * Config.MaxBytes, ByteCount);
	}
};
}
