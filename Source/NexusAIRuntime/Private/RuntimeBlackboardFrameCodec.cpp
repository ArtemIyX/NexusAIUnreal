#include "AIRuntime/RuntimeBlackboardProtocol.h"
#include "RuntimeBlackboardWire.h"
namespace Nexus::AIRuntime
{
namespace RuntimeBlackboardFrameCodec
{
inline constexpr std::size_t MaxBoards = 4096, MaxValues = MaxBoards * BlackboardMaxFields, MaxEvaluations = 4096;
bool Frame(RuntimeBlackboardWire::FArchive& W, FRuntimeBlackboardFrame& V, FRuntimeBlackboardFrameScratch Scratch, bool Validate) noexcept
{
	W.Header(RuntimeBlackboardWire::FrameMagic);
	W.UInt(V.Tick);
	W.UInt(V.Epoch);
	W.Counters(V.Counters);
	if (V.Boards.size() > MaxBoards || V.Values.size() > MaxValues || V.Evaluations.size() > MaxEvaluations)
	{
		return false;
	}
	auto A = static_cast<std::uint32_t>(V.Boards.size()), B = static_cast<std::uint32_t>(V.Values.size()),
		 C = static_cast<std::uint32_t>(V.Evaluations.size());
	W.UInt(A);
	W.UInt(B);
	W.UInt(C);
	if (A > MaxBoards || B > MaxValues || C > MaxEvaluations ||
		(W.bRead && (A > Scratch.Boards.size() || B > Scratch.Values.size() || C > Scratch.Evaluations.size())))
	{
		return false;
	}
	std::uint32_t Next = 0;
	for (std::size_t I = 0; I < A; ++I)
	{
		auto Row = W.bRead ? FRuntimeBlackboardBoard{} : V.Boards[I];
		W.Board(Row.Key);
		W.Enum(Row.Kind, Blackboard::EBlackboardKind::Squad);
		W.Revision(Row.Revision);
		W.UInt(Row.FirstField);
		W.UInt(Row.FieldCount);
		if (Row.FieldCount > BlackboardMaxFields || Row.FirstField != Next || Row.FieldCount > B - Next)
		{
			return false;
		}
		Next += Row.FieldCount;
		if (W.bRead && !Validate)
		{
			Scratch.Boards[I] = Row;
		}
	}
	if (Next != B)
	{
		return false;
	}
	for (std::size_t I = 0; I < B; ++I)
	{
		auto Row = W.bRead ? FRuntimeBoardFieldValue{} : V.Values[I];
		W.Field(Row);
		if (W.bRead && !Validate)
		{
			Scratch.Values[I] = Row;
		}
	}
	for (std::size_t I = 0; I < C; ++I)
	{
		auto Row = W.bRead ? FRuntimeBlackboardEvaluation{} : V.Evaluations[I];
		W.Evaluation(Row);
		if (W.bRead && !Validate)
		{
			Scratch.Evaluations[I] = Row;
		}
	}
	if (W.bRead)
	{
		V.Boards = Scratch.Boards.first(A);
		V.Values = Scratch.Values.first(B);
		V.Evaluations = Scratch.Evaluations.first(C);
	}
	return W.bGood;
}
bool InputAlias(std::span<const std::byte> Bytes, const FRuntimeBlackboardFrame& V) noexcept
{
	using RuntimeBlackboardWire::Overlap;
	return Overlap(Bytes, RuntimeBlackboardWire::Bytes(V)) || Overlap(Bytes, std::as_bytes(V.Boards)) ||
		   Overlap(Bytes, std::as_bytes(V.Values)) || Overlap(Bytes, std::as_bytes(V.Evaluations));
}
} // namespace RuntimeBlackboardFrameCodec
ERuntimeStatus MeasureBlackboardFrame(const FRuntimeBlackboardFrame& V, std::size_t& Out) noexcept
{
	if (RuntimeBlackboardFrameCodec::InputAlias(RuntimeBlackboardWire::Bytes(Out), V))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	RuntimeBlackboardWire::FArchive W;
	W.bMeasure = true;
	auto Copy = V;
	if (!RuntimeBlackboardFrameCodec::Frame(W, Copy, {}, true))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	Out = W.Position;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus EncodeBlackboardFrame(const FRuntimeBlackboardFrame& V, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	if (RuntimeBlackboardFrameCodec::InputAlias(Bytes, V) || RuntimeBlackboardWire::Overlap(Bytes, RuntimeBlackboardWire::Bytes(Out)))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	std::size_t Count = 0;
	auto Status = MeasureBlackboardFrame(V, Count);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	if (Bytes.size() < Count)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	if (RuntimeBlackboardFrameCodec::InputAlias(RuntimeBlackboardWire::Bytes(Out), V))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	RuntimeBlackboardWire::FArchive W;
	W.Destination = Bytes;
	auto Copy = V;
	RuntimeBlackboardFrameCodec::Frame(W, Copy, {}, false);
	Out = Count;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeBlackboardFrame(std::span<const std::byte> Bytes, FRuntimeBlackboardFrameScratch Scratch,
									 FRuntimeBlackboardFrame& Out) noexcept
{
	using RuntimeBlackboardWire::Overlap;
	const auto A = std::as_bytes(Scratch.Boards), B = std::as_bytes(Scratch.Values), C = std::as_bytes(Scratch.Evaluations),
			   O = RuntimeBlackboardWire::Bytes(Out);
	if (Bytes.size() > BlackboardMaxFrameBytes || Overlap(Bytes, O) || Overlap(Bytes, A) || Overlap(Bytes, B) || Overlap(Bytes, C) ||
		Overlap(A, B) || Overlap(A, C) || Overlap(B, C) || Overlap(A, O) || Overlap(B, O) || Overlap(C, O))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	RuntimeBlackboardWire::FArchive W;
	W.Source = Bytes;
	W.bRead = true;
	FRuntimeBlackboardFrame Candidate;
	if (!RuntimeBlackboardFrameCodec::Frame(W, Candidate, Scratch, true) || W.Position != Bytes.size())
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	W = {};
	W.Source = Bytes;
	W.bRead = true;
	Candidate = {};
	RuntimeBlackboardFrameCodec::Frame(W, Candidate, Scratch, false);
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
} // namespace Nexus::AIRuntime
