#include "SpatialAssetIntegration.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

namespace Nexus::Spatial::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialAssetMigrationTest, "NexusAI.Spatial.Integration.AssetAudit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialAssetMigrationTest::RunTest(const FString&)
{
	return TestTrue(TEXT("Mounted owned packages load and compile without legacy Spatial host references"), AuditSpatialAssets());
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialAssetClassConstraintTest, "NexusAI.Spatial.Integration.AssetClassConstraints",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialAssetClassConstraintTest::RunTest(const FString&)
{
	return TestTrue(TEXT("Empty hard and soft class properties reject declared legacy constraints and allow the current host class"),
		AuditSpatialClassConstraints());
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialAssetAuditLifecycleTest, "NexusAI.Spatial.Integration.AssetAuditLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialAssetAuditLifecycleTest::RunTest(const FString&)
{
	return TestTrue(TEXT("Auditing a newly loaded native fixture world deinitializes it before GC and preserves existing worlds"),
		AuditSpatialAssetLifecycle());
}
}
#endif
