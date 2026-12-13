#pragma once
#include "RuntimeBlackboardTestSupport.h"
#include "RuntimeActionsState.h"
#include "AIRuntime/RuntimeActionsProtocol.h"
#include <string_view>
namespace Nexus::AIRuntime::Tests
{
inline FRuntimeHfsmProgramLease ActionProgram(std::uint64_t Revision = 1, ERuntimeHfsmTask Kind = ERuntimeHfsmTask::ExternalAction)
{
	const std::array<HFSM::FHfsmState, 1> States{{{HFSM::FHfsmLimits::InvalidId, HFSM::FHfsmLimits::InvalidId, 0, 1}}};
	const std::array<HFSM::FHfsmTaskBinding, 1> Bindings{{{0}}};
	const std::array<FRuntimeHfsmTaskInput, 1> Tasks{{{Kind, Kind == ERuntimeHfsmTask::ExternalAction ? 2401u : 0u, Kind == ERuntimeHfsmTask::WaitEvent ? 1u : 0u, {}}}};
	FRuntimeHfsmProgramLease Program;
	if (FRuntimeHfsmProgram::Prepare({{24, Revision}, States, Bindings, {}, Tasks, {}, {}}, {}, Program).Status != ERuntimeHfsmProgramStatus::Ready) { return {}; }
	return Program;
}
struct FActionsTestPort
{
	AITransport::FRequestChannel Channel; AITransport::FRequestProducer Producer; AITransport::FReplyConsumer Replies;
	AITransport::FRequestReply Owned; FAgentSourceKey Source; std::uint64_t Sequence = 0;
	std::array<FRuntimeActionIntention, 8> Intentions{}; std::array<FRuntimeReservationObservation, 8> Reservations{};
	bool Prepare(FRuntimeInstance& R, FRuntimeOwner Owner, std::uint64_t Id)
	{
		AITransport::FRequestLimits Limits; Limits.MaxOutstanding = Limits.RequestQueueSlots = Limits.CancelQueueSlots = 16;
		Limits.MaxRequestBytes = ActionsCommandBytes; Limits.MaxReplyBytes = ActionsReplyBytes; Limits.InputSnapshotClones = 0; Limits.TraceRecords = 0;
		AITransport::FRequestReader Reader; AITransport::FReplyWriter Writer; Source = {Id, 1, 1};
		return Channel.Prepare(Limits, {240, 1, 0}, {240, Id, 1}, {240, 99, 1}) == AITransport::ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == AITransport::ETransportStatus::Success
			&& R.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready;
	}
	bool Send(const FRuntimeActionCommand& C)
	{
		std::array<std::byte, ActionsCommandBytes> Bytes{}; std::size_t Written = 0; AITransport::FRequestTicket Ticket;
		if (EncodeActionsCommand(C, Bytes, Written) != ERuntimeStatus::Ready) { return false; }
		AITransport::FRequestSubmission Input{++Sequence, 0, ActionsStageId, ActionsCommandSchema, std::span{Bytes}.first(Written)};
		return Producer.TryRequest(Input, nullptr, Ticket) == AITransport::ETransportStatus::Success;
	}
	bool Receive(FRuntimeActionReply& Out)
	{
		return Replies.TryReceive(Owned) == AITransport::ETransportStatus::Success && Owned.Completion.Outcome == AITransport::ERequestOutcome::Completed
			&& DecodeActionsReply(Owned.GetPayload(), {Intentions, Reservations}, Out) == ERuntimeStatus::Ready;
	}
};
struct FActionsTestFixture
{
	FRuntimeConfig Config; FRuntimeInstance Runtime; FRuntimeOwner Owner; std::array<FActionsTestPort, 2> Ports; FRuntimeHfsmProgramLease Program = ActionProgram();
	FActionsTestFixture()
	{
		Config.MaxAgents = 8; Config.MaxStages = 1; Config.StageBudget = 0; Config.MaxStageOutputBytes = 4096; Config.MaxReservedBytes = 16 * 1024 * 1024;
		Config.Actions.bHfsmEnabled = true; Config.HfsmPrograms.bEnabled = true;
		auto& C = Config.Actions; C.MaxSources = 2; C.MaxMachines = 4; C.MaxMachinesPerSource = 2; C.MaxBindingsPerMachine = 1;
		C.MaxInvocations = 4; C.MaxInvocationsPerSource = 4; C.BeginJournalPerPeer = 1; C.MaxOutputBytes = 4096; C.MaxReservedBytes = 1024 * 1024;
		Config.Admission.MaxStreams = 2; Config.Admission.MaxPendingPerStream = Config.Admission.IntakePerStream = Config.Admission.StageAdmissionsPerStream = 16;
		Config.Admission.MaxReplyBytes = ActionsReplyBytes; Config.Admission.MaxSnapshotClonesPerRequest = 0;
	}
	bool Prepare()
	{
		BB_REQUIRE(Program && Runtime.Prepare(Config) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		BB_REQUIRE(Ports[0].Prepare(Runtime, Owner, 10) && Ports[1].Prepare(Runtime, Owner, 20));
		FHfsmProgramPublisher Publisher; FRuntimeHfsmProgramKey Key;
		BB_REQUIRE(Runtime.AcquireHfsmProgramPublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publisher.TryPublish(Program, Key) == EHfsmProgramPublicationStatus::Ready); return true;
	}
	bool Step() { FRuntimeAdvanceResult R; return Runtime.StepTicks(Owner, 1, R) == ERuntimeStatus::Ready && R.FirstFailure == ERuntimeStatus::Ready; }
	bool Call(std::size_t Port, FRuntimeActionCommand C, FRuntimeActionReply& Out) { return Ports[Port].Send(C) && Step() && Ports[Port].Receive(Out); }
	bool Bind(std::size_t Port, std::uint64_t Id, FRuntimeMachineKey& Out, FAgentSourceKey Peer = {})
	{
		FRuntimeActionCommand C; C.Kind = ERuntimeActionCommand::RegisterSubject; C.Subject.Id = Id; FRuntimeActionReply R;
		BB_REQUIRE(Call(Port, C, R) && R.Disposition == EActionDisposition::Ready); C = {}; C.Kind = ERuntimeActionCommand::BindMachine; C.Subject = R.Subject;
		C.Program = Program->GetKey(); C.ActionPeer = Peer; BB_REQUIRE(Call(Port, C, R) && R.Disposition == EActionDisposition::Ready); Out = R.Machine.Key; return true;
	}
	~FActionsTestFixture() { static_cast<void>(Runtime.Stop()); }
};
}
