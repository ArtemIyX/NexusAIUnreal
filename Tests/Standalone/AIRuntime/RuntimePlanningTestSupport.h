#pragma once
#include "RuntimeBlackboardTestSupport.h"
#include "AIRuntime/RuntimePlanningProtocol.h"
#include <string_view>
namespace Nexus::AIRuntime::Tests
{
inline FRuntimePlanningProgramLease PlanningTestProgram(std::uint64_t Revision = 1, bool Chain = false, ConditionVM::FConditionBundleLease Bundle = {})
{
	std::array<GOAP::FGoapAction, 2> Actions{}; Actions[0].Id = 71; Actions[0].Effect.SetMask = 1;
	Actions[1].Id = 72; Actions[1].Precondition.RequiredTrue = 1; Actions[1].Effect.SetMask = 2;
	std::array<FRuntimePlanningFactBinding, 2> Bindings{};
	if (Bundle)
	{
		Actions[0].Precondition.RequiredFalse = 1;
		const auto& Layout = Bundle->GetAgentLayout(); const auto* Value = Layout.FindKey("Value"); const auto* Available = Layout.FindKey("Available"); const auto* Unused = Layout.FindKey("Unused");
		if (!Value || !Available || !Unused) { return {}; }
		Bindings[0] = {EPlanningBoardRole::Agent, Value->Id, Available->Id, 0, Layout.GetHash()};
		Bindings[1] = {EPlanningBoardRole::Agent, Unused->Id, PlanningNoValidityField, 1, Layout.GetHash()};
	}
	FRuntimePlanningProgramInput Input; Input.Key = {25, Revision}; Input.AllowedFacts = Chain || Bundle ? 3 : 1;
	Input.GoapActions = std::span{Actions}.first(Chain ? 2 : 1); Input.Conditions = Bundle;
	if (Bundle) { Input.FactBindings = Bindings; }
	FRuntimePlanningProgramLease Out;
	if (FRuntimePlanningProgram::Prepare(Input, {}, Out).Status != EPlanningProgramStatus::Ready) { return {}; } return Out;
}
struct FPlanningTestPort
{
	AITransport::FRequestChannel Channel; AITransport::FRequestProducer Producer; AITransport::FReplyConsumer Replies;
	AITransport::FRequestReply Owned; FAgentSourceKey Source; std::uint64_t Sequence = 0;
	bool Prepare(FRuntimeInstance& R, FRuntimeOwner Owner, std::uint64_t Id)
	{
		AITransport::FRequestLimits Limits; Limits.MaxOutstanding = Limits.RequestQueueSlots = Limits.CancelQueueSlots = 16;
		Limits.MaxRequestBytes = PlanningCommandBytes; Limits.MaxReplyBytes = PlanningReplyBytes; Limits.InputSnapshotClones = 0; Limits.TraceRecords = 0;
		AITransport::FRequestReader Reader; AITransport::FReplyWriter Writer; Source = {Id, 1, 1};
		return Channel.Prepare(Limits, {250, 1, 0}, {250, Id, 1}, {250, 99, 1}) == AITransport::ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == AITransport::ETransportStatus::Success
			&& R.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready;
	}
	bool Send(const FRuntimePlanningCommand& C)
	{
		std::array<std::byte, PlanningCommandBytes> Bytes{}; std::size_t Written = 0; AITransport::FRequestTicket Ticket;
		return EncodePlanningCommand(C, Bytes, Written) == ERuntimeStatus::Ready && Producer.TryRequest({++Sequence, 0, PlanningStageId, PlanningCommandSchema, std::span{Bytes}.first(Written)}, nullptr, Ticket) == AITransport::ETransportStatus::Success;
	}
	bool Receive(FRuntimePlanningReply& R)
	{
		return Replies.TryReceive(Owned) == AITransport::ETransportStatus::Success && Owned.Completion.Outcome == AITransport::ERequestOutcome::Completed && DecodePlanningReply(Owned.GetPayload(), R) == ERuntimeStatus::Ready;
	}
};
struct FPlanningTestFixture
{
	FRuntimeConfig Config; FRuntimeInstance Runtime; FRuntimeOwner Owner; std::array<FPlanningTestPort, 2> Ports; std::array<FAgentLogicalKey, 2> Subjects{};
	ConditionVM::FConditionBundleLease Bundle;
	FPlanningTestFixture()
	{
		Config.MaxAgents = 4; Config.MaxStages = 1; Config.StageBudget = 0; Config.MaxStageOutputBytes = 8192; Config.MaxReservedBytes = 16 * 1024 * 1024;
		Config.Planning.bGoapEnabled = true; Config.Planning.MaxSources = 2; Config.Planning.MaxGoals = Config.Planning.MaxGoalsPerSource = Config.Planning.MaxPendingJobs = 4;
		Config.Planning.MaxPlanSteps = 8; Config.Planning.MaxOutputBytes = 8192; Config.Planning.AttemptsPerTick = Config.Planning.AttemptsPerSource = 1; Config.PlanningPrograms.bEnabled = true;
		Config.Admission.MaxStreams = 2; Config.Admission.MaxPendingPerStream = Config.Admission.IntakePerStream = Config.Admission.StageAdmissionsPerStream = 16;
		Config.Admission.MaxReplyBytes = PlanningReplyBytes; Config.Admission.MaxSnapshotClonesPerRequest = 0;
	}
	bool Prepare()
	{
		BB_REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		BB_REQUIRE(Ports[0].Prepare(Runtime, Owner, 10) && Ports[1].Prepare(Runtime, Owner, 20));
		if (Bundle) { FConditionBundlePublisher P; ConditionVM::FConditionBundleKey Key; BB_REQUIRE(Runtime.AcquireConditionBundlePublisher(Owner, P) == ERuntimeStatus::Ready && P.TryPublish(Bundle, Key) == EConditionBundlePublicationStatus::Ready); } return true;
	}
	bool Publish(FRuntimePlanningProgramLease Program)
	{
		FPlanningProgramPublisher P; FRuntimePlanningProgramKey Key; BB_REQUIRE(Program && Runtime.AcquirePlanningProgramPublisher(Owner, P) == ERuntimeStatus::Ready && P.TryPublish(Program, Key) == EPlanningProgramPublicationStatus::Ready); return true;
	}
	bool Step() { FRuntimeAdvanceResult R; return Runtime.StepTicks(Owner, 1, R) == ERuntimeStatus::Ready && R.FirstFailure == ERuntimeStatus::Ready; }
	bool Call(std::size_t P, const FRuntimePlanningCommand& C, FRuntimePlanningReply& R) { return Ports[P].Send(C) && Step() && Ports[P].Receive(R); }
	bool Goal(std::size_t P, std::uint64_t Id, FRuntimePlanningProgramKey Program, std::uint64_t Required, FRuntimePlanningGoalKey& Out, FRuntimeBoardKey Board = {})
	{
		FRuntimePlanningCommand C; FRuntimePlanningReply R;
		if (!Subjects[P].Incarnation) { C.Kind = ERuntimePlanningCommand::RegisterSubject; C.Subject.Id = 1; BB_REQUIRE(Call(P, C, R) && R.Disposition == EPlanningDisposition::Ready); Subjects[P] = R.Subject; }
		C = {}; C.Kind = ERuntimePlanningCommand::SetGoal; C.Goal.Subject = Subjects[P]; C.Goal.Id = Id; C.Program = Program; C.GoapGoal.RequiredTrue = Required; C.AgentBoard = Board;
		BB_REQUIRE(Call(P, C, R) && R.Disposition == EPlanningDisposition::Ready); Out = R.Goal; return true;
	}
	~FPlanningTestFixture() { static_cast<void>(Runtime.Stop()); }
};
}
