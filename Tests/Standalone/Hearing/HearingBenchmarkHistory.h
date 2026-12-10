#pragma once

#include "HearingListener.h"
#include "HearingOwnedSound.h"
#include "HearingTerrainConfig.h"
#include "HearingTerrainProfile.h"

#include <random>
#include <span>
#include <string_view>
#include <vector>

namespace Nexus::Hearing::Tests
{
class FHearingBenchmarkHistory
{
public:
	static constexpr std::string_view Plains = "plains";
	static constexpr std::string_view Ridges = "ridges";
	static constexpr std::string_view Crowd = "crowd";
	static constexpr double HalfExtentM = 200.0;
	static constexpr FHearingCount MaxSounds = 16;
	static constexpr FHearingCount PairCap = 3'000;
	static constexpr double DiagnosticReceivedThresholdDb = 45.0;

	explicit FHearingBenchmarkHistory(std::string_view Name);
	void FillSounds(FHearingCount Frame);
	[[nodiscard]] static FHearingTimeUs GetDispatchAvailableUs(FHearingCount Frame) noexcept;
	[[nodiscard]] FHearingTerrainConfig MakeTerrainConfig(double CellSizeM) const noexcept;
	[[nodiscard]] std::vector<FHearingTerrainProfile> MakeProfiles(const FHearingTerrainConfig& Config) const;
	[[nodiscard]] std::span<const FHearingListener> GetListeners() const noexcept { return Listeners; }
	[[nodiscard]] std::span<const FHearingOwnedSound> GetSounds() const noexcept { return Sounds; }

private:
	[[nodiscard]] FHearingPosition MakeListenerPosition(FHearingCount Index);
	[[nodiscard]] FHearingPosition MakeSoundPosition();
	[[nodiscard]] FHearingTerrainProfile MakeRidgeProfile(double CentreX, double CentreY) const noexcept;
	[[nodiscard]] double SampleAxis(double RadiusM);

	static constexpr FHearingTimeUs FrameSpacingUs = 10'000;
	static constexpr FHearingTimeUs DispatchLagUs = 20'000;
	static constexpr std::uint32_t Seed = 0x31B0A5;
	std::mt19937 Random{Seed};
	std::string_view Name;
	std::vector<FHearingListener> Listeners;
	std::vector<FHearingOwnedSound> Sounds;
};
}
