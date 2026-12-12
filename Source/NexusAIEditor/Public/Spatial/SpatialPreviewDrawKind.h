#pragma once

#include <cstdint>

namespace Nexus::Spatial::Editor
{
enum class ESpatialPreviewDrawKind : std::uint8_t
{
	Origin,
	Target,
	Candidate,
	Pose,
	ClearRay,
	BlockedRay,
};
}
