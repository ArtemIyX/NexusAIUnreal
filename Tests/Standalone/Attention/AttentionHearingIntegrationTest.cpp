#include "AttentionFixture.h"
#include "AttentionHearingHistory.h"

#include <array>
#include <cstdio>
#include <functional>
#include <thread>
#include <vector>

namespace Nexus::Attention::Tests
{
class FAttentionHearingIntegrationTest
{
public:
	[[nodiscard]] static bool Run();

private:
	static constexpr std::size_t MaxWorkers = 8;
	static constexpr std::size_t HistogramBins = 12;
	static constexpr FAttentionTimeUs BinWidthUs = 100'000;
	using FRecords = std::array<FAttentionHearingObservation, FAttentionHearingHistory::WorkCount>;
	using FWorkerRecords = std::vector<FAttentionHearingObservation>;
	using FHistogram = std::array<std::size_t, HistogramBins>;

	[[nodiscard]] static bool VerifySerial(const FAttentionHearingHistory& History, FRecords& Serial);
	[[nodiscard]] static bool VerifyWorkers(
		const FAttentionHearingHistory& History, const FRecords& Serial, std::size_t WorkerCount);
	static void RunWorker(const FAttentionHearingHistory& History, std::span<const std::size_t> Indices,
		FWorkerRecords& Completed, bool& bIsOk);
	[[nodiscard]] static bool VerifyHistograms(const FRecords& Rows);
	static void PrintHistogram(const char* Path, const FHistogram& Counts);
};

bool FAttentionHearingIntegrationTest::VerifySerial(const FAttentionHearingHistory& History, FRecords& Serial)
{
	for (std::size_t Index = 0; Index < Serial.size(); ++Index)
	{
		if (!FAttentionFixture::Check(History.Run(Index, Serial[Index], false) && History.Verify(Serial[Index]),
				"real hearing result matches reference scenario, physical arrival, and exact scheduled release"))
		{
			std::fprintf(stderr, "scenario work index: %zu\n", Index);
			return false;
		}
		FAttentionHearingObservation Mirrored;
		if (!FAttentionFixture::Check(History.Run(Index, Mirrored, true) && Mirrored == Serial[Index],
				"mirrored ground truth has no impact given the same supplied sensory estimate"))
		{
			return false;
		}
	}
	return true;
}

void FAttentionHearingIntegrationTest::RunWorker(const FAttentionHearingHistory& History,
	const std::span<const std::size_t> Indices, FWorkerRecords& Completed, bool& bIsOk)
{
	for (const std::size_t Index : Indices)
	{
		FAttentionHearingObservation Output;
		if (!History.Run(Index, Output, false))
		{
			bIsOk = false;
			return;
		}
		Completed.push_back(Output);
	}
	bIsOk = true;
}

bool FAttentionHearingIntegrationTest::VerifyWorkers(
	const FAttentionHearingHistory& History, const FRecords& Serial, const std::size_t WorkerCount)
{
	std::array<std::vector<std::size_t>, MaxWorkers> Inputs;
	std::array<FWorkerRecords, MaxWorkers> Completed;
	std::array<bool, MaxWorkers> Results{};
	// On early exit, jthreads join before their captured inputs and results are destroyed.
	std::array<std::jthread, MaxWorkers> Workers;
	for (std::size_t Index = Serial.size(); Index > 0; --Index)
	{
		Inputs[(Index - 1U) % WorkerCount].push_back(Index - 1U);
	}
	for (std::size_t Worker = 0; Worker < WorkerCount; ++Worker)
	{
		Completed[Worker].reserve(Inputs[Worker].size());
		Workers[Worker] = std::jthread(RunWorker, std::cref(History), std::span<const std::size_t>(Inputs[Worker]),
			std::ref(Completed[Worker]), std::ref(Results[Worker]));
	}
	FRecords Merged{};
	for (std::size_t Remaining = WorkerCount; Remaining > 0; --Remaining)
	{
		const std::size_t Worker = Remaining - 1;
		Workers[Worker].join();
		if (!FAttentionFixture::Check(Results[Worker], "parallel worker successfully simulated its frozen partition"))
		{
			return false;
		}
		for (const FAttentionHearingObservation& Row : Completed[Worker])
		{
			Merged[Row.WorkIndex] = Row;
		}
	}
	return FAttentionFixture::Check(Merged == Serial, "reverse submission and join order match the serial replay");
}

bool FAttentionHearingIntegrationTest::VerifyHistograms(const FRecords& Rows)
{
	FHistogram Reflex{};
	FHistogram Cognitive{};
	std::size_t ReflexTotal = 0;
	std::size_t CognitiveTotal = 0;
	for (const FAttentionHearingObservation& Row : Rows)
	{
		if (Row.Reflex)
		{
			const std::size_t Index = (Row.ReflexDeliveredUs - Row.ArrivalUs) / BinWidthUs;
			if (Index >= Reflex.size())
			{
				return false;
			}
			++Reflex[Index];
			++ReflexTotal;
		}
		if (Row.Cognitive)
		{
			const std::size_t Index = (Row.CognitiveDeliveredUs - Row.ArrivalUs) / BinWidthUs;
			if (Index >= Cognitive.size())
			{
				return false;
			}
			++Cognitive[Index];
			++CognitiveTotal;
		}
	}
	for (std::size_t Seed = 0; Seed < FAttentionHearingHistory::Seeds; ++Seed)
	{
		const std::size_t Base = Seed * FAttentionHearingHistory::ScenarioCount;
		const FAttentionHearingObservation& Primed = Rows[Base + FAttentionHearingHistory::PrimedScenario];
		const FAttentionHearingObservation& Unprimed = Rows[Base + FAttentionHearingHistory::UnprimedScenario];
		if (!FAttentionFixture::Check(
				Primed.ArrivalUs == Unprimed.ArrivalUs && Primed.CognitiveDeliveredUs < Unprimed.CognitiveDeliveredUs,
				"forward priming advances cognitive delivery at the same acoustic arrival"))
		{
			return false;
		}
	}
	PrintHistogram("reflex", Reflex);
	PrintHistogram("cognitive", Cognitive);
	constexpr std::size_t ResponsesPerSeed = 4;
	return FAttentionFixture::Check(ReflexTotal == FAttentionHearingHistory::Seeds * ResponsesPerSeed
										&& CognitiveTotal == FAttentionHearingHistory::Seeds * ResponsesPerSeed,
		"32 fixed seeds span all expected responses");
}

void FAttentionHearingIntegrationTest::PrintHistogram(const char* const Path, const FHistogram& Counts)
{
	for (std::size_t Index = 0; Index < Counts.size(); ++Index)
	{
		if (Counts[Index] != 0)
		{
			std::printf("%s latency [%zu,%zu) us: %zu\n", Path, Index * static_cast<std::size_t>(BinWidthUs),
				(Index + 1) * static_cast<std::size_t>(BinWidthUs), Counts[Index]);
		}
	}
}

bool FAttentionHearingIntegrationTest::Run()
{
	FAttentionHearingHistory History;
	FRecords Serial{};
	if (!FAttentionFixture::Check(History.Prepare(), "prepare independent portable hearing and attention")
		|| !VerifySerial(History, Serial) || !VerifyHistograms(Serial))
	{
		return false;
	}
	constexpr std::array<std::size_t, 4> Workers{1, 2, 4, 8};
	for (const std::size_t Count : Workers)
	{
		if (!VerifyWorkers(History, Serial, Count))
		{
			return false;
		}
	}
	return true;
}
}

int main()
{
	return Nexus::Attention::Tests::FAttentionHearingIntegrationTest::Run() ? 0 : 1;
}
