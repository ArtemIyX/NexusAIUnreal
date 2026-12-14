#include "Beliefs/BeliefNavigationSnapshot.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace Nexus::Beliefs
{
namespace BeliefNavigationSnapshotDetail
{
constexpr std::size_t HeaderBytes = 64, CellBytes = 42, Neighbours = 4;
constexpr std::uint32_t Magic = 0x314e424e;
bool Position(FBeliefVector V) noexcept { return std::abs(V.X) <= 1e9 && std::abs(V.Y) <= 1e9 && std::abs(V.Z) <= 1e9; }
double DistanceSquared(FBeliefVector A, FBeliefVector B) noexcept
{
	const auto X = A.X - B.X, Y = A.Y - B.Y, Z = A.Z - B.Z; return X * X + Y * Y + Z * Z;
}
bool Add(std::size_t& Total, std::size_t Count, std::size_t Width, std::size_t Limit) noexcept
{
	if (Total > Limit || Count > (Limit - Total) / Width) { return false; }
	Total += Count * Width; return true;
}
struct FWriter
{
	std::span<std::byte> Bytes; std::size_t Offset = 0;
	void Put(std::uint64_t V, unsigned Width) noexcept { for (unsigned I = 0; I < Width; ++I) { Bytes[Offset++] = std::byte((V >> (8 * I)) & 255); } }
	void Real(double V) noexcept { Put(std::bit_cast<std::uint64_t>(V), 8); }
};
struct FReader
{
	std::span<const std::byte> Bytes; std::size_t Offset = 0; bool Valid = true;
	std::uint64_t Get(unsigned Width) noexcept
	{
		if (Width > Bytes.size() - Offset) { Valid = false; return 0; }
		std::uint64_t V = 0; for (unsigned I = 0; I < Width; ++I) { V |= std::uint64_t(std::to_integer<unsigned>(Bytes[Offset++])) << (8 * I); } return V;
	}
	double Real() noexcept { return std::bit_cast<double>(Get(8)); }
};
bool Overlap(const void* A, std::size_t AN, const void* B, std::size_t BN) noexcept
{
	if (!AN || !BN) { return false; }
	const auto AP = reinterpret_cast<std::uintptr_t>(A), BP = reinterpret_cast<std::uintptr_t>(B);
	return AP <= BP ? BP - AP < AN : AP - BP < BN;
}
EBeliefStatus ReadHeader(std::span<const std::byte> Bytes, const FBeliefNavigationLimits& Limits,
	FReader& Reader, FBeliefNavigationInput& Input, std::size_t& Count) noexcept
{
	if (Bytes.size() < HeaderBytes || Bytes.size() > Limits.MaxCanonicalBytes) { return EBeliefStatus::InvalidEvidence; }
	if (Reader.Get(4) != Magic || Reader.Get(2) != BeliefNavigationFormatVersion || Reader.Get(2) != 0 || Reader.Get(4) != Bytes.size()) { return EBeliefStatus::InvalidEvidence; }
	Input.Key.Id = Reader.Get(8); Input.Key.Revision = Reader.Get(8);
	Input.Width = static_cast<std::uint32_t>(Reader.Get(4)); Input.Height = static_cast<std::uint32_t>(Reader.Get(4));
	Input.OriginXM = Reader.Real(); Input.OriginYM = Reader.Real(); Input.SpacingM = Reader.Real();
	if (Reader.Get(4) != 0 || Input.Height == 0 || Input.Width == 0 || Input.Width > Limits.MaxCells / Input.Height) { return EBeliefStatus::InvalidEvidence; }
	Count = std::size_t(Input.Width) * Input.Height;
	if (Count > (Bytes.size() - Reader.Offset) / CellBytes || Count * CellBytes != Bytes.size() - Reader.Offset) { return EBeliefStatus::InvalidEvidence; }
	if (Input.Key.Id == 0 || Input.Key.Revision == 0 || !(Input.SpacingM > 0 && std::isfinite(Input.SpacingM))
		|| !Position({Input.OriginXM, Input.OriginYM, 0})
		|| !Position({Input.OriginXM + (Input.Width - 1) * Input.SpacingM, Input.OriginYM + (Input.Height - 1) * Input.SpacingM, 0})) { return EBeliefStatus::InvalidEvidence; }
	return EBeliefStatus::Ok;
}
std::uint32_t Root(std::span<std::uint32_t> Parents, std::uint32_t Index) noexcept
{
	while (Parents[Index] != Index) { Parents[Index] = Parents[Parents[Index]]; Index = Parents[Index]; }
	return Index;
}
}
FBeliefNavigationSnapshot::~FBeliefNavigationSnapshot() = default;
EBeliefStatus FBeliefNavigationSnapshot::Measure(const FBeliefNavigationInput& I, const FBeliefNavigationLimits& L, FBeliefNavigationCapacity& Out) noexcept
{
	if (L.MaxCells == 0 || L.MaxCells > UINT32_MAX || L.MaxPreparedBytes > static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)())
		|| L.MaxCanonicalBytes > UINT32_MAX || L.MaxColdPeakBytes > static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)()))
	{ return EBeliefStatus::InvalidSettings; }
	if (I.Key.Id == 0 || I.Key.Revision == 0 || I.Width == 0 || I.Height == 0
		|| !std::isfinite(I.OriginXM) || !std::isfinite(I.OriginYM) || !(I.SpacingM > 0 && std::isfinite(I.SpacingM))
		|| !BeliefNavigationSnapshotDetail::Position({I.OriginXM, I.OriginYM, 0})) { return EBeliefStatus::InvalidEvidence; }
	if (I.Width > L.MaxCells / I.Height || I.Cells.size() != std::size_t(I.Width) * I.Height) { return EBeliefStatus::CapacityExceeded; }
	if (!BeliefNavigationSnapshotDetail::Position({I.OriginXM + (I.Width - 1) * I.SpacingM, I.OriginYM + (I.Height - 1) * I.SpacingM, 0})) { return EBeliefStatus::InvalidEvidence; }
	for (std::size_t Index = 0; Index < I.Cells.size(); ++Index)
	{
		const auto& C = I.Cells[Index];
		if (C.State > EBeliefNavigationCellState::Walkable || C.Count > C.Neighbours.size()
			|| !BeliefNavigationSnapshotDetail::Position(C.PositionM) || (C.State != EBeliefNavigationCellState::Walkable && C.Count != 0)) { return EBeliefStatus::InvalidEvidence; }
		for (std::size_t Link = 0; Link < C.Count; ++Link)
		{
			const auto Target = C.Neighbours[Link];
			if (Target >= I.Cells.size() || Target == Index || (Link != 0 && C.Neighbours[Link - 1] >= Target)) { return EBeliefStatus::InvalidEvidence; }
			const auto& Other = I.Cells[Target];
			if (Other.State != EBeliefNavigationCellState::Walkable || Other.Count > Other.Neighbours.size()
				|| std::find(Other.Neighbours.begin(), Other.Neighbours.begin() + Other.Count, Index) == Other.Neighbours.begin() + Other.Count) { return EBeliefStatus::InvalidEvidence; }
		}
	}
	return MeasureCounts(I.Cells.size(), L, Out);
}
EBeliefStatus FBeliefNavigationSnapshot::MeasureCounts(std::size_t Count, const FBeliefNavigationLimits& L, FBeliefNavigationCapacity& Out) noexcept
{
	if (Count == 0 || Count > L.MaxCells) { return EBeliefStatus::CapacityExceeded; }
	std::size_t CanonicalBytes = BeliefNavigationSnapshotDetail::HeaderBytes;
	if (!BeliefNavigationSnapshotDetail::Add(CanonicalBytes, Count, BeliefNavigationSnapshotDetail::CellBytes, L.MaxCanonicalBytes)) { return EBeliefStatus::CapacityExceeded; }
	std::size_t Required = RuntimeSupport::SharedAllocationSize<FBeliefNavigationSnapshot>();
	if (!BeliefNavigationSnapshotDetail::Add(Required, Count, sizeof(FCell), L.MaxPreparedBytes)
		|| !BeliefNavigationSnapshotDetail::Add(Required, CanonicalBytes, 1, L.MaxPreparedBytes)) { return EBeliefStatus::CapacityExceeded; }
	std::size_t Cache = 0;
	if (!BeliefNavigationSnapshotDetail::Add(Cache, Count, BeliefNavigationSnapshotDetail::Neighbours * sizeof(FBeliefNavLocation), L.MaxOptionalCacheBytes)
		|| Cache > L.MaxPreparedBytes - Required) { Cache = 0; }
	std::size_t Peak = Required;
	if (!BeliefNavigationSnapshotDetail::Add(Peak, Count, sizeof(std::uint32_t) + sizeof(FBeliefNavigationCell), L.MaxColdPeakBytes)) { return EBeliefStatus::CapacityExceeded; }
	if (Cache > L.MaxColdPeakBytes - Peak) { Cache = 0; }
	Peak += Cache;
	Out = {Required, Cache, Required + Cache, Peak, Cache == 0 ? 4u : 5u}; return EBeliefStatus::Ok;
}
EBeliefStatus FBeliefNavigationSnapshot::Prepare(const FBeliefNavigationInput& I, const FBeliefNavigationLimits& L, FBeliefNavigationLease& Out) noexcept
{
	FBeliefNavigationCapacity C;
	const auto Status = Measure(I, L, C); if (Status != EBeliefStatus::Ok) { return Status; }
	auto Candidate = RuntimeSupport::TryMakeShared<FBeliefNavigationSnapshot>(FConstructionToken{});
	RuntimeSupport::FBuffer<std::uint32_t> Parents;
	const auto CanonicalBytes = BeliefNavigationSnapshotDetail::HeaderBytes + I.Cells.size() * BeliefNavigationSnapshotDetail::CellBytes;
	if (!Candidate || !Candidate->Cells.TryResize(I.Cells.size()) || !Candidate->Canonical.TryResize(CanonicalBytes) || !Parents.TryResize(I.Cells.size())) { return EBeliefStatus::AllocationFailure; }
	Candidate->Key = I.Key; Candidate->Width = I.Width; Candidate->Height = I.Height;
	Candidate->OriginXM = I.OriginXM; Candidate->OriginYM = I.OriginYM; Candidate->SpacingM = I.SpacingM;
	for (std::size_t Index = 0; Index < I.Cells.size(); ++Index)
	{
		Candidate->Cells[Index].Value = I.Cells[Index]; Parents[Index] = static_cast<std::uint32_t>(Index);
		auto& V = Candidate->Cells[Index].Value;
		if (V.State != EBeliefNavigationCellState::Walkable) { V.PositionM = {}; }
		for (std::size_t Link = V.Count; Link < V.Neighbours.size(); ++Link) { V.Neighbours[Link] = 0; }
	}
	for (std::size_t Index = 0; Index < I.Cells.size(); ++Index)
	{
		const auto& V = I.Cells[Index];
		for (std::size_t Link = 0; Link < V.Count; ++Link)
		{
			const auto A = BeliefNavigationSnapshotDetail::Root(Parents, static_cast<std::uint32_t>(Index));
			const auto B = BeliefNavigationSnapshotDetail::Root(Parents, V.Neighbours[Link]);
			Parents[(std::max)(A, B)] = (std::min)(A, B);
		}
	}
	Candidate->Stats.CellCount = static_cast<std::uint32_t>(I.Cells.size());
	for (std::size_t Index = 0; Index < I.Cells.size(); ++Index)
	{
		auto& Cell = Candidate->Cells[Index];
		if (Cell.Value.State == EBeliefNavigationCellState::Walkable)
		{
			Cell.Region = BeliefNavigationSnapshotDetail::Root(Parents, static_cast<std::uint32_t>(Index)) + 1;
			++Candidate->Stats.WalkableCells; Candidate->Stats.DirectedEdges += Cell.Value.Count;
		}
	}
	BeliefNavigationSnapshotDetail::FWriter W{Candidate->Canonical};
	W.Put(BeliefNavigationSnapshotDetail::Magic, 4); W.Put(BeliefNavigationFormatVersion, 2); W.Put(0, 2); W.Put(CanonicalBytes, 4);
	W.Put(I.Key.Id, 8); W.Put(I.Key.Revision, 8); W.Put(I.Width, 4); W.Put(I.Height, 4); W.Real(I.OriginXM); W.Real(I.OriginYM); W.Real(I.SpacingM); W.Put(0, 4);
	for (const auto& Cell : Candidate->Cells)
	{
		const auto& V = Cell.Value; W.Put(static_cast<std::uint8_t>(V.State), 1); W.Put(V.Count, 1);
		W.Real(V.PositionM.X); W.Real(V.PositionM.Y); W.Real(V.PositionM.Z);
		for (auto Neighbour : V.Neighbours) { W.Put(Neighbour, 4); }
	}
	if (C.OptionalCacheBytes != 0 && Candidate->Ordered.TryResize(I.Cells.size() * BeliefNavigationSnapshotDetail::Neighbours))
	{
		for (std::size_t Index = 0; Index < I.Cells.size(); ++Index)
		{
			const auto& V = Candidate->Cells[Index].Value;
			for (std::size_t Link = 0; Link < V.Count; ++Link) { Candidate->Ordered[Index * BeliefNavigationSnapshotDetail::Neighbours + Link] = Candidate->Location(V.Neighbours[Link]); }
		}
	}
	Candidate->Stats.CanonicalBytes = CanonicalBytes; Candidate->Stats.OptionalCacheBytes = Candidate->Ordered.capacity() * sizeof(FBeliefNavLocation);
	Candidate->Stats.ColdScratchBytes = I.Cells.size() * (sizeof(std::uint32_t) + sizeof(FBeliefNavigationCell));
	Candidate->Stats.ReservedBytes = C.RequiredBytes + Candidate->Stats.OptionalCacheBytes;
	Out = FBeliefNavigationLease(std::move(Candidate)); return EBeliefStatus::Ok;
}
EBeliefStatus FBeliefNavigationSnapshot::MeasureCanonical(std::span<const std::byte> Bytes, const FBeliefNavigationLimits& L, FBeliefNavigationCapacity& Out) noexcept
{
	if (BeliefNavigationSnapshotDetail::Overlap(Bytes.data(), Bytes.size(), &Out, sizeof(Out)) ||
		BeliefNavigationSnapshotDetail::Overlap(&L, sizeof(L), &Out, sizeof(Out))) { return EBeliefStatus::InvalidEvidence; }
	if (L.MaxCells == 0 || L.MaxCells > UINT32_MAX || L.MaxPreparedBytes > static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)())
		|| L.MaxCanonicalBytes > UINT32_MAX || L.MaxColdPeakBytes > static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)())) { return EBeliefStatus::InvalidSettings; }
	BeliefNavigationSnapshotDetail::FReader Reader{Bytes}; FBeliefNavigationInput Input;
	std::size_t Count = 0;
	const auto Header = BeliefNavigationSnapshotDetail::ReadHeader(Bytes, L, Reader, Input, Count);
	if (Header != EBeliefStatus::Ok) { return Header; }
	FBeliefNavigationCapacity Candidate;
	const auto Status = MeasureCounts(Count, L, Candidate);
	if (Status != EBeliefStatus::Ok) { return Status; }
	++Candidate.AllocationCount;
	Out = Candidate;
	return EBeliefStatus::Ok;
}
EBeliefStatus FBeliefNavigationSnapshot::Decode(std::span<const std::byte> Bytes, const FBeliefNavigationLimits& L, FBeliefNavigationLease& Out) noexcept
{
	BeliefNavigationSnapshotDetail::FReader R{Bytes}; FBeliefNavigationInput I;
	std::size_t Count = 0;
	const auto Header = BeliefNavigationSnapshotDetail::ReadHeader(Bytes, L, R, I, Count);
	if (Header != EBeliefStatus::Ok) { return Header; }
	FBeliefNavigationCapacity Capacity;
	const auto Measured = MeasureCounts(Count, L, Capacity);
	if (Measured != EBeliefStatus::Ok) { return Measured; }
	RuntimeSupport::FBuffer<FBeliefNavigationCell> Cells;
	if (!Cells.TryResize(Count)) { return EBeliefStatus::AllocationFailure; }
	for (auto& V : Cells)
	{
		V.State = static_cast<EBeliefNavigationCellState>(R.Get(1)); V.Count = static_cast<std::uint8_t>(R.Get(1));
		V.PositionM = {R.Real(), R.Real(), R.Real()}; for (auto& N : V.Neighbours) { N = static_cast<std::uint32_t>(R.Get(4)); }
	}
	I.Cells = Cells; FBeliefNavigationLease Candidate;
	const auto Status = Prepare(I, L, Candidate);
	if (Status != EBeliefStatus::Ok) { return Status; }
	if (!std::equal(Bytes.begin(), Bytes.end(), Candidate->Canonical.begin(), Candidate->Canonical.end())) { return EBeliefStatus::InvalidEvidence; }
	Out = std::move(Candidate); return EBeliefStatus::Ok;
}
const FBeliefNavigationSnapshot::FCell* FBeliefNavigationSnapshot::FindNode(std::uint64_t Node) const noexcept
{
	return Node == 0 || Node > Cells.size() || Cells[static_cast<std::size_t>(Node - 1)].Value.State != EBeliefNavigationCellState::Walkable ? nullptr : &Cells[static_cast<std::size_t>(Node - 1)];
}
FBeliefNavLocation FBeliefNavigationSnapshot::Location(std::size_t Index) const noexcept { return {Cells[Index].Value.PositionM, Index + 1, Cells[Index].Region, 0}; }
EBeliefNavigationStatus FBeliefNavigationSnapshot::Project(const FBeliefVector& P, double Radius, FBeliefNavLocation& Out) const noexcept
{
	const auto X = (P.X - OriginXM) / SpacingM, Y = (P.Y - OriginYM) / SpacingM, RadiusCells = Radius / SpacingM;
	if (!(X >= -.5 && Y >= -.5 && X < double(Width) - .5 && Y < double(Height) - .5)
		|| !(Radius >= 0 && std::isfinite(Radius)) || !std::isfinite(P.Z)) { return EBeliefNavigationStatus::Unknown; }
	const auto Column = static_cast<std::size_t>(X + .5), Row = static_cast<std::size_t>(Y + .5);
	if (Cells[Row * Width + Column].Value.State == EBeliefNavigationCellState::Unknown) { return EBeliefNavigationStatus::Unknown; }
	const auto BeginX = static_cast<std::size_t>((std::max)(0.0, std::floor(X - RadiusCells)));
	const auto BeginY = static_cast<std::size_t>((std::max)(0.0, std::floor(Y - RadiusCells)));
	const auto EndX = static_cast<std::size_t>((std::min)(double(Width - 1), std::ceil(X + RadiusCells)));
	const auto EndY = static_cast<std::size_t>((std::min)(double(Height - 1), std::ceil(Y + RadiusCells)));
	std::size_t Best = Cells.size(); double Distance = Radius * Radius;
	for (std::size_t YIndex = BeginY; YIndex <= EndY; ++YIndex)
	{
		for (std::size_t XIndex = BeginX; XIndex <= EndX; ++XIndex)
		{
			const auto Index = YIndex * Width + XIndex; const auto& Cell = Cells[Index].Value;
			const auto D = BeliefNavigationSnapshotDetail::DistanceSquared(Cell.PositionM, P);
			if (Cell.State == EBeliefNavigationCellState::Walkable && (D < Distance || (Best == Cells.size() && D == Distance))) { Best = Index; Distance = D; }
		}
	}
	if (Best == Cells.size()) { return EBeliefNavigationStatus::Blocked; }
	Out = Location(Best); return EBeliefNavigationStatus::Available;
}
bool FBeliefNavigationSnapshot::TryGetOrderedNeighbours(const FBeliefNavLocation& From, std::span<const FBeliefNavLocation>& Out) const noexcept
{
	const auto* Cell = FindNode(From.Node);
	if (!Cell || Cell->Region != From.Region || Ordered.empty()) { return false; }
	const auto Values = std::span<const FBeliefNavLocation>{Ordered}.subspan(static_cast<std::size_t>(From.Node - 1) * BeliefNavigationSnapshotDetail::Neighbours, Cell->Value.Count);
	if (From.Destination == 0) { Out = Values; return true; }
	for (const auto& Value : Values) { if (Value.Node == From.Destination) { Out = {&Value, 1}; return true; } }
	return false;
}
FBeliefNavNeighbours FBeliefNavigationSnapshot::Neighbours(const FBeliefNavLocation& From, std::span<FBeliefNavLocation> Out) const noexcept
{
	const auto* Cell = FindNode(From.Node); if (!Cell || Cell->Region != From.Region) { return {}; }
	if (From.Destination == 0 && Cell->Value.Count <= Out.size())
	{
		for (std::size_t Link = 0; Link < Cell->Value.Count; ++Link) { Out[Link] = Location(Cell->Value.Neighbours[Link]); }
		return {EBeliefNavigationStatus::Available, Cell->Value.Count};
	}
	if (From.Destination != 0 && !Out.empty())
	{
		for (std::size_t Link = 0; Link < Cell->Value.Count; ++Link)
		{
			const auto Value = Location(Cell->Value.Neighbours[Link]); if (Value.Node == From.Destination) { Out.front() = Value; return {EBeliefNavigationStatus::Available, 1}; }
		}
	}
	return {};
}
EBeliefNavigationStatus FBeliefNavigationSnapshot::Step(const FBeliefNavLocation& From, const FBeliefNavLocation& Toward, double MaxDistance, FBeliefNavLocation& Out) const noexcept
{
	const auto* Start = FindNode(From.Node); const auto* End = FindNode(Toward.Node);
	if (!Start || !End || Start->Region != From.Region || End->Region != Start->Region || !(MaxDistance >= 0 && std::isfinite(MaxDistance))) { return EBeliefNavigationStatus::Unknown; }
	if ((From.Destination != 0 && From.Destination != Toward.Node)
		|| std::find(Start->Value.Neighbours.begin(), Start->Value.Neighbours.begin() + Start->Value.Count, Toward.Node - 1) == Start->Value.Neighbours.begin() + Start->Value.Count) { return EBeliefNavigationStatus::Blocked; }
	const auto Destination = End->Value.PositionM;
	const auto Distance = std::sqrt(BeliefNavigationSnapshotDetail::DistanceSquared(From.PositionM, Destination));
	if (!std::isfinite(Distance)) { return EBeliefNavigationStatus::Unknown; }
	if (Distance <= MaxDistance) { Out = Location(static_cast<std::size_t>(Toward.Node - 1)); }
	else
	{
		const auto Alpha = MaxDistance / Distance;
		Out = {{std::lerp(From.PositionM.X, Destination.X, Alpha), std::lerp(From.PositionM.Y, Destination.Y, Alpha), std::lerp(From.PositionM.Z, Destination.Z, Alpha)}, From.Node, From.Region, Toward.Node};
	}
	return EBeliefNavigationStatus::Available;
}
}
