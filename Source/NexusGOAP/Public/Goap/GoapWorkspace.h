#pragma once

#include "Goap/GoapTypes.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace Nexus::GOAP
{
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

	using FIndex = std::uint16_t;
	static constexpr FIndex NoNode = std::numeric_limits<FIndex>::max();

	void Reset(FGoapFactMask WrittenFacts, std::size_t MaxDepth, bool bHasUniformCost) noexcept;
	[[nodiscard]] static std::size_t GetVisitedCapacity(std::size_t NodeCapacity, std::size_t HashCapacity) noexcept;
	[[nodiscard]] bool HasOpen() const noexcept { return bUsesFifo ? NextFifoIndex < NodeCount : OpenCount != 0; }
	[[nodiscard]] std::size_t FindVisitedSlot(const FGoapFactMask State, const std::size_t Depth) const noexcept
	{
		return DenseStride != 0 ? Depth * DenseStride + static_cast<std::size_t>(State & (DenseStride - 1))
								: FindHashedSlot(State, Depth);
	}
	[[nodiscard]] std::size_t FindHashedSlot(FGoapFactMask State, std::size_t Depth) const noexcept;
	void Admit(const FNode& Node, std::size_t Slot) noexcept;
	[[nodiscard]] std::size_t PopOpen() noexcept { return bUsesFifo ? NextFifoIndex++ : PopHeap(); }
	[[nodiscard]] std::size_t PopHeap() noexcept;
	[[nodiscard]] bool ComesBefore(std::size_t Left, std::size_t Right) const noexcept;
	void PushOpen(std::size_t NodeIndex) noexcept;
	void SiftOpenDown() noexcept;

	std::vector<FNode> Nodes;
	std::vector<FIndex> Open;
	std::size_t HashSlotCount;
	std::vector<FIndex> Visited;
	std::size_t DenseStride = 0;
	std::size_t NodeCount = 0;
	std::size_t OpenCount = 0;
	std::size_t NextFifoIndex = 0;
	bool bUsesFifo = false;
};
}
