#pragma once
#include "AIRuntime/RuntimeActionsProtocol.h"
#include <bit>
#include <limits>
#include <type_traits>

namespace Nexus::AIRuntime::RuntimeActionsWire
{
inline constexpr std::uint32_t CommandMagic = 0x31435441, ReplyMagic = 0x31505441, FrameMagic = 0x31465441;
inline constexpr std::size_t MachineBytes = 104, ReservationBytes = 85, FrameHeaderBytes = 96;
inline constexpr std::size_t MaxMachines = (ActionsMaxFrameBytes - FrameHeaderBytes) / MachineBytes;
inline bool Overlap(std::span<const std::byte> A, std::span<const std::byte> B) noexcept
{
	if (A.empty() || B.empty()) { return false; }
	const auto Left = reinterpret_cast<std::uintptr_t>(A.data()), Right = reinterpret_cast<std::uintptr_t>(B.data());
	return Left <= Right ? Right - Left < A.size() : Left - Right < B.size();
}
template<class T> auto Bytes(const T& V) noexcept { return std::as_bytes(std::span{&V, 1}); }
struct FArchive
{
	std::span<std::byte> Destination;
	std::span<const std::byte> Source;
	std::size_t Position = 0;
	bool bRead = false, bMeasure = false, bGood = true, bCapacity = false;
	template<class T> void UInt(T& V) noexcept
	{
		static_assert(std::is_unsigned_v<T> && sizeof(T) <= sizeof(std::uint64_t));
		if (Position > ActionsMaxFrameBytes - sizeof(T))
		{
			bGood = false;
			bCapacity = true;
			return;
		}
		if (bRead)
		{
			if (Position > Source.size() || sizeof(T) > Source.size() - Position) { bGood = false; return; }
			V = 0;
			for (std::size_t Index = 0; Index < sizeof(T); ++Index)
			{
				V |= static_cast<T>(std::to_integer<unsigned char>(Source[Position + Index])) << (8 * Index);
			}
		}
		else if (!bMeasure)
		{
			if (Position > Destination.size() || sizeof(T) > Destination.size() - Position) { bGood = false; bCapacity = true; return; }
			for (std::size_t Index = 0; Index < sizeof(T); ++Index)
			{
				Destination[Position + Index] = std::byte((V >> (8 * Index)) & 255);
			}
		}
		Position += sizeof(T);
	}
	template<class E> void Enum(E& V, E Last) noexcept
	{
		using U = std::underlying_type_t<E>;
		static_assert(std::is_same_v<U, std::uint8_t>);
		auto Raw = static_cast<U>(V);
		UInt(Raw);
		if (Raw > static_cast<U>(Last)) { bGood = false; }
		if (bRead) { V = static_cast<E>(Raw); }
	}
	void Bool(bool& V) noexcept
	{
		std::uint8_t Raw = V ? 1 : 0;
		UInt(Raw);
		if (Raw > 1) { bGood = false; }
		if (bRead) { V = Raw != 0; }
	}
	void Signed(std::int32_t& V) noexcept
	{
		auto Raw = std::bit_cast<std::uint32_t>(V);
		UInt(Raw);
		if (bRead) { V = std::bit_cast<std::int32_t>(Raw); }
	}
	void Header(std::uint32_t Expected) noexcept
	{
		auto Magic = Expected;
		auto Version = ActionsWireVersion;
		std::uint16_t Reserved = 0;
		UInt(Magic); UInt(Version); UInt(Reserved);
		if (Magic != Expected || Version != ActionsWireVersion || Reserved != 0) { bGood = false; }
	}
	void Pad(std::size_t Size) noexcept
	{
		if (Position > Size) { bGood = false; bCapacity = true; return; }
		while (Position < Size && bGood)
		{
			std::uint8_t Zero = 0;
			UInt(Zero);
			if (Zero) { bGood = false; }
		}
	}
	void SourceKey(FAgentSourceKey& V) noexcept { UInt(V.Id); UInt(V.Generation); UInt(V.Connection); }
	void Subject(FAgentLogicalKey& V) noexcept { SourceKey(V.Source); UInt(V.Id); UInt(V.Incarnation); }
	void MachineKey(FRuntimeMachineKey& V) noexcept { Subject(V.Subject); UInt(V.Id); UInt(V.Incarnation); }
	void Program(FRuntimeHfsmProgramKey& V) noexcept { UInt(V.Id); UInt(V.Revision); }
	void Board(FRuntimeBoardKey& V) noexcept { Subject(V.Subject); UInt(V.Id); UInt(V.Incarnation); }
	void Resource(Reservations::FReservationKey& V) noexcept { UInt(V.Kind); UInt(V.Id); }
	void Lease(FRuntimeReservationLeaseKey& V) noexcept { Subject(V.Subject); Resource(V.Resource); UInt(V.Ordinal); }
	void Invocation(FRuntimeActionInvocationKey& V) noexcept { MachineKey(V.Machine); Program(V.Program); UInt(V.Binding); UInt(V.Ordinal); }
	void Diagnostic(ConditionVM::FConditionEvalDiagnostic& V) noexcept
	{
		Enum(V.Error, ConditionVM::EConditionEvalError::NonFiniteResult);
		UInt(V.Offset);
		auto Op = static_cast<std::uint8_t>(V.Opcode);
		UInt(Op);
		if (!(Op <= 3 || (Op >= 0x10 && Op <= 0x15) || (Op >= 0x20 && Op <= 0x25)
			|| (Op >= 0x28 && Op <= 0x33) || (Op >= 0x40 && Op <= 0x42) || Op == 0x7f)) { bGood = false; }
		if (bRead) { V.Opcode = static_cast<ConditionVM::EConditionOpcode>(Op); }
		Enum(V.BlackboardError, Blackboard::EBlackboardAccessError::OverlappingStorage);
	}
	void Counters(FRuntimeActionCounters& V) noexcept
	{
		UInt(V.Starts); UInt(V.Steps); UInt(V.Stops); UInt(V.Deferred); UInt(V.GuardErrors);
		UInt(V.Begins); UInt(V.Cancels); UInt(V.Completions); UInt(V.DisconnectDiscards);
	}
	void Machine(FRuntimeMachineObservation& V) noexcept
	{
		MachineKey(V.Key); Program(V.Program); Bool(V.bRunning); Enum(V.Status, HFSM::EHfsmStatus::AllocationFailure);
		UInt(V.ActiveLeaf); UInt(V.Transition); UInt(V.LastTick); UInt(V.GuardEpoch);
		Enum(V.Disposition, EActionDisposition::Unsupported); Diagnostic(V.GuardDiagnostic);
	}
	void Reservation(FRuntimeReservationObservation& V) noexcept
	{
		Resource(V.Resource); UInt(V.Slot); Enum(V.State, Reservations::EReservationSlotState::Retired);
		Lease(V.Lease); UInt(V.ExpiryTick); Signed(V.Priority);
	}
	void Intention(FRuntimeActionIntention& V) noexcept
	{
		UInt(V.Sequence); UInt(V.Tick); Enum(V.Kind, ERuntimeActionIntentionKind::Cancel);
		Enum(V.Reason, ERuntimeActionCancelReason::InvalidBinding); SourceKey(V.Destination); Invocation(V.Invocation);
		UInt(V.Action); UInt(V.ParameterCount);
		if (V.ParameterCount > V.Parameters.size()) { bGood = false; }
		for (std::size_t Index = 0; Index < V.Parameters.size(); ++Index)
		{
			auto Raw = std::to_integer<std::uint8_t>(V.Parameters[Index]);
			UInt(Raw);
			if (Index >= V.ParameterCount && Raw != 0) { bGood = false; }
			if (bRead) { V.Parameters[Index] = std::byte{Raw}; }
		}
	}
	void Command(FRuntimeActionCommand& V) noexcept
	{
		Header(CommandMagic); Enum(V.Kind, ERuntimeActionCommand::ReadCounters);
		Subject(V.Subject); MachineKey(V.Machine); Program(V.Program); Board(V.AgentBoard); Board(V.SquadBoard);
		SourceKey(V.ActionPeer); UInt(V.ExpectedEpoch); UInt(V.Events); UInt(V.ConditionEvents); Invocation(V.Invocation);
		Enum(V.Result, ERuntimeActionResult::Failure); Lease(V.Lease); Resource(V.Resource);
		UInt(V.LeaseTicks); UInt(V.Cursor); Signed(V.Priority); UInt(V.Limit);
		if (V.Limit > ActionsMaxIntentionRead) { bGood = false; }
		Pad(ActionsCommandBytes);
	}
};
inline bool Reply(FArchive& W, FRuntimeActionReply& V, FRuntimeActionReplyScratch Scratch, bool Validate) noexcept
{
	W.Header(ReplyMagic); W.Enum(V.Kind, ERuntimeActionCommand::ReadCounters);
	W.Enum(V.Disposition, EActionDisposition::Unsupported); W.Enum(V.ReservationStatus, Reservations::EReservationStatus::AllocationFailure);
	W.UInt(V.Tick); W.Subject(V.Subject); W.Machine(V.Machine); W.Lease(V.Lease); W.Counters(V.Counters);
	W.UInt(V.ReleasedThrough); W.UInt(V.HighestEmitted); W.UInt(V.EndCursor);
	if (V.Intentions.size() > ActionsMaxIntentionRead || V.Reservations.size() > ActionsMaxResourceRead) { return false; }
	auto A = static_cast<std::uint32_t>(V.Intentions.size()), B = static_cast<std::uint32_t>(V.Reservations.size());
	W.UInt(A); W.UInt(B);
	if (A > ActionsMaxIntentionRead || B > ActionsMaxResourceRead
		|| (W.bRead && (A > Scratch.Intentions.size() || B > Scratch.Reservations.size()))) { return false; }
	for (std::size_t Index = 0; Index < A; ++Index)
	{
		auto Row = W.bRead ? FRuntimeActionIntention{} : V.Intentions[Index];
		W.Intention(Row);
		if (W.bRead && !Validate) { Scratch.Intentions[Index] = Row; }
	}
	for (std::size_t Index = 0; Index < B; ++Index)
	{
		auto Row = W.bRead ? FRuntimeReservationObservation{} : V.Reservations[Index];
		W.Reservation(Row);
		if (W.bRead && !Validate) { Scratch.Reservations[Index] = Row; }
	}
	if (W.bRead) { V.Intentions = Scratch.Intentions.first(A); V.Reservations = Scratch.Reservations.first(B); }
	W.Pad(ActionsReplyBytes);
	return W.bGood;
}
inline bool Frame(FArchive& W, FRuntimeActionsFrame& V, FRuntimeActionsFrameScratch Scratch, bool Validate) noexcept
{
	W.Header(FrameMagic); W.UInt(V.Tick); W.Counters(V.Counters);
	if (V.Machines.size() > MaxMachines || V.Reservations.size() > ActionsMaxReservationSlots) { return false; }
	auto A = static_cast<std::uint32_t>(V.Machines.size()), B = static_cast<std::uint32_t>(V.Reservations.size());
	W.UInt(A); W.UInt(B);
	if (A > MaxMachines || B > ActionsMaxReservationSlots
		|| A > (ActionsMaxFrameBytes - FrameHeaderBytes) / MachineBytes
		|| B > (ActionsMaxFrameBytes - FrameHeaderBytes - A * MachineBytes) / ReservationBytes
		|| (W.bRead && (A > Scratch.Machines.size() || B > Scratch.Reservations.size()))) { return false; }
	for (std::size_t Index = 0; Index < A; ++Index)
	{
		auto Row = W.bRead ? FRuntimeMachineObservation{} : V.Machines[Index];
		W.Machine(Row);
		if (W.bRead && !Validate) { Scratch.Machines[Index] = Row; }
	}
	for (std::size_t Index = 0; Index < B; ++Index)
	{
		auto Row = W.bRead ? FRuntimeReservationObservation{} : V.Reservations[Index];
		W.Reservation(Row);
		if (W.bRead && !Validate) { Scratch.Reservations[Index] = Row; }
	}
	if (W.bRead) { V.Machines = Scratch.Machines.first(A); V.Reservations = Scratch.Reservations.first(B); }
	return W.bGood;
}
inline bool ReplyAlias(std::span<const std::byte> Region, const FRuntimeActionReply& V) noexcept
{
	return Overlap(Region, Bytes(V)) || Overlap(Region, std::as_bytes(V.Intentions)) || Overlap(Region, std::as_bytes(V.Reservations));
}
inline bool FrameAlias(std::span<const std::byte> Region, const FRuntimeActionsFrame& V) noexcept
{
	return Overlap(Region, Bytes(V)) || Overlap(Region, std::as_bytes(V.Machines)) || Overlap(Region, std::as_bytes(V.Reservations));
}
}
