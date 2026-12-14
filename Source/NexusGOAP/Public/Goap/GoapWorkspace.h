#pragma once

#include "Goap/GoapTypes.h"
#include "Goap/Data/Structs/GoapPreparation.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

#include <cstddef>
#include <cstdint>
#include <limits>

namespace Nexus::GOAP
{
class FGoapPlanner;

class FGoapWorkspace
{
public:
	NEXUSGOAP_API FGoapWorkspace() noexcept;
	// Legacy construction clamps the supported count; allocation failure leaves empty storage.
	NEXUSGOAP_API explicit FGoapWorkspace(std::size_t InNodeCapacity) noexcept;
	NEXUSGOAP_API ~FGoapWorkspace() noexcept;
	[[nodiscard]] static NEXUSGOAP_API EGoapPreparationStatus MeasurePreparation(
		std::size_t NodeCapacity, const FGoapPreparationLimits& Limits, FGoapPreparationCapacity& Out) noexcept;
	[[nodiscard]] NEXUSGOAP_API EGoapPreparationStatus Prepare(
		std::size_t NodeCapacity, const FGoapPreparationLimits& Limits = {}) noexcept;
	[[nodiscard]] std::size_t GetNodeCapacity() const noexcept { return Nodes.size(); }
	[[nodiscard]] NEXUSGOAP_API std::size_t GetStorageBytes() const noexcept;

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

	RuntimeSupport::FBuffer<FNode> Nodes;
	RuntimeSupport::FBuffer<FIndex> Open;
	std::size_t HashSlotCount = 0;
	RuntimeSupport::FBuffer<FIndex> Visited;
	std::size_t DenseStride = 0;
	std::size_t NodeCount = 0;
	std::size_t OpenCount = 0;
	std::size_t NextFifoIndex = 0;
	bool bUsesFifo = false;
};
}
