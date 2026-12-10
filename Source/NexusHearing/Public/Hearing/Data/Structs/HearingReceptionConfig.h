#pragma once

#include <optional>

namespace Nexus::Hearing
{
struct FHearingReceptionConfig
{
	// An explicit fallback authorizes reception when the environment floor is absent.
	std::optional<double> EnvironmentFallbackDb;
};
}
