#include "BlackboardHtnAdapter.h"
#include "BlackboardHtnFactBinding.h"

namespace Nexus::Blackboard::Tests
{
bool FBlackboardHtnAdapter::Capture(
	const std::span<const FBlackboardHtnFactBinding> Bindings, HTN::FHtnFactMask& OutFacts) noexcept
{
	HTN::FHtnFactMask Facts = 0;
	for (const FBlackboardHtnFactBinding& Binding : Bindings)
	{
		bool bIsSet = false;
		if (Binding.View.Read(Binding.Key, bIsSet) != EBlackboardAccessError::None)
		{
			return false;
		}
		if (bIsSet)
		{
			Facts |= Binding.Bit;
		}
	}
	OutFacts = Facts;
	return true;
}
}
