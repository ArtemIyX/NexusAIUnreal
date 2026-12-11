#pragma once

#include "BeliefRecastNode.h"
#include "Beliefs/BeliefNavigation.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::Perception
{
struct FBeliefRecastRequest;

class FBeliefRecastGraph final : public Beliefs::IBeliefNavigation
{
public:
	FBeliefRecastGraph() noexcept = default;
	[[nodiscard]] bool TryPrepare(const FBeliefRecastRequest& Request, std::size_t Width, std::size_t Height) noexcept;
	void PrepareOrderedNeighbours(std::size_t AvailableBytes) noexcept;
	void Connect(std::size_t A, std::size_t B) noexcept;
	void AssignRegions() noexcept;
	[[nodiscard]] std::uint64_t Revision() const noexcept override { return PublishedRevision; }
	[[nodiscard]] Beliefs::EBeliefNavigationStatus Project(const Beliefs::FBeliefVector& PositionM, double RadiusM,
		Beliefs::FBeliefNavLocation& Out) const noexcept override;
	[[nodiscard]] Beliefs::FBeliefNavNeighbours Neighbours(
		const Beliefs::FBeliefNavLocation& From, std::span<Beliefs::FBeliefNavLocation> Out) const noexcept override;
	[[nodiscard]] bool TryGetOrderedNeighbours(const Beliefs::FBeliefNavLocation& From,
		std::span<const Beliefs::FBeliefNavLocation>& Out) const noexcept override;
	[[nodiscard]] Beliefs::EBeliefNavigationStatus Step(const Beliefs::FBeliefNavLocation& From,
		const Beliefs::FBeliefNavLocation& Toward, double MaxDistanceM,
		Beliefs::FBeliefNavLocation& Out) const noexcept override;

	RuntimeSupport::FBuffer<FBeliefRecastNode> Nodes;

private:
	[[nodiscard]] std::size_t FindRoot(std::size_t Node) noexcept;
	[[nodiscard]] const FBeliefRecastNode* FindNode(std::uint64_t Node) const noexcept;
	[[nodiscard]] static double DistanceSquared(
		const Beliefs::FBeliefVector& A, const Beliefs::FBeliefVector& B) noexcept;

	RuntimeSupport::FBuffer<Beliefs::FBeliefNavLocation> OrderedNeighbours;
	std::uint64_t PublishedRevision = 0;
	std::size_t Width = 0;
	std::size_t Height = 0;
	double OriginXM = 0.0;
	double OriginYM = 0.0;
	double SpacingM = 0.0;
};
}
