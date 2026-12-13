#include "RuntimeBlackboardState.h"
#include "RuntimeBlackboardData.h"

namespace Nexus::AIRuntime
{
namespace RuntimeBlackboardGuardAccess
{
EBlackboardDisposition Validate(const FRuntimeBlackboardData* Data, FAgentSourceKey Source, FRuntimeBoardKey Agent, FRuntimeBoardKey Squad,
	const ConditionVM::FConditionBundleLease& Bundle, std::uint64_t ProgramId, std::uint64_t RequiredTick,
	std::uint64_t ExpectedEpoch) noexcept
{
	if (!Data || Data->bClosed) { return EBlackboardDisposition::Closed; }
	if (!Source.Id || !Source.Generation || !Source.Connection) { return EBlackboardDisposition::Forbidden; }
	if ((Agent != FRuntimeBoardKey{} && Agent.Subject.Source != Source)
		|| (Squad != FRuntimeBoardKey{} && Squad.Subject.Source != Source)) { return EBlackboardDisposition::Forbidden; }
	if (!Bundle) { return EBlackboardDisposition::UnknownBundle; }
	ConditionVM::FConditionBundleLease Canonical;
	if (Data->Catalog->Find(Bundle->GetKey(), Data->VisiblePrefix, Canonical) != EConditionBundlePublicationStatus::Ready)
	{ return EBlackboardDisposition::UnknownBundle; }
	if (Canonical.get() != Bundle.get()) { return EBlackboardDisposition::InvalidBinding; }
	const auto* Program = Bundle->FindProgram(ProgramId);
	if (!Program) { return EBlackboardDisposition::UnknownProgram; }
	if (Program->GetResultKind() != ConditionVM::EConditionResultKind::Bool) { return EBlackboardDisposition::InvalidBinding; }
	if (!RequiredTick || Data->bCollecting || Data->Tick != RequiredTick || !Data->Epoch
		|| (ExpectedEpoch && ExpectedEpoch != Data->Epoch)) { return EBlackboardDisposition::StaleRevision; }
	const auto AgentIndex = Data->Find(Agent), SquadIndex = Data->Find(Squad);
	const auto Layouts = Program->GetLayoutBindings();
	if ((Agent != FRuntimeBoardKey{} && AgentIndex == UINT32_MAX) || (Squad != FRuntimeBoardKey{} && SquadIndex == UINT32_MAX))
	{ return EBlackboardDisposition::StaleBoard; }
	if ((Layouts.Agent && AgentIndex == UINT32_MAX) || (Layouts.Squad && SquadIndex == UINT32_MAX))
	{ return EBlackboardDisposition::InvalidBinding; }
	if (AgentIndex != UINT32_MAX)
	{
		const auto& Board = Data->Boards[AgentIndex];
		if (Board.Kind != Blackboard::EBlackboardKind::Agent || Board.Bundle.get() != Bundle.get()
			|| (Layouts.Agent && Layouts.Agent != &Data->Layout(Board))) { return EBlackboardDisposition::InvalidBinding; }
		if (Board.Revision.CommitTick != RequiredTick || Board.Revision.Epoch != Data->Epoch) { return EBlackboardDisposition::StaleRevision; }
	}
	if (SquadIndex != UINT32_MAX)
	{
		const auto& Board = Data->Boards[SquadIndex];
		if (Board.Kind != Blackboard::EBlackboardKind::Squad || Board.Bundle.get() != Bundle.get()
			|| (Layouts.Squad && Layouts.Squad != &Data->Layout(Board))) { return EBlackboardDisposition::InvalidBinding; }
		if (Board.Revision.CommitTick != RequiredTick || Board.Revision.Epoch != Data->Epoch) { return EBlackboardDisposition::StaleRevision; }
	}
	return EBlackboardDisposition::Ready;
}
}
EBlackboardDisposition FRuntimeBlackboardState::ValidateTrustedGuardContext(FAgentSourceKey Source, FRuntimeBoardKey Agent, FRuntimeBoardKey Squad,
	const ConditionVM::FConditionBundleLease& Bundle, std::uint64_t Program, std::uint64_t RequiredTick,
	std::uint64_t ExpectedEpoch, std::uint64_t& OutEpoch) const noexcept
{
	const auto Status = RuntimeBlackboardGuardAccess::Validate(Data.get(), Source, Agent, Squad, Bundle, Program, RequiredTick, ExpectedEpoch);
	if (Status == EBlackboardDisposition::Ready) { OutEpoch = Data->Epoch; }
	return Status;
}
EBlackboardDisposition FRuntimeBlackboardState::EvaluateTrustedGuard(FAgentSourceKey Source, FRuntimeBoardKey Agent, FRuntimeBoardKey Squad,
	const ConditionVM::FConditionBundleLease& Bundle, std::uint64_t Program, std::uint32_t ConditionEvents,
	std::uint64_t RequiredTick, std::uint64_t ExpectedEpoch, FRuntimeBlackboardEvaluation& Out) const noexcept
{
	const auto Status = RuntimeBlackboardGuardAccess::Validate(Data.get(), Source, Agent, Squad, Bundle, Program, RequiredTick, ExpectedEpoch);
	if (Status != EBlackboardDisposition::Ready) { return Status; }
	ConditionVM::FConditionContext Context; Context.PendingEvents = ConditionEvents;
	const auto AgentIndex = Data->Find(Agent), SquadIndex = Data->Find(Squad);
	if (AgentIndex != UINT32_MAX) { Context.Agent = Data->Boards[AgentIndex].Boards[Data->Boards[AgentIndex].Active].GetView(); }
	if (SquadIndex != UINT32_MAX) { Context.Squad = Data->Boards[SquadIndex].Boards[Data->Boards[SquadIndex].Active].GetView(); }
	FRuntimeBlackboardEvaluation Result; Result.Agent = Agent; Result.Squad = Squad; Result.Program = Program; Result.Epoch = Data->Epoch;
	bool Value = false; Result.Diagnostic = Bundle->FindProgram(Program)->Evaluate(Context, Value);
	Result.Disposition = Result.Diagnostic.Error == ConditionVM::EConditionEvalError::None ? EBlackboardDisposition::Ready : EBlackboardDisposition::EvaluationFailed;
	Result.ResultBits = Value ? 1 : 0; Out = Result;
	return Result.Disposition;
}
}
