#pragma once

#include "Blackboard/BlackboardLayout.h"
#include "ConditionVM/ConditionProgram.h"
#include "ConditionVMBenchmarkInputs.h"
#include "ConditionVMBenchmarkMeasurement.h"
#include "ConditionVMBenchmarkWorkload.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace Nexus::ConditionVM::Tests
{
class FConditionVMBenchmark
{
public:
	[[nodiscard]] bool Run();

private:
	using FClock = std::chrono::steady_clock;
	using FChecksum = std::uint64_t;
	static constexpr std::size_t SampleCount = 41;
	static constexpr std::size_t P95Index = (SampleCount * 95 + 99) / 100 - 1;
	static constexpr std::size_t PreparationsPerSample = 32;
	static constexpr std::size_t EvaluationsPerSample = 30000;
	static constexpr std::size_t TraceCapacity = 16;
	static constexpr std::size_t DirectMode = 0;
	static constexpr std::size_t VmMode = 1;
	static constexpr std::size_t TracedMode = 2;
	static constexpr std::array<const char*, 3> Modes{"direct", "vm", "traced"};
	static constexpr std::size_t PrepareMode = Modes.size();
	using FSamples = std::array<double, SampleCount>;
	using FTrace = std::array<FConditionTraceEntry, TraceCapacity>;
	template <typename T> using FDirect = EConditionEvalError (*)(const FConditionVMBenchmarkInputs&, T&) noexcept;

	[[nodiscard]] bool SetUpBoards();
	[[nodiscard]] bool MeasureBool(const FConditionVMBenchmarkWorkload& Workload, FDirect<bool> Direct) const;
	[[nodiscard]] bool MeasureFloat(const FConditionVMBenchmarkWorkload& Workload, FDirect<float> Direct) const;

	template <typename T>
	[[nodiscard]] bool Measure(const FConditionVMBenchmarkWorkload& Workload, FDirect<T> Direct) const;
	template <typename T>
	[[nodiscard]] static bool CheckParity(const FConditionVMBenchmarkWorkload& Workload,
		const FConditionProgram& Program, const FConditionVMBenchmarkInputs& Inputs, FDirect<T> Direct,
		FChecksum& OutChecksum);
	[[nodiscard]] static bool MeasurePrepare(
		const FConditionVMBenchmarkWorkload& Workload, const FConditionProgram& Program);
	template <typename T>
	[[nodiscard]] static FConditionVMBenchmarkMeasurement TimeDirect(
		const FConditionVMBenchmarkInputs& Inputs, FDirect<T> Direct);
	template <typename T, bool bIsTraced>
	[[nodiscard]] static FConditionVMBenchmarkMeasurement TimeVm(const FConditionProgram& Program,
		const FConditionVMBenchmarkInputs& Inputs, FConditionInstructionIndex ExpectedSteps);

	[[nodiscard]] static bool CheckTrace(const FConditionProgram& Program, const FConditionTraceResult& Result,
		const FTrace& Entries, FConditionInstructionIndex ExpectedSteps);
	[[nodiscard]] static double ElapsedPerCall(FClock::time_point Start, std::size_t Iterations);
	[[nodiscard]] static std::uint32_t ValueBits(bool Value) noexcept;
	[[nodiscard]] static std::uint32_t ValueBits(float Value) noexcept;
	static void Report(const FConditionVMBenchmarkWorkload& Workload, const FConditionProgram& Program,
		std::size_t Mode, FSamples& Samples, FChecksum Checksum);

	Blackboard::FBlackboardLayout AgentLayout;
	Blackboard::FBlackboardLayout SquadLayout;
	std::array<std::byte, Blackboard::FBlackboardAbi::StrideAlignment> AgentBytes{};
	std::array<std::byte, Blackboard::FBlackboardAbi::StrideAlignment> SquadBytes{};
	FConditionVMBenchmarkInputs Inputs;
};
}
