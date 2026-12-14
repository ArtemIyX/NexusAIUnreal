#include "ConditionVMBenchmark.h"

#include <bit>
#include <cstdio>
#include <variant>

namespace Nexus::ConditionVM::Tests
{
bool FConditionVMBenchmark::MeasureBool(const FConditionVMBenchmarkWorkload& Workload, const FDirect<bool> Direct) const
{
	return Measure(Workload, Direct);
}

bool FConditionVMBenchmark::MeasureFloat(
	const FConditionVMBenchmarkWorkload& Workload, const FDirect<float> Direct) const
{
	return Measure(Workload, Direct);
}

template <typename T>
bool FConditionVMBenchmark::Measure(const FConditionVMBenchmarkWorkload& Workload, const FDirect<T> Direct) const
{
	FConditionProgram Program;
	if (Program.Prepare(Workload.Definition, Workload.Bindings).Error != EConditionPrepareError::None)
	{
		std::fprintf(stderr, "Preparation failed for %s\n", Workload.Name);
		return false;
	}
	FConditionVMBenchmarkInputs WorkloadInputs = Inputs;
	WorkloadInputs.Context.PendingEvents = Workload.PendingEvents;
	if (Workload.Bindings.Agent == nullptr && Workload.Bindings.Squad == nullptr)
	{
		WorkloadInputs.Context = {};
	}
	const std::array<std::byte, Blackboard::FBlackboardAbi::StrideAlignment> AgentBefore = AgentBytes;
	const std::array<std::byte, Blackboard::FBlackboardAbi::StrideAlignment> SquadBefore = SquadBytes;
	FChecksum ExpectedChecksum = 0;
	if (!CheckParity(Workload, Program, WorkloadInputs, Direct, ExpectedChecksum) || !MeasurePrepare(Workload, Program))
	{
		std::fprintf(stderr, "Parity or preparation sampling failed for %s\n", Workload.Name);
		return false;
	}
	std::array<FSamples, Modes.size()> Times{};
	for (std::size_t Index = 0; Index < SampleCount; ++Index)
	{
		for (std::size_t Position = 0; Position < Modes.size(); ++Position)
		{
			const std::size_t Mode = (Index + Position) % Modes.size();
			FConditionVMBenchmarkMeasurement Measurement;
			switch (Mode)
			{
				case DirectMode:
					Measurement = TimeDirect(WorkloadInputs, Direct);
					break;
				case VmMode:
					Measurement = TimeVm<T, false>(Program, WorkloadInputs, Workload.ExpectedSteps);
					break;
				case TracedMode:
					Measurement = TimeVm<T, true>(Program, WorkloadInputs, Workload.ExpectedSteps);
					break;
			}
			if (Measurement.Nanoseconds <= 0.0 || Measurement.Checksum != ExpectedChecksum)
			{
				std::fprintf(stderr, "Timing or checksum failed for %s/%s\n", Workload.Name, Modes[Mode]);
				return false;
			}
			Times[Mode][Index] = Measurement.Nanoseconds;
		}
	}
	for (std::size_t Mode = 0; Mode < Modes.size(); ++Mode)
	{
		Report(Workload, Program, Mode, Times[Mode], ExpectedChecksum);
	}
	return AgentBytes == AgentBefore && SquadBytes == SquadBefore;
}

template <typename T>
bool FConditionVMBenchmark::CheckParity(const FConditionVMBenchmarkWorkload& Workload, const FConditionProgram& Program,
	const FConditionVMBenchmarkInputs& Inputs, const FDirect<T> Direct, FChecksum& OutChecksum)
{
	T DirectValue{};
	T VmValue{};
	T TracedValue{};
	FTrace Entries{};
	const EConditionEvalError DirectError = Direct(Inputs, DirectValue);
	const FConditionEvalDiagnostic Vm = Program.Evaluate(Inputs.Context, VmValue);
	const FConditionTraceResult Traced = Program.EvaluateTraced(Inputs.Context, TracedValue, Entries);
	if (DirectError != EConditionEvalError::None || Vm.Error != DirectError || Traced.Diagnostic.Error != DirectError
		|| ValueBits(DirectValue) != ValueBits(VmValue) || ValueBits(DirectValue) != ValueBits(TracedValue)
		|| !CheckTrace(Program, Traced, Entries, Workload.ExpectedSteps))
	{
		return false;
	}
	const T* const Returned = std::get_if<T>(&Entries[Traced.Written - 1].Value);
	if (Returned == nullptr || ValueBits(*Returned) != ValueBits(DirectValue))
	{
		return false;
	}
	OutChecksum = static_cast<FChecksum>(EvaluationsPerSample) * ValueBits(DirectValue);
	return true;
}

bool FConditionVMBenchmark::CheckTrace(const FConditionProgram& Program, const FConditionTraceResult& Result,
	const FTrace& Entries, const FConditionInstructionIndex ExpectedSteps)
{
	return ExpectedSteps != 0 && ExpectedSteps <= Entries.size() && ExpectedSteps <= Program.GetInstructionCount()
		&& Result.Executed == ExpectedSteps && Result.Written == ExpectedSteps && !Result.bIsTruncated
		&& Entries[Result.Written - 1].Opcode == EConditionOpcode::Return;
}

bool FConditionVMBenchmark::MeasurePrepare(
	const FConditionVMBenchmarkWorkload& Workload, const FConditionProgram& Program)
{
	FSamples Samples{};
	for (double& Sample : Samples)
	{
		std::array<FConditionProgram, PreparationsPerSample> Prepared;
		const FClock::time_point Start = FClock::now();
		for (FConditionProgram& Item : Prepared)
		{
			if (Item.Prepare(Workload.Definition, Workload.Bindings).Error != EConditionPrepareError::None)
			{
				return false;
			}
		}
		Sample = ElapsedPerCall(Start, PreparationsPerSample);
		for (const FConditionProgram& Item : Prepared)
		{
			if (Item.GetInstructionCount() != Program.GetInstructionCount()
				|| Item.GetMaxStackDepth() != Program.GetMaxStackDepth()
				|| Item.GetPreparedStorageBytes() != Program.GetPreparedStorageBytes())
			{
				return false;
			}
		}
	}
	Report(Workload, Program, PrepareMode, Samples, PreparationsPerSample * Program.GetInstructionCount());
	return true;
}

template <typename T>
FConditionVMBenchmarkMeasurement FConditionVMBenchmark::TimeDirect(
	const FConditionVMBenchmarkInputs& Inputs, const FDirect<T> Direct)
{
	FChecksum Checksum = 0;
	T Value{};
	const FClock::time_point Start = FClock::now();
	for (std::size_t Index = 0; Index < EvaluationsPerSample; ++Index)
	{
		if (Direct(Inputs, Value) != EConditionEvalError::None)
		{
			return {};
		}
		Checksum += ValueBits(Value);
	}
	return {ElapsedPerCall(Start, EvaluationsPerSample), Checksum};
}

template <typename T, bool bIsTraced>
FConditionVMBenchmarkMeasurement FConditionVMBenchmark::TimeVm(const FConditionProgram& Program,
	const FConditionVMBenchmarkInputs& Inputs, const FConditionInstructionIndex ExpectedSteps)
{
	FTrace Entries{};
	FConditionTraceResult Trace;
	FChecksum Checksum = 0;
	T Value{};
	const FClock::time_point Start = FClock::now();
	for (std::size_t Index = 0; Index < EvaluationsPerSample; ++Index)
	{
		EConditionEvalError Error;
		if constexpr (bIsTraced)
		{
			Trace = Program.EvaluateTraced(Inputs.Context, Value, Entries);
			Error = Trace.Diagnostic.Error;
		}
		else
		{
			Error = Program.Evaluate(Inputs.Context, Value).Error;
		}
		if (Error != EConditionEvalError::None)
		{
			return {};
		}
		Checksum += ValueBits(Value);
	}
	const double Nanoseconds = ElapsedPerCall(Start, EvaluationsPerSample);
	if constexpr (bIsTraced)
	{
		if (!CheckTrace(Program, Trace, Entries, ExpectedSteps))
		{
			return {};
		}
	}
	return {Nanoseconds, Checksum};
}

double FConditionVMBenchmark::ElapsedPerCall(const FClock::time_point Start, const std::size_t Iterations)
{
	return std::chrono::duration<double, std::nano>(FClock::now() - Start).count() / static_cast<double>(Iterations);
}

std::uint32_t FConditionVMBenchmark::ValueBits(const bool Value) noexcept
{
	return static_cast<std::uint32_t>(Value);
}

std::uint32_t FConditionVMBenchmark::ValueBits(const float Value) noexcept
{
	return std::bit_cast<std::uint32_t>(Value);
}
}
