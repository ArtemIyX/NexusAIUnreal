#include "Foliage/Bake/FoliageBaker.h"
#include "Bake/FoliageFitSolver.h"
#include "Geometry/FoliageGeometry.h"
#include <algorithm>
#include <cmath>

namespace Nexus::Foliage
{
EFoliageBuildStatus FFoliageBaker::Fit(const FFoliageBakeInput& Input, FFoliageBakeResult& Output) noexcept
{
	if (!(Input.HoldoutTolerance >= 0.0 && Input.HoldoutTolerance <= 1.0)
		|| !std::all_of(Input.FitSamples.begin(), Input.FitSamples.end(), FFoliageFitSolver::IsSample)
		|| !std::all_of(Input.HoldoutSamples.begin(), Input.HoldoutSamples.end(), FFoliageFitSolver::IsSample))
	{
		return EFoliageBuildStatus::InvalidInput;
	}

	FFoliageBakeResult Result;
	Result.Profile = Input.Authored;
	if (!FFoliageFitSolver::Solve(Input, Result.Profile))
	{
		if (!Input.bHasAuthoredDefault)
		{
			return EFoliageBuildStatus::InvalidInput;
		}
		Result.Profile = Input.Authored;
		Result.bUsedAuthoredDefault = true;
	}
	if (!FFoliageGeometry::IsProfile(Result.Profile))
	{
		return EFoliageBuildStatus::InvalidInput;
	}
	FFoliageFitSolver::Measure(Input, Result);
	Output = Result;
	return EFoliageBuildStatus::Ready;
}
}
