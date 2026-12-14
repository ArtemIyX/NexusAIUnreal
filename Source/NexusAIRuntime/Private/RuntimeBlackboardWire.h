#pragma once
#include "AIRuntime/RuntimeBlackboardProtocol.h"
#include <bit>
#include <cmath>
#include <type_traits>
namespace Nexus::AIRuntime::RuntimeBlackboardWire
{
inline constexpr std::uint32_t CommandMagic = 0x31434242, ReplyMagic = 0x31524242, FrameMagic = 0x31464242;
inline bool Overlap(std::span<const std::byte> A, std::span<const std::byte> B) noexcept
{
	if (A.empty() || B.empty())
	{
		return false;
	}
	const auto X = reinterpret_cast<std::uintptr_t>(A.data()), Y = reinterpret_cast<std::uintptr_t>(B.data());
	return X <= Y ? Y - X < A.size() : X - Y < B.size();
}
template <class T> auto Bytes(const T& V) noexcept
{
	return std::as_bytes(std::span{&V, 1});
}
struct FArchive
{
	std::span<std::byte> Destination;
	std::span<const std::byte> Source;
	std::size_t Position = 0;
	bool bRead = false, bMeasure = false, bGood = true;
	template <class T> void UInt(T& V) noexcept
	{
		static_assert(std::is_unsigned_v<T>);
		if (Position > BlackboardMaxFrameBytes - sizeof(T))
		{
			bGood = false;
			return;
		}
		if (bRead)
		{
			if (Position > Source.size() || sizeof(T) > Source.size() - Position)
			{
				bGood = false;
				return;
			}
			V = 0;
			for (std::size_t I = 0; I < sizeof(T); ++I)
			{
				V |= T(std::to_integer<unsigned char>(Source[Position + I])) << (8 * I);
			}
		}
		else if (!bMeasure)
		{
			if (Position > Destination.size() || sizeof(T) > Destination.size() - Position)
			{
				bGood = false;
				return;
			}
			for (std::size_t I = 0; I < sizeof(T); ++I)
			{
				Destination[Position + I] = std::byte((V >> (8 * I)) & 255);
			}
		}
		Position += sizeof(T);
	}
	template <class E> void Enum(E& V, E Last) noexcept
	{
		auto B = static_cast<std::underlying_type_t<E>>(V);
		UInt(B);
		if (B > static_cast<decltype(B)>(Last))
		{
			bGood = false;
		}
		if (bRead)
		{
			V = static_cast<E>(B);
		}
	}
	void Header(std::uint32_t Expected) noexcept
	{
		auto Magic = Expected;
		auto Version = BlackboardWireVersion;
		std::uint16_t Reserved = 0;
		UInt(Magic);
		UInt(Version);
		UInt(Reserved);
		if (Magic != Expected || Version != BlackboardWireVersion || Reserved)
		{
			bGood = false;
		}
	}
	void Pad(std::size_t Count) noexcept
	{
		if (Position > Count)
		{
			bGood = false;
			return;
		}
		while (Position < Count && bGood)
		{
			std::uint8_t Zero = 0;
			UInt(Zero);
			if (Zero)
			{
				bGood = false;
			}
		}
	}
	void SourceKey(FAgentSourceKey& V) noexcept
	{
		UInt(V.Id);
		UInt(V.Generation);
		UInt(V.Connection);
	}
	void Subject(FAgentLogicalKey& V) noexcept
	{
		SourceKey(V.Source);
		UInt(V.Id);
		UInt(V.Incarnation);
	}
	void Board(FRuntimeBoardKey& V) noexcept
	{
		Subject(V.Subject);
		UInt(V.Id);
		UInt(V.Incarnation);
	}
	void Bundle(ConditionVM::FConditionBundleKey& V) noexcept
	{
		UInt(V.Id);
		UInt(V.Revision);
	}
	void Revision(FRuntimeBoardRevision& V) noexcept
	{
		UInt(V.Epoch);
		UInt(V.CommitTick);
		UInt(V.Revision);
		Bundle(V.Bundle);
	}
	void Value(FRuntimeBoardValue& V) noexcept
	{
		Enum(V.Type, Blackboard::EBlackboardValueType::Float32);
		UInt(V.Bits);
		if ((V.Type == Blackboard::EBlackboardValueType::Bool && V.Bits > 1) ||
			(V.Type == Blackboard::EBlackboardValueType::Float32 && !std::isfinite(std::bit_cast<float>(V.Bits))))
		{
			bGood = false;
		}
	}
	void Field(FRuntimeBoardFieldValue& V) noexcept
	{
		UInt(V.Field);
		Value(V.Value);
	}
	void Writer(FRuntimeBoardWriterBinding& V) noexcept
	{
		UInt(V.Writer);
		Enum(V.Kind, EBlackboardWriterBinding::RuntimeProjection);
		SourceKey(V.Peer);
		UInt(V.Producer);
		if (!V.Writer || (V.Kind == EBlackboardWriterBinding::ExternalPeer && V.Producer) ||
			(V.Kind == EBlackboardWriterBinding::RuntimeProjection && (V.Peer != FAgentSourceKey{} || !V.Producer)))
		{
			bGood = false;
		}
	}
	void Counters(FRuntimeBlackboardCounters& V) noexcept
	{
		UInt(V.AcceptedWrites);
		UInt(V.Rejected);
		UInt(V.Evaluations);
		UInt(V.EvaluationFailures);
		UInt(V.Deferred);
	}
	void Evaluation(FRuntimeBlackboardEvaluation& V) noexcept
	{
		UInt(V.Request.Source);
		UInt(V.Request.Generation);
		UInt(V.Request.Sequence);
		UInt(V.Request.Connection);
		Board(V.Agent);
		Board(V.Squad);
		UInt(V.Program);
		UInt(V.Epoch);
		Enum(V.Disposition, EBlackboardDisposition::Unsupported);
		Enum(V.ResultKind, ConditionVM::EConditionResultKind::Float32);
		UInt(V.ResultBits);
		Enum(V.Diagnostic.Error, ConditionVM::EConditionEvalError::NonFiniteResult);
		UInt(V.Diagnostic.Offset);
		UInt(reinterpret_cast<std::uint8_t&>(V.Diagnostic.Opcode));
		const auto Op = static_cast<std::uint8_t>(V.Diagnostic.Opcode);
		if (!(Op <= 3 || (Op >= 0x10 && Op <= 0x15) || (Op >= 0x20 && Op <= 0x25) || (Op >= 0x28 && Op <= 0x33) ||
			  (Op >= 0x40 && Op <= 0x42) || Op == 0x7f))
		{
			bGood = false;
		}
		Enum(V.Diagnostic.BlackboardError, Blackboard::EBlackboardAccessError::OverlappingStorage);
		if (V.Disposition == EBlackboardDisposition::Ready &&
			((V.ResultKind == ConditionVM::EConditionResultKind::Bool && V.ResultBits > 1) ||
			 (V.ResultKind == ConditionVM::EConditionResultKind::Float32 && !std::isfinite(std::bit_cast<float>(V.ResultBits)))))
		{
			bGood = false;
		}
	}
};
inline bool Command(FArchive& W, FRuntimeBlackboardCommand& V, FRuntimeBlackboardCommandScratch Scratch, bool Validate) noexcept
{
	W.Header(CommandMagic);
	W.Enum(V.Kind, ERuntimeBlackboardCommand::ReadCounters);
	W.Subject(V.Subject);
	W.Board(V.Board);
	W.Board(V.Squad);
	W.Enum(V.BoardKind, Blackboard::EBlackboardKind::Squad);
	W.Bundle(V.Bundle);
	W.UInt(V.Program);
	W.UInt(V.ExpectedRevision);
	W.UInt(V.ExpectedEpoch);
	W.UInt(V.PendingEvents);
	if (V.Writers.size() > BlackboardMaxWriterBindings || V.Writes.size() > BlackboardMaxBatchWrites)
	{
		return false;
	}
	auto A = static_cast<std::uint32_t>(V.Writers.size()), B = static_cast<std::uint32_t>(V.Writes.size());
	W.UInt(A);
	W.UInt(B);
	if (A > BlackboardMaxWriterBindings || B > BlackboardMaxBatchWrites ||
		(W.bRead && (A > Scratch.Writers.size() || B > Scratch.Writes.size())))
	{
		return false;
	}
	for (std::size_t I = 0; I < A; ++I)
	{
		auto Row = W.bRead ? FRuntimeBoardWriterBinding{} : V.Writers[I];
		W.Writer(Row);
		if (W.bRead && !Validate)
		{
			Scratch.Writers[I] = Row;
		}
	}
	for (std::size_t I = 0; I < B; ++I)
	{
		auto Row = W.bRead ? FRuntimeBoardFieldValue{} : V.Writes[I];
		W.Field(Row);
		if (W.bRead && !Validate)
		{
			Scratch.Writes[I] = Row;
		}
	}
	if (W.bRead)
	{
		V.Writers = Scratch.Writers.first(A);
		V.Writes = Scratch.Writes.first(B);
	}
	W.Pad(BlackboardCommandBytes);
	return W.bGood;
}
inline bool Reply(FArchive& W, FRuntimeBlackboardReply& V, std::span<FRuntimeBoardFieldValue> Scratch, bool Validate) noexcept
{
	W.Header(ReplyMagic);
	W.Enum(V.Kind, ERuntimeBlackboardCommand::ReadCounters);
	W.Enum(V.Disposition, EBlackboardDisposition::Unsupported);
	W.UInt(V.Tick);
	W.Subject(V.Subject);
	W.Board(V.Board);
	W.Revision(V.Revision);
	W.Evaluation(V.Evaluation);
	W.Counters(V.Counters);
	if (V.Values.size() > BlackboardMaxFields)
	{
		return false;
	}
	auto N = static_cast<std::uint32_t>(V.Values.size());
	W.UInt(N);
	if (N > BlackboardMaxFields || (W.bRead && N > Scratch.size()))
	{
		return false;
	}
	for (std::size_t I = 0; I < N; ++I)
	{
		auto Row = W.bRead ? FRuntimeBoardFieldValue{} : V.Values[I];
		W.Field(Row);
		if (W.bRead && !Validate)
		{
			Scratch[I] = Row;
		}
	}
	if (W.bRead)
	{
		V.Values = Scratch.first(N);
	}
	W.Pad(BlackboardReplyBytes);
	return W.bGood;
}
} // namespace Nexus::AIRuntime::RuntimeBlackboardWire
