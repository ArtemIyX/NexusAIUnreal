#include "AITransport/EndpointRegistry.h"
#include "EndpointRegistryState.h"
#include "TransportAllocationProbe.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <barrier>
#include <cstdio>
#include <limits>
#include <memory>
#include <string_view>
#include <thread>

namespace Nexus::AITransport::Tests
{
struct FChannelTestAccess
{
	using FReservation = FWireChannel::FReservation;
	static ETransportStatus Copy(FProducerPort& Port, FReservation& Out) noexcept
	{
		FWireMessage Message;
		Message.Header = {Port.bForward ? Port.State->A : Port.State->B, Port.bForward ? Port.State->B : Port.State->A, 91};
		Message.PayloadBytes = 1;
		Message.Payload[0] = std::byte{19};
		return (Port.bForward ? Port.State->Forward : Port.State->Reverse).PreparePush(Message, Out);
	}
	static ETransportStatus Publish(FProducerPort& Port, FReservation& Reservation) noexcept
	{
		return (Port.bForward ? Port.State->Forward : Port.State->Reverse).PublishPush(Reservation);
	}
};

struct FEndpointTestAccess
{
	static void SeedEpochs(FEndpointRegistry& Registry, std::uint64_t Endpoint, std::uint64_t Pair) noexcept
	{
		Registry.EndpointEpoch = Endpoint;
		Registry.PairEpoch = Pair;
	}
	static std::uintptr_t Address(FEndpointRegistry& Registry, FPairHandle Pair) noexcept
	{
		return reinterpret_cast<std::uintptr_t>(Registry.State->Pairs[Pair.Slot].Anchor.get());
	}
	static bool CheckRetainedValue(FEndpointRegistry& Registry, FPairHandle Pair) noexcept
	{
		FWireChannel& Channel = Registry.State->Pairs[Pair.Slot].Anchor->Forward;
		FWireMessage Value;
		return Channel.TryPop(Value) == ETransportStatus::Success && Value.Header.Schema == 55 && Value.PayloadBytes == 1
			&& Value.Payload[0] == std::byte{27} && Channel.TryPush(Value) == ETransportStatus::Success;
	}
};

[[nodiscard]] bool Check(bool bPasses, const char* Message) noexcept
{
	if (!bPasses)
	{
		std::fprintf(stderr, "FAILED: %s\n", Message);
	}
	return bPasses;
}

[[nodiscard]] FEndpointRegistryConfig Config(std::uint32_t Endpoints = 4, std::uint32_t Active = 2, std::uint32_t Pool = 3) noexcept
{
	FEndpointRegistryConfig Value;
	Value.MaxEndpoints = Endpoints;
	Value.MaxActivePairs = Active;
	Value.PairStorageSlots = Pool;
	Value.Channel = {2, 32, 1024 * 1024};
	Value.MaxReservedBytes = 16 * 1024 * 1024;
	return Value;
}

[[nodiscard]] bool Equal(const FWireMessage& Left, const FWireMessage& Right) noexcept
{
	return Left.Header.Source == Right.Header.Source && Left.Header.Destination == Right.Header.Destination
		&& Left.Header.Schema == Right.Header.Schema && Left.PayloadBytes == Right.PayloadBytes && Left.Payload == Right.Payload;
}

[[nodiscard]] bool Receive(FConsumerPort& Port, FEndpointHandle Source, FEndpointHandle Destination,
	std::uint32_t Schema, std::byte Payload) noexcept
{
	FWireMessage Out;
	return Port.TryReceive(Out) == ETransportStatus::Success && Out.Header.Source == Source && Out.Header.Destination == Destination
		&& Out.Header.Schema == Schema && Out.PayloadBytes == 1 && Out.Payload[0] == Payload;
}

struct FFixture
{
	FEndpointRegistry Registry;
	std::array<FEndpointHandle, 4> Endpoints;
	bool Start() noexcept
	{
		if (Registry.Prepare(Config()) != ETransportStatus::Success)
		{
			return false;
		}
		for (std::size_t Index = 0; Index < Endpoints.size(); ++Index)
		{
			if (Registry.RegisterEndpoint((Index + 1) * 11, Endpoints[Index]) != ETransportStatus::Success)
			{
				return false;
			}
		}
		return true;
	}
};

[[nodiscard]] bool Routing() noexcept
{
	FFixture Fixture;
	if (!Check(Fixture.Start(), "endpoint fixture preallocates tables and pair queues"))
	{
		return false;
	}
	const auto A = Fixture.Endpoints[0];
	const auto B = Fixture.Endpoints[1];
	const auto C = Fixture.Endpoints[2];
	FDuplexPort AB;
	FDuplexPort BA;
	FDuplexPort AC;
	FDuplexPort CA;
	FPairHandle First;
	FPairHandle Second;
	if (!Check(Fixture.Registry.Connect(A, B, First, AB, BA) == ETransportStatus::Success
		&& Fixture.Registry.Connect(A, C, Second, AC, CA) == ETransportStatus::Success, "arbitrary endpoints form independent duplex pairs"))
	{
		return false;
	}
	const std::byte One{1};
	const std::byte Two{2};
	if (!Check(AB.Send.TrySend(7, std::span{&One, 1}) == ETransportStatus::Success
		&& AB.Send.TrySend(8, std::span{&Two, 1}) == ETransportStatus::Success
		&& AB.Send.TrySend(9, std::span{&One, 1}) == ETransportStatus::Full
		&& AC.Send.TrySend(65535, std::span{&Two, 1}) == ETransportStatus::Success
		&& Receive(CA.Receive, A, C, 65535, Two), "one saturated client leaves another pair operational")
		|| !Check(BA.Send.TrySend(77, std::span{&Two, 1}) == ETransportStatus::Success && Receive(AB.Receive, B, A, 77, Two)
			&& Receive(BA.Receive, A, B, 7, One) && Receive(BA.Receive, A, B, 8, Two), "envelopes stamp immutable source/destination and arbitrary schemas"))
	{
		return false;
	}
	const FPairHandle Sentinel{999, 888, 777};
	FPairHandle Out = Sentinel;
	if (!Check(Fixture.Registry.Connect(B, A, Out, AC, CA) == ETransportStatus::DuplicatePair && Out == Sentinel
		&& AC.Send.TrySend(5, std::span{&One, 1}) == ETransportStatus::Success && Receive(CA.Receive, A, C, 5, One),
		"reversed duplicate pair preserves existing caller ports and handle")
		|| !Check(Fixture.Registry.Connect(A, A, Out, AC, CA) == ETransportStatus::InvalidPayload && Out == Sentinel
			&& Fixture.Registry.Connect(B, C, Out, AC, AC) == ETransportStatus::InvalidPayload && Out == Sentinel,
			"self pairs and aliased duplex outputs reject before mutation"))
	{
		return false;
	}
	FProducerPort Moved = std::move(AB.Send);
	FWireMessage Untouched;
	Untouched.Header.Schema = 999;
	Untouched.Payload.fill(std::byte{77});
	const FWireMessage Prior = Untouched;
	std::array<std::byte, 33> Oversize{};
	return Check(AB.Send.TrySend(7, {}) == ETransportStatus::NotPrepared
		&& Moved.TrySend(0, {}) == ETransportStatus::InvalidPayload && Moved.TrySend(7, Oversize) == ETransportStatus::InvalidPayload
		&& BA.Receive.TryReceive(Untouched) == ETransportStatus::Empty && Equal(Untouched, Prior), "moved ports and malformed sends preserve receive output")
		&& Check(Moved.TrySend(123, std::span{&One, 1}) == ETransportStatus::Success && Receive(BA.Receive, A, B, 123, One),
			"quiescent producer-role transfer retains its bound routing");
}

[[nodiscard]] bool IdentityAndLimits() noexcept
{
	FFixture Fixture;
	FFixture Foreign;
	if (!Check(Fixture.Start() && Foreign.Start(), "independent registries prepare"))
	{
		return false;
	}
	const FEndpointHandle Sentinel{99, 98, 97};
	FEndpointHandle Endpoint = Sentinel;
	FPairHandle Pair{99, 98, 97};
	const FPairHandle PairSentinel = Pair;
	FDuplexPort A;
	FDuplexPort B;
	if (!Check(Fixture.Registry.RegisterEndpoint(0, Endpoint) == ETransportStatus::InvalidPayload && Endpoint == Sentinel
		&& Fixture.Registry.RegisterEndpoint(11, Endpoint) == ETransportStatus::DuplicateId && Endpoint == Sentinel
		&& Fixture.Registry.RegisterEndpoint(55, Endpoint) == ETransportStatus::EndpointCapacity && Endpoint == Sentinel,
		"invalid, duplicate and exhausted endpoint registration preserve caller handles")
		|| !Check(Fixture.Registry.Connect(Fixture.Endpoints[0], Foreign.Endpoints[1], Pair, A, B) == ETransportStatus::StaleEndpoint
			&& Pair == PairSentinel, "foreign registry handles never alias identical IDs and generations")
		|| !Check(Fixture.Registry.DisconnectEndpoint(Fixture.Endpoints[0]) == ETransportStatus::Success
			&& Fixture.Registry.RegisterEndpoint(11, Endpoint) == ETransportStatus::Success && Endpoint.Id == Fixture.Endpoints[0].Id
			&& Endpoint.Generation != Fixture.Endpoints[0].Generation
			&& Fixture.Registry.Connect(Fixture.Endpoints[0], Fixture.Endpoints[1], Pair, A, B) == ETransportStatus::StaleEndpoint,
			"reconnected stable IDs receive fresh generations without tombstone growth"))
	{
		return false;
	}
	alignas(FEndpointRegistry) std::byte Storage[sizeof(FEndpointRegistry)];
	FEndpointRegistry* First = std::construct_at(reinterpret_cast<FEndpointRegistry*>(Storage));
	FEndpointHandle OldA;
	FEndpointHandle OldB;
	bool bPassed = First->Prepare(Config()) == ETransportStatus::Success && First->RegisterEndpoint(1, OldA) == ETransportStatus::Success
		&& First->RegisterEndpoint(2, OldB) == ETransportStatus::Success;
	std::destroy_at(First);
	FEndpointRegistry* Reused = std::construct_at(reinterpret_cast<FEndpointRegistry*>(Storage));
	FEndpointHandle NewA;
	bPassed &= Reused->Prepare(Config()) == ETransportStatus::Success && Reused->RegisterEndpoint(1, NewA) == ETransportStatus::Success
		&& NewA.Registry != OldA.Registry && Reused->Connect(OldA, OldB, Pair, A, B) == ETransportStatus::StaleEndpoint;
	std::destroy_at(Reused);
	return Check(bPassed, "registry identity survives same-address object reconstruction");
}

[[nodiscard]] bool Retirement() noexcept
{
	FEndpointRegistry Registry;
	FEndpointHandle A;
	FEndpointHandle B;
	FEndpointHandle C;
	FPairHandle Old;
	FDuplexPort OldA;
	FDuplexPort OldB;
	if (!Check(Registry.Prepare(Config(3, 1, 1)) == ETransportStatus::Success && Registry.RegisterEndpoint(1, A) == ETransportStatus::Success
		&& Registry.RegisterEndpoint(2, B) == ETransportStatus::Success && Registry.RegisterEndpoint(3, C) == ETransportStatus::Success
		&& Registry.Connect(A, B, Old, OldA, OldB) == ETransportStatus::Success, "single physical pair slot prepares"))
	{
		return false;
	}
	const FPairHandle Sentinel{999, 998, 997};
	FPairHandle Next = Sentinel;
	FDuplexPort NextA;
	FDuplexPort NextB;
	const std::byte Payload{7};
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	if (!Check(Registry.Connect(A, C, Next, NextA, NextB) == ETransportStatus::PairCapacity && Next == Sentinel
		&& OldA.Send.TrySend(10, std::span{&Payload, 1}) == ETransportStatus::Success
		&& OldA.Send.TrySend(11, std::span{&Payload, 1}) == ETransportStatus::Success
		&& Registry.DisconnectPair(Old) == ETransportStatus::Success && Registry.DisconnectPair(Old) == ETransportStatus::StalePair
		&& Registry.Connect(A, C, Next, NextA, NextB) == ETransportStatus::RetirementCapacity && Next == Sentinel,
		"active pair capacity differs from retained physical-slot exhaustion and disconnect always closes full queues")
		|| !Check(Registry.DisconnectEndpoint(C) == ETransportStatus::Success && Registry.RegisterEndpoint(3, C) == ETransportStatus::Success,
			"endpoint disconnect and reconnect succeed even when all physical pair slots are retained")
		|| !Check(Receive(OldB.Receive, A, B, 10, Payload) && Receive(OldB.Receive, A, B, 11, Payload)
			&& OldA.Send.TrySend(12, {}) == ETransportStatus::Closed && Registry.ReclaimRetired() == 0,
			"drained closed queues do not prove role references are quiescent"))
	{
		return false;
	}
	OldA = {};
	OldB = {};
	if (!Check(Registry.Connect(A, C, Next, NextA, NextB) == ETransportStatus::Success
		&& Next.Slot == Old.Slot && Next.Generation != Old.Generation && Registry.DisconnectPair(Old) == ETransportStatus::StalePair,
		"connect reclaims unique retired storage and rejects old generation"))
	{
		return false;
	}
	FWireMessage Out;
	return Check(NextB.Receive.TryReceive(Out) == ETransportStatus::Empty
		&& NextA.Send.TrySend(13, std::span{&Payload, 1}) == ETransportStatus::Success && Receive(NextB.Receive, A, C, 13, Payload)
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before, "recycled storage contains only newly bound traffic and allocates nothing");
}

[[nodiscard]] bool RetainedAndShutdown()
{
	FDuplexPort OldA;
	FDuplexPort OldB;
	FEndpointHandle A;
	FEndpointHandle B;
	const std::byte Old{1};
	const std::byte New{2};
	{
		FEndpointRegistry Registry;
		FPairHandle First;
		FPairHandle Second;
		FDuplexPort NewA;
		FDuplexPort NewB;
		if (!Check(Registry.Prepare(Config(2, 1, 2)) == ETransportStatus::Success
			&& Registry.RegisterEndpoint(1, A) == ETransportStatus::Success && Registry.RegisterEndpoint(2, B) == ETransportStatus::Success
			&& Registry.Connect(A, B, First, OldA, OldB) == ETransportStatus::Success
			&& OldA.Send.TrySend(11, std::span{&Old, 1}) == ETransportStatus::Success
			&& Registry.DisconnectPair(First) == ETransportStatus::Success
			&& Registry.Connect(A, B, Second, NewA, NewB) == ETransportStatus::Success && Second.Slot != First.Slot
			&& NewA.Send.TrySend(22, std::span{&New, 1}) == ETransportStatus::Success,
			"retained old ports cannot be rebound when a replacement uses another storage slot")
			|| !Check(Receive(OldB.Receive, A, B, 11, Old) && Receive(NewB.Receive, A, B, 22, New),
				"old and replacement queues retain separate accepted values"))
		{
			return false;
		}
		const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		if (!Check(Registry.Prepare(Config()) == ETransportStatus::Busy
			&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before,
			"retained old pools reject reprepare before allocation")
			|| !Check(NewA.Send.TrySend(23, std::span{&New, 1}) == ETransportStatus::Success
				&& NewA.Send.TrySend(24, std::span{&New, 1}) == ETransportStatus::Success, "silent consumer can leave its queue full"))
		{
			return false;
		}
		Registry.Shutdown();
		Registry.Shutdown();
		if (!Check(NewA.Send.TrySend(25, {}) == ETransportStatus::Closed && OldA.Send.TrySend(12, {}) == ETransportStatus::Closed
			&& Receive(NewB.Receive, A, B, 23, New) && Receive(NewB.Receive, A, B, 24, New),
			"shutdown closes full queues without client acknowledgment and preserves drainable values"))
		{
			return false;
		}
	}
	std::thread LastRelease([A = std::move(OldA), B = std::move(OldB)]() mutable
	{
		FWireMessage Output;
		if (A.Send.TrySend(7, {}) != ETransportStatus::Closed || B.Receive.TryReceive(Output) != ETransportStatus::Closed)
		{
			std::abort();
		}
	});
	LastRelease.join();
	return true;
}

[[nodiscard]] bool PreparationFailures() noexcept
{
	FEndpointRegistry Registry;
	FEndpointRegistryConfig Initial = Config(3, 1, 1);
	FEndpointHandle A;
	FEndpointHandle B;
	FPairHandle Pair;
	FDuplexPort First;
	FDuplexPort Second;
	const std::byte Payload{27};
	if (!Check(Registry.Prepare(Initial) == ETransportStatus::Success && Registry.RegisterEndpoint(1, A) == ETransportStatus::Success
		&& Registry.RegisterEndpoint(2, B) == ETransportStatus::Success && Registry.Connect(A, B, Pair, First, Second) == ETransportStatus::Success
		&& First.Send.TrySend(55, std::span{&Payload, 1}) == ETransportStatus::Success, "fault fixture retains an active pair and queued value"))
	{
		return false;
	}
	First = {};
	Second = {};
	const std::uintptr_t OldStorage = FEndpointTestAccess::Address(Registry, Pair);
	const FEndpointRegistryConfig Replacement = Config(4, 2, 3);
	FChannelCapacity Measured;
	FEndpointRegistry Measurement;
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	if (!Check(FEndpointRegistry::Measure(Replacement, Measured) == ETransportStatus::Success
		&& Measurement.Prepare(Replacement) == ETransportStatus::Success
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before == Measured.AllocationCount,
		"measure predicts every state, table, anchor and queue allocation"))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Measured.AllocationCount; ++Index)
	{
		ETransportStatus Result;
		{
			const RuntimeSupport::FAllocationFailureScope Failure(Index);
			Result = Registry.Prepare(Replacement);
		}
		FDuplexPort OutA;
		FDuplexPort OutB;
		FPairHandle Out{999, 998, 997};
		const FPairHandle Sentinel = Out;
		if (!Check(Result == ETransportStatus::AllocationFailure && FEndpointTestAccess::Address(Registry, Pair) == OldStorage
			&& FEndpointTestAccess::CheckRetainedValue(Registry, Pair)
			&& Registry.Connect(A, B, Out, OutA, OutB) == ETransportStatus::DuplicatePair && Out == Sentinel,
			"failure at every pool allocation preserves active pair, queued bytes, bindings and caller outputs"))
		{
			return false;
		}
	}
	FEndpointRegistryConfig TooSmall = Replacement;
	TooSmall.MaxReservedBytes = Measured.ReservedBytes - 1;
	const std::size_t LimitBefore = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	if (!Check(Registry.Prepare(TooSmall) == ETransportStatus::CapacityExceeded
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == LimitBefore,
		"total footprint budget rejects before allocation"))
	{
		return false;
	}
	TooSmall.MaxReservedBytes = Measured.ReservedBytes;
	FEndpointHandle NewA;
	return Check(Registry.Prepare(TooSmall) == ETransportStatus::Success
		&& Registry.RegisterEndpoint(1, NewA) == ETransportStatus::Success && NewA.Generation != A.Generation,
		"exact footprint budget permits replacement without resetting endpoint generation epoch");
}

[[nodiscard]] bool Limits() noexcept
{
	FEndpointRegistry Registry;
	const FChannelCapacity Sentinel{999, 998};
	FChannelCapacity Out = Sentinel;
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	FEndpointRegistryConfig Invalid = Config();
	Invalid.MaxActivePairs = Invalid.PairStorageSlots + 1;
	if (!Check(FEndpointRegistry::Measure(Invalid, Out) == ETransportStatus::InvalidConfiguration && Out == Sentinel,
		"active pair capacity cannot exceed physical storage"))
	{
		return false;
	}
	Invalid = Config();
	Invalid.Channel.MaxPayloadBytes = MaxInlinePayloadBytes + 1;
	if (!Check(Registry.Prepare(Invalid) == ETransportStatus::InvalidConfiguration, "endpoint payload limit is bounded by inline wire representation"))
	{
		return false;
	}
	Invalid = Config();
	Invalid.MaxEndpoints = std::numeric_limits<std::uint32_t>::max();
	if (!Check(Registry.Prepare(Invalid) == ETransportStatus::CapacityExceeded
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before,
		"count and byte limits are checked before any endpoint allocation"))
	{
		return false;
	}
	FEndpointRegistryConfig Empty = Config(0, 0, 0);
	FEndpointHandle Endpoint{99, 98, 97};
	const FEndpointHandle EndpointSentinel = Endpoint;
	return Check(Registry.Prepare(Empty) == ETransportStatus::Success
		&& Registry.RegisterEndpoint(1, Endpoint) == ETransportStatus::EndpointCapacity && Endpoint == EndpointSentinel,
		"zero-capacity registry is prepared, inert and bounded");
}

[[nodiscard]] bool DisconnectDuringPublication()
{
	for (bool bDisconnectWins : std::array<bool, 2>{{true, false}})
	{
		FEndpointRegistry Registry;
		FEndpointHandle A;
		FEndpointHandle B;
		FPairHandle Pair;
		FDuplexPort First;
		FDuplexPort Second;
		if (!Check(Registry.Prepare(Config(2, 1, 1)) == ETransportStatus::Success && Registry.RegisterEndpoint(1, A) == ETransportStatus::Success
			&& Registry.RegisterEndpoint(2, B) == ETransportStatus::Success && Registry.Connect(A, B, Pair, First, Second) == ETransportStatus::Success,
			"publication-race fixture prepares"))
		{
			return false;
		}
		std::barrier Copied(2);
		std::barrier Publish(2);
		std::barrier Finished(2);
		ETransportStatus CopiedStatus = ETransportStatus::NotPrepared;
		ETransportStatus Published = ETransportStatus::NotPrepared;
		std::thread Producer([Port = std::move(First.Send), &Copied, &Publish, &Finished, &CopiedStatus, &Published]() mutable
		{
			FChannelTestAccess::FReservation Reservation;
			CopiedStatus = FChannelTestAccess::Copy(Port, Reservation);
			Copied.arrive_and_wait();
			Publish.arrive_and_wait();
			Published = FChannelTestAccess::Publish(Port, Reservation);
			Finished.arrive_and_wait();
		});
		Copied.arrive_and_wait();
		bool bPassed = CopiedStatus == ETransportStatus::Success;
		if (bDisconnectWins)
		{
			bPassed &= Registry.DisconnectPair(Pair) == ETransportStatus::Success && Registry.ReclaimRetired() == 0;
			FWireMessage Out;
			bPassed &= Second.Receive.TryReceive(Out) == ETransportStatus::Closed;
		}
		Publish.arrive_and_wait();
		Finished.arrive_and_wait();
		if (bDisconnectWins)
		{
			bPassed &= Published == ETransportStatus::Closed;
		}
		else
		{
			bPassed &= Published == ETransportStatus::Success && Registry.DisconnectPair(Pair) == ETransportStatus::Success
				&& Receive(Second.Receive, A, B, 91, std::byte{19});
		}
		Producer.join();
		First = {};
		Second = {};
		bPassed &= Registry.ReclaimRetired() == 1;
		if (!Check(bPassed, "disconnect/publication barriers preserve winner semantics and keep copying-role storage alive"))
		{
			return false;
		}
	}
	return true;
}

[[nodiscard]] bool ExhaustionAndEndpointDisconnect() noexcept
{
	FEndpointRegistry Registry;
	FEndpointHandle A;
	FEndpointHandle B;
	FEndpointHandle Last;
	FEndpointHandle Untouched{99, 98, 97};
	const FEndpointHandle Sentinel = Untouched;
	FPairHandle Pair;
	FDuplexPort First;
	FDuplexPort Second;
	if (!Check(Registry.Prepare(Config(4, 1, 2)) == ETransportStatus::Success
		&& Registry.RegisterEndpoint(1, A) == ETransportStatus::Success && Registry.RegisterEndpoint(2, B) == ETransportStatus::Success,
		"epoch exhaustion fixture prepares"))
	{
		return false;
	}
	FEndpointTestAccess::SeedEpochs(Registry, std::numeric_limits<std::uint64_t>::max() - 1,
		std::numeric_limits<std::uint64_t>::max() - 1);
	if (!Check(Registry.RegisterEndpoint(3, Last) == ETransportStatus::Success
		&& Last.Generation == std::numeric_limits<std::uint64_t>::max()
		&& Registry.RegisterEndpoint(4, Untouched) == ETransportStatus::IdentityExhausted && Untouched == Sentinel
		&& Registry.Connect(A, B, Pair, First, Second) == ETransportStatus::Success
		&& Pair.Generation == std::numeric_limits<std::uint64_t>::max(), "last generation is usable but endpoint epoch cannot wrap"))
	{
		return false;
	}
	const std::byte Payload{7};
	const FPairHandle PairSentinel{99, 98, 97};
	FPairHandle Next = PairSentinel;
	FDuplexPort OtherA;
	FDuplexPort OtherB;
	if (!Check(First.Send.TrySend(10, std::span{&Payload, 1}) == ETransportStatus::Success
		&& First.Send.TrySend(11, std::span{&Payload, 1}) == ETransportStatus::Success
		&& Registry.DisconnectEndpoint(A) == ETransportStatus::Success && Registry.DisconnectEndpoint(A) == ETransportStatus::StaleEndpoint
		&& First.Send.TrySend(12, {}) == ETransportStatus::Closed
		&& Receive(Second.Receive, A, B, 10, Payload) && Receive(Second.Receive, A, B, 11, Payload),
		"endpoint disconnect invalidates its handle and closes a full pair without rejecting retirement")
		|| !Check(Registry.Connect(B, Last, Next, OtherA, OtherB) == ETransportStatus::IdentityExhausted && Next == PairSentinel
			&& OtherA.Send.TrySend(7, {}) == ETransportStatus::NotPrepared,
			"pair epoch exhaustion preserves outputs and does not reconnect retired storage"))
	{
		return false;
	}
	return true;
}

[[nodiscard]] bool ConcurrentDuplex()
{
	FEndpointRegistry Registry;
	FEndpointHandle A;
	FEndpointHandle B;
	FPairHandle Pair;
	FDuplexPort First;
	FDuplexPort Second;
	if (!Check(Registry.Prepare(Config(2, 1, 1)) == ETransportStatus::Success
		&& Registry.RegisterEndpoint(1, A) == ETransportStatus::Success && Registry.RegisterEndpoint(2, B) == ETransportStatus::Success
		&& Registry.Connect(A, B, Pair, First, Second) == ETransportStatus::Success, "threaded duplex fixture prepares"))
	{
		return false;
	}
	std::barrier Warmed(3);
	std::array<bool, 2> Passed{{true, true}};
	std::array<std::size_t, 2> Allocations{};
	std::array<std::size_t, 2> Attempts{};
	auto Exchange = [&](FDuplexPort Port, std::size_t Index, FEndpointHandle Source, FEndpointHandle Destination,
		std::uint32_t SentSchema, std::uint32_t ReceivedSchema)
	{
		Passed[Index] = AllocationProbe::Calibrate();
		Warmed.arrive_and_wait();
		const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		AllocationProbe::Begin();
		std::uint64_t Sent = 1;
		std::uint64_t Received = 1;
		constexpr std::uint64_t Total = 10000;
		while (Sent <= Total || Received <= Total)
		{
			if (Sent <= Total)
			{
				std::array<std::byte, 8> Payload;
				for (std::size_t Byte = 0; Byte < Payload.size(); ++Byte)
				{
					Payload[Byte] = static_cast<std::byte>((Sent >> (Byte * 8)) & 255);
				}
				const ETransportStatus Status = Port.Send.TrySend(SentSchema, Payload);
				if (Status == ETransportStatus::Success)
				{
					++Sent;
				}
				else
				{
					Passed[Index] &= Status == ETransportStatus::Full;
				}
			}
			if (Received <= Total)
			{
				FWireMessage Output;
				const ETransportStatus Status = Port.Receive.TryReceive(Output);
				if (Status == ETransportStatus::Success)
				{
					Passed[Index] &= Output.Header.Source == Destination && Output.Header.Destination == Source
						&& Output.Header.Schema == ReceivedSchema && Output.PayloadBytes == 8;
					for (std::size_t Byte = 0; Byte < 8; ++Byte)
					{
						Passed[Index] &= Output.Payload[Byte] == static_cast<std::byte>((Received >> (Byte * 8)) & 255);
					}
					++Received;
				}
				else
				{
					Passed[Index] &= Status == ETransportStatus::Empty;
				}
			}
			std::this_thread::yield();
		}
		Allocations[Index] = AllocationProbe::End();
		Attempts[Index] = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	};
	std::thread Left(Exchange, std::move(First), 0, A, B, 101, 202);
	std::thread Right(Exchange, std::move(Second), 1, B, A, 202, 101);
	Warmed.arrive_and_wait();
	Left.join();
	Right.join();
	return Check(Passed[0] && Passed[1] && Allocations[0] == 0 && Allocations[1] == 0 && Attempts[0] == 0 && Attempts[1] == 0,
		"arbitrary external threads exchange all duplex schemas and values with zero steady-state allocations");
}

struct FLeaseValue { std::uint64_t Value = 0; };

[[nodiscard]] bool UniquenessAndAllocations()
{
	auto Anchor = RuntimeSupport::TryMakeShared<FLeaseValue>();
	if (!Check(Anchor && Anchor.IsUnique() && !RuntimeSupport::TShared<FLeaseValue>{}.IsUnique(), "unique ownership excludes empty references"))
	{
		return false;
	}
	std::barrier Held(2);
	std::barrier Release(2);
	std::thread Reader([Lease = Anchor, &Held, &Release]() mutable
	{
		Held.arrive_and_wait();
		Release.arrive_and_wait();
		Lease->Value = 91;
		Lease.reset();
	});
	Held.arrive_and_wait();
	bool bPassed = !Anchor.IsUnique();
	Release.arrive_and_wait();
	while (!Anchor.IsUnique())
	{
		std::this_thread::yield();
	}
	bPassed &= Anchor->Value == 91;
	Reader.join();
	if (!Check(bPassed, "acquire uniqueness observes completed lease writes after cross-thread acq_rel release"))
	{
		return false;
	}
	FEndpointRegistry Registry;
	FEndpointHandle A;
	FEndpointHandle B;
	if (!Check(Registry.Prepare(Config(2, 1, 1)) == ETransportStatus::Success && Registry.RegisterEndpoint(1, A) == ETransportStatus::Success
		&& Registry.RegisterEndpoint(2, B) == ETransportStatus::Success && AllocationProbe::Calibrate(), "allocation fixture prepares and calibrates"))
	{
		return false;
	}
	bool bLoopPassed = true;
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	AllocationProbe::Begin();
	for (std::uint32_t Iteration = 0; Iteration < 100; ++Iteration)
	{
		FPairHandle Pair;
		FDuplexPort First;
		FDuplexPort Second;
		const std::byte Payload{9};
		bLoopPassed &= Registry.Connect(A, B, Pair, First, Second) == ETransportStatus::Success
			&& First.Send.TrySend(17, std::span{&Payload, 1}) == ETransportStatus::Success && Receive(Second.Receive, A, B, 17, Payload)
			&& Registry.DisconnectPair(Pair) == ETransportStatus::Success;
		First = {};
		Second = {};
		bLoopPassed &= Registry.ReclaimRetired() == 1;
	}
	const std::size_t Allocations = AllocationProbe::End();
	return Check(bLoopPassed && Allocations == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before,
		"connect, duplex traffic, disconnect, final release and reclamation use zero ordinary/aligned/RuntimeSupport allocations");
}
}

int main(int ArgumentCount, char** Arguments)
{
	using namespace Nexus::AITransport::Tests;
	const std::string_view Selected = ArgumentCount == 2 ? Arguments[1] : "all";
	bool bPassed = true;
	if (Selected == "routing" || Selected == "all")
	{
		bPassed &= Routing();
	}
	if (Selected == "identity" || Selected == "all")
	{
		bPassed &= IdentityAndLimits();
	}
	if (Selected == "retirement" || Selected == "all")
	{
		bPassed &= Retirement();
	}
	if (Selected == "shutdown" || Selected == "all")
	{
		bPassed &= RetainedAndShutdown();
	}
	if (Selected == "failures" || Selected == "all")
	{
		bPassed &= PreparationFailures();
	}
	if (Selected == "limits" || Selected == "all")
	{
		bPassed &= Limits();
	}
	if (Selected == "publication" || Selected == "all")
	{
		bPassed &= DisconnectDuringPublication();
	}
	if (Selected == "allocations" || Selected == "all")
	{
		bPassed &= UniquenessAndAllocations();
	}
	if (Selected == "exhaustion" || Selected == "all")
	{
		bPassed &= ExhaustionAndEndpointDisconnect();
	}
	if (Selected == "duplex" || Selected == "all")
	{
		bPassed &= ConcurrentDuplex();
	}
	if (Selected != "all" && Selected != "routing" && Selected != "identity" && Selected != "retirement" && Selected != "shutdown"
		&& Selected != "failures" && Selected != "limits" && Selected != "publication" && Selected != "allocations"
		&& Selected != "exhaustion" && Selected != "duplex")
	{
		return 2;
	}
	return bPassed ? 0 : 1;
}
