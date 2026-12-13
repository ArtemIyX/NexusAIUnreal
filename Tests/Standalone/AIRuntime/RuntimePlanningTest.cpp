#include "RuntimePlanningTestSupport.h"
namespace Nexus::AIRuntime::Tests
{
bool PlanningBudgetTerminal()
{
	FPlanningTestFixture F; F.Config.Planning.GoapNodes = 1; BB_REQUIRE(F.Prepare());
	const auto Chain = PlanningTestProgram(2, true), Simple = PlanningTestProgram(); BB_REQUIRE(F.Publish(Chain) && F.Publish(Simple));
	FRuntimePlanningGoalKey A, B; BB_REQUIRE(F.Goal(0, 1, Chain->GetKey(), 2, A) && F.Goal(1, 1, Simple->GetKey(), 1, B));
	FRuntimePlanningCommand C; C.Kind = ERuntimePlanningCommand::Plan; C.Goal = A; C.ValidBits = 3; BB_REQUIRE(F.Ports[0].Send(C)); C.Goal = B; C.TrueBits = 1; BB_REQUIRE(F.Ports[1].Send(C) && F.Step());
	FRuntimePlanningReply R; BB_REQUIRE(F.Ports[0].Receive(R) && R.Disposition == EPlanningDisposition::BudgetExceeded); const auto OldPlan = R.Value.Key;
	BB_REQUIRE(F.Step() && F.Ports[1].Receive(R) && R.Disposition == EPlanningDisposition::AlreadySatisfied);
	C = {}; C.Kind = ERuntimePlanningCommand::ReadCounters; BB_REQUIRE(F.Call(0, C, R) && R.Counters.Attempts == 2 && R.Counters.BudgetExceeded == 1);
	BB_REQUIRE(F.Step() && F.Step() && F.Call(0, C, R) && R.Counters.Attempts == 2);
	C = {}; C.Kind = ERuntimePlanningCommand::ReplaceGoal; C.Goal = A; C.Program = {25, 999}; C.GoapGoal.RequiredTrue = 1;
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EPlanningDisposition::UnknownProgram);
	C = {}; C.Kind = ERuntimePlanningCommand::ReadPlan; C.Plan = OldPlan; BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EPlanningDisposition::Ready && R.Value.Disposition == EPlanningDisposition::BudgetExceeded);
	return true;
}
bool PlanningPendingCancellation()
{
	FPlanningTestFixture F; BB_REQUIRE(F.Prepare()); const auto Program = PlanningTestProgram(); BB_REQUIRE(F.Publish(Program));
	FRuntimePlanningGoalKey A, B; BB_REQUIRE(F.Goal(0, 1, Program->GetKey(), 1, A) && F.Goal(0, 2, Program->GetKey(), 1, B));
	FRuntimePlanningCommand C; C.Kind = ERuntimePlanningCommand::Plan; C.Goal = A; BB_REQUIRE(F.Ports[0].Send(C)); C.Goal = B; BB_REQUIRE(F.Ports[0].Send(C) && F.Ports[0].Send(C));
	C.Kind = ERuntimePlanningCommand::ReadPlan; BB_REQUIRE(F.Ports[0].Send(C) && F.Step());
	FRuntimePlanningPlanKey Pending; bool Busy = false, Found = false;
	for (unsigned I = 0; I < 3; ++I)
	{
		FRuntimePlanningReply R; BB_REQUIRE(F.Ports[0].Receive(R)); Busy |= R.Disposition == EPlanningDisposition::Busy; Found |= R.Disposition == EPlanningDisposition::Found;
		if (R.Kind == ERuntimePlanningCommand::ReadPlan) { Pending = R.Value.Key; BB_REQUIRE(R.Value.Disposition == EPlanningDisposition::Pending); }
	}
	BB_REQUIRE(Busy && Found && Pending.Generation);
	C = {}; C.Kind = ERuntimePlanningCommand::CancelPlan; C.Plan = Pending; BB_REQUIRE(F.Ports[0].Send(C) && F.Step());
	bool CancelReply = false, PlanReply = false;
	for (unsigned I = 0; I < 2; ++I)
	{
		FRuntimePlanningReply R; BB_REQUIRE(F.Ports[0].Receive(R)); CancelReply |= R.Kind == ERuntimePlanningCommand::CancelPlan && R.Disposition == EPlanningDisposition::Ready;
		PlanReply |= R.Kind == ERuntimePlanningCommand::Plan && R.Disposition == EPlanningDisposition::Cancelled && R.Value.Key == Pending;
	}
	BB_REQUIRE(CancelReply && PlanReply);
	C = {}; C.Kind = ERuntimePlanningCommand::ReadCounters; FRuntimePlanningReply R; BB_REQUIRE(F.Call(0, C, R) && R.Counters.Attempts == 1);
	return true;
}
ConditionVM::FConditionBundleLease PlanningFactBundle()
{
	const std::array<Blackboard::FBlackboardKeyDefinition, 3> Fields{{
		{"Value", Blackboard::EBlackboardValueType::Bool, false, 1}, {"Available", Blackboard::EBlackboardValueType::Bool, true, 1}, {"Unused", Blackboard::EBlackboardValueType::Bool, false, 1}}};
	ConditionVM::FConditionBundleLease Out;
	if (ConditionVM::FConditionBundle::Prepare({{250, 1}, Fields, {}, {}}, {}, Out).Status != ConditionVM::EConditionBundleStatus::Ready) { return {}; } return Out;
}
bool PlanningFactAdmission()
{
	FPlanningTestFixture F; F.Bundle = PlanningFactBundle(); F.Config.Blackboard = BlackboardTestConfig(); F.Config.Blackboard.MaxFields = 3;
	F.Config.ConditionBundles.bEnabled = true; F.Config.MaxStages = 2; F.Config.MaxStageDependencies = 1; BB_REQUIRE(F.Prepare());
	auto BoardCall = [&](const FRuntimeBlackboardCommand& C, FRuntimeBlackboardReply& R)
	{
		std::array<std::byte, BlackboardCommandBytes> Bytes{}; std::size_t Written = 0; AITransport::FRequestTicket Ticket; auto& P = F.Ports[0];
		if (EncodeBlackboardCommand(C, Bytes, Written) != ERuntimeStatus::Ready || P.Producer.TryRequest({++P.Sequence, 0, BlackboardStageId, BlackboardCommandSchema, std::span{Bytes}.first(Written)}, nullptr, Ticket) != AITransport::ETransportStatus::Success || !F.Step() || P.Replies.TryReceive(P.Owned) != AITransport::ETransportStatus::Success) { return false; }
		std::array<FRuntimeBoardFieldValue, 3> Values; return DecodeBlackboardReply(P.Owned.GetPayload(), Values, R) == ERuntimeStatus::Ready;
	};
	FRuntimeBlackboardCommand Register; Register.Kind = ERuntimeBlackboardCommand::RegisterSubject; Register.Subject.Id = 1; Register.Board.Id = 1; Register.Bundle = F.Bundle->GetKey();
	const FRuntimeBoardWriterBinding Writer{1, EBlackboardWriterBinding::ExternalPeer, F.Ports[0].Source, 0}; Register.Writers = {&Writer, 1};
	FRuntimeBlackboardReply BR; BB_REQUIRE(BoardCall(Register, BR) && BR.Disposition == EBlackboardDisposition::Ready); const auto Board = BR.Board; F.Subjects[0] = Board.Subject;
	const auto Program = PlanningTestProgram(1, false, F.Bundle); BB_REQUIRE(F.Publish(Program));
	FRuntimePlanningGoalKey A, B; BB_REQUIRE(F.Goal(0, 1, Program->GetKey(), 1, A, Board) && F.Goal(0, 2, Program->GetKey(), 1, B, Board));
	FRuntimePlanningCommand C; C.Kind = ERuntimePlanningCommand::Plan; C.Goal = A; BB_REQUIRE(F.Ports[0].Send(C)); C.Goal = B; BB_REQUIRE(F.Ports[0].Send(C) && F.Step());
	FRuntimePlanningReply R; BB_REQUIRE(F.Ports[0].Receive(R) && R.Disposition == EPlanningDisposition::Found);
	const auto* ValueField = F.Bundle->GetAgentLayout().FindKey("Value"); const auto* UnusedField = F.Bundle->GetAgentLayout().FindKey("Unused"); const auto* ValidField = F.Bundle->GetAgentLayout().FindKey("Available"); BB_REQUIRE(ValueField && UnusedField && ValidField);
	auto Write = [&](Blackboard::FBlackboardKeyId Field, bool Value)
	{
		FRuntimeBoardFieldValue V{Field, {Blackboard::EBlackboardValueType::Bool, Value ? 1u : 0u}};
		FRuntimeBlackboardCommand W; W.Kind = ERuntimeBlackboardCommand::WriteBatch; W.Board = Board; W.Writes = {&V, 1};
		return BoardCall(W, BR) && BR.Disposition == EBlackboardDisposition::Ready;
	};
	BB_REQUIRE(Write(ValueField->Id, true) && F.Ports[0].Receive(R) && R.Disposition == EPlanningDisposition::AlreadySatisfied && (R.Value.Facts.TrueBits & 1) && R.Value.Facts.CaptureTick == R.Tick);
	const auto Plan = R.Value.Key; const auto Epoch = R.Value.Facts.Epoch;
	BB_REQUIRE(Write(ValueField->Id, true) && Write(UnusedField->Id, true));
	C = {}; C.Kind = ERuntimePlanningCommand::ReadPlan; C.Plan = Plan;
	BB_REQUIRE(F.Call(0, C, R) && R.Value.Disposition == EPlanningDisposition::AlreadySatisfied && R.Value.Facts.Epoch == Epoch);
	BB_REQUIRE(Write(ValidField->Id, false) && F.Call(0, C, R) && R.Value.Disposition == EPlanningDisposition::Invalidated && R.Value.Invalidation == EPlanningInvalidation::SelectedFacts);
	C = {}; C.Kind = ERuntimePlanningCommand::Plan; C.Goal = B; BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EPlanningDisposition::FactsUnavailable);
	C.ExpectedEpoch = Epoch; BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EPlanningDisposition::StaleRevision);
	return true;
}
}
int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests; if (Argc != 2) { return 2; } const std::string_view Case = Argv[1];
	return (Case == "budget" ? PlanningBudgetTerminal() : Case == "pending" ? PlanningPendingCancellation() : Case == "facts" ? PlanningFactAdmission() : false) ? 0 : 1;
}
