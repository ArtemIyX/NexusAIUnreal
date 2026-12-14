#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "UtilityAssetIntegration.h"

namespace Nexus::Utility::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityAssetMigrationTest, "NexusAI.Utility.Migration.AssetAudit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityAssetMigrationTest::RunTest(const FString&)
{
	return TestTrue(TEXT("Mounted owned packages load, Blueprint parents/templates resolve and references compile"),
		AuditUtilityAssets());
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityAssetAuditLifecycleTest, "NexusAI.Utility.Migration.AssetAuditLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityAssetAuditLifecycleTest::RunTest(const FString&)
{
	return TestTrue(TEXT("Fresh generated-map audit deinitializes owned worlds before GC and preserves preexisting worlds"),
		AuditUtilityAssetLifecycle());
}
}
#endif
