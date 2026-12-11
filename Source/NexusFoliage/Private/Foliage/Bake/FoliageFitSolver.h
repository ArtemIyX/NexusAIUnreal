#pragma once

#include "Foliage/Bake/FoliageBakeInput.h"
#include "Foliage/Bake/FoliageBakeResult.h"
#include "Bake/FoliageFitTerms.h"

namespace Nexus::Foliage
{
class FFoliageFitSolver
{
public:
	[[nodiscard]] static bool IsSample(const FFoliageBakeSample& Sample) noexcept;
	[[nodiscard]] static bool Solve(const FFoliageBakeInput& Input, FFoliageProfile& Profile) noexcept;
	static void Measure(const FFoliageBakeInput& Input, FFoliageBakeResult& Result) noexcept;

private:
	[[nodiscard]] static FFoliageFitTerms Accumulate(const FFoliageBakeInput& Input) noexcept;
	[[nodiscard]] static double Objective(const FFoliageFitTerms& Terms, double Low, double High) noexcept;
	static constexpr double TransmissionFloor = 0.000001;
	static constexpr double MaxPathMetres = 1000000.0;
	static constexpr double MinRelativeDeterminant = 1e-12;
};
}
