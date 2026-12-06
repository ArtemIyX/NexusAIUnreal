#include "Blackboard/BlackboardBoard.h"
#include "Blackboard/BlackboardLayout.h"
#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Blackboard::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBlackboardDllConsumerTest, "NexusAI.External.BlackboardDll",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBlackboardDllConsumerTest::RunTest(const FString&)
{
	using EAccess = EBlackboardAccessError;
	constexpr FBlackboardWriterId Producer = 1;
	constexpr std::int32_t DefaultCount = 12;
	constexpr std::int32_t UpdatedCount = -24;
	constexpr float DefaultDistance = 1.0F;
	constexpr float UpdatedDistance = 8.5F;
	constexpr std::array<FBlackboardKeyDefinition, 3> Keys{{
		{"Active", EBlackboardValueType::Bool, false, Producer},
		{"Count", EBlackboardValueType::Int32, DefaultCount, Producer},
		{"Distance", EBlackboardValueType::Float32, DefaultDistance, Producer},
	}};

	FBlackboardLayout Layout;
	if (!TestTrue(TEXT("Prepare the layout through the runtime DLL"),
			Layout.Prepare({EBlackboardKind::Agent, Keys}).Error == EBlackboardLayoutError::None))
	{
		return false;
	}
	const FBlackboardKeyMetadata* const CountMetadata = Layout.FindKey("Count");
	bool bHasPassed = TestTrue(TEXT("The DLL exposes key metadata by name and ID"),
		CountMetadata != nullptr && Layout.GetKey(CountMetadata->Id) == CountMetadata);

	std::array<std::byte, 16> Bytes{};
	FBlackboardBoard Board;
	TBlackboardKey<bool> Active;
	TBlackboardKey<std::int32_t> Count;
	TBlackboardKey<float> Distance;
	if (!TestTrue(TEXT("Initialize caller storage and resolve each exported type"),
			Board.Initialize(Layout, Bytes) == EAccess::None && Layout.Resolve("Active", Active) == EAccess::None
				&& Layout.Resolve("Count", Count) == EAccess::None
				&& Layout.Resolve("Distance", Distance) == EAccess::None))
	{
		return false;
	}

	const FBlackboardView Read = Board.GetView();
	bool bIsActive = false;
	std::int32_t CountValue = 0;
	float DistanceValue = 0.0F;
	bHasPassed &= TestTrue(TEXT("Write and read each exported type using the independent consumer"),
		Board.Write(Active, Producer, true) == EAccess::None && Read.Read(Active, bIsActive) == EAccess::None
			&& bIsActive && Board.Write(Count, Producer, UpdatedCount) == EAccess::None
			&& Read.Read(Count, CountValue) == EAccess::None && CountValue == UpdatedCount
			&& Board.Write(Distance, Producer, UpdatedDistance) == EAccess::None
			&& Read.Read(Distance, DistanceValue) == EAccess::None && DistanceValue == UpdatedDistance);
	bHasPassed &= TestTrue(TEXT("Reset restores all default values through the runtime DLL"),
		Board.Reset() == EAccess::None && Read.Read(Active, bIsActive) == EAccess::None && !bIsActive
			&& Read.Read(Count, CountValue) == EAccess::None && CountValue == DefaultCount
			&& Read.Read(Distance, DistanceValue) == EAccess::None && DistanceValue == DefaultDistance);
	return bHasPassed;
}
}
#endif
