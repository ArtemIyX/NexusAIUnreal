#include "Bake/FoliageFitSolver.h"
#include "Geometry/FoliageGeometry.h"
#include <algorithm>
#include <cmath>

namespace Nexus::Foliage
{
bool FFoliageFitSolver::IsSample(const FFoliageBakeSample& Sample) noexcept
{
	return Sample.LowPathMetres >= 0.0 && Sample.HighPathMetres >= 0.0
		&& Sample.LowPathMetres + Sample.HighPathMetres <= MaxPathMetres
		&& Sample.Transmittance >= 0.0 && Sample.Transmittance <= 1.0;
}

FFoliageFitTerms FFoliageFitSolver::Accumulate(const FFoliageBakeInput& Input) noexcept
{
	FFoliageFitTerms Terms;
	for (const FFoliageBakeSample& Sample : Input.FitSamples)
	{
		const double Low = Input.bHasHeightSplit ? Sample.LowPathMetres : Sample.LowPathMetres + Sample.HighPathMetres;
		const double High = Input.bHasHeightSplit ? Sample.HighPathMetres : 0.0;
		const double Depth = -std::log(std::max(Sample.Transmittance, TransmissionFloor));
		Terms.LL += Low * Low;
		Terms.LH += Low * High;
		Terms.HH += High * High;
		Terms.LD += Low * Depth;
		Terms.HD += High * Depth;
	}
	return Terms;
}

double FFoliageFitSolver::Objective(const FFoliageFitTerms& T, const double Low, const double High) noexcept
{
	return Low * (T.LL * Low + T.LH * High - 2.0 * T.LD)
		+ High * (T.LH * Low + T.HH * High - 2.0 * T.HD);
}

bool FFoliageFitSolver::Solve(const FFoliageBakeInput& Input, FFoliageProfile& Profile) noexcept
{
	const FFoliageFitTerms T = Accumulate(Input);
	if (!Input.bHasHeightSplit)
	{
		if (T.LL <= 0.0)
		{
			return false;
		}
		Profile.SigmaLow = T.LD / T.LL;
		Profile.SigmaHigh = Profile.SigmaLow;
		return FFoliageGeometry::IsDensity(Profile.SigmaLow);
	}

	const double Product = T.LL * T.HH;
	const double Determinant = Product - T.LH * T.LH;
	if (!(Determinant > MinRelativeDeterminant * Product))
	{
		return false;
	}

	double Low = (T.LD * T.HH - T.HD * T.LH) / Determinant;
	double High = (T.HD * T.LL - T.LD * T.LH) / Determinant;
	if (Low < 0.0 || High < 0.0)
	{
		const double LowOnly = T.LD / T.LL;
		const double HighOnly = T.HD / T.HH;
		const bool bIsLowBetter = Objective(T, LowOnly, 0.0) <= Objective(T, 0.0, HighOnly);
		Low = bIsLowBetter ? LowOnly : 0.0;
		High = bIsLowBetter ? 0.0 : HighOnly;
	}
	Profile.SigmaLow = Low;
	Profile.SigmaHigh = High;
	return FFoliageGeometry::IsDensity(Low) && FFoliageGeometry::IsDensity(High);
}

void FFoliageFitSolver::Measure(const FFoliageBakeInput& Input, FFoliageBakeResult& Result) noexcept
{
	if (Input.HoldoutSamples.empty())
	{
		return;
	}
	std::size_t Index = 0;
	for (const FFoliageBakeSample& Sample : Input.HoldoutSamples)
	{
		const double Depth = Sample.LowPathMetres * Result.Profile.SigmaLow
			+ Sample.HighPathMetres * Result.Profile.SigmaHigh;
		const double Error = std::exp(-Depth) - Sample.Transmittance;
		Result.MeanBias += Error;
		Result.MeanAbsoluteError += std::abs(Error);
		if (std::abs(Error) > Result.MaxAbsoluteError)
		{
			Result.MaxAbsoluteError = std::abs(Error);
			Result.WorstSample = Index;
		}
		++Index;
	}
	const double Count = static_cast<double>(Input.HoldoutSamples.size());
	Result.MeanBias /= Count;
	Result.MeanAbsoluteError /= Count;
	Result.bMeetsTolerance = Result.MaxAbsoluteError <= Input.HoldoutTolerance;
}
}
