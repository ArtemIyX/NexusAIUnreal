#include "AIRuntime/RuntimeStimulusProtocol.h"
#include "AIRuntime/RuntimeInstance.h"
#include "RuntimeStimulusState.h"
#include "RuntimeStimulusTestSupport.h"
#include "RuntimeStimulusData.h"
#include "AIRuntime/RuntimeWorker.h"
#include "AIRuntime/RuntimeExecutionSession.h"
#include <thread>
#include <chrono>
#include <limits>
#include "../AITransport/TransportAllocationProbe.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <string_view>

namespace Nexus::AIRuntime::Tests
{
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #__VA_ARGS__); return false; } } while (false)
FRuntimeStimulusConfig StimulusConfig() noexcept
{
	FRuntimeStimulusConfig C; C.bEnabled = true; C.CategoryCount = 1;
	C.Categories[0] = {1, StimulusBus::EStimulusKind::Sound}; return C;
}
bool StimulusCodecTest()
{
	FStimulusCommandView Command; Command.Kind = EStimulusCommand::Emit;
	const std::array<std::byte, 3> Payload{std::byte{1}, std::byte{2}, std::byte{3}};
	Command.Event.Emitter = 8; Command.Event.Generation = 2; Command.Event.Sequence = 3; Command.Event.EmissionTick = 7;
	Command.Event.Category = 1; Command.Event.Position = {1, 2, 3}; Command.Event.Payload = Payload;
	std::array<std::byte, 4096> Bytes, Snapshot; std::size_t P = 0, S = 0;
	REQUIRE(EncodeStimulusCommand(Command, Bytes, Snapshot, P, S) == ERuntimeStatus::Ready);
	FStimulusCommandView Decoded;
	REQUIRE(DecodeStimulusCommand(std::span{Bytes}.first(P), std::span{Snapshot}.first(S), {}, Decoded) == ERuntimeStatus::Ready
		&& Decoded.Event.Emitter == 8 && Decoded.Event.Generation == 2 && Decoded.Event.Sequence == 3
		&& std::ranges::equal(Decoded.Event.Payload, Payload));
	const auto Preserved = Decoded;
	for (std::size_t Count = 0; Count < P; ++Count)
	{
		REQUIRE(DecodeStimulusCommand(std::span{Bytes}.first(Count), std::span{Snapshot}.first(S), {}, Decoded) != ERuntimeStatus::Ready
			&& Decoded.Event.Emitter == Preserved.Event.Emitter && Decoded.Event.Payload.data() == Preserved.Event.Payload.data());
	}
	const std::array<FAgentSourceKey, 1> Sources{{{10, 2, 3}}};
	const std::array<FStimulusFrameEvent, 1> Events{{{Sources[0], Command.Event, 100000}}};
	FStimulusFrameView Frame{7, 100000, {}, Sources, Events, {}};
	std::size_t FrameBytes = 0;
	REQUIRE(EncodeStimulusFrame(Frame, Bytes, FrameBytes) == ERuntimeStatus::Ready);
	std::array<FAgentSourceKey, 1> SourceStorage;
	std::array<FStimulusFrameEvent, 1> EventStorage;
	FStimulusFrameView Copy;
	REQUIRE(DecodeStimulusFrame(std::span{Bytes}.first(FrameBytes), {SourceStorage, EventStorage, {}}, Copy) == ERuntimeStatus::Ready
		&& Copy.Tick == 7 && Copy.Events.size() == 1 && Copy.Events[0].Source == Sources[0]
		&& Copy.Events[0].Input.Generation == 2 && Copy.Events[0].EmissionTimeUs == 100000);
	const auto SavedTick = Copy.Tick;
	EventStorage[0].Input.Emitter = 999;
	for (std::size_t Count = 0; Count < FrameBytes; ++Count)
	{
		REQUIRE(DecodeStimulusFrame(std::span{Bytes}.first(Count), {SourceStorage, EventStorage, {}}, Copy) != ERuntimeStatus::Ready
			&& Copy.Tick == SavedTick && EventStorage[0].Input.Emitter == 999);
	}
	auto A = StimulusConfig(), B = A;
	B.Categories[200].Id = 777; REQUIRE(A == B);
	B.Categories[0].Priority = 4; REQUIRE(!(A == B));
	B = A; B.CategoryCount = 257; REQUIRE(!(A == B) && !(B == B));
	std::array<FRuntimeStimulusAmbient, 1> Desired{};
	Desired[0].Id = 7; Desired[0].Generation = 3; Desired[0].Sequence = 5; Desired[0].Category = 1;
	Desired[0].Strength = 2; Desired[0].Radius = 4;
	FStimulusCommandView Reconcile; Reconcile.Kind = EStimulusCommand::ReconcileAmbientSnapshot;
	Reconcile.SnapshotSequence = 9; Reconcile.Desired = Desired;
	std::array<std::byte, 19> Header;
	std::array<std::byte, 58> DesiredSnapshot;
	REQUIRE(EncodeStimulusCommand(Reconcile, Header, DesiredSnapshot, P, S) == ERuntimeStatus::Ready && P == 19 && S == 58);
	DesiredSnapshot.fill(std::byte{0x5a});
	const auto SavedSnapshot = DesiredSnapshot;
	std::array<std::byte, sizeof(Desired)> SavedDesired;
	std::ranges::copy(std::as_bytes(std::span{Desired}), SavedDesired.begin());
	P = 777; S = 888;
	REQUIRE(EncodeStimulusCommand(Reconcile, std::as_writable_bytes(std::span{Desired}).first(Header.size()),
		DesiredSnapshot, P, S) == ERuntimeStatus::InvalidConfiguration
		&& P == 777 && S == 888 && DesiredSnapshot == SavedSnapshot
		&& std::ranges::equal(std::as_bytes(std::span{Desired}), SavedDesired));
	return true;
}
bool StimulusEventsTest()
{
	auto Fixture = RuntimeSupport::TryMakeUnique<FStimulusTestFixture>();
	REQUIRE(Fixture && Fixture->Prepare(StimulusConfig()));
	const std::array<std::byte, 128> Payload{};
	for (std::uint32_t Source = 0; Source < 4; ++Source)
	{
		for (std::uint32_t Index = 0; Index < 64; ++Index)
		{
			auto C = Emit(Index + 1); C.Event.Payload = Payload; C.Event.Position.X = float(Index);
			REQUIRE(Fixture->Clients[Source].Send(C));
		}
		for (std::uint32_t Index = 0; Index < 16; ++Index)
		{
			FStimulusCommandView C; C.Kind = EStimulusCommand::StartAmbient;
			C.Ambient.Id = Index + 1; C.Ambient.Generation = 1; C.Ambient.Sequence = 1; C.Ambient.Category = 1;
			C.Ambient.Strength = 2; C.Ambient.Radius = 3;
			REQUIRE(Fixture->Clients[Source].Send(C));
		}
	}
	REQUIRE(Fixture->Advance() && Fixture->Frame.Events.size() == 256 && Fixture->Frame.Ambient.size() == 64
		&& Fixture->Publication.ByteCount == 59868 && Fixture->Frame.Stats.Candidates == 256);
	for (const auto& Event : Fixture->Frame.Events)
	{
		REQUIRE(Event.Source.Id >= 10 && Event.Source.Id <= 13 && Event.Source.Generation == 1
			&& Event.Source.Connection == Event.Source.Id && Event.Input.Payload.size() == 128 && Event.Input.EmissionTick == 0);
	}
	FStimulusCommandReply Reply;
	for (std::uint32_t Source = 0; Source < 4; ++Source)
	{
		for (std::uint32_t Index = 0; Index < 80; ++Index)
		{
			REQUIRE(Fixture->Clients[Source].Receive(Reply));
			REQUIRE(Index < 64 ? Reply.Disposition == EStimulusDisposition::Selected
				: Reply.Disposition == EStimulusDisposition::Visible && Reply.bDesiredVisible);
		}
	}
	REQUIRE(Fixture->Advance() && Fixture->Frame.Events.empty() && Fixture->Frame.Ambient.empty());
	auto Isolated = RuntimeSupport::TryMakeUnique<FStimulusTestFixture>();
	REQUIRE(Isolated && Isolated->Prepare(SmallStimulusConfig()));
	REQUIRE(Isolated->Clients[0].Send(Emit(1)));
	auto Bad = Emit(2);
	std::array<std::byte, 4096> Bytes, Snapshot; std::size_t P = 0, S = 0;
	REQUIRE(EncodeStimulusCommand(Bad, Bytes, Snapshot, P, S) == ERuntimeStatus::Ready);
	Bytes[43] = std::byte{0}; Bytes[44] = std::byte{0}; Bytes[45] = std::byte{0xc0}; Bytes[46] = std::byte{0x7f};
	REQUIRE(Isolated->Clients[0].SendRaw(std::span{Bytes}.first(P)) && Isolated->Clients[1].Send(Emit(1))
		&& Isolated->Advance() && Isolated->Frame.Events.size() == 1 && Isolated->Frame.Events[0].Source.Id == 11);
	REQUIRE(Isolated->Clients[0].Receive(Reply) && Reply.Disposition == EStimulusDisposition::Invalid);
	AITransport::FRequestReply Rejected;
	REQUIRE(Isolated->Clients[0].Replies.TryReceive(Rejected) == AITransport::ETransportStatus::Success
		&& Rejected.Completion.Outcome == AITransport::ERequestOutcome::HandlerFailed);
	REQUIRE(Isolated->Clients[1].Receive(Reply) && Reply.Disposition == EStimulusDisposition::Selected);
	for (std::uint64_t Sequence = 1; Sequence <= 5; ++Sequence) { REQUIRE(Isolated->Clients[0].Send(Emit(Sequence, Isolated->Tick))); }
	REQUIRE(Isolated->Clients[1].Send(Emit(2, Isolated->Tick)) && Isolated->Advance()
		&& Isolated->Frame.Events.size() == 1 && Isolated->Frame.Events[0].Source.Id == 11);
	for (unsigned Index = 0; Index < 5; ++Index) { REQUIRE(Isolated->Clients[0].Receive(Reply) && Reply.Disposition == EStimulusDisposition::Capacity); }
	REQUIRE(Isolated->Clients[1].Receive(Reply));
	REQUIRE(Isolated->Call(0, Emit(1, Isolated->Tick), Reply) && Reply.Disposition == EStimulusDisposition::Selected);
	REQUIRE(Isolated->Runtime->DetachRequestServer(Isolated->Owner, 10) == ERuntimeStatus::Ready
		&& Isolated->Clients[2].Prepare(12, false, 1, 12, 98)
		&& Isolated->Runtime->AttachRequestServer(Isolated->Owner, std::move(Isolated->Clients[2].Reader), std::move(Isolated->Clients[2].Writer)) == ERuntimeStatus::Ready);
	REQUIRE(Isolated->Clients[2].Send(Emit(1, Isolated->Tick)) && Isolated->Clients[1].Send(Emit(3, Isolated->Tick))
		&& Isolated->Advance() && Isolated->Frame.Events.size() == 1 && Isolated->Frame.Events[0].Source.Id == 11);
	REQUIRE(Isolated->Clients[2].Replies.TryReceive(Rejected) == AITransport::ETransportStatus::Success
		&& Rejected.Completion.Outcome == AITransport::ERequestOutcome::HandlerFailed && Rejected.GetPayload().empty());
	auto Ranked = RuntimeSupport::TryMakeUnique<FStimulusTestFixture>();
	auto RankedConfig = SmallStimulusConfig(); RankedConfig.MaxOutputEvents = 1;
	REQUIRE(Ranked && Ranked->Prepare(RankedConfig) && Ranked->Clients[0].Send(Emit()) && Ranked->Clients[1].Send(Emit())
		&& Ranked->Advance() && Ranked->Frame.Events.size() == 1 && Ranked->Frame.Stats.DroppedForEventCap == 1);
	unsigned Selected = 0, Dropped = 0;
	for (unsigned Source = 0; Source < 2; ++Source)
	{
		REQUIRE(Ranked->Clients[Source].Receive(Reply));
		Selected += Reply.Disposition == EStimulusDisposition::Selected; Dropped += Reply.Disposition == EStimulusDisposition::Dropped;
	}
	REQUIRE(Selected == 1 && Dropped == 1);
	REQUIRE(Ranked->Call(0, Emit(), Reply) && Reply.Disposition == EStimulusDisposition::Duplicate && Ranked->Frame.Events.empty());
	REQUIRE(Ranked->Call(1, Emit(), Reply) && Reply.Disposition == EStimulusDisposition::Duplicate && Ranked->Frame.Events.empty());
	return true;
}
bool StimulusIdentityTest()
{
	auto C = SmallStimulusConfig(); C.RecentInputs = 2; C.MaxInputAgeTicks = 140;
	auto Fixture = RuntimeSupport::TryMakeUnique<FStimulusTestFixture>();
	REQUIRE(Fixture && Fixture->Prepare(C));
	FStimulusCommandReply Reply; auto First = Emit();
	REQUIRE(Fixture->Call(0, First, Reply) && Reply.Disposition == EStimulusDisposition::Selected);
	REQUIRE(Fixture->Call(0, First, Reply) && Reply.Disposition == EStimulusDisposition::Duplicate && Fixture->Frame.Events.empty());
	auto Conflict = First; Conflict.Event.Strength = 7;
	REQUIRE(Fixture->Call(0, Conflict, Reply) && Reply.Disposition == EStimulusDisposition::Conflict && Fixture->Frame.Events.empty());
	REQUIRE(Fixture->Call(1, First, Reply) && Reply.Disposition == EStimulusDisposition::Selected
		&& Fixture->Frame.Events[0].Source == Fixture->Clients[1].Source);
	auto Second = Emit(2, Fixture->Tick);
	REQUIRE(Fixture->Call(0, Second, Reply) && Reply.Disposition == EStimulusDisposition::Selected);
	auto Third = Emit(3, Fixture->Tick);
	REQUIRE(Fixture->Call(0, Third, Reply) && Reply.Disposition == EStimulusDisposition::Selected);
	REQUIRE(Fixture->Call(0, First, Reply) && Reply.Disposition == EStimulusDisposition::Stale && Fixture->Frame.Events.empty());
	REQUIRE(Fixture->Call(0, Second, Reply) && Reply.Disposition == EStimulusDisposition::Duplicate);
	auto NextGeneration = Emit(1, Fixture->Tick, 1, 2);
	REQUIRE(Fixture->Call(0, NextGeneration, Reply) && Reply.Disposition == EStimulusDisposition::Selected
		&& Fixture->Frame.Events[0].Input.Generation == 2);
	REQUIRE(Fixture->Call(0, Emit(4, Fixture->Tick), Reply) && Reply.Disposition == EStimulusDisposition::Stale);
	REQUIRE(Fixture->Call(0, Third, Reply) && Reply.Disposition == EStimulusDisposition::Duplicate);
	REQUIRE(Fixture->Call(0, Emit(2, Fixture->Tick, 1, 2), Reply) && Reply.Disposition == EStimulusDisposition::Selected);
	REQUIRE(Fixture->Call(0, Third, Reply) && Reply.Disposition == EStimulusDisposition::Stale);
	for (std::uint64_t Id = 2; Id <= 4; ++Id) { REQUIRE(Fixture->Call(0, Emit(1, Fixture->Tick, Id), Reply) && Reply.Disposition == EStimulusDisposition::Selected); }
	REQUIRE(Fixture->Call(0, Emit(1, Fixture->Tick, 5), Reply) && Reply.Disposition == EStimulusDisposition::Capacity);
	auto Big = RuntimeSupport::TryMakeUnique<FStimulusTestFixture>();
	REQUIRE(Big && Big->Prepare(C));
	const auto Maximum = (std::numeric_limits<std::uint64_t>::max)();
	auto Huge = Emit(Maximum, 0, Maximum, Maximum);
	REQUIRE(Big->Call(0, Huge, Reply) && Reply.Disposition == EStimulusDisposition::Selected
		&& Big->Frame.Events[0].Input.Emitter == Maximum && Big->Frame.Events[0].Input.Generation == Maximum
		&& Big->Frame.Events[0].Input.Sequence == Maximum);
	REQUIRE(Big->Call(0, Huge, Reply) && Reply.Disposition == EStimulusDisposition::Duplicate);
	auto Old = Huge; Old.Event.Generation = 1; Old.Event.Sequence = 1;
	REQUIRE(Big->Call(0, Old, Reply) && Reply.Disposition == EStimulusDisposition::Stale);
	return true;
}
FStimulusCommandView AmbientCommand(std::uint64_t Id, std::uint64_t Generation, std::uint64_t Tick) noexcept
{
	FStimulusCommandView C; C.Kind = EStimulusCommand::StartAmbient;
	C.Ambient.Id = Id; C.Ambient.Generation = Generation; C.Ambient.Sequence = 1;
	C.Ambient.EmissionTick = Tick; C.Ambient.Category = 1; C.Ambient.Strength = 2; C.Ambient.Radius = 3;
	return C;
}
bool StimulusAmbientTest()
{
	auto Fixture = RuntimeSupport::TryMakeUnique<FStimulusTestFixture>();
	REQUIRE(Fixture && Fixture->Prepare(SmallStimulusConfig()));
	FStimulusCommandReply Reply;
	for (std::uint64_t Id = 1; Id <= 4; ++Id) { REQUIRE(Fixture->Clients[0].Send(AmbientCommand(Id, 1, 0))); }
	REQUIRE(Fixture->Advance() && Fixture->Frame.Ambient.size() == 4);
	for (unsigned Index = 0; Index < 4; ++Index) { REQUIRE(Fixture->Clients[0].Receive(Reply) && Reply.bDesiredVisible); }
	for (std::uint64_t Id = 1; Id <= 4; ++Id) { REQUIRE(Fixture->Clients[0].Send(AmbientCommand(Id, 2, Fixture->Tick))); }
	REQUIRE(Fixture->Advance() && Fixture->Frame.Ambient.size() == 4);
	for (unsigned Index = 0; Index < 4; ++Index) { REQUIRE(Fixture->Clients[0].Receive(Reply) && !Reply.bDesiredVisible); }
	unsigned Stops = 0, Starts = 0;
	for (const auto& Control : Fixture->Frame.Ambient)
	{
		if (Control.Operation == StimulusBus::EAmbientOperation::Stop) { ++Stops; REQUIRE(Control.Value.Generation == 1); }
		else { ++Starts; REQUIRE(Control.Value.Generation == 2); }
	}
	REQUIRE(Stops == 2 && Starts == 2 && Fixture->Advance() && Fixture->Frame.Ambient.size() == 4);
	FStimulusCommandView Counters;
	REQUIRE(Fixture->Call(0, Counters, Reply) && Reply.bDesiredVisible);
	auto Stop = AmbientCommand(1, 1, Fixture->Tick); Stop.Kind = EStimulusCommand::StopAmbient; Stop.Ambient.Sequence = 2;
	REQUIRE(Fixture->Call(0, Stop, Reply) && Reply.Disposition == EStimulusDisposition::Stale && Fixture->Frame.Ambient.empty());
	Stop.Ambient.Generation = 2;
	REQUIRE(Fixture->Call(0, Stop, Reply) && Reply.Disposition == EStimulusDisposition::Visible
		&& Fixture->Frame.Ambient.size() == 1 && Fixture->Frame.Ambient[0].Operation == StimulusBus::EAmbientOperation::Stop);
	REQUIRE(Fixture->Call(0, Stop, Reply) && Reply.Disposition == EStimulusDisposition::Duplicate);
	auto Resurrection = AmbientCommand(1, 2, Fixture->Tick); Resurrection.Ambient.Sequence = 3;
	REQUIRE(Fixture->Call(0, Resurrection, Reply) && Reply.Disposition == EStimulusDisposition::Stale);
	REQUIRE(Fixture->Call(0, AmbientCommand(1, 3, Fixture->Tick), Reply) && Reply.Disposition == EStimulusDisposition::Visible);
	auto Replace = AmbientCommand(1, 3, Fixture->Tick); Replace.Kind = EStimulusCommand::ReplaceAmbient;
	Replace.Ambient.Sequence = 2; Replace.Replacement = AmbientCommand(1, 4, Fixture->Tick).Ambient;
	REQUIRE(Fixture->Call(0, Replace, Reply) && Reply.bDesiredVisible && Fixture->Frame.Ambient.size() == 2
		&& Fixture->Frame.Ambient[0].Operation == StimulusBus::EAmbientOperation::Stop
		&& Fixture->Frame.Ambient[0].Value.Generation == 3 && Fixture->Frame.Ambient[1].Value.Generation == 4);
	std::array<FRuntimeStimulusAmbient, 1> Desired{AmbientCommand(1, 4, Fixture->Tick).Ambient};
	Desired[0].Sequence = 2;
	FStimulusCommandView Snapshot; Snapshot.Kind = EStimulusCommand::ReconcileAmbientSnapshot; Snapshot.SnapshotSequence = 1; Snapshot.Desired = Desired;
	REQUIRE(Fixture->Call(0, Snapshot, Reply) && !Reply.bDesiredVisible && Fixture->Frame.Ambient.size() == 4);
	REQUIRE(Fixture->Advance() && Fixture->Frame.Ambient.size() == 1);
	REQUIRE(Fixture->Call(0, AmbientCommand(5, 1, Fixture->Tick), Reply) && Reply.Disposition == EStimulusDisposition::Capacity);
	Fixture->Clients[0].Requests.RequestClose();
	REQUIRE(Fixture->Clients[1].Send(Emit(1, Fixture->Tick)) && Fixture->Advance()
		&& Fixture->Frame.Events.size() == 1 && Fixture->Frame.Events[0].Source.Id == 11
		&& Fixture->Frame.Ambient.size() == 1 && Fixture->Frame.Ambient[0].Source.Id == 10
		&& Fixture->Frame.Ambient[0].Operation == StimulusBus::EAmbientOperation::Stop);
	return true;
}
bool StimulusFramesTest()
{
	auto Fixture = RuntimeSupport::TryMakeUnique<FStimulusTestFixture>();
	auto C = SmallStimulusConfig(); C.PinLifetimeTicks = 100;
	REQUIRE(Fixture && Fixture->Prepare(C));
	FStimulusCommandReply Reply;
	REQUIRE(Fixture->Call(0, Emit(), Reply));
	const auto Original = Fixture->Bytes; const auto OriginalBytes = Fixture->Publication.ByteCount;
	FStimulusCommandView Pin; Pin.Kind = EStimulusCommand::PinFrame; Pin.FrameTick = Fixture->Tick;
	REQUIRE(Fixture->Call(0, Pin, Reply) && Reply.Disposition == EStimulusDisposition::Ready);
	const auto First = Reply.Pin; Pin.FrameTick = 0;
	REQUIRE(Fixture->Call(0, Pin, Reply) && Reply.Disposition == EStimulusDisposition::Ready);
	const auto Second = Reply.Pin;
	REQUIRE(Fixture->Call(0, Pin, Reply) && Reply.Disposition == EStimulusDisposition::Capacity);
	REQUIRE(Fixture->Call(1, Pin, Reply) && Reply.Disposition == EStimulusDisposition::Ready);
	REQUIRE(Fixture->Call(1, Pin, Reply) && Reply.Disposition == EStimulusDisposition::Ready);
	REQUIRE(Fixture->Call(1, Pin, Reply) && Reply.Disposition == EStimulusDisposition::Capacity);
	for (std::uint64_t Index = 2; Index <= 20; ++Index)
	{
		REQUIRE(Fixture->Call(1, Emit(Index, Fixture->Tick), Reply) && Fixture->Frame.Events.size() == 1);
	}
	FStimulusCommandView Read; Read.Kind = EStimulusCommand::ReadFrameChunk; Read.Pin = First;
	Read.Length = static_cast<std::uint16_t>(OriginalBytes);
	REQUIRE(Fixture->Call(1, Read, Reply) && Reply.Disposition == EStimulusDisposition::StalePin);
	REQUIRE(Fixture->Call(0, Read, Reply) && Reply.Disposition == EStimulusDisposition::Ready
		&& Reply.TotalBytes == OriginalBytes && std::equal(Reply.Chunk.begin(), Reply.Chunk.end(), Original.begin()));
	FStimulusCommandView Release; Release.Kind = EStimulusCommand::ReleaseFrame; Release.Pin = First;
	REQUIRE(Fixture->Call(0, Release, Reply) && Reply.Disposition == EStimulusDisposition::Ready);
	REQUIRE(Fixture->Call(0, Read, Reply) && Reply.Disposition == EStimulusDisposition::StalePin);
	for (unsigned Index = 0; Index < 101; ++Index) { REQUIRE(Fixture->Advance()); }
	Read.Pin = Second;
	REQUIRE(Fixture->Call(0, Read, Reply) && Reply.Disposition == EStimulusDisposition::StalePin);
	return true;
}
bool StimulusLifecycleTest()
{
	auto Fixture = RuntimeSupport::TryMakeUnique<FStimulusTestFixture>();
	REQUIRE(Fixture && Fixture->Prepare(SmallStimulusConfig()));
	FStimulusCommandReply Reply;
	REQUIRE(Fixture->Call(0, AmbientCommand(1, 1, 0), Reply));
	FStimulusCommandView Pin; Pin.Kind = EStimulusCommand::PinFrame;
	REQUIRE(Fixture->Call(0, Pin, Reply) && Reply.Disposition == EStimulusDisposition::Ready);
	const auto OldPin = Reply.Pin;
	REQUIRE(Fixture->Runtime->DetachRequestServer(Fixture->Owner, 10) == ERuntimeStatus::Ready
		&& Fixture->Advance() && Fixture->Frame.Ambient.size() == 1
		&& Fixture->Frame.Ambient[0].Operation == StimulusBus::EAmbientOperation::Stop);
	REQUIRE(Fixture->Clients[2].Prepare(10, false, 2, 100)
		&& Fixture->Runtime->AttachRequestServer(Fixture->Owner, std::move(Fixture->Clients[2].Reader), std::move(Fixture->Clients[2].Writer)) == ERuntimeStatus::Ready);
	FStimulusCommandView Read; Read.Kind = EStimulusCommand::ReadFrameChunk; Read.Pin = OldPin; Read.Length = 1;
	REQUIRE(Fixture->Call(2, Read, Reply) && Reply.Disposition == EStimulusDisposition::StalePin);
	REQUIRE(Fixture->Call(2, Emit(1, Fixture->Tick), Reply) && Fixture->Frame.Events[0].Source == FAgentSourceKey{10, 2, 100});
	REQUIRE(Fixture->Runtime->Pause(Fixture->Owner) == ERuntimeStatus::Ready);
	FRuntimeWorker Worker;
	REQUIRE(Worker.Start(Fixture->Runtime, Fixture->Owner) == ERuntimeWorkerStatus::Ready);
	const auto Stop = Worker.RequestStop();
	const auto Join = Worker.Join();
	REQUIRE(Stop == ERuntimeWorkerStatus::Ready && Join == ERuntimeWorkerStatus::Ready);
	FStageObservation Stage;
	REQUIRE(Worker.ReadStageObservation(StimulusStageId, Stage) == ERuntimeStatus::Ready
		&& Stage.FailureCount == 0 && Stage.LastStopStatus == ERuntimeStatus::Ready);
	return true;
}
bool StimulusFaultsTest()
{
	auto C = SmallStimulusConfig();
	std::uint64_t Bytes = 0;
	REQUIRE(FRuntimeStimulusState::Measure(C, Bytes) == ERuntimeStatus::Ready && Bytes != 0);
	auto TooSmall = C; TooSmall.MaxReservedBytes = Bytes - 1;
	FRuntimeStimulusState State;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(State.Prepare(TooSmall, 1, 1, 70, 1) != ERuntimeStatus::Ready
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	REQUIRE(State.Prepare(C, 1, 1, 70, 1) == ERuntimeStatus::Ready);
	const auto Sites = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	REQUIRE(Sites != 0 && State.SetSeeds({19, 23}) == ERuntimeStatus::Ready);
	auto* Old = State.Data.get();
	for (std::size_t Index = 0; Index < Sites; ++Index)
	{
		ERuntimeStatus Status;
		{ RuntimeSupport::FAllocationFailureScope Fault(Index); Status = State.Prepare(C, 2, 2, 70, 1); }
		REQUIRE(Status == ERuntimeStatus::AllocationFailure && State.Data.get() == Old
			&& State.GetSeeds() == FRuntimeStimulusSeeds{19, 23} && State.IsPristine());
	}
	REQUIRE(State.Prepare(C, 2, 2, 70, 1) == ERuntimeStatus::Ready && State.GetSeeds() == FRuntimeStimulusSeeds{19, 23});
	C.Categories[0].Id = 99;
	REQUIRE(State.Data->Config.Categories[0].Id == 1);
	const auto Preserved = State.GetSeeds();
	REQUIRE(State.SetSeeds({0, 1}) != ERuntimeStatus::Ready && State.GetSeeds() == Preserved);
	State.Shutdown();
	REQUIRE(State.GetSeeds() == Preserved);
	std::printf("stimulus prepared bytes=%llu cold allocation sites=%zu\n", static_cast<unsigned long long>(Bytes), Sites);
	return true;
}
bool StimulusAllocationsTest()
{
	auto Fixture = RuntimeSupport::TryMakeUnique<FStimulusTestFixture>();
	REQUIRE(Fixture && Fixture->Prepare(SmallStimulusConfig()) && AITransport::Tests::AllocationProbe::Calibrate());
	FStimulusCommandReply Reply;
	REQUIRE(Fixture->Call(0, Emit(), Reply));
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	bool Valid = true;
	AITransport::Tests::AllocationProbe::Begin();
	for (std::uint64_t Index = 2; Index <= 300; ++Index)
	{
		if (!Fixture->Call(0, Emit(Index, Fixture->Tick), Reply) || Reply.Disposition != EStimulusDisposition::Selected
			|| Fixture->Frame.Events.size() != 1) { Valid = false; break; }
		FStimulusCommandView Pin; Pin.Kind = EStimulusCommand::PinFrame;
		if (!Fixture->Call(0, Pin, Reply) || Reply.Disposition != EStimulusDisposition::Ready) { Valid = false; break; }
		FStimulusCommandView Release; Release.Kind = EStimulusCommand::ReleaseFrame; Release.Pin = Reply.Pin;
		if (!Fixture->Call(0, Release, Reply) || Reply.Disposition != EStimulusDisposition::Ready) { Valid = false; break; }
	}
	const auto Allocations = AITransport::Tests::AllocationProbe::End();
	REQUIRE(Valid && Allocations == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	std::printf("stimulus actual ports/frame/pin cycles=299 hot allocations=%zu\n", Allocations);
	return true;
}
struct FStimulusReplayEntry
{
	FAdmissionTraceRecord Record;
	std::array<std::byte, 4096> Request, Input, Reply, Snapshot;
	FAdmissionTraceBuffers Buffers() noexcept { return {Request, Input, Reply, Snapshot}; }
	FAdmissionReplayRecord View() const noexcept
	{
		return {Record, std::span{Request}.first(Record.RequestBytes), std::span{Input}.first(Record.InputSnapshotBytes),
			std::span{Reply}.first(Record.ReplyBytes), std::span{Snapshot}.first(Record.ReplySnapshotBytes)};
	}
};
bool StimulusReplayTest(bool Exhaustion = false)
{
	auto Fixture = RuntimeSupport::TryMakeUnique<FStimulusTestFixture>();
	REQUIRE(Fixture && Fixture->Prepare(SmallStimulusConfig(), true));
	FStimulusCommandReply Reply;
	REQUIRE(Fixture->Call(0, AmbientCommand(1, 1, 0), Reply));
	if (Exhaustion)
	{
		REQUIRE(Fixture->Call(0, AmbientCommand(2, 1, Fixture->Tick), Reply));
		auto Replace = AmbientCommand(1, 1, Fixture->Tick); Replace.Kind = EStimulusCommand::ReplaceAmbient;
		Replace.Ambient.Sequence = 2; Replace.Replacement = AmbientCommand(1, 2, Fixture->Tick).Ambient;
		REQUIRE(Fixture->Call(0, Replace, Reply));
	}
	FStimulusCommandView Pin; Pin.Kind = EStimulusCommand::PinFrame;
	REQUIRE(Fixture->Call(0, Pin, Reply) && Reply.Disposition == EStimulusDisposition::Ready);
	const auto Held = Reply.Pin;
	FStimulusCommandView Chunk; Chunk.Kind = EStimulusCommand::ReadFrameChunk; Chunk.Pin = Held; Chunk.Length = 16;
	REQUIRE(Fixture->Call(0, Chunk, Reply) && Reply.Chunk.size() == 16);
	REQUIRE(Fixture->Call(1, Emit(1, Fixture->Tick), Reply));
	FStimulusCommandView Release; Release.Kind = EStimulusCommand::ReleaseFrame; Release.Pin = Held;
	REQUIRE(Fixture->Call(0, Release, Reply) && Reply.Disposition == EStimulusDisposition::Ready);
	Fixture->Clients[0].Requests.RequestClose();
	REQUIRE(Fixture->Advance() && Fixture->Frame.Ambient.size() == (Exhaustion ? 2 : 1));
	if (!Exhaustion) { REQUIRE(Fixture->Frame.Ambient[0].ControlOrdinal == 2); }
	const auto Expected = Fixture->Bytes; const auto ExpectedPublication = Fixture->Publication;
	REQUIRE(Fixture->Runtime->Stop() == ERuntimeStatus::Ready);
	FPerceptionReplaySetup Setup;
	REQUIRE(Fixture->Runtime->ReadPerceptionReplaySetup(Fixture->Owner, Setup) == ERuntimeStatus::Ready);
	auto Entries = RuntimeSupport::TryMakeUnique<std::array<FStimulusReplayEntry, 8>>();
	REQUIRE(Entries);
	std::size_t Count = 0, ControlCount = 0;
	std::array<FAdmissionControlRecord, 4> Controls;
	for (std::uint64_t Source : {10, 11})
	{
		while (Count < Entries->size())
		{
			auto& Entry = (*Entries)[Count];
			const auto Status = Fixture->Runtime->TryExtractAdmissionTrace(Fixture->Owner, Source, Entry.Buffers(), Entry.Record);
			if (Status == ERuntimeStatus::Empty) { break; }
			REQUIRE(Status == ERuntimeStatus::Ready); ++Count;
		}
	}
	while (ControlCount < Controls.size())
	{
		const auto Status = Fixture->Runtime->TryExtractAdmissionControl(Fixture->Owner, Controls[ControlCount]);
		if (Status == ERuntimeStatus::Empty) { break; }
		REQUIRE(Status == ERuntimeStatus::Ready); ++ControlCount;
	}
	REQUIRE(Count == (Exhaustion ? 7 : 5) && ControlCount == 2);
	if (Exhaustion)
	{
		Setup.Stimulus.NextAmbientControl = UINT64_MAX - 2;
		unsigned Changed = 0;
		for (std::size_t Index = 0; Index < Count; ++Index)
		{
			auto& Entry = (*Entries)[Index]; FStimulusCommandView Command;
			REQUIRE(DecodeStimulusCommand(Entry.View().Request, Entry.View().InputSnapshot, {}, Command) == ERuntimeStatus::Ready);
			if ((Command.Kind == EStimulusCommand::StartAmbient && Command.Ambient.Id == 2) || Command.Kind == EStimulusCommand::ReplaceAmbient)
			{
				FStimulusCommandReply ExpectedReply;
				REQUIRE(DecodeStimulusReply(Entry.View().Reply, ExpectedReply) == ERuntimeStatus::Ready);
				ExpectedReply.Disposition = EStimulusDisposition::IdentityExhausted;
				std::size_t Written = 0;
				REQUIRE(EncodeStimulusReply(ExpectedReply, Entry.Reply, Written) == ERuntimeStatus::Ready && Written == Entry.Record.ReplyBytes);
				++Changed;
			}
		}
		REQUIRE(Changed == 2);
	}
	std::array<FAdmissionReplayRecord, 8> Records;
	for (std::size_t Index = 0; Index < Count; ++Index) { Records[Index] = (*Entries)[Index].View(); }
	for (bool Native : {false, true})
	{
		auto Replay = RuntimeSupport::TryMakeShared<FRuntimeInstance>(); FRuntimeOwner Owner;
		REQUIRE(Replay && Replay->Prepare(Setup.Config) == ERuntimeStatus::Ready && Replay->Start(Owner) == ERuntimeStatus::Ready
			&& Replay->PreparePerceptionReplay(Owner, Setup, std::span{Records}.first(Count), std::span{Controls}.first(ControlCount)) == ERuntimeStatus::Ready);
		std::array<std::byte, StimulusMaxFrameBytes> Actual; FStagePublication Publication; FStageObservation Stage;
		FRuntimeObservation Observation;
		if (Native)
		{
			REQUIRE(Replay->Pause(Owner) == ERuntimeStatus::Ready);
			FRuntimeWorker Worker;
			REQUIRE(Worker.Start(Replay, Owner) == ERuntimeWorkerStatus::Ready);
			bool Finished = false;
			const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
			while (std::chrono::steady_clock::now() < Deadline)
			{
				FRuntimeWorkerObservation O;
				if (Worker.TryObserve(O) == ERuntimeWorkerStatus::Ready && O.Runtime.Lifecycle == ERuntimeLifecycle::Stopped) { Finished = true; break; }
				std::this_thread::yield();
			}
			if (!Finished) { static_cast<void>(Worker.RequestStop()); }
			const auto Joined = Worker.Join();
			REQUIRE(Finished && Joined == ERuntimeWorkerStatus::Ready
				&& Worker.CopyStagePublication(StimulusStageId, Actual, Publication) == ERuntimeStatus::Ready
				&& Worker.ReadStageObservation(StimulusStageId, Stage) == ERuntimeStatus::Ready);
			FRuntimeWorkerObservation O;
			REQUIRE(Worker.TryObserve(O) == ERuntimeWorkerStatus::Ready); Observation = O.Runtime;
		}
		else
		{
			FRuntimeExecutionSession Session;
			REQUIRE(Replay->Pause(Owner) == ERuntimeStatus::Ready
				&& FRuntimeExecutionSession::Claim(Replay, Owner, Session, true) == ERuntimeStatus::Ready);
			FRuntimeAdvanceResult Result;
			const auto Advanced = Session.StepTicks(Fixture->Tick, Result);
			const auto Copied = Session.CopyStagePublication(StimulusStageId, Actual, Publication);
			const auto Observed = Session.ReadStageObservation(StimulusStageId, Stage);
			const auto RuntimeObserved = Session.TryObserve(Observation);
			REQUIRE(Advanced == ERuntimeStatus::Ready && Result.StageFailures == 0 && Result.AdmissionFailures == 0
				&& Copied == ERuntimeStatus::Ready && Observed == ERuntimeStatus::Ready && RuntimeObserved == ERuntimeStatus::Ready);
		}
		REQUIRE(Observation.Lifecycle == ERuntimeLifecycle::Stopped && Observation.Admission.ReplayMismatches == 0
			&& Observation.Stop.FailureCount == 0 && Observation.Stop.FirstFailure == ERuntimeStatus::Ready
			&& Stage.FailureCount == 0 && Stage.LastStopStatus == ERuntimeStatus::Ready
			&& (Exhaustion || (Publication == ExpectedPublication && std::equal(Actual.begin(), Actual.begin() + Publication.ByteCount, Expected.begin()))));
		if (Exhaustion)
		{
			FStimulusFrameView Frame;
			REQUIRE(DecodeStimulusFrame(std::span{Actual}.first(Publication.ByteCount),
				{Fixture->SourceStorage, Fixture->EventStorage, Fixture->AmbientStorage}, Frame) == ERuntimeStatus::Ready
				&& Frame.Events.empty() && Frame.Ambient.size() == 1 && Frame.Ambient[0].Value.Id == 1
				&& Frame.Ambient[0].Value.Generation == 1 && Frame.Ambient[0].ControlOrdinal == UINT64_MAX - 1
				&& Frame.Ambient[0].Operation == StimulusBus::EAmbientOperation::Stop);
			if (!Native) { Fixture->Bytes = Actual; Fixture->Publication = Publication; }
			else { REQUIRE(Publication == Fixture->Publication && std::equal(Actual.begin(), Actual.begin() + Publication.ByteCount, Fixture->Bytes.begin())); }
		}
	}
	return true;
}
}
int main(int Argc, char** Argv)
{
	if (Argc != 2) { return 2; }
	const std::string_view Case = Argv[1];
	if (Case == "codec") { return Nexus::AIRuntime::Tests::StimulusCodecTest() ? 0 : 1; }
	if (Case == "events") { return Nexus::AIRuntime::Tests::StimulusEventsTest() ? 0 : 1; }
	if (Case == "identity") { return Nexus::AIRuntime::Tests::StimulusIdentityTest() ? 0 : 1; }
	if (Case == "ambient") { return Nexus::AIRuntime::Tests::StimulusAmbientTest() ? 0 : 1; }
	if (Case == "frames") { return Nexus::AIRuntime::Tests::StimulusFramesTest() ? 0 : 1; }
	if (Case == "lifecycle") { return Nexus::AIRuntime::Tests::StimulusLifecycleTest() ? 0 : 1; }
	if (Case == "faults") { return Nexus::AIRuntime::Tests::StimulusFaultsTest() ? 0 : 1; }
	if (Case == "allocations") { return Nexus::AIRuntime::Tests::StimulusAllocationsTest() ? 0 : 1; }
	if (Case == "replay") { return (Nexus::AIRuntime::Tests::StimulusReplayTest() && Nexus::AIRuntime::Tests::StimulusReplayTest(true)) ? 0 : 1; }
	return 2;
}
