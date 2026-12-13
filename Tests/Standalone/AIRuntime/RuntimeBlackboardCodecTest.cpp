#include "AIRuntime/RuntimeBlackboardProtocol.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string_view>
#include <type_traits>

namespace
{
using namespace Nexus;
using namespace Nexus::AIRuntime;
namespace Probe = AITransport::Tests::AllocationProbe;
void Require(bool Passed, const char* Message)
{
	if (!Passed)
	{
		std::fprintf(stderr, "Blackboard codec: %s\n", Message);
		std::exit(1);
	}
}
template<class T> struct FSaved
{
	std::array<std::byte, sizeof(T)> Bytes;
	explicit FSaved(const T& Value)
	{
		std::memcpy(Bytes.data(), &Value, sizeof(T));
	}
	bool Matches(const T& Value) const
	{
		return std::memcmp(Bytes.data(), &Value, sizeof(T)) == 0;
	}
};
struct FRows
{
	std::array<FRuntimeBoardWriterBinding, 257> Writers{};
	std::array<FRuntimeBoardFieldValue, 2049> Values{};
	std::array<FRuntimeBlackboardBoard, 65> Boards{};
	std::array<FRuntimeBlackboardEvaluation, 129> Evaluations{};
};
struct FStorage
{
	std::array<std::byte, 65537> Wire{}, Twin{}, Other{}, SavedWire{};
	FRows Input, Scratch;
	std::array<std::byte, sizeof(FRows)> SavedScratch{};
	auto CommandScratch()
	{
		return FRuntimeBlackboardCommandScratch{Scratch.Writers, Scratch.Values};
	}
	auto FrameScratch()
	{
		return FRuntimeBlackboardFrameScratch{Scratch.Boards, Scratch.Values, Scratch.Evaluations};
	}
	void SaveScratch()
	{
		std::memcpy(SavedScratch.data(), &Scratch, sizeof(Scratch));
	}
	bool ScratchUnchanged() const
	{
		return std::memcmp(SavedScratch.data(), &Scratch, sizeof(Scratch)) == 0;
	}
};
auto Storage()
{
	auto S = RuntimeSupport::TryMakeUnique<FStorage>();
	Require(static_cast<bool>(S), "cold heap storage");
	return S;
}
FAgentLogicalKey Subject(std::uint64_t Index = 1)
{
	return {{11 + (Index - 1) / 8, 12, 13}, Index, 0x100000001ULL + Index};
}
FRuntimeBoardKey Board(std::uint64_t Index = 1)
{
	return {Subject(Index), 21 + Index, 0x200000001ULL + Index};
}
void Initialize(FStorage& S)
{
	for (std::size_t Index = 0; Index < S.Input.Writers.size(); ++Index)
	{
		auto& Row = S.Input.Writers[Index];
		Row.Writer = static_cast<Blackboard::FBlackboardWriterId>(Index % 64 + 1);
		Row.Peer = Subject().Source;
	}
	for (std::size_t Index = 0; Index < S.Input.Values.size(); ++Index)
	{
		auto& Row = S.Input.Values[Index];
		Row.Field = static_cast<Blackboard::FBlackboardKeyId>(Index % 64);
		Row.Value.Type = static_cast<Blackboard::EBlackboardValueType>(Index % 3);
		Row.Value.Bits = Index % 3 == 0 ? 1 : Index % 3 == 1 ? 0x80000000U : std::bit_cast<std::uint32_t>(-0.0F);
	}
	for (std::size_t Index = 0; Index < S.Input.Boards.size(); ++Index)
	{
		auto& Row = S.Input.Boards[Index];
		Row.Key = Board(Index + 1);
		Row.Revision = {41, 42, 43, {44, 45}};
		Row.FirstField = static_cast<std::uint32_t>(Index * 64);
		Row.FieldCount = 64;
	}
	for (std::size_t Index = 0; Index < S.Input.Evaluations.size(); ++Index)
	{
		auto& Row = S.Input.Evaluations[Index];
		Row.Request = {11, 12, Index + 1, 13};
		Row.Agent = Board();
		Row.Squad = Board(2);
		Row.Program = Index + 1;
		Row.Epoch = 41;
		Row.Disposition = EBlackboardDisposition::Ready;
		Row.ResultKind = ConditionVM::EConditionResultKind::Float32;
		Row.ResultBits = std::bit_cast<std::uint32_t>(-0.0F);
	}
}
FRuntimeBlackboardCommand Command(FStorage& S, bool Maximum = false)
{
	FRuntimeBlackboardCommand Value;
	Value.Kind = ERuntimeBlackboardCommand::WriteBatch;
	Value.Subject = Subject();
	Value.Board = Board();
	Value.Squad = Board(2);
	Value.Bundle = {44, 45};
	Value.Program = 46;
	Value.ExpectedEpoch = 41;
	Value.ExpectedRevision = 43;
	Value.PendingEvents = 0x80000001U;
	Value.Writers = std::span{S.Input.Writers}.first(Maximum ? 64 : 1);
	Value.Writes = std::span{S.Input.Values}.first(Maximum ? 64 : 3);
	return Value;
}
FRuntimeBlackboardReply Reply(FStorage& S, bool Maximum = false)
{
	FRuntimeBlackboardReply Value;
	Value.Kind = ERuntimeBlackboardCommand::ReadBoard;
	Value.Disposition = EBlackboardDisposition::Ready;
	Value.Tick = 42;
	Value.Subject = Subject();
	Value.Board = Board();
	Value.Revision = {41, 42, 43, {44, 45}};
	Value.Evaluation = S.Input.Evaluations[0];
	Value.Values = std::span{S.Input.Values}.first(Maximum ? 64 : 3);
	return Value;
}
FRuntimeBlackboardFrame Frame(FStorage& S, bool Maximum = false)
{
	auto Value = FRuntimeBlackboardFrame{42, 41, {}, std::span{S.Input.Boards}.first(Maximum ? 32 : 1),
		std::span{S.Input.Values}.first(Maximum ? 2048 : 64), std::span{S.Input.Evaluations}.first(Maximum ? 64 : 1)};
	return Value;
}
template<class T, class F> void RejectedDecode(FStorage& S, T& Out, F&& Decode)
{
	const FSaved Saved(Out);
	S.SaveScratch();
	Require(Decode() != ERuntimeStatus::Ready, "malformed decode rejected");
	Require(Saved.Matches(Out) && S.ScratchUnchanged(), "failed decode preserves full output and scratch including unused tails");
}
template<class F> void RejectedEncode(FStorage& S, F&& Encode)
{
	S.Wire.fill(std::byte{0xa5});
	S.SavedWire = S.Wire;
	std::size_t Count = 1234567;
	Require(Encode(Count) != ERuntimeStatus::Ready, "invalid encode rejected");
	Require(Count == 1234567 && S.Wire == S.SavedWire, "failed encode preserves full buffer and count");
}
std::size_t FirstDifference(std::span<const std::byte> A, std::span<const std::byte> B)
{
	for (std::size_t Index = 0; Index < std::min(A.size(), B.size()); ++Index)
	{
		if (A[Index] != B[Index]) { return Index; }
	}
	Require(false, "valid twins expose changed field");
	return 0;
}
template<class T, class Encode, class Decode> void Roundtrip(FStorage& S, const T& Value, Encode EncodeValue, Decode DecodeValue, bool Prefixes = true)
{
	std::size_t Count = 0, Again = 0;
	Require(EncodeValue(Value, S.Wire, Count) == ERuntimeStatus::Ready, "encode valid packet");
	T Out;
	Require(DecodeValue(std::span{S.Wire}.first(Count), Out) == ERuntimeStatus::Ready, "decode valid packet");
	Require(EncodeValue(Out, S.Twin, Again) == ERuntimeStatus::Ready && Again == Count
		&& std::equal(S.Wire.begin(), S.Wire.begin() + Count, S.Twin.begin()), "canonical encode decode encode exact bytes");
	if constexpr (std::is_same_v<T, FRuntimeBlackboardCommand>)
	{
		Require(Out.Subject == Value.Subject && Out.Board == Value.Board && Out.Squad == Value.Squad
			&& Out.Bundle == Value.Bundle && Out.PendingEvents == Value.PendingEvents && Out.Writes.size() == Value.Writes.size()
			&& Out.Writers.size() == Value.Writers.size(), "full command identities and row counts");
	}
	else if constexpr (std::is_same_v<T, FRuntimeBlackboardReply>)
	{
		Require(Out.Subject == Value.Subject && Out.Board == Value.Board && Out.Revision == Value.Revision
			&& Out.Evaluation.Request == Value.Evaluation.Request && Out.Evaluation.Agent == Value.Evaluation.Agent
			&& Out.Evaluation.Squad == Value.Evaluation.Squad && Out.Evaluation.ResultBits == Value.Evaluation.ResultBits, "reply identities revisions optional squad and signed zero bits");
	}
	else
	{
		Require(Out.Boards.size() == Value.Boards.size() && Out.Values.size() == Value.Values.size()
			&& Out.Evaluations.size() == Value.Evaluations.size() && Out.Boards[0].Key == Value.Boards[0].Key
			&& Out.Values[2] == Value.Values[2], "frame complete identity and typed signed zero values");
	}
	if (Prefixes)
	{
		for (std::size_t Index = 0; Index < Count; ++Index)
		{
			RejectedDecode(S, Out, [&] { return DecodeValue(std::span{S.Wire}.first(Index), Out); });
		}
	}
	RejectedDecode(S, Out, [&] { return DecodeValue(std::span{S.Wire}.first(Count + 1), Out); });
	RejectedEncode(S, [&](auto& Written) { return EncodeValue(Value, std::span{S.Wire}.first(Count - 1), Written); });
}
template<class T, class Encode, class Decode, class Change> void CorruptTwin(FStorage& S, T Value, Encode EncodeValue, Decode DecodeValue, Change ChangeValue, std::byte Replacement = std::byte{255}, bool WholeCount = false)
{
	std::size_t Count = 0, TwinCount = 0;
	Require(EncodeValue(Value, S.Wire, Count) == ERuntimeStatus::Ready, "valid corruption base");
	ChangeValue(Value);
	Require(EncodeValue(Value, S.Twin, TwinCount) == ERuntimeStatus::Ready, "valid corruption twin");
	const auto Offset = FirstDifference(std::span{S.Wire}.first(Count), std::span{S.Twin}.first(TwinCount));
	for (std::size_t Index = 0; Index < (WholeCount ? sizeof(std::uint32_t) : 1); ++Index)
	{
		S.Wire[Offset + Index] = Replacement;
	}
	T Out;
	RejectedDecode(S, Out, [&] { return DecodeValue(std::span{S.Wire}.first(Count), Out); });
}
template<class T, class Encode, class Decode> void TypedValueFailures(FStorage& S, T Value, Encode EncodeValue, Decode DecodeValue, FRuntimeBoardValue& Field)
{
	const auto Original = Field;
	Field = {Blackboard::EBlackboardValueType::Bool, 0};
	CorruptTwin(S, Value, EncodeValue, DecodeValue, [&](auto&) { Field.Bits = 1; }, std::byte{2});
	Field = {Blackboard::EBlackboardValueType::Bool, 2};
	RejectedEncode(S, [&](auto& Count) { return EncodeValue(Value, S.Wire, Count); });
	Field = {Blackboard::EBlackboardValueType::Bool, 0};
	CorruptTwin(S, Value, EncodeValue, DecodeValue, [&](auto&) { Field.Type = Blackboard::EBlackboardValueType::Float32; });
	Field = {Blackboard::EBlackboardValueType::Float32, 0};
	std::size_t Count = 0, TwinCount = 0;
	Require(EncodeValue(Value, S.Wire, Count) == ERuntimeStatus::Ready, "finite float zero base");
	Field.Bits = std::bit_cast<std::uint32_t>(1.0F);
	Require(EncodeValue(Value, S.Twin, TwinCount) == ERuntimeStatus::Ready && Count == TwinCount, "finite float one twin");
	std::size_t Last = 0;
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		if (S.Wire[Index] != S.Twin[Index]) { Last = Index; }
	}
	Require(Last > 0, "finite float twins expose exponent");
	S.Wire[Last - 1] = std::byte{0x80};
	S.Wire[Last] = std::byte{0x7f};
	T Out;
	RejectedDecode(S, Out, [&] { return DecodeValue(std::span{S.Wire}.first(Count), Out); });
	for (const auto Bits : {0x7f800000U, 0xff800000U, 0x7fc00001U})
	{
		Field.Bits = Bits;
		RejectedEncode(S, [&](auto& Written) { return EncodeValue(Value, S.Wire, Written); });
	}
	Field = Original;
}
void Commands()
{
	auto S = Storage();
	Initialize(*S);
	auto Value = Command(*S);
	auto Decode = [&](auto Bytes, auto& Out) { return DecodeBlackboardCommand(Bytes, S->CommandScratch(), Out); };
	Roundtrip(*S, FRuntimeBlackboardCommand{}, EncodeBlackboardCommand, Decode);
	for (unsigned Index = 0; Index <= static_cast<unsigned>(ERuntimeBlackboardCommand::ReadCounters); ++Index)
	{
		Value.Kind = static_cast<ERuntimeBlackboardCommand>(Index);
		Roundtrip(*S, Value, EncodeBlackboardCommand, Decode);
	}
	Value.PendingEvents = std::numeric_limits<std::uint32_t>::max();
	Roundtrip(*S, Value, EncodeBlackboardCommand, Decode);
	TypedValueFailures(*S, Value, EncodeBlackboardCommand, Decode, S->Input.Values[2].Value);
	const auto OriginalWriter = S->Input.Writers[0];
	CorruptTwin(*S, Value, EncodeBlackboardCommand, Decode, [&](auto&)
	{
		auto& Writer = S->Input.Writers[0];
		Writer.Kind = EBlackboardWriterBinding::RuntimeProjection;
		Writer.Peer = {};
		Writer.Producer = 1;
	});
	S->Input.Writers[0] = OriginalWriter;
	S->Input.Writers[0].Producer = 1;
	RejectedEncode(*S, [&](auto& Count) { return EncodeBlackboardCommand(Value, S->Wire, Count); });
	S->Input.Writers[0] = OriginalWriter;
	CorruptTwin(*S, Value, EncodeBlackboardCommand, Decode, [](auto& V) { V.Kind = ERuntimeBlackboardCommand::WriteBatch; });
	CorruptTwin(*S, Value, EncodeBlackboardCommand, Decode, [](auto& V) { V.Writes = V.Writes.first(2); }, std::byte{255}, true);
	CorruptTwin(*S, Value, EncodeBlackboardCommand, Decode, [](auto& V) { V.Writers = {}; }, std::byte{255}, true);
	Value.Kind = static_cast<ERuntimeBlackboardCommand>(255);
	RejectedEncode(*S, [&](auto& Count) { return EncodeBlackboardCommand(Value, S->Wire, Count); });
	Value = Command(*S);
	Value.Writers = std::span{S->Input.Writers}.first(65);
	RejectedEncode(*S, [&](auto& Count) { return EncodeBlackboardCommand(Value, S->Wire, Count); });
	Value = Command(*S);
	Value.Writes = std::span{S->Input.Values}.first(65);
	RejectedEncode(*S, [&](auto& Count) { return EncodeBlackboardCommand(Value, S->Wire, Count); });
	Value = Command(*S);
	std::size_t Count = 0;
	Require(EncodeBlackboardCommand(Value, S->Wire, Count) == ERuntimeStatus::Ready, "command short scratch base");
	FRuntimeBlackboardCommand Out;
	auto Short = S->CommandScratch();
	Short.Writers = {};
	RejectedDecode(*S, Out, [&] { return DecodeBlackboardCommand(std::span{S->Wire}.first(Count), Short, Out); });
	Short = S->CommandScratch();
	Short.Writes = Short.Writes.first(2);
	RejectedDecode(*S, Out, [&] { return DecodeBlackboardCommand(std::span{S->Wire}.first(Count), Short, Out); });
	S->Wire[Count - 1] = std::byte{1};
	RejectedDecode(*S, Out, [&] { return Decode(std::span{S->Wire}.first(Count), Out); });
}
template<class T, class Encode, class Decode, class Access> void EvaluationFailures(FStorage& S, T Value, Encode EncodeValue, Decode DecodeValue, Access Evaluation)
{
	const auto Original = Evaluation(Value);
	auto& Row = Evaluation(Value);
	Row.Disposition = EBlackboardDisposition::Ready;
	Row.ResultKind = ConditionVM::EConditionResultKind::Float32;
	Row.ResultBits = 0;
	CorruptTwin(S, Value, EncodeValue, DecodeValue, [&](auto& V) { Evaluation(V).ResultBits = 0x7f7fffffU; }, std::byte{255}, true);
	Row.ResultKind = ConditionVM::EConditionResultKind::Bool;
	Row.ResultBits = 0;
	CorruptTwin(S, Value, EncodeValue, DecodeValue, [&](auto& V) { Evaluation(V).ResultBits = 1; }, std::byte{2});
	Row.ResultBits = 2;
	RejectedEncode(S, [&](auto& Count) { return EncodeValue(Value, S.Wire, Count); });
	Row.ResultKind = ConditionVM::EConditionResultKind::Float32;
	for (const auto Bits : {0x7f800000U, 0xff800000U, 0x7fc00001U})
	{
		Row.ResultBits = Bits;
		RejectedEncode(S, [&](auto& Count) { return EncodeValue(Value, S.Wire, Count); });
	}
	Row = Original;
}
void Replies()
{
	auto S = Storage();
	Initialize(*S);
	auto Value = Reply(*S, true);
	auto Decode = [&](auto Bytes, auto& Out) { return DecodeBlackboardReply(Bytes, S->Scratch.Values, Out); };
	Roundtrip(*S, FRuntimeBlackboardReply{}, EncodeBlackboardReply, Decode);
	Roundtrip(*S, Value, EncodeBlackboardReply, Decode);
	TypedValueFailures(*S, Value, EncodeBlackboardReply, Decode, S->Input.Values[63].Value);
	EvaluationFailures(*S, Value, EncodeBlackboardReply, Decode, [](auto& V) -> auto& { return V.Evaluation; });
	CorruptTwin(*S, Value, EncodeBlackboardReply, Decode, [](auto& V) { V.Evaluation.Disposition = EBlackboardDisposition::Unsupported; });
	CorruptTwin(*S, Value, EncodeBlackboardReply, Decode, [](auto& V) { V.Evaluation.Diagnostic.Opcode = ConditionVM::EConditionOpcode::PushBool; }, std::byte{4});
	CorruptTwin(*S, Value, EncodeBlackboardReply, Decode, [](auto& V) { V.Values = V.Values.first(63); }, std::byte{255}, true);
	Value.Values = std::span{S->Input.Values}.first(65);
	RejectedEncode(*S, [&](auto& Count) { return EncodeBlackboardReply(Value, S->Wire, Count); });
	Value = Reply(*S, true);
	std::size_t Count = 0;
	Require(EncodeBlackboardReply(Value, S->Wire, Count) == ERuntimeStatus::Ready, "reply short scratch base");
	FRuntimeBlackboardReply Out;
	RejectedDecode(*S, Out, [&] { return DecodeBlackboardReply(std::span{S->Wire}.first(Count), std::span{S->Scratch.Values}.first(63), Out); });
	S->Wire[Count - 1] = std::byte{1};
	RejectedDecode(*S, Out, [&] { return Decode(std::span{S->Wire}.first(Count), Out); });
}
void Frames()
{
	auto S = Storage();
	Initialize(*S);
	auto Value = Frame(*S);
	auto Decode = [&](auto Bytes, auto& Out) { return DecodeBlackboardFrame(Bytes, S->FrameScratch(), Out); };
	Roundtrip(*S, Value, EncodeBlackboardFrame, Decode);
	TypedValueFailures(*S, Value, EncodeBlackboardFrame, Decode, S->Input.Values[63].Value);
	EvaluationFailures(*S, Value, EncodeBlackboardFrame, Decode, [&](auto&) -> auto& { return S->Input.Evaluations[0]; });
	CorruptTwin(*S, Value, EncodeBlackboardFrame, Decode, [&](auto&) { S->Input.Evaluations[0].Disposition = EBlackboardDisposition::Pending; });
	S->Input.Evaluations[0].Disposition = EBlackboardDisposition::Ready;
	CorruptTwin(*S, Value, EncodeBlackboardFrame, Decode, [](auto& V) { V.Evaluations = {}; }, std::byte{255}, true);
	std::size_t Count = 0;
	Require(EncodeBlackboardFrame(Value, S->Wire, Count) == ERuntimeStatus::Ready, "frame short scratch base");
	FRuntimeBlackboardFrame Out;
	for (unsigned Index = 0; Index < 3; ++Index)
	{
		auto Short = S->FrameScratch();
		if (Index == 0) { Short.Boards = {}; }
		if (Index == 1) { Short.Values = Short.Values.first(63); }
		if (Index == 2) { Short.Evaluations = {}; }
		RejectedDecode(*S, Out, [&] { return DecodeBlackboardFrame(std::span{S->Wire}.first(Count), Short, Out); });
	}
	FRuntimeBlackboardFrame Empty, EmptyOut;
	std::size_t EmptyCount = 0;
	Require(EncodeBlackboardFrame(Empty, S->Wire, EmptyCount) == ERuntimeStatus::Ready, "default empty frame encode");
	Require(Decode(std::span{S->Wire}.first(EmptyCount), EmptyOut) == ERuntimeStatus::Ready
		&& EmptyOut.Boards.empty() && EmptyOut.Values.empty() && EmptyOut.Evaluations.empty(), "default empty frame decode");
	S->Input.Boards[0].FirstField = 65;
	std::size_t Measured = 1234567;
	Require(MeasureBlackboardFrame(Value, Measured) != ERuntimeStatus::Ready && Measured == 1234567, "cross-field range measure preserves count");
	RejectedEncode(*S, [&](auto& Written) { return EncodeBlackboardFrame(Value, S->Wire, Written); });
}
template<class T, class Encode, class Bytes> void EncodeAlias(FStorage& S, const T& Value, Encode EncodeValue, Bytes AliasBytes)
{
	std::size_t Count = 0;
	Require(EncodeValue(Value, std::span{S.Wire}.first(AliasBytes.size()), Count) == ERuntimeStatus::Ready, "same-capacity disjoint encode control");
	Require(AliasBytes.size() >= Count && AliasBytes.size() <= S.Other.size(), "alias output sufficient capacity");
	std::memcpy(S.Other.data(), AliasBytes.data(), AliasBytes.size());
	Count = 1234567;
	Require(EncodeValue(Value, AliasBytes, Count) != ERuntimeStatus::Ready, "typed encoder input/output alias rejected");
	Require(Count == 1234567 && std::memcmp(S.Other.data(), AliasBytes.data(), AliasBytes.size()) == 0, "encoder alias preserves entire buffer and count");
}
template<class T, class Encode> void CountOutputAlias(FStorage& S, const T& Value, Encode EncodeValue)
{
	std::array<std::size_t, 8192> Counts{};
	Counts[0] = 1234567;
	std::size_t Count = 0;
	auto Bytes = std::as_writable_bytes(std::span{Counts});
	Require(EncodeValue(Value, std::span{S.Wire}.first(Bytes.size()), Count) == ERuntimeStatus::Ready, "same-capacity disjoint count-output control");
	std::memcpy(S.Other.data(), Bytes.data(), Bytes.size());
	Require(EncodeValue(Value, Bytes, Counts[0]) != ERuntimeStatus::Ready, "overlapping encoder outputs rejected");
	Require(std::memcmp(S.Other.data(), Bytes.data(), Bytes.size()) == 0, "encoder outputs preserve all bytes and count");
}
template<class T, class Decode, class Bytes> void DecodeAlias(FStorage& S, T& Out, Decode DecodeValue, Bytes AliasBytes, std::size_t Count)
{
	Require(DecodeValue(std::span{S.Wire}.first(Count), Out) == ERuntimeStatus::Ready, "same-capacity disjoint decode control");
	Require(AliasBytes.size() >= Count && AliasBytes.size() <= S.Other.size(), "typed decoder alias sufficient capacity");
	std::memcpy(AliasBytes.data(), S.Wire.data(), Count);
	std::memcpy(S.Other.data(), AliasBytes.data(), AliasBytes.size());
	RejectedDecode(S, Out, [&] { return DecodeValue(std::span<const std::byte>{AliasBytes}.first(Count), Out); });
	Require(std::memcmp(S.Other.data(), AliasBytes.data(), AliasBytes.size()) == 0, "decoder alias preserves entire input byte region");
}
template<class T, class CountType, class Encode> void CountInputAlias(FStorage& S, const T& Value, CountType& AliasCount, Encode EncodeValue)
{
	if constexpr (std::is_same_v<CountType, std::size_t>)
	{
		std::size_t Count = 0;
		Require(EncodeValue(Value, S.Wire, Count) == ERuntimeStatus::Ready, "disjoint input/count alias control");
		const FSaved Saved(Value);
		std::memcpy(S.SavedScratch.data(), &S.Input, sizeof(S.Input));
		S.SavedWire = S.Wire;
		Require(EncodeValue(Value, S.Wire, AliasCount) != ERuntimeStatus::Ready, "encoder count/input alias rejected");
		Require(Saved.Matches(Value) && S.Wire == S.SavedWire
			&& std::memcmp(S.SavedScratch.data(), &S.Input, sizeof(S.Input)) == 0, "count/input alias preserves all objects rows bytes and count");
	}
}
template<class CountType> void MeasureAlias(FStorage& S, const FRuntimeBlackboardFrame& Value, CountType& AliasCount)
{
	if constexpr (std::is_same_v<CountType, std::size_t>)
	{
		std::size_t Count = 0;
		Require(MeasureBlackboardFrame(Value, Count) == ERuntimeStatus::Ready, "disjoint measure-count control");
		const FSaved Saved(Value);
		std::memcpy(S.SavedScratch.data(), &S.Input, sizeof(S.Input));
		Require(MeasureBlackboardFrame(Value, AliasCount) != ERuntimeStatus::Ready, "measure input/count alias rejected");
		Require(Saved.Matches(Value) && std::memcmp(S.SavedScratch.data(), &S.Input, sizeof(S.Input)) == 0, "measure alias preserves full input and count");
	}
}
void Aliases()
{
	auto S = Storage();
	Initialize(*S);
	auto C = Command(*S);
	auto R = Reply(*S);
	auto F = Frame(*S);
	std::array<FRuntimeBlackboardCommand, 64> Commands{};
	std::array<FRuntimeBlackboardReply, 64> Replies{};
	std::array<FRuntimeBlackboardFrame, 64> Frames{};
	Commands[0] = C;
	Replies[0] = R;
	Frames[0] = F;
	EncodeAlias(*S, Commands[0], EncodeBlackboardCommand, std::as_writable_bytes(std::span{Commands}));
	EncodeAlias(*S, C, EncodeBlackboardCommand, std::as_writable_bytes(std::span{S->Input.Writers}));
	EncodeAlias(*S, C, EncodeBlackboardCommand, std::as_writable_bytes(std::span{S->Input.Values}));
	EncodeAlias(*S, Replies[0], EncodeBlackboardReply, std::as_writable_bytes(std::span{Replies}));
	EncodeAlias(*S, R, EncodeBlackboardReply, std::as_writable_bytes(std::span{S->Input.Values}));
	EncodeAlias(*S, Frames[0], EncodeBlackboardFrame, std::as_writable_bytes(std::span{Frames}));
	EncodeAlias(*S, F, EncodeBlackboardFrame, std::as_writable_bytes(std::span{S->Input.Boards}));
	EncodeAlias(*S, F, EncodeBlackboardFrame, std::as_writable_bytes(std::span{S->Input.Values}));
	EncodeAlias(*S, F, EncodeBlackboardFrame, std::as_writable_bytes(std::span{S->Input.Evaluations}));
	CountOutputAlias(*S, C, EncodeBlackboardCommand);
	CountOutputAlias(*S, R, EncodeBlackboardReply);
	CountOutputAlias(*S, F, EncodeBlackboardFrame);
	CountInputAlias(*S, C, C.Program, EncodeBlackboardCommand);
	CountInputAlias(*S, C, S->Input.Writers[0].Producer, EncodeBlackboardCommand);
	CountInputAlias(*S, R, R.Tick, EncodeBlackboardReply);
	CountInputAlias(*S, F, F.Tick, EncodeBlackboardFrame);
	CountInputAlias(*S, F, S->Input.Boards[0].Revision.Epoch, EncodeBlackboardFrame);
	CountInputAlias(*S, F, S->Input.Evaluations[0].Program, EncodeBlackboardFrame);
	MeasureAlias(*S, F, F.Tick);
	MeasureAlias(*S, F, S->Input.Boards[0].Revision.Epoch);
	MeasureAlias(*S, F, S->Input.Evaluations[0].Program);
	auto CD = [&](auto Bytes, auto& Out) { return DecodeBlackboardCommand(Bytes, S->CommandScratch(), Out); };
	auto RD = [&](auto Bytes, auto& Out) { return DecodeBlackboardReply(Bytes, S->Scratch.Values, Out); };
	auto FD = [&](auto Bytes, auto& Out) { return DecodeBlackboardFrame(Bytes, S->FrameScratch(), Out); };
	std::size_t Count = 0;
	Require(EncodeBlackboardCommand(C, S->Wire, Count) == ERuntimeStatus::Ready, "command decoder alias bytes");
	DecodeAlias(*S, Commands[0], CD, std::as_writable_bytes(std::span{Commands}), Count);
	DecodeAlias(*S, Commands[0], CD, std::as_writable_bytes(std::span{S->Scratch.Writers}), Count);
	DecodeAlias(*S, Commands[0], CD, std::as_writable_bytes(std::span{S->Scratch.Values}), Count);
	Require(EncodeBlackboardReply(R, S->Wire, Count) == ERuntimeStatus::Ready, "reply decoder alias bytes");
	DecodeAlias(*S, Replies[0], RD, std::as_writable_bytes(std::span{Replies}), Count);
	DecodeAlias(*S, Replies[0], RD, std::as_writable_bytes(std::span{S->Scratch.Values}), Count);
	Require(EncodeBlackboardFrame(F, S->Wire, Count) == ERuntimeStatus::Ready, "frame decoder alias bytes");
	DecodeAlias(*S, Frames[0], FD, std::as_writable_bytes(std::span{Frames}), Count);
	DecodeAlias(*S, Frames[0], FD, std::as_writable_bytes(std::span{S->Scratch.Boards}), Count);
	DecodeAlias(*S, Frames[0], FD, std::as_writable_bytes(std::span{S->Scratch.Values}), Count);
	DecodeAlias(*S, Frames[0], FD, std::as_writable_bytes(std::span{S->Scratch.Evaluations}), Count);
}
void Limits()
{
	auto S = Storage();
	Initialize(*S);
	const auto C = Command(*S, true);
	const auto R = Reply(*S, true);
	const auto F = Frame(*S, true);
	std::size_t Count = 0, Measured = 0;
	Require(EncodeBlackboardCommand(C, S->Wire, Count) == ERuntimeStatus::Ready && Count == 4096, "64 writers and writes fit complete fixed command");
	Roundtrip(*S, C, EncodeBlackboardCommand, [&](auto Bytes, auto& Out) { return DecodeBlackboardCommand(Bytes, S->CommandScratch(), Out); }, false);
	Require(EncodeBlackboardReply(R, S->Wire, Count) == ERuntimeStatus::Ready && Count == 1024, "64 fields fit fixed reply");
	Roundtrip(*S, R, EncodeBlackboardReply, [&](auto Bytes, auto& Out) { return DecodeBlackboardReply(Bytes, S->Scratch.Values, Out); }, false);
	Require(MeasureBlackboardFrame(F, Measured) == ERuntimeStatus::Ready, "configured maximum full frame measure");
	Require(EncodeBlackboardFrame(F, std::span{S->Wire}.first(65536), Count) == ERuntimeStatus::Ready && Count == Measured, "complete configured frame fits publication");
	std::printf("Blackboard configured maximum: %zu bytes\n", Count);
	Roundtrip(*S, F, EncodeBlackboardFrame, [&](auto Bytes, auto& Out) { return DecodeBlackboardFrame(Bytes, S->FrameScratch(), Out); }, false);
	auto ExcessRows = RuntimeSupport::TryMakeUnique<std::array<FRuntimeBlackboardEvaluation, 4097>>();
	Require(static_cast<bool>(ExcessRows), "cold excessive row count fixture");
	auto Excess = F;
	Excess.Evaluations = *ExcessRows;
	Measured = 1234567;
	Require(MeasureBlackboardFrame(Excess, Measured) != ERuntimeStatus::Ready && Measured == 1234567, "input row count limit preserves measure count");
	RejectedEncode(*S, [&](auto& Written) { return EncodeBlackboardFrame(Excess, S->Wire, Written); });
	Excess.Evaluations = std::span{*ExcessRows}.first(4096);
	Measured = 1234567;
	Require(MeasureBlackboardFrame(Excess, Measured) != ERuntimeStatus::Ready && Measured == 1234567, "full encoded byte overflow preserves measure count");
	RejectedEncode(*S, [&](auto& Written) { return EncodeBlackboardFrame(Excess, S->Wire, Written); });
	FRuntimeBlackboardFrame Out;
	RejectedDecode(*S, Out, [&] { return DecodeBlackboardFrame(S->Wire, S->FrameScratch(), Out); });
}
void Allocations()
{
	auto S = Storage();
	Initialize(*S);
	auto C = Command(*S, true);
	auto R = Reply(*S, true);
	auto F = Frame(*S, true);
	FRuntimeBlackboardCommand CO;
	FRuntimeBlackboardReply RO;
	FRuntimeBlackboardFrame FO;
	Require(Probe::Calibrate(), "ordinary and aligned global allocation probe calibration");
	auto Run = [&]
	{
		std::size_t Count = 0;
		Require(EncodeBlackboardCommand(C, S->Wire, Count) == ERuntimeStatus::Ready, "hot command encode");
		Require(DecodeBlackboardCommand(std::span{S->Wire}.first(Count), S->CommandScratch(), CO) == ERuntimeStatus::Ready, "hot command decode");
		Require(EncodeBlackboardReply(R, S->Wire, Count) == ERuntimeStatus::Ready, "hot reply encode");
		Require(DecodeBlackboardReply(std::span{S->Wire}.first(Count), S->Scratch.Values, RO) == ERuntimeStatus::Ready, "hot reply decode");
		Require(MeasureBlackboardFrame(F, Count) == ERuntimeStatus::Ready, "hot frame measure");
		Require(EncodeBlackboardFrame(F, S->Wire, Count) == ERuntimeStatus::Ready, "hot frame encode");
		Require(DecodeBlackboardFrame(std::span{S->Wire}.first(Count), S->FrameScratch(), FO) == ERuntimeStatus::Ready, "hot frame decode");
	};
	Run();
	const auto FallibleBefore = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	Probe::Begin();
	{
		RuntimeSupport::FAllocationFailureScope Fail(0);
		for (unsigned Index = 0; Index < 16; ++Index) { Run(); }
	}
	Require(Probe::End() == 0, "all seven exports zero ordinary and aligned hot allocations");
	Require(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == FallibleBefore, "all seven exports zero fallible hot allocation attempts");
}
}
int main(int Argc, char** Argv)
{
	const std::string_view Case = Argc > 1 ? Argv[1] : "";
	if (Case == "commands") { Commands(); }
	else if (Case == "replies") { Replies(); }
	else if (Case == "frames") { Frames(); }
	else if (Case == "aliases") { Aliases(); }
	else if (Case == "limits") { Limits(); }
	else if (Case == "allocations") { Allocations(); }
	else { return 2; }
	std::puts("Blackboard codec passed");
	return 0;
}
