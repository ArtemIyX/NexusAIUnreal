#include "RuntimeBlackboardData.h"
#include "AIRuntime/RuntimeBlackboardProtocol.h"
#include "RuntimePerceptionConditions.h"
#include "ConditionVM/Data/Structs/ConditionContext.h"
#include <bit>
#include <cstring>
namespace Nexus::AIRuntime
{
namespace RuntimeBlackboardExecution
{
bool IsRead(ERuntimeBlackboardCommand Kind) noexcept
{
	return Kind == ERuntimeBlackboardCommand::ReadBoard || Kind == ERuntimeBlackboardCommand::Evaluate ||
		   Kind == ERuntimeBlackboardCommand::ReadCounters;
}
FAgentSourceKey Source(FRuntimeRequestKey Key) noexcept
{
	return {Key.Source, Key.Generation, Key.Connection};
}
bool Present(std::span<const FRuntimeRequestView> Requests, FRuntimeRequestKey Key) noexcept
{
	for (const auto& R : Requests)
	{
		if (R.Key == Key)
		{
			return true;
		}
	}
	return false;
}
EBlackboardDisposition ValidateEvaluation(FRuntimeBlackboardData& D, FAgentSourceKey Source, const FRuntimeBlackboardCommand& C,
										  ConditionVM::FConditionBundleLease& Out,
										  const ConditionVM::FConditionProgram*& OutProgram) noexcept
{
	const auto A = D.Find(C.Board), B = D.Find(C.Squad);
	if ((C.Board != FRuntimeBoardKey{} && C.Board.Subject.Source != Source) ||
		(C.Squad != FRuntimeBoardKey{} && C.Squad.Subject.Source != Source))
	{
		return EBlackboardDisposition::Forbidden;
	}
	if ((C.Board != FRuntimeBoardKey{} && A == UINT32_MAX) || (C.Squad != FRuntimeBoardKey{} && B == UINT32_MAX))
	{
		return EBlackboardDisposition::StaleBoard;
	}
	ConditionVM::FConditionBundleLease Bundle;
	if (A != UINT32_MAX)
	{
		Bundle = D.Boards[A].Bundle;
	}
	else if (B != UINT32_MAX)
	{
		Bundle = D.Boards[B].Bundle;
	}
	else if (D.Catalog->Find(C.Bundle, D.VisiblePrefix, Bundle) != EConditionBundlePublicationStatus::Ready)
	{
		return EBlackboardDisposition::UnknownBundle;
	}
	if ((A != UINT32_MAX && D.Boards[A].Kind != Blackboard::EBlackboardKind::Agent) ||
		(B != UINT32_MAX && (D.Boards[B].Kind != Blackboard::EBlackboardKind::Squad || D.Boards[B].Bundle.get() != Bundle.get())))
	{
		return EBlackboardDisposition::InvalidBinding;
	}
	if (C.Bundle != ConditionVM::FConditionBundleKey{} && C.Bundle != Bundle->GetKey())
	{
		return EBlackboardDisposition::InvalidBinding;
	}
	const auto* Program = Bundle->FindProgram(C.Program);
	if (!Program)
	{
		return EBlackboardDisposition::UnknownProgram;
	}
	const auto Layouts = Program->GetLayoutBindings();
	if ((Layouts.Agent && (A == UINT32_MAX || Layouts.Agent != &D.Layout(D.Boards[A]))) ||
		(Layouts.Squad && (B == UINT32_MAX || Layouts.Squad != &D.Layout(D.Boards[B]))))
	{
		return EBlackboardDisposition::InvalidBinding;
	}
	if (Program->GetInstructionCount() > D.Config.InstructionsPerTick)
	{
		return EBlackboardDisposition::BudgetTooSmall;
	}
	if (C.ExpectedEpoch && C.ExpectedEpoch != D.Epoch)
	{
		return EBlackboardDisposition::StaleRevision;
	}
	Out = std::move(Bundle);
	OutProgram = Program;
	return EBlackboardDisposition::Ready;
}
} // namespace RuntimeBlackboardExecution
ERuntimeStatus FRuntimeBlackboardData::Reply(FStageContext& Context, FRuntimeRequestKey Key, const FRuntimeBlackboardReply& Value) noexcept
{
	std::size_t Written = 0;
	const auto Status = EncodeBlackboardReply(Value, ReplyBytes, Written);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	return Context.CompleteRequest(Key, BlackboardReplySchema, std::span{ReplyBytes}.first(Written));
}
void FRuntimeBlackboardData::Gather() noexcept
{
	BoardCount = 0;
	ValueCount = 0;
	for (const auto& B : Boards)
	{
		if (!B.bUsed)
		{
			continue;
		}
		auto& Row = OutputBoards[BoardCount++];
		Row = {B.Key, B.Kind, B.Revision, ValueCount, static_cast<std::uint32_t>(Layout(B).GetKeys().size())};
		std::size_t Count = 0;
		FRuntimeBoardRevision Revision;
		static_cast<void>(Read(B.Key, std::span{OutputValues}.subspan(ValueCount), Revision, Count));
		ValueCount += static_cast<std::uint32_t>(Count);
	}
}
ERuntimeStatus FRuntimeBlackboardState::Execute(FStageContext& Context) noexcept
{
	if (!Data)
	{
		return ERuntimeStatus::NotPrepared;
	}
	auto& D = *Data;
	if (D.bClosed)
	{
		return ERuntimeStatus::InvalidTransition;
	}
	const auto Requests = Context.Requests();
	if (D.Bindings)
	{
		for (const auto& Template : D.Bindings->GetTemplates())
		{
			if (Template.Kind != ERuntimeBlackboardBindingKind::BeliefsProjection)
			{
				continue;
			}
			for (const auto& Board : D.Boards)
			{
				if (!Board.bUsed || Board.Revision.Revision != UINT64_MAX || Board.Key.Subject.Source != Template.Source ||
					Board.Key.Subject.Id != Template.AgentId || Board.Key.Id != Template.BoardId || Board.Kind != Template.BoardKind ||
					Board.Bundle->GetKey() != Template.Bundle)
				{
					continue;
				}
				bool WillRemove = false;
				for (const auto& Request : Requests)
				{
					if (Request.Schema != BlackboardCommandSchema || Request.bHasSnapshot || Request.ReplyCapacity < BlackboardReplyBytes)
					{
						continue;
					}
					FRuntimeBlackboardCommand C;
					if (DecodeBlackboardCommand(Request.Payload, {D.DecodeWriters, D.DecodeWrites}, C) != ERuntimeStatus::Ready ||
						(C.Kind != ERuntimeBlackboardCommand::RemoveBoard && C.Kind != ERuntimeBlackboardCommand::RemoveSubject))
					{
						continue;
					}
					const auto Source = RuntimeBlackboardExecution::Source(Request.Key);
					auto Subject = C.Subject.Id ? C.Subject : C.Board.Subject;
					if ((Subject.Source != FAgentSourceKey{} && Subject.Source != Source) ||
						(C.Board.Subject.Source != FAgentSourceKey{} && C.Board.Subject.Source != Source) ||
						(C.Squad.Subject.Source != FAgentSourceKey{} && C.Squad.Subject.Source != Source))
					{
						continue;
					}
					Subject.Source = Source;
					if (Subject != Board.Key.Subject || ValidateSubject(Context, Subject) != ERuntimeStatus::Ready)
					{
						continue;
					}
					if (C.Kind == ERuntimeBlackboardCommand::RemoveSubject || C.Board == Board.Key)
					{
						WillRemove = true;
						break;
					}
				}
				if (!WillRemove)
				{
					return ERuntimeStatus::CounterOverflow;
				}
			}
		}
	}
	if (D.Epoch == UINT64_MAX || Context.Tick() < D.Tick || D.Counters.AcceptedWrites > UINT64_MAX - D.Config.WritesPerTick ||
		D.Counters.Evaluations > UINT64_MAX - D.Config.EvaluationsPerTick ||
		D.Counters.EvaluationFailures > UINT64_MAX - D.Config.EvaluationsPerTick || D.Counters.Deferred > UINT64_MAX - D.Pending.size() ||
		D.Counters.Rejected > UINT64_MAX - D.DeferredCount)
	{
		return ERuntimeStatus::CounterOverflow;
	}
	D.Tick = Context.Tick();
	D.bPristine = false;
	D.bCollecting = true;
	D.UsedWrites = 0;
	D.EvaluationCount = 0;
	for (auto& S : D.Sources)
	{
		S.Writes = 0;
		S.Evaluations = 0;
		S.NextWrites = 0;
	}
	for (std::uint32_t I = 0; I < D.Boards.size(); ++I)
	{
		auto& B = D.Boards[I];
		if (!B.bUsed)
		{
			continue;
		}
		B.bDirty = false;
		std::memcpy(D.Bytes(I, 1 - B.Active).data(), D.Bytes(I, B.Active).data(), D.Layout(B).GetStride());
	}
	for (std::uint32_t I = 0; I < D.DeferredCount; ++I)
	{
		const auto& W = D.DeferredWrites[I];
		const auto Status = D.Write(W.Source, 0, W.Board, W.Bundle, std::span{&W.Field, 1});
		if (Status != EBlackboardDisposition::Ready)
		{
			++D.Counters.Rejected;
		}
	}
	D.DeferredCount = 0;
	for (const auto& Request : Requests)
	{
		if (Request.ReplyCapacity < BlackboardReplyBytes)
		{
			const auto Status =
				Context.CompleteRequest(Request.Key, BlackboardReplySchema, {}, {}, AITransport::ERequestOutcome::HandlerFailed);
			if (Status != ERuntimeStatus::Ready)
			{
				D.bCollecting = false;
				return Status;
			}
			continue;
		}
		FRuntimeBlackboardCommand C;
		const auto Decode = Request.Schema == BlackboardCommandSchema && !Request.bHasSnapshot
								? DecodeBlackboardCommand(Request.Payload, {D.DecodeWriters, D.DecodeWrites}, C)
								: ERuntimeStatus::InvalidConfiguration;
		if (Decode != ERuntimeStatus::Ready)
		{
			FRuntimeBlackboardReply R;
			R.Tick = D.Tick;
			R.Disposition = EBlackboardDisposition::InvalidValue;
			const auto Status = D.Reply(Context, Request.Key, R);
			if (Status != ERuntimeStatus::Ready)
			{
				D.bCollecting = false;
				return Status;
			}
			continue;
		}
		if (RuntimeBlackboardExecution::IsRead(C.Kind))
		{
			continue;
		}
		const auto R = D.Command(Context, RuntimeBlackboardExecution::Source(Request.Key), C);
		const auto Status = D.Reply(Context, Request.Key, R);
		if (Status != ERuntimeStatus::Ready)
		{
			D.bCollecting = false;
			return Status;
		}
	}
	const auto ProjectionStatus = ApplyRuntimeBlackboardProjections(Context, *this, D.Bindings);
	if (ProjectionStatus != ERuntimeStatus::Ready)
	{
		D.bCollecting = false;
		return ProjectionStatus;
	}
	++D.Epoch;
	for (auto& B : D.Boards)
	{
		if (!B.bUsed)
		{
			continue;
		}
		B.Active = 1 - B.Active;
		B.Revision.Epoch = D.Epoch;
		B.Revision.CommitTick = D.Tick;
		B.Revision.Bundle = B.Bundle->GetKey();
		if (B.bDirty)
		{
			++B.Revision.Revision;
		}
	}
	D.bCollecting = false;
	for (std::uint32_t SI = 0; SI < D.Sources.size(); ++SI)
	{
		std::uint32_t I = 0;
		while (I < D.Sources[SI].PendingCount)
		{
			if (!RuntimeBlackboardExecution::Present(Requests,
													 D.Pending[std::size_t(SI) * D.Config.PendingEvaluationsPerSource + I].Request))
			{
				D.ErasePending(SI, I);
			}
			else
			{
				++I;
			}
		}
	}
	for (const auto& Request : Requests)
	{
		if (Request.ReplyCapacity < BlackboardReplyBytes)
		{
			continue;
		}
		FRuntimeBlackboardCommand C;
		if (Request.Schema != BlackboardCommandSchema || Request.bHasSnapshot ||
			DecodeBlackboardCommand(Request.Payload, {D.DecodeWriters, D.DecodeWrites}, C) != ERuntimeStatus::Ready ||
			!RuntimeBlackboardExecution::IsRead(C.Kind))
		{
			continue;
		}
		if (C.Kind != ERuntimeBlackboardCommand::Evaluate)
		{
			continue;
		}
		bool Existing = false;
		for (const auto& P : D.Pending)
		{
			Existing |= P.bUsed && P.Request == Request.Key;
		}
		if (Existing)
		{
			continue;
		}
		FRuntimeBlackboardReply R;
		R.Kind = C.Kind;
		R.Tick = D.Tick;
		ConditionVM::FConditionBundleLease Bundle;
		const ConditionVM::FConditionProgram* Program = nullptr;
		const auto Source = RuntimeBlackboardExecution::Source(Request.Key);
		R.Disposition = RuntimeBlackboardExecution::ValidateEvaluation(D, Source, C, Bundle, Program);
		if (R.Disposition == EBlackboardDisposition::Ready)
		{
			const auto SourceSlot = D.SourceIndex(Source, true);
			if (SourceSlot == UINT32_MAX)
			{
				R.Disposition = EBlackboardDisposition::Capacity;
			}
			else
			{
				const auto First = std::size_t(SourceSlot) * D.Config.PendingEvaluationsPerSource;
				const auto Free = First + D.Sources[SourceSlot].PendingCount;
				if (D.Sources[SourceSlot].PendingCount == D.Config.PendingEvaluationsPerSource)
				{
					R.Disposition = EBlackboardDisposition::Capacity;
				}
				else
				{
					D.Pending[Free] = {Request.Key,
									   C.Board,
									   C.Squad,
									   std::move(Bundle),
									   C.Program,
									   C.ExpectedEpoch,
									   Program->GetInstructionCount(),
									   SourceSlot,
									   C.PendingEvents,
									   true};
					++D.Sources[SourceSlot].PendingCount;
					continue;
				}
			}
		}
		const auto Status = D.Reply(Context, Request.Key, R);
		if (Status != ERuntimeStatus::Ready)
		{
			return Status;
		}
	}
	std::uint32_t Instructions = 0;
	while (D.EvaluationCount < D.Config.EvaluationsPerTick)
	{
		bool Granted = false;
		for (std::uint32_t Scan = 0; Scan < D.Sources.size(); ++Scan)
		{
			const auto SI = (D.NextSource + Scan) % static_cast<std::uint32_t>(D.Sources.size());
			auto& S = D.Sources[SI];
			if (!S.bUsed || S.Evaluations >= D.Config.EvaluationsPerSource)
			{
				continue;
			}
			FRuntimeBlackboardPending* Head = S.PendingCount ? &D.Pending[std::size_t(SI) * D.Config.PendingEvaluationsPerSource] : nullptr;
			if (!Head || Head->Cost > D.Config.InstructionsPerTick - Instructions)
			{
				continue;
			}
			auto& P = *Head;
			Instructions += P.Cost;
			++S.Evaluations;
			D.NextSource = (SI + 1) % static_cast<std::uint32_t>(D.Sources.size());
			auto& E = D.OutputEvaluations[D.EvaluationCount++];
			E = {};
			E.Request = P.Request;
			E.Agent = P.Agent;
			E.Squad = P.Squad;
			E.Program = P.Program;
			E.Epoch = D.Epoch;
			FRuntimeBlackboardCommand C;
			C.Kind = ERuntimeBlackboardCommand::Evaluate;
			C.Board = P.Agent;
			C.Squad = P.Squad;
			C.Bundle = P.Bundle->GetKey();
			C.Program = P.Program;
			C.ExpectedEpoch = P.ExpectedEpoch;
			ConditionVM::FConditionBundleLease Bundle;
			const ConditionVM::FConditionProgram* Program = nullptr;
			E.Disposition = RuntimeBlackboardExecution::ValidateEvaluation(D, S.Key, C, Bundle, Program);
			if (E.Disposition == EBlackboardDisposition::Ready && Bundle.get() != P.Bundle.get())
			{
				E.Disposition = EBlackboardDisposition::InvalidBinding;
			}
			if (E.Disposition == EBlackboardDisposition::Ready)
			{
				ConditionVM::FConditionContext V;
				V.PendingEvents = P.PendingEvents;
				const auto A = D.Find(P.Agent), B = D.Find(P.Squad);
				if (A != UINT32_MAX)
				{
					V.Agent = D.Boards[A].Boards[D.Boards[A].Active].GetView();
				}
				if (B != UINT32_MAX)
				{
					V.Squad = D.Boards[B].Boards[D.Boards[B].Active].GetView();
				}
				E.ResultKind = Program->GetResultKind();
				if (E.ResultKind == ConditionVM::EConditionResultKind::Bool)
				{
					bool Value = false;
					E.Diagnostic = Program->Evaluate(V, Value);
					E.ResultBits = Value ? 1 : 0;
				}
				else
				{
					float Value = 0;
					E.Diagnostic = Program->Evaluate(V, Value);
					E.ResultBits = std::bit_cast<std::uint32_t>(Value);
				}
				if (E.Diagnostic.Error != ConditionVM::EConditionEvalError::None)
				{
					E.Disposition = EBlackboardDisposition::EvaluationFailed;
					++D.Counters.EvaluationFailures;
				}
			}
			++D.Counters.Evaluations;
			FRuntimeBlackboardReply R;
			R.Kind = ERuntimeBlackboardCommand::Evaluate;
			R.Tick = D.Tick;
			R.Disposition = E.Disposition;
			R.Evaluation = E;
			R.Counters = D.Counters;
			const auto Status = D.Reply(Context, P.Request, R);
			if (Status != ERuntimeStatus::Ready)
			{
				return Status;
			}
			D.ErasePending(SI, 0);
			Granted = true;
			break;
		}
		if (!Granted)
		{
			break;
		}
	}
	for (const auto& P : D.Pending)
	{
		if (P.bUsed)
		{
			++D.Counters.Deferred;
		}
	}
	for (const auto& Request : Requests)
	{
		if (Request.ReplyCapacity < BlackboardReplyBytes)
		{
			continue;
		}
		FRuntimeBlackboardCommand C;
		if (Request.Schema != BlackboardCommandSchema || Request.bHasSnapshot ||
			DecodeBlackboardCommand(Request.Payload, {D.DecodeWriters, D.DecodeWrites}, C) != ERuntimeStatus::Ready ||
			(C.Kind != ERuntimeBlackboardCommand::ReadBoard && C.Kind != ERuntimeBlackboardCommand::ReadCounters))
		{
			continue;
		}
		auto R = D.Command(Context, RuntimeBlackboardExecution::Source(Request.Key), C);
		if (C.Kind == ERuntimeBlackboardCommand::ReadBoard && R.Disposition == EBlackboardDisposition::Unsupported &&
			C.Board.Subject.Source == RuntimeBlackboardExecution::Source(Request.Key))
		{
			std::size_t Count = 0;
			R.Disposition = D.Read(C.Board, D.ReplyValues, R.Revision, Count);
			if (R.Disposition == EBlackboardDisposition::Ready)
			{
				R.Values = std::span{D.ReplyValues}.first(Count);
			}
		}
		R.Counters = D.Counters;
		const auto Status = D.Reply(Context, Request.Key, R);
		if (Status != ERuntimeStatus::Ready)
		{
			return Status;
		}
	}
	D.Gather();
	FRuntimeBlackboardFrame Frame{D.Tick,
								  D.Epoch,
								  D.Counters,
								  std::span{D.OutputBoards}.first(D.BoardCount),
								  std::span{D.OutputValues}.first(D.ValueCount),
								  std::span{D.OutputEvaluations}.first(D.EvaluationCount)};
	std::size_t Written = 0;
	const auto Status = EncodeBlackboardFrame(Frame, D.Output, Written);
	return Status == ERuntimeStatus::Ready ? Context.Publish(std::span{D.Output}.first(Written)) : Status;
}
} // namespace Nexus::AIRuntime
