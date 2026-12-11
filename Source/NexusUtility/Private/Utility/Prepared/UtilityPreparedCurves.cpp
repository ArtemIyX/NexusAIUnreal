#include "UtilityPreparedCurves.h"

#include "../Data/Structs/UtilityPreparedData.h"

#include <algorithm>
#include <functional>

namespace Nexus::Utility
{
bool FUtilityPreparedCurves::TryCopy(RuntimeSupport::FBuffer<FUtilityPreparedCurveReference>& Curves,
	FUtilityPreparedData& Data) noexcept
{
	if (Curves.empty())
	{
		return true;
	}
	std::sort(Curves.begin(), Curves.end(), &FUtilityPreparedCurves::Compare);

	FUtilityIndex UniqueSampleCount = 0;
	std::span<const FUtilityValue> Previous;
	for (const FUtilityPreparedCurveReference& Curve : Curves)
	{
		if (!IsSame(Previous, Curve.Samples))
		{
			UniqueSampleCount += Curve.Samples.size();
			Previous = Curve.Samples;
		}
	}
	if (!Data.CurveSamples.TryReserve(UniqueSampleCount))
	{
		return false;
	}

	FUtilityIndex SampleOffset = 0;
	Previous = {};
	for (const FUtilityPreparedCurveReference& Curve : Curves)
	{
		if (!IsSame(Previous, Curve.Samples))
		{
			SampleOffset = Data.CurveSamples.size();
			Data.CurveSamples.insert(Data.CurveSamples.end(), Curve.Samples.begin(), Curve.Samples.end());
			Previous = Curve.Samples;
		}
		Data.Considerations[Curve.Consideration].FirstSample = SampleOffset;
	}
	return true;
}

bool FUtilityPreparedCurves::Compare(const FUtilityPreparedCurveReference& First,
	const FUtilityPreparedCurveReference& Second) noexcept
{
	if (First.Samples.data() == Second.Samples.data())
	{
		return First.Samples.size() < Second.Samples.size();
	}
	return std::less<const FUtilityValue*>{}(First.Samples.data(), Second.Samples.data());
}

bool FUtilityPreparedCurves::IsSame(std::span<const FUtilityValue> First,
	std::span<const FUtilityValue> Second) noexcept
{
	return First.data() == Second.data() && First.size() == Second.size();
}
}
