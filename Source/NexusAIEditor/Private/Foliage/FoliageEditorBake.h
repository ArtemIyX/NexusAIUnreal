#pragma once

#include "Foliage/Data/Enums/FoliageBuildStatus.h"

namespace Nexus::Foliage
{
struct FFoliageEditorBakeRequest;
struct FFoliageEditorBakeOutput;
struct FFoliageEditorGeometry;
struct FFoliageProfile;

class FFoliageEditorBake
{
public:
	// Extract source LOD0 on the game thread, fit a portable profile and cook it.
	[[nodiscard]] static EFoliageBuildStatus Bake(
		const FFoliageEditorBakeRequest& Request, FFoliageEditorBakeOutput& Output);

private:
	[[nodiscard]] static bool IsGeometryValid(
		const FFoliageEditorGeometry& Geometry, const FFoliageProfile& Profile) noexcept;
	static void HashGeometrySettings(
		FFoliageEditorGeometry& Geometry, const FFoliageProfile& Profile, bool bHasSplit) noexcept;
};
}
