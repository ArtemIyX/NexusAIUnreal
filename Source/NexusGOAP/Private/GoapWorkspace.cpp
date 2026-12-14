#include "Goap/GoapWorkspace.h"

#include "Goap/Data/Structs/GoapLimits.h"
#include "GoapInsights.h"
#include "Data/Structs/GoapNode.h"

#include <algorithm>
#include <bit>
#include "NexusRuntimeSupport/NexusDiagnostics.h"

namespace Nexus::GOAP
{
FGoapWorkspace::FGoapWorkspace() noexcept = default;
FGoapWorkspace::FGoapWorkspace(std::size_t InNodeCapacity) noexcept
{
	static_cast<void>(Prepare((std::min)(InNodeCapacity, FGoapLimits::MaxSupportedNodes)));
}
FGoapWorkspace::~FGoapWorkspace() noexcept = default;

EGoapPreparationStatus FGoapWorkspace::Prepare(std::size_t NodeCapacity, const FGoapPreparationLimits& Limits) noexcept
{
	static_assert((FGoapLimits::MaxSupportedDepth + 1) * FGoapLimits::MaxSupportedNodes <= NoNode);
	static_assert(sizeof(FNode) <= 24);
	FGoapPreparationCapacity Capacity;
	const auto Status = MeasurePreparation(NodeCapacity, Limits, Capacity);
	if (Status != EGoapPreparationStatus::Ready)
	{
		return Status;
	}
	const auto CandidateHashSlots = NodeCapacity == 0 ? 0 : std::bit_ceil(2 * NodeCapacity);
	RuntimeSupport::FBuffer<FNode> CandidateNodes;
	RuntimeSupport::FBuffer<FIndex> CandidateOpen;
	RuntimeSupport::FBuffer<FIndex> CandidateVisited;
	if (NodeCapacity != 0 && (!CandidateNodes.TryResize(NodeCapacity) || !CandidateOpen.TryResize(NodeCapacity) ||
		!CandidateVisited.TryResize(GetVisitedCapacity(NodeCapacity, CandidateHashSlots))))
	{
		return EGoapPreparationStatus::AllocationFailure;
	}
	if (!CandidateVisited.empty())
	{
		std::fill(CandidateVisited.begin(), CandidateVisited.end(), NoNode);
	}
	Nodes.swap(CandidateNodes);
	Open.swap(CandidateOpen);
	Visited.swap(CandidateVisited);
	HashSlotCount = CandidateHashSlots;
	DenseStride = 0;
	NodeCount = 0;
	OpenCount = 0;
	NextFifoIndex = 0;
	bUsesFifo = false;
	return EGoapPreparationStatus::Ready;
}
std::size_t FGoapWorkspace::GetStorageBytes() const noexcept
{
	return sizeof(FGoapWorkspace) + Nodes.capacity() * sizeof(FNode) +
		Open.capacity() * sizeof(FIndex) + Visited.capacity() * sizeof(FIndex);
}

std::size_t FGoapWorkspace::GetVisitedCapacity(const std::size_t NodeCapacity, const std::size_t HashCapacity) noexcept
{
	// Small workspaces use the compact hash table to keep setup and reset cheap.
	constexpr std::size_t MinDenseNodeCapacity = 128;
	return NodeCapacity < MinDenseNodeCapacity ? HashCapacity : NodeCapacity * (FGoapLimits::MaxSupportedDepth + 1);
}

void FGoapWorkspace::Reset(
	const FGoapFactMask WrittenFacts, const std::size_t MaxDepth, const bool bHasUniformCost) noexcept
{
	NEXUSGOAP_CPU_SCOPE(NexusGOAP_ResetWorkspace);
	NodeCount = 0;
	OpenCount = 0;
	NextFifoIndex = 0;
	bUsesFifo = bHasUniformCost;
	DenseStride = 0;

	constexpr std::size_t MaxDenseFactBits = 10;
	// Bits above the highest writable fact retain their initial values in every reachable state.
	const std::size_t FactBits = static_cast<std::size_t>(std::bit_width(WrittenFacts));
	const std::size_t Stride = FactBits <= MaxDenseFactBits ? std::size_t{1} << FactBits : 0;
	const std::size_t DenseSlots = Stride * (MaxDepth + 1);
	if (Stride != 0 && DenseSlots <= Visited.size())
	{
		DenseStride = Stride;
	}
	std::fill_n(Visited.begin(), DenseStride != 0 ? DenseSlots : HashSlotCount, NoNode);
}

std::size_t FGoapWorkspace::FindHashedSlot(const FGoapFactMask State, const std::size_t Depth) const noexcept
{
	NEXUSGOAP_CPU_DETAIL_SCOPE(NexusGOAP_FindHashedSlot);
	NEXUS_CHECKF(!Visited.empty(), "GOAP visited table requires prepared storage");
	// SplitMix64's finalizer distributes both sparse and high-bit fact masks.
	constexpr FGoapFactMask DepthMultiplier = 0x9e3779b97f4a7c15ULL;
	constexpr FGoapFactMask MixFirst = 0xbf58476d1ce4e5b9ULL;
	constexpr FGoapFactMask MixSecond = 0x94d049bb133111ebULL;
	FGoapFactMask Hash = State + Depth * DepthMultiplier;
	Hash = (Hash ^ (Hash >> 30)) * MixFirst;
	Hash = (Hash ^ (Hash >> 27)) * MixSecond;
	Hash ^= Hash >> 31;

	const std::size_t SlotMask = HashSlotCount - 1;
	std::size_t Slot = static_cast<std::size_t>(Hash) & SlotMask;
	// At most one slot per admitted node is occupied, so probing reaches an empty slot.
	while (Visited[Slot] != NoNode)
	{
		const FNode& Existing = Nodes[Visited[Slot]];
		if (Existing.State == State && Existing.GetDepth() == Depth)
		{
			break;
		}
		Slot = (Slot + 1) & SlotMask;
	}
	return Slot;
}

void FGoapWorkspace::Admit(const FNode& Node, const std::size_t Slot) noexcept
{
	NEXUSGOAP_CPU_DETAIL_SCOPE(NexusGOAP_Admit);
	NEXUS_CHECKF(NodeCount < Nodes.size(), "GOAP node storage is full");
	const FIndex NodeIndex = static_cast<FIndex>(NodeCount++);
	FNode& Record = Nodes[NodeIndex];
	Record = Node;
	Record.Priority |= NodeIndex;
	Record.VisitedSlot = static_cast<FIndex>(Slot);
	Visited[Slot] = NodeIndex;
	// Equal edge costs give equal costs within each depth, so admission order is the queue order.
	if (!bUsesFifo)
	{
		PushOpen(NodeIndex);
	}
}

bool FGoapWorkspace::ComesBefore(const std::size_t Left, const std::size_t Right) const noexcept
{
	return Nodes[Left].Priority < Nodes[Right].Priority;
}

void FGoapWorkspace::PushOpen(const std::size_t NodeIndex) noexcept
{
	NEXUSGOAP_CPU_DETAIL_SCOPE(NexusGOAP_PushHeap);
	NEXUS_CHECKF(OpenCount < Open.size(), "GOAP open list is full");
	std::size_t Child = OpenCount++;
	while (Child > 0)
	{
		const std::size_t Parent = (Child - 1) / 2;
		if (!ComesBefore(NodeIndex, Open[Parent]))
		{
			break;
		}
		Open[Child] = Open[Parent];
		Child = Parent;
	}
	Open[Child] = static_cast<FIndex>(NodeIndex);
}

std::size_t FGoapWorkspace::PopHeap() noexcept
{
	NEXUSGOAP_CPU_DETAIL_SCOPE(NexusGOAP_PopHeap);
	NEXUS_CHECKF(OpenCount > 0, "GOAP open list is empty");
	const std::size_t NodeIndex = Open.front();
	--OpenCount;
	if (OpenCount > 0)
	{
		SiftOpenDown();
	}
	return NodeIndex;
}

void FGoapWorkspace::SiftOpenDown() noexcept
{
	const FIndex Last = Open[OpenCount];
	std::size_t Parent = 0;
	std::size_t Child = 1;
	while (Child < OpenCount)
	{
		const std::size_t Right = Child + 1;
		if (Right < OpenCount && ComesBefore(Open[Right], Open[Child]))
		{
			Child = Right;
		}
		if (!ComesBefore(Open[Child], Last))
		{
			break;
		}
		Open[Parent] = Open[Child];
		Parent = Child;
		Child = 2 * Parent + 1;
	}
	Open[Parent] = Last;
}
}
