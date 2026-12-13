#pragma once

#include "Spatial/SpatialQueryCandidateDiagnostic.h"
#include "Spatial/SpatialQueryLimits.h"
#include "Spatial/SpatialQueryRayDiagnostic.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include <array>
#include <span>

namespace Nexus::Spatial
{
class FSpatialQueryDiagnostics;
using FSpatialQueryDiagnosticsLease = RuntimeSupport::TShared<const FSpatialQueryDiagnostics>;

class FSpatialQueryDiagnostics
{
public:
	static constexpr std::size_t MaxRecordedRays = 128;
	[[nodiscard]] std::span<const FSpatialQueryCandidateDiagnostic> GetCandidates() const noexcept
	{
		return std::span{Candidates}.first(CandidateCount);
	}
	[[nodiscard]] std::span<const FSpatialQueryRayDiagnostic> GetRays() const noexcept
	{
		return std::span{Rays}.first(RayCount);
	}
	[[nodiscard]] std::size_t GetOmittedRays() const noexcept { return OmittedRays; }
	[[nodiscard]] std::size_t GetPreparedStorageBytes() const noexcept { return sizeof(*this); }

private:
	friend class FSpatialQueryJobData;
	friend class FSpatialQueryDiagnosticsPublicationPool;

	void Reset() noexcept
	{
		for (auto& Candidate : Candidates)
		{
			Candidate = {};
		}
		for (auto& Ray : Rays)
		{
			Ray = {};
		}
		CandidateCount = 0;
		RayCount = 0;
		OmittedRays = 0;
	}
	std::array<FSpatialQueryCandidateDiagnostic, FSpatialQueryLimits::MaxCandidates> Candidates;
	std::array<FSpatialQueryRayDiagnostic, MaxRecordedRays> Rays;
	std::size_t CandidateCount = 0;
	std::size_t RayCount = 0;
	std::size_t OmittedRays = 0;
};
}
