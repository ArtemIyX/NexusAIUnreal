#include "BeliefRecastStorage.h"
#include "Perception/Beliefs/BeliefRecastRequest.h"
#include "Engine/World.h"
#include "NavigationSystem.h"
#if WITH_RECAST
#include "NavMesh/RecastNavMesh.h"
#endif
#include <algorithm>
#include <cmath>
#include <limits>

namespace Nexus::Perception
{
FBeliefRecastStorage::~FBeliefRecastStorage()
{
#if WITH_RECAST
	if (ARecastNavMesh* Mesh = Cast<ARecastNavMesh>(BoundData.Get()))
	{
		Mesh->OnNavMeshUpdate.Remove(NavRebuilt);
	}
	FWorldDelegates::LevelAddedToWorld.Remove(LevelAdded);
	FWorldDelegates::LevelRemovedFromWorld.Remove(LevelRemoved);
#endif
}
bool FBeliefRecastStorage::CanAcquire(UWorld& World, std::uint64_t ExpectedRevision) const noexcept
{
#if WITH_RECAST
	if (!Snapshot || bIsInvalidated || BoundWorld.Get() != &World || ExpectedRevision != Snapshot->Revision() || World.IsBeingCleanedUp()) { return false; }
	const ARecastNavMesh* Mesh = Cast<ARecastNavMesh>(BoundData.Get());
	if (Mesh == nullptr || Mesh != FindData(World)) { return false; }
	for (std::size_t Index = 0; Index < Cells.size(); ++Index)
	{
		if ((NativeRefs[Index] != 0 && !Mesh->IsNodeRefValid(static_cast<NavNodeRef>(NativeRefs[Index]))) || !HasCompleteEdges(*Mesh, Index)) { return false; }
	}
	return true;
#else
	static_cast<void>(World); static_cast<void>(ExpectedRevision); return false;
#endif
}
ANavigationData* FBeliefRecastStorage::FindData(UWorld& World) noexcept
{
	UNavigationSystemV1* Navigation = UNavigationSystemV1::GetCurrent(&World);
	return Navigation != nullptr ? Navigation->GetDefaultNavDataInstance(FNavigationSystem::DontCreate) : nullptr;
}
EBeliefRecastStatus FBeliefRecastStorage::Measure(const FBeliefRecastRequest& Request, std::size_t& Width, std::size_t& Height, std::size_t& OutBytes) noexcept
{
	constexpr std::size_t MaxCells = 4096;
	constexpr double MinimumSpacingCm = 10.0, MaximumSpacingCm = 100'000.0, MaximumCoordinateCm = 1.0e11;
	const FVector& Minimum = Request.BoundsCm.Min;
	const FVector& Maximum = Request.BoundsCm.Max;
	if (!Request.BoundsCm.IsValid || Minimum.ContainsNaN() || Maximum.ContainsNaN()
		|| Minimum.GetAbsMax() > MaximumCoordinateCm || Maximum.GetAbsMax() > MaximumCoordinateCm
		|| Minimum.X > Maximum.X || Minimum.Y > Maximum.Y || Minimum.Z > Maximum.Z
		|| !(Request.SpacingCm >= MinimumSpacingCm && Request.SpacingCm <= MaximumSpacingCm)
		|| !(Request.SearchHeightCm > 0.0 && Request.SearchHeightCm <= MaximumSpacingCm)
		|| Request.MaxCells == 0 || Request.MaxCells > MaxCells
		|| Request.MaxPreparedBytes > static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)())) { return EBeliefRecastStatus::InvalidInput; }
	const double Columns = 1.0 + std::floor((Maximum.X - Minimum.X) / Request.SpacingCm);
	const double Rows = 1.0 + std::floor((Maximum.Y - Minimum.Y) / Request.SpacingCm);
	if (Columns > static_cast<double>(Request.MaxCells) || Rows > static_cast<double>(Request.MaxCells)) { return EBeliefRecastStatus::CapacityExceeded; }
	const auto CandidateWidth = static_cast<std::size_t>(Columns), CandidateHeight = static_cast<std::size_t>(Rows);
	constexpr std::size_t PerCell = sizeof(Beliefs::FBeliefNavigationCell) + sizeof(std::uint64_t);
	if (CandidateWidth > Request.MaxCells / CandidateHeight || Request.MaxPreparedBytes < sizeof(FBeliefRecastStorage)
		|| CandidateWidth * CandidateHeight > (Request.MaxPreparedBytes - sizeof(FBeliefRecastStorage)) / PerCell) { return EBeliefRecastStatus::CapacityExceeded; }
	Width = CandidateWidth; Height = CandidateHeight; OutBytes = Request.MaxPreparedBytes;
	return EBeliefRecastStatus::Ready;
}
EBeliefRecastStatus FBeliefRecastStorage::Build(const FBeliefRecastRequest& Request, std::size_t Width, std::size_t Height) noexcept
{
#if WITH_RECAST
	ARecastNavMesh* Mesh = Cast<ARecastNavMesh>(FindData(*Request.World));
	if (Mesh == nullptr) { return EBeliefRecastStatus::Unknown; }
	const std::size_t Count = Width * Height;
	const std::size_t ExtractionBytes = sizeof(FBeliefRecastStorage) + Count * (sizeof(Beliefs::FBeliefNavigationCell) + sizeof(std::uint64_t));
	if (ExtractionBytes >= Request.MaxPreparedBytes) { return EBeliefRecastStatus::CapacityExceeded; }
	if (!Cells.TryResize(Count) || !NativeRefs.TryResize(Count)) { return EBeliefRecastStatus::AllocationFailure; }
	if (Project(Request, *Mesh, Width) == 0) { return EBeliefRecastStatus::Unknown; }
	Connect(*Mesh, Width);
	for (auto& Cell : Cells) { std::sort(Cell.Neighbours.begin(), Cell.Neighbours.begin() + Cell.Count); }
	constexpr double MetresPerCentimetre = 0.01;
	const Beliefs::FBeliefNavigationInput Input{Request.Key, static_cast<std::uint32_t>(Width), static_cast<std::uint32_t>(Height),
		Request.BoundsCm.Min.X * MetresPerCentimetre, Request.BoundsCm.Min.Y * MetresPerCentimetre, Request.SpacingCm * MetresPerCentimetre, Cells};
	Beliefs::FBeliefNavigationLimits Limits;
	const auto Remaining = Request.MaxPreparedBytes - ExtractionBytes;
	Limits.MaxCells = Request.MaxCells; Limits.MaxPreparedBytes = Remaining; Limits.MaxColdPeakBytes = Remaining;
	Limits.MaxCanonicalBytes = (std::min)(Remaining, static_cast<std::size_t>((std::numeric_limits<std::uint32_t>::max)()));
	Limits.MaxOptionalCacheBytes = (std::min)(Limits.MaxOptionalCacheBytes, Remaining);
	Beliefs::FBeliefNavigationCapacity Capacity;
	const auto Measured = Beliefs::FBeliefNavigationSnapshot::Measure(Input, Limits, Capacity);
	if (Measured != Beliefs::EBeliefStatus::Ok) { return Measured == Beliefs::EBeliefStatus::CapacityExceeded ? EBeliefRecastStatus::CapacityExceeded : EBeliefRecastStatus::InvalidInput; }
	if (Capacity.ColdPeakBytes > Remaining || Capacity.ReservedBytes > Remaining) { return EBeliefRecastStatus::CapacityExceeded; }
	const auto Prepared = Beliefs::FBeliefNavigationSnapshot::Prepare(Input, Limits, Snapshot);
	if (Prepared != Beliefs::EBeliefStatus::Ok)
	{
		return Prepared == Beliefs::EBeliefStatus::AllocationFailure ? EBeliefRecastStatus::AllocationFailure
			: Prepared == Beliefs::EBeliefStatus::CapacityExceeded ? EBeliefRecastStatus::CapacityExceeded : EBeliefRecastStatus::InvalidInput;
	}
	BoundWorld = Request.World; BoundData = Mesh;
	NavRebuilt = Mesh->OnNavMeshUpdate.AddRaw(this, &FBeliefRecastStorage::Invalidate);
	LevelAdded = FWorldDelegates::LevelAddedToWorld.AddRaw(this, &FBeliefRecastStorage::OnLevelChanged);
	LevelRemoved = FWorldDelegates::LevelRemovedFromWorld.AddRaw(this, &FBeliefRecastStorage::OnLevelChanged);
	return EBeliefRecastStatus::Ready;
#else
	static_cast<void>(Request); static_cast<void>(Width); static_cast<void>(Height); return EBeliefRecastStatus::Unknown;
#endif
}
#if WITH_RECAST
void FBeliefRecastStorage::Invalidate() noexcept { bIsInvalidated = true; }
void FBeliefRecastStorage::OnLevelChanged(ULevel*, UWorld* World) noexcept
{
	if (BoundWorld.Get() == World) { Invalidate(); }
}
std::size_t FBeliefRecastStorage::Project(const FBeliefRecastRequest& Request, const ARecastNavMesh& Mesh, std::size_t Width) noexcept
{
	constexpr double MetresPerCentimetre = 0.01;
	const double HalfSpacing = Request.SpacingCm * 0.5;
	const FVector Extent(HalfSpacing, HalfSpacing, Request.SearchHeightCm);
	std::size_t Accepted = 0;
	for (std::size_t Index = 0; Index < Cells.size(); ++Index)
	{
		const FVector Point(Request.BoundsCm.Min.X + static_cast<double>(Index % Width) * Request.SpacingCm,
			Request.BoundsCm.Min.Y + static_cast<double>(Index / Width) * Request.SpacingCm, Request.BoundsCm.GetCenter().Z);
		auto& Cell = Cells[Index];
		if (!Mesh.HasCompleteDataInRadius(Point, HalfSpacing)) { continue; }
		Cell.State = Beliefs::EBeliefNavigationCellState::Blocked;
		FNavLocation Location;
		if (!Mesh.ProjectPoint(Point, Location, Extent) || !Mesh.IsNodeRefValid(Location.NodeRef) || Location.Location.ContainsNaN()) { continue; }
		Cell.PositionM = {Location.Location.X * MetresPerCentimetre, Location.Location.Y * MetresPerCentimetre, Location.Location.Z * MetresPerCentimetre};
		Cell.State = Beliefs::EBeliefNavigationCellState::Walkable;
		NativeRefs[Index] = static_cast<std::uint64_t>(Location.NodeRef); ++Accepted;
	}
	return Accepted;
}
void FBeliefRecastStorage::Connect(const ARecastNavMesh& Mesh, std::size_t Width) noexcept
{
	for (std::size_t Index = 0; Index < Cells.size(); ++Index)
	{
		if (Index % Width + 1 < Width) { ConnectPair(Mesh, Index, Index + 1); }
		if (Index + Width < Cells.size()) { ConnectPair(Mesh, Index, Index + Width); }
	}
}
void FBeliefRecastStorage::ConnectPair(const ARecastNavMesh& Mesh, std::size_t A, std::size_t B) noexcept
{
	auto& First = Cells[A]; auto& Second = Cells[B];
	if (First.State != Beliefs::EBeliefNavigationCellState::Walkable || Second.State != Beliefs::EBeliefNavigationCellState::Walkable) { return; }
	const FVector Start = ToCentimetres(First.PositionM), End = ToCentimetres(Second.PositionM);
	if (IsCompleteSegment(Mesh, Start, End) && Mesh.IsSegmentOnNavmesh(Start, End))
	{
		First.Neighbours[First.Count++] = static_cast<std::uint32_t>(B);
		Second.Neighbours[Second.Count++] = static_cast<std::uint32_t>(A);
	}
}
bool FBeliefRecastStorage::HasCompleteEdges(const ARecastNavMesh& Mesh, std::size_t Index) const noexcept
{
	const auto& Cell = Cells[Index]; const FVector Start = ToCentimetres(Cell.PositionM);
	for (std::size_t Link = 0; Link < Cell.Count; ++Link)
	{
		const auto Adjacent = Cell.Neighbours[Link];
		if (Adjacent > Index && !IsCompleteSegment(Mesh, Start, ToCentimetres(Cells[Adjacent].PositionM))) { return false; }
	}
	return true;
}
bool FBeliefRecastStorage::IsCompleteSegment(const ARecastNavMesh& Mesh, const FVector& Start, const FVector& End) noexcept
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
