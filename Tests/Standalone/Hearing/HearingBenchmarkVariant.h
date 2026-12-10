#pragma once

#include "HearingBenchmarkCounts.h"
#include "HearingBenchmarkStage.h"
#include "HearingFixtureHost.h"
#include "HearingListenerSnapshot.h"
#include "HearingTerrainGrid.h"
#include "Hearing/Data/Structs/HearingPropagationResult.h"

#include <array>
#include <chrono>
#include <span>
#include <string_view>
#include <vector>

namespace Nexus::Hearing::Tests
{
class FHearingBenchmarkVariant
{
public:
	static constexpr std::size_t Samples = 101;
	static constexpr std::string_view Scalar = "linear-raw";
	static constexpr std::string_view Cached = "bucket-cached";
	static constexpr std::string_view Certified = "bucket-certified";

	explicit FHearingBenchmarkVariant(std::string_view Label);
	[[nodiscard]] bool Prepare(const FHearingTerrainConfig& Config, std::span<const FHearingTerrainProfile> Profiles,
		std::span<const FHearingListener> Listeners, std::size_t Sample);
	[[nodiscard]] bool Sample(const FHearing& Hearing, std::span<const FHearingOwnedSound> Sounds, std::size_t Index);
	[[nodiscard]] bool Equals(const FHearingBenchmarkVariant& ScalarVariant) const noexcept;
	void CompareResolution(const FHearingBenchmarkVariant& Fine) noexcept;
	void Report(std::string_view Scene, double CellSizeM) const;

private:
	using FClock = std::chrono::steady_clock;
	using FTimes = std::array<double, Samples>;
	static constexpr double Unmeasured = -1.0;
	static constexpr std::size_t Stages = static_cast<std::size_t>(EHearingBenchmarkStage::Count);

	void Record(EHearingBenchmarkStage Stage, std::size_t Index, FClock::time_point Start) noexcept;
	void Accumulate(const FHearingQueryStats& Query, const FHearingEvaluationStats& Counts) noexcept;
	void RecordOutcomes(std::size_t SoundCount) noexcept;
	[[nodiscard]] static bool IsUnmeasured(double Value) noexcept;
	[[nodiscard]] static double Percentile(std::span<const double> Sorted, std::size_t Rank) noexcept;
	[[nodiscard]] static bool IsAboveDiagnosticThreshold(const FHearingPropagationResult& Result) noexcept;

	std::string_view Label;
	bool bIsOptimized = false;
	bool bUseCertificate = false;
	FHearingTerrainGrid Terrain;
	FHearingListenerSnapshot Snapshot;
	FHearingFixtureHost Host;
	std::vector<FHearingPropagationResult> Results;
	std::array<FTimes, Stages> Times{};
	std::uint64_t LookupHash = 0;
	FHearingBenchmarkCounts Totals;
	std::size_t ResultCount = 0;
	EHearingFixtureStatus Outcome = EHearingFixtureStatus::Ok;
};
}
