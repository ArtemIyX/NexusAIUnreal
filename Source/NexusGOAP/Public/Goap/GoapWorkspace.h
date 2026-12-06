#pragma once

#include "Goap/GoapTypes.h"

#include <cstddef>
#include <limits>
#include <vector>

class FGoapPlanner;

class FGoapWorkspace
{
public:
	// Provision scratch once. Capacity above the supported maximum is clamped.
	NEXUSGOAP_API explicit FGoapWorkspace(std::size_t InNodeCapacity = 0);
	NEXUSGOAP_API ~FGoapWorkspace();

	FGoapWorkspace(const FGoapWorkspace&) = delete;
	FGoapWorkspace& operator=(const FGoapWorkspace&) = delete;

private:
	friend class FGoapPlanner;
	struct FNode;

	static constexpr std::size_t NoNode = std::numeric_limits<std::size_t>::max();

	void Reset() noexcept;
	[[nodiscard]] std::size_t FindVisitedSlot(FGoapFactMask State, std::size_t Depth) const noexcept;
	void Admit(const FNode& Node, std::size_t Slot) noexcept;
	[[nodiscard]] std::size_t PopOpen() noexcept;
	[[nodiscard]] bool ComesBefore(std::size_t Left, std::size_t Right) const noexcept;
	void PushOpen(std::size_t NodeIndex) noexcept;
	void SiftOpenDown() noexcept;

	std::vector<FNode> Nodes;
	std::vector<std::size_t> Open;
	std::vector<std::size_t> Visited;
	std::size_t NodeCount = 0;
	std::size_t OpenCount = 0;
};
