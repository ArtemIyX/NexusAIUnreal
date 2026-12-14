#include "AIRuntime/RuntimeInstance.h"
#include "AIRuntime/RuntimeProviders.h"
#include "AIRuntime/RuntimeWorker.h"
#include "AITransport/EndpointRegistry.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <barrier>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <string_view>
#include <thread>

namespace Nexus::AIRuntime::Tests
{
using namespace AITransport;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #__VA_ARGS__); return false; } } while (false)

constexpr std::uint64_t ProviderStage = 10;
constexpr std::uint32_t DispatchSchema = 51;
constexpr std::uint32_t ResultSchema = 52;
constexpr std::uint32_t AckSchema = 53;
constexpr std::size_t PacketBytes = 75;
using FPacket = std::array<std::byte, PacketBytes>;

void Put(FPacket& Packet, std::size_t Field, std::uint64_t Value) noexcept
{
	for (std::size_t Byte = 0; Byte < 8; ++Byte)
	{
		Packet[Field * 8 + Byte] = std::byte((Value >> (Byte * 8)) & 255);
	}
}

std::uint64_t Get(const FPacket& Packet, std::size_t Field) noexcept
{
	std::uint64_t Value = 0;
	for (std::size_t Byte = 0; Byte < 8; ++Byte)
	{
		Value |= std::uint64_t(std::to_integer<unsigned>(Packet[Field * 8 + Byte])) << (Byte * 8);
	}
	return Value;
}

FPacket Encode(const FProviderDispatchView& View) noexcept
{
	FPacket Packet;
	Put(Packet, 0, View.Key.Provider); Put(Packet, 1, View.Key.Incarnation); Put(Packet, 2, View.Key.Sequence);
	Put(Packet, 3, View.Peer.Source); Put(Packet, 4, View.Peer.Generation); Put(Packet, 5, View.Peer.Connection);
	Put(Packet, 6, View.Capability); Put(Packet, 7, View.Schema); Put(Packet, 8, View.ExpiryTick);
	Packet[72] = View.Revision[0]; Packet[73] = View.Data[0]; Packet[74] = View.Input[0];
	return Packet;
}

// The bounded wait is a watchdog, not the ordering mechanism. Every exit can release a blocked worker.
struct FTickGate
{
	std::mutex Mutex;
	std::condition_variable Changed;
	std::uint64_t Reached = 0;
	std::uint64_t Released = 0;
	bool bCancelled = false;
	bool bTimedOut = false;
	bool bBlocked = false;

	void At(std::uint64_t Tick, std::chrono::milliseconds Timeout = std::chrono::seconds(5)) noexcept
	{
		std::unique_lock Lock(Mutex);
		Reached = Tick;
		bBlocked = true;
		Changed.notify_all();
		const auto CanReturn = [&] { return bCancelled || Released >= Tick; };
		if (!Changed.wait_for(Lock, Timeout, CanReturn))
		{
			bTimedOut = true;
			Changed.notify_all();
			// Failure reporting must never transfer owner-only data back to a running worker.
			Changed.wait(Lock, CanReturn);
		}
		bBlocked = false;
	}
	bool Wait(std::uint64_t Tick) noexcept
	{
		std::unique_lock Lock(Mutex);
		return Changed.wait_for(Lock, std::chrono::seconds(5), [&] { return Reached >= Tick || bCancelled || bTimedOut; })
			&& Reached == Tick && !bCancelled && !bTimedOut;
	}
	bool Failed() noexcept
	{
		std::lock_guard Lock(Mutex);
		return bTimedOut;
	}
	void Release(std::uint64_t Tick) noexcept
	{
		std::lock_guard Lock(Mutex);
		Released = Tick;
		Changed.notify_all();
	}
	void Cancel() noexcept
	{
		std::lock_guard Lock(Mutex);
		bCancelled = true;
		Changed.notify_all();
	}
};

struct FSemanticOutput
{
	std::uint64_t Committed = 0;
	std::uint64_t Aborted = 0;
	std::uint64_t Completed = 0;
	std::uint64_t Sum = 0;
	std::uint64_t LastSequence = 0;
	bool operator==(const FSemanticOutput&) const = default;
};

class FProviderStage final : public IRuntimeStage
{
public:
	explicit FProviderStage(FDuplexPort&& InPort, std::uint32_t InRequests = 1, FTickGate* InGate = nullptr) noexcept
		: Port(std::move(InPort)), RequestCount(InRequests), Gate(InGate) {}

	bool Prepare() noexcept
	{
		FProviderLedgerConfig Config;
		Config.MaxBindings = 1; Config.MaxTicketsPerBinding = 4;
		Config.MaxInputBytes = 1; Config.MaxResultBytes = 1;
		const std::array Revision{std::byte{7}};
		const std::array Data{std::byte{11}};
		if (FProviderData::Prepare(71, Revision, Data, DataLease) != EProviderStatus::Ready
			|| Ledger.Prepare(Config) != EProviderStatus::Ready)
		{
			return false;
		}
		return Ledger.Bind({91, EProviderMode::ExternalAsync, 1, EProviderUnits::Metres,
			{20, 1, 1}, DispatchSchema, ResultSchema, 4}, {}, Binding) == EProviderStatus::Ready;
	}
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this) + Ledger.ReadCapacity().ReservedBytes; }
	FSemanticOutput Output;
	std::uint32_t StoppedTickets = 0;
	bool bOwnedInput = true;
	bool bRejectedBeforeMutation = false;
	FProviderDataLease DataLease;

private:
	void ResetForInstance() noexcept override { Output = {}; }
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		for (const FRuntimeRequestView& Request : Context.Requests())
		{
			if (Request.ReplyCapacity < 2)
			{
				bRejectedBeforeMutation = true;
				const auto Status = Context.CompleteRequest(Request.Key, AckSchema, {}, {}, ERequestOutcome::HandlerFailed);
				if (Status != ERuntimeStatus::Ready) { return Status; }
				continue;
			}
			const std::array Ack{std::byte{1}, std::byte{2}};
			if (Context.CompleteRequest(Request.Key, AckSchema, Ack) != ERuntimeStatus::Ready)
			{
				return ERuntimeStatus::AdmissionFailure;
			}
			if (Request.Schema != ResultSchema || Request.Payload.size() != PacketBytes)
			{
				return ERuntimeStatus::AdmissionFailure;
			}
			FPacket Packet;
			std::copy(Request.Payload.begin(), Request.Payload.end(), Packet.begin());
			const FProviderPeerKey Authenticated{Request.Key.Source, Request.Key.Generation, Request.Key.Connection};
			const FProviderWireKey Key{Get(Packet, 0), Get(Packet, 1), Get(Packet, 2)};
			const auto Status = Ledger.AdmitResult(Context.Tick(), Authenticated, Key, Get(Packet, 6),
				static_cast<std::uint32_t>(Get(Packet, 7)), std::span{Packet}.subspan(72, 1),
				EProviderStatus::Ready, std::span{Packet}.subspan(74, 1));
			if (Status != EProviderStatus::Ready) { return ERuntimeStatus::AdmissionFailure; }
		}
		if (Ledger.Tick(Context.Tick()) != EProviderStatus::Ready) { return ERuntimeStatus::AdmissionFailure; }
		for (std::uint32_t Index = 0; Index < Output.Committed; ++Index)
		{
			if (Polled[Index]) { continue; }
			std::array<std::byte, 1> Bytes;
			FProviderResult Result;
			const auto Status = Ledger.Poll(Tickets[Index], Bytes, Result);
			if (Status == EProviderStatus::Pending) { continue; }
			if (Status != EProviderStatus::Ready || Result.Outcome != EProviderStatus::Ready)
			{
				return ERuntimeStatus::AdmissionFailure;
			}
			Polled[Index] = true;
			++Output.Completed;
			Output.Sum += std::to_integer<unsigned>(Bytes[0]);
		}
		if (Output.Committed < RequestCount)
		{
			std::array Input{std::byte{31}};
			FProviderReservation Reservation;
			FProviderDispatchView View;
			if (Ledger.Reserve(Binding, Context.Tick(), {1, DispatchSchema, 100, Input, DataLease},
				Reservation, View) != EProviderStatus::Ready)
			{
				return ERuntimeStatus::AdmissionFailure;
			}
			Input[0] = std::byte{99};
			bOwnedInput &= View.Input[0] == std::byte{31};
			const FPacket Packet = Encode(View);
			const auto Sent = Port.Send.TrySend(DispatchSchema, Packet);
			if (Sent == ETransportStatus::Full)
			{
				if (Ledger.Abort(Reservation) != EProviderStatus::Ready) { return ERuntimeStatus::AdmissionFailure; }
				++Output.Aborted;
			}
			else
			{
				if (Sent != ETransportStatus::Success
					|| Ledger.Commit(Reservation, Tickets[Output.Committed]) != EProviderStatus::Ready)
				{
					return ERuntimeStatus::AdmissionFailure;
				}
				++Output.Committed;
				Output.LastSequence = View.Key.Sequence;
			}
		}
		const auto Published = Context.Publish(std::as_bytes(std::span{&Output, 1}));
		if (Gate) { Gate->At(Context.Tick()); }
		return Published;
	}
	ERuntimeStatus StopForInstance() noexcept override
	{
		Ledger.Stop();
		for (std::uint32_t Index = 0; Index < Output.Committed; ++Index)
		{
			if (Polled[Index]) { continue; }
			std::array<std::byte, 1> Bytes;
			FProviderResult Result;
			if (Ledger.Poll(Tickets[Index], Bytes, Result) != EProviderStatus::Ready
				|| Result.Outcome != EProviderStatus::Stopped)
			{
				return ERuntimeStatus::AdmissionFailure;
			}
			++StoppedTickets;
		}
		DataLease.reset();
		return ERuntimeStatus::Ready;
	}
	FProviderLedger Ledger;
	FProviderBinding Binding;
	FDuplexPort Port;
	std::array<FProviderTicket, 4> Tickets;
	std::array<bool, 4> Polled{};
	std::uint32_t RequestCount;
	FTickGate* Gate;
};

class FIndependentStage final : public IRuntimeStage
{
public:
	std::uint64_t Hash = 3;
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
private:
	void ResetForInstance() noexcept override { Hash = 3; }
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		Hash = Hash * 17 + 5;
		return Context.Publish(std::as_bytes(std::span{&Hash, 1}));
	}
};

FRuntimeConfig RuntimeConfig() noexcept
{
	FRuntimeConfig Config;
	Config.MaxAgents = 0; Config.MaxStages = 2; Config.MaxStageDependencies = 0;
	Config.MaxStageOutputBytes = sizeof(FSemanticOutput);
	Config.MaxCatchUpSteps = 1;
	Config.Admission.MaxStreams = 2; Config.Admission.MaxPendingPerStream = 4;
	Config.Admission.IntakePerStream = 4; Config.Admission.StageAdmissionsPerStream = 4;
	Config.Admission.MaxRequestBytes = PacketBytes; Config.Admission.MaxReplyBytes = 2;
	Config.Admission.MaxSnapshotBytes = 1; Config.Admission.TraceRecordsPerStream = 4;
	Config.Admission.MaxReplayRecords = 4;
	return Config;
}

struct FIngress
{
	FRequestChannel Channel;
	FRequestProducer Producer;
	FReplyConsumer Replies;
	FRequestReader Reader;
	FReplyWriter Writer;

	bool Prepare(std::uint32_t ReplyBytes = 2) noexcept
	{
		FRequestLimits Limits;
		Limits.MaxOutstanding = 4; Limits.RequestQueueSlots = 4; Limits.CancelQueueSlots = 4;
		Limits.TraceRecords = 4; Limits.MaxRequestBytes = PacketBytes; Limits.MaxReplyBytes = ReplyBytes;
		Limits.MaxSnapshotBytes = 1;
		return Channel.Prepare(Limits, {9, 1, 0}, {9, 20, 1}, {9, 99, 1}) == ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == ETransportStatus::Success;
	}
	bool Send(FPacket Packet, std::uint64_t Sequence = 1) noexcept
	{
		Put(Packet, 7, ResultSchema);
		// Claimed peer identity is deliberately false: authentication must use Runtime Request.Key.
		Put(Packet, 3, 999); Put(Packet, 4, 999); Put(Packet, 5, 999);
		Packet[74] = std::byte(std::to_integer<unsigned>(Packet[73]) + std::to_integer<unsigned>(Packet[74]));
		FRequestTicket Ticket;
		return Producer.TryRequest({Sequence, 0, ProviderStage, ResultSchema, Packet}, nullptr, Ticket) == ETransportStatus::Success;
	}
};

struct FRecorded
{
	FAdmissionTraceRecord Record;
	std::array<std::byte, PacketBytes> Request;
	std::array<std::byte, 2> Reply;
	FAdmissionTraceBuffers Buffers() noexcept { return {Request, {}, Reply, {}}; }
	FAdmissionReplayRecord Replay() const noexcept
	{
		return {Record, std::span{Request}.first(Record.RequestBytes), {},
			std::span{Reply}.first(Record.ReplyBytes), {}};
	}
};

struct FFixture
{
	RuntimeSupport::TShared<FRuntimeInstance> Runtime = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	RuntimeSupport::TShared<FProviderStage> Stage;
	RuntimeSupport::TShared<FIndependentStage> Independent;
	FRuntimeOwner Owner;
	FEndpointRegistry Outbound;
	FDuplexPort Provider;

	bool Prepare(std::uint32_t Requests = 1, FTickGate* Gate = nullptr, bool bFill = false) noexcept
	{
		FEndpointRegistryConfig Config;
		Config.MaxEndpoints = 2; Config.MaxActivePairs = 1; Config.PairStorageSlots = 1;
		Config.Channel = {2, PacketBytes, 64 * 1024};
		FEndpointHandle A, B; FPairHandle Pair; FDuplexPort RuntimePort;
		if (Outbound.Prepare(Config) != ETransportStatus::Success
			|| Outbound.RegisterEndpoint(99, A) != ETransportStatus::Success
			|| Outbound.RegisterEndpoint(20, B) != ETransportStatus::Success
			|| Outbound.Connect(A, B, Pair, RuntimePort, Provider) != ETransportStatus::Success)
		{
			return false;
		}
		if (bFill)
		{
			FPacket Dummy{};
			if (RuntimePort.Send.TrySend(DispatchSchema, Dummy) != ETransportStatus::Success
				|| RuntimePort.Send.TrySend(DispatchSchema, Dummy) != ETransportStatus::Success)
			{
				return false;
			}
		}
		Stage = RuntimeSupport::TryMakeShared<FProviderStage>(std::move(RuntimePort), Requests, Gate);
		Independent = RuntimeSupport::TryMakeShared<FIndependentStage>();
		const std::array<FStageRegistration, 2> Stages{{
			{{ProviderStage, 4, 1, 1}, Stage}, {{11, 5, 1, 1}, Independent}}};
		return Runtime && Stage && Independent && Stage->Prepare()
			&& Runtime->Prepare(RuntimeConfig(), Stages) == ERuntimeStatus::Ready
			&& Runtime->Start(Owner) == ERuntimeStatus::Ready;
	}
	bool Attach(FIngress& Ingress) noexcept
	{
		return Runtime->AttachRequestServer(Owner, std::move(Ingress.Reader), std::move(Ingress.Writer)) == ERuntimeStatus::Ready;
	}
	bool Step(std::uint64_t Count = 1) noexcept
	{
		FRuntimeAdvanceResult Out;
		return Runtime->StepTicks(Owner, Count, Out) == ERuntimeStatus::Ready
			&& Out.StageFailures == 0 && Out.AdmissionFailures == 0;
	}
	bool Receive(FPacket& Packet) noexcept
	{
		FWireMessage Message;
		if (Provider.Receive.TryReceive(Message) != ETransportStatus::Success || Message.PayloadBytes != PacketBytes)
		{
			return false;
		}
		std::copy_n(Message.Payload.begin(), PacketBytes, Packet.begin());
		return true;
	}
};

struct FWorkerCleanup
{
	FRuntimeWorker& Worker;
	FTickGate& Gate;
	~FWorkerCleanup()
	{
		static_cast<void>(Worker.RequestStop());
		Gate.Cancel();
		static_cast<void>(Worker.Join());
	}
};

bool Replay() noexcept
{
	FTickGate LiveGate;
	FFixture Live; FIngress Ingress; FPacket Packet;
	FRuntimeWorker LiveWorker;
	FWorkerCleanup LiveCleanup{LiveWorker, LiveGate};
	REQUIRE(Live.Prepare(1, &LiveGate) && Ingress.Prepare() && Live.Attach(Ingress)
		&& Live.Runtime->Pause(Live.Owner) == ERuntimeStatus::Ready
		&& LiveWorker.Start(Live.Runtime, Live.Owner) == ERuntimeWorkerStatus::Ready
		&& LiveGate.Wait(1));
	REQUIRE(Live.Receive(Packet) && Get(Packet, 2) == 1 && Packet[72] == std::byte{7}
		&& Packet[73] == std::byte{11} && Packet[74] == std::byte{31});
	REQUIRE(Ingress.Send(Packet));
	LiveGate.Release(1);
	REQUIRE(LiveGate.Wait(2));
	REQUIRE(LiveWorker.RequestStop() == ERuntimeWorkerStatus::Ready);
	LiveGate.Release(2);
	REQUIRE(LiveWorker.Join() == ERuntimeWorkerStatus::Ready && !LiveGate.Failed());
	REQUIRE(Live.Stage->Output == FSemanticOutput{1, 0, 1, 42, 1} && Live.Stage->bOwnedInput);
	FRequestReply Reply;
	REQUIRE(Ingress.Replies.TryReceive(Reply) == ETransportStatus::Success
		&& Reply.Completion.IntakeTick == 2 && Reply.Completion.CompletionTick == 2);
	FRecorded Recorded;
	REQUIRE(LiveWorker.TryExtractAdmissionTrace(20, Recorded.Buffers(), Recorded.Record) == ERuntimeStatus::Ready);
	REQUIRE(Recorded.Record.StageAdmissionTick == 2 && Recorded.Record.IntakeTick == 2
		&& Recorded.Record.ReplyBytes == 2 && Recorded.Reply[0] == std::byte{1});
	const FAdmissionReplayRecord Input = Recorded.Replay();
	FAdmissionControlRecord Stop;
	REQUIRE(LiveWorker.TryExtractAdmissionControl(Stop) == ERuntimeStatus::Ready
		&& Stop.Kind == EAdmissionControlKind::Stop && Stop.Tick == 2);
	FFixture Manual;
	REQUIRE(Manual.Prepare()
		&& Manual.Runtime->PrepareAdmissionReplay(Manual.Owner, std::span{&Input, 1}, std::span{&Stop, 1}) == ERuntimeStatus::Ready
		&& Manual.Step() && Manual.Step());
	REQUIRE(Manual.Stage->Output == Live.Stage->Output && Manual.Independent->Hash == Live.Independent->Hash);
	FTickGate Gate;
	FFixture Native;
	FRuntimeWorker Worker;
	FWorkerCleanup Cleanup{Worker, Gate};
	REQUIRE(Native.Prepare(1, &Gate)
		&& Native.Runtime->PrepareAdmissionReplay(Native.Owner, std::span{&Input, 1}, std::span{&Stop, 1}) == ERuntimeStatus::Ready
		&& Native.Runtime->Pause(Native.Owner) == ERuntimeStatus::Ready
		&& Worker.Start(Native.Runtime, Native.Owner) == ERuntimeWorkerStatus::Ready);
	REQUIRE(Gate.Wait(1) && Native.Receive(Packet));
	Gate.Release(1);
	REQUIRE(Gate.Wait(2));
	Gate.Release(2);
	REQUIRE(Worker.Join() == ERuntimeWorkerStatus::Ready && !Gate.Failed());
	FRuntimeWorkerObservation Observation;
	REQUIRE(Worker.TryObserve(Observation) == ERuntimeWorkerStatus::Ready
		&& Observation.Runtime.Admission.ReplayMismatches == 0);
	REQUIRE(Native.Stage->Output == Live.Stage->Output && Native.Independent->Hash == Live.Independent->Hash);
	return true;
}

bool Pressure() noexcept
{
	FTickGate Gate;
	FFixture Fixture;
	FRuntimeWorker Worker;
	FWorkerCleanup Cleanup{Worker, Gate};
	REQUIRE(Fixture.Prepare(3, &Gate, true)
		&& Fixture.Runtime->Pause(Fixture.Owner) == ERuntimeStatus::Ready
		&& Worker.Start(Fixture.Runtime, Fixture.Owner) == ERuntimeWorkerStatus::Ready
		&& Gate.Wait(1));
	REQUIRE(Fixture.Stage->Output == FSemanticOutput{0, 1, 0, 0, 0});
	FPacket Held, Dummy;
	REQUIRE(Fixture.Receive(Dummy) && Fixture.Receive(Dummy));
	Gate.Release(1);
	REQUIRE(Gate.Wait(2) && Fixture.Receive(Held) && Get(Held, 2) == 1 && Held[74] == std::byte{31});
	for (std::uint64_t Tick = 2; Tick < 11; ++Tick)
	{
		Gate.Release(Tick);
		REQUIRE(Gate.Wait(Tick + 1));
	}
	REQUIRE(Fixture.Stage->Output.Committed == 3 && Fixture.Stage->Output.Completed == 0
		&& Fixture.Stage->Output.LastSequence == 3 && Fixture.Stage->bOwnedInput);
	std::uint64_t ExpectedHash = 3;
	for (int Index = 0; Index < 11; ++Index) { ExpectedHash = ExpectedHash * 17 + 5; }
	// Both queue slots remain occupied while the silent provider holds the first owned request.
	auto Detached = Fixture.Stage->DataLease;
	REQUIRE(Worker.RequestStop() == ERuntimeWorkerStatus::Ready);
	Gate.Release(11);
	REQUIRE(Worker.Join() == ERuntimeWorkerStatus::Ready && !Gate.Failed() && Fixture.Stage->StoppedTickets == 3);
	REQUIRE(Fixture.Independent->Hash == ExpectedHash);
	REQUIRE(Fixture.Receive(Dummy) && Get(Dummy, 2) == 2);
	REQUIRE(Fixture.Receive(Dummy) && Get(Dummy, 2) == 3);
	Fixture.Stage.reset();
	Fixture.Runtime.reset();
	Fixture.Outbound.Shutdown();
	// Stop drained every ledger reference; the remaining immutable lease has no thread-affine deleter.
	REQUIRE(Held[74] == std::byte{31} && Detached && Detached.IsUnique());
	std::thread Release([Lease = std::move(Detached), Request = std::move(Held)]() mutable
	{
		Lease.reset();
		Request.fill(std::byte{0});
	});
	Release.join();
	return true;
}

bool GateTimeoutCase(bool bCancel) noexcept
{
	FTickGate Gate;
	std::barrier Started(2);
	std::atomic_bool Returned{false};
	std::thread Thread([&]
	{
		Started.arrive_and_wait();
		Gate.At(1, std::chrono::milliseconds(0));
		Returned.store(true, std::memory_order_release);
	});
	struct FThreadCleanup
	{
		FTickGate& Gate;
		std::thread& Thread;
		~FThreadCleanup()
		{
			Gate.Cancel();
			if (Thread.joinable()) { Thread.join(); }
		}
	} Cleanup{Gate, Thread};
	Started.arrive_and_wait();
	bool bFailedWhileBlocked = false;
	{
		std::unique_lock Lock(Gate.Mutex);
		const bool bSignalled = Gate.Changed.wait_for(Lock, std::chrono::seconds(5), [&] { return Gate.bTimedOut; });
		bFailedWhileBlocked = bSignalled && Gate.bBlocked && !Gate.bCancelled
			&& Gate.Reached == 1 && Gate.Released == 0;
	}
	REQUIRE(bFailedWhileBlocked && Gate.Failed() && !Gate.Wait(1)
		&& !Returned.load(std::memory_order_acquire));
	if (bCancel) { Gate.Cancel(); }
	else { Gate.Release(1); }
	Thread.join();
	REQUIRE(Returned.load(std::memory_order_acquire));
	return true;
}

bool GateTimeout() noexcept
{
	return GateTimeoutCase(false) && GateTimeoutCase(true);
}

bool Credits() noexcept
{
	FFixture Fixture; FIngress Ingress; FPacket Packet;
	REQUIRE(Fixture.Prepare() && Ingress.Prepare(1) && Fixture.Attach(Ingress) && Fixture.Step()
		&& Fixture.Receive(Packet) && Ingress.Send(Packet) && Fixture.Step());
	REQUIRE(Fixture.Stage->bRejectedBeforeMutation && Fixture.Stage->Output.Completed == 0);
	FRequestReply Reply;
	REQUIRE(Ingress.Replies.TryReceive(Reply) == ETransportStatus::Success
		&& Reply.Completion.Outcome == ERequestOutcome::HandlerFailed);
	REQUIRE(Fixture.Runtime->Stop() == ERuntimeStatus::Ready && Fixture.Stage->StoppedTickets == 1);
	return true;
}
}

int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests;
	if (Argc != 2) { return 2; }
	const std::string_view Case = Argv[1];
	const bool bPassed = Case == "replay" ? Replay() : Case == "pressure" ? Pressure() : Case == "credits" ? Credits() : Case == "gate" ? GateTimeout() : false;
	return bPassed ? 0 : 1;
}
