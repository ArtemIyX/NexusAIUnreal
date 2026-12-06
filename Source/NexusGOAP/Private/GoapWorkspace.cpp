#include "Goap/GoapWorkspace.h"

#include "Goap/GoapLimits.h"
#include "GoapNode.h"

#include <algorithm>
#include <bit>
#include <cassert>
#include <tuple>

FGoapWorkspace::FGoapWorkspace(const std::size_t InNodeCapacity)
	: Nodes(std::min(InNodeCapacity, FGoapLimits::MaxSupportedNodes))
	, Open(Nodes.size())
	, Visited(Nodes.empty() ? 0 : std::bit_ceil(2 * Nodes.size()), NoNode)
{
}

FGoapWorkspace::~FGoapWorkspace() = default;

void FGoapWorkspace::Reset() noexcept
{
	NodeCount = 0;
	OpenCount = 0;
	std::fill(Visited.begin(), Visited.end(), NoNode);
}

std::size_t FGoapWorkspace::FindVisitedSlot(const FGoapFactMask State, const std::size_t Depth) const noexcept
{
	assert(!Visited.empty());
	// SplitMix64's finalizer distributes both sparse and high-bit fact masks.
	constexpr FGoapFactMask DepthMultiplier = 0x9e3779b97f4a7c15ULL;
	constexpr FGoapFactMask MixFirst = 0xbf58476d1ce4e5b9ULL;
	constexpr FGoapFactMask MixSecond = 0x94d049bb133111ebULL;
	FGoapFactMask Hash = State + Depth * DepthMultiplier;
	Hash = (Hash ^ (Hash >> 30)) * MixFirst;
	Hash = (Hash ^ (Hash >> 27)) * MixSecond;
	Hash ^= Hash >> 31;

	const std::size_t SlotMask = Visited.size() - 1;
	std::size_t Slot = static_cast<std::size_t>(Hash) & SlotMask;
	// At most one slot per admitted node is occupied, so probing reaches an empty slot.
	while (Visited[Slot] != NoNode)
	{
		const FNode& Existing = Nodes[Visited[Slot]];
		if (Existing.State == State && Existing.Depth == Depth)
		{
			break;
		}
		Slot = (Slot + 1) & SlotMask;
	}
	return Slot;
}

void FGoapWorkspace::Admit(const FNode& Node, const std::size_t Slot) noexcept
{
	assert(NodeCount < Nodes.size());
	const std::size_t NodeIndex = NodeCount++;
	Nodes[NodeIndex] = Node;
	Visited[Slot] = NodeIndex;
	PushOpen(NodeIndex);
}

bool FGoapWorkspace::ComesBefore(const std::size_t Left, const std::size_t Right) const noexcept
{
	return std::tie(Nodes[Left].Cost, Nodes[Left].Depth, Left) < std::tie(Nodes[Right].Cost, Nodes[Right].Depth, Right);
}

void FGoapWorkspace::PushOpen(const std::size_t NodeIndex) noexcept
{
	assert(OpenCount < Open.size());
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
	Open[Child] = NodeIndex;
}

std::size_t FGoapWorkspace::PopOpen() noexcept
{
	assert(OpenCount > 0);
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
	const std::size_t Last = Open[OpenCount];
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
