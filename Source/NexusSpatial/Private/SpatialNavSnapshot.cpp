#include "Spatial/SpatialNavSnapshot.h"
#include "Spatial/SpatialLimits.h"
#include <algorithm>
#include <utility>

namespace Nexus::Spatial
{
class FSpatialBoundaryChecks
{
public:
	[[nodiscard]] static bool IsValid(const FSpatialBoundary& Edge) noexcept
	{
		return Edge.Id != 0 && Edge.Polygon != 0 && Edge.Start.IsFinite() && Edge.End.IsFinite()
			&& (Edge.Start.X != Edge.End.X || Edge.Start.Y != Edge.End.Y) && Edge.Kind <= ESpatialBoundaryKind::DropOff;
	}

	[[nodiscard]] static bool SortsBefore(const FSpatialBoundary& First, const FSpatialBoundary& Second) noexcept
	{
		return First.Id < Second.Id;
	}

	[[nodiscard]] static bool HasSameId(const FSpatialBoundary& First, const FSpatialBoundary& Second) noexcept
	{
		return First.Id == Second.Id;
	}
};

FSpatialNavSnapshot::FSpatialNavSnapshot(FConstructionToken) noexcept
{
}

std::uint64_t FSpatialNavSnapshot::GetRetainedStorageBytes() const noexcept
{
	return RuntimeSupport::SharedAllocationSize<FSpatialNavSnapshot>() + Boundaries.capacity() * sizeof(FSpatialBoundary);
}

ESpatialStatus FSpatialNavSnapshot::Create(const FSpatialRevision& Revision,
	std::span<const FSpatialBoundary> Input, FSpatialNavLease& Out) noexcept
{
	if (!Revision.IsValid())
	{
		return ESpatialStatus::InvalidInput;
	}
	if (Input.size() > FSpatialLimits::MaxBoundaries || Input.size() > FSpatialLimits::MaxNavBytes / sizeof(FSpatialBoundary))
	{
		return ESpatialStatus::Capacity;
	}
	if (!std::all_of(Input.begin(), Input.end(), &FSpatialBoundaryChecks::IsValid))
	{
		return ESpatialStatus::InvalidInput;
	}
	RuntimeSupport::TShared<FSpatialNavSnapshot> Candidate = RuntimeSupport::TryMakeShared<FSpatialNavSnapshot>(FConstructionToken{});
	if (!Candidate)
	{
		return ESpatialStatus::AllocationFailure;
	}
	if (!Input.empty())
	{
		RuntimeSupport::FBuffer<FSpatialBoundary>& Boundaries = Candidate->Boundaries;
		if (!Boundaries.TryAssign(Input.begin(), Input.end()))
		{
			return ESpatialStatus::AllocationFailure;
		}
		std::sort(Boundaries.begin(), Boundaries.end(), &FSpatialBoundaryChecks::SortsBefore);
		if (std::adjacent_find(Boundaries.begin(), Boundaries.end(), &FSpatialBoundaryChecks::HasSameId) != Boundaries.end())
		{
			return ESpatialStatus::InvalidInput;
		}
	}
	Candidate->Revision = Revision;
	Out = std::move(Candidate);
	return ESpatialStatus::Ready;
}
}
