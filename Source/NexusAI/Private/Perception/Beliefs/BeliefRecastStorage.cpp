#include "BeliefRecastStorage.h"

#include "Perception/Beliefs/BeliefRecastRequest.h"
#include "Engine/World.h"
#include "NavigationSystem.h"
#if WITH_RECAST
#include "NavMesh/RecastNavMesh.h"
#endif

#include <cmath>

namespace Nexus::Perception
{
FBeliefRecastStorage::~FBeliefRecastStorage()
{
#if WITH_RECAST
	ARecastNavMesh* const Mesh = Cast<ARecastNavMesh>(BoundData.Get());
	if (Mesh != nullptr)
	{
		Mesh->OnNavMeshUpdate.Remove(NavRebuilt);
	}
	FWorldDelegates::LevelAddedToWorld.Remove(LevelAdded);
	FWorldDelegates::LevelRemovedFromWorld.Remove(LevelRemoved);
#endif
}

bool FBeliefRecastStorage::CanAcquire(UWorld& World, const std::uint64_t ExpectedRevision) const noexcept
{
#if WITH_RECAST
	if (bIsInvalidated || BoundWorld.Get() != &World || ExpectedRevision != Graph->Revision()
		|| World.IsBeingCleanedUp())
	{
		return false;
	}
	const ARecastNavMesh* const Mesh = Cast<ARecastNavMesh>(BoundData.Get());
	if (Mesh == nullptr || Mesh != FindData(World))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Graph->Nodes.size(); ++Index)
	{
		const FBeliefRecastNode& Node = Graph->Nodes[Index];
		if ((Node.NativeRef != 0 && !Mesh->IsNodeRefValid(static_cast<NavNodeRef>(Node.NativeRef)))
			|| !HasCompleteEdges(*Mesh, *Graph, Index))
		{
			return false;
		}
	}
	return true;
#else
	static_cast<void>(World);
	static_cast<void>(ExpectedRevision);
	return false;
#endif
}

ANavigationData* FBeliefRecastStorage::FindData(UWorld& World) noexcept
{
	UNavigationSystemV1* const Navigation = UNavigationSystemV1::GetCurrent(&World);
	return Navigation != nullptr ? Navigation->GetDefaultNavDataInstance(FNavigationSystem::DontCreate) : nullptr;
}

EBeliefRecastStatus FBeliefRecastStorage::Measure(
	const FBeliefRecastRequest& Request, std::size_t& Width, std::size_t& Height, std::size_t& OutBytes) noexcept
{
	constexpr std::size_t MaxCells = 4096;
	constexpr double MinSpacingCm = 10.0;
	constexpr double MaxSpacingCm = 100'000.0;
	constexpr double MaxWorldCoordinateCm = 1.0e11;
	const FVector& Minimum = Request.BoundsCm.Min;
	const FVector& Maximum = Request.BoundsCm.Max;
	if (!Request.BoundsCm.IsValid || Minimum.ContainsNaN() || Maximum.ContainsNaN()
		|| Minimum.GetAbsMax() > MaxWorldCoordinateCm || Maximum.GetAbsMax() > MaxWorldCoordinateCm
		|| Minimum.X > Maximum.X || Minimum.Y > Maximum.Y || Minimum.Z > Maximum.Z
		|| !(Request.SpacingCm >= MinSpacingCm && Request.SpacingCm <= MaxSpacingCm)
		|| !(Request.SearchHeightCm > 0.0 && Request.SearchHeightCm <= MaxSpacingCm) || Request.MaxCells == 0
		|| Request.MaxCells > MaxCells)
	{
		return EBeliefRecastStatus::InvalidInput;
	}

	const double Columns = 1.0 + std::floor((Maximum.X - Minimum.X) / Request.SpacingCm);
	const double Rows = 1.0 + std::floor((Maximum.Y - Minimum.Y) / Request.SpacingCm);
	if (Columns > static_cast<double>(Request.MaxCells) || Rows > static_cast<double>(Request.MaxCells))
	{
		return EBeliefRecastStatus::CapacityExceeded;
	}
	Width = static_cast<std::size_t>(Columns);
	Height = static_cast<std::size_t>(Rows);
	constexpr std::size_t Overhead =
		sizeof(FBeliefRecastStorage) + RuntimeSupport::SharedAllocationSize<FBeliefRecastGraph>();
	if (Width > Request.MaxCells / Height || Request.MaxPreparedBytes < Overhead
		|| Width * Height > (Request.MaxPreparedBytes - Overhead) / sizeof(FBeliefRecastNode))
	{
		return EBeliefRecastStatus::CapacityExceeded;
	}
	OutBytes = Overhead + Width * Height * sizeof(FBeliefRecastNode);
	return EBeliefRecastStatus::Ready;
}

EBeliefRecastStatus FBeliefRecastStorage::Build(
	const FBeliefRecastRequest& Request, const std::size_t Width, const std::size_t Height) noexcept
{
#if WITH_RECAST
	ARecastNavMesh* const Mesh = Cast<ARecastNavMesh>(FindData(*Request.World));
	if (Mesh == nullptr)
	{
		return EBeliefRecastStatus::Unknown;
	}
	RuntimeSupport::TShared<FBeliefRecastGraph> Candidate = RuntimeSupport::TryMakeShared<FBeliefRecastGraph>();
	if (!Candidate || !Candidate->TryPrepare(Request, Width, Height))
	{
		return EBeliefRecastStatus::AllocationFailure;
	}
	if (Project(Request, *Mesh, *Candidate, Width) == 0)
	{
		return EBeliefRecastStatus::Unknown;
	}
	Connect(*Mesh, *Candidate, Width);
	Candidate->AssignRegions();
	const std::size_t RequiredBytes = sizeof(FBeliefRecastStorage)
									+ RuntimeSupport::SharedAllocationSize<FBeliefRecastGraph>()
									+ Width * Height * sizeof(FBeliefRecastNode);
	Candidate->PrepareOrderedNeighbours(Request.MaxPreparedBytes - RequiredBytes);
	BoundWorld = Request.World;
	BoundData = Mesh;
	Graph = RuntimeSupport::TShared<const FBeliefRecastGraph>{Candidate};
	NavRebuilt = Mesh->OnNavMeshUpdate.AddRaw(this, &FBeliefRecastStorage::Invalidate);
	LevelAdded = FWorldDelegates::LevelAddedToWorld.AddRaw(this, &FBeliefRecastStorage::OnLevelChanged);
	LevelRemoved = FWorldDelegates::LevelRemovedFromWorld.AddRaw(this, &FBeliefRecastStorage::OnLevelChanged);
	return EBeliefRecastStatus::Ready;
#else
	static_cast<void>(Request);
	static_cast<void>(Width);
	static_cast<void>(Height);
	return EBeliefRecastStatus::Unknown;
#endif
}

#if WITH_RECAST
void FBeliefRecastStorage::Invalidate() noexcept
{
	bIsInvalidated = true;
}

void FBeliefRecastStorage::OnLevelChanged(ULevel* /*Level*/, UWorld* const World) noexcept
{
	if (BoundWorld.Get() == World)
	{
		Invalidate();
	}
}

std::size_t FBeliefRecastStorage::Project(const FBeliefRecastRequest& Request, const ARecastNavMesh& Mesh,
	FBeliefRecastGraph& Candidate, const std::size_t Width) noexcept
{
	constexpr double MetresPerCentimetre = 0.01;
	const double HalfSpacing = Request.SpacingCm * 0.5;
	const FVector Extent(HalfSpacing, HalfSpacing, Request.SearchHeightCm);
	std::size_t Accepted = 0;
	for (std::size_t Index = 0; Index < Candidate.Nodes.size(); ++Index)
	{
		const FVector Point(Request.BoundsCm.Min.X + static_cast<double>(Index % Width) * Request.SpacingCm,
			Request.BoundsCm.Min.Y + static_cast<double>(Index / Width) * Request.SpacingCm,
			Request.BoundsCm.GetCenter().Z);
		FBeliefRecastNode& Node = Candidate.Nodes[Index];
		Node.bIsKnown = Mesh.HasCompleteDataInRadius(Point, HalfSpacing);
		FNavLocation Location;
		if (!Node.bIsKnown || !Mesh.ProjectPoint(Point, Location, Extent) || !Mesh.IsNodeRefValid(Location.NodeRef)
			|| Location.Location.ContainsNaN())
		{
			continue;
		}
		Node.Location = {{Location.Location.X * MetresPerCentimetre, Location.Location.Y * MetresPerCentimetre,
							 Location.Location.Z * MetresPerCentimetre},
			Index + 1};
		Node.NativeRef = static_cast<std::uint64_t>(Location.NodeRef);
		++Accepted;
	}
	return Accepted;
}

void FBeliefRecastStorage::Connect(
	const ARecastNavMesh& Mesh, FBeliefRecastGraph& Candidate, const std::size_t Width) noexcept
{
	for (std::size_t Index = 0; Index < Candidate.Nodes.size(); ++Index)
	{
		if (Index % Width + 1 < Width)
		{
			ConnectPair(Mesh, Candidate, Index, Index + 1);
		}
		if (Index + Width < Candidate.Nodes.size())
		{
			ConnectPair(Mesh, Candidate, Index, Index + Width);
		}
	}
}

void FBeliefRecastStorage::ConnectPair(
	const ARecastNavMesh& Mesh, FBeliefRecastGraph& Candidate, const std::size_t A, const std::size_t B) noexcept
{
	const Beliefs::FBeliefNavLocation& First = Candidate.Nodes[A].Location;
	const Beliefs::FBeliefNavLocation& Second = Candidate.Nodes[B].Location;
	if (First.Node == 0 || Second.Node == 0)
	{
		return;
	}
	const FVector Start = ToCentimetres(First.PositionM);
	const FVector End = ToCentimetres(Second.PositionM);
	if (IsCompleteSegment(Mesh, Start, End) && Mesh.IsSegmentOnNavmesh(Start, End))
	{
		Candidate.Connect(A, B);
	}
}

bool FBeliefRecastStorage::HasCompleteEdges(
	const ARecastNavMesh& Mesh, const FBeliefRecastGraph& Graph, const std::size_t Index) noexcept
{
	const FBeliefRecastNode& Node = Graph.Nodes[Index];
	const FVector Start = ToCentimetres(Node.Location.PositionM);
	for (std::size_t Link = 0; Link < Node.Count; ++Link)
	{
		const std::size_t Adjacent = Node.Neighbours[Link];
		if (Adjacent > Index
			&& !IsCompleteSegment(Mesh, Start, ToCentimetres(Graph.Nodes[Adjacent].Location.PositionM)))
		{
			return false;
		}
	}
	return true;
}

bool FBeliefRecastStorage::IsCompleteSegment(
	const ARecastNavMesh& Mesh, const FVector& Start, const FVector& End) noexcept
{
	constexpr double CheckRadiusCm = 2.0;
	return Mesh.HasCompleteDataAroundSegment(Start, End, CheckRadiusCm);
}

FVector FBeliefRecastStorage::ToCentimetres(const Beliefs::FBeliefVector& PositionM) noexcept
{
	constexpr double CentimetresPerMetre = 100.0;
	return FVector(PositionM.X, PositionM.Y, PositionM.Z) * CentimetresPerMetre;
}
#endif
}
