#include "BeliefRecastGraph.h"

#include "Perception/Beliefs/BeliefRecastRequest.h"

#include <algorithm>
#include <cmath>

namespace Nexus::Perception
{
using Beliefs::EBeliefNavigationStatus;
using Beliefs::FBeliefNavLocation;
using Beliefs::FBeliefNavNeighbours;
using Beliefs::FBeliefVector;

bool FBeliefRecastGraph::TryPrepare(
	const FBeliefRecastRequest& Request, const std::size_t Columns, const std::size_t Rows) noexcept
{
	if (!Nodes.TryResize(Columns * Rows))
	{
		return false;
	}
	constexpr double MetresPerCentimetre = 0.01;
	PublishedRevision = Request.Revision;
	Width = Columns;
	Height = Rows;
	OriginXM = Request.BoundsCm.Min.X * MetresPerCentimetre;
	OriginYM = Request.BoundsCm.Min.Y * MetresPerCentimetre;
	SpacingM = Request.SpacingCm * MetresPerCentimetre;
	for (std::size_t Index = 0; Index < Nodes.size(); ++Index)
	{
		Nodes[Index].Parent = Index;
	}
	return true;
}

void FBeliefRecastGraph::Connect(const std::size_t A, const std::size_t B) noexcept
{
	FBeliefRecastNode& First = Nodes[A];
	FBeliefRecastNode& Second = Nodes[B];
	if (First.Count >= First.Neighbours.size() || Second.Count >= Second.Neighbours.size())
	{
		return;
	}
	First.Neighbours[First.Count++] = B;
	Second.Neighbours[Second.Count++] = A;
	const std::size_t RootA = FindRoot(A);
	const std::size_t RootB = FindRoot(B);
	Nodes[(std::max)(RootA, RootB)].Parent = (std::min)(RootA, RootB);
}

void FBeliefRecastGraph::AssignRegions() noexcept
{
	for (std::size_t Index = 0; Index < Nodes.size(); ++Index)
	{
		if (Nodes[Index].Location.Node != 0)
		{
			Nodes[Index].Location.Region = FindRoot(Index) + 1;
		}
	}
}

std::size_t FBeliefRecastGraph::FindRoot(std::size_t Index) noexcept
{
	while (Nodes[Index].Parent != Index)
	{
		Nodes[Index].Parent = Nodes[Nodes[Index].Parent].Parent;
		Index = Nodes[Index].Parent;
	}
	return Index;
}

EBeliefNavigationStatus FBeliefRecastGraph::Project(
	const FBeliefVector& PositionM, const double RadiusM, FBeliefNavLocation& Out) const noexcept
{
	const double X = (PositionM.X - OriginXM) / SpacingM;
	const double Y = (PositionM.Y - OriginYM) / SpacingM;
	const double RadiusCells = RadiusM / SpacingM;
	if (!(X >= -0.5 && Y >= -0.5 && X < static_cast<double>(Width) - 0.5 && Y < static_cast<double>(Height) - 0.5)
		|| !(RadiusM >= 0.0 && std::isfinite(RadiusM)) || !std::isfinite(PositionM.Z))
	{
		return EBeliefNavigationStatus::Unknown;
	}
	const std::size_t Column = static_cast<std::size_t>(X + 0.5);
	const std::size_t Row = static_cast<std::size_t>(Y + 0.5);
	if (!Nodes[Row * Width + Column].bIsKnown)
	{
		return EBeliefNavigationStatus::Unknown;
	}

	const std::size_t BeginX = static_cast<std::size_t>((std::max)(0.0, std::floor(X - RadiusCells)));
	const std::size_t BeginY = static_cast<std::size_t>((std::max)(0.0, std::floor(Y - RadiusCells)));
	const std::size_t EndX =
		static_cast<std::size_t>((std::min)(static_cast<double>(Width - 1), std::ceil(X + RadiusCells)));
	const std::size_t EndY =
		static_cast<std::size_t>((std::min)(static_cast<double>(Height - 1), std::ceil(Y + RadiusCells)));
	const FBeliefNavLocation* Best = nullptr;
	double BestDistance = RadiusM * RadiusM;
	for (std::size_t IndexY = BeginY; IndexY <= EndY; ++IndexY)
	{
		for (std::size_t IndexX = BeginX; IndexX <= EndX; ++IndexX)
		{
			const FBeliefNavLocation& Node = Nodes[IndexY * Width + IndexX].Location;
			const double Distance = DistanceSquared(Node.PositionM, PositionM);
			if (Node.Node != 0 && (Distance < BestDistance || (Best == nullptr && Distance == BestDistance)))
			{
				BestDistance = Distance;
				Best = &Node;
			}
		}
	}
	if (Best == nullptr)
	{
		return EBeliefNavigationStatus::Blocked;
	}
	Out = *Best;
	return EBeliefNavigationStatus::Available;
}

FBeliefNavNeighbours FBeliefRecastGraph::Neighbours(
	const FBeliefNavLocation& From, const std::span<FBeliefNavLocation> Out) const noexcept
{
	const FBeliefRecastNode* const Node = FindNode(From.Node);
	if (Node == nullptr || Node->Location.Region != From.Region)
	{
		return {};
	}
	std::size_t Count = 0;
	for (std::size_t Index = 0; Index < Node->Count; ++Index)
	{
		const FBeliefNavLocation& Candidate = Nodes[Node->Neighbours[Index]].Location;
		Count += From.Destination == 0 || From.Destination == Candidate.Node ? 1 : 0;
	}
	if (Count > Out.size() || (From.Destination != 0 && Count == 0))
	{
		return {};
	}
	std::size_t Written = 0;
	for (std::size_t Index = 0; Index < Node->Count; ++Index)
	{
		const FBeliefNavLocation& Candidate = Nodes[Node->Neighbours[Index]].Location;
		if (From.Destination == 0 || Candidate.Node == From.Destination)
		{
			Out[Written++] = Candidate;
		}
	}
	return {EBeliefNavigationStatus::Available, Count};
}

EBeliefNavigationStatus FBeliefRecastGraph::Step(const FBeliefNavLocation& From, const FBeliefNavLocation& Toward,
	const double MaxDistanceM, FBeliefNavLocation& Out) const noexcept
{
	const FBeliefRecastNode* const Start = FindNode(From.Node);
	const FBeliefRecastNode* const End = FindNode(Toward.Node);
	if (Start == nullptr || End == nullptr || Start->Location.Region != From.Region
		|| End->Location.Region != Start->Location.Region || !(MaxDistanceM >= 0.0) || !std::isfinite(MaxDistanceM))
	{
		return EBeliefNavigationStatus::Unknown;
	}
	const std::span<const std::size_t> Links(Start->Neighbours.data(), Start->Count);
	const std::size_t Target = static_cast<std::size_t>(Toward.Node - 1);
	if ((From.Destination != 0 && From.Destination != Toward.Node)
		|| std::find(Links.begin(), Links.end(), Target) == Links.end())
	{
		return EBeliefNavigationStatus::Blocked;
	}
	const FBeliefVector& Current = From.PositionM;
	const FBeliefVector& Destination = End->Location.PositionM;
	const double Distance = std::sqrt(DistanceSquared(Current, Destination));
	if (!std::isfinite(Distance))
	{
		return EBeliefNavigationStatus::Unknown;
	}
	if (Distance <= MaxDistanceM)
	{
		Out = End->Location;
	}
	else
	{
		const double Alpha = MaxDistanceM / Distance;
		Out = {{std::lerp(Current.X, Destination.X, Alpha), std::lerp(Current.Y, Destination.Y, Alpha),
				   std::lerp(Current.Z, Destination.Z, Alpha)},
			From.Node, From.Region, Toward.Node};
	}
	return EBeliefNavigationStatus::Available;
}

const FBeliefRecastNode* FBeliefRecastGraph::FindNode(const std::uint64_t Node) const noexcept
{
	if (Node == 0 || Node > Nodes.size())
	{
		return nullptr;
	}
	const FBeliefRecastNode& Found = Nodes[static_cast<std::size_t>(Node - 1)];
	return Found.Location.Node == Node ? &Found : nullptr;
}

double FBeliefRecastGraph::DistanceSquared(const FBeliefVector& A, const FBeliefVector& B) noexcept
{
	const double X = A.X - B.X;
	const double Y = A.Y - B.Y;
	const double Z = A.Z - B.Z;
	return X * X + Y * Y + Z * Z;
}
}
