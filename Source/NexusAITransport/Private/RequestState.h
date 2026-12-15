#pragma once
#include "AITransport/RequestPorts.h"

#include <atomic>
#include <limits>

namespace Nexus::AITransport
{
enum class ERequestPhase : U64
{
	Free,
	Reserved,
	Queued,
	Owned,
	Terminal,
	Abandoned
};
inline constexpr U64 RequestPhaseBits = 4;
inline constexpr U64 RequestPhaseMask = (U64{1} << RequestPhaseBits) - 1;
inline constexpr U64 MaxRequestGeneration = (std::numeric_limits<U64>::max)() >> RequestPhaseBits;
[[nodiscard]] inline U64 RequestWord(U64 Generation, ERequestPhase Phase) noexcept
{
	return (Generation << RequestPhaseBits) | static_cast<U64>(Phase);
}
[[nodiscard]] inline ERequestPhase RequestPhase(U64 Word) noexcept
{
	return static_cast<ERequestPhase>(Word & RequestPhaseMask);
}
struct FRequestSlot
{
	std::atomic_uint64_t Control{0};
	FRequestMetadata Metadata;
	U32 PayloadBytes = 0;
	std::array<std::byte, MaxInlinePayloadBytes> Payload{};
	FSnapshotLease InputSnapshot;
	U32 SnapshotClonesTaken = 0;
	std::optional<U64> CancelTick;
	bool bTraceReserved = false;
	FRequestReply Reply;
	bool Transition(U64 Generation, ERequestPhase From, ERequestPhase To, std::memory_order Order) noexcept
	{
		auto Expected = RequestWord(Generation, From);
		return Control.compare_exchange_strong(Expected, RequestWord(Generation, To), Order);
	}
};
using FRequestQueue = TSpscChannel<FRequestTicket, 0>;
struct FRequestState
{
	FRequestLimits Limits;
	FRequestBinding Binding;
	RuntimeSupport::FBuffer<FRequestSlot> Slots;
	RuntimeSupport::FBuffer<FSnapshotLease> SnapshotClones;
	FRequestQueue Requests;
	FRequestQueue Cancels;
	FRequestQueue Replies;
	std::atomic_uint32_t Outstanding{0};
	std::atomic_uint32_t Records{0};
	bool bRolesOpened = false;
	std::atomic_bool bServerClosed{false};
	auto Bank(Size Index) noexcept
	{
		const Size CloneCount = Limits.InputSnapshotClones;
		return std::span<FSnapshotLease>(SnapshotClones.data(), SnapshotClones.size())
			.subspan(Index * CloneCount, CloneCount);
	}
	void DropInput(Size Index) noexcept
	{
		Slots[Index].InputSnapshot.Reset();
		for (auto& Clone : Bank(Index))
		{
			Clone.Reset();
		}
	}
};
#if defined(NEXUS_TRANSPORT_TEST_SEAMS)
namespace Tests
{
struct FRequestPublicationSeam
{
	std::atomic_bool Enabled{false};
	std::atomic_bool Reached{false};
	std::atomic_bool Release{false};
	void Pause() noexcept
	{
		if (!Enabled.load(std::memory_order_acquire))
		{
			return;
		}
		Reached.store(true, std::memory_order_release);
		Reached.notify_all();
		Release.wait(false, std::memory_order_acquire);
	}
};
extern FRequestPublicationSeam RequestBeforePublish, RequestPublished, ReplyPublished;
}
#endif
}
