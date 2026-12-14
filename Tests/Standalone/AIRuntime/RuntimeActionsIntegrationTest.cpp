#include "RuntimeBlackboardTestSupport.h"
#include "AIRuntime/RuntimeActionsProtocol.h"
#include "AIRuntime/RuntimeWorker.h"
#include "NexusRuntimeSupport/ScopedFloatingPointEnvironment.h"
#include "Attention/Attention.h"
#include "Attention/Data/Structs/AttentionProfile.h"
#include "Attention/Data/Enums/AttentionStatus.h"
#include <string_view>
#include <condition_variable>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <cfenv>
#include <algorithm>
#if defined(_M_X64) || defined(__x86_64__)
#include <xmmintrin.h>
#endif

namespace Nexus::AIRuntime::Tests
{
class FActionsIntegrationWatchdog
{
public:
	explicit FActionsIntegrationWatchdog(const char* Case) : Thread([this, Case]
	{
		std::unique_lock Lock(Mutex);
		if (!Condition.wait_for(Lock, std::chrono::seconds(60), [this] { return Finished; }))
		{ std::fprintf(stderr, "Actions integration watchdog: %s\n", Case); std::fflush(stderr); std::_Exit(93); }
	}) {}
	~FActionsIntegrationWatchdog()
	{
		{ const std::lock_guard Lock(Mutex); Finished = true; }
		Condition.notify_one(); Thread.join();
	}
private:
	std::mutex Mutex; std::condition_variable Condition; bool Finished = false; std::thread Thread;
};
FRuntimeReservationResourcesLease ActionsIntegrationResources()
{
	const std::array<Reservations::FReservationResourceDefinition, 1> Definitions{{{{1, 42}, 1}}};
	FRuntimeReservationResourcesLease Out;
	if (FRuntimeReservationResources::Prepare(Definitions, {}, Out) != ERuntimeReservationResourceStatus::Ready) { return {}; }
	return Out;
}
FRuntimeConfig ActionsIntegrationConfig()
{
	FRuntimeConfig C; C.Actions.bReservationsEnabled = true; C.Actions.Resources = ActionsIntegrationResources();
	C.Actions.MaxSources = 4; C.Actions.MaxMachines = 4; C.Actions.MaxMachinesPerSource = 2; C.Actions.MaxBindingsPerMachine = 4;
	C.Actions.MaxInvocations = 16; C.Actions.MaxInvocationsPerSource = 8; C.Actions.BeginJournalPerPeer = 8;
	C.Actions.MachineStepsPerSource = 2; C.Actions.MachineStepsPerTick = 4; C.Actions.MaxOutputBytes = 4096;
	C.Actions.MaxReservedBytes = 1024 * 1024; C.MaxAgents = 8; C.MaxStages = 1; C.StageBudget = 0;
	C.MaxStageOutputBytes = 4096; C.MaxReservedBytes = 16 * 1024 * 1024;
	C.Admission.MaxStreams = 2; C.Admission.MaxPendingPerStream = 16; C.Admission.IntakePerStream = 16; C.Admission.StageAdmissionsPerStream = 16;
	C.Admission.MaxReplyBytes = ActionsReplyBytes; C.Admission.MaxSnapshotClonesPerRequest = 0;
	return C;
}
struct FActionsIntegrationPort
{
	AITransport::FRequestChannel Channel; AITransport::FRequestProducer Producer; AITransport::FReplyConsumer Replies;
	AITransport::FRequestReply OwnedReply; std::uint64_t Sequence = 0; FAgentSourceKey Source;
	std::array<FRuntimeActionIntention, ActionsMaxIntentionRead> Intentions{};
	std::array<FRuntimeReservationObservation, ActionsMaxResourceRead> Reservations{};
	bool Prepare(FRuntimeInstance& R, FRuntimeOwner Owner, std::uint64_t Id, std::uint32_t Trace = 0)
	{
		AITransport::FRequestLimits Limits; Limits.MaxOutstanding = 16; Limits.RequestQueueSlots = Limits.CancelQueueSlots = 16;
		Limits.MaxRequestBytes = ActionsCommandBytes; Limits.MaxReplyBytes = ActionsReplyBytes; Limits.MaxSnapshotBytes = 65536;
		Limits.InputSnapshotClones = 0; Limits.TraceRecords = Trace; Source = {Id, 1, 1};
		AITransport::FRequestReader Reader; AITransport::FReplyWriter Writer;
		return Channel.Prepare(Limits, {240, 1, 0}, {240, Id, 1}, {240, 99, 1}) == AITransport::ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == AITransport::ETransportStatus::Success
			&& R.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready;
	}
	bool Send(const FRuntimeActionCommand& Command, std::uint64_t Target = 0)
	{
		std::array<std::byte, ActionsCommandBytes> Bytes{}; std::size_t Written = 0; AITransport::FRequestTicket Ticket;
		if (EncodeActionsCommand(Command, Bytes, Written) != ERuntimeStatus::Ready) { return false; }
		const auto Status = Producer.TryRequest({Sequence + 1, Target, ActionsStageId, ActionsCommandSchema, std::span{Bytes}.first(Written)}, nullptr, Ticket);
		if (Status != AITransport::ETransportStatus::Success) { return false; } ++Sequence; return true;
	}
	bool Receive(FRuntimeActionReply& Out)
	{
		return Replies.TryReceive(OwnedReply) == AITransport::ETransportStatus::Success && OwnedReply.Completion.Outcome == AITransport::ERequestOutcome::Completed
			&& DecodeActionsReply(OwnedReply.GetPayload(), {Intentions, Reservations}, Out) == ERuntimeStatus::Ready;
	}
};
struct FActionsIntegrationFixture
{
	FRuntimeConfig Config = ActionsIntegrationConfig(); FRuntimeInstance Runtime; FRuntimeOwner Owner; std::array<FActionsIntegrationPort, 2> Ports;
	bool Prepare()
	{
		BB_REQUIRE(Config.Actions.Resources && Runtime.Prepare(Config) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		BB_REQUIRE(Ports[0].Prepare(Runtime, Owner, 10, Config.Admission.TraceRecordsPerStream) && Ports[1].Prepare(Runtime, Owner, 20, Config.Admission.TraceRecordsPerStream)); return true;
	}
	bool Step() { FRuntimeAdvanceResult Out; return Runtime.StepTicks(Owner, 1, Out) == ERuntimeStatus::Ready && Out.FirstFailure == ERuntimeStatus::Ready; }
	bool Call(std::size_t Port, const FRuntimeActionCommand& Command, FRuntimeActionReply& Out)
	{ return Ports[Port].Send(Command) && Step() && Ports[Port].Receive(Out); }
	~FActionsIntegrationFixture() { static_cast<void>(Runtime.Stop()); }
};
class FActionsIntegrationCounter final : public IRuntimeStage
{
public:
	std::uint64_t Calls = 0;
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	void ResetForInstance() noexcept override { Calls = 0; }
	ERuntimeStatus Execute(FStageContext&) noexcept override { ++Calls; return ERuntimeStatus::Ready; }
};
bool ActionsIntegrationConfiguration()
{
	FRuntimeConfig Empty, Disabled, Equal; FRuntimeCapacity Base, Retained;
	Disabled.Actions.Resources = ActionsIntegrationResources(); Equal.Actions.Resources = ActionsIntegrationResources();
	BB_REQUIRE(Disabled.Actions.Resources && Equal.Actions.Resources && Disabled.Actions.Resources.get() != Equal.Actions.Resources.get() && Disabled == Equal);
	BB_REQUIRE(FRuntimeInstance::Measure(Empty, Base) == ERuntimeStatus::Ready && FRuntimeInstance::Measure(Disabled, Retained) == ERuntimeStatus::Ready
		&& Retained.ReservationResourceBytes == Disabled.Actions.Resources->GetRetainedBytes() && Retained.ActionsBytes == 0 && Retained.HfsmProgramBytes == 0
		&& Retained.ReservedBytes == Base.ReservedBytes + Retained.ReservationResourceBytes);
	FRuntimeInstance R; BB_REQUIRE(R.Prepare(Empty) == ERuntimeStatus::Ready); FRuntimeObservation Before, After;
	BB_REQUIRE(R.TryObserve(Before) == ERuntimeStatus::Ready); Disabled.MaxReservedBytes = Retained.ReservedBytes - 1;
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	BB_REQUIRE(R.Prepare(Disabled) == ERuntimeStatus::CapacityExceeded && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts
		&& R.TryObserve(After) == ERuntimeStatus::Ready && Before == After);
	auto C = ActionsIntegrationConfig(); C.Actions.bHfsmEnabled = true; C.HfsmPrograms.bEnabled = true; FRuntimeCapacity Capacity; BB_REQUIRE(FRuntimeInstance::Measure(C, Capacity) == ERuntimeStatus::Ready && Capacity.ActionsBytes);
	auto Invalid = C; Invalid.MaxStageOutputBytes = C.Actions.MaxOutputBytes - 1;
	FRuntimeCapacity Sentinel; Sentinel.ReservedBytes = 987; const auto InvalidAttempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	BB_REQUIRE(FRuntimeInstance::Measure(Invalid, Sentinel) == ERuntimeStatus::InvalidConfiguration && Sentinel.ReservedBytes == 987
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == InvalidAttempts);
	std::uint64_t Sites = 0;
	{ FRuntimeInstance Candidate; const auto Initial = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		BB_REQUIRE(Candidate.Prepare(C) == ERuntimeStatus::Ready); Sites = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Initial; }
	for (std::uint64_t Index = 0; Index < Sites; ++Index)
	{
		FRuntimeInstance Candidate; FRuntimeOwner Owner; BB_REQUIRE(Candidate.Prepare(Empty) == ERuntimeStatus::Ready && Candidate.Start(Owner) == ERuntimeStatus::Ready
			&& Candidate.Stop() == ERuntimeStatus::Ready && Candidate.TryObserve(Before) == ERuntimeStatus::Ready);
		{ RuntimeSupport::FAllocationFailureScope Fail(Index); BB_REQUIRE(Candidate.Prepare(C) == ERuntimeStatus::AllocationFailure && Candidate.TryObserve(After) == ERuntimeStatus::Ready && Before == After); }
		BB_REQUIRE(Candidate.Start(Owner) == ERuntimeStatus::Ready && Candidate.Stop() == ERuntimeStatus::Ready);
	}
	{
		auto All = C; All.Actions.bHfsmEnabled = true; All.HfsmPrograms.bEnabled = true;
		All.Utility.bEnabled = All.Spatial.bEnabled = All.Stimulus.bEnabled = All.Hearing.bEnabled = All.Vision.bEnabled = true;
		All.Attention.bEnabled = All.Beliefs.bEnabled = All.Blackboard.bEnabled = All.ConditionBundles.bEnabled = true;
		All.MaxStages = 10; All.MaxStageDependencies = 16; All.MaxStageOutputBytes = All.Beliefs.MaxPublicationBytes; All.MaxReservedBytes = 512ULL * 1024 * 1024;
		All.Stimulus.CategoryCount = 1; All.Stimulus.Categories[0] = {7, StimulusBus::EStimulusKind::Sound, 0, 0, 1};
		All.Hearing.CategoryCount = 1; All.Hearing.Categories[0] = {2, Hearing::EHearingBand::Low, 1000, 0, 0};
		Attention::FAttentionCategory Category; Category.Id = 2; Attention::FAttentionProfile Profile; Profile.Categories = std::span{&Category, 1};
		BB_REQUIRE(Attention::FAttention::PrepareProfile(Profile, All.Attention.Profile) == Attention::EAttentionStatus::Ok);
		auto Counter = RuntimeSupport::TryMakeShared<FActionsIntegrationCounter>(); BB_REQUIRE(Counter);
		const FStageRegistration Registration{{99, 0, 1, 1, 0, EStageWorkClass::Normal}, Counter};
		FRuntimeInstance Runtime; FRuntimeOwner Owner; FRuntimeAdvanceResult Advance;
		const auto Prepared = Runtime.Prepare(All, std::span{&Registration, 1}); const auto Started = Runtime.Start(Owner);
		const auto Stepped = Runtime.StepTicks(Owner, 1, Advance);
		if (Prepared != ERuntimeStatus::Ready || Started != ERuntimeStatus::Ready || Stepped != ERuntimeStatus::Ready || Advance.FirstFailure != ERuntimeStatus::Ready)
		{ std::fprintf(stderr, "All9 prepare=%u start=%u step=%u failure=%u stage=%llu calls=%llu\n", unsigned(Prepared), unsigned(Started), unsigned(Stepped), unsigned(Advance.FirstFailure), static_cast<unsigned long long>(Advance.StageFailures), static_cast<unsigned long long>(Counter->Calls)); }
		BB_REQUIRE(Prepared == ERuntimeStatus::Ready && Started == ERuntimeStatus::Ready && Stepped == ERuntimeStatus::Ready && Advance.FirstFailure == ERuntimeStatus::Ready && Counter->Calls == 0);
		for (auto Stage : {UtilityStageId, SpatialStageId, StimulusStageId, HearingStageId, VisionStageId, AttentionStageId, BeliefsStageId, BlackboardStageId, ActionsStageId})
		{ FStageObservation Observation; BB_REQUIRE(Runtime.ReadStageObservation(Owner, Stage, Observation) == ERuntimeStatus::Ready && Observation.ExecutionCount == 1); }
		BB_REQUIRE(Runtime.SetStageBudget(Owner, UINT32_MAX - 8) == ERuntimeStatus::CapacityExceeded && Runtime.SetStageBudget(Owner, 1) == ERuntimeStatus::Ready
			&& Runtime.StepTicks(Owner, 1, Advance) == ERuntimeStatus::Ready && Advance.FirstFailure == ERuntimeStatus::Ready && Counter->Calls == 1 && Runtime.Stop() == ERuntimeStatus::Ready);
		const std::array<FStageEdge, 2> Cycle{{{ActionsStageId, 99, EStageVisibility::SameTick}, {99, BlackboardStageId, EStageVisibility::SameTick}}};
		BB_REQUIRE(FRuntimeInstance::Measure(All, Sentinel, std::span{&Registration, 1}, Cycle) == ERuntimeStatus::InvalidConfiguration);
	}
	std::fprintf(stdout, "Actions reserved=%llu service=%llu resources=%llu faults=%llu\n", static_cast<unsigned long long>(Capacity.ReservedBytes),
		static_cast<unsigned long long>(Capacity.ActionsBytes), static_cast<unsigned long long>(Capacity.ReservationResourceBytes), static_cast<unsigned long long>(Sites));
	return true;
}
ConditionVM::FConditionBundleLease ActionsIntegrationConditions()
{
	using namespace Blackboard; using namespace ConditionVM;
	const std::array<FBlackboardKeyDefinition, 2> Agent{{{"Enabled", EBlackboardValueType::Bool, true, 1},
		{"Number", EBlackboardValueType::Float32, std::bit_cast<float>(std::uint32_t{0x00400000}), 3}}};
	const std::array<FBlackboardKeyDefinition, 1> Squad{{{"Enabled", EBlackboardValueType::Bool, false, 2}}};
	FBlackboardLayout A, S;
	if (A.Prepare({EBlackboardKind::Agent, Agent}).Error != EBlackboardLayoutError::None || S.Prepare({EBlackboardKind::Squad, Squad}).Error != EBlackboardLayoutError::None) { return {}; }
	const auto Offset = A.FindKey("Number")->Offset;
	const std::array<std::uint8_t, 16> Numeric{0x12, std::uint8_t(Offset), std::uint8_t(Offset >> 8), 0x03, 0, 0, 0, 0x7f, 0x2a, 0x03, 0, 0, 0x80, 0x3f, 0x24, 0x7f};
	const auto Enabled = A.FindKey("Enabled")->Offset;
	const std::array<std::uint8_t, 8> Both{0x10, std::uint8_t(Enabled), std::uint8_t(Enabled >> 8), 0x13, 0, 0, 0x30, 0x7f};
	const std::array<FConditionBundleProgramInput, 2> Programs{{
		{1, {FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{Numeric}), A.GetHash(), {}}},
		{2, {FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{Both}), A.GetHash(), S.GetHash()}}}};
	FConditionBundleLease Out;
	if (FConditionBundle::Prepare({{24, 1}, Agent, Squad, Programs}, {}, Out).Status != EConditionBundleStatus::Ready) { return {}; }
	return Out;
}
bool ActionsIntegrationGuards()
{
	FActionsIntegrationFixture F; F.Config.Actions.bHfsmEnabled = true; F.Config.HfsmPrograms.bEnabled = true;
	F.Config.Blackboard = BlackboardTestConfig(); F.Config.ConditionBundles.bEnabled = true; F.Config.MaxStages = 2; F.Config.MaxStageDependencies = 1;
	const auto Canonical = ActionsIntegrationConditions(), Foreign = ActionsIntegrationConditions(); BB_REQUIRE(Canonical && Foreign && Canonical.get() != Foreign.get());
	const std::array<HFSM::FHfsmState, 3> States{{
		{HFSM::FHfsmLimits::InvalidId, 1, 0, 0}, {0, HFSM::FHfsmLimits::InvalidId, 0, 1}, {0, HFSM::FHfsmLimits::InvalidId, 1, 1}}};
	const std::array<HFSM::FHfsmTaskBinding, 2> Bindings{{{0}, {0}}};
	const std::array<FRuntimeHfsmTaskInput, 1> Tasks{{{ERuntimeHfsmTask::WaitEvent, 0, 1, {}}}};
	const std::array<FRuntimeHfsmGuardInput, 2> Guards{{{2}, {1}}};
	const std::array<HFSM::FHfsmTransition, 2> Transitions{{
		{1, 2, HFSM::EHfsmTrigger::PerStep, 0, 0, 10}, {1, 2, HFSM::EHfsmTrigger::PerStep, 0, 1, 1}}};
	FRuntimeHfsmProgramLease Program;
	BB_REQUIRE(FRuntimeHfsmProgram::Prepare({{25, 1}, States, Bindings, Transitions, Tasks, Guards, Foreign}, {}, Program).Status == ERuntimeHfsmProgramStatus::Ready && F.Prepare());
	FConditionBundlePublisher Conditions; FHfsmProgramPublisher Programs; ConditionVM::FConditionBundleKey CK; FRuntimeHfsmProgramKey PK;
	BB_REQUIRE(F.Runtime.AcquireConditionBundlePublisher(F.Owner, Conditions) == ERuntimeStatus::Ready && Conditions.TryPublish(Canonical, CK) == EConditionBundlePublicationStatus::Ready
		&& F.Runtime.AcquireHfsmProgramPublisher(F.Owner, Programs) == ERuntimeStatus::Ready && Programs.TryPublish(Program, PK) == EHfsmProgramPublicationStatus::Ready);
	auto BoardCall = [&](const FRuntimeBlackboardCommand& Command, FRuntimeBlackboardReply& Out)
	{
		std::array<std::byte, BlackboardCommandBytes> Bytes{}; std::size_t N = 0; AITransport::FRequestTicket Ticket; auto& Port = F.Ports[0];
		if (EncodeBlackboardCommand(Command, Bytes, N) != ERuntimeStatus::Ready
			|| Port.Producer.TryRequest({Port.Sequence + 1, 0, BlackboardStageId, BlackboardCommandSchema, std::span{Bytes}.first(N)}, nullptr, Ticket) != AITransport::ETransportStatus::Success) { return false; }
		++Port.Sequence; if (!F.Step() || Port.Replies.TryReceive(Port.OwnedReply) != AITransport::ETransportStatus::Success) { return false; }
		std::array<FRuntimeBoardFieldValue, 2> Values; return DecodeBlackboardReply(Port.OwnedReply.GetPayload(), Values, Out) == ERuntimeStatus::Ready;
	};
	FRuntimeBlackboardCommand Register; Register.Kind = ERuntimeBlackboardCommand::RegisterSubject; Register.Subject.Id = 1; Register.Board.Id = 1; Register.Bundle = CK;
	std::array<FRuntimeBoardWriterBinding, 2> Writers{{{1, EBlackboardWriterBinding::ExternalPeer, F.Ports[0].Source, 0}, {3, EBlackboardWriterBinding::ExternalPeer, F.Ports[0].Source, 0}}}; Register.Writers = Writers;
	FRuntimeBlackboardReply BoardReply; BB_REQUIRE(BoardCall(Register, BoardReply) && BoardReply.Disposition == EBlackboardDisposition::Ready); const auto Agent = BoardReply.Board;
	Register.Kind = ERuntimeBlackboardCommand::BindBoard; Register.Subject = Agent.Subject; Register.Board.Id = 2; Register.BoardKind = Blackboard::EBlackboardKind::Squad;
	Writers[0].Writer = 2; Register.Writers = std::span{Writers}.first(1); BB_REQUIRE(BoardCall(Register, BoardReply) && BoardReply.Disposition == EBlackboardDisposition::Ready); const auto Squad = BoardReply.Board;
	FRuntimeActionCommand Bind; Bind.Kind = ERuntimeActionCommand::BindMachine; Bind.Subject = Agent.Subject; Bind.Machine = {Agent.Subject, 1, 0}; Bind.Program = PK; Bind.AgentBoard = Agent; Bind.SquadBoard = Squad;
	FRuntimeActionReply Reply; BB_REQUIRE(F.Call(0, Bind, Reply) && Reply.Disposition == EActionDisposition::Ready); const auto Machine = Reply.Machine.Key;
	RuntimeSupport::FScopedFloatingPointEnvironment CallerRestore; BB_REQUIRE(CallerRestore.GetStatus() == RuntimeSupport::EFloatingPointEnvironmentStatus::Ready);
#if defined(_M_X64) || defined(__x86_64__)
	BB_REQUIRE(std::fesetround(FE_DOWNWARD) == 0); _mm_setcsr(_mm_getcsr() | 0x8040); const auto CallerControls = _mm_getcsr();
#endif
	FRuntimeActionCommand Start; Start.Kind = ERuntimeActionCommand::StartMachine; Start.Machine = Machine;
	BB_REQUIRE(F.Call(0, Start, Reply) && Reply.Disposition == EActionDisposition::Ready);
	FRuntimeActionCommand Read; Read.Kind = ERuntimeActionCommand::ReadMachine; Read.Machine = Machine; BB_REQUIRE(F.Call(0, Read, Reply) && Reply.Disposition == EActionDisposition::Ready);
	std::array<std::byte, 4096> BoardBytes{}, ActionBytes{}; FStagePublication BoardPublication, ActionPublication;
	BB_REQUIRE(F.Runtime.CopyStagePublication(F.Owner, BlackboardStageId, BoardBytes, BoardPublication) == ERuntimeStatus::Ready
		&& F.Runtime.CopyStagePublication(F.Owner, ActionsStageId, ActionBytes, ActionPublication) == ERuntimeStatus::Ready && BoardPublication.Tick == ActionPublication.Tick);
	std::array<FRuntimeBlackboardBoard, 4> Boards; std::array<FRuntimeBoardFieldValue, 8> Values; std::array<FRuntimeBlackboardEvaluation, 4> Evaluations;
	FRuntimeBlackboardFrame BoardFrame; BB_REQUIRE(DecodeBlackboardFrame(std::span{BoardBytes}.first(BoardPublication.ByteCount), {Boards, Values, Evaluations}, BoardFrame) == ERuntimeStatus::Ready);
	std::array<FRuntimeMachineObservation, 4> Machines; std::array<FRuntimeReservationObservation, 1> Reservations; FRuntimeActionsFrame Frame;
	BB_REQUIRE(DecodeActionsFrame(std::span{ActionBytes}.first(ActionPublication.ByteCount), {Machines, Reservations}, Frame) == ERuntimeStatus::Ready && Frame.Machines.size() == 1
		&& Frame.Machines[0].bRunning && Frame.Machines[0].ActiveLeaf == 2 && Frame.Machines[0].Transition == 1 && Frame.Machines[0].GuardEpoch == BoardFrame.Epoch && !Frame.Counters.GuardErrors);
#if defined(_M_X64) || defined(__x86_64__)
	BB_REQUIRE(_mm_getcsr() == CallerControls && std::fegetround() == FE_DOWNWARD);
#endif
	BB_REQUIRE(CallerRestore.Restore() == RuntimeSupport::EFloatingPointEnvironmentStatus::Ready);
	return true;
}
bool ActionsIntegrationWideOwners()
{
	FActionsIntegrationFixture F; const std::array<Reservations::FReservationResourceDefinition, 1> Definitions{{{{1, 42}, 2}}};
	BB_REQUIRE(FRuntimeReservationResources::Prepare(Definitions, {}, F.Config.Actions.Resources) == ERuntimeReservationResourceStatus::Ready && F.Prepare());
	FRuntimeActionCommand Register; Register.Kind = ERuntimeActionCommand::RegisterSubject; Register.Subject.Id = 1; FRuntimeActionReply A, B;
	BB_REQUIRE(F.Call(0, Register, A) && A.Disposition == EActionDisposition::Ready); const auto SubjectA = A.Subject;
	FRuntimeAgentTestAccess::Get(F.Runtime).NextAgentOrdinal = (std::uint64_t{1} << 32) + 1;
	BB_REQUIRE(F.Call(1, Register, B) && B.Disposition == EActionDisposition::Ready && B.Subject.Incarnation == (std::uint64_t{1} << 32) + SubjectA.Incarnation);
	const auto SubjectB = B.Subject; FRuntimeActionCommand Claim; Claim.Kind = ERuntimeActionCommand::Claim; Claim.Subject = SubjectA; Claim.Resource = {1, 42}; Claim.LeaseTicks = 20;
	BB_REQUIRE(F.Ports[0].Send(Claim)); Claim.Subject = SubjectB;
	BB_REQUIRE(F.Ports[1].Send(Claim) && F.Step() && F.Ports[0].Receive(A) && F.Ports[1].Receive(B)
		&& A.Disposition == EActionDisposition::Ready && B.Disposition == EActionDisposition::Ready && A.Lease != B.Lease);
	FRuntimeActionCommand Release; Release.Kind = ERuntimeActionCommand::Release; Release.Subject = SubjectA; Release.Lease = A.Lease;
	BB_REQUIRE(F.Call(0, Release, A) && A.Disposition == EActionDisposition::Ready);
	FRuntimeActionCommand Read; Read.Kind = ERuntimeActionCommand::ReadReservations; Read.Resource = {1, 42};
	BB_REQUIRE(F.Call(1, Read, B) && B.Disposition == EActionDisposition::Ready && B.Reservations.size() == 2
		&& std::count_if(B.Reservations.begin(), B.Reservations.end(), [&](const auto& Row) { return Row.Lease.Subject == SubjectB; }) == 1
		&& std::count_if(B.Reservations.begin(), B.Reservations.end(), [](const auto& Row) { return Row.State == Reservations::EReservationSlotState::Free; }) == 1);
	return true;
}
bool ActionsIntegrationClaims()
{
	FActionsIntegrationFixture F; BB_REQUIRE(F.Prepare()); FRuntimeActionReply A, B;
	FRuntimeActionCommand Register; Register.Kind = ERuntimeActionCommand::RegisterSubject; Register.Subject.Id = 1;
	BB_REQUIRE(F.Ports[0].Send(Register) && F.Ports[1].Send(Register) && F.Step() && F.Ports[0].Receive(A) && F.Ports[1].Receive(B)
		&& A.Disposition == EActionDisposition::Ready && B.Disposition == EActionDisposition::Ready);
	const auto SubjectA = A.Subject, SubjectB = B.Subject;
	FRuntimeActionCommand ClaimA; ClaimA.Kind = ERuntimeActionCommand::Claim; ClaimA.Subject = SubjectA; ClaimA.Resource = {1, 42}; ClaimA.LeaseTicks = 5;
	auto ClaimB = ClaimA; ClaimB.Subject = SubjectB; ClaimB.Priority = 100;
	BB_REQUIRE(F.Ports[0].Send(ClaimA) && F.Ports[1].Send(ClaimB) && F.Step() && F.Ports[0].Receive(A) && F.Ports[1].Receive(B)
		&& A.Disposition == EActionDisposition::Ready && B.Disposition == EActionDisposition::Capacity);
	const auto LeaseA = A.Lease;
	BB_REQUIRE(F.Call(0, ClaimA, A) && A.Disposition == EActionDisposition::AlreadyOwned && A.Lease == LeaseA);
	FRuntimeActionCommand Remove; Remove.Kind = ERuntimeActionCommand::RemoveSubject; Remove.Subject = SubjectA;
	BB_REQUIRE(F.Ports[0].Send(Remove) && F.Ports[1].Send(ClaimB) && F.Step() && F.Ports[0].Receive(A) && F.Ports[1].Receive(B)
		&& A.Disposition == EActionDisposition::Ready && B.Disposition == EActionDisposition::Ready && B.Lease.Subject == SubjectB);
	FRuntimeActionCommand Foreign; Foreign.Kind = ERuntimeActionCommand::Release; Foreign.Lease = B.Lease; Foreign.Subject = SubjectB;
	BB_REQUIRE(F.Call(0, Foreign, A) && A.Disposition == EActionDisposition::Forbidden);
	FRuntimeActionCommand Read; Read.Kind = ERuntimeActionCommand::ReadReservations; Read.Resource = {1, 42};
	BB_REQUIRE(F.Call(1, Read, B) && B.Disposition == EActionDisposition::Ready && B.Reservations.size() == 1 && B.Reservations[0].Lease.Subject == SubjectB);
	const auto LeaseB = B.Reservations[0].Lease;
	FRuntimeActionCommand Release; Release.Kind = ERuntimeActionCommand::Release; Release.Subject = SubjectB; Release.Lease = LeaseB;
	BB_REQUIRE(F.Call(1, Release, B) && B.Disposition == EActionDisposition::Ready);
	BB_REQUIRE(F.Call(0, Register, A) && A.Disposition == EActionDisposition::Ready && A.Subject.Incarnation != SubjectA.Incarnation);
	ClaimA.Subject = A.Subject; BB_REQUIRE(F.Call(0, ClaimA, A) && A.Disposition == EActionDisposition::Ready);
	F.Ports[0].Producer.RequestClose(); BB_REQUIRE(F.Ports[1].Send(ClaimB));
	FRuntimeAdvanceResult Bulk; BB_REQUIRE(F.Runtime.StepTicks(F.Owner, 2, Bulk) == ERuntimeStatus::Ready && Bulk.FirstFailure == ERuntimeStatus::Ready
		&& F.Ports[1].Receive(B) && B.Disposition == EActionDisposition::Ready && B.Tick == 10);
	BB_REQUIRE(F.Runtime.Stop() == ERuntimeStatus::Ready); FRuntimeOwner Unchanged = F.Owner;
	BB_REQUIRE(F.Runtime.Start(Unchanged) == ERuntimeStatus::InvalidTransition && Unchanged == F.Owner);
	return ActionsIntegrationWideOwners();
}
}
namespace Nexus::AIRuntime::Tests { bool ActionsIntegrationParity(); bool ActionsIntegrationReplay(); }
int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests; if (Argc != 2) { return 2; } const FActionsIntegrationWatchdog Watchdog(Argv[1]); const std::string_view Case = Argv[1];
	if (Case == "config") { return ActionsIntegrationConfiguration() ? 0 : 1; }
	if (Case == "claims") { return ActionsIntegrationClaims() ? 0 : 1; }
	if (Case == "guards") { return ActionsIntegrationGuards() ? 0 : 1; }
	if (Case == "parity") { return ActionsIntegrationParity() ? 0 : 1; }
	if (Case == "replay") { return ActionsIntegrationReplay() ? 0 : 1; }
	return 2;
}
