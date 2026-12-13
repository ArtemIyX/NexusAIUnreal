#include "RuntimeHearingData.h"
#include "AIRuntime/RuntimeSimulationTime.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <array>
#include <cstdio>
#include <string_view>
#include <thread>
#include <limits>

namespace Nexus::AIRuntime::Tests
{
#define REQUIRE(Expression)                                                                                                                \
	do                                                                                                                                     \
	{                                                                                                                                      \
		if (!(Expression))                                                                                                                 \
		{                                                                                                                                  \
			std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #Expression);                                                                \
			return false;                                                                                                                  \
		}                                                                                                                                  \
	} while (false)
constexpr FAgentSourceKey Owner{10, 1, 1}, Other{20, 1, 1}, Emitter{30, 1, 1};
FRuntimeHearingConfig Config()
{
	FRuntimeHearingConfig C;
	C.bEnabled = true;
	C.MaxSources = 2;
	C.MaxListeners = 4;
	C.MaxListenersPerSource = 2;
	C.MaxSampleHistoryPerListener = 16;
	C.MaxPendingPairs = 8;
	C.MaxPathFacts = 8;
	C.MaxResults = 8;
	C.MaxResultsPerSource = 4;
	C.MaxInputEvents = 4;
	C.MaxInputAmbientControls = 4;
	C.WorkPerTick = 8;
	C.ArrivalsPerTick = 8;
	C.MaxFrameBytes = 4096;
	C.CategoryCount = 1;
	C.Categories[0] = {1, Hearing::EHearingBand::Low, 10000, 0, 0};
	C.PathPolicy = EHearingPathPolicy::Flat;
	return C;
}
FHearingListenerSample Sample(std::uint64_t Tick, std::uint64_t Revision = 1, double Floor = 0)
{
	FHearingListenerSample S;
	S.Tick = Tick;
	S.Revision = Revision;
	S.Position = {1, 0, 0};
	(void)SimulationTickToMicroseconds(Tick, 70, 1, S.Reception.SampleTimeUs);
	S.Reception.EnvironmentDb = Floor;
	return S;
}
FHearingListenerKey Register(FRuntimeHearingData& D, FAgentSourceKey Source = Owner, std::uint64_t Id = 1)
{
	FHearingCommandView C;
	C.Kind = EHearingCommand::RegisterListener;
	C.ListenerId = Id;
	C.Sample = Sample(0);
	const auto R = D.Command(Source, C, D.LastTick);
	return R.Disposition == EHearingDisposition::Ready ? R.Listener : FHearingListenerKey{};
}
FHearingCommandReply Update(FRuntimeHearingData& D, FHearingListenerKey Key, std::uint64_t Tick, double Floor = 0)
{
	FHearingCommandView C;
	C.Kind = EHearingCommand::UpdateListener;
	C.ListenerId = Key.Id;
	C.ListenerIncarnation = Key.Incarnation;
	C.Sample = Sample(Tick, Tick + 1, Floor);
	return D.Command(Key.Source, C, Tick);
}
struct FSoundFixture
{
	std::array<std::byte, HearingAcousticPayloadBytes> Bytes{};
	FStimulusFrameEvent Event;
	FSoundFixture(std::uint64_t Sequence = 1, double Db = 80, std::uint64_t Tick = 1)
	{
		std::size_t Written = 0;
		(void)EncodeHearingAcousticPayload({1, Db}, Bytes, Written);
		Event.Source = Emitter;
		Event.Input.Emitter = 1;
		Event.Input.Generation = 1;
		Event.Input.Sequence = Sequence;
		Event.Input.EmissionTick = Tick;
		Event.Input.Category = 1;
		Event.Input.Payload = Bytes;
		Event.Input.Strength = -1234;
		(void)SimulationTickToMicroseconds(Tick, 70, 1, Event.EmissionTimeUs);
	}
	FStimulusLogicalKey Key() const
	{
		return {Event.Source, Event.Input.Emitter, Event.Input.Generation, Event.Input.Sequence};
	}
	void Intake(FRuntimeHearingData& D, std::uint64_t Tick = 1)
	{
		FStimulusFrameView Frame;
		Frame.Tick = Tick;
		Frame.Events = {&Event, 1};
		D.Intake(Frame);
	}
};
FHearingTerminalResult* FindResult(FRuntimeHearingData& D, std::uint64_t Ordinal)
{
	for (auto& R : D.Results)
	{
		if (R.bUsed && R.Value.Ordinal == Ordinal)
		{
			return &R.Value;
		}
	}
	return nullptr;
}
bool Preparation()
{
	auto C = Config();
	std::uint64_t Bytes = 9;
	REQUIRE(FRuntimeHearingState::Measure(C, Bytes) == ERuntimeStatus::Ready);
	auto Exact = C;
	Exact.MaxReservedBytes = Bytes;
	FRuntimeHearingState State;
	REQUIRE(State.Prepare(Exact, 1, 1, 70, 1) == ERuntimeStatus::Ready);
	const auto Key = Register(*State.Data);
	REQUIRE(Key.Incarnation == 1);
	const auto Old = State.Data.get();
	auto Short = Exact;
	--Short.MaxReservedBytes;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(State.Prepare(Short, 1, 2, 70, 1) == ERuntimeStatus::CapacityExceeded);
	REQUIRE(State.Data.get() == Old && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	FRuntimeHearingState Probe;
	const auto Start = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Probe.Prepare(C, 2, 1, 70, 1) == ERuntimeStatus::Ready);
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Start;
	REQUIRE(Attempts > 10);
	for (std::size_t Index = 0; Index < Attempts; ++Index)
	{
		RuntimeSupport::FAllocationFailureScope Failure(Index);
		REQUIRE(State.Prepare(C, 1, 2, 70, 1) == ERuntimeStatus::AllocationFailure);
		REQUIRE(State.Data.get() == Old && State.Data->FindListener(Key) < State.Data->Listeners.size());
	}
	auto Invalid = C;
	Invalid.CategoryCount = 257;
	Bytes = 123;
	REQUIRE(FRuntimeHearingState::Measure(Invalid, Bytes) == ERuntimeStatus::InvalidConfiguration && Bytes == 123);
	Invalid = C;
	Invalid.Categories[1] = C.Categories[0];
	Invalid.CategoryCount = 2;
	REQUIRE(FRuntimeHearingState::Measure(Invalid, Bytes) == ERuntimeStatus::InvalidConfiguration);
	auto Tail = C;
	Tail.Categories[255].Id = 99;
	REQUIRE(Tail == C);
	Tail.CategoryCount = 999;
	REQUIRE(!(Tail == Tail));
	REQUIRE(State.SetSeeds({UINT64_MAX, 1}) == ERuntimeStatus::InvalidConfiguration);
	Hearing::FHearing Domain;
	Hearing::FHearingPreparation M;
	REQUIRE(Hearing::FHearing::MeasurePreparation(C.Domain, {C.Categories.data(), 1}, M) == Hearing::EHearingStatus::Ok);
	REQUIRE(Domain.Initialize(C.Domain, {C.Categories.data(), 1}) == Hearing::EHearingStatus::Ok &&
			Domain.GetPreparedStorageBytes() == M.RetainedBytes);
	FRuntimeHearingConfig Default;
	Default.bEnabled = true;
	Default.CategoryCount = 1;
	Default.Categories[0] = C.Categories[0];
	std::uint64_t DefaultBytes = 0;
	REQUIRE(FRuntimeHearingState::Measure(Default, DefaultBytes) == ERuntimeStatus::Ready);
	std::fprintf(stdout, "Default Hearing bytes=%llu\n", static_cast<unsigned long long>(DefaultBytes));
	std::fprintf(stdout, "Hearing bytes=%llu prepare allocations=%zu\n", static_cast<unsigned long long>(Exact.MaxReservedBytes), Attempts);
	return true;
}
bool History()
{
	FRuntimeHearingState S;
	REQUIRE(S.Prepare(Config(), 1, 1, 70, 1) == ERuntimeStatus::Ready);
	auto& D = *S.Data;
	const auto K = Register(D);
	REQUIRE(K.Incarnation);
	REQUIRE(Update(D, K, 1).Disposition == EHearingDisposition::Ready);
	REQUIRE(Update(D, K, 1).Disposition == EHearingDisposition::Duplicate);
	FHearingCommandView C;
	C.Kind = EHearingCommand::UpdateListener;
	C.ListenerId = K.Id;
	C.ListenerIncarnation = K.Incarnation;
	C.Sample = Sample(1, 99);
	REQUIRE(D.Command(Owner, C, 1).Disposition == EHearingDisposition::Conflict);
	FSoundFixture Sound;
	Sound.Intake(D);
	D.Process(1);
	REQUIRE(D.Counters.Pending == 1);
	REQUIRE(Update(D, K, 2, 10).Disposition == EHearingDisposition::Ready);
	REQUIRE(Update(D, K, 3, 200).Disposition == EHearingDisposition::Ready);
	D.Process(3);
	const auto* R = FindResult(D, 1);
	REQUIRE(R && R->Disposition == EHearingDisposition::Heard && R->ReceptionSampleRevision == 3 && R->InitialSampleRevision == 2);
	REQUIRE(R->Propagation.ArrivalUs == Sound.Event.EmissionTimeUs + 2916);
	REQUIRE(R->Reception.EffectiveFloorDb == 10);
	REQUIRE(R->Localization.has_value() && R->Localization->SampleUs == 14285 && R->ReceptionSampleRevision != R->InitialSampleRevision);
	return true;
}
bool Reception()
{
	for (double Floor : {0.0, 100.0})
	{
		auto C = Config();
		C.PathPolicy = EHearingPathPolicy::RequireFacts;
		C.Categories[0].Id = 2;
		FRuntimeHearingState S;
		REQUIRE(S.Prepare(C, 1, 1, 70, 1) == ERuntimeStatus::Ready);
		auto& D = *S.Data;
		const auto K = Register(D);
		FSoundFixture Sound;
		std::size_t AcousticBytes = 0;
		REQUIRE(EncodeHearingAcousticPayload({2, 80}, Sound.Bytes, AcousticBytes) == ERuntimeStatus::Ready);
		Sound.Event.Input.Category = 7;
		Sound.Intake(D);
		REQUIRE(Update(D, K, 2, Floor).Disposition == EHearingDisposition::Ready);
		D.Process(2);
		REQUIRE(D.Counters.Pending == 1);
		FHearingCommandView F;
		F.Kind = EHearingCommand::SetPathFacts;
		F.ListenerId = K.Id;
		F.ListenerIncarnation = K.Incarnation;
		F.Sound = Sound.Key();
		F.InitialSampleRevision = 1;
		REQUIRE(D.Command(Owner, F, 3).Disposition == EHearingDisposition::Ready);
		D.Process(3);
		const auto* R = FindResult(D, 1);
		REQUIRE(R && R->Disposition == (Floor == 0 ? EHearingDisposition::Heard : EHearingDisposition::Masked));
		REQUIRE(R->Propagation.ReceivedDb == 80 && R->AcousticCategory == 2);
		REQUIRE(R->ReceptionSampleUs == 28571 && R->TerminalTick == 3);
		if (Floor == 0) { REQUIRE(R->Localization && R->Localization->SampleUs == 0); }
		FHearingCommandReply Reply;
		Reply.Result = *R;
		std::array<std::byte, HearingReplyBytes> EncodedReply{};
		std::size_t Written = 0;
		REQUIRE(EncodeHearingReply(Reply, EncodedReply, Written) == ERuntimeStatus::Ready);
		FHearingCommandReply DecodedReply;
		REQUIRE(DecodeHearingReply(EncodedReply, DecodedReply) == ERuntimeStatus::Ready && DecodedReply.Result.AcousticCategory == 2 && DecodedReply.Result.ReceptionSampleUs == 28571);
		std::array<std::byte, 4096> EncodedFrame{};
		std::array<FAgentSourceKey, 2> FrameSources{Owner, Emitter};
		FHearingFrameView Frame{3, {}, FrameSources, {}, {R, 1}}, DecodedFrame;
		REQUIRE(EncodeHearingFrame(Frame, EncodedFrame, Written) == ERuntimeStatus::Ready);
		std::array<FHearingTerminalResult, 1> ReceptionRows{};
		std::array<FAgentSourceKey, 2> SourceRows{};
		REQUIRE(DecodeHearingFrame(std::span{EncodedFrame}.first(Written), {SourceRows, {}, ReceptionRows}, DecodedFrame) ==
					ERuntimeStatus::Ready &&
				DecodedFrame.Receptions[0].AcousticCategory == 2 && DecodedFrame.Receptions[0].ReceptionSampleUs == 28571);
	}
	FRuntimeHearingState S;
	REQUIRE(S.Prepare(Config(), 1, 1, 70, 1) == ERuntimeStatus::Ready);
	auto& D = *S.Data;
	const auto K = Register(D);
	FSoundFixture Equal(1, 0);
	Equal.Intake(D);
	REQUIRE(Update(D, K, 2).Disposition == EHearingDisposition::Ready);
	D.Process(2);
	REQUIRE(FindResult(D, 1)->Disposition == EHearingDisposition::Masked);
	FSoundFixture Quiet(2, std::numeric_limits<double>::denorm_min(), 2);
	Quiet.Intake(D, 2);
	REQUIRE(Update(D, K, 3).Disposition == EHearingDisposition::Ready);
	D.Process(3);
	REQUIRE(FindResult(D, 2)->Disposition == EHearingDisposition::Heard);
	return true;
}
bool Cancellation()
{
	FRuntimeHearingState S;
	REQUIRE(S.Prepare(Config(), 1, 1, 70, 1) == ERuntimeStatus::Ready);
	auto& D = *S.Data;
	const auto K = Register(D);
	FSoundFixture Sound;
	FHearingCommandView Cancel;
	Cancel.Kind = EHearingCommand::CancelSound;
	Cancel.Sound = Sound.Key();
	REQUIRE(D.Command(Emitter, Cancel, 1, {&Sound.Event, 1}).Disposition == EHearingDisposition::Ready);
	Sound.Intake(D);
	D.Process(1);
	REQUIRE(FindResult(D, 1)->Disposition == EHearingDisposition::Cancelled && D.Counters.Pending == 0 && D.NewResultCount == 0);
	REQUIRE(D.Command(Emitter, Cancel, 1).Disposition == EHearingDisposition::AlreadyTerminal);
	Cancel.Sound.Sequence = 99;
	REQUIRE(D.Command(Emitter, Cancel, 1).Disposition == EHearingDisposition::UnknownSound);
	FHearingCommandView Remove;
	Remove.Kind = EHearingCommand::RemoveListener;
	Remove.ListenerId = K.Id;
	Remove.ListenerIncarnation = K.Incarnation;
	REQUIRE(D.Command(Owner, Remove, 1).Disposition == EHearingDisposition::Ready);
	const auto New = Register(D);
	REQUIRE(New.Incarnation > K.Incarnation);
	FSoundFixture More(2);
	More.Intake(D);
	D.CloseSource(Emitter, 2);
	REQUIRE(FindResult(D, 2)->Disposition == EHearingDisposition::Cancelled);
	REQUIRE(D.FindListener(New) < D.Listeners.size());
	D.CloseSource(Owner, 2);
	REQUIRE(D.FindListener(New) == D.Listeners.size());
	REQUIRE(!FindResult(D, 1) && !FindResult(D, 2));
	return true;
}
bool Pressure()
{
	auto C = Config();
	C.MaxResultsPerSource = 2;
	C.MaxResults = 4;
	C.MaxPendingPairs = 4;
	C.WorkPerTick = 1;
	C.ArrivalsPerTick = 1;
	FRuntimeHearingState S;
	REQUIRE(S.Prepare(C, 1, 1, 70, 1) == ERuntimeStatus::Ready);
	auto& D = *S.Data;
	auto A = Register(D);
	auto B = Register(D, Other);
	FSoundFixture First;
	First.Intake(D);
	FSoundFixture Second(2);
	Second.Intake(D);
	REQUIRE(D.Counters.Pending == 4);
	REQUIRE(Update(D, A, 2, 0).Disposition == EHearingDisposition::Ready);
	REQUIRE(Update(D, B, 2, 0).Disposition == EHearingDisposition::Ready);
	for (std::uint64_t Tick = 2; Tick < 8; ++Tick)
	{
		D.BeginFrame();
		D.Process(Tick);
	}
	REQUIRE(D.Counters.Heard == 4 && D.Counters.Pending == 0);
	FHearingCommandView Release;
	Release.Kind = EHearingCommand::ReleaseResult;
	for (auto& R : D.Results)
	{
		if (R.bUsed && R.Value.Listener.Source == Other)
		{
			Release.ResultOrdinal = R.Value.Ordinal;
			REQUIRE(D.Command(Other, Release, 8).Disposition == EHearingDisposition::Ready);
		}
	}
	D.BeginFrame();
	FSoundFixture Third(3, 80, 8);
	Third.Intake(D, 8);
	REQUIRE(D.GroupCount == 2);
	REQUIRE(D.Groups[0].Disposition == EHearingDisposition::Capacity && D.Groups[1].Disposition == EHearingDisposition::Ready &&
			D.Counters.Pending == 1);
	return true;
}
bool Protocol()
{
	FHearingCommandView C;
	C.Kind = EHearingCommand::RegisterListener;
	C.ListenerId = 7;
	C.Sample = Sample(2);
	std::array<std::byte, HearingCommandBytes> Bytes{};
	std::size_t Size = 0;
	REQUIRE(EncodeHearingCommand(C, Bytes, Size) == ERuntimeStatus::Ready && Size == Bytes.size());
	FHearingCommandView Out;
	REQUIRE(DecodeHearingCommand(Bytes, Out) == ERuntimeStatus::Ready && Out.ListenerId == 7 && Out.Sample.Tick == 2);
	const auto Saved = Out;
	Bytes.back() = std::byte{1};
	REQUIRE(DecodeHearingCommand(Bytes, Out) == ERuntimeStatus::InvalidConfiguration && Out.ListenerId == Saved.ListenerId);
	auto Copy = Bytes;
	Size = 123;
	REQUIRE(EncodeHearingCommand(C, std::span(Bytes).first(1), Size) == ERuntimeStatus::CapacityExceeded && Bytes == Copy && Size == 123);
	std::array<std::byte, HearingAcousticPayloadBytes> Acoustic{};
	REQUIRE(EncodeHearingAcousticPayload({1, 80}, Acoustic, Size) == ERuntimeStatus::Ready);
	FHearingAcousticPayload AP;
	REQUIRE(DecodeHearingAcousticPayload(Acoustic, AP) == ERuntimeStatus::Ready && AP.SourceDbAtReference == 80);
	FHearingCommandReply R;
	R.Disposition = EHearingDisposition::Ready;
	R.Kind = EHearingCommand::ReadResult;
	R.Result.Propagation.ReceivedDb = 0x1p-100;
	std::array<std::byte, HearingReplyBytes> Reply;
	REQUIRE(EncodeHearingReply(R, Reply, Size) == ERuntimeStatus::Ready);
	FHearingCommandReply Decoded;
	REQUIRE(DecodeHearingReply(Reply, Decoded) == ERuntimeStatus::Ready && Decoded.Result.Propagation.ReceivedDb == 0x1p-100);
	R.Result.Ordinal = 1;
	R.Result.AcousticCategory = 2;
	R.Result.TerminalTick = 1;
	R.Result.InitialSampleRevision = 1;
	R.Result.ReceptionSampleRevision = 1;
	R.Result.Disposition = EHearingDisposition::Heard;
	R.Result.Sound = {Emitter, 1, 1, 1};
	R.Result.Listener = {Owner, 1, 1};
	R.Result.Propagation.Status = Hearing::EHearingStatus::Ok;
	R.Result.Reception.Status = Hearing::EHearingReceptionStatus::Heard;
	std::array<FAgentSourceKey, 2> Sources{Owner, Emitter};
	FHearingGroupDisposition Group{{Emitter, 1, 1, 1}, Owner, EHearingDisposition::Ready};
	FHearingFrameView Frame{1, {}, Sources, {&Group, 1}, {&R.Result, 1}};
	std::array<std::byte, 2048> FrameBytes;
	REQUIRE(EncodeHearingFrame(Frame, FrameBytes, Size) == ERuntimeStatus::Ready);
	std::array<FAgentSourceKey, 2> SS;
	std::array<FHearingGroupDisposition, 1> GS;
	std::array<FHearingTerminalResult, 1> RS;
	FHearingFrameView V;
	REQUIRE(DecodeHearingFrame(std::span(FrameBytes).first(Size), {SS, GS, RS}, V) == ERuntimeStatus::Ready &&
			V.Groups[0].Sound == Group.Sound);
	FrameBytes[0] = std::byte{0};
	SS[0] = {99, 99, 99};
	REQUIRE(DecodeHearingFrame(std::span(FrameBytes).first(Size), {SS, GS, RS}, V) != ERuntimeStatus::Ready && SS[0].Id == 99);
	return true;
}
bool BudgetIndependentExpiry()
{
	for (std::uint64_t ReceptionTick : {3ULL, 4ULL})
	{
		auto C = Config();
		C.WorkPerTick = 1;
		C.DefaultLifetimeTicks = 2;
		C.PathPolicy = EHearingPathPolicy::RequireFacts;
		C.MaxResultsPerSource = 2;
		C.MaxResults = 4;
		FRuntimeHearingState State;
		REQUIRE(State.Prepare(C, 1, 1, 70, 1) == ERuntimeStatus::Ready);
		auto& D = *State.Data;
		const auto Listener = Register(D);
		REQUIRE(Listener.Incarnation);
		auto Facts = [&](const FStimulusLogicalKey& Sound, std::uint64_t Revision, std::uint64_t Tick)
		{
			FHearingCommandView Command;
			Command.Kind = EHearingCommand::SetPathFacts;
			Command.ListenerId = Listener.Id;
			Command.ListenerIncarnation = Listener.Incarnation;
			Command.Sound = Sound;
			Command.InitialSampleRevision = Revision;
			return D.Command(Owner, Command, Tick).Disposition;
		};
		FSoundFixture Old;
		REQUIRE(Facts(Old.Key(), 1, 1) == EHearingDisposition::Ready);
		Old.Intake(D);
		D.Process(1);
		REQUIRE(D.Work[0].bUsed && D.Work[0].bEvaluated && D.WorkCursor == 1 && D.Counters.Pending == 1);
		D.BeginFrame();
		REQUIRE(Update(D, Listener, ReceptionTick).Disposition == EHearingDisposition::Ready);
		FSoundFixture Competing(2, 80, ReceptionTick - 1);
		Competing.Event.Input.Position.X = -342;
		REQUIRE(Facts(Competing.Key(), ReceptionTick + 1, ReceptionTick) == EHearingDisposition::Ready);
		Competing.Intake(D, ReceptionTick);
		REQUIRE(D.Work[1].bUsed && !D.Work[1].bEvaluated && D.Work[1].bHasFacts);
		D.Process(ReceptionTick);
		const auto* TerminalResult = FindResult(D, 1);
		REQUIRE(TerminalResult && TerminalResult->TerminalTick == ReceptionTick && D.Work[1].bEvaluated && D.Counters.Pending == 1);
		if (ReceptionTick == 3)
		{
			REQUIRE(TerminalResult->Disposition == EHearingDisposition::Heard && D.Counters.Expired == 0 && D.NewResultCount == 1);
		}
		else
		{
			REQUIRE(TerminalResult->Disposition == EHearingDisposition::Expired && D.Counters.Expired == 1 && D.Counters.Heard == 0 &&
					D.NewResultCount == 0);
			FSoundFixture Retry(3, 80, ReceptionTick);
			Retry.Intake(D, ReceptionTick);
			REQUIRE(D.Groups[D.GroupCount - 1].Disposition == EHearingDisposition::Capacity && D.Seeds.NextResult == 3);
			FHearingCommandView Release;
			Release.Kind = EHearingCommand::ReleaseResult;
			Release.ResultOrdinal = 1;
			REQUIRE(D.Command(Owner, Release, ReceptionTick).Disposition == EHearingDisposition::Ready);
			Retry.Intake(D, ReceptionTick);
			REQUIRE(D.Groups[D.GroupCount - 1].Disposition == EHearingDisposition::Ready && FindResult(D, 3) && D.Counters.Pending == 2);
		}
	}
	return true;
}
bool Shutdown()
{
	auto C = Config();
	C.DefaultLifetimeTicks = 2;
	C.PathPolicy = EHearingPathPolicy::RequireFacts;
	FRuntimeHearingState S;
	REQUIRE(S.Prepare(C, 1, 1, 70, 1) == ERuntimeStatus::Ready);
	auto& D = *S.Data;
	REQUIRE(Register(D).Incarnation);
	FSoundFixture Sound;
	Sound.Intake(D);
	D.Process(3);
	REQUIRE(D.Counters.Pending == 1);
	D.Process(4);
	REQUIRE(D.Counters.Expired == 1 && D.Counters.Pending == 0);
	const auto Seed = S.GetSeeds();
	S.Shutdown();
	S.Shutdown();
	REQUIRE(D.bClosed && D.Counters.Pending == 0);
	REQUIRE(S.Prepare(C, 1, 2, 70, 1) == ERuntimeStatus::Ready && S.GetSeeds() == Seed);
	REQUIRE(Register(*S.Data).Incarnation == Seed.NextListener);
	return true;
}
bool Boundary()
{
	std::array<std::byte, HearingReplyBytes> Golden{};
	for (std::uint32_t Numerator : {70U, 140U})
	{
		auto C = Config();
		FRuntimeHearingState S;
		REQUIRE(S.Prepare(C, 1, 1, Numerator, Numerator == 70 ? 1 : 2) == ERuntimeStatus::Ready);
		auto& D = *S.Data;
		FHearingCommandView RegisterCommand;
		RegisterCommand.Kind = EHearingCommand::RegisterListener;
		RegisterCommand.ListenerId = 1;
		RegisterCommand.Sample = Sample(0);
		RegisterCommand.Sample.Position = {343, 0, 0};
		const auto Registered = D.Command(Owner, RegisterCommand, 0);
		REQUIRE(Registered.Disposition == EHearingDisposition::Ready);
		const auto K = Registered.Listener;
		FSoundFixture Sound(1, 80, 0);
		Sound.Intake(D);
		auto UpdatePosition = [&](std::uint64_t Tick)
		{
			FHearingCommandView C;
			C.Kind = EHearingCommand::UpdateListener;
			C.ListenerId = K.Id;
			C.ListenerIncarnation = K.Incarnation;
			C.Sample = Sample(Tick, Tick + 1);
			C.Sample.Position = {343, 0, 0};
			return D.Command(Owner, C, Tick);
		};
		REQUIRE(UpdatePosition(69).Disposition == EHearingDisposition::Ready);
		D.Process(69);
		REQUIRE(D.Counters.Pending == 1 && D.NewResultCount == 0);
		REQUIRE(UpdatePosition(70).Disposition == EHearingDisposition::Ready);
		D.Process(70);
		const auto* Result = FindResult(D, 1);
		REQUIRE(Result && Result->Propagation.ArrivalUs == 1000000 && Result->Disposition == EHearingDisposition::Heard);
		REQUIRE(Result->ReceptionSampleRevision == 71 && D.NewResultCount == 1);
		FHearingCommandView Read;
		Read.Kind = EHearingCommand::ReadResult;
		Read.ResultOrdinal = 1;
		const auto Reply = D.Command(Owner, Read, 70);
		REQUIRE(Reply.Disposition == EHearingDisposition::Ready);
		REQUIRE(D.Command(Owner, Read, 70).Result.Ordinal == 1);
		std::array<std::byte, HearingReplyBytes> Bytes{};
		std::size_t Written = 0;
		REQUIRE(EncodeHearingReply(Reply, Bytes, Written) == ERuntimeStatus::Ready);
		if (Numerator == 70)
		{
			Golden = Bytes;
		}
		else
		{
			REQUIRE(Bytes == Golden);
		}
		Read.Kind = EHearingCommand::ReleaseResult;
		REQUIRE(D.Command(Other, Read, 70).Disposition == EHearingDisposition::UnknownResult);
		REQUIRE(D.Command(Owner, Read, 70).Disposition == EHearingDisposition::Ready);
		REQUIRE(D.Command(Owner, Read, 70).Disposition == EHearingDisposition::UnknownResult);
	}
	return true;
}
bool HistoryPressure()
{
	auto C = Config();
	C.MaxSampleHistoryPerListener = 2;
	C.MaxSampleAgeTicks = 2;
	FRuntimeHearingState S;
	REQUIRE(S.Prepare(C, 1, 1, 70, 1) == ERuntimeStatus::Ready);
	auto& D = *S.Data;
	const auto K = Register(D);
	REQUIRE(Update(D, K, 1).Disposition == EHearingDisposition::Ready);
	REQUIRE(Update(D, K, 2).Disposition == EHearingDisposition::Capacity);
	REQUIRE(D.LatestSample(K)->Tick == 1);
	REQUIRE(Update(D, K, 4).Disposition == EHearingDisposition::Ready);
	FHearingCommandView UpdateCommand;
	UpdateCommand.Kind = EHearingCommand::UpdateListener;
	UpdateCommand.ListenerId = K.Id;
	UpdateCommand.ListenerIncarnation = K.Incarnation;
	UpdateCommand.Sample = Sample(5, 1);
	REQUIRE(D.Command(Owner, UpdateCommand, 5).Disposition == EHearingDisposition::Conflict);
	return true;
}
bool MissingSample()
{
	FRuntimeHearingState S;
	REQUIRE(S.Prepare(Config(), 1, 1, 70, 1) == ERuntimeStatus::Ready);
	auto& D = *S.Data;
	const auto K = Register(D);
	FSoundFixture Sound;
	Sound.Intake(D);
	D.Process(2);
	REQUIRE(D.Counters.Pending == 1);
	FHearingCommandView C;
	C.Kind = EHearingCommand::UpdateListener;
	C.ListenerId = K.Id;
	C.ListenerIncarnation = K.Incarnation;
	C.Sample = Sample(2, 2);
	C.Sample.Reception.EnvironmentDb.reset();
	REQUIRE(D.Command(Owner, C, 2).Disposition == EHearingDisposition::Ready);
	D.Process(2);
	REQUIRE(D.Counters.Pending == 1);
	REQUIRE(Update(D, K, 3).Disposition == EHearingDisposition::Ready);
	D.Process(3);
	REQUIRE(FindResult(D, 1)->Disposition == EHearingDisposition::Heard && FindResult(D, 1)->ReceptionSampleRevision == 4);
	return true;
}
bool LongArrival()
{
	auto C = Config();
	C.MaxSampleHistoryPerListener = 256;
	FRuntimeHearingState S;
	REQUIRE(S.Prepare(C, 1, 1, 70, 1) == ERuntimeStatus::Ready);
	auto& D = *S.Data;
	FHearingCommandView RegisterCommand;
	RegisterCommand.Kind = EHearingCommand::RegisterListener;
	RegisterCommand.ListenerId = 1;
	RegisterCommand.Sample = Sample(0);
	RegisterCommand.Sample.Position = {3000, 0, 0};
	const auto Registered = D.Command(Owner, RegisterCommand, 0);
	REQUIRE(Registered.Disposition == EHearingDisposition::Ready);
	const auto K = Registered.Listener;
	FSoundFixture Sound(1, 80, 0);
	Sound.Intake(D);
	for (std::uint64_t Tick = 1; Tick <= 613; ++Tick)
	{
		D.BeginFrame();
		FHearingCommandView UpdateCommand;
		UpdateCommand.Kind = EHearingCommand::UpdateListener;
		UpdateCommand.ListenerId = K.Id;
		UpdateCommand.ListenerIncarnation = K.Incarnation;
		UpdateCommand.Sample = Sample(Tick, Tick + 1);
		UpdateCommand.Sample.Position = {3000, 0, 0};
		REQUIRE(D.Command(Owner, UpdateCommand, Tick).Disposition == EHearingDisposition::Ready);
		D.Process(Tick);
		if (Tick < 613)
		{
			REQUIRE(D.Counters.Pending == 1 && D.NewResultCount == 0);
		}
	}
	REQUIRE(D.Counters.Heard == 1 && D.Counters.Expired == 0 && D.NewResultCount == 1);
	REQUIRE(FindResult(D, 1)->Propagation.ArrivalUs == 8746356 && FindResult(D, 1)->ReceptionSampleRevision == 614);
	return true;
}
bool ExactCancelAndExhaustion()
{
	{
		FRuntimeHearingState S;
		REQUIRE(S.Prepare(Config(), 1, 1, 70, 1) == ERuntimeStatus::Ready);
		auto& D = *S.Data;
		const auto A = Register(D), B = Register(D, Owner, 2);
		REQUIRE(A.Incarnation && B.Incarnation);
		FSoundFixture Sound;
		FHearingCommandView Cancel;
		Cancel.Kind = EHearingCommand::CancelSound;
		Cancel.Sound = Sound.Key();
		Cancel.ListenerId = A.Id;
		Cancel.ListenerIncarnation = A.Incarnation;
		REQUIRE(D.Command(Owner, Cancel, 1, {&Sound.Event, 1}).Disposition == EHearingDisposition::Ready);
		Sound.Intake(D);
		D.Process(1);
		REQUIRE(Update(D, A, 2).Disposition == EHearingDisposition::Ready && Update(D, B, 2).Disposition == EHearingDisposition::Ready);
		D.Process(2);
		REQUIRE(D.Counters.Cancelled == 1 && D.Counters.Heard == 1 && D.NewResultCount == 1 && D.NewResults[0].Listener == B);
		Cancel.ListenerId = 99;
		REQUIRE(D.Command(Owner, Cancel, 2).Disposition == EHearingDisposition::UnknownSound);
	}
	{
		FRuntimeHearingState S;
		REQUIRE(S.Prepare(Config(), 1, 1, 70, 1) == ERuntimeStatus::Ready);
		REQUIRE(S.SetSeeds({UINT64_MAX - 1, UINT64_MAX - 1}) == ERuntimeStatus::Ready);
		auto& D = *S.Data;
		const auto K = Register(D);
		REQUIRE(K.Incarnation == UINT64_MAX - 1 && !Register(D, Owner, 2).Incarnation);
		FSoundFixture Sound;
		Sound.Intake(D);
		REQUIRE(Update(D, K, 2).Disposition == EHearingDisposition::Ready);
		D.Process(2);
		REQUIRE(FindResult(D, UINT64_MAX - 1) && D.Seeds.NextResult == UINT64_MAX);
		D.BeginFrame();
		FSoundFixture More(2, 80, 2);
		More.Intake(D, 2);
		REQUIRE(D.GroupCount == 1 && D.Groups[0].Disposition == EHearingDisposition::IdentityExhausted && D.Counters.Accepted == 1);
	}
	return true;
}
bool InvalidIntake()
{
	FRuntimeHearingState S;
	REQUIRE(S.Prepare(Config(), 1, 1, 70, 1) == ERuntimeStatus::Ready);
	auto& D = *S.Data;
	FSoundFixture Unknown;
	std::size_t Bytes = 0;
	REQUIRE(EncodeHearingAcousticPayload({99, 80}, Unknown.Bytes, Bytes) == ERuntimeStatus::Ready);
	Unknown.Intake(D);
	REQUIRE(D.Counters.Invalid == 1 && D.Counters.Accepted == 0 && D.GroupCount == 0);
	const auto K = Register(D);
	REQUIRE(K.Incarnation);
	D.BeginFrame();
	Unknown.Intake(D);
	REQUIRE(D.Groups[0].Disposition == EHearingDisposition::UnknownCategory && D.Counters.Accepted == 0);
	D.BeginFrame();
	FSoundFixture Bad(2), Good(3);
	Bad.Bytes.fill(std::byte{0});
	const std::array<FStimulusFrameEvent, 2> Events{Bad.Event, Good.Event};
	FStimulusFrameView Frame;
	Frame.Tick = 1;
	Frame.Events = Events;
	D.Intake(Frame);
	REQUIRE(D.GroupCount == 2 && D.Groups[0].Disposition == EHearingDisposition::InvalidSound &&
			D.Groups[1].Disposition == EHearingDisposition::Ready);
	REQUIRE(Update(D, K, 2).Disposition == EHearingDisposition::Ready);
	D.Process(2);
	REQUIRE(D.Counters.Heard == 1 && D.Counters.Accepted == 1 && D.Counters.Pending == 0);
	return true;
}
bool Hot()
{
	FRuntimeHearingState S;
	REQUIRE(S.Prepare(Config(), 1, 1, 70, 1) == ERuntimeStatus::Ready);
	FSoundFixture Sound;
	bool Good = false;
	std::size_t Attempts = 99, Ordinary = 99;
	std::thread OwnerThread(
		[&]
		{
			Good = AITransport::Tests::AllocationProbe::Calibrate();
			const auto CalibrationBefore = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			{
				RuntimeSupport::FAllocationFailureScope Failure(0);
				void* Allocation = RuntimeSupport::FFallibleAllocation::TryAllocate(16, alignof(std::max_align_t));
				Good = Good && Allocation == nullptr && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == CalibrationBefore + 1;
				RuntimeSupport::FFallibleAllocation::Free(Allocation, alignof(std::max_align_t));
			}
			const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			{
				RuntimeSupport::FAllocationFailureScope Failure(0);
				AITransport::Tests::AllocationProbe::Begin();
				auto& D = *S.Data;
				const auto K = Register(D);
				D.BeginFrame();
				Sound.Intake(D);
				D.Process(1);
				Good = Good && K.Incarnation && Update(D, K, 2).Disposition == EHearingDisposition::Ready;
				D.Process(2);
				Good = Good && D.Counters.Heard == 1;
				S.CloseSource(Owner, 3);
				S.Shutdown();
				Ordinary = AITransport::Tests::AllocationProbe::End();
			}
			Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
		});
	OwnerThread.join();
	REQUIRE(Good && Attempts == 0 && Ordinary == 0);
	return true;
}
} // namespace Nexus::AIRuntime::Tests
int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests;
	if (Argc != 2)
	{
		return 2;
	}
	const std::string_view Name = Argv[1];
	bool Good = false;
	if (Name == "preparation")
	{
		Good = Preparation();
	}
	else if (Name == "history")
	{
		Good = History() && HistoryPressure() && MissingSample() && LongArrival();
	}
	else if (Name == "reception")
	{
		Good = Reception() && Boundary() && InvalidIntake();
	}
	else if (Name == "cancellation")
	{
		Good = Cancellation() && ExactCancelAndExhaustion();
	}
	else if (Name == "pressure")
	{
		Good = Pressure();
	}
	else if (Name == "protocol")
	{
		Good = Protocol();
	}
	else if (Name == "shutdown")
	{
		Good = Shutdown() && BudgetIndependentExpiry();
	}
	else if (Name == "hot")
	{
		Good = Hot();
	}
	return Good ? 0 : 1;
}
