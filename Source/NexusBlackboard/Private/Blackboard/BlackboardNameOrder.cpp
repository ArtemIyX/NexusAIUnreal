#include "BlackboardNameOrder.h"

namespace Nexus::Blackboard
{
FBlackboardNameOrder::FBlackboardNameOrder(const std::span<const FBlackboardKeyMetadata> InKeys) noexcept
	: Keys(InKeys)
{
}

bool FBlackboardNameOrder::operator()(const FBlackboardKeyId Left, const FBlackboardKeyId Right) const noexcept
{
	const int Order = std::string_view{Keys[Left].Name}.compare(Keys[Right].Name);
	return Order < 0 || (Order == 0 && Keys[Left].Id < Keys[Right].Id);
}

bool FBlackboardNameOrder::operator()(const FBlackboardKeyId Left, const std::string_view Right) const noexcept
{
	return std::string_view{Keys[Left].Name}.compare(Right) < 0;
}
}
