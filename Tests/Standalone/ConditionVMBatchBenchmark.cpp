#include "ConditionBatchFixture.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <span>
#include <type_traits>
#include <vector>

namespace Nexus::ConditionVM::Tests
{
class FConditionVMBatchBenchmark
{
public:
	[[nodiscard]] static bool Run();

private:
	using FClock = std::chrono::steady_clock;
	static constexpr std::size_t Samples = 31;
	static constexpr std::size_t P95Index = (Samples * 95 + 99) / 100 - 1;
	static constexpr std::size_t TargetValues = 65536;
	static constexpr std::array<std::size_t, 4> Counts{1, 8, 65, 1024};

	template <typename T> [[nodiscard]] static bool RunCase(const char* Name, EConditionBatchWorkload Workload);

	template <typename T>
	[[nodiscard]] static bool RunCount(const FConditionBatchFixture& Fixture, const char* Name, std::size_t Count);

	template <typename T>
	[[nodiscard]] static bool Check(const FConditionProgram& Program, std::span<const FConditionContext> Contexts,
		std::span<const FConditionBatchLane<T>> Lanes);

	template <typename T>
	[[nodiscard]] static bool Sample(const FConditionProgram& Program, std::span<const FConditionContext> Contexts,
		std::span<FConditionBatchLane<T>> Lanes, std::size_t Calls, double& OutTime, std::uint64_t& OutChecksum);

	template <typename T> [[nodiscard]] static std::uint32_t Bits(T Value) noexcept;
};

template <typename T> std::uint32_t FConditionVMBatchBenchmark::Bits(const T Value) noexcept
{
	if constexpr (std::is_same_v<T, bool>)
	{
		return static_cast<std::uint32_t>(Value);
	}
	else
	{
		return std::bit_cast<std::uint32_t>(Value);
	}
}

template <typename T>
bool FConditionVMBatchBenchmark::Check(const FConditionProgram& Program,
	const std::span<const FConditionContext> Contexts, const std::span<const FConditionBatchLane<T>> Lanes)
{
	for (std::size_t Index = 0; Index < Contexts.size(); ++Index)
	{
		T Scalar{};
		const FConditionEvalDiagnostic Result = Program.Evaluate(Contexts[Index], Scalar);
		if (Result.Error != EConditionEvalError::None || Lanes[Index].Diagnostic.Error != Result.Error
			|| Bits(Scalar) != Bits(Lanes[Index].Value))
		{
			return false;
		}
	}
	return true;
}

template <typename T>
bool FConditionVMBatchBenchmark::Sample(const FConditionProgram& Program,
	const std::span<const FConditionContext> Contexts, const std::span<FConditionBatchLane<T>> Lanes,
	const std::size_t Calls, double& OutTime, std::uint64_t& OutChecksum)
{
	OutChecksum = 0;
	std::size_t LaneIndex = 0;
	const FClock::time_point Start = FClock::now();
	for (std::size_t Call = 0; Call < Calls; ++Call)
	{
		if (!Program.EvaluateBatch(Contexts, Lanes))
		{
			return false;
		}
		OutChecksum += Bits(Lanes[LaneIndex].Value);
		++LaneIndex;
		if (LaneIndex == Lanes.size())
		{
			LaneIndex = 0;
		}
	}
	const double Nanoseconds = std::chrono::duration<double, std::nano>(FClock::now() - Start).count();
	OutTime = Nanoseconds / static_cast<double>(Calls * Contexts.size());
	return true;
}

template <typename T>
bool FConditionVMBatchBenchmark::RunCount(
	const FConditionBatchFixture& Fixture, const char* const Name, const std::size_t Count)
{
	const FConditionProgram& Program = Fixture.GetProgram();
	const std::span<const FConditionContext> Contexts = Fixture.GetContexts().first(Count);
	std::vector<FConditionBatchLane<T>> Buffer(Count);
	const std::span<FConditionBatchLane<T>> Results{Buffer};
	const std::size_t Calls = TargetValues / Count;
	double WarmupTime = 0;
	std::uint64_t ReferenceChecksum = 0;
	if (!Sample(Program, Contexts, Results, Calls, WarmupTime, ReferenceChecksum)
		|| !Check<T>(Program, Contexts, Results))
	{
		return false;
	}

	std::array<double, Samples> Times{};
	for (double& Time : Times)
	{
		std::uint64_t Checksum = 0;
		if (!Sample(Program, Contexts, Results, Calls, Time, Checksum) || Checksum != ReferenceChecksum
			|| !Check<T>(Program, Contexts, Results))
		{
			return false;
		}
	}

	std::sort(Times.begin(), Times.end());
	std::printf("%s,%zu,%zu,%zu,%u,%zu,%u,%.4f,%.4f,%llu\n", Name, Count, Samples, Calls * Count,
		static_cast<unsigned>(Program.GetInstructionCount()), Program.GetPreparedStorageBytes(),
		static_cast<unsigned>(Program.CanUseBatchSimd()), Times[Samples / 2], Times[P95Index],
		static_cast<unsigned long long>(ReferenceChecksum));
	return true;
}

template <typename T>
bool FConditionVMBatchBenchmark::RunCase(const char* const Name, const EConditionBatchWorkload Workload)
{
	FConditionBatchFixture Fixture;
	if (!Fixture.Prepare(Workload, Counts.back()))
	{
		std::fprintf(stderr, "Fixture preparation failed for %s\n", Name);
		return false;
	}
	for (const std::size_t Count : Counts)
	{
		if (!RunCount<T>(Fixture, Name, Count))
		{
			std::fprintf(stderr, "Benchmark failed for %s with %zu lanes\n", Name, Count);
			return false;
		}
	}
	return true;
}

bool FConditionVMBatchBenchmark::Run()
{
	std::puts(
		"workload,lanes,samples,values_per_sample,instructions,prepared_bytes,simd_capable,median_ns,p95_ns,checksum");
	return RunCase<bool>("literal_bool", EConditionBatchWorkload::LiteralBool)
		&& RunCase<bool>("blackboard_bool", EConditionBatchWorkload::BlackboardBool)
		&& RunCase<float>("blackboard_float", EConditionBatchWorkload::BlackboardFloat)
		&& RunCase<bool>("short_circuit", EConditionBatchWorkload::ShortCircuit);
}
}

int main()
{
	return Nexus::ConditionVM::Tests::FConditionVMBatchBenchmark::Run() ? EXIT_SUCCESS : EXIT_FAILURE;
}
