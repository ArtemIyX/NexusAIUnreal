#pragma once

namespace Nexus::Beliefs
{
struct FBeliefVector
{
	double X = 0.0;
	double Y = 0.0;
	double Z = 0.0;

	[[nodiscard]] bool operator==(const FBeliefVector&) const noexcept = default;
};
}
