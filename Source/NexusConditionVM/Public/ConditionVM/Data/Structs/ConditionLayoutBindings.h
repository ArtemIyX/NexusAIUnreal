#pragma once

namespace Nexus::Blackboard
{
class FBlackboardLayout;
}

namespace Nexus::ConditionVM
{
struct FConditionLayoutBindings
{
	const Blackboard::FBlackboardLayout* Agent = nullptr;
	const Blackboard::FBlackboardLayout* Squad = nullptr;
};
}
