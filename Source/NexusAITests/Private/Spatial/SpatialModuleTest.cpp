#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Spatial/SpatialNavSnapshot.h"
#include "Modules/ModuleManager.h"

namespace Nexus::Spatial::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialModuleTest, "NexusAI.Spatial.Module",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialModuleTest::RunTest(const FString&)
{
	TestTrue(TEXT("NexusSpatial is registered with Unreal"), FModuleManager::Get().IsModuleLoaded(TEXT("NexusSpatial")));
	const FSpatialRevision Revision{{1, 9}, 1, 1, 1};
	const FSpatialBoundary Edges[]
	{
		{2, 1, {-4, -4, 0}, {0, -4, 0}, ESpatialBoundaryKind::DropOff},
		{1, 1, {0, -1, 0}, {0, 1, 0}, ESpatialBoundaryKind::Obstacle},
	};
	FSpatialNavLease Snapshot;
	return TestTrue(TEXT("A second module can link the public snapshot constructor"),
		FSpatialNavSnapshot::Create(Revision, Edges, Snapshot) == ESpatialStatus::Ready
			&& Snapshot && Snapshot->GetRevision() == Revision
			&& Snapshot->GetBoundaries().size() == 2 && Snapshot->GetBoundaries().front().Id == 1);
}
}
#endif
