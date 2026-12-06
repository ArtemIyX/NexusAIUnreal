#include "Blackboard/BlackboardBoard.h"
#include "Blackboard/BlackboardLayout.h"
#include "Blackboard/Data/Structs/BlackboardInt32Batch.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

namespace Nexus::Blackboard::Tests
{
class FBlackboardBatchBenchmark
{
public:
	[[nodiscard]] bool Run();

private:
	using FClock = std::chrono::steady_clock;
	static constexpr std::size_t KeyCount = 28;
	static constexpr std::size_t Samples = 41;
	static constexpr std::size_t P95Index = (Samples * 95 + 99) / 100 - 1;
	static constexpr std::size_t TargetValues = 200000;
	static constexpr FBlackboardWriterId Producer = 1;
	static constexpr EBlackboardAccessError Ok = EBlackboardAccessError::None;
	static constexpr std::array<std::size_t, 6> BoardCounts{1, 16, 25, 100, 1000, 10000};

	[[nodiscard]] bool Prepare();
	[[nodiscard]] bool Fill(std::span<std::byte> Pool, std::span<std::int32_t> Expected) const;
	[[nodiscard]] bool RunCount(std::size_t Count) const;
	[[nodiscard]] bool Sample(const FBlackboardInt32Batch& Batch, std::size_t Rounds, double& OutTime) const;

	FBlackboardLayout Layout;
	TBlackboardKey<std::int32_t> Key;
};

bool FBlackboardBatchBenchmark::Prepare()
{
	std::array<std::string, KeyCount> Names;
	std::array<FBlackboardKeyDefinition, KeyCount> Keys{};
	for (std::size_t Index = 0; Index < KeyCount; ++Index)
	{
		Names[Index] = "Key" + std::to_string(Index);
		Keys[Index] = {Names[Index], EBlackboardValueType::Int32, std::int32_t{0}, Producer};
	}
	return Layout.Prepare({EBlackboardKind::Agent, Keys}).Error == EBlackboardLayoutError::None
		&& Layout.Resolve(Names[1], Key) == Ok;
}

bool FBlackboardBatchBenchmark::Fill(const std::span<std::byte> Pool, const std::span<std::int32_t> Expected) const
{
	const FBlackboardSize Stride = Layout.GetStride();
	for (std::size_t Index = 0; Index < Expected.size(); ++Index)
	{
		Expected[Index] = static_cast<std::int32_t>(Index) - static_cast<std::int32_t>(Expected.size() / 2);
		FBlackboardBoard Board;
		std::int32_t ReadBack = 0;
		if (Board.Initialize(Layout, Pool.subspan(Index * Stride, Stride)) != Ok
			|| Board.Write(Key, Producer, Expected[Index]) != Ok || Board.GetView().Read(Key, ReadBack) != Ok
			|| ReadBack != Expected[Index])
		{
			return false;
		}
	}
	return true;
}

bool FBlackboardBatchBenchmark::Sample(
	const FBlackboardInt32Batch& Batch, const std::size_t Rounds, double& OutTime) const
{
	const FClock::time_point Start = FClock::now();
	for (std::size_t Round = 0; Round < Rounds; ++Round)
	{
		if (FBlackboardView::ReadInt32Batch(Layout, Batch) != Ok)
		{
			return false;
		}
	}
	const double Nanoseconds = std::chrono::duration<double, std::nano>(FClock::now() - Start).count();
	OutTime = Nanoseconds / static_cast<double>(Rounds * Batch.Output.size());
	return true;
}

bool FBlackboardBatchBenchmark::RunCount(const std::size_t Count) const
{
	std::vector<std::byte> Pool(Count * Layout.GetStride());
	std::vector<std::int32_t> Expected(Count);
	std::vector<std::int32_t> Output(Count);
	if (!Fill(Pool, Expected))
	{
		return false;
	}

	const FBlackboardInt32Batch Batch{Key, Pool, Output};
	double Warmup = 0;
	const std::size_t Rounds = TargetValues / Count;
	if (!Sample(Batch, Rounds, Warmup) || Output != Expected)
	{
		return false;
	}

	std::array<double, Samples> Times{};
	for (double& Time : Times)
	{
		if (!Sample(Batch, Rounds, Time) || Output != Expected)
		{
			return false;
		}
	}

	std::sort(Times.begin(), Times.end());
	std::printf("%zu,%u,%zu,%zu,%.4f,%.4f\n", Count, static_cast<unsigned>(Layout.GetStride()), Samples, Rounds * Count,
		Times[Samples / 2], Times[P95Index]);
	return true;
}

bool FBlackboardBatchBenchmark::Run()
{
	if (!Prepare())
	{
		return false;
	}
	std::puts("boards,stride_bytes,samples,values_per_sample,median_ns,p95_ns");
	for (const std::size_t Count : BoardCounts)
	{
		if (!RunCount(Count))
		{
			std::fprintf(stderr, "Batch benchmark failed at %zu boards\n", Count);
			return false;
		}
	}
	return true;
}
}

int main()
{
	Nexus::Blackboard::Tests::FBlackboardBatchBenchmark Benchmark;
	return Benchmark.Run() ? 0 : 1;
}
