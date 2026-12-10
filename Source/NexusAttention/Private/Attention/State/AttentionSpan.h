#pragma once

#include <functional>
#include <span>

namespace Nexus::Attention
{
class FAttentionSpan
{
public:
	template <typename FLeft, typename FRight>
	[[nodiscard]] static bool Overlaps(const std::span<FLeft> Left, const std::span<FRight> Right) noexcept
	{
		if (Left.empty() || Right.empty())
		{
			return false;
		}
		const std::less<const void*> Before;
		return Before(Left.data(), Right.data() + Right.size()) && Before(Right.data(), Left.data() + Left.size());
	}
};
}
