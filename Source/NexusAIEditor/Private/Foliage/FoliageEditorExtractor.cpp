#include "FoliageEditorExtractor.h"
#include "FoliageEditorBakeRequest.h"
#include "FoliageEditorGeometry.h"
#include "Engine/Texture2D.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"

namespace Nexus::Foliage
{
EFoliageBuildStatus FFoliageEditorExtractor::LoadOpacity(
	const FFoliageEditorSlotOpacity& Slot, int64& RemainingBytes, FFoliageMaskedSurface& Output)
{
	if (!(Slot.Coverage >= 0.0 && Slot.Coverage <= 1.0 && Slot.Clip >= 0.0 && Slot.Clip <= 1.0))
	{
		return EFoliageBuildStatus::InvalidInput;
	}
	Output.Coverage = Slot.Coverage;
	Output.Clip = Slot.Clip;
	if (Slot.Mask == nullptr)
	{
		return EFoliageBuildStatus::Ready;
	}
	FTextureSource& Source = Slot.Mask->Source;
	Output.Width = Source.GetSizeX();
	Output.Height = Source.GetSizeY();
	const ETextureSourceFormat Format = Source.GetFormat();
	Output.Channels = Format == TSF_BGRA8 ? 4 : 1;
	constexpr int64 MaxMaskDimension = 16384;
	if (Output.Width > MaxMaskDimension || Output.Height > MaxMaskDimension)
	{
		return EFoliageBuildStatus::Capacity;
	}
	if (Source.GetNumBlocks() != 1 || Source.GetNumLayers() != 1 || Source.GetNumSlices() != 1
		|| (Format != TSF_G8 && Format != TSF_BGRA8) || Output.Width <= 0 || Output.Height <= 0)
	{
		return EFoliageBuildStatus::InvalidInput;
	}
	if (Output.Width > RemainingBytes / Output.Height / Output.Channels)
	{
		return EFoliageBuildStatus::Capacity;
	}
	const int64 Bytes = Output.Width * Output.Height * Output.Channels;
	if (!Source.GetMipData(Output.Bytes, 0) || Output.Bytes.Num() != Bytes)
	{
		return EFoliageBuildStatus::InvalidInput;
	}
	RemainingBytes -= Bytes;
	return EFoliageBuildStatus::Ready;
}

void FFoliageEditorExtractor::HashBytes(FFoliageEditorGeometry& G, const void* Data, const int64 Bytes) noexcept
{
	const uint8* Raw = static_cast<const uint8*>(Data);
	for (int64 Index = 0; Index < Bytes; ++Index)
	{
		G.Hash ^= Raw[Index];
		G.Hash *= 1099511628211ull;
	}
}

EFoliageBuildStatus FFoliageEditorExtractor::LoadSurfaces(const FFoliageEditorBakeRequest& R, FFoliageEditorGeometry& G)
{
	int64 Remaining = R.MaxMaskBytes;
	G.Surfaces.Reserve(R.Opacity.Num());
	for (const FFoliageEditorSlotOpacity& Slot : R.Opacity)
	{
		FFoliageMaskedSurface Surface;
		const EFoliageBuildStatus Status = LoadOpacity(Slot, Remaining, Surface);
		if (Status != EFoliageBuildStatus::Ready)
		{
			return Status;
		}
		HashBytes(G, &Surface.Width, sizeof(Surface.Width));
		HashBytes(G, &Surface.Height, sizeof(Surface.Height));
		HashBytes(G, &Surface.Channels, sizeof(Surface.Channels));
		HashBytes(G, &Surface.Coverage, sizeof(Surface.Coverage));
		HashBytes(G, &Surface.Clip, sizeof(Surface.Clip));
		HashBytes(G, Surface.Bytes.GetData(), Surface.Bytes.Num());
		G.Surfaces.Add(MoveTemp(Surface));
	}
	return EFoliageBuildStatus::Ready;
}

int32 FFoliageEditorExtractor::FindSlot(const FFoliageEditorBakeRequest& R, const FName& Slot) noexcept
{
	int32 Match = INDEX_NONE;
	for (int32 Index = 0; Index < R.Opacity.Num(); ++Index)
	{
		if (R.Opacity[Index].ImportedSlot == Slot)
		{
			if (Match != INDEX_NONE)
			{
				return INDEX_NONE;
			}
			Match = Index;
		}
	}
	return Match;
}

bool FFoliageEditorExtractor::ReadTriangles(
	const FMeshDescription& Mesh, const FFoliageEditorBakeRequest& R, FFoliageEditorGeometry& G)
{
	const FStaticMeshConstAttributes Attributes(Mesh);
	const TVertexAttributesConstRef<FVector3f> Positions = Mesh.GetVertexPositions();
	const TVertexInstanceAttributesConstRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
	const TPolygonGroupAttributesConstRef<FName> Slots = Attributes.GetPolygonGroupMaterialSlotNames();
	if (!UVs.IsValid() || UVs.GetNumChannels() == 0 || !Slots.IsValid())
	{
		return false;
	}
	G.Triangles.Reserve(Mesh.Triangles().Num());
	for (const FTriangleID ID : Mesh.Triangles().GetElementIDs())
	{
		const TArrayView<const FVertexID> Vertices = Mesh.GetTriangleVertices(ID);
		const TArrayView<const FVertexInstanceID> Instances = Mesh.GetTriangleVertexInstances(ID);
		FFoliageLeafTriangle Triangle;
		Triangle.Surface = FindSlot(R, Slots[Mesh.GetTrianglePolygonGroup(ID)]);
		if (Triangle.Surface == INDEX_NONE)
		{
			return false;
		}
		HashBytes(G, &Triangle.Surface, sizeof(Triangle.Surface));
		for (int32 Index = 0; Index < 3; ++Index)
		{
			const FVector3f Position = Positions[Vertices[Index]];
			const FVector2f UV = UVs.Get(Instances[Index], 0);
			constexpr float MaxLocalCentimetres = 100000000.0f;
			if (Position.ContainsNaN() || UV.ContainsNaN() || Position.GetAbsMax() > MaxLocalCentimetres)
			{
				return false;
			}
			HashBytes(G, &Position.X, sizeof(Position.X));
			HashBytes(G, &Position.Y, sizeof(Position.Y));
			HashBytes(G, &Position.Z, sizeof(Position.Z));
			HashBytes(G, &UV.X, sizeof(UV.X));
			HashBytes(G, &UV.Y, sizeof(UV.Y));
			Triangle.VertexIds[Index] = Vertices[Index].GetValue();
			HashBytes(G, &Triangle.VertexIds[Index], sizeof(Triangle.VertexIds[Index]));
			Triangle.Positions[Index] = FVector(Position);
			Triangle.UVs[Index] = FVector2D(UV);
		}
		G.Triangles.Add(Triangle);
	}
	return !G.Triangles.IsEmpty();
}

EFoliageBuildStatus FFoliageEditorExtractor::Extract(
	const FMeshDescription& Mesh, const FFoliageEditorBakeRequest& R, FFoliageEditorGeometry& G)
{
	constexpr int32 MaxMaterialSlots = 256;
	if (Mesh.Triangles().Num() > R.MaxTriangles || R.MaxMaskBytes < 0 || R.Opacity.Num() > MaxMaterialSlots)
	{
		return EFoliageBuildStatus::Capacity;
	}
	const EFoliageBuildStatus Status = LoadSurfaces(R, G);
	if (Status != EFoliageBuildStatus::Ready)
	{
		return Status;
	}
	return ReadTriangles(Mesh, R, G) ? EFoliageBuildStatus::Ready : EFoliageBuildStatus::InvalidInput;
}
}
