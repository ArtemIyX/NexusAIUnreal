#include "AITransport/OwnedMessageLane.h"
#include "TransportAllocationProbe.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <barrier>
#include <chrono>
#include <cstdio>
#include <limits>
#include <string_view>
#include <thread>

namespace Nexus::AITransport::Tests
{
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #__VA_ARGS__); return false; } } while (false)
using FAllocation = RuntimeSupport::FFallibleAllocation;
constexpr FEndpointHandle Source{4, 10, 3};
constexpr FEndpointHandle Destination{7, 20, 9};

FOwnedMessageLaneConfig Config(std::uint32_t Slots = 2) noexcept
{
	return {Slots, MaxOwnedMessageBytes, 16ULL * 1024 * 1024};
}

bool Equal(const FOwnedMessageLaneDescription& Left, const FOwnedMessageLaneDescription& Right) noexcept
{
	return Left.Source == Right.Source && Left.Destination == Right.Destination && Left.QueueSlots == Right.QueueSlots
		&& Left.MaxPayloadBytes == Right.MaxPayloadBytes && Left.RetainedStorageBytes == Right.RetainedStorageBytes
		&& Left.LaneId == Right.LaneId;
}

bool Equal(const FOwnedMessage& Left, const FOwnedMessage& Right) noexcept
{
	return Left.Header.Source == Right.Header.Source && Left.Header.Destination == Right.Header.Destination
		&& Left.Header.Schema == Right.Header.Schema && Left.PayloadBytes == Right.PayloadBytes && Left.Payload == Right.Payload;
}

struct FFixture
{
	FOwnedMessageLane Lane;
	FOwnedMessageProducer Producer;
	FOwnedMessageConsumer Consumer;
	bool Prepare(std::uint32_t Slots = 2) noexcept
	{
		return Lane.Prepare(Config(Slots), Source, Destination) == ETransportStatus::Success
			&& Lane.OpenRoles(Producer, Consumer) == ETransportStatus::Success;
	}
};

bool Validation() noexcept
{
	FOwnedMessageLane Empty;
	FOwnedMessageProducer Producer;
	FOwnedMessageConsumer Consumer;
	FOwnedMessageLaneDescription Sentinel;
	Sentinel.Source = Source; Sentinel.QueueSlots = 91; Sentinel.MaxPayloadBytes = 92; Sentinel.RetainedStorageBytes = 93;
	const auto Before = Sentinel;
	FOwnedMessage Message, Previous;
	Message.Header.Schema = 71; Message.PayloadBytes = 1; Message.Payload[0] = std::byte{72}; Previous = Message;
	REQUIRE(Empty.Describe(Sentinel) == ETransportStatus::NotPrepared && Equal(Sentinel, Before)
		&& Producer.Describe(Sentinel) == ETransportStatus::NotPrepared && Equal(Sentinel, Before)
		&& Consumer.Describe(Sentinel) == ETransportStatus::NotPrepared && Equal(Sentinel, Before));
	REQUIRE(Empty.GetRetainedStorageBytes() == 0 && Producer.GetRetainedStorageBytes() == 0
		&& Consumer.GetRetainedStorageBytes() == 0 && !Producer.HasPublished() && Producer.IsClosed());
	REQUIRE(Empty.OpenRoles(Producer, Consumer) == ETransportStatus::NotPrepared
		&& Producer.TrySend(1, {}) == ETransportStatus::NotPrepared
		&& Consumer.TryReceive(Message) == ETransportStatus::NotPrepared && Equal(Message, Previous));
	FChannelCapacity Capacity{71, 72};
	for (std::uint32_t Slots : {0U, 3U, (std::numeric_limits<std::uint32_t>::max)()})
	{
		auto Invalid = Config(Slots);
		REQUIRE(FOwnedMessageLane::Measure(Invalid, Capacity) == ETransportStatus::InvalidConfiguration
			&& Capacity == FChannelCapacity{71, 72});
	}
	auto Invalid = Config();
	Invalid.MaxPayloadBytes = MaxOwnedMessageBytes + 1;
	REQUIRE(FOwnedMessageLane::Measure(Invalid, Capacity) == ETransportStatus::InvalidConfiguration);
	Invalid = Config(1U << 31); Invalid.MaxReservedBytes = 1024;
	REQUIRE(FOwnedMessageLane::Measure(Invalid, Capacity) == ETransportStatus::CapacityExceeded);
	const auto Attempts = FAllocation::AllocationAttempts();
	REQUIRE(Empty.Prepare(Config(), {}, Destination) == ETransportStatus::InvalidConfiguration
		&& Empty.Prepare(Config(), Source, {}) == ETransportStatus::InvalidConfiguration
		&& Empty.Prepare(Config(), Source, Source) == ETransportStatus::InvalidConfiguration
		&& Attempts == FAllocation::AllocationAttempts());
	FFixture Fixture;
	REQUIRE(Fixture.Prepare() && Fixture.Consumer.TryReceive(Message) == ETransportStatus::Empty && Equal(Message, Previous));
	std::array<std::byte, MaxOwnedMessageBytes + 1> Oversized{};
	REQUIRE(Fixture.Producer.TrySend(0, {}) == ETransportStatus::InvalidPayload
		&& Fixture.Producer.TrySend(1, Oversized) == ETransportStatus::InvalidPayload
		&& !Fixture.Producer.HasPublished() && !Fixture.Producer.IsClosed());
	FOwnedMessageLane Other;
	FOwnedMessageConsumer EmptyConsumer;
	REQUIRE(Other.Prepare(Config(), Destination, Source) == ETransportStatus::Success
		&& Other.OpenRoles(Fixture.Producer, EmptyConsumer) == ETransportStatus::InvalidConfiguration
		&& EmptyConsumer.GetRetainedStorageBytes() == 0 && Fixture.Producer.Describe(Sentinel) == ETransportStatus::Success
		&& Sentinel.Source == Source && Sentinel.Destination == Destination);
	REQUIRE(Other.OpenRoles(Producer, EmptyConsumer) == ETransportStatus::Success);
	return true;
}

bool Ownership() noexcept
{
	FFixture Fixture;
	REQUIRE(Fixture.Prepare());
	std::array<std::byte, MaxOwnedMessageBytes> Input;
	for (std::size_t Index = 0; Index < Input.size(); ++Index) { Input[Index] = std::byte(Index % 251); }
	REQUIRE(Fixture.Producer.TrySend(51, std::span{Input}.first(20558)) == ETransportStatus::Success);
	REQUIRE(Fixture.Producer.TrySend(52, Input) == ETransportStatus::Success);
	REQUIRE(Fixture.Producer.TrySend(53, {}) == ETransportStatus::Full && Fixture.Producer.HasPublished());
	Input.fill(std::byte{99});
	FOwnedMessage Message;
	REQUIRE(Fixture.Consumer.TryReceive(Message) == ETransportStatus::Success && Message.PayloadBytes == 20558
		&& Message.Header.Source == Source && Message.Header.Destination == Destination && Message.Header.Schema == 51);
	for (std::size_t Index = 0; Index < Message.PayloadBytes; ++Index) { REQUIRE(Message.Payload[Index] == std::byte(Index % 251)); }
	REQUIRE(Fixture.Producer.TrySend(53, {}) == ETransportStatus::Success);
	REQUIRE(Fixture.Consumer.TryReceive(Message) == ETransportStatus::Success && Message.PayloadBytes == MaxOwnedMessageBytes
		&& Message.Header.Schema == 52);
	for (std::size_t Index = 0; Index < Input.size(); ++Index) { REQUIRE(Message.Payload[Index] == std::byte(Index % 251)); }
	REQUIRE(Fixture.Consumer.TryReceive(Message) == ETransportStatus::Success && Message.PayloadBytes == 0 && Message.Header.Schema == 53);
	const auto Previous = Message;
	REQUIRE(Fixture.Consumer.TryReceive(Message) == ETransportStatus::Empty && Equal(Message, Previous));
	// Repeated producer/consumer wrap verifies that failed Full publication introduced no duplicate value.
	for (std::uint32_t Sequence = 1; Sequence <= 1024; ++Sequence)
	{
		const std::array Payload{std::byte(Sequence % 251)};
		REQUIRE(Fixture.Producer.TrySend(Sequence, Payload) == ETransportStatus::Success
			&& Fixture.Consumer.TryReceive(Message) == ETransportStatus::Success
			&& Message.Header.Schema == Sequence && Message.PayloadBytes == 1 && Message.Payload[0] == Payload[0]);
	}
	return true;
}

bool Preparation() noexcept
{
	FChannelCapacity Small, Large, Narrow;
	REQUIRE(FOwnedMessageLane::Measure(Config(), Small) == ETransportStatus::Success && Small.AllocationCount == 2);
	REQUIRE(FOwnedMessageLane::Measure(Config(64), Large) == ETransportStatus::Success
		&& Large.ReservedBytes - Small.ReservedBytes == 62 * sizeof(FOwnedMessage));
	auto NarrowConfig = Config(); NarrowConfig.MaxPayloadBytes = 8192;
	REQUIRE(FOwnedMessageLane::Measure(NarrowConfig, Narrow) == ETransportStatus::Success && Narrow == Small);
	REQUIRE(Large.ReservedBytes > 2 * 1024 * 1024 && Large.ReservedBytes * 8 > 16 * 1024 * 1024);
	FOwnedMessageLane Exact;
	auto ExactConfig = Config(); ExactConfig.MaxReservedBytes = Small.ReservedBytes;
	auto Before = FAllocation::AllocationAttempts();
	REQUIRE(Exact.Prepare(ExactConfig, Source, Destination) == ETransportStatus::Success
		&& FAllocation::AllocationAttempts() - Before == 2 && Exact.GetRetainedStorageBytes() == Small.ReservedBytes);
	FOwnedMessageLaneDescription Original;
	REQUIRE(Exact.Describe(Original) == ETransportStatus::Success && Original.LaneId.IsValid());
	--ExactConfig.MaxReservedBytes;
	Before = FAllocation::AllocationAttempts();
	REQUIRE(Exact.Prepare(ExactConfig, Source, Destination) == ETransportStatus::CapacityExceeded
		&& FAllocation::AllocationAttempts() == Before);
	FOwnedMessageLaneDescription After;
	REQUIRE(Exact.Describe(After) == ETransportStatus::Success && Equal(Original, After));
	for (std::size_t Fault = 0; Fault < 2; ++Fault)
	{
		FOwnedMessageLane Lane;
		REQUIRE(Lane.Prepare(Config(), Source, Destination) == ETransportStatus::Success
			&& Lane.Describe(Original) == ETransportStatus::Success);
		{
			RuntimeSupport::FAllocationFailureScope Failure(Fault);
			REQUIRE(Lane.Prepare(Config(4), Destination, Source) == ETransportStatus::AllocationFailure);
		}
		REQUIRE(Lane.Describe(After) == ETransportStatus::Success && Equal(Original, After));
		FOwnedMessageProducer Producer; FOwnedMessageConsumer Consumer;
		REQUIRE(Lane.OpenRoles(Producer, Consumer) == ETransportStatus::Success
			&& Producer.TrySend(1, {}) == ETransportStatus::Success);
		FOwnedMessage Message;
		REQUIRE(Consumer.TryReceive(Message) == ETransportStatus::Success);
		Before = FAllocation::AllocationAttempts();
		REQUIRE(Lane.Prepare(Config(), Source, Destination) == ETransportStatus::Busy
			&& Before == FAllocation::AllocationAttempts());
	}
	return true;
}

bool Lifetime() noexcept
{
	FOwnedMessageProducer Producer;
	FOwnedMessageConsumer Consumer;
	FOwnedMessageLaneDescription Original;
	{
		FOwnedMessageLane Lane;
		REQUIRE(Lane.Prepare(Config(), Source, Destination) == ETransportStatus::Success
			&& Lane.OpenRoles(Producer, Consumer) == ETransportStatus::Success
			&& Producer.Describe(Original) == ETransportStatus::Success);
		FOwnedMessageProducer ExtraProducer; FOwnedMessageConsumer ExtraConsumer;
		REQUIRE(Lane.OpenRoles(ExtraProducer, ExtraConsumer) == ETransportStatus::RolesAlreadyOpened);
		const std::array Payload{std::byte{71}};
		REQUIRE(Producer.TrySend(91, Payload) == ETransportStatus::Success);
	}
	FOwnedMessageLaneDescription After;
	REQUIRE(Producer.IsClosed() && Producer.HasPublished()
		&& Producer.Describe(After) == ETransportStatus::Success && Equal(Original, After)
		&& Consumer.Describe(After) == ETransportStatus::Success && Equal(Original, After));
	REQUIRE(Producer.GetRetainedStorageBytes() == Original.RetainedStorageBytes
		&& Consumer.GetRetainedStorageBytes() == Original.RetainedStorageBytes);
	FOwnedMessage Message;
	REQUIRE(Consumer.TryReceive(Message) == ETransportStatus::Success && Message.Payload[0] == std::byte{71});
	const auto Previous = Message;
	REQUIRE(Consumer.TryReceive(Message) == ETransportStatus::Closed && Equal(Message, Previous));
	FOwnedMessageProducer Moved(std::move(Producer));
	REQUIRE(!Producer.HasPublished() && Producer.IsClosed() && Producer.GetRetainedStorageBytes() == 0
		&& Moved.HasPublished() && Moved.IsClosed() && Moved.Describe(After) == ETransportStatus::Success && Equal(Original, After));
	bool bReleased = false;
	std::thread Release([P = std::move(Moved), C = std::move(Consumer), &bReleased]() mutable
	{
		FOwnedMessage Value;
		bReleased = P.IsClosed() && P.HasPublished() && C.TryReceive(Value) == ETransportStatus::Closed;
		// The controller is gone: final shared storage release occurs on this thread.
		P = {}; C = {};
	});
	Release.join();
	REQUIRE(bReleased);
	FOwnedMessageLane Lane;
	REQUIRE(Lane.Prepare(Config(), Source, Destination) == ETransportStatus::Success);
	FOwnedMessageLaneDescription First;
	REQUIRE(Lane.Describe(First) == ETransportStatus::Success);
	Lane.Close();
	REQUIRE(Lane.OpenRoles(Producer, Consumer) == ETransportStatus::Closed);
	REQUIRE(Lane.Prepare(Config(), Destination, Source) == ETransportStatus::Success
		&& Lane.Describe(After) == ETransportStatus::Success && First.LaneId != After.LaneId
		&& After.Source == Destination && After.Destination == Source);
	return true;
}

bool Races() noexcept
{
	FFixture Closed;
	REQUIRE(Closed.Prepare());
	Closed.Lane.Close();
	FOwnedMessage Sentinel;
	Sentinel.Header.Schema = 71;
	const auto Previous = Sentinel;
	REQUIRE(Closed.Producer.TrySend(91, {}) == ETransportStatus::Closed && !Closed.Producer.HasPublished()
		&& Closed.Producer.IsClosed() && Closed.Consumer.TryReceive(Sentinel) == ETransportStatus::Closed
		&& Equal(Sentinel, Previous));
	for (std::uint32_t Iteration = 0; Iteration < 64; ++Iteration)
	{
		FFixture Fixture;
		REQUIRE(Fixture.Prepare());
		std::array<std::byte, MaxOwnedMessageBytes> Payload;
		Payload.fill(std::byte(Iteration));
		std::barrier Start(2);
		ETransportStatus Sent = ETransportStatus::NotPrepared;
		std::thread Sender([&]
		{
			Start.arrive_and_wait();
			Sent = Fixture.Producer.TrySend(Iteration + 1, Payload);
		});
		Start.arrive_and_wait();
		Fixture.Lane.Close();
		Sender.join();
		REQUIRE(Sent == ETransportStatus::Success || Sent == ETransportStatus::Closed);
		REQUIRE(Fixture.Producer.IsClosed() && Fixture.Producer.HasPublished() == (Sent == ETransportStatus::Success));
		FOwnedMessage Value;
		const auto Received = Fixture.Consumer.TryReceive(Value);
		if (Sent == ETransportStatus::Success)
		{
			REQUIRE(Received == ETransportStatus::Success && Value.PayloadBytes == Payload.size() && Value.Payload == Payload
				&& Fixture.Consumer.TryReceive(Value) == ETransportStatus::Closed);
		}
		else { REQUIRE(Received == ETransportStatus::Closed); }
	}
	FFixture Fixture;
	REQUIRE(Fixture.Prepare(4));
	std::barrier Start(3);
	std::atomic_bool Stop{false}, Failed{false};
	constexpr std::uint32_t Messages = 512;
	std::thread Sender([&]
	{
		Start.arrive_and_wait();
		const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
		std::array<std::byte, 20558> Payload{};
		for (std::uint32_t Index = 1; Index <= Messages && !Stop.load();)
		{
			Payload.front() = std::byte(Index % 251); Payload.back() = std::byte((Index + 1) % 251);
			const auto Status = Fixture.Producer.TrySend(Index, Payload);
			if (Status == ETransportStatus::Success) { ++Index; }
			else if (Status != ETransportStatus::Full) { Failed.store(true); Stop.store(true); }
			if (std::chrono::steady_clock::now() > Deadline) { Failed.store(true); Stop.store(true); }
			std::this_thread::yield();
		}
	});
	std::thread Receiver([&]
	{
		Start.arrive_and_wait();
		const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
		FOwnedMessage Value;
		for (std::uint32_t Index = 1; Index <= Messages && !Stop.load();)
		{
			const auto Status = Fixture.Consumer.TryReceive(Value);
			if (Status == ETransportStatus::Success)
			{
				if (Value.Header.Schema != Index || Value.PayloadBytes != 20558 || Value.Payload.front() != std::byte(Index % 251)
					|| Value.Payload[20557] != std::byte((Index + 1) % 251)) { Failed.store(true); Stop.store(true); }
				++Index;
			}
			else if (Status != ETransportStatus::Empty) { Failed.store(true); Stop.store(true); }
			if (std::chrono::steady_clock::now() > Deadline) { Failed.store(true); Stop.store(true); }
			std::this_thread::yield();
		}
	});
	Start.arrive_and_wait();
	Sender.join(); Receiver.join();
	REQUIRE(!Failed.load());
	return true;
}

bool Allocations() noexcept
{
	REQUIRE(AllocationProbe::Calibrate());
	FFixture Fixture;
	REQUIRE(Fixture.Prepare());
	std::array<std::byte, MaxOwnedMessageBytes> Payload{};
	FOwnedMessage Message;
	const auto Before = FAllocation::AllocationAttempts();
	AllocationProbe::Begin();
	{
		RuntimeSupport::FAllocationFailureScope Failure(0);
		for (std::size_t Index = 0; Index < 1024; ++Index)
		{
			FOwnedMessageLaneDescription Producer, Consumer;
			if (Fixture.Producer.TrySend(91, Payload) != ETransportStatus::Success
				|| Fixture.Consumer.TryReceive(Message) != ETransportStatus::Success
				|| Fixture.Producer.Describe(Producer) != ETransportStatus::Success
				|| Fixture.Consumer.Describe(Consumer) != ETransportStatus::Success
				|| !Equal(Producer, Consumer) || !Fixture.Producer.HasPublished() || Fixture.Producer.IsClosed())
			{
				static_cast<void>(AllocationProbe::End());
				return false;
			}
		}
		Fixture.Lane.Close();
		if (!Fixture.Producer.IsClosed() || Fixture.Producer.TrySend(91, Payload) != ETransportStatus::Closed
			|| Fixture.Consumer.TryReceive(Message) != ETransportStatus::Closed)
		{
			static_cast<void>(AllocationProbe::End());
			return false;
		}
	}
	const auto Ordinary = AllocationProbe::End();
	REQUIRE(Ordinary == 0 && FAllocation::AllocationAttempts() == Before);
	return true;
}
}

int main(int Argc, char** Argv)
{
	using namespace Nexus::AITransport::Tests;
	if (Argc != 2) { return 2; }
	const std::string_view Case = Argv[1];
	const bool bPassed = Case == "validation" ? Validation() : Case == "ownership" ? Ownership()
		: Case == "preparation" ? Preparation() : Case == "lifetime" ? Lifetime()
		: Case == "races" ? Races() : Case == "allocations" ? Allocations() : false;
	return bPassed ? 0 : 1;
}
