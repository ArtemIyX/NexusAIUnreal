#pragma once

#include "Spatial/SpatialExposureCell.h"
#include "Spatial/SpatialExposureGrid.h"
#include "Spatial/SpatialExposureCoverage.h"
#include "Spatial/SpatialPoint.h"
#include "Spatial/SpatialRevision.h"
#include "Spatial/SpatialStatus.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include <span>

namespace Nexus::Spatial
{
class FSpatialExposureRaster;
using FSpatialExposureLease = RuntimeSupport::TShared<const FSpatialExposureRaster>;

class NEXUSSPATIAL_API FSpatialExposureRaster
{
	class FConstructionToken
	{
		friend class FSpatialExposureRaster;
		FConstructionToken() noexcept = default;
	};

public:
	static constexpr std::size_t MaxAxis = 64;
	static constexpr std::size_t MaxCells = MaxAxis * MaxAxis;
	static constexpr std::size_t MaxBytes = 64 * 1024;
	static constexpr double MaxCoordinate = 1.0e12;
	explicit FSpatialExposureRaster(FConstructionToken) noexcept;
	[[nodiscard]] const FSpatialRevision& GetSource() const noexcept { return Source; }
	[[nodiscard]] const FSpatialExposureGrid& GetGrid() const noexcept { return Grid; }
	[[nodiscard]] std::span<const FSpatialExposureCell> GetCells() const noexcept { return {Cells.data(), Cells.size()}; }
	// Includes the shared control and actual cell capacity, excluding allocator metadata.
	[[nodiscard]] std::size_t GetRetainedStorageBytes() const noexcept;

	// The row-major input is copied. A hole contributes worst-case normalized exposure where traversed.
	[[nodiscard]] static ESpatialStatus Build(const FSpatialRevision& Revision, const FSpatialExposureGrid& Grid,
		std::span<const FSpatialExposureCell> Input, FSpatialExposureLease& Out) noexcept;

	// Returns the exposure fraction along a bounded straight XY segment. Integrators multiply it by 3D length.
	[[nodiscard]] double Measure(const FSpatialPoint& Start, const FSpatialPoint& End, ESpatialExposureCoverage& Coverage) const noexcept;
	[[nodiscard]] static bool Fits(const FSpatialPoint& Point) noexcept;

private:
	[[nodiscard]] double MeasureHalf(const FSpatialPoint& Start, const FSpatialPoint& End,
		ESpatialExposureCoverage& Coverage) const noexcept;

	FSpatialRevision Source;
	FSpatialExposureGrid Grid;
	RuntimeSupport::FBuffer<FSpatialExposureCell> Cells;
};
}
