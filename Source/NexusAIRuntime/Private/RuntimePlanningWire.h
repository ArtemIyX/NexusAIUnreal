#pragma once
#include "AIRuntime/RuntimePlanningProtocol.h"
#include <limits>
#include <type_traits>

namespace Nexus::AIRuntime::RuntimePlanningWire
{
inline constexpr std::uint32_t CommandMagic = 0x31434c50, ReplyMagic = 0x31524c50, FrameMagic = 0x31464c50;
inline constexpr std::size_t HeaderBytes = 8, StepBytes = 12, BoardStampBytes = 97;
inline constexpr std::size_t PlanBaseBytes = 348, FrameHeaderBytes = 84;
inline constexpr std::size_t MaxPlans = (PlanningMaxFrameBytes - FrameHeaderBytes) / PlanBaseBytes;
inline bool Overlap(std::span<const std::byte> First, std::span<const std::byte> Second) noexcept
{
	if (First.empty() || Second.empty())
	{
		return false;
	}
	const auto Left = reinterpret_cast<std::uintptr_t>(First.data());
	const auto Right = reinterpret_cast<std::uintptr_t>(Second.data());
	const auto Maximum = (std::numeric_limits<std::uintptr_t>::max)();
	if (!First.data() || !Second.data() || First.size() > Maximum - Left || Second.size() > Maximum - Right)
	{
		return true;
	}
	return Left <= Right ? Right - Left < First.size() : Left - Right < Second.size();
}
template <typename T> auto Bytes(const T& Value) noexcept { return std::as_bytes(std::span{&Value, 1}); }
struct FArchive
{
	std::span<std::byte> Destination;
	std::span<const std::byte> Source;
	std::size_t Position = 0;
	bool bRead = false, bMeasure = false, bGood = true, bCapacity = false;

	template <typename T> void UInt(T& Value) noexcept
	{
		static_assert(std::is_unsigned_v<T> && sizeof(T) <= sizeof(std::uint64_t));
		if (!bGood)
		{
			return;
		}
		if (Position > PlanningMaxFrameBytes - sizeof(T))
		{
			bGood = false;
			bCapacity = true;
			return;
		}
		if (bRead)
		{
			if (Position > Source.size() || sizeof(T) > Source.size() - Position)
			{
				bGood = false;
				return;
			}
			Value = 0;
			for (std::size_t Index = 0; Index < sizeof(T); ++Index)
			{
				Value |= static_cast<T>(std::to_integer<unsigned char>(Source[Position + Index])) << (8 * Index);
			}
		}
		else if (!bMeasure)
		{
			if (Position > Destination.size() || sizeof(T) > Destination.size() - Position)
			{
				bGood = false;
				bCapacity = true;
				return;
			}
			for (std::size_t Index = 0; Index < sizeof(T); ++Index)
			{
				Destination[Position + Index] = std::byte((Value >> (8 * Index)) & 255);
			}
		}
		Position += sizeof(T);
	}
	template <typename E> void Enum(E& Value, E Last) noexcept
	{
		static_assert(std::is_enum_v<E>);
		auto Raw = bRead ? std::uint8_t{0} : static_cast<std::uint8_t>(Value);
		if (!bRead && static_cast<std::uint64_t>(Value) > static_cast<std::uint64_t>(Last))
		{
			bGood = false;
			return;
		}
		UInt(Raw);
		if (Raw > static_cast<std::uint64_t>(Last))
		{
			bGood = false;
		}
		if (bRead && bGood)
		{
			Value = static_cast<E>(Raw);
		}
	}
	void Header(std::uint32_t Expected) noexcept
	{
		auto Magic = Expected;
		auto Version = PlanningWireVersion;
		std::uint16_t Reserved = 0;
		UInt(Magic); UInt(Version); UInt(Reserved);
		if (Magic != Expected || Version != PlanningWireVersion || Reserved != 0)
		{
			bGood = false;
		}
	}
	void Pad(std::size_t Size) noexcept
	{
		if (Position > Size)
		{
			bGood = false;
			bCapacity = true;
			return;
		}
		while (Position < Size && bGood)
		{
			std::uint8_t Zero = 0;
			UInt(Zero);
			if (Zero != 0)
			{
				bGood = false;
			}
		}
	}
	void SourceKey(FAgentSourceKey& Value) noexcept { UInt(Value.Id); UInt(Value.Generation); UInt(Value.Connection); }
	void Subject(FAgentLogicalKey& Value) noexcept { SourceKey(Value.Source); UInt(Value.Id); UInt(Value.Incarnation); }
	void Goal(FRuntimePlanningGoalKey& Value) noexcept { Subject(Value.Subject); UInt(Value.Id); UInt(Value.Incarnation); }
	void PlanKey(FRuntimePlanningPlanKey& Value) noexcept { Goal(Value.Goal); UInt(Value.Generation); }
	void Program(FRuntimePlanningProgramKey& Value) noexcept { UInt(Value.Id); UInt(Value.Revision); }
	void Board(FRuntimeBoardKey& Value) noexcept { Subject(Value.Subject); UInt(Value.Id); UInt(Value.Incarnation); }
	void Stamp(FRuntimePlanningBoardStamp& Value) noexcept
	{
		Enum(Value.Role, EPlanningBoardRole::Squad); Board(Value.Key);
		UInt(Value.Revision.Epoch); UInt(Value.Revision.CommitTick); UInt(Value.Revision.Revision);
		UInt(Value.Revision.Bundle.Id); UInt(Value.Revision.Bundle.Revision);
	}
	void Facts(FRuntimePlanningFactSnapshot& Value) noexcept
	{
		UInt(Value.TrueBits); UInt(Value.ValidBits); UInt(Value.BindingMask); UInt(Value.CaptureTick); UInt(Value.Epoch);
		UInt(Value.BoardCount);
		if (Value.BoardCount > Value.Boards.size())
		{
			bGood = false;
			return;
		}
		for (std::size_t Index = 0; Index < Value.Boards.size(); ++Index)
		{
			Stamp(Value.Boards[Index]);
			if (Index >= Value.BoardCount && Value.Boards[Index] != FRuntimePlanningBoardStamp{})
			{
				bGood = false;
			}
		}
	}
	void Plan(FRuntimePlanningPlanValue& Value) noexcept
	{
		PlanKey(Value.Key); Program(Value.Program); Enum(Value.Kind, EPlanningProgramKind::Htn);
		Enum(Value.Disposition, EPlanningDisposition::Unsupported); Enum(Value.Invalidation, EPlanningInvalidation::Shutdown);
		Enum(Value.GoapStatus, GOAP::EGoapStatus::OutputTooSmall); Enum(Value.HtnStatus, HTN::EHtnStatus::AllocationFailure);
		Facts(Value.Facts);
		UInt(Value.RelevantMask); UInt(Value.TotalCost); UInt(Value.CompletedTick); UInt(Value.StepCount);
		if (Value.StepCount > Value.Steps.size())
		{
			bGood = false;
			return;
		}
		for (std::size_t Index = 0; Index < Value.StepCount; ++Index)
		{
			UInt(Value.Steps[Index].Action); UInt(Value.Steps[Index].Primitive); UInt(Value.Steps[Index].Payload);
		}
		for (std::size_t Index = Value.StepCount; Index < Value.Steps.size(); ++Index)
		{
			if (Value.Steps[Index] != FRuntimePlanningStep{})
			{
				bGood = false;
			}
		}
	}
	void Counters(FRuntimePlanningCounters& Value) noexcept
	{
		UInt(Value.Accepted); UInt(Value.Attempts); UInt(Value.Found); UInt(Value.NoPlan);
		UInt(Value.BudgetExceeded); UInt(Value.Cancelled); UInt(Value.Invalidated); UInt(Value.Deferred);
	}
	void Command(FRuntimePlanningCommand& Value) noexcept
	{
		Header(CommandMagic); Enum(Value.Kind, ERuntimePlanningCommand::ReadCounters);
		Subject(Value.Subject); Goal(Value.Goal); PlanKey(Value.Plan); Program(Value.Program); Board(Value.AgentBoard); Board(Value.SquadBoard);
		UInt(Value.GoapGoal.RequiredTrue); UInt(Value.GoapGoal.RequiredFalse); Enum(Value.HtnRoot.Kind, HTN::EHtnTaskKind::Compound); UInt(Value.HtnRoot.Index);
		UInt(Value.ExpectedEpoch); UInt(Value.TrueBits); UInt(Value.ValidBits);
		Pad(PlanningCommandBytes);
	}
	void Reply(FRuntimePlanningReply& Value) noexcept
	{
		Header(ReplyMagic); Enum(Value.Kind, ERuntimePlanningCommand::ReadCounters); Enum(Value.Disposition, EPlanningDisposition::Unsupported);
		UInt(Value.Tick); Subject(Value.Subject); Goal(Value.Goal); Plan(Value.Value); Counters(Value.Counters);
		Pad(PlanningReplyBytes);
	}
};
inline bool Frame(FArchive& Archive, FRuntimePlanningFrame& Value,
	std::span<FRuntimePlanningPlanValue> Scratch, bool bValidate) noexcept
{
	Archive.Header(FrameMagic); Archive.UInt(Value.Tick); Archive.Counters(Value.Counters);
	if (Value.Plans.size() > MaxPlans)
	{
		Archive.bCapacity = true;
		return false;
	}
	auto Count = static_cast<std::uint32_t>(Value.Plans.size());
	Archive.UInt(Count);
	if (!Archive.bGood || Count > MaxPlans || (Archive.bRead && Count > Scratch.size()))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		auto Row = Archive.bRead ? FRuntimePlanningPlanValue{} : Value.Plans[Index];
		Archive.Plan(Row);
		if (!Archive.bGood)
		{
			return false;
		}
		if (Archive.bRead && !bValidate)
		{
			Scratch[Index] = Row;
		}
	}
	if (Archive.bRead)
	{
		Value.Plans = Scratch.first(Count);
	}
	return Archive.bGood;
}
inline bool FrameAlias(std::span<const std::byte> Region, const FRuntimePlanningFrame& Value) noexcept
{
	return Overlap(Region, Bytes(Value)) || Overlap(Region, std::as_bytes(Value.Plans));
}
}
