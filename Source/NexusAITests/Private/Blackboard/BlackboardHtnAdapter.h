#pragma once

#include "Htn/HtnTypes.h"

#include <span>

namespace Nexus::Blackboard::Tests
{
struct FBlackboardHtnFactBinding;

class FBlackboardHtnAdapter
{
public:
	[[nodiscard]] static bool Capture(
		std::span<const FBlackboardHtnFactBinding> Bindings, HTN::FHtnFactMask& OutFacts) noexcept;
};
}
