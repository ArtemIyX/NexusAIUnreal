#include "ConditionHtnAdapter.h"
#include "ConditionVM/ConditionProgram.h"

namespace Nexus::ConditionVM::Tests
{
bool FConditionHtnAdapter::Capture(
	const FConditionProgram& Program, const FConditionContext& Context, HTN::FHtnFactMask& InOutFacts) noexcept
{
	bool bIsDecision = false;
	if (Program.Evaluate(Context, bIsDecision).Error != EConditionEvalError::None)
	{
		return false;
	}
	InOutFacts = (InOutFacts & ~Decision) | (bIsDecision ? Decision : 0);
	return true;
}
}
