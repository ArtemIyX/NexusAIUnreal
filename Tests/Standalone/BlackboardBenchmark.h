#pragma once

#include "BlackboardBenchmarkSlot.h"
#include "Blackboard/BlackboardLayout.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace Nexus::Blackboard::Tests
{
class FBlackboardBenchmark
{
public:
	[[nodiscard]] bool Run();

private:
	using FClock = std::chrono::steady_clock;
	using FChecksum = std::uint64_t;
	static constexpr std::size_t SampleCount = 41;
	static constexpr std::size_t P95Index = (SampleCount * 95 + 99) / 100 - 1;
	static constexpr std::size_t TargetVisits = 120000;
	static constexpr std::size_t PreparationsPerSample = 32;
	static constexpr std::size_t IntegerKeys = 16;
	static constexpr std::size_t FloatKeys = 8;
	static constexpr FBlackboardWriterId Producer = 1;
	static constexpr std::string_view ScoredKey = "Score";
	static constexpr std::array<std::size_t, 3> BoardCounts{1, 100, 1000};
	static constexpr std::array<std::string_view, 32> Names{
		"Ammo",
		"Armor",
		"Count",
		"Energy",
		"Health",
		"Index",
		"Job",
		"Level",
		"Mode",
		"Order",
		"Rank",
		"Role",
		ScoredKey,
		"Sense",
		"Target",
		"Team",
		"Depth",
		"Distance",
		"Height",
		"Morale",
		"Priority",
		"Range",
		"Speed",
		"Weight",
		"Active",
		"Available",
		"Busy",
		"Hidden",
		"Moving",
		"Ready",
		"Visible",
		"Waiting",
	};
	using FSchema = std::array<FBlackboardKeyDefinition, Names.size()>;
	using FSamples = std::array<double, SampleCount>;

	[[nodiscard]] static FSchema MakeSchema();
	[[nodiscard]] static double ElapsedPerOperation(FClock::time_point Start, std::size_t Operations);
	void Report(const char* Workload, std::size_t Operations, FSamples& Samples, FChecksum Checksum) const;

	[[nodiscard]] bool Prepare(const FBlackboardLayoutDefinition& Definition);
	[[nodiscard]] bool MeasurePreparation(const FBlackboardLayoutDefinition& Definition) const;
	[[nodiscard]] bool MeasureLookup() const;
	[[nodiscard]] bool SetUpBoards(std::size_t Count);
	[[nodiscard]] bool InitializeBoards();
	[[nodiscard]] bool SeedBoards();
	[[nodiscard]] bool MeasureInitialization();
	[[nodiscard]] bool MeasureAccess(bool bIsMixed);
	[[nodiscard]] bool MeasurePair(bool bIsMixed, bool bIsCheckedFirst, double& CheckedSample, double& DirectSample);
	[[nodiscard]] bool TimeChecked(bool bIsMixed, double& Sample, FChecksum& Checksum);
	[[nodiscard]] FChecksum TimeDirect(bool bIsMixed, double& Sample) const;
	[[nodiscard]] std::size_t GetOperationsPerSample(bool bIsMixed) const;

	FBlackboardLayout Layout;
	TBlackboardKey<std::int32_t> Key;
	std::vector<FBlackboardBenchmarkSlot> Slots;
	std::vector<std::byte> CheckedBytes;
	std::vector<std::byte> DirectBytes;
	FBlackboardOffset Offset = 0;
	std::size_t LogicalMetadataBytes = 0;
	std::size_t Rounds = 0;
	FChecksum MatchedChecksum = 0;
};
}
