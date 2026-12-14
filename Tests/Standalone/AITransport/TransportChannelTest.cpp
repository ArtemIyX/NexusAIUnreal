#include "AITransport/SpscChannel.h"
#include "TransportAllocationProbe.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <barrier>
#include <cstdio>
#include <limits>
#include <string_view>
#include <thread>

namespace Nexus::AITransport::Tests
{
struct FChannelTestAccess
{
	template <typename T> using TReservation = typename T::FReservation;
	template <typename T> [[nodiscard]] static ETransportStatus Copy(T& Channel, const typename T::FMessage& Message,
		TReservation<T>& Out) noexcept { return Channel.PreparePush(Message, Out); }
	template <typename T> [[nodiscard]] static ETransportStatus Publish(T& Channel, TReservation<T>& Reservation) noexcept
	{
		return Channel.PublishPush(Reservation);
	}
	template <typename T> static void SeedEmpty(T& Channel, std::uint64_t Cursor) noexcept
	{
		Channel.WriteState.store(Cursor, std::memory_order_relaxed);
		Channel.ReadCursor.store(Cursor, std::memory_order_relaxed);
	}
};

struct FHeader
{
	std::uint64_t Sequence = 0;
	std::uint64_t Checksum = 0;
	bool operator==(const FHeader&) const = default;
};
using FChannel = TSpscChannel<FHeader, 32>;
using FMessage = FChannel::FMessage;

[[nodiscard]] bool Check(bool bPasses, const char* Message) noexcept
{
	if (!bPasses)
	{
		std::fprintf(stderr, "FAILED: %s\n", Message);
	}
	return bPasses;
}

[[nodiscard]] FChannelConfig Config(std::uint32_t Slots) noexcept { return {Slots, 32, 16 * 1024 * 1024}; }

[[nodiscard]] FMessage Message(std::uint64_t Sequence) noexcept
{
	FMessage Value;
	Value.Header.Sequence = Sequence;
	Value.PayloadBytes = static_cast<std::uint32_t>(Sequence % 33);
	Value.Header.Checksum = Sequence ^ (Value.PayloadBytes * 131);
	for (std::size_t Index = 0; Index < Value.Payload.size(); ++Index)
	{
		Value.Payload[Index] = static_cast<std::byte>((Sequence * 17 + Index) & 255);
		if (Index < Value.PayloadBytes)
		{
			Value.Header.Checksum = Value.Header.Checksum * 31 + static_cast<std::uint64_t>(Value.Payload[Index]);
		}
	}
	return Value;
}

[[nodiscard]] bool Equal(const FMessage& Left, const FMessage& Right) noexcept
{
	return Left.Header == Right.Header && Left.PayloadBytes == Right.PayloadBytes && Left.Payload == Right.Payload;
}

[[nodiscard]] bool Fifo() noexcept
{
	for (std::uint32_t Capacity : std::array<std::uint32_t, 3>{{1, 2, 8}})
	{
		FChannel Channel;
		if (!Check(Channel.Prepare(Config(Capacity)) == ETransportStatus::Success, "FIFO channel prepares"))
		{
			return false;
		}
		FMessage Output = Message(999);
		const FMessage Sentinel = Output;
		if (!Check(Channel.TryPop(Output) == ETransportStatus::Empty && Equal(Output, Sentinel), "empty queue preserves complete output"))
		{
			return false;
		}
		std::uint64_t Sequence = 1;
		for (std::uint32_t Round = 0; Round < 20; ++Round)
		{
			for (std::uint32_t Index = 0; Index < Capacity; ++Index)
			{
				if (!Check(Channel.TryPush(Message(Sequence + Index)) == ETransportStatus::Success, "all available slots publish"))
				{
					return false;
				}
			}
			const FMessage Retry = Message(Sequence + Capacity);
			if (!Check(Channel.TryPush(Retry) == ETransportStatus::Full && Equal(Retry, Message(Sequence + Capacity)),
				"full ordered channel preserves retry input"))
			{
				return false;
			}
			if (!Check(Channel.TryPop(Output) == ETransportStatus::Success && Equal(Output, Message(Sequence))
				&& Channel.TryPush(Retry) == ETransportStatus::Success, "retry succeeds only after capacity returns"))
			{
				return false;
			}
			for (std::uint32_t Index = 1; Index <= Capacity; ++Index)
			{
				if (!Check(Channel.TryPop(Output) == ETransportStatus::Success && Equal(Output, Message(Sequence + Index)),
					"wrapped slots retain exact FIFO values without retry duplication"))
				{
					return false;
				}
			}
			Sequence += Capacity + 1;
		}
	}
	return true;
}

std::uint64_t HeaderConstructions = 0;
struct alignas(64) FCountingHeader
{
	FCountingHeader() noexcept { ++HeaderConstructions; }
	std::uint64_t Value = 0;
};

[[nodiscard]] bool Validation() noexcept
{
	FChannel Channel;
	FMessage Output = Message(77);
	const FMessage Sentinel = Output;
	if (!Check(Channel.TryPush(Output) == ETransportStatus::NotPrepared && Channel.TryPop(Output) == ETransportStatus::NotPrepared
		&& Equal(Output, Sentinel), "unprepared operations preserve caller input and output"))
	{
		return false;
	}
	const FChannelCapacity CapacitySentinel{777, 888};
	FChannelCapacity Measured = CapacitySentinel;
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	for (std::uint32_t Slots : std::array<std::uint32_t, 3>{{0, 3, std::numeric_limits<std::uint32_t>::max()}})
	{
		if (!Check(FChannel::Measure(Config(Slots), Measured) == ETransportStatus::InvalidConfiguration
			&& Measured == CapacitySentinel && Channel.Prepare(Config(Slots)) == ETransportStatus::InvalidConfiguration,
			"zero, non-power-of-two and excessive slot counts reject"))
		{
			return false;
		}
	}
	FChannelConfig Invalid = Config(2);
	Invalid.MaxPayloadBytes = std::numeric_limits<std::size_t>::max();
	if (!Check(Channel.Prepare(Invalid) == ETransportStatus::InvalidConfiguration, "payload bound cannot exceed compiled representation"))
	{
		return false;
	}
	Invalid = Config(std::uint32_t{1} << 31);
	Invalid.MaxReservedBytes = 1;
	if (!Check(FChannel::Measure(Invalid, Measured) == ETransportStatus::CapacityExceeded && Measured == CapacitySentinel
		&& Channel.Prepare(Invalid) == ETransportStatus::CapacityExceeded
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before, "large count and byte limits check before multiplication or allocation"))
	{
		return false;
	}
	FChannelConfig Exact = Config(2);
	if (!Check(FChannel::Measure(Exact, Measured) == ETransportStatus::Success
		&& Measured.ReservedBytes == 2 * sizeof(FMessage) && Measured.AllocationCount == 1, "exact slot representation footprint is measured"))
	{
		return false;
	}
	Exact.MaxReservedBytes = Measured.ReservedBytes - 1;
	if (!Check(Channel.Prepare(Exact) == ETransportStatus::CapacityExceeded, "one-byte budget deficit rejects"))
	{
		return false;
	}
	++Exact.MaxReservedBytes;
	if (!Check(Channel.Prepare(Exact) == ETransportStatus::Success, "exact budget prepares"))
	{
		return false;
	}
	FMessage Bad = Message(1);
	Bad.PayloadBytes = 33;
	if (!Check(Channel.TryPush(Bad) == ETransportStatus::InvalidPayload && Bad.PayloadBytes == 33
		&& Channel.TryPop(Output) == ETransportStatus::Empty && Equal(Output, Sentinel), "invalid payload cannot publish or alter output"))
	{
		return false;
	}
	TSpscChannel<FHeader, 0> HeaderOnly;
	TSpscChannel<FHeader, 0>::FMessage HeaderMessage;
	HeaderMessage.Header.Sequence = 42;
	if (!Check(HeaderOnly.Prepare({1, 0, 1024}) == ETransportStatus::Success
		&& HeaderOnly.TryPush(HeaderMessage) == ETransportStatus::Success && HeaderOnly.TryPop(HeaderMessage) == ETransportStatus::Success
		&& HeaderMessage.Header.Sequence == 42, "zero payload capacity supports header-only channels"))
	{
		return false;
	}
	TSpscChannel<FCountingHeader, 0> Opaque;
	TSpscChannel<FCountingHeader, 0>::FMessage Input;
	TSpscChannel<FCountingHeader, 0>::FMessage Out;
	Input.Header.Value = 91;
	const std::uint64_t ConstructorsBefore = HeaderConstructions;
	if (!Check(Opaque.Prepare({2, 0, 1024}) == ETransportStatus::Success && Opaque.TryPush(Input) == ETransportStatus::Success
		&& Opaque.TryPop(Out) == ETransportStatus::Success && Out.Header.Value == 91,
		"raw slot representation supports trivially-copyable headers with user default constructors"))
	{
		return false;
	}
	Opaque.Close();
	return Check(HeaderConstructions == ConstructorsBefore, "channel preparation, copy and close invoke no user header constructors");
}

[[nodiscard]] bool Rollback() noexcept
{
	FChannel Channel;
	if (!Check(Channel.Prepare(Config(2)) == ETransportStatus::Success && Channel.TryPush(Message(1)) == ETransportStatus::Success,
		"prior channel contains one accepted value"))
	{
		return false;
	}
	FChannelConfig Replacement = Config(8);
	Replacement.MaxPayloadBytes = 1;
	FChannelCapacity Capacity;
	if (!Check(FChannel::Measure(Replacement, Capacity) == ETransportStatus::Success && Capacity.AllocationCount == 1,
		"replacement has one measured allocation"))
	{
		return false;
	}
	{
		const RuntimeSupport::FAllocationFailureScope Failure(0);
		if (!Check(Channel.Prepare(Replacement) == ETransportStatus::AllocationFailure, "injected storage allocation fails explicitly"))
		{
			return false;
		}
	}
	FMessage Out;
	if (!Check(Channel.TryPush(Message(2)) == ETransportStatus::Success && Channel.TryPush(Message(3)) == ETransportStatus::Full
		&& Channel.TryPop(Out) == ETransportStatus::Success && Equal(Out, Message(1))
		&& Channel.TryPop(Out) == ETransportStatus::Success && Equal(Out, Message(2)),
		"failed replacement preserves original capacity, cursors and accepted values"))
	{
		return false;
	}
	Channel.Close();
	{
		const RuntimeSupport::FAllocationFailureScope Failure(0);
		if (!Check(Channel.Prepare(Replacement) == ETransportStatus::AllocationFailure, "closed replacement may fail cleanly"))
		{
			return false;
		}
	}
	return Check(Channel.TryPush(Message(4)) == ETransportStatus::Closed && Channel.TryPop(Out) == ETransportStatus::Closed,
		"failed preparation preserves closed state")
		&& Check(Channel.Prepare(Config(8)) == ETransportStatus::Success && Channel.TryPop(Out) == ETransportStatus::Empty
			&& Channel.TryPush(Message(5)) == ETransportStatus::Success, "successful quiescent preparation resets and reopens");
}

[[nodiscard]] bool Wrap() noexcept
{
	FChannel Channel;
	if (!Check(Channel.Prepare(Config(2)) == ETransportStatus::Success, "wrap fixture prepares"))
	{
		return false;
	}
	FChannelTestAccess::SeedEmpty(Channel, (std::uint64_t{1} << 63) - 2);
	FMessage Out;
	return Check(Channel.TryPush(Message(1)) == ETransportStatus::Success && Channel.TryPush(Message(2)) == ETransportStatus::Success
		&& Channel.TryPush(Message(3)) == ETransportStatus::Full
		&& Channel.TryPop(Out) == ETransportStatus::Success && Equal(Out, Message(1))
		&& Channel.TryPush(Message(3)) == ETransportStatus::Success
		&& Channel.TryPop(Out) == ETransportStatus::Success && Equal(Out, Message(2))
		&& Channel.TryPop(Out) == ETransportStatus::Success && Equal(Out, Message(3))
		&& Channel.TryPop(Out) == ETransportStatus::Empty, "63-bit cursor wrap preserves distance, slot reuse and FIFO values");
}

[[nodiscard]] bool Close() noexcept
{
	for (std::uint32_t Count : std::array<std::uint32_t, 3>{{0, 1, 2}})
	{
		FChannel Channel;
		if (!Check(Channel.Prepare(Config(2)) == ETransportStatus::Success, "close fixture prepares"))
		{
			return false;
		}
		for (std::uint32_t Index = 0; Index < Count; ++Index)
		{
			if (!Check(Channel.TryPush(Message(Index + 1)) == ETransportStatus::Success, "close fixture publishes accepted values"))
			{
				return false;
			}
		}
		Channel.Close();
		Channel.Close();
		FMessage Out = Message(77);
		for (std::uint32_t Index = 0; Index < Count; ++Index)
		{
			if (!Check(Channel.TryPop(Out) == ETransportStatus::Success && Equal(Out, Message(Index + 1)), "closed channel drains every accepted value"))
			{
				return false;
			}
		}
		const FMessage Sentinel = Out;
		if (!Check(Channel.TryPop(Out) == ETransportStatus::Closed && Equal(Out, Sentinel)
			&& Channel.TryPush(Message(9)) == ETransportStatus::Closed, "empty closed channel preserves output and forbids publication"))
		{
			return false;
		}
	}
	FChannel Unprepared;
	Unprepared.Close();
	FMessage Out;
	return Check(Unprepared.TryPop(Out) == ETransportStatus::NotPrepared
		&& Unprepared.Prepare(Config(1)) == ETransportStatus::Success
		&& Unprepared.TryPush(Message(1)) == ETransportStatus::Success,
		"close before preparation is harmless and successful preparation explicitly reopens");
}

[[nodiscard]] bool Races()
{
	for (bool bCloseWins : std::array<bool, 2>{{true, false}})
	{
		FChannel Channel;
		if (!Check(Channel.Prepare(Config(1)) == ETransportStatus::Success, "race fixture prepares"))
		{
			return false;
		}
		std::barrier Copied(2);
		std::barrier Publish(2);
		std::barrier Finished(2);
		ETransportStatus Prepared = ETransportStatus::NotPrepared;
		ETransportStatus Published = ETransportStatus::NotPrepared;
		std::thread Producer([&]
		{
			FChannelTestAccess::TReservation<FChannel> Reservation;
			Prepared = FChannelTestAccess::Copy(Channel, Message(32), Reservation);
			Copied.arrive_and_wait();
			Publish.arrive_and_wait();
			Published = FChannelTestAccess::Publish(Channel, Reservation);
			Finished.arrive_and_wait();
		});
		Copied.arrive_and_wait();
		FMessage Out = Message(99);
		const FMessage Sentinel = Out;
		bool bPassed = Prepared == ETransportStatus::Success && Channel.TryPop(Out) == ETransportStatus::Empty && Equal(Out, Sentinel);
		if (bCloseWins)
		{
			Channel.Close();
			bPassed &= Channel.TryPop(Out) == ETransportStatus::Closed && Equal(Out, Sentinel);
		}
		Publish.arrive_and_wait();
		Finished.arrive_and_wait();
		if (!bCloseWins)
		{
			Channel.Close();
			bPassed &= Published == ETransportStatus::Success && Channel.TryPop(Out) == ETransportStatus::Success && Equal(Out, Message(32));
		}
		else
		{
			bPassed &= Published == ETransportStatus::Closed;
		}
		bPassed &= Channel.TryPop(Out) == ETransportStatus::Closed && Channel.TryPush(Message(1)) == ETransportStatus::Closed;
		Producer.join();
		if (!Check(bPassed, "barriers prove copied bytes invisible until publication and close/publication winner semantics"))
		{
			return false;
		}
	}
	return true;
}

[[nodiscard]] bool Concurrent()
{
	if (!Check(AllocationProbe::Calibrate(), "allocation probe detects ordinary and aligned allocation calls"))
	{
		return false;
	}
	FChannel Channel;
	if (!Check(Channel.Prepare(Config(2)) == ETransportStatus::Success, "concurrent fixture prepares"))
	{
		return false;
	}
	constexpr std::uint64_t Total = 50000;
	std::barrier Saturated(2);
	std::barrier Warmed(3);
	std::array<std::size_t, 2> Allocations{};
	std::array<std::size_t, 2> SupportAttempts{};
	bool bProducerPassed = true;
	bool bConsumerPassed = true;
	std::thread Producer([&]
	{
		bProducerPassed &= AllocationProbe::Calibrate();
		bProducerPassed &= Channel.TryPush(Message(1)) == ETransportStatus::Success
			&& Channel.TryPush(Message(2)) == ETransportStatus::Success
			&& Channel.TryPush(Message(3)) == ETransportStatus::Full;
		Saturated.arrive_and_wait();
		Warmed.arrive_and_wait();
		const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		AllocationProbe::Begin();
		for (std::uint64_t Sequence = 3; Sequence <= Total;)
		{
			const ETransportStatus Status = Channel.TryPush(Message(Sequence));
			if (Status == ETransportStatus::Success)
			{
				++Sequence;
			}
			else if (Status != ETransportStatus::Full)
			{
				bProducerPassed = false;
				break;
			}
			else
			{
				std::this_thread::yield();
			}
		}
		Channel.Close();
		Allocations[0] = AllocationProbe::End();
		SupportAttempts[0] = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	});
	std::thread Consumer([&]
	{
		bConsumerPassed &= AllocationProbe::Calibrate();
		Saturated.arrive_and_wait();
		FMessage Out;
		bConsumerPassed &= Channel.TryPop(Out) == ETransportStatus::Success && Equal(Out, Message(1))
			&& Channel.TryPop(Out) == ETransportStatus::Success && Equal(Out, Message(2));
		Warmed.arrive_and_wait();
		const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		AllocationProbe::Begin();
		std::uint64_t Expected = 3;
		for (;;)
		{
			const ETransportStatus Status = Channel.TryPop(Out);
			if (Status == ETransportStatus::Success)
			{
				bConsumerPassed &= Equal(Out, Message(Expected));
				++Expected;
			}
			else if (Status == ETransportStatus::Closed)
			{
				bConsumerPassed &= Expected == Total + 1;
				break;
			}
			else if (Status != ETransportStatus::Empty)
			{
				bConsumerPassed = false;
				break;
			}
			else
			{
				std::this_thread::yield();
			}
		}
		Allocations[1] = AllocationProbe::End();
		SupportAttempts[1] = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	});
	Warmed.arrive_and_wait();
	Producer.join();
	Consumer.join();
	return Check(bProducerPassed && bConsumerPassed, "bounded slow-reader exchange drains all accepted sequence/checksum values exactly once")
		&& Check(Allocations[0] == 0 && Allocations[1] == 0 && SupportAttempts[0] == 0 && SupportAttempts[1] == 0,
			"both actual exchange threads perform zero ordinary, aligned and RuntimeSupport allocations after warm-up");
}
}

int main(int ArgumentCount, char** Arguments)
{
	using namespace Nexus::AITransport::Tests;
	const std::string_view Selected = ArgumentCount == 2 ? Arguments[1] : "all";
	bool bPassed = true;
	if (Selected == "fifo" || Selected == "all")
	{
		bPassed &= Fifo();
	}
	if (Selected == "validation" || Selected == "all")
	{
		bPassed &= Validation();
	}
	if (Selected == "rollback" || Selected == "all")
	{
		bPassed &= Rollback();
	}
	if (Selected == "wrap" || Selected == "all")
	{
		bPassed &= Wrap();
	}
	if (Selected == "close" || Selected == "all")
	{
		bPassed &= Close();
	}
	if (Selected == "races" || Selected == "all")
	{
		bPassed &= Races();
	}
	if (Selected == "concurrent" || Selected == "all")
	{
		bPassed &= Concurrent();
	}
	if (Selected != "all" && Selected != "fifo" && Selected != "validation" && Selected != "rollback" && Selected != "wrap"
		&& Selected != "close" && Selected != "races" && Selected != "concurrent")
	{
		return 2;
	}
	return bPassed ? 0 : 1;
}
