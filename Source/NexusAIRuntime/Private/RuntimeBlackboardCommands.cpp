#include "RuntimeBlackboardData.h"
#include "RuntimeBlackboardWire.h"
#include <algorithm>
#include <bit>
#include <cmath>
namespace Nexus::AIRuntime
{
namespace RuntimeBlackboardCommands
{
bool ValidSource(FAgentSourceKey S) noexcept
{
	return S.Id && S.Generation && S.Connection;
}
template <class T>
void Set(const Blackboard::FBlackboardLayout& L, Blackboard::FBlackboardBoard& B, const Blackboard::FBlackboardKeyMetadata& M, T V) noexcept
{
	Blackboard::TBlackboardKey<T> Key;
	static_cast<void>(L.Resolve(M.Name, Key));
	static_cast<void>(B.Write(Key, M.Writer, V));
}
template <class T>
T Get(const Blackboard::FBlackboardLayout& L, Blackboard::FBlackboardView V, const Blackboard::FBlackboardKeyMetadata& M) noexcept
{
	Blackboard::TBlackboardKey<T> Key;
	T Result{};
	static_cast<void>(L.Resolve(M.Name, Key));
	static_cast<void>(V.Read(Key, Result));
	return Result;
}
} // namespace RuntimeBlackboardCommands
EBlackboardDisposition FRuntimeBlackboardData::ValidateWrites(FAgentSourceKey Source, std::uint64_t Producer,
															  const FRuntimeBlackboardSlot& S,
															  std::span<const FRuntimeBoardFieldValue> Values) const noexcept
{
	if (S.Key.Subject.Source != Source)
	{
		return EBlackboardDisposition::Forbidden;
	}
	if (Values.empty() || Values.size() > (Producer ? Config.MaxFields : Config.MaxBatchWrites))
	{
		return EBlackboardDisposition::Capacity;
	}
	if (!S.bDirty && S.Revision.Revision == UINT64_MAX)
	{
		return EBlackboardDisposition::IdentityExhausted;
	}
	for (std::size_t I = 0; I < Values.size(); ++I)
	{
		const auto& V = Values[I];
		const auto* M = Layout(S).GetKey(V.Field);
		if (!M)
		{
			return EBlackboardDisposition::InvalidBinding;
		}
		if (M->Type != V.Value.Type)
		{
			return EBlackboardDisposition::TypeMismatch;
		}
		if ((V.Value.Type == Blackboard::EBlackboardValueType::Bool && V.Value.Bits > 1) ||
			(V.Value.Type == Blackboard::EBlackboardValueType::Float32 && !std::isfinite(std::bit_cast<float>(V.Value.Bits))))
		{
			return EBlackboardDisposition::InvalidValue;
		}
		const FRuntimeBoardWriterBinding* Binding = nullptr;
		for (std::size_t J = 0; J < S.WriterCount; ++J)
		{
			if (S.Writers[J].Writer == M->Writer)
			{
				Binding = &S.Writers[J];
				break;
			}
		}
		if (!Binding || (Producer ? Binding->Kind != EBlackboardWriterBinding::RuntimeProjection || Binding->Producer != Producer
								  : Binding->Kind != EBlackboardWriterBinding::ExternalPeer || Binding->Peer != Source))
		{
			return EBlackboardDisposition::WriterMismatch;
		}
		for (std::size_t J = 0; J < I; ++J)
		{
			if (Values[J].Field == V.Field)
			{
				return EBlackboardDisposition::DuplicateField;
			}
		}
	}
	return EBlackboardDisposition::Ready;
}
EBlackboardDisposition FRuntimeBlackboardData::Write(FAgentSourceKey Source, std::uint64_t Producer, FRuntimeBoardKey Key,
													 ConditionVM::FConditionBundleKey BundleKey,
													 std::span<const FRuntimeBoardFieldValue> Values) noexcept
{
	const auto Index = Find(Key);
	if (Index == UINT32_MAX)
	{
		return EBlackboardDisposition::StaleBoard;
	}
	auto& S = Boards[Index];
	if (S.Bundle->GetKey() != BundleKey)
	{
		return EBlackboardDisposition::StaleRevision;
	}
	const auto Valid = ValidateWrites(Source, Producer, S, Values);
	if (Valid != EBlackboardDisposition::Ready)
	{
		return Valid;
	}
	const auto OwnerIndex = SourceIndex(Source, false);
	if (OwnerIndex == UINT32_MAX)
	{
		return EBlackboardDisposition::StaleBoard;
	}
	auto& OwnerSource = Sources[OwnerIndex];
	const auto GlobalLimit = Producer ? Config.WritesPerTick : Config.WritesPerTick - ReservedProjectionRows;
	const auto SourceLimit = Producer ? Config.WritesPerSource : Config.WritesPerSource - OwnerSource.ProjectionRows;
	if (UsedWrites > GlobalLimit || Values.size() > GlobalLimit - UsedWrites || OwnerSource.Writes > SourceLimit ||
		Values.size() > SourceLimit - OwnerSource.Writes)
	{
		return EBlackboardDisposition::Capacity;
	}
	for (const auto& V : Values)
	{
		const auto& M = *Layout(S).GetKey(V.Field);
		auto& Board = S.Boards[1 - S.Active];
		switch (V.Value.Type)
		{
		case Blackboard::EBlackboardValueType::Bool:
			RuntimeBlackboardCommands::Set(Layout(S), Board, M, V.Value.Bits != 0);
			break;
		case Blackboard::EBlackboardValueType::Int32:
			RuntimeBlackboardCommands::Set(Layout(S), Board, M, std::bit_cast<std::int32_t>(V.Value.Bits));
			break;
		case Blackboard::EBlackboardValueType::Float32:
			RuntimeBlackboardCommands::Set(Layout(S), Board, M, std::bit_cast<float>(V.Value.Bits));
			break;
		}
	}
	S.bDirty = true;
	UsedWrites += static_cast<std::uint32_t>(Values.size());
	OwnerSource.Writes += static_cast<std::uint32_t>(Values.size());
	Counters.AcceptedWrites += Values.size();
	return EBlackboardDisposition::Ready;
}
EBlackboardDisposition FRuntimeBlackboardData::Read(FRuntimeBoardKey Key, std::span<FRuntimeBoardFieldValue> Values,
													FRuntimeBoardRevision& OutRevision, std::size_t& OutCount) const noexcept
{
	if (bClosed)
	{
		return EBlackboardDisposition::Closed;
	}
	const auto Index = Find(Key);
	if (Index == UINT32_MAX)
	{
		return EBlackboardDisposition::StaleBoard;
	}
	const auto& S = Boards[Index];
	const auto Fields = Layout(S).GetKeys();
	if (Values.size() < Fields.size())
	{
		return EBlackboardDisposition::Capacity;
	}
	std::array<FRuntimeBoardFieldValue, BlackboardMaxFields> Copy{};
	std::size_t I = 0;
	for (const auto& M : Fields)
	{
		auto& V = Copy[I++];
		V.Field = M.Id;
		V.Value.Type = M.Type;
		switch (M.Type)
		{
		case Blackboard::EBlackboardValueType::Bool:
			V.Value.Bits = RuntimeBlackboardCommands::Get<bool>(Layout(S), S.Boards[S.Active].GetView(), M);
			break;
		case Blackboard::EBlackboardValueType::Int32:
			V.Value.Bits =
				std::bit_cast<std::uint32_t>(RuntimeBlackboardCommands::Get<std::int32_t>(Layout(S), S.Boards[S.Active].GetView(), M));
			break;
		case Blackboard::EBlackboardValueType::Float32:
			V.Value.Bits = std::bit_cast<std::uint32_t>(RuntimeBlackboardCommands::Get<float>(Layout(S), S.Boards[S.Active].GetView(), M));
			break;
		}
	}
	std::copy_n(Copy.begin(), Fields.size(), Values.begin());
	OutRevision = S.Revision;
	OutCount = Fields.size();
	return EBlackboardDisposition::Ready;
}
FRuntimeBlackboardReply FRuntimeBlackboardData::Command(FStageContext& Context, FAgentSourceKey Source,
														const FRuntimeBlackboardCommand& C) noexcept
{
	FRuntimeBlackboardReply R;
	R.Kind = C.Kind;
	R.Tick = Tick;
	R.Subject = C.Subject;
	R.Board = C.Board;
	R.Counters = Counters;
	if (bClosed)
	{
		R.Disposition = EBlackboardDisposition::Closed;
		return R;
	}
	if (!RuntimeBlackboardCommands::ValidSource(Source))
	{
		R.Disposition = EBlackboardDisposition::Forbidden;
		return R;
	}
	auto Subject = C.Subject.Id ? C.Subject : C.Board.Subject;
	if ((Subject.Source != FAgentSourceKey{} && Subject.Source != Source) ||
		(C.Board.Subject.Source != FAgentSourceKey{} && C.Board.Subject.Source != Source) ||
		(C.Squad.Subject.Source != FAgentSourceKey{} && C.Squad.Subject.Source != Source))
	{
		R.Disposition = EBlackboardDisposition::Forbidden;
		return R;
	}
	Subject.Source = Source;
	if (C.Kind == ERuntimeBlackboardCommand::ReadCounters)
	{
		R.Disposition = EBlackboardDisposition::Ready;
		return R;
	}
	if (C.Kind == ERuntimeBlackboardCommand::RegisterSubject || C.Kind == ERuntimeBlackboardCommand::BindBoard ||
		C.Kind == ERuntimeBlackboardCommand::ReplaceBoard)
	{
		std::uint32_t AgentSlot = 0;
		const bool Register = C.Kind == ERuntimeBlackboardCommand::RegisterSubject,
				   Replace = C.Kind == ERuntimeBlackboardCommand::ReplaceBoard;
		if (Register)
		{
			if (!Subject.Id || Subject.Incarnation)
			{
				R.Disposition = EBlackboardDisposition::InvalidBinding;
				return R;
			}
			const auto Status = Owner->PreflightSubject(Context, {Source, Subject.Id}, Subject, AgentSlot);
			if (Status != ERuntimeStatus::Ready)
			{
				R.Subject = Subject;
				R.Disposition = Status == ERuntimeStatus::DuplicateAgent		? EBlackboardDisposition::DuplicateSubject
								: Status == ERuntimeStatus::GenerationExhausted ? EBlackboardDisposition::IdentityExhausted
																				: EBlackboardDisposition::Capacity;
				return R;
			}
		}
		else if (Owner->ValidateSubject(Context, Subject) != ERuntimeStatus::Ready)
		{
			R.Disposition = EBlackboardDisposition::StaleSubject;
			return R;
		}
		if (!C.Board.Id || C.BoardKind > Blackboard::EBlackboardKind::Squad || C.Writers.size() > BlackboardMaxWriterBindings)
		{
			R.Disposition = EBlackboardDisposition::InvalidBinding;
			return R;
		}
		std::uint32_t Slot = UINT32_MAX, Owned = 0;
		for (std::uint32_t I = 0; I < Boards.size(); ++I)
		{
			if (!Boards[I].bUsed)
			{
				if (Slot == UINT32_MAX)
				{
					Slot = I;
				}
				continue;
			}
			if (Boards[I].Key.Subject.Source == Source)
			{
				++Owned;
			}
			if (Boards[I].Key.Subject == Subject && Boards[I].Key.Id == C.Board.Id)
			{
				if (!Replace)
				{
					R.Disposition = EBlackboardDisposition::DuplicateBoard;
					return R;
				}
				Slot = I;
			}
		}
		if (Replace && (Find(C.Board) == UINT32_MAX || Boards[Find(C.Board)].Key.Subject != Subject))
		{
			R.Disposition = EBlackboardDisposition::StaleBoard;
			return R;
		}
		if (Replace)
		{
			Slot = Find(C.Board);
		}
		if (Slot == UINT32_MAX || (!Replace && Owned >= Config.MaxBoardsPerSource))
		{
			R.Disposition = EBlackboardDisposition::Capacity;
			return R;
		}
		if (Seeds.NextBoard == UINT64_MAX)
		{
			R.Disposition = EBlackboardDisposition::IdentityExhausted;
			return R;
		}
		ConditionVM::FConditionBundleLease Bundle;
		if (!Catalog || Catalog->Find(C.Bundle, VisiblePrefix, Bundle) != EConditionBundlePublicationStatus::Ready)
		{
			R.Disposition = EBlackboardDisposition::UnknownBundle;
			return R;
		}
		const auto& L = C.BoardKind == Blackboard::EBlackboardKind::Agent ? Bundle->GetAgentLayout() : Bundle->GetSquadLayout();
		const auto Limit = C.BoardKind == Blackboard::EBlackboardKind::Agent ? Config.MaxAgentStride : Config.MaxSquadStride;
		if (L.GetStride() > Limit || L.GetKeys().size() > Config.MaxFields)
		{
			R.Disposition = EBlackboardDisposition::Capacity;
			return R;
		}
		std::array<FRuntimeBoardWriterBinding, BlackboardMaxWriterBindings> Writers{};
		std::size_t WriterCount = 0;
		for (const auto& W : C.Writers)
		{
			if (!W.Writer || W.Kind != EBlackboardWriterBinding::ExternalPeer || W.Peer != Source || W.Producer)
			{
				R.Disposition = EBlackboardDisposition::WriterMismatch;
				return R;
			}
			for (std::size_t I = 0; I < WriterCount; ++I)
			{
				if (Writers[I].Writer == W.Writer)
				{
					R.Disposition = EBlackboardDisposition::InvalidBinding;
					return R;
				}
			}
			Writers[WriterCount++] = W;
		}
		if (Bindings)
		{
			for (const auto& T : Bindings->GetTemplates())
			{
				if (T.Kind != ERuntimeBlackboardBindingKind::BeliefsProjection || T.Source != Source || T.AgentId != Subject.Id ||
					T.BoardId != C.Board.Id || T.BoardKind != C.BoardKind || T.Bundle != C.Bundle)
				{
					continue;
				}
				for (const auto& Row : T.Rows)
				{
					const auto* M = L.GetKey(Row.Field);
					if (!M || M->Type != Row.Type || M->Writer != Row.Writer)
					{
						R.Disposition = EBlackboardDisposition::InvalidBinding;
						return R;
					}
					std::size_t I = 0;
					for (; I < WriterCount; ++I)
					{
						if (Writers[I].Writer == Row.Writer)
						{
							break;
						}
					}
					if (I == WriterCount)
					{
						if (WriterCount == Writers.size())
						{
							R.Disposition = EBlackboardDisposition::Capacity;
							return R;
						}
						++WriterCount;
					}
					Writers[I] = {Row.Writer, EBlackboardWriterBinding::RuntimeProjection, {}, 1};
				}
			}
		}
		for (const auto& M : L.GetKeys())
		{
			bool Found = false;
			for (std::size_t I = 0; I < WriterCount; ++I)
			{
				Found |= Writers[I].Writer == M.Writer;
			}
			if (!Found)
			{
				R.Disposition = EBlackboardDisposition::InvalidBinding;
				return R;
			}
		}
		for (std::size_t I = 0; I < WriterCount; ++I)
		{
			bool Found = false;
			for (const auto& M : L.GetKeys())
			{
				Found |= M.Writer == Writers[I].Writer;
			}
			if (!Found)
			{
				R.Disposition = EBlackboardDisposition::InvalidBinding;
				return R;
			}
		}
		std::uint32_t SourceSlot = SourceIndex(Source, false);
		if (SourceSlot == UINT32_MAX)
		{
			for (std::uint32_t I = 0; I < Sources.size(); ++I)
			{
				if (!Sources[I].bUsed)
				{
					SourceSlot = I;
					break;
				}
			}
			if (SourceSlot == UINT32_MAX)
			{
				R.Disposition = EBlackboardDisposition::Capacity;
				return R;
			}
		}
		if (Register)
		{
			Owner->CommitSubject(Context, AgentSlot, {Source, Subject.Id}, Subject);
		}
		static_cast<void>(SourceIndex(Source, true));
		auto& S = Boards[Slot];
		S = {};
		S.Key = {Subject, C.Board.Id, Seeds.NextBoard++};
		S.Kind = C.BoardKind;
		S.Bundle = std::move(Bundle);
		S.WriterCount = static_cast<std::uint32_t>(WriterCount);
		S.Writers = Writers;
		S.bUsed = true;
		S.bDirty = true;
		static_cast<void>(S.Boards[0].Initialize(L, Bytes(Slot, 0)));
		static_cast<void>(S.Boards[1].Initialize(L, Bytes(Slot, 1)));
		R.Subject = Subject;
		R.Board = S.Key;
		R.Disposition = EBlackboardDisposition::Ready;
		bPristine = false;
		return R;
	}
	if (Owner->ValidateSubject(Context, Subject) != ERuntimeStatus::Ready)
	{
		R.Disposition = EBlackboardDisposition::StaleSubject;
		return R;
	}
	if (C.Kind == ERuntimeBlackboardCommand::RemoveSubject)
	{
		R.Disposition = Owner->RemoveSubject(Context, Subject) == ERuntimeStatus::Ready ? EBlackboardDisposition::Ready
																						: EBlackboardDisposition::StaleSubject;
		return R;
	}
	const auto Index = Find(C.Board);
	if (Index == UINT32_MAX)
	{
		R.Disposition = EBlackboardDisposition::StaleBoard;
		return R;
	}
	auto& S = Boards[Index];
	if (C.Kind == ERuntimeBlackboardCommand::RemoveBoard)
	{
		Remove(C.Board);
		R.Disposition = EBlackboardDisposition::Ready;
		return R;
	}
	if (C.Kind == ERuntimeBlackboardCommand::WriteBatch)
	{
		if (C.ExpectedRevision && C.ExpectedRevision != S.Revision.Revision)
		{
			R.Disposition = EBlackboardDisposition::StaleRevision;
			return R;
		}
		R.Disposition = Write(Source, 0, C.Board, C.Bundle, C.Writes);
		return R;
	}
	R.Disposition = EBlackboardDisposition::Unsupported;
	return R;
}
EBlackboardDisposition FRuntimeBlackboardState::QueueDecisionWrites(FAgentSourceKey Source, FRuntimeBoardKey Key,
																	ConditionVM::FConditionBundleKey Bundle,
																	std::span<const FRuntimeBoardFieldValue> Values) noexcept
{
	if (!Data || Data->bClosed || Data->bCollecting)
	{
		return EBlackboardDisposition::Closed;
	}
	const auto I = Data->Find(Key);
	if (I == UINT32_MAX)
	{
		return EBlackboardDisposition::StaleBoard;
	}
	if (Data->Boards[I].Bundle->GetKey() != Bundle)
	{
		return EBlackboardDisposition::StaleRevision;
	}
	const auto Valid = Data->ValidateWrites(Source, 0, Data->Boards[I], Values);
	if (Valid != EBlackboardDisposition::Ready)
	{
		return Valid;
	}
	const auto SourceSlot = Data->SourceIndex(Source, false);
	auto& S = Data->Sources[SourceSlot];
	if (Values.size() > Data->Config.WritesPerTick - Data->ReservedProjectionRows - Data->DeferredCount ||
		Values.size() > Data->Config.WritesPerSource - S.ProjectionRows - S.NextWrites)
	{
		return EBlackboardDisposition::Capacity;
	}
	for (const auto& V : Values)
	{
		Data->DeferredWrites[Data->DeferredCount++] = {Source, Key, Bundle, V};
	}
	S.NextWrites += static_cast<std::uint32_t>(Values.size());
	return EBlackboardDisposition::Ready;
}
} // namespace Nexus::AIRuntime
