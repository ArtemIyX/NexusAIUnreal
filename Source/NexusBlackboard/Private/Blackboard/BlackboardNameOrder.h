#pragma once

#include "Blackboard/Data/Structs/BlackboardKeyMetadata.h"

#include <span>
#include <string_view>

namespace Nexus::Blackboard
{
class FBlackboardNameOrder
{
public:
	explicit FBlackboardNameOrder(std::span<const FBlackboardKeyMetadata> InKeys) noexcept;
	[[nodiscard]] bool operator()(FBlackboardKeyId Left, FBlackboardKeyId Right) const noexcept;
	[[nodiscard]] bool operator()(FBlackboardKeyId Left, std::string_view Right) const noexcept;

private:
	std::span<const FBlackboardKeyMetadata> Keys;
};
}
