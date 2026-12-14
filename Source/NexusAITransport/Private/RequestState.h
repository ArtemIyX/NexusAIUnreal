#pragma once

#include "AITransport/RequestPorts.h"
#include <atomic>

namespace Nexus::AITransport
{
enum class ERequestPhase : std::uint64_t
{
	Free, Reserved, Queued, Owned, Terminal, Abandoned
};
inline constexpr std::uint64_t RequestPhaseBits = 4;
inline constexpr std::uint64_t RequestPhaseMask = (1ULL << RequestPhaseBits) - 1;
inline constexpr std::uint64_t MaxRequestGeneration = (std::numeric_limits<std::uint64_t>::max)() >> RequestPhaseBits;
[[nodiscard]] inline std::uint64_t RequestWord(std::uint64_t Generation, ERequestPhase Phase) noexcept
{
	return (Generation << RequestPhaseBits) | static_cast<std::uint64_t>(Phase);
}
[[nodiscard]] inline ERequestPhase RequestPhase(std::uint64_t Word) noexcept
{
	return static_cast<ERequestPhase>(Word & RequestPhaseMask);
}
struct FRequestSlot
{
	std::atomic_uint64_t Control{0};
	FRequestMetadata Metadata;
	std::uint32_t PayloadBytes = 0;
	std::array<std::byte, MaxInlinePayloadBytes> Payload{};
	FSnapshotLease InputSnapshot;
	std::uint32_t SnapshotClonesTaken = 0;
	std::optional<std::uint64_t> CancelTick;
	bool bTraceReserved = false;
	FRequestReply Reply;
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
		if (Enabled.load(std::memory_order_acquire))
		{
			Reached.store(true, std::memory_order_release);
			Reached.notify_all();
			while (!Release.load(std::memory_order_acquire))
			{
				Release.wait(false, std::memory_order_acquire);
			}
		}
	}
};
extern FRequestPublicationSeam RequestBeforePublish;
extern FRequestPublicationSeam RequestPublished;
extern FRequestPublicationSeam ReplyPublished;
}
#endif

[[nodiscard]] std::uint64_t NextRequestFlow() noexcept;
[[nodiscard]] bool MatchesTicket(const FRequestState& State, FRequestTicket Ticket) noexcept;
[[nodiscard]] bool ReserveRequestCredit(std::atomic_uint32_t& Count, std::uint32_t Limit) noexcept;
void CloseRequestIngress(FRequestState& State) noexcept;
void ClearRequestLeases(FRequestState& State) noexcept;
void ClearRequestCloneBank(FRequestState& State, std::size_t Slot) noexcept;
}
