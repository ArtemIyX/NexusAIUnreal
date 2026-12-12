#pragma once

#include "Spatial/SpatialCoverKey.h"
#include "Spatial/SpatialQuerySource.h"

namespace Nexus::Spatial
{
struct FSpatialQueryKey
{
	ESpatialQuerySource Source = ESpatialQuerySource::Cover;
	FSpatialCoverKey Point;

	[[nodiscard]] bool operator==(const FSpatialQueryKey&) const noexcept = default;
};
}
