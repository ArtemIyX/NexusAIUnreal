#include "Blackboard/BlackboardLayout.h"

#include "Misc/AutomationTest.h"

#include <array>
#include <limits>
#include <string>
#include <utility>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Blackboard::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBlackboardLayoutValidationTest, "NexusAI.Blackboard.Layout.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBlackboardLayoutValidationTest::RunTest(const FString&)
{
	constexpr FBlackboardWriterId Writer = 1;
	constexpr std::size_t NameLimit = std::numeric_limits<std::uint16_t>::max();
	const std::string LongName(NameLimit + 1, 'x');
	using FCase = std::pair<EBlackboardLayoutError, FBlackboardKeyDefinition>;
	const std::array<FCase, 8> Cases{{
		{EBlackboardLayoutError::EmptyName, {"", EBlackboardValueType::Bool, false, Writer}},
		{EBlackboardLayoutError::NameContainsNull,
			{std::string_view{"A\0B", 3}, EBlackboardValueType::Bool, false, Writer}},
		{EBlackboardLayoutError::NameTooLong, {LongName, EBlackboardValueType::Bool, false, Writer}},
		{EBlackboardLayoutError::InvalidWriter,
			{"Invalid", EBlackboardValueType::Bool, false, FBlackboardAbi::InvalidWriter}},
		{EBlackboardLayoutError::InvalidType, {"Invalid", static_cast<EBlackboardValueType>(255), false, Writer}},
		{EBlackboardLayoutError::DefaultTypeMismatch, {"Invalid", EBlackboardValueType::Float32, false, Writer}},
		{EBlackboardLayoutError::NonFiniteDefault,
			{"Invalid", EBlackboardValueType::Float32, std::numeric_limits<float>::infinity(), Writer}},
		{EBlackboardLayoutError::NonFiniteDefault,
			{"Invalid", EBlackboardValueType::Float32, std::numeric_limits<float>::quiet_NaN(), Writer}},
	}};
	constexpr FBlackboardKeyDefinition Key{"Original", EBlackboardValueType::Bool, true, Writer};
	FBlackboardLayout Layout;
	bool bHasPassed = true;
	for (const FCase& Case : Cases)
	{
		const std::array<FBlackboardKeyDefinition, 2> Keys{Key, Case.second};
		const FBlackboardLayoutDiagnostic Result = Layout.Prepare({EBlackboardKind::Agent, Keys});
		bHasPassed &= TestTrue(TEXT("Malformed authored key reports its declaration index"),
			Result.Error == Case.first && Result.KeyIndex == 1);
		bHasPassed &= TestTrue(TEXT("Failed preparation publishes nothing"),
			!Layout.IsPrepared() && Layout.GetKeys().empty() && Layout.GetDefaultBytes().empty()
				&& Layout.FindKey(Key.Name) == nullptr);
	}

	constexpr std::array<FBlackboardKeyDefinition, 2> Duplicate{Key, Key};
	const FBlackboardLayoutDiagnostic Result = Layout.Prepare({EBlackboardKind::Agent, Duplicate});
	bHasPassed &= TestTrue(TEXT("Identical duplicate declarations are invalid"),
		Result.Error == EBlackboardLayoutError::DuplicateName && Result.KeyIndex == 1 && !Layout.IsPrepared());
	bHasPassed &= TestTrue(TEXT("Reserved kind is invalid"),
		Layout.Prepare({static_cast<EBlackboardKind>(255)}).Error == EBlackboardLayoutError::InvalidKind
			&& !Layout.IsPrepared());

	constexpr std::array<FBlackboardKeyDefinition, 1> Valid{Key};
	bHasPassed &= TestTrue(TEXT("A failed layout can be retried"),
		Layout.Prepare({EBlackboardKind::Agent, Valid}).Error == EBlackboardLayoutError::None && Layout.IsPrepared());
	const FBlackboardLayoutHash OriginalHash = Layout.GetHash();
	bHasPassed &= TestTrue(TEXT("A sealed layout cannot be prepared again"),
		Layout.Prepare({}).Error == EBlackboardLayoutError::AlreadyPrepared && Layout.GetHash() == OriginalHash
			&& Layout.FindKey(Key.Name) != nullptr);
	return bHasPassed;
}
}

#endif
