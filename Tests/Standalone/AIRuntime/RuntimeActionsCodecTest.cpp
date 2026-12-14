#include "AIRuntime/RuntimeActionsProtocol.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <algorithm>
#include <array>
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
	if (!Passed) { std::fprintf(stderr, "Actions codec: %s\n", Message); std::exit(1); }
}
template<class T> struct FSaved
{
	std::array<std::byte, sizeof(T)> Bytes;
	explicit FSaved(const T& V) { std::memcpy(Bytes.data(), &V, sizeof(T)); }
	bool Matches(const T& V) const { return std::memcmp(Bytes.data(), &V, sizeof(T)) == 0; }
};
struct FRows
{
	std::array<FRuntimeActionIntention, 33> Intentions{};
	std::array<FRuntimeMachineObservation, 257> Machines{};
	std::array<FRuntimeReservationObservation, 513> Reservations{};
};
struct FStorage
{
	std::array<std::byte, 65537> Wire{}, Twin{}, Other{}, SavedWire{};
	FRows Input, Scratch;
	std::array<std::byte, sizeof(FRows)> SavedScratch{};
	auto ReplyScratch() { return FRuntimeActionReplyScratch{Scratch.Intentions, Scratch.Reservations}; }
	auto FrameScratch() { return FRuntimeActionsFrameScratch{Scratch.Machines, Scratch.Reservations}; }
	void SaveScratch() { std::memcpy(SavedScratch.data(), &Scratch, sizeof(Scratch)); }
	bool ScratchUnchanged() const { return std::memcmp(SavedScratch.data(), &Scratch, sizeof(Scratch)) == 0; }
};
auto Storage()
{
	auto S = RuntimeSupport::TryMakeUnique<FStorage>();
	Require(static_cast<bool>(S), "cold storage");
	return S;
}
FAgentLogicalKey Subject() { return {{11, 12, 13}, 14, 0x100000001ULL}; }
FRuntimeMachineKey Machine() { return {Subject(), 15, 0x200000001ULL}; }
void Initialize(FStorage& S)
{
	for (std::size_t Index = 0; Index < S.Input.Machines.size(); ++Index)
	{
		auto& V = S.Input.Machines[Index];
		V.Key = Machine(); V.Key.Id += Index;
		V.Key.Incarnation += Index;
		V.Key.Subject.Source.Id += Index / 8;
		V.Key.Subject.Id += Index;
		V.Key.Subject.Incarnation += Index;
		V.Program = {21, 22}; V.LastTick = 23; V.GuardEpoch = 24;
		V.ActiveLeaf = 63; V.Transition = 127;
	}
	for (std::size_t Index = 0; Index < S.Input.Reservations.size(); ++Index)
	{
		auto& V = S.Input.Reservations[Index];
		V.Resource = {2, Index / 8 + 1}; V.Slot = static_cast<std::uint32_t>(Index % 8);
		V.State = Reservations::EReservationSlotState::Occupied;
		V.Lease = {Subject(), V.Resource, 0x300000001ULL + Index};
		V.ExpiryTick = UINT64_MAX; V.Priority = INT32_MIN;
	}
	for (std::size_t Index = 0; Index < S.Input.Intentions.size(); ++Index)
	{
		auto& V = S.Input.Intentions[Index];
		V.Sequence = Index + 1; V.Tick = 23; V.Destination = Subject().Source;
		V.Invocation = {Machine(), {21, 22}, 63, 0x400000001ULL + Index};
		V.Action = 25; V.ParameterCount = 3;
		V.Parameters[0] = std::byte{1}; V.Parameters[1] = std::byte{2}; V.Parameters[2] = std::byte{3};
	}
}
FRuntimeActionCommand Command()
{
	FRuntimeActionCommand V;
	V.Kind = ERuntimeActionCommand::CompleteAction;
	V.Subject = Subject(); V.Machine = Machine(); V.Program = {21, 22};
	V.AgentBoard = {Subject(), 31, 0x500000001ULL}; V.SquadBoard = {Subject(), 32, 0x600000001ULL};
	V.ActionPeer = {41, 42, 43}; V.ExpectedEpoch = 44; V.Events = 45; V.ConditionEvents = UINT32_MAX;
	V.Invocation = {Machine(), V.Program, 63, UINT64_MAX - 1};
	V.Lease = {Subject(), {2, 1}, UINT64_MAX - 1}; V.Resource = {2, 1}; V.LeaseTicks = 700;
	V.Priority = INT32_MIN; V.Cursor = UINT64_MAX; V.Limit = 8;
	return V;
}
FRuntimeActionReply Reply(FStorage& S)
{
	FRuntimeActionReply V;
	V.Kind = ERuntimeActionCommand::ReadIntentionsAfter; V.Disposition = EActionDisposition::Ready;
	V.Subject = Subject(); V.Machine = S.Input.Machines[0]; V.Lease = S.Input.Reservations[0].Lease;
	V.HighestEmitted = V.EndCursor = 8;
	V.Intentions = std::span{S.Input.Intentions}.first(1);
	V.Reservations = std::span{S.Input.Reservations}.first(1);
	return V;
}
FRuntimeActionsFrame Frame(FStorage& S, bool Maximum = false)
{
	return {23, {}, std::span{S.Input.Machines}.first(Maximum ? 32 : 1), std::span{S.Input.Reservations}.first(Maximum ? 512 : 1)};
}
template<class T, class F> void RejectedDecode(FStorage& S, T& Out, F&& Decode)
{
	const FSaved Saved(Out); S.SaveScratch();
	Require(Decode() != ERuntimeStatus::Ready, "malformed decode rejected");
	Require(Saved.Matches(Out) && S.ScratchUnchanged(), "failed decode preserves entire output and scratch tails");
}
template<class F> void RejectedEncode(FStorage& S, F&& Encode)
{
	S.Wire.fill(std::byte{0xa5}); S.SavedWire = S.Wire;
	std::size_t Count = 1234567;
	Require(Encode(Count) != ERuntimeStatus::Ready && Count == 1234567 && S.Wire == S.SavedWire, "failed encode preserves full buffer and count");
}
std::size_t Difference(std::span<const std::byte> A, std::span<const std::byte> B, bool Last = false)
{
	std::size_t Found = A.size();
	for (std::size_t Index = 0; Index < std::min(A.size(), B.size()); ++Index)
	{
		if (A[Index] != B[Index]) { Found = Index; if (!Last) { break; } }
	}
	Require(Found != A.size(), "valid twin identifies changed field");
	return Found;
}
template<class T, class Encode, class Decode> void Roundtrip(FStorage& S, T V, Encode EncodeValue, Decode DecodeValue, bool Prefixes = true)
{
	std::size_t Count = 0, Again = 0;
	Require(EncodeValue(V, S.Wire, Count) == ERuntimeStatus::Ready, "encode valid");
	T Out;
	Require(DecodeValue(std::span{S.Wire}.first(Count), Out) == ERuntimeStatus::Ready, "decode valid");
	Require(EncodeValue(Out, S.Twin, Again) == ERuntimeStatus::Ready && Count == Again
		&& std::equal(S.Wire.begin(), S.Wire.begin() + Count, S.Twin.begin()), "canonical roundtrip exact bytes");
	if constexpr (std::is_same_v<T, FRuntimeActionCommand>)
	{
		Require(Out.Subject == V.Subject && Out.Machine == V.Machine && Out.Invocation == V.Invocation
			&& Out.Lease == V.Lease && Out.AgentBoard == V.AgentBoard && Out.SquadBoard == V.SquadBoard
			&& Out.ConditionEvents == V.ConditionEvents && Out.Priority == V.Priority && Out.Cursor == V.Cursor, "complete command identities and bit masks");
	}
	else if constexpr (std::is_same_v<T, FRuntimeActionReply>)
	{
		Require(Out.Subject == V.Subject && Out.Machine.Key == V.Machine.Key && Out.Lease == V.Lease
			&& Out.Intentions.size() == V.Intentions.size() && Out.Reservations.size() == V.Reservations.size(), "reply complete identities and counts");
		if (!V.Intentions.empty()) { Require(Out.Intentions.back() == V.Intentions.back(), "complete parameter bytes and invocation identity"); }
		if (!V.Reservations.empty()) { Require(Out.Reservations.back() == V.Reservations.back(), "complete lease and signed priority"); }
	}
	else
	{
		Require(Out.Machines.size() == V.Machines.size() && Out.Reservations.size() == V.Reservations.size(), "full frame counts");
		if (!V.Machines.empty()) { Require(Out.Machines.back().Key == V.Machines.back().Key, "full machine incarnation"); }
		if (!V.Reservations.empty()) { Require(Out.Reservations.back() == V.Reservations.back(), "full reservation incarnation"); }
	}
	if (Prefixes)
	{
		for (std::size_t Prefix = 0; Prefix < Count; ++Prefix)
		{
			RejectedDecode(S, Out, [&] { return DecodeValue(std::span{S.Wire}.first(Prefix), Out); });
		}
	}
	RejectedDecode(S, Out, [&] { return DecodeValue(std::span{S.Wire}.first(Count + 1), Out); });
	RejectedEncode(S, [&](auto& Written) { return EncodeValue(V, std::span{S.Wire}.first(Count - 1), Written); });
}
template<class T, class Encode, class Decode, class Change> void Corrupt(FStorage& S, T V, Encode EncodeValue, Decode DecodeValue, Change ChangeValue, std::byte Replacement = std::byte{255}, bool CountField = false)
{
	std::size_t Count = 0, Other = 0;
	Require(EncodeValue(V, S.Wire, Count) == ERuntimeStatus::Ready, "valid corruption base");
	ChangeValue(V);
	Require(EncodeValue(V, S.Twin, Other) == ERuntimeStatus::Ready, "valid corruption twin");
	const auto Offset = Difference(std::span{S.Wire}.first(Count), std::span{S.Twin}.first(Other));
	for (std::size_t Index = 0; Index < (CountField ? sizeof(std::uint32_t) : 1); ++Index) { S.Wire[Offset + Index] = Replacement; }
	T Out;
	RejectedDecode(S, Out, [&] { return DecodeValue(std::span{S.Wire}.first(Count), Out); });
}
void Commands()
{
	auto S = Storage();
	auto V = Command();
	Roundtrip(*S, FRuntimeActionCommand{}, EncodeActionsCommand, DecodeActionsCommand);
	for (unsigned Index = 0; Index <= static_cast<unsigned>(ERuntimeActionCommand::ReadCounters); ++Index)
	{
		V.Kind = static_cast<ERuntimeActionCommand>(Index);
		Roundtrip(*S, V, EncodeActionsCommand, DecodeActionsCommand);
	}
	Corrupt(*S, V, EncodeActionsCommand, DecodeActionsCommand, [](auto& X) { X.Result = ERuntimeActionResult::Failure; });
	Corrupt(*S, V, EncodeActionsCommand, DecodeActionsCommand, [](auto& X) { X.Limit = 7; }, std::byte{255}, true);
	V.Kind = static_cast<ERuntimeActionCommand>(255);
	RejectedEncode(*S, [&](auto& Count) { return EncodeActionsCommand(V, S->Wire, Count); });
	V = Command(); V.Limit = 9;
	RejectedEncode(*S, [&](auto& Count) { return EncodeActionsCommand(V, S->Wire, Count); });
	V = Command();
	std::size_t Count = 0;
	Require(EncodeActionsCommand(V, S->Wire, Count) == ERuntimeStatus::Ready, "header base");
	FRuntimeActionCommand Out;
	// Header words have fixed unsigned widths; reserved bits follow magic and public version.
	S->Wire[sizeof(ActionsCommandSchema) + sizeof(ActionsWireVersion)] = std::byte{1};
	RejectedDecode(*S, Out, [&] { return DecodeActionsCommand(std::span{S->Wire}.first(Count), Out); });
	Require(EncodeActionsCommand(V, S->Wire, Count) == ERuntimeStatus::Ready, "version base");
	S->Wire[sizeof(ActionsCommandSchema)] = std::byte{2};
	RejectedDecode(*S, Out, [&] { return DecodeActionsCommand(std::span{S->Wire}.first(Count), Out); });
	Require(EncodeActionsCommand(V, S->Wire, Count) == ERuntimeStatus::Ready, "padding base");
	S->Wire[Count - 1] = std::byte{1};
	RejectedDecode(*S, Out, [&] { return DecodeActionsCommand(std::span{S->Wire}.first(Count), Out); });
}
void Replies()
{
	auto S = Storage(); Initialize(*S);
	auto V = Reply(*S);
	auto Decode = [&](auto Bytes, auto& Out) { return DecodeActionsReply(Bytes, S->ReplyScratch(), Out); };
	Roundtrip(*S, FRuntimeActionReply{}, EncodeActionsReply, Decode);
	Roundtrip(*S, V, EncodeActionsReply, Decode);
	Corrupt(*S, V, EncodeActionsReply, Decode, [&](auto&) { S->Input.Intentions[0].Reason = ERuntimeActionCancelReason::Stopped; });
	S->Input.Intentions[0].Reason = ERuntimeActionCancelReason::Transition;
	Corrupt(*S, V, EncodeActionsReply, Decode, [](auto& X) { X.Machine.bRunning = true; }, std::byte{2});
	Corrupt(*S, V, EncodeActionsReply, Decode, [](auto& X) { X.Machine.GuardDiagnostic.Opcode = ConditionVM::EConditionOpcode::PushBool; }, std::byte{4});
	Corrupt(*S, V, EncodeActionsReply, Decode, [](auto& X) { X.Intentions = {}; }, std::byte{255}, true);
	for (std::size_t Index = 0; Index < ActionParameterBytes; ++Index)
	{
		auto& Row = S->Input.Intentions[0];
		Row.ParameterCount = 0; Row.Parameters.fill(std::byte{0});
		std::size_t Count = 0, TwinCount = 0;
		Require(EncodeActionsReply(V, S->Wire, Count) == ERuntimeStatus::Ready, "canonical absent parameter payload");
		Row.ParameterCount = static_cast<std::uint8_t>(Index + 1); Row.Parameters[Index] = std::byte{0x71};
		Require(EncodeActionsReply(V, S->Twin, TwinCount) == ERuntimeStatus::Ready, "valid parameter twin");
		const auto Offset = Difference(std::span{S->Wire}.first(Count), std::span{S->Twin}.first(TwinCount), true);
		S->Wire[Offset] = S->Twin[Offset];
		FRuntimeActionReply Out;
		RejectedDecode(*S, Out, [&] { return Decode(std::span{S->Wire}.first(Count), Out); });
	}
	S->Input.Intentions[0].ParameterCount = 0;
	S->Input.Intentions[0].Parameters.fill(std::byte{0});
	S->Input.Intentions[0].Parameters.back() = std::byte{1};
	RejectedEncode(*S, [&](auto& Count) { return EncodeActionsReply(V, S->Wire, Count); });
	S->Input.Intentions[0].Parameters.fill(std::byte{0});
	S->Input.Intentions[0].ParameterCount = 33;
	RejectedEncode(*S, [&](auto& Count) { return EncodeActionsReply(V, S->Wire, Count); });
	Initialize(*S);
	std::size_t Count = 0;
	Require(EncodeActionsReply(V, S->Wire, Count) == ERuntimeStatus::Ready, "reply short scratch base");
	FRuntimeActionReply Out;
	for (unsigned Index = 0; Index < 2; ++Index)
	{
		auto Short = S->ReplyScratch();
		if (Index == 0) { Short.Intentions = {}; } else { Short.Reservations = {}; }
		RejectedDecode(*S, Out, [&] { return DecodeActionsReply(std::span{S->Wire}.first(Count), Short, Out); });
	}
}
void Frames()
{
	auto S = Storage(); Initialize(*S);
	auto V = Frame(*S);
	auto Decode = [&](auto Bytes, auto& Out) { return DecodeActionsFrame(Bytes, S->FrameScratch(), Out); };
	Roundtrip(*S, FRuntimeActionsFrame{}, EncodeActionsFrame, Decode);
	Roundtrip(*S, V, EncodeActionsFrame, Decode);
	Corrupt(*S, V, EncodeActionsFrame, Decode, [&](auto&) { S->Input.Reservations[0].State = Reservations::EReservationSlotState::Retired; });
	S->Input.Reservations[0].State = Reservations::EReservationSlotState::Occupied;
	Corrupt(*S, V, EncodeActionsFrame, Decode, [&](auto&) { S->Input.Machines[0].bRunning = true; }, std::byte{2});
	S->Input.Machines[0].bRunning = false;
	Corrupt(*S, V, EncodeActionsFrame, Decode, [](auto& X) { X.Machines = {}; }, std::byte{255}, true);
	std::size_t Count = 0;
	Require(EncodeActionsFrame(V, S->Wire, Count) == ERuntimeStatus::Ready, "frame short scratch base");
	FRuntimeActionsFrame Out;
	for (unsigned Index = 0; Index < 2; ++Index)
	{
		auto Short = S->FrameScratch();
		if (Index == 0) { Short.Machines = {}; } else { Short.Reservations = {}; }
		RejectedDecode(*S, Out, [&] { return DecodeActionsFrame(std::span{S->Wire}.first(Count), Short, Out); });
	}
	S->Input.Reservations[0].State = static_cast<Reservations::EReservationSlotState>(255);
	std::size_t Measured = 1234567;
	Require(MeasureActionsFrame(V, Measured) != ERuntimeStatus::Ready && Measured == 1234567, "invalid late enum preserves measure output");
	RejectedEncode(*S, [&](auto& Written) { return EncodeActionsFrame(V, S->Wire, Written); });
}
template<class T, class Encode, class Bytes> void EncodeAlias(FStorage& S, const T& V, Encode EncodeValue, Bytes Alias)
{
	std::size_t Count = 0;
	Require(EncodeValue(V, std::span{S.Wire}.first(Alias.size()), Count) == ERuntimeStatus::Ready && Alias.size() >= Count, "same-capacity disjoint alias control succeeds");
	std::memcpy(S.Other.data(), Alias.data(), Alias.size()); Count = 1234567;
	Require(EncodeValue(V, Alias, Count) != ERuntimeStatus::Ready && Count == 1234567
		&& std::memcmp(S.Other.data(), Alias.data(), Alias.size()) == 0, "typed encoder alias preserves entire output and count");
}
template<class T, class Decode, class Bytes> void DecodeAlias(FStorage& S, T& Out, Decode DecodeValue, Bytes Alias, std::size_t Count)
{
	Require(DecodeValue(std::span{S.Wire}.first(Count), Out) == ERuntimeStatus::Ready && Alias.size() >= Count, "same-capacity disjoint decode alias control");
	std::memcpy(Alias.data(), S.Wire.data(), Count); std::memcpy(S.Other.data(), Alias.data(), Alias.size());
	RejectedDecode(S, Out, [&] { return DecodeValue(std::span<const std::byte>{Alias}.first(Count), Out); });
	Require(std::memcmp(S.Other.data(), Alias.data(), Alias.size()) == 0, "decode alias preserves entire input byte region");
}
template<class T, class Encode> void OutputAlias(FStorage& S, const T& V, Encode EncodeValue)
{
	std::array<std::size_t, 8192> Counts{}; Counts[0] = 1234567;
	auto Bytes = std::as_writable_bytes(std::span{Counts});
	std::size_t Count = 0;
	Require(EncodeValue(V, std::span{S.Wire}.first(Bytes.size()), Count) == ERuntimeStatus::Ready, "same-capacity disjoint two-output control");
	std::memcpy(S.Other.data(), Bytes.data(), Bytes.size());
	Require(EncodeValue(V, Bytes, Counts[0]) != ERuntimeStatus::Ready
		&& std::memcmp(S.Other.data(), Bytes.data(), Bytes.size()) == 0, "overlapping count and bytes outputs rejected unchanged");
}
template<class T, class CountType, class Encode> void InputCountAlias(FStorage& S, const T& V, CountType& Alias, Encode EncodeValue)
{
	if constexpr (std::is_same_v<CountType, std::size_t>)
	{
		std::size_t Count = 0;
		Require(EncodeValue(V, S.Wire, Count) == ERuntimeStatus::Ready, "disjoint input/count control");
		const FSaved Saved(V); const auto Old = Alias;
		std::memcpy(S.SavedScratch.data(), &S.Input, sizeof(S.Input)); S.SavedWire = S.Wire;
		Require(EncodeValue(V, S.Wire, Alias) != ERuntimeStatus::Ready && Old == Alias && Saved.Matches(V)
			&& S.Wire == S.SavedWire && std::memcmp(S.SavedScratch.data(), &S.Input, sizeof(S.Input)) == 0, "count aliases input object or rows preserves all regions");
	}
}
void Aliases()
{
	auto S = Storage(); Initialize(*S);
	auto C = Command(); auto R = Reply(*S); auto F = Frame(*S);
	std::array<FRuntimeActionCommand, 16> Commands{}; Commands[0] = C;
	std::array<FRuntimeActionReply, 16> Replies{}; Replies[0] = R;
	std::array<FRuntimeActionsFrame, 16> Frames{}; Frames[0] = F;
	EncodeAlias(*S, Commands[0], EncodeActionsCommand, std::as_writable_bytes(std::span{Commands}));
	EncodeAlias(*S, Replies[0], EncodeActionsReply, std::as_writable_bytes(std::span{Replies}));
	EncodeAlias(*S, R, EncodeActionsReply, std::as_writable_bytes(std::span{S->Input.Intentions}));
	EncodeAlias(*S, R, EncodeActionsReply, std::as_writable_bytes(std::span{S->Input.Reservations}));
	EncodeAlias(*S, Frames[0], EncodeActionsFrame, std::as_writable_bytes(std::span{Frames}));
	EncodeAlias(*S, F, EncodeActionsFrame, std::as_writable_bytes(std::span{S->Input.Machines}));
	EncodeAlias(*S, F, EncodeActionsFrame, std::as_writable_bytes(std::span{S->Input.Reservations}));
	OutputAlias(*S, C, EncodeActionsCommand); OutputAlias(*S, R, EncodeActionsReply); OutputAlias(*S, F, EncodeActionsFrame);
	InputCountAlias(*S, C, C.Cursor, EncodeActionsCommand);
	InputCountAlias(*S, R, R.Tick, EncodeActionsReply);
	InputCountAlias(*S, R, S->Input.Intentions[0].Sequence, EncodeActionsReply);
	InputCountAlias(*S, R, S->Input.Reservations[0].ExpiryTick, EncodeActionsReply);
	InputCountAlias(*S, F, F.Tick, EncodeActionsFrame);
	InputCountAlias(*S, F, S->Input.Machines[0].GuardEpoch, EncodeActionsFrame);
	InputCountAlias(*S, F, S->Input.Reservations[0].ExpiryTick, EncodeActionsFrame);
	std::size_t Count = 0;
	auto RD = [&](auto Bytes, auto& Out) { return DecodeActionsReply(Bytes, S->ReplyScratch(), Out); };
	auto FD = [&](auto Bytes, auto& Out) { return DecodeActionsFrame(Bytes, S->FrameScratch(), Out); };
	Require(EncodeActionsCommand(C, S->Wire, Count) == ERuntimeStatus::Ready, "command alias bytes");
	DecodeAlias(*S, Commands[0], DecodeActionsCommand, std::as_writable_bytes(std::span{Commands}), Count);
	Require(EncodeActionsReply(R, S->Wire, Count) == ERuntimeStatus::Ready, "reply alias bytes");
	DecodeAlias(*S, Replies[0], RD, std::as_writable_bytes(std::span{Replies}), Count);
	DecodeAlias(*S, Replies[0], RD, std::as_writable_bytes(std::span{S->Scratch.Intentions}), Count);
	DecodeAlias(*S, Replies[0], RD, std::as_writable_bytes(std::span{S->Scratch.Intentions}.last(12)), Count);
	DecodeAlias(*S, Replies[0], RD, std::as_writable_bytes(std::span{S->Scratch.Reservations}), Count);
	Require(EncodeActionsFrame(F, S->Wire, Count) == ERuntimeStatus::Ready, "frame alias bytes");
	DecodeAlias(*S, Frames[0], FD, std::as_writable_bytes(std::span{Frames}), Count);
	DecodeAlias(*S, Frames[0], FD, std::as_writable_bytes(std::span{S->Scratch.Machines}), Count);
	DecodeAlias(*S, Frames[0], FD, std::as_writable_bytes(std::span{S->Scratch.Machines}.last(3)), Count);
	DecodeAlias(*S, Frames[0], FD, std::as_writable_bytes(std::span{S->Scratch.Reservations}), Count);
	if constexpr (std::is_same_v<decltype(F.Tick), std::size_t>)
	{
		Require(MeasureActionsFrame(F, Count) == ERuntimeStatus::Ready, "disjoint measure-count control");
		const FSaved Saved(F);
		Require(MeasureActionsFrame(F, F.Tick) != ERuntimeStatus::Ready && Saved.Matches(F), "measure count/object alias preserves input");
		Require(MeasureActionsFrame(F, Count) == ERuntimeStatus::Ready, "disjoint row measure-count control");
		const FSaved Row(S->Input.Machines[0]);
		Require(MeasureActionsFrame(F, S->Input.Machines[0].GuardEpoch) != ERuntimeStatus::Ready && Row.Matches(S->Input.Machines[0]), "measure count/row alias preserves input");
		Require(MeasureActionsFrame(F, Count) == ERuntimeStatus::Ready, "disjoint reservation measure-count control");
		const FSaved Reservation(S->Input.Reservations[0]);
		Require(MeasureActionsFrame(F, S->Input.Reservations[0].ExpiryTick) != ERuntimeStatus::Ready
			&& Reservation.Matches(S->Input.Reservations[0]), "measure count/reservation alias preserves input");
	}
}
void Limits()
{
	auto S = Storage(); Initialize(*S);
	for (auto& V : S->Input.Intentions) { V.ParameterCount = 32; V.Parameters.fill(std::byte{0x7f}); }
	auto R = Reply(*S); R.Intentions = std::span{S->Input.Intentions}.first(8); R.Reservations = {};
	auto Decode = [&](auto Bytes, auto& Out) { return DecodeActionsReply(Bytes, S->ReplyScratch(), Out); };
	Roundtrip(*S, R, EncodeActionsReply, Decode, false);
	R.Intentions = {}; R.Reservations = std::span{S->Input.Reservations}.first(8);
	Roundtrip(*S, R, EncodeActionsReply, Decode, false);
	R.Intentions = std::span{S->Input.Intentions}.first(8);
	RejectedEncode(*S, [&](auto& Count) { return EncodeActionsReply(R, S->Wire, Count); });
	R.Reservations = {}; R.Intentions = std::span{S->Input.Intentions}.first(9);
	RejectedEncode(*S, [&](auto& Count) { return EncodeActionsReply(R, S->Wire, Count); });
	auto F = Frame(*S, true);
	std::size_t Count = 0, Measured = 0;
	Require(MeasureActionsFrame(F, Measured) == ERuntimeStatus::Ready
		&& EncodeActionsFrame(F, std::span{S->Wire}.first(ActionsMaxFrameBytes), Count) == ERuntimeStatus::Ready && Count == Measured, "full configured machine and reservation frame fits hard publication");
	std::printf("Actions maximum default frame: %zu bytes; fixed reply %zu\n", Count, ActionsReplyBytes);
	Roundtrip(*S, F, EncodeActionsFrame, [&](auto Bytes, auto& Out) { return DecodeActionsFrame(Bytes, S->FrameScratch(), Out); }, false);
	F.Machines = S->Input.Machines;
	Measured = 1234567;
	Require(MeasureActionsFrame(F, Measured) != ERuntimeStatus::Ready && Measured == 1234567, "whole frame byte overflow preserves measured output");
	RejectedEncode(*S, [&](auto& Written) { return EncodeActionsFrame(F, S->Wire, Written); });
	FRuntimeActionsFrame Out;
	RejectedDecode(*S, Out, [&] { return DecodeActionsFrame(S->Wire, S->FrameScratch(), Out); });
	struct FHardPacket
	{
		std::array<FRuntimeMachineObservation, 590> Machines{}, DecodedMachines{};
		std::array<FRuntimeReservationObservation, 48> Reservations{}, DecodedReservations{};
	};
	auto Hard = RuntimeSupport::TryMakeUnique<FHardPacket>();
	auto SavedHard = RuntimeSupport::TryMakeUnique<std::array<std::byte, sizeof(FHardPacket)>>();
	Require(Hard && SavedHard, "cold exact hard-boundary packet storage");
	FRuntimeActionsFrame Exact;
	Exact.Machines = Hard->Machines; Exact.Reservations = Hard->Reservations;
	Require(MeasureActionsFrame(Exact, Count) == ERuntimeStatus::Ready && Count == ActionsMaxFrameBytes
		&& EncodeActionsFrame(Exact, S->Wire, Count) == ERuntimeStatus::Ready, "real typed rows fill exact 65536-byte hard boundary");
	const FRuntimeActionsFrameScratch Scratch{Hard->DecodedMachines, Hard->DecodedReservations};
	Require(DecodeActionsFrame(std::span{S->Wire}.first(Count), Scratch, Out) == ERuntimeStatus::Ready
		&& Out.Machines.size() == 590 && Out.Reservations.size() == 48, "complete hard-boundary decode without truncation");
	Require(EncodeActionsFrame(Out, S->Twin, Measured) == ERuntimeStatus::Ready && Measured == Count
		&& std::equal(S->Wire.begin(), S->Wire.begin() + Count, S->Twin.begin()), "hard-boundary canonical bytes");
	const FSaved SavedOut(Out);
	std::memcpy(SavedHard->data(), Hard.get(), sizeof(FHardPacket));
	Require(DecodeActionsFrame(S->Wire, Scratch, Out) != ERuntimeStatus::Ready && SavedOut.Matches(Out)
		&& std::memcmp(SavedHard->data(), Hard.get(), sizeof(FHardPacket)) == 0, "hard maximum plus one preserves entire output and scratch");
}
void Allocations()
{
	auto S = Storage(); Initialize(*S);
	const auto C = Command(); const auto R = Reply(*S); const auto F = Frame(*S, true);
	FRuntimeActionCommand CO; FRuntimeActionReply RO; FRuntimeActionsFrame FO;
	Require(Probe::Calibrate(), "ordinary aligned probe calibration");
	auto Run = [&]
	{
		std::size_t Count = 0;
		Require(EncodeActionsCommand(C, S->Wire, Count) == ERuntimeStatus::Ready && DecodeActionsCommand(std::span{S->Wire}.first(Count), CO) == ERuntimeStatus::Ready, "hot command pair");
		Require(EncodeActionsReply(R, S->Wire, Count) == ERuntimeStatus::Ready && DecodeActionsReply(std::span{S->Wire}.first(Count), S->ReplyScratch(), RO) == ERuntimeStatus::Ready, "hot reply pair");
		Require(MeasureActionsFrame(F, Count) == ERuntimeStatus::Ready && EncodeActionsFrame(F, S->Wire, Count) == ERuntimeStatus::Ready
			&& DecodeActionsFrame(std::span{S->Wire}.first(Count), S->FrameScratch(), FO) == ERuntimeStatus::Ready, "hot frame triple");
	};
	Run();
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	Probe::Begin();
	{
		RuntimeSupport::FAllocationFailureScope Fail(0);
		for (unsigned Index = 0; Index < 16; ++Index) { Run(); }
	}
	Require(Probe::End() == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts, "all seven exports ordinary aligned and fallible hot zero");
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
	std::puts("Actions codec passed");
	return 0;
}
