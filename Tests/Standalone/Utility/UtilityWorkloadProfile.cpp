#include "UtilityWorkloadProfile.h"

namespace Nexus::Utility::Tests
{
FUtilityWorkloadProfile::FUtilityWorkloadProfile(bool bUseCurve) noexcept
	: bHasCurve(bUseCurve)
{
	for (FUtilityIndex Index = 0; Index < Curve.size(); ++Index)
	{
		const FUtilityValue Fraction = static_cast<FUtilityValue>(Index) / static_cast<FUtilityValue>(Curve.size() - 1);
		Curve[Index] = Fraction * Fraction;
	}
}
}
