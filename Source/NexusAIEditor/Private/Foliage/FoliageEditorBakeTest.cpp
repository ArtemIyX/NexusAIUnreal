#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Foliage/Bake/FoliageCook.h"
#include "FoliageEditorBake.h"
#include "FoliageEditorBakeOutput.h"
#include "FoliageEditorBakeRequest.h"
#include "FoliageEditorExtractor.h"
#include "FoliageEditorSampler.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"
#include <algorithm>
#include <limits>

namespace Nexus::Foliage
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFoliageEditorBakeTest, "NexusAI.Foliage.EditorBake",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FFoliageEditorTestCard
{
public:
	static void Add(FMeshDescription& Mesh, const FPolygonGroupID Group)
	{
		FStaticMeshAttributes Attributes(Mesh);
		TVertexAttributesRef<FVector3f> Positions = Mesh.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
		const FVector3f Corners[] = {{0, -50, -50}, {0, 50, -50}, {0, 50, 50}, {0, -50, 50}};
		const FVector2f TextureCorners[] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
		FVertexInstanceID Instances[4];
		for (int32 I = 0; I < UE_ARRAY_COUNT(Corners); ++I)
		{
			const FVertexID Vertex = Mesh.CreateVertex();
			Positions[Vertex] = Corners[I];
			Instances[I] = Mesh.CreateVertexInstance(Vertex);
			UVs.Set(Instances[I], 0, TextureCorners[I]);
		}
		const FVertexInstanceID Lower[] = {Instances[0], Instances[1], Instances[2]};
		const FVertexInstanceID Upper[] = {Instances[0], Instances[2], Instances[3]};
		(void)Mesh.CreateTriangle(Group, MakeArrayView(Lower));
		(void)Mesh.CreateTriangle(Group, MakeArrayView(Upper));
	}
};

bool FFoliageEditorBakeTest::RunTest(const FString& /*Parameters*/)
{
	UStaticMesh* Mesh = NewObject<UStaticMesh>(GetTransientPackage());
	UTexture2D* Mask = NewObject<UTexture2D>(GetTransientPackage());
	if (!TestTrue(TEXT("Create transient editor mesh and mask"), IsValid(Mesh) && IsValid(Mask)))
	{
		return false;
	}
	const uint8 Texels[] = {255, 0, 0, 255};
	Mask->Source.Init(2, 2, 1, 1, TSF_G8, Texels);
	FMeshDescription Geometry;
	FStaticMeshAttributes Attributes(Geometry);
	Attributes.Register();
	Attributes.GetVertexInstanceUVs().SetNumChannels(1);
	const FPolygonGroupID Group = Geometry.CreatePolygonGroup();
	const FName Leaves(TEXT("Leaves"));
	Attributes.GetPolygonGroupMaterialSlotNames()[Group] = Leaves;
	FFoliageEditorTestCard::Add(Geometry, Group);
	const FFoliageEditorSlotOpacity Surface{Leaves, Mask, 0.5, 0.5};
	FFoliageEditorBakeRequest Request{Mesh, {1, 0, 0, {1, 1, 1}}, MakeArrayView(&Surface, 1)};
	Request.HoldoutTolerance = 1.0;
	const FFoliageEditorChord Diagonal{{-100, -25, -25}, {200, 0, 0}};
	const FFoliageEditorChord Transparent{{-100, 25, -25}, {200, 0, 0}};
	FFoliageEditorGeometry Extracted;
	if (!TestTrue(TEXT("Extract LOD triangles and source opacity"),
			FFoliageEditorExtractor::Extract(Geometry, Request, Extracted) == EFoliageBuildStatus::Ready))
	{
		return false;
	}
	TestTrue(TEXT("One card counts once on the shared diagonal"),
		FFoliageEditorSampler::Sample(Extracted, Diagonal).Transmittance == 0.5);
	TestTrue(TEXT("Transparent mask texels leave transmission unchanged"),
		FFoliageEditorSampler::Sample(Extracted, Transparent).Transmittance == 1.0);
	FFoliageEditorTestCard::Add(Geometry, Group);
	FFoliageEditorGeometry Overlaid;
	if (!TestTrue(TEXT("Independent overlaid cards each contribute"),
			FFoliageEditorExtractor::Extract(Geometry, Request, Overlaid) == EFoliageBuildStatus::Ready
				&& FFoliageEditorSampler::Sample(Overlaid, Diagonal).Transmittance == 0.25))
	{
		return false;
	}

	Mesh->SetNumSourceModels(1);
	if (!TestNotNull(TEXT("Store transient LOD0 description"), Mesh->CreateMeshDescription(0, MoveTemp(Geometry))))
	{
		return false;
	}
	FFoliageEditorBakeOutput First;
	FFoliageEditorBakeOutput Second;
	FFoliageCookedData Decoded;
	if (!TestTrue(TEXT("Repeated editor bake emits identical decodable data"),
			FFoliageEditorBake::Bake(Request, First) == EFoliageBuildStatus::Ready
				&& FFoliageEditorBake::Bake(Request, Second) == EFoliageBuildStatus::Ready
				&& std::ranges::equal(First.CookedProfile, Second.CookedProfile)
				&& FFoliageCook::Decode(First.CookedProfile, {}, Decoded) == EFoliageBuildStatus::Ready
				&& Decoded.Profiles.size() == 1 && Decoded.Profiles.front().SigmaLow > 0.0))
	{
		return false;
	}
	Request.Authored.RadiiMetres.X = std::numeric_limits<double>::infinity();
	return TestTrue(TEXT("Reject a non-finite shape before sampling and preserve the last cook"),
		FFoliageEditorBake::Bake(Request, Second) == EFoliageBuildStatus::InvalidInput
			&& std::ranges::equal(First.CookedProfile, Second.CookedProfile));
}
}
#endif
