#include "ConditionBatchFixture.h"

#include <array>
#include <cstdint>

namespace Nexus::ConditionVM::Tests
{
bool FConditionBatchFixture::Prepare(const EConditionBatchWorkload Workload, const std::size_t Count)
{
	return PrepareLayouts() && Initialize(Count) && PrepareProgram(Workload);
}

bool FConditionBatchFixture::PrepareLayouts()
{
	using namespace Blackboard;
	constexpr std::array<FBlackboardKeyDefinition, 4> AgentKeys{{
		{"Count", EBlackboardValueType::Int32, std::int32_t{0}, Producer},
		{"Distance", EBlackboardValueType::Float32, 0.0F, Producer},
		{"Health", EBlackboardValueType::Float32, 0.0F, Producer},
		{"Enabled", EBlackboardValueType::Bool, false, Producer},
	}};
	constexpr std::array<FBlackboardKeyDefinition, 3> SquadKeys{{
		{"Budget", EBlackboardValueType::Float32, 0.0F, Producer},
		{"Factor", EBlackboardValueType::Float32, 1.0F, Producer},
		{"Ready", EBlackboardValueType::Bool, false, Producer},
	}};
	return AgentLayout.Prepare({EBlackboardKind::Agent, AgentKeys}).Error == EBlackboardLayoutError::None
		&& SquadLayout.Prepare({EBlackboardKind::Squad, SquadKeys}).Error == EBlackboardLayoutError::None
		&& AgentLayout.Resolve("Count", CountKey) == Ok && AgentLayout.Resolve("Distance", Distance) == Ok
		&& AgentLayout.Resolve("Health", Health) == Ok && AgentLayout.Resolve("Enabled", Enabled) == Ok
		&& SquadLayout.Resolve("Budget", Budget) == Ok && SquadLayout.Resolve("Factor", Factor) == Ok
		&& SquadLayout.Resolve("Ready", Ready) == Ok;
}

bool FConditionBatchFixture::Initialize(const std::size_t Count)
{
	AgentBytes.resize(Count * AgentLayout.GetStride() + 1);
	SquadBytes.resize(Count * SquadLayout.GetStride() + 1);
	Contexts.resize(Count);
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		if (!InitializeContext(Index))
		{
			return false;
		}
	}
	return true;
}

bool FConditionBatchFixture::InitializeContext(const std::size_t Index)
{
	using namespace Blackboard;
	const FBlackboardSize AgentStride = AgentLayout.GetStride();
	const FBlackboardSize SquadStride = SquadLayout.GetStride();
	FBlackboardBoard Agent;
	FBlackboardBoard Squad;
	if (Agent.Initialize(AgentLayout, std::span{AgentBytes}.subspan(1 + Index * AgentStride, AgentStride)) != Ok
		|| Squad.Initialize(SquadLayout, std::span{SquadBytes}.subspan(1 + Index * SquadStride, SquadStride)) != Ok)
	{
		return false;
	}

	constexpr std::size_t CountPeriod = 31;
	constexpr std::size_t DistancePeriod = 17;
	constexpr std::size_t HealthPeriod = 25;
	constexpr std::size_t EnabledPeriod = 3;
	constexpr std::size_t BudgetPeriod = 9;
	constexpr std::size_t FactorPeriod = 21;
	constexpr std::size_t ReadyPeriod = 5;
	constexpr float Scale = 0.5F;
	const bool bHasValues =
		Agent.Write(CountKey, Producer, static_cast<std::int32_t>(Index % CountPeriod)) == Ok
		&& Agent.Write(Distance, Producer, static_cast<float>(Index % DistancePeriod)) == Ok
		&& Agent.Write(Health, Producer, Scale * static_cast<float>(Index % HealthPeriod)) == Ok
		&& Agent.Write(Enabled, Producer, Index % EnabledPeriod != 0) == Ok
		&& Squad.Write(Budget, Producer, Scale + Scale * static_cast<float>(Index % BudgetPeriod)) == Ok
		&& Squad.Write(Factor, Producer, 1.0F + static_cast<float>(Index % FactorPeriod)) == Ok
		&& Squad.Write(Ready, Producer, Index % ReadyPeriod != 0) == Ok;
	Contexts[Index] = {Agent.GetView(), Squad.GetView(), 0};
	return bHasValues;
}

bool FConditionBatchFixture::PrepareProgram(const EConditionBatchWorkload Workload)
{
	const EConditionResultKind Result = Workload == EConditionBatchWorkload::BlackboardFloat
										  ? EConditionResultKind::Float32
										  : EConditionResultKind::Bool;
	const std::span<const std::byte> Code = GetBytecode(Workload);
	const FConditionProgramDefinition Definition{
		FConditionAbi::Version, Result, Code, AgentLayout.GetHash(), SquadLayout.GetHash()};
	return Program.Prepare(Definition, {&AgentLayout, &SquadLayout}).Error == EConditionPrepareError::None;
}

std::span<const std::byte> FConditionBatchFixture::GetBytecode(const EConditionBatchWorkload Workload) noexcept
{
	// Wire bytes follow the public V1 opcode table and the named layout slots above.
	static constexpr std::array<std::uint8_t, 12> Literal{
		0x02, 0xFE, 0xFF, 0xFF, 0xFF, 0x02, 0x01, 0x00, 0x00, 0x00, 0x20, 0x7F};
	static constexpr std::array<std::uint8_t, 34> BoardBool{0x10, 12, 0, 0x13, 8, 0, 0x30, 0x11, 0, 0, 0x02, 17, 0, 0,
		0, 0x20, 0x30, 0x12, 8, 0, 0x15, 0, 0, 0x23, 0x30, 0x12, 4, 0, 0x15, 4, 0, 0x20, 0x30, 0x7F};
	static constexpr std::array<std::uint8_t, 13> BoardFloat{
		0x12, 8, 0, 0x15, 0, 0, 0x29, 0x15, 4, 0, 0x2B, 0x2F, 0x7F};
	static constexpr std::array<std::uint8_t, 21> Branch{
		0x10, 12, 0, 0x41, 12, 0, 0x12, 4, 0, 0x03, 0, 0, 0x20, 0x41, 0x20, 0x40, 2, 0, 0x01, 0, 0x7F};
	switch (Workload)
	{
		case EConditionBatchWorkload::LiteralBool:
			return std::as_bytes(std::span{Literal});
		case EConditionBatchWorkload::BlackboardBool:
			return std::as_bytes(std::span{BoardBool});
		case EConditionBatchWorkload::BlackboardFloat:
			return std::as_bytes(std::span{BoardFloat});
		case EConditionBatchWorkload::ShortCircuit:
			return std::as_bytes(std::span{Branch});
	}
	return {};
}
}
