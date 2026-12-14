#pragma once

#include <array>
#include <chrono>
#include <cstddef>

namespace Nexus::Attention::Tests
{
struct FAttentionBenchTimings
{
	static constexpr std::size_t SampleCount = 101;
	using FClock = std::chrono::steady_clock;
	using FSamples = std::array<double, SampleCount>;

	FSamples InputFixture{};
	FSamples ScoreOnly{};
	FSamples SubmitInclusive{};
	FSamples QueuePushOnly{};
	FSamples Release{};
	double PrepareUs = 0.0;
};
}
