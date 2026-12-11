#pragma once

#include "Foliage/Bake/FoliageBakeInput.h"
#include <array>
#include <cmath>

namespace Nexus::Foliage::Tests
{
class FFoliageBushFixture
{
public:
	[[nodiscard]] static FFoliageProfile Profile() noexcept
	{
		return {13, 87, 1, {1.0, 0.75, 1.0}, 0.4, 1.7, 0.0};
	}

	[[nodiscard]] static std::array<FFoliageBakeSample, 5> FitSamples() noexcept
	{
		return {Sample(1.0, 0.0, 0.0), Sample(0.0, 1.1, 0.0), Sample(0.45, 0.63, 0.0),
			Sample(0.8, 0.2, 0.0), Sample(0.0, 1.5, 0.0)};
	}

	[[nodiscard]] static std::array<FFoliageBakeSample, 3> HoldoutSamples() noexcept
	{
		return {Sample(0.30, 0.95, 0.004), Sample(0.72, 0.68, -0.003), Sample(0.1, 0.07, 0.01)};
	}

private:
	// Synthetic chords with fixed measurement perturbations. No rendered mesh data is assumed.
	[[nodiscard]] static FFoliageBakeSample Sample(const double Low, const double High, const double Noise) noexcept
	{
		const FFoliageProfile P = Profile();
		return {Low, High, std::exp(-(P.SigmaLow * Low + P.SigmaHigh * High)) + Noise};
	}
};
}
