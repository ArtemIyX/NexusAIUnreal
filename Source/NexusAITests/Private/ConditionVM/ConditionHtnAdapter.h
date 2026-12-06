#pragma once

#include "Htn/HtnTypes.h"

namespace Nexus::ConditionVM
{
class FConditionProgram;
struct FConditionContext;
}

namespace Nexus::ConditionVM::Tests
{
class FConditionHtnAdapter
{
public:
	static constexpr HTN::FHtnFactMask Decision = HTN::FHtnFactMask{1} << 63;

	[[nodiscard]] static bool Capture(
		const FConditionProgram& Program, const FConditionContext& Context, HTN::FHtnFactMask& InOutFacts) noexcept;
};
}
