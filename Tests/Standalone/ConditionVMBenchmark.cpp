#include "ConditionVMBenchmark.h"

#include "Blackboard/BlackboardBoard.h"
#include "ConditionVMBenchmarkBaseline.h"

#include <bit>
#include <cfenv>
#include <cstdio>

namespace Nexus::ConditionVM::Tests
{
bool FConditionVMBenchmark::SetUpBoards()
{
	using namespace Blackboard;
	constexpr FBlackboardWriterId Producer = 1;
	constexpr std::array<FBlackboardKeyDefinition, 2> AgentKeys{{
		{"Ready", EBlackboardValueType::Bool, true, Producer},
		{"Weight", EBlackboardValueType::Float32, 7.0F, Producer},
	}};
	constexpr std::array<FBlackboardKeyDefinition, 2> SquadKeys{{
		{"Ready", EBlackboardValueType::Bool, true, Producer},
		{"Weight", EBlackboardValueType::Float32, 6.0F, Producer},
	}};
	FBlackboardBoard Agent;
	FBlackboardBoard Squad;
	if (AgentLayout.Prepare({EBlackboardKind::Agent, AgentKeys}).Error != EBlackboardLayoutError::None
		|| SquadLayout.Prepare({EBlackboardKind::Squad, SquadKeys}).Error != EBlackboardLayoutError::None
		|| Agent.Initialize(AgentLayout, AgentBytes) != EBlackboardAccessError::None
		|| Squad.Initialize(SquadLayout, SquadBytes) != EBlackboardAccessError::None
		|| AgentLayout.Resolve("Ready", Inputs.AgentFlag) != EBlackboardAccessError::None
		|| SquadLayout.Resolve("Ready", Inputs.SquadFlag) != EBlackboardAccessError::None
		|| AgentLayout.Resolve("Weight", Inputs.AgentWeight) != EBlackboardAccessError::None
		|| SquadLayout.Resolve("Weight", Inputs.SquadWeight) != EBlackboardAccessError::None)
	{
		return false;
	}
	Inputs.Context = {Agent.GetView(), Squad.GetView()};
	Inputs.Layouts = {&AgentLayout, &SquadLayout};
	return true;
}

bool FConditionVMBenchmark::Run()
{
	if (std::fesetenv(FE_DFL_ENV) != 0 || std::fegetround() != FE_TONEAREST)
	{
		return false;
	}
	const volatile float Subnormal = std::bit_cast<float>(std::uint32_t{1});
	if (std::bit_cast<std::uint32_t>(Subnormal + Subnormal) != 2 || !SetUpBoards())
	{
		return false;
	}
	constexpr std::array<std::uint8_t, 8> Literal{0x01, 1, 0x01, 0, 0x31, 0x32, 0x32, 0x7F};
	constexpr std::array<std::uint8_t, 14> BoolBoards{0x10, 4, 0, 0x13, 4, 0, 0x30, 0x33, 1, 0, 0, 0, 0x30, 0x7F};
	constexpr std::array<std::uint8_t, 15> FloatBoards{
		0x12, 0, 0, 0x15, 0, 0, 0x29, 0x03, 0, 0, 0, 0x40, 0x2B, 0x2F, 0x7F};
	constexpr std::array<std::uint8_t, 21> Guard{
		0x33, 1, 0, 0, 0, 0x41, 10, 0, 0x12, 0, 0, 0x15, 0, 0, 0x22, 0x40, 2, 0, 0x01, 0, 0x7F};
	const Blackboard::FBlackboardLayoutHash AgentHash = AgentLayout.GetHash();
	const Blackboard::FBlackboardLayoutHash SquadHash = SquadLayout.GetHash();
	const FConditionProgramDefinition BoolInputs{
		FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{BoolBoards}), AgentHash, SquadHash};
	const FConditionProgramDefinition FloatInputs{FConditionAbi::Version, EConditionResultKind::Float32,
		std::as_bytes(std::span{FloatBoards}), AgentHash, SquadHash};
	const FConditionProgramDefinition ShortCircuit{
		FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{Guard}), AgentHash, SquadHash};

	std::puts(
		"workload,mode,samples,calls_per_sample,decoded_steps,executed_steps,trace_capacity,prepared_bytes,median_ns,p95_ns,checksum");
	using FBaseline = FConditionVMBenchmarkBaseline;
	constexpr FConditionEventMask Requested = 1;
	return MeasureBool(
			   {"literal_bool", {FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{Literal})},
				   {}, 0, 6},
			   FBaseline::LiteralBool)
		&& MeasureBool({"boards_bool", BoolInputs, Inputs.Layouts, Requested, 6}, FBaseline::BoardsBool)
		&& MeasureFloat({"boards_float", FloatInputs, Inputs.Layouts, 0, 7}, FBaseline::BoardsFloat)
		&& MeasureBool({"short_circuit_taken", ShortCircuit, Inputs.Layouts, 0, 4}, FBaseline::ShortCircuit)
		&& MeasureBool({"short_circuit_untaken", ShortCircuit, Inputs.Layouts, Requested, 7}, FBaseline::ShortCircuit);
}
}

int main()
{
	Nexus::ConditionVM::Tests::FConditionVMBenchmark Benchmark;
	if (!Benchmark.Run())
	{
		std::fputs("Condition VM benchmark failed its environment, setup, or parity checks\n", stderr);
		return 1;
	}
	return 0;
}
