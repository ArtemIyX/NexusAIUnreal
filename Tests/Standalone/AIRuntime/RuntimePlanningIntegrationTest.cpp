#include "AIRuntime/RuntimeExecutionSession.h"
#include "AIRuntime/RuntimePlanningProtocol.h"
#include "Htn/Data/Structs/HtnPrimitive.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <string_view>

namespace Nexus::AIRuntime::Tests
{
#define PLANNING_REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__); return false; } } while (false)
FRuntimeConfig PlanningIntegrationConfig()
{
	FRuntimeConfig Config;
	Config.MaxAgents = 2; Config.MaxStages = 1; Config.StageBudget = 0; Config.MaxStageOutputBytes = PlanningMaxFrameBytes;
	Config.Planning.bGoapEnabled = true; Config.Planning.bHtnEnabled = true; Config.Planning.MaxSources = 1;
	Config.Planning.MaxGoals = 2; Config.Planning.MaxGoalsPerSource = 2; Config.Planning.MaxPendingJobs = 2;
	Config.PlanningPrograms.bEnabled = true;
	Config.Admission.MaxStreams = 1; Config.Admission.MaxPendingPerStream = 8; Config.Admission.IntakePerStream = 8;
	Config.Admission.StageAdmissionsPerStream = 8; Config.Admission.MaxSnapshotClonesPerRequest = 0;
	Config.Admission.TraceRecordsPerStream = 16; Config.Admission.MaxReplayRecords = 16;
	return Config;
}
FRuntimePlanningProgramLease PlanningIntegrationProgram(EPlanningProgramKind Kind, std::uint64_t Revision)
{
	GOAP::FGoapAction Action; Action.Id = 71; Action.Effect.SetMask = 1;
	HTN::FHtnPrimitive Primitive; Primitive.OperatorId = 72;
	FRuntimePlanningProgramInput Input; Input.Key = {25, Revision}; Input.Kind = Kind; Input.AllowedFacts = 1;
	if (Kind == EPlanningProgramKind::Goap) { Input.GoapActions = {&Action, 1}; }
	else { Input.Htn.AllowedFacts = 1; Input.Htn.Primitives = {&Primitive, 1}; }
	FRuntimePlanningProgramLease Out;
	if (FRuntimePlanningProgram::Prepare(Input, {}, Out).Status != EPlanningProgramStatus::Ready) { return {}; }
	return Out;
}
bool PlanningIntegrationConfiguration()
{
	FRuntimeCapacity Empty, Enabled;
	FRuntimeConfig Config;
	PLANNING_REQUIRE(FRuntimeInstance::Measure(Config, Empty) == ERuntimeStatus::Ready && !Empty.PlanningBytes && !Empty.PlanningProgramBytes);
	Config = PlanningIntegrationConfig();
	PLANNING_REQUIRE(FRuntimeInstance::Measure(Config, Enabled) == ERuntimeStatus::Ready && Enabled.PlanningBytes && Enabled.PlanningProgramBytes);
	Config.MaxStageOutputBytes = 1;
	const auto Before = Enabled;
	PLANNING_REQUIRE(FRuntimeInstance::Measure(Config, Enabled) == ERuntimeStatus::InvalidConfiguration && Enabled == Before);
	Config = PlanningIntegrationConfig(); Config.Blackboard.bEnabled = true; Config.ConditionBundles.bEnabled = true; Config.MaxStages = 2;
	const FStageEdge Reverse{PlanningStageId, BlackboardStageId, EStageVisibility::SameTick};
	PLANNING_REQUIRE(FRuntimeInstance::Measure(Config, Enabled, {}, {&Reverse, 1}) != ERuntimeStatus::Ready);
	return true;
}
struct FPlanningIntegrationTrace
{
	FAdmissionTraceRecord Record;
	std::array<std::byte, PlanningCommandBytes> Request{};
	std::array<std::byte, PlanningReplyBytes> Reply{};
	FAdmissionTraceBuffers Buffers() noexcept { return {Request, {}, Reply, {}}; }
	FAdmissionReplayRecord View() const noexcept
	{ return {Record, std::span{Request}.first(Record.RequestBytes), {}, std::span{Reply}.first(Record.ReplyBytes), {}}; }
};
struct FPlanningIntegrationCapture
{
	FPerceptionReplaySetup Setup;
	std::array<FPlanningIntegrationTrace, 16> Trace;
	std::array<FAdmissionReplayRecord, 16> Inputs;
	std::size_t InputCount = 0;
	std::array<FAdmissionControlRecord, 8> Controls;
	std::size_t ControlCount = 0;
	std::array<std::array<std::byte, 8192>, 3> ProgramBytes{};
	std::array<FPerceptionReplayPlanningProgram, 3> Programs;
	std::array<FPlanningProgramVisibility, 5> Visibility{};
	std::size_t VisibilityCount = 0;
	std::array<FRuntimePlanningPlanValue, 2> Plans{};
	std::size_t PlanCount = 0;
	std::array<std::byte, PlanningMaxFrameBytes> Publication{};
	FStagePublication Frame;
	std::uint64_t Tick = 0;
};
struct FPlanningIntegrationPort
{
	AITransport::FRequestChannel Channel;
	AITransport::FRequestProducer Producer;
	AITransport::FReplyConsumer Replies;
	std::uint64_t Sequence = 0;
	bool Prepare(FRuntimeInstance& Runtime, FRuntimeOwner Owner)
	{
		AITransport::FRequestLimits Limits; Limits.MaxOutstanding = 8; Limits.RequestQueueSlots = 8; Limits.CancelQueueSlots = 8;
		Limits.MaxRequestBytes = PlanningCommandBytes; Limits.MaxReplyBytes = PlanningReplyBytes; Limits.InputSnapshotClones = 0; Limits.TraceRecords = 16;
		AITransport::FRequestReader Reader; AITransport::FReplyWriter Writer;
		return Channel.Prepare(Limits, {90, 1, 0}, {90, 10, 1}, {90, 99, 1}) == AITransport::ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == AITransport::ETransportStatus::Success
			&& Runtime.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready;
	}
	bool Call(FRuntimeExecutionSession& Session, const FRuntimePlanningCommand& Command, FRuntimePlanningReply& Out)
	{
		std::array<std::byte, PlanningCommandBytes> Bytes{}; std::size_t Written = 0; AITransport::FRequestTicket Ticket;
		PLANNING_REQUIRE(EncodePlanningCommand(Command, Bytes, Written) == ERuntimeStatus::Ready
			&& Producer.TryRequest({++Sequence, 0, PlanningStageId, PlanningCommandSchema, std::span{Bytes}.first(Written)}, nullptr, Ticket) == AITransport::ETransportStatus::Success);
		for (unsigned Attempt = 0; Attempt < 4; ++Attempt)
		{
			FRuntimeAdvanceResult Advance;
			PLANNING_REQUIRE(Session.StepTicks(1, Advance) == ERuntimeStatus::Ready && Advance.FirstFailure == ERuntimeStatus::Ready);
			AITransport::FRequestReply Reply;
			const auto Status = Replies.TryReceive(Reply);
			if (Status == AITransport::ETransportStatus::Success)
			{
				return Reply.Completion.Outcome == AITransport::ERequestOutcome::Completed
					&& DecodePlanningReply(Reply.GetPayload(), Out) == ERuntimeStatus::Ready;
			}
		}
		return false;
	}
};
bool PlanningIntegrationRecord(FPlanningIntegrationCapture& Capture)
{
	auto Runtime = RuntimeSupport::TryMakeShared<FRuntimeInstance>(); PLANNING_REQUIRE(Runtime);
	const auto Config = PlanningIntegrationConfig(); FRuntimeOwner Owner;
	PLANNING_REQUIRE(Runtime->Prepare(Config) == ERuntimeStatus::Ready && Runtime->Start(Owner) == ERuntimeStatus::Ready
		&& Runtime->BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready);
	FPlanningIntegrationPort Port; PLANNING_REQUIRE(Port.Prepare(*Runtime, Owner));
	FPlanningProgramPublisher Publisher; PLANNING_REQUIRE(Runtime->AcquirePlanningProgramPublisher(Owner, Publisher) == ERuntimeStatus::Ready);
	const auto Goap = PlanningIntegrationProgram(EPlanningProgramKind::Goap, 1), Htn = PlanningIntegrationProgram(EPlanningProgramKind::Htn, 2);
	FRuntimePlanningProgramKey Key; PLANNING_REQUIRE(Goap && Htn && Publisher.TryPublish(Goap, Key) == EPlanningProgramPublicationStatus::Ready
		&& Publisher.TryPublish(Htn, Key) == EPlanningProgramPublicationStatus::Ready);
	PLANNING_REQUIRE(Runtime->Pause(Owner) == ERuntimeStatus::Ready);
	FRuntimeExecutionSession Session;
	PLANNING_REQUIRE(FRuntimeExecutionSession::Claim(Runtime, Owner, Session, true) == ERuntimeStatus::Ready);
	FRuntimePlanningCommand Command; Command.Kind = ERuntimePlanningCommand::RegisterSubject; Command.Subject.Id = 1;
	FRuntimePlanningReply Reply; PLANNING_REQUIRE(Port.Call(Session, Command, Reply) && Reply.Disposition == EPlanningDisposition::Ready);
	const auto Subject = Reply.Subject;
	for (unsigned Kind = 0; Kind < 2; ++Kind)
	{
		Command = {}; Command.Kind = ERuntimePlanningCommand::SetGoal; Command.Goal.Subject = Subject; Command.Goal.Id = Kind + 1;
		Command.Program = Kind == 0 ? Goap->GetKey() : Htn->GetKey(); Command.GoapGoal.RequiredTrue = Kind == 0 ? 1 : 0;
		if (Kind != 0) { Command.HtnRoot.Index = 0; }
		PLANNING_REQUIRE(Port.Call(Session, Command, Reply) && Reply.Disposition == EPlanningDisposition::Ready);
		Command = {}; Command.Kind = ERuntimePlanningCommand::Plan; Command.Goal = Reply.Goal; Command.ValidBits = 1;
		PLANNING_REQUIRE(Port.Call(Session, Command, Reply) && Reply.Disposition == EPlanningDisposition::Found && Reply.Value.StepCount == 1);
	}
	const auto NeverVisible = PlanningIntegrationProgram(EPlanningProgramKind::Goap, 3);
	PLANNING_REQUIRE(NeverVisible && Publisher.TryPublish(NeverVisible, Key) == EPlanningProgramPublicationStatus::Ready);
	FRuntimeObservation Observation; PLANNING_REQUIRE(Session.TryObserve(Observation) == ERuntimeStatus::Ready); Capture.Tick = Observation.Clock.Tick;
	PLANNING_REQUIRE(Session.Stop() == ERuntimeStatus::Ready && Session.ReadPerceptionReplaySetup(Capture.Setup) == ERuntimeStatus::Ready
		&& Capture.Setup.PlanningProgramManifestCount == 3 && Session.CopyPlans(Capture.Plans, Capture.PlanCount) == ERuntimeStatus::Ready && Capture.PlanCount == 2
		&& Session.CopyStagePublication(PlanningStageId, Capture.Publication, Capture.Frame) == ERuntimeStatus::Ready
		&& Session.CopyPlanningProgramVisibility(Capture.Visibility, Capture.VisibilityCount) == ERuntimeStatus::Ready
		&& Capture.VisibilityCount == 1 && Capture.Visibility[0].PublishedPrefix == 2);
	for (std::uint32_t Index = 0; Index < Capture.Programs.size(); ++Index)
	{
		std::size_t Written = 0;
		PLANNING_REQUIRE(Session.CopyPlanningProgramRevision(Index, Capture.ProgramBytes[Index], Capture.Programs[Index].Key, Written) == ERuntimeStatus::Ready);
		Capture.Programs[Index].Bytes = std::span{Capture.ProgramBytes[Index]}.first(Written);
	}
	while (Capture.InputCount < Capture.Trace.size())
	{
		auto& Trace = Capture.Trace[Capture.InputCount]; const auto Status = Session.TryExtractAdmissionTrace(10, Trace.Buffers(), Trace.Record);
		if (Status == ERuntimeStatus::Empty) { break; }
		PLANNING_REQUIRE(Status == ERuntimeStatus::Ready); Capture.Inputs[Capture.InputCount++] = Trace.View();
	}
	while (Capture.ControlCount < Capture.Controls.size())
	{
		const auto Status = Session.TryExtractAdmissionControl(Capture.Controls[Capture.ControlCount]);
		if (Status == ERuntimeStatus::Empty) { break; }
		PLANNING_REQUIRE(Status == ERuntimeStatus::Ready); ++Capture.ControlCount;
	}
	PLANNING_REQUIRE(Capture.InputCount == 5 && Capture.ControlCount != 0);
	return true;
}
bool PlanningIntegrationReplay()
{
	auto Capture = RuntimeSupport::TryMakeUnique<FPlanningIntegrationCapture>(); PLANNING_REQUIRE(Capture && PlanningIntegrationRecord(*Capture));
	auto Runtime = RuntimeSupport::TryMakeShared<FRuntimeInstance>(); PLANNING_REQUIRE(Runtime); FRuntimeOwner Owner;
	PLANNING_REQUIRE(Runtime->Prepare(Capture->Setup.Config) == ERuntimeStatus::Ready && Runtime->Start(Owner) == ERuntimeStatus::Ready);
	PLANNING_REQUIRE(Runtime->PreparePerceptionReplay(Owner, Capture->Setup, std::span{Capture->Inputs}.first(Capture->InputCount),
		std::span{Capture->Controls}.first(Capture->ControlCount), {}, {}, {}, {}, {}, {}, {}, {}, {}, Capture->Programs,
		std::span{Capture->Visibility}.first(Capture->VisibilityCount)) == ERuntimeStatus::Ready);
	PLANNING_REQUIRE(Runtime->Pause(Owner) == ERuntimeStatus::Ready);
	FRuntimeExecutionSession Session; PLANNING_REQUIRE(FRuntimeExecutionSession::Claim(Runtime, Owner, Session, true) == ERuntimeStatus::Ready);
	FRuntimeAdvanceResult Advance; PLANNING_REQUIRE(Session.StepTicks(Capture->Tick, Advance) == ERuntimeStatus::Ready && Advance.FirstFailure == ERuntimeStatus::Ready);
	std::array<FRuntimePlanningPlanValue, 2> Plans; std::size_t Count = 0;
	std::array<std::byte, PlanningMaxFrameBytes> Bytes{}; FStagePublication Publication;
	PLANNING_REQUIRE(Session.CopyPlans(Plans, Count) == ERuntimeStatus::Ready && Count == Capture->PlanCount
		&& std::equal(Plans.begin(), Plans.begin() + Count, Capture->Plans.begin())
		&& Session.CopyStagePublication(PlanningStageId, Bytes, Publication) == ERuntimeStatus::Ready
		&& Publication == Capture->Frame && std::equal(Bytes.begin(), Bytes.begin() + Publication.ByteCount, Capture->Publication.begin()));
	FRuntimeObservation Observation; PLANNING_REQUIRE(Session.TryObserve(Observation) == ERuntimeStatus::Ready
		&& Observation.Lifecycle == ERuntimeLifecycle::Stopped && Observation.Admission.ReplayMismatches == 0);
	return true;
}
}
int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests;
	if (Argc != 2) { return 2; } const std::string_view Case = Argv[1];
	if (Case == "configuration") { return PlanningIntegrationConfiguration() ? 0 : 1; }
	if (Case == "replay") { return PlanningIntegrationReplay() ? 0 : 1; }
	return 2;
}
