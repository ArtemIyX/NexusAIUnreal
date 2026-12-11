#pragma once

#include "Utility/Profile/UtilityGateComparison.h"

namespace Nexus::Utility
{
struct FUtilityGateClause
{
	std::uint32_t FactId = 0;
	EUtilityGateComparison Comparison = EUtilityGateComparison::Equal;
	double Operand = 0.0;
};
}
