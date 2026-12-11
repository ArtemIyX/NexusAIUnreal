#pragma once

#include "Foliage/Data/Enums/FoliageBuildStatus.h"
#include "CoreTypes.h"

struct FMeshDescription;
class FName;

namespace Nexus::Foliage
{
struct FFoliageEditorBakeRequest;
struct FFoliageEditorGeometry;
struct FFoliageEditorSlotOpacity;
struct FFoliageMaskedSurface;

class FFoliageEditorExtractor
{
public:
	[[nodiscard]] static EFoliageBuildStatus Extract(
		const FMeshDescription& Mesh, const FFoliageEditorBakeRequest& Request, FFoliageEditorGeometry& Geometry);

	static void HashBytes(FFoliageEditorGeometry& Geometry, const void* Data, int64 Bytes) noexcept;

private:
	[[nodiscard]] static EFoliageBuildStatus LoadSurfaces(
		const FFoliageEditorBakeRequest& Request, FFoliageEditorGeometry& Geometry);
	[[nodiscard]] static EFoliageBuildStatus LoadOpacity(
		const FFoliageEditorSlotOpacity& Slot, int64& RemainingBytes, FFoliageMaskedSurface& Output);
	[[nodiscard]] static int32 FindSlot(const FFoliageEditorBakeRequest& Request, const FName& Slot) noexcept;
	[[nodiscard]] static bool ReadTriangles(
		const FMeshDescription& Mesh, const FFoliageEditorBakeRequest& Request, FFoliageEditorGeometry& Geometry);
};
}
