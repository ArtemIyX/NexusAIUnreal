#pragma once

#include "Htn/HtnTypes.h"

#include <span>

namespace Nexus::HTN
{
struct FHtnMethod;

struct FHtnMethodOrder
{
	std::span<const FHtnMethod> Methods;
	[[nodiscard]] bool operator()(FHtnMethodId Left, FHtnMethodId Right) const noexcept;
};
}
