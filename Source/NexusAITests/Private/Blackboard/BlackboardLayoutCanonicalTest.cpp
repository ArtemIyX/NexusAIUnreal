#include "Blackboard/BlackboardLayout.h"

#include "Misc/AutomationTest.h"

#include <algorithm>
#include <array>
#include <random>
#include <string>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Blackboard::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBlackboardLayoutCanonicalTest, "NexusAI.Blackboard.Layout.Canonical",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBlackboardLayoutCanonicalTest::RunTest(const FString&)
{
	constexpr FBlackboardWriterId Writer = 1;
	constexpr std::size_t Permutations = 64;
	std::array<FBlackboardKeyDefinition, 5> Schema{{
		{"\x80", EBlackboardValueType::Bool, true, Writer},
		{"Z", EBlackboardValueType::Bool, false, Writer},
		{"z", EBlackboardValueType::Float32, -1.5F, Writer},
		{"Tiny", EBlackboardValueType::Int32, std::int32_t{-2}, Writer},
		{"\x7F", EBlackboardValueType::Bool, true, Writer},
	}};
	constexpr std::array<std::byte, 16> Bytes{
		std::byte{0xFE},
		std::byte{0xFF},
		std::byte{0xFF},
		std::byte{0xFF},
		std::byte{0},
		std::byte{0},
		std::byte{0xC0},
		std::byte{0xBF},
		std::byte{0},
		std::byte{1},
		std::byte{1},
	};
	constexpr std::array<std::string_view, Schema.size()> Names{"Tiny", "z", "Z", "\x7F", "\x80"};

	FBlackboardLayout Layout;
	if (!TestTrue(TEXT("Prepare case-sensitive bytewise sample"),
			Layout.Prepare({EBlackboardKind::Agent, Schema}).Error == EBlackboardLayoutError::None))
	{
		return false;
	}
	bool bHasPassed = TestTrue(TEXT("Signed int, finite float and bool defaults have canonical bytes"),
		std::ranges::equal(Layout.GetDefaultBytes(), Bytes));
	for (std::size_t Index = 0; Index < Names.size(); ++Index)
	{
		const FBlackboardKeyMetadata* const Key = Layout.FindKey(Names[Index]);
		bHasPassed &= TestTrue(TEXT("Unsigned name-byte order within aligned type groups"),
			Key != nullptr && Key->Id == Index && Key == Layout.GetKey(static_cast<FBlackboardKeyId>(Index)));
	}

	std::mt19937 Random{0x7515};
	for (std::size_t Iteration = 0; Iteration < Permutations; ++Iteration)
	{
		std::shuffle(Schema.begin(), Schema.end(), Random);
		FBlackboardLayout Permutation;
		if (!TestTrue(TEXT("Permutation has the same hash and bytes"),
				Permutation.Prepare({EBlackboardKind::Agent, Schema}).Error == EBlackboardLayoutError::None
					&& Permutation.GetHash() == Layout.GetHash()
					&& std::ranges::equal(Permutation.GetDefaultBytes(), Bytes)))
		{
			return false;
		}
	}

	FBlackboardLayout Owned;
	{
		const std::string TemporaryName{"Temporary authored string"};
		const std::array<FBlackboardKeyDefinition, 1> TemporarySchema{{
			{TemporaryName, EBlackboardValueType::Bool, false, Writer},
		}};
		bHasPassed &= TestTrue(TEXT("Prepare from temporary declaration storage"),
			Owned.Prepare({EBlackboardKind::Agent, TemporarySchema}).Error == EBlackboardLayoutError::None);
	}
	bHasPassed &= TestTrue(TEXT("Layout owns the key name"), Owned.FindKey("Temporary authored string") != nullptr);

	std::array<FBlackboardKeyDefinition, 1> Edit{{
		{"Temporary authored string", EBlackboardValueType::Bool, true, 2},
	}};
	FBlackboardLayout EditedMetadata;
	bHasPassed &= TestTrue(TEXT("Default and writer edits preserve the offset ABI"),
		EditedMetadata.Prepare({EBlackboardKind::Agent, Edit}).Error == EBlackboardLayoutError::None
			&& EditedMetadata.GetHash() == Owned.GetHash()
			&& !std::ranges::equal(EditedMetadata.GetDefaultBytes(), Owned.GetDefaultBytes()));

	Edit.front().Name = "Renamed";
	FBlackboardLayout Renamed;
	bHasPassed &= TestTrue(TEXT("Renamed key changes the ABI hash"),
		Renamed.Prepare({EBlackboardKind::Agent, Edit}).Error == EBlackboardLayoutError::None
			&& Renamed.GetHash() != Owned.GetHash());
	Edit.front().Name = "Temporary authored string";
	Edit.front().Type = EBlackboardValueType::Int32;
	Edit.front().DefaultValue = std::int32_t{1};
	FBlackboardLayout Retyped;
	bHasPassed &= TestTrue(TEXT("Retyped key changes the ABI hash"),
		Retyped.Prepare({EBlackboardKind::Agent, Edit}).Error == EBlackboardLayoutError::None
			&& Retyped.GetHash() != Owned.GetHash() && Retyped.GetStride() == Owned.GetStride());
	return bHasPassed;
}
}

#endif
