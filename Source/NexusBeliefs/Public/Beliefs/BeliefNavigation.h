#pragma once

#include "Beliefs/BeliefNavLocation.h"
#include "Beliefs/BeliefNavNeighbours.h"

#include <span>

namespace Nexus::Beliefs
{
// Synchronous physical queries against one immutable revision. Pin its lifetime for Update and
// change the nonzero revision whenever geometry or backend identity changes.
class IBeliefNavigation
{
public:
	virtual ~IBeliefNavigation() = default;
	[[nodiscard]] virtual std::uint64_t Revision() const noexcept = 0;
	[[nodiscard]] virtual EBeliefNavigationStatus Project(
		const FBeliefVector& PositionM, double RadiusM, FBeliefNavLocation& Out) const noexcept = 0;
	[[nodiscard]] virtual FBeliefNavNeighbours Neighbours(
		const FBeliefNavLocation& From, std::span<FBeliefNavLocation> Out) const noexcept = 0;
	// Optional borrowed view of the same validated, unique, node-ordered neighbours for this location.
	// Remains valid for the pinned revision. Providers with position-dependent queries can use Neighbours.
	[[nodiscard]] virtual bool TryGetOrderedNeighbours(
		const FBeliefNavLocation&, std::span<const FBeliefNavLocation>&) const noexcept
	{
		return false;
	}
	[[nodiscard]] virtual EBeliefNavigationStatus Step(const FBeliefNavLocation& From, const FBeliefNavLocation& Toward,
		double MaxDistanceM, FBeliefNavLocation& Out) const noexcept = 0;
};
}
