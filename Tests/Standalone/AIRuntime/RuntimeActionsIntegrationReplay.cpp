#include "RuntimeBlackboardTestSupport.h"
#include "AIRuntime/RuntimeActionsProtocol.h"
#include "AIRuntime/RuntimeWorker.h"
#include <chrono>
#include <optional>
#include <cstring>
#include <type_traits>

namespace Nexus::AIRuntime::Tests
{
FRuntimeConfig ActionsIntegrationConfig();
inline constexpr std::size_t ActionsIntegrationTicks = 6;
class FActionsIntegrationRecorder final : public IRuntimeStage
{
public:
	std::array<std::array<std::byte, 4096>, ActionsIntegrationTicks> Frames{};
	std::array<FStagePublication, ActionsIntegrationTicks> Publications{};
	std::atomic_uint64_t Published{0}; std::atomic_bool Aborted{false}, Failed{false};
	std::size_t Count = 0, Attempts = 0, NewCalls = 0; bool Calibrated = false, Blocking = false;
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	void ResetForInstance() noexcept override { Count = 0; Published.store(0); Aborted.store(false); Failed.store(false); }
	bool Wait() noexcept
	{
		const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
		while (Published.load(std::memory_order_acquire) < ActionsIntegrationTicks && !Failed.load(std::memory_order_acquire))
		{ if (std::chrono::steady_clock::now() >= Deadline) { return false; } std::this_thread::yield(); }
		return !Failed.load(std::memory_order_acquire);
	}
	void Release() noexcept { Aborted.store(true, std::memory_order_release); }
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		if (Count == Frames.size()) { Failed.store(true); return ERuntimeStatus::CapacityExceeded; }
		FStageReadView Read;
		if (Context.Read(ActionsStageId, Read) != ERuntimeStatus::Ready || Read.Publication.Tick != Context.Tick() || Read.Bytes.size() > Frames[Count].size())
		{ Failed.store(true); return ERuntimeStatus::InvalidTransition; }
		Publications[Count] = Read.Publication; std::copy(Read.Bytes.begin(), Read.Bytes.end(), Frames[Count].begin()); ++Count;
		if (!NoAllocations)
		{
			Calibrated = AITransport::Tests::AllocationProbe::Calibrate();
			NoAllocations.emplace(0); InitialAttempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts(); AITransport::Tests::AllocationProbe::Begin();
		}
		Published.store(Context.Tick(), std::memory_order_release);
		while (Blocking && Context.Tick() == ActionsIntegrationTicks && !Aborted.load(std::memory_order_acquire)) { std::this_thread::yield(); }
		return ERuntimeStatus::Ready;
	}
	ERuntimeStatus StopForInstance() noexcept override
	{
		if (NoAllocations) { NewCalls = AITransport::Tests::AllocationProbe::End(); Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - InitialAttempts; NoAllocations.reset(); }
		return ERuntimeStatus::Ready;
	}
private:
	std::size_t InitialAttempts = 0; std::optional<RuntimeSupport::FAllocationFailureScope> NoAllocations;
};
FRuntimeHfsmProgramLease ActionsIntegrationProgram(std::uint64_t Revision)
{
	const std::array<HFSM::FHfsmState, 1> States{{{HFSM::FHfsmLimits::InvalidId, HFSM::FHfsmLimits::InvalidId, 0, 1}}};
	const std::array<HFSM::FHfsmTaskBinding, 1> Bindings{{{0}}};
	const std::array<std::byte, 2> Parameters{std::byte{1}, std::byte{2}};
	const std::array<FRuntimeHfsmTaskInput, 1> Tasks{{{ERuntimeHfsmTask::ExternalAction, 77, 0, Parameters}}};
	FRuntimeHfsmProgramLease Program;
	if (FRuntimeHfsmProgram::Prepare({{24, Revision}, States, Bindings, {}, Tasks, {}, {}}, {}, Program).Status != ERuntimeHfsmProgramStatus::Ready) { return {}; }
	return Program;
}
struct FActionsReplayInput
{
	FAdmissionTraceRecord Record; std::array<std::byte, ActionsCommandBytes> Request{}; std::array<std::byte, ActionsReplyBytes> Reply{};
	FAdmissionTraceBuffers Buffers() noexcept { return {Request, {}, Reply, {}}; }
	FAdmissionReplayRecord View() const noexcept { return {Record, std::span{Request}.first(Record.RequestBytes), {}, std::span{Reply}.first(Record.ReplyBytes), {}}; }
};
struct FActionsIntegrationCapture
{
	FRuntimeConfig Config; FPerceptionReplaySetup Setup; RuntimeSupport::TShared<FActionsIntegrationRecorder> Recorder;
	std::array<FActionsReplayInput, 16> Trace{}; std::array<FAdmissionReplayRecord, 16> Inputs{}; std::size_t InputCount = 0;
	std::array<FAdmissionControlRecord, 8> Controls{}; std::size_t ControlCount = 0;
	std::array<std::array<std::byte, 262144>, 2> ProgramBytes{}; std::array<FPerceptionReplayHfsmProgram, 2> Programs{};
	std::array<FHfsmProgramVisibility, 3> Visibility{}; std::size_t VisibilityCount = 0;
	std::array<FRuntimeActionIntention, 8> Journal{}; std::size_t JournalCount = 0;
};
struct FActionsReplayPort
{
	AITransport::FRequestChannel Channel; AITransport::FRequestProducer Producer; AITransport::FReplyConsumer Replies; std::uint64_t Sequence = 0;
	bool Prepare(FRuntimeInstance& R, FRuntimeOwner Owner, std::uint64_t Id)
	{
		AITransport::FRequestLimits Limits; Limits.MaxOutstanding = 16; Limits.RequestQueueSlots = Limits.CancelQueueSlots = 16;
		Limits.MaxRequestBytes = ActionsCommandBytes; Limits.MaxReplyBytes = ActionsReplyBytes; Limits.MaxSnapshotBytes = 1024; Limits.InputSnapshotClones = 0; Limits.TraceRecords = 32;
		AITransport::FRequestReader Reader; AITransport::FReplyWriter Writer;
		return Channel.Prepare(Limits, {241, 1, 0}, {241, Id, 1}, {241, 99, 1}) == AITransport::ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == AITransport::ETransportStatus::Success
			&& R.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready;
	}
	bool Send(const FRuntimeActionCommand& Command, std::uint64_t Tick)
	{
		std::array<std::byte, ActionsCommandBytes> Bytes{}; std::size_t N = 0; AITransport::FRequestTicket Ticket;
		if (EncodeActionsCommand(Command, Bytes, N) != ERuntimeStatus::Ready) { return false; }
		if (Producer.TryRequest({Sequence + 1, Tick, ActionsStageId, ActionsCommandSchema, std::span{Bytes}.first(N)}, nullptr, Ticket) != AITransport::ETransportStatus::Success) { return false; }
		++Sequence; return true;
	}
};
bool ActionsIntegrationScript(FActionsReplayPort& A, FActionsReplayPort& B)
{
	const FAgentLogicalKey SubjectA{{10, 1, 1}, 1, 1}, SubjectB{{20, 1, 1}, 1, 2};
	FRuntimeActionCommand C; C.Kind = ERuntimeActionCommand::RegisterSubject; C.Subject.Id = 1;
	BB_REQUIRE(A.Send(C, 1) && B.Send(C, 1));
	C = {}; C.Kind = ERuntimeActionCommand::BindMachine; C.Subject = SubjectA; C.Machine = {SubjectA, 1, 0}; C.Program = {24, 1}; C.ActionPeer = SubjectB.Source;
	BB_REQUIRE(A.Send(C, 2));
	C = {}; C.Kind = ERuntimeActionCommand::Claim; C.Subject = SubjectA; C.Resource = {1, 42}; C.LeaseTicks = 5;
	BB_REQUIRE(A.Send(C, 2)); C.Subject = SubjectB; C.Priority = 100; BB_REQUIRE(B.Send(C, 2));
	C = {}; C.Kind = ERuntimeActionCommand::StartMachine; C.Machine = {SubjectA, 1, 1}; BB_REQUIRE(A.Send(C, 3));
	C = {}; C.Kind = ERuntimeActionCommand::ReadIntentionsAfter; C.Limit = 8; BB_REQUIRE(B.Send(C, 3));
	C = {}; C.Kind = ERuntimeActionCommand::RemoveSubject; C.Subject = SubjectA; BB_REQUIRE(A.Send(C, 4));
	C = {}; C.Kind = ERuntimeActionCommand::Claim; C.Subject = SubjectB; C.Resource = {1, 42}; C.LeaseTicks = 5; BB_REQUIRE(B.Send(C, 4));
	C = {}; C.Kind = ERuntimeActionCommand::ReadIntentionsAfter; C.Limit = 8; BB_REQUIRE(B.Send(C, 5));
	C = {}; C.Kind = ERuntimeActionCommand::CompleteAction; C.Invocation = {{SubjectA, 1, 1}, {24, 1}, 0, 1}; BB_REQUIRE(B.Send(C, 5));
	C = {}; C.Kind = ERuntimeActionCommand::ReadIntentionsAfter; C.Limit = 8; BB_REQUIRE(B.Send(C, 6));
	return true;
}
bool ActionsIntegrationEvidence(const FActionsIntegrationCapture& Capture)
{
	std::array<FRuntimeActionIntention, ActionsMaxIntentionRead> Intentions{}, Retained{};
	std::array<FRuntimeReservationObservation, ActionsMaxResourceRead> Reservations{}; bool Began = false, Repeated = false, Late = false, Contended = false, Reclaimed = false;
	for (std::size_t Index = 0; Index < Capture.InputCount; ++Index)
	{
		const auto& Input = Capture.Inputs[Index]; FRuntimeActionReply Reply;
		BB_REQUIRE(Input.Record.Route == ActionsStageId && Input.Record.Schema == ActionsCommandSchema && Input.Record.ReplySchema == ActionsReplySchema
			&& Input.Record.Outcome == AITransport::ERequestOutcome::Completed && DecodeActionsReply(Input.Reply, {Intentions, Reservations}, Reply) == ERuntimeStatus::Ready);
		if (Input.Record.Key.Source == 20 && Input.Record.Key.Sequence == 2) { BB_REQUIRE(Reply.Disposition == EActionDisposition::Capacity); Contended = true; }
		if (Input.Record.Key.Source == 20 && Input.Record.Key.Sequence == 3)
		{ BB_REQUIRE(Reply.Disposition == EActionDisposition::Ready && Reply.Intentions.size() == 1 && Reply.Intentions[0].Kind == ERuntimeActionIntentionKind::Begin); Began = true; }
		if (Input.Record.Key.Source == 20 && Input.Record.Key.Sequence == 4)
		{ BB_REQUIRE(Reply.Disposition == EActionDisposition::Ready && Reply.Lease.Ordinal == 2 && Reply.Lease.Subject.Incarnation == 2); Reclaimed = true; }
		if (Input.Record.Key.Source == 20 && Input.Record.Key.Sequence == 5)
		{ BB_REQUIRE(Reply.Disposition == EActionDisposition::Ready && Reply.Intentions.size() == 2); std::copy(Reply.Intentions.begin(), Reply.Intentions.end(), Retained.begin()); }
		if (Input.Record.Key.Source == 20 && Input.Record.Key.Sequence == 6) { BB_REQUIRE(Reply.Disposition == EActionDisposition::StaleInvocation); Late = true; }
		if (Input.Record.Key.Source == 20 && Input.Record.Key.Sequence == 7)
		{ BB_REQUIRE(Reply.Disposition == EActionDisposition::Ready && Reply.Intentions.size() == 2 && Reply.Intentions[0] == Retained[0] && Reply.Intentions[1] == Retained[1]); Repeated = true; }
	}
	return Began && Repeated && Late && Contended && Reclaimed;
}
bool ActionsIntegrationRecord(bool Native, FActionsIntegrationCapture& Capture)
{
	Capture.Config = ActionsIntegrationConfig(); Capture.Config.Actions.bHfsmEnabled = true; Capture.Config.HfsmPrograms.bEnabled = true;
	Capture.Config.MaxStages = 2; Capture.Config.MaxStageDependencies = 1; Capture.Config.StageBudget = 1; Capture.Config.MaxCatchUpSteps = 1;
	Capture.Config.Admission.TraceRecordsPerStream = 32; Capture.Config.Admission.MaxReplayRecords = 32; Capture.Config.Admission.MaxSnapshotBytes = 1024;
	auto Runtime = RuntimeSupport::TryMakeShared<FRuntimeInstance>(); auto Recorder = RuntimeSupport::TryMakeShared<FActionsIntegrationRecorder>(); BB_REQUIRE(Runtime && Recorder);
	Recorder->Blocking = Native; const FStageRegistration Registration{{80, 0, 1, 1, 0, EStageWorkClass::Normal}, Recorder};
	const FStageEdge Edge{ActionsStageId, 80, EStageVisibility::SameTick}; FRuntimeOwner Owner;
	BB_REQUIRE(Runtime->Prepare(Capture.Config, std::span{&Registration, 1}, std::span{&Edge, 1}) == ERuntimeStatus::Ready && Runtime->Start(Owner) == ERuntimeStatus::Ready);
	FHfsmProgramPublisher Publisher; auto Program = ActionsIntegrationProgram(1), Unused = ActionsIntegrationProgram(2); FRuntimeHfsmProgramKey Key;
	BB_REQUIRE(Program && Unused && Runtime->AcquireHfsmProgramPublisher(Owner, Publisher) == ERuntimeStatus::Ready
		&& Publisher.TryPublish(Program, Key) == EHfsmProgramPublicationStatus::Ready && Runtime->BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready);
	FActionsReplayPort A, B; BB_REQUIRE(A.Prepare(*Runtime, Owner, 10) && B.Prepare(*Runtime, Owner, 20) && ActionsIntegrationScript(A, B));
	FRuntimeWorker Worker; bool Good = true;
	if (Native)
	{
		Good = Runtime->Pause(Owner) == ERuntimeStatus::Ready && Worker.Start(Runtime, Owner) == ERuntimeWorkerStatus::Ready;
		if (Good) { Good = Recorder->Wait() && Publisher.TryPublish(Unused, Key) == EHfsmProgramPublicationStatus::Ready; }
		static_cast<void>(Worker.RequestStop()); Recorder->Release(); Good &= Worker.Join() == ERuntimeWorkerStatus::Ready;
	}
	else
	{
		for (std::size_t Tick = 0; Tick < ActionsIntegrationTicks && Good; ++Tick)
		{ FRuntimeAdvanceResult Out; Good = Runtime->StepTicks(Owner, 1, Out) == ERuntimeStatus::Ready && Out.FirstFailure == ERuntimeStatus::Ready; }
		Good &= Publisher.TryPublish(Unused, Key) == EHfsmProgramPublicationStatus::Ready && Runtime->Stop() == ERuntimeStatus::Ready;
	}
	if (!Good || Recorder->Count != ActionsIntegrationTicks || Recorder->Failed.load() || !Recorder->Calibrated || Recorder->Attempts || Recorder->NewCalls)
	{ std::fprintf(stderr, "Record native=%u good=%u count=%llu failed=%u calibrated=%u attempts=%llu new=%llu\n", unsigned(Native), unsigned(Good), static_cast<unsigned long long>(Recorder->Count), unsigned(Recorder->Failed.load()), unsigned(Recorder->Calibrated), static_cast<unsigned long long>(Recorder->Attempts), static_cast<unsigned long long>(Recorder->NewCalls)); }
	BB_REQUIRE(Good && Recorder->Count == ActionsIntegrationTicks && !Recorder->Failed.load() && Recorder->Calibrated && Recorder->Attempts == 0 && Recorder->NewCalls == 0);
	Capture.Recorder = Recorder; Capture.InputCount = Capture.ControlCount = 0;
	for (auto Source : {10u, 20u})
	{
		bool Empty = false;
		while (Capture.InputCount < Capture.Trace.size())
		{
			auto& T = Capture.Trace[Capture.InputCount]; const auto Status = Native ? Worker.TryExtractAdmissionTrace(Source, T.Buffers(), T.Record) : Runtime->TryExtractAdmissionTrace(Owner, Source, T.Buffers(), T.Record);
			if (Status == ERuntimeStatus::Empty) { Empty = true; break; }
			BB_REQUIRE(Status == ERuntimeStatus::Ready); Capture.Inputs[Capture.InputCount++] = T.View();
		}
		BB_REQUIRE(Empty);
	}
	bool Empty = false;
	while (Capture.ControlCount < Capture.Controls.size())
	{
		const auto Status = Native ? Worker.TryExtractAdmissionControl(Capture.Controls[Capture.ControlCount]) : Runtime->TryExtractAdmissionControl(Owner, Capture.Controls[Capture.ControlCount]);
		if (Status == ERuntimeStatus::Empty) { Empty = true; break; } BB_REQUIRE(Status == ERuntimeStatus::Ready); ++Capture.ControlCount;
	}
	BB_REQUIRE(Empty && Capture.InputCount == 12 && ActionsIntegrationEvidence(Capture));
	BB_REQUIRE((Native ? Worker.ReadPerceptionReplaySetup(Capture.Setup) : Runtime->ReadPerceptionReplaySetup(Owner, Capture.Setup)) == ERuntimeStatus::Ready
		&& Capture.Setup.HfsmProgramManifestCount == 2);
	for (std::uint32_t I = 0; I < 2; ++I)
	{
		std::size_t Written = 0; FRuntimeHfsmProgramKey K;
		BB_REQUIRE((Native ? Worker.CopyHfsmProgramRevision(I, Capture.ProgramBytes[I], K, Written) : Runtime->CopyHfsmProgramRevision(Owner, I, Capture.ProgramBytes[I], K, Written)) == ERuntimeStatus::Ready);
		Capture.Programs[I] = {K, std::span{Capture.ProgramBytes[I]}.first(Written)};
	}
	BB_REQUIRE((Native ? Worker.CopyHfsmProgramVisibility(Capture.Visibility, Capture.VisibilityCount) : Runtime->CopyHfsmProgramVisibility(Owner, Capture.Visibility, Capture.VisibilityCount)) == ERuntimeStatus::Ready
		&& Capture.VisibilityCount == 1 && Capture.Visibility[0].PublishedPrefix == 1);
	std::array<FRuntimeActionIntention, 1> Short; Short[0].Sequence = 987; std::size_t ShortCount = 987;
	BB_REQUIRE((Native ? Worker.CopyActionIntentionJournal(Short, ShortCount) : Runtime->CopyActionIntentionJournal(Owner, Short, ShortCount)) == ERuntimeStatus::CapacityExceeded
		&& ShortCount == 987 && Short[0].Sequence == 987);
	BB_REQUIRE((Native ? Worker.CopyActionIntentionJournal(Capture.Journal, Capture.JournalCount) : Runtime->CopyActionIntentionJournal(Owner, Capture.Journal, Capture.JournalCount)) == ERuntimeStatus::Ready
		&& Capture.JournalCount == 2 && Capture.Journal[0].Kind == ERuntimeActionIntentionKind::Begin && Capture.Journal[1].Kind == ERuntimeActionIntentionKind::Cancel
		&& Capture.Journal[1].Reason == ERuntimeActionCancelReason::AgentRemoved && Capture.Journal[0].Destination == FAgentSourceKey{20, 1, 1});
	return true;
}
bool ActionsIntegrationCompare(const FActionsIntegrationCapture& A, const FActionsIntegrationCapture& B)
{
	BB_REQUIRE(A.Setup == B.Setup && A.InputCount == B.InputCount && A.ControlCount == B.ControlCount && A.JournalCount == B.JournalCount);
	for (std::size_t I = 0; I < A.InputCount; ++I)
	{ BB_REQUIRE(A.Inputs[I].Record == B.Inputs[I].Record && std::equal(A.Inputs[I].Request.begin(), A.Inputs[I].Request.end(), B.Inputs[I].Request.begin(), B.Inputs[I].Request.end())
		&& std::equal(A.Inputs[I].Reply.begin(), A.Inputs[I].Reply.end(), B.Inputs[I].Reply.begin(), B.Inputs[I].Reply.end())); }
	for (std::size_t I = 0; I < A.ControlCount; ++I) { BB_REQUIRE(A.Controls[I] == B.Controls[I]); }
	for (std::size_t I = 0; I < A.JournalCount; ++I) { BB_REQUIRE(A.Journal[I] == B.Journal[I]); }
	for (std::size_t I = 0; I < ActionsIntegrationTicks; ++I)
	{ BB_REQUIRE(A.Recorder->Publications[I] == B.Recorder->Publications[I] && std::equal(A.Recorder->Frames[I].begin(), A.Recorder->Frames[I].begin() + A.Recorder->Publications[I].ByteCount, B.Recorder->Frames[I].begin())); }
	return true;
}
ERuntimeStatus ActionsIntegrationPrepareReplay(FRuntimeInstance& Runtime, FRuntimeOwner Owner, const FActionsIntegrationCapture& Capture,
	const FPerceptionReplaySetup& Setup, std::span<const FPerceptionReplayHfsmProgram> Programs)
{
	return Runtime.PreparePerceptionReplay(Owner, Setup, std::span{Capture.Inputs}.first(Capture.InputCount), std::span{Capture.Controls}.first(Capture.ControlCount),
		{}, {}, {}, {}, {}, {}, {}, Programs, std::span{Capture.Visibility}.first(Capture.VisibilityCount));
}
bool ActionsIntegrationParity()
{
	auto Manual = RuntimeSupport::TryMakeUnique<FActionsIntegrationCapture>(), Native = RuntimeSupport::TryMakeUnique<FActionsIntegrationCapture>();
	BB_REQUIRE(Manual && Native && ActionsIntegrationRecord(false, *Manual) && ActionsIntegrationRecord(true, *Native));
	return ActionsIntegrationCompare(*Manual, *Native);
}
struct FActionsExportAliasStorage
{
	FRuntimeHfsmProgramKey Key{987, 654}; std::size_t Written = 321;
	std::array<std::byte, 262144> Bytes{};
};
bool ActionsIntegrationExportAliases()
{
	auto Config = ActionsIntegrationConfig(); Config.Actions.bHfsmEnabled = Config.Actions.bReservationsEnabled = false; Config.HfsmPrograms.bEnabled = true;
	Config.Admission.TraceRecordsPerStream = 1; Config.Admission.MaxReplayRecords = 4; Config.Admission.MaxSnapshotBytes = 1024;
	FRuntimeInstance Runtime; FRuntimeOwner Owner; FHfsmProgramPublisher Publisher; auto Program = ActionsIntegrationProgram(1); FRuntimeHfsmProgramKey Key;
	BB_REQUIRE(Program && Runtime.Prepare(Config) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
		&& Runtime.AcquireHfsmProgramPublisher(Owner, Publisher) == ERuntimeStatus::Ready && Runtime.BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready);
	FRuntimeAdvanceResult Out; BB_REQUIRE(Runtime.StepTicks(Owner, 2, Out) == ERuntimeStatus::Ready && Publisher.TryPublish(Program, Key) == EHfsmProgramPublicationStatus::Ready
		&& Runtime.StepTicks(Owner, 1, Out) == ERuntimeStatus::Ready && Runtime.Stop() == ERuntimeStatus::Ready);
	auto Storage = RuntimeSupport::TryMakeUnique<FActionsExportAliasStorage>(), Before = RuntimeSupport::TryMakeUnique<FActionsExportAliasStorage>(); BB_REQUIRE(Storage && Before);
	Storage->Bytes.fill(std::byte{0x5a}); std::memcpy(Before.get(), Storage.get(), sizeof(*Storage));
	FRuntimeHfsmProgramKey DisjointKey; std::size_t DisjointCount = 0;
	BB_REQUIRE(Runtime.CopyHfsmProgramRevision(Owner, 0, Storage->Bytes, DisjointKey, DisjointCount) == ERuntimeStatus::Ready
		&& DisjointKey == Key && DisjointCount == Program->GetCanonicalBytes().size()
		&& std::equal(Program->GetCanonicalBytes().begin(), Program->GetCanonicalBytes().end(), Storage->Bytes.begin()));
	std::memcpy(Storage.get(), Before.get(), sizeof(*Storage)); const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	DisjointCount = 987; auto Region = std::as_writable_bytes(std::span{Storage.get(), 1});
	BB_REQUIRE(Runtime.CopyHfsmProgramRevision(Owner, 0, Region, Storage->Key, DisjointCount) == ERuntimeStatus::InvalidConfiguration
		&& DisjointCount == 987 && std::memcmp(Storage.get(), Before.get(), sizeof(*Storage)) == 0);
	DisjointKey = {111, 222};
	BB_REQUIRE(Runtime.CopyHfsmProgramRevision(Owner, 0, Region, DisjointKey, Storage->Written) == ERuntimeStatus::InvalidConfiguration
		&& DisjointKey == FRuntimeHfsmProgramKey{111, 222} && std::memcmp(Storage.get(), Before.get(), sizeof(*Storage)) == 0);
	auto ScalarAlias = [&]<class T>(T& Counter)
	{
		if constexpr (std::is_same_v<T, std::size_t>)
		{ return Runtime.CopyHfsmProgramRevision(Owner, 0, Storage->Bytes, Storage->Key, Counter) == ERuntimeStatus::InvalidConfiguration
			&& std::memcmp(Storage.get(), Before.get(), sizeof(*Storage)) == 0; }
		return true;
	};
	BB_REQUIRE(ScalarAlias(Storage->Key.Id));
	std::array<FHfsmProgramVisibility, 3> Values{}; std::size_t Count = 987;
	BB_REQUIRE(Runtime.CopyHfsmProgramVisibility(Owner, Values, Count) == ERuntimeStatus::Ready && Count == 1 && Values[0].Tick == 3 && Values[0].Tick != Count);
	Values.fill({987, 654}); const auto Previous = Values;
	auto VisibilityAlias = [&]<class T>(T& Counter)
	{
		if constexpr (std::is_same_v<T, std::size_t>)
		{ return Runtime.CopyHfsmProgramVisibility(Owner, Values, Counter) == ERuntimeStatus::InvalidConfiguration && Values == Previous; }
		return true;
	};
	BB_REQUIRE(VisibilityAlias(Values[0].Tick) && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	return true;
}
bool ActionsIntegrationReplay()
{
	BB_REQUIRE(ActionsIntegrationExportAliases());
	auto Capture = RuntimeSupport::TryMakeUnique<FActionsIntegrationCapture>(); BB_REQUIRE(Capture && ActionsIntegrationRecord(false, *Capture));
	const FStageEdge Edge{ActionsStageId, 80, EStageVisibility::SameTick};
	auto Fresh = [&](RuntimeSupport::TShared<FRuntimeInstance>& Runtime, FRuntimeOwner& Owner, RuntimeSupport::TShared<FActionsIntegrationRecorder>& Recorder)
	{
		Runtime = RuntimeSupport::TryMakeShared<FRuntimeInstance>(); Recorder = RuntimeSupport::TryMakeShared<FActionsIntegrationRecorder>();
		if (!Runtime || !Recorder) { return false; } const FStageRegistration Registration{{80, 0, 1, 1, 0, EStageWorkClass::Normal}, Recorder};
		return Runtime->Prepare(Capture->Config, std::span{&Registration, 1}, std::span{&Edge, 1}) == ERuntimeStatus::Ready && Runtime->Start(Owner) == ERuntimeStatus::Ready;
	};
	std::uint64_t Sites = 0;
	{
		RuntimeSupport::TShared<FRuntimeInstance> Runtime; RuntimeSupport::TShared<FActionsIntegrationRecorder> Recorder; FRuntimeOwner Owner;
		BB_REQUIRE(Fresh(Runtime, Owner, Recorder)); FRuntimeObservation Before, After; BB_REQUIRE(Runtime->TryObserve(Before) == ERuntimeStatus::Ready);
		auto Wrong = Capture->Setup; Wrong.Actions.NextInvocation = 0; const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		BB_REQUIRE(ActionsIntegrationPrepareReplay(*Runtime, Owner, *Capture, Wrong, Capture->Programs) == ERuntimeStatus::InvalidReplay
			&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts && Runtime->TryObserve(After) == ERuntimeStatus::Ready && Before == After);
		const auto Initial = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		BB_REQUIRE(ActionsIntegrationPrepareReplay(*Runtime, Owner, *Capture, Capture->Setup, Capture->Programs) == ERuntimeStatus::Ready);
		Sites = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Initial; static_cast<void>(Runtime->Stop());
	}
	for (std::uint64_t Index = 0; Index < Sites; ++Index)
	{
		RuntimeSupport::TShared<FRuntimeInstance> Runtime; RuntimeSupport::TShared<FActionsIntegrationRecorder> Recorder; FRuntimeOwner Owner;
		BB_REQUIRE(Fresh(Runtime, Owner, Recorder)); FRuntimeObservation Before, After; BB_REQUIRE(Runtime->TryObserve(Before) == ERuntimeStatus::Ready);
		{ RuntimeSupport::FAllocationFailureScope Fail(Index); BB_REQUIRE(ActionsIntegrationPrepareReplay(*Runtime, Owner, *Capture, Capture->Setup, Capture->Programs) == ERuntimeStatus::AllocationFailure
			&& Runtime->TryObserve(After) == ERuntimeStatus::Ready && Before == After && Runtime->ValidateOwner(Owner) == ERuntimeStatus::Ready); }
		BB_REQUIRE(Runtime->Stop() == ERuntimeStatus::Ready);
	}
	for (bool Native : {false, true})
	{
		RuntimeSupport::TShared<FRuntimeInstance> Runtime; RuntimeSupport::TShared<FActionsIntegrationRecorder> Recorder; FRuntimeOwner Owner; BB_REQUIRE(Fresh(Runtime, Owner, Recorder));
		BB_REQUIRE(ActionsIntegrationPrepareReplay(*Runtime, Owner, *Capture, Capture->Setup, Capture->Programs) == ERuntimeStatus::Ready);
		FRuntimeWorker Worker;
		if (Native)
		{
			BB_REQUIRE(Runtime->Pause(Owner) == ERuntimeStatus::Ready && Worker.Start(Runtime, Owner) == ERuntimeWorkerStatus::Ready);
			const bool Finished = Recorder->Wait(); static_cast<void>(Worker.RequestStop()); Recorder->Release(); const auto Joined = Worker.Join();
			BB_REQUIRE(Finished && Joined == ERuntimeWorkerStatus::Ready);
			FRuntimeWorkerObservation Observation; BB_REQUIRE(Worker.TryObserve(Observation) == ERuntimeWorkerStatus::Ready
				&& Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped && Observation.Runtime.Admission.ReplayMismatches == 0);
		}
		else
		{
			for (std::size_t Tick = 0; Tick < ActionsIntegrationTicks; ++Tick)
			{ FRuntimeAdvanceResult Out; BB_REQUIRE(Runtime->StepTicks(Owner, 1, Out) == ERuntimeStatus::Ready && Out.FirstFailure == ERuntimeStatus::Ready); }
			FRuntimeObservation Observation; BB_REQUIRE(Runtime->TryObserve(Observation) == ERuntimeStatus::Ready
				&& Observation.Lifecycle == ERuntimeLifecycle::Stopped && Observation.Admission.ReplayMismatches == 0);
		}
		BB_REQUIRE(Recorder->Count == ActionsIntegrationTicks && Recorder->Calibrated && Recorder->Attempts == 0 && Recorder->NewCalls == 0);
		std::array<FRuntimeActionIntention, 8> Journal; std::size_t Count = 0;
		BB_REQUIRE((Native ? Worker.CopyActionIntentionJournal(Journal, Count) : Runtime->CopyActionIntentionJournal(Owner, Journal, Count)) == ERuntimeStatus::Ready && Count == Capture->JournalCount);
		for (std::size_t I = 0; I < Count; ++I) { BB_REQUIRE(Journal[I] == Capture->Journal[I]); }
		auto Export = RuntimeSupport::TryMakeUnique<FActionsExportAliasStorage>(); BB_REQUIRE(Export);
		auto CopyProgram = [&](std::uint32_t Index, std::span<std::byte> Bytes, FRuntimeHfsmProgramKey& Key, std::size_t& Written)
		{ return Native ? Worker.CopyHfsmProgramRevision(Index, Bytes, Key, Written) : Runtime->CopyHfsmProgramRevision(Owner, Index, Bytes, Key, Written); };
		for (std::uint32_t I = 0; I < Capture->Programs.size(); ++I)
		{ BB_REQUIRE(CopyProgram(I, Export->Bytes, Export->Key, Export->Written) == ERuntimeStatus::Ready && Export->Key == Capture->Programs[I].Key
			&& Export->Written == Capture->Programs[I].Bytes.size() && std::equal(Capture->Programs[I].Bytes.begin(), Capture->Programs[I].Bytes.end(), Export->Bytes.begin())); }
		Export->Bytes.fill(std::byte{0x5a}); Export->Key = {987, 654}; Export->Written = 321;
		BB_REQUIRE(CopyProgram(2, Export->Bytes, Export->Key, Export->Written) == ERuntimeStatus::UnknownRequest && Export->Key == FRuntimeHfsmProgramKey{987, 654}
			&& Export->Written == 321 && std::all_of(Export->Bytes.begin(), Export->Bytes.end(), [](auto Byte) { return Byte == std::byte{0x5a}; }));
		std::size_t AliasCount = 987;
		BB_REQUIRE(CopyProgram(0, std::as_writable_bytes(std::span{Export.get(), 1}), Export->Key, AliasCount) == ERuntimeStatus::InvalidConfiguration
			&& AliasCount == 987 && Export->Key == FRuntimeHfsmProgramKey{987, 654} && Export->Written == 321
			&& std::all_of(Export->Bytes.begin(), Export->Bytes.end(), [](auto Byte) { return Byte == std::byte{0x5a}; }));
		std::array<FHfsmProgramVisibility, 3> Visibility{}; std::size_t VisibleCount = 987;
		auto CopyVisibility = [&](std::span<FHfsmProgramVisibility> Values, std::size_t& Number)
		{ return Native ? Worker.CopyHfsmProgramVisibility(Values, Number) : Runtime->CopyHfsmProgramVisibility(Owner, Values, Number); };
		BB_REQUIRE(CopyVisibility(Visibility, VisibleCount) == ERuntimeStatus::Ready && VisibleCount == Capture->VisibilityCount
			&& std::equal(Capture->Visibility.begin(), Capture->Visibility.begin() + VisibleCount, Visibility.begin()) && Visibility[VisibleCount - 1].PublishedPrefix == 1);
		Visibility.fill({987, 654}); const auto Previous = Visibility;
		auto RejectVisibilityAlias = [&]<class T>(T& Counter)
		{ if constexpr (std::is_same_v<T, std::size_t>) { return CopyVisibility(Visibility, Counter) == ERuntimeStatus::InvalidConfiguration && Visibility == Previous; } return true; };
		BB_REQUIRE(RejectVisibilityAlias(Visibility[0].Tick));
		for (std::size_t I = 0; I < ActionsIntegrationTicks; ++I)
		{ BB_REQUIRE(Recorder->Publications[I] == Capture->Recorder->Publications[I]
			&& std::equal(Recorder->Frames[I].begin(), Recorder->Frames[I].begin() + Recorder->Publications[I].ByteCount, Capture->Recorder->Frames[I].begin())); }
	}
	std::fprintf(stdout, "Actions replay cold faults=%llu\n", static_cast<unsigned long long>(Sites)); return true;
}
}
