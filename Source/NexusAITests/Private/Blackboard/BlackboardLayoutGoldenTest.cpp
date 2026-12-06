#include "Blackboard/BlackboardLayout.h"

#include "Misc/AutomationTest.h"

#include <algorithm>
#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Blackboard::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBlackboardLayoutGoldenTest, "NexusAI.Blackboard.Layout.Golden",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBlackboardLayoutGoldenTest::RunTest(const FString&)
{
	constexpr FBlackboardWriterId Perception = 1;
	constexpr FBlackboardWriterId Combat = 2;
	constexpr FBlackboardLayoutHash AgentHash = 0x2B7D7B7C;
	constexpr FBlackboardLayoutHash SquadHash = 0xD7C9AB33;
	constexpr std::array<FBlackboardKeyDefinition, 3> Definitions{{
		{"HasThreat", EBlackboardValueType::Bool, false, Perception},
		{"ThreatDistance", EBlackboardValueType::Float32, 0.0F, Perception},
		{"Ammo", EBlackboardValueType::Int32, std::int32_t{30}, Combat},
	}};
	constexpr std::array<std::byte, 16> Bytes{std::byte{30}};

	FBlackboardLayout Layout;
	if (!TestTrue(TEXT("Prepare golden agent layout"),
			Layout.Prepare({EBlackboardKind::Agent, Definitions}).Error == EBlackboardLayoutError::None))
	{
		return false;
	}
	bool bHasPassed = TestTrue(TEXT("Golden stride and FNV-1a hash"),
		Layout.IsPrepared() && Layout.GetStride() == Bytes.size() && Layout.GetHash() == AgentHash);
	bHasPassed &=
		TestTrue(TEXT("Little-endian defaults and zero padding"), std::ranges::equal(Layout.GetDefaultBytes(), Bytes));

	const FBlackboardKeyMetadata* const Ammo = Layout.FindKey("Ammo");
	const FBlackboardKeyMetadata* const ThreatDistance = Layout.FindKey("ThreatDistance");
	const FBlackboardKeyMetadata* const HasThreat = Layout.FindKey("HasThreat");
	bHasPassed &= TestTrue(TEXT("Int32 is at offset zero"), Ammo != nullptr && Ammo == Layout.GetKey(0) && Ammo->Id == 0
																&& Ammo->Offset == 0 && Ammo->Size == 4
																&& Ammo->Writer == Combat);
	bHasPassed &= TestTrue(TEXT("Float32 is at offset four"),
		ThreatDistance != nullptr && ThreatDistance == Layout.GetKey(1) && ThreatDistance->Id == 1
			&& ThreatDistance->Offset == 4 && ThreatDistance->Size == 4);
	bHasPassed &= TestTrue(TEXT("Bool is at offset eight"), HasThreat != nullptr && HasThreat == Layout.GetKey(2)
																&& HasThreat->Id == 2 && HasThreat->Offset == 8
																&& HasThreat->Size == 1);
	bHasPassed &= TestTrue(TEXT("Metadata lookup is case sensitive and bounded"),
		Layout.FindKey("ammo") == nullptr && Layout.GetKey(FBlackboardAbi::InvalidKey) == nullptr);

	FBlackboardLayout Squad;
	bHasPassed &= TestTrue(TEXT("The board kind participates in the hash"),
		Squad.Prepare({EBlackboardKind::Squad, Definitions}).Error == EBlackboardLayoutError::None
			&& Squad.GetKind() == EBlackboardKind::Squad && Squad.GetHash() == SquadHash
			&& std::ranges::equal(Squad.GetDefaultBytes(), Bytes));

	constexpr FBlackboardLayoutHash EmptyAgentHash = 0x11D51F2C;
	constexpr FBlackboardLayoutHash EmptySquadHash = 0x587C66EF;
	FBlackboardLayout EmptyAgent;
	FBlackboardLayout EmptySquad;
	bHasPassed &= TestTrue(TEXT("Empty board kinds have independent golden hashes and zero stride"),
		EmptyAgent.Prepare({}).Error == EBlackboardLayoutError::None
			&& EmptySquad.Prepare({EBlackboardKind::Squad}).Error == EBlackboardLayoutError::None
			&& EmptyAgent.GetHash() == EmptyAgentHash && EmptySquad.GetHash() == EmptySquadHash
			&& EmptyAgent.GetStride() == 0 && EmptyAgent.GetDefaultBytes().empty() && EmptySquad.GetStride() == 0
			&& EmptySquad.GetDefaultBytes().empty());
	return bHasPassed;
}
}

#endif
