#include "ReservationTreatmentScenario.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Reservations::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReservationDllConsumerTest, "NexusAI.External.ReservationsDll",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FReservationDllConsumerTest::RunTest(const FString&)
{
	bool bHasPassed =
		TestTrue(TEXT("Two medics share one treatment slot safely, with release, expiry and owner cleanup"),
			FReservationTreatmentScenario::RunExclusive());
	bHasPassed &= TestTrue(TEXT("Multiple slots retain duplicate ownership and reject a recycled owner's old token"),
		FReservationTreatmentScenario::RunShared());
	return bHasPassed;
}
}
#endif
