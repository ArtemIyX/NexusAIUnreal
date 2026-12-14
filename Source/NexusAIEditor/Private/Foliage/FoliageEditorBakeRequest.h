#pragma once

#include "Foliage/Data/Structs/FoliageProfile.h"
#include "FoliageEditorSlotOpacity.h"
#include "Containers/ArrayView.h"

class UStaticMesh;

namespace Nexus::Foliage
{
struct FFoliageEditorBakeRequest
{
	const UStaticMesh* Mesh = nullptr;
	FFoliageProfile Authored{}; // Author a stable key, shape radii and split in metres.
	TConstArrayView<FFoliageEditorSlotOpacity> Opacity{};
	bool bHasHeightSplit = false;
	bool bHasAuthoredDefault = false;
	double HoldoutTolerance = 0.1;
	int32 MaxTriangles = 100000;
	int64 MaxMaskBytes = 64 * 1024 * 1024;
};
}
