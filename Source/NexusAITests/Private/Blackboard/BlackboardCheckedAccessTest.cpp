#include "Blackboard/BlackboardBoard.h"
#include "Blackboard/BlackboardLayout.h"

#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Blackboard::Tests
{
template <typename TKey, typename TValue>
concept CBlackboardReadable =
	requires(const FBlackboardView& View, const TKey& Key, TValue& Value) { View.Read(Key, Value); };

template <typename TKey, typename TValue>
concept CBlackboardWritable = requires(
	FBlackboardBoard& Board, const TKey& Key, TValue Value) { Board.Write(Key, FBlackboardWriterId{1}, Value); };

static_assert(CBlackboardReadable<TBlackboardKey<bool>, bool>);
static_assert(CBlackboardWritable<TBlackboardKey<std::int32_t>, std::int32_t>);
static_assert(!CBlackboardReadable<TBlackboardKey<bool>, std::int32_t>);
static_assert(!CBlackboardWritable<TBlackboardKey<bool>, std::int32_t>);
static_assert(!CBlackboardWritable<TBlackboardKey<std::int32_t>, float>);

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBlackboardCheckedAccessTest, "NexusAI.Blackboard.Access.Checked",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBlackboardCheckedAccessTest::RunTest(const FString&)
{
	constexpr FBlackboardWriterId Perception = 1;
	constexpr FBlackboardWriterId Combat = 2;
	constexpr std::array<FBlackboardKeyDefinition, 2> Schema{{
		{"HasThreat", EBlackboardValueType::Bool, false, Perception},
		{"Ammo", EBlackboardValueType::Int32, std::int32_t{30}, Combat},
	}};

	FBlackboardLayout Layout;
	FBlackboardLayout SameSchema;
	TBlackboardKey<bool> Threat;
	TBlackboardKey<bool> ForeignThreat;
	TBlackboardKey<std::int32_t> Ammo;
	if (!TestTrue(TEXT("Prepare identical schemas and resolve typed keys"),
			Layout.Prepare({EBlackboardKind::Agent, Schema}).Error == EBlackboardLayoutError::None
				&& SameSchema.Prepare({EBlackboardKind::Agent, Schema}).Error == EBlackboardLayoutError::None
				&& Layout.GetHash() == SameSchema.GetHash()
				&& Layout.Resolve("HasThreat", Threat) == EBlackboardAccessError::None
				&& SameSchema.Resolve("HasThreat", ForeignThreat) == EBlackboardAccessError::None
				&& Layout.Resolve("Ammo", Ammo) == EBlackboardAccessError::None))
	{
		return false;
	}

	FBlackboardBoard Board;
	FBlackboardView UnboundView;
	FBlackboardLayout Unprepared;
	bool bHasThreat = true;
	bool bHasPassed = TestTrue(TEXT("Unprepared resolution and unbound access preserve outputs"),
		Unprepared.Resolve("HasThreat", Threat) == EBlackboardAccessError::UnpreparedLayout
			&& UnboundView.Read(Threat, bHasThreat) == EBlackboardAccessError::UninitializedBoard && bHasThreat
			&& Board.Write(Threat, Perception, false) == EBlackboardAccessError::UninitializedBoard);
	std::array<std::byte, FBlackboardAbi::StrideAlignment> Storage{};
	if (!TestTrue(
			TEXT("Initialize checked access board"), Board.Initialize(Layout, Storage) == EBlackboardAccessError::None))
	{
		return false;
	}

	const FBlackboardView Reader = Board.GetView();
	const FBlackboardView AnotherReader = Board.GetView();
	bHasPassed &= TestTrue(TEXT("Type-mismatched and missing resolution keep the prior typed key"),
		Layout.Resolve("Ammo", Threat) == EBlackboardAccessError::TypeMismatch
			&& Layout.Resolve("Missing", Threat) == EBlackboardAccessError::KeyNotFound
			&& Reader.Read(Threat, bHasThreat) == EBlackboardAccessError::None && !bHasThreat);
	const TBlackboardKey<bool> DefaultKey;
	const std::array<std::byte, FBlackboardAbi::StrideAlignment> Before = Storage;
	bHasThreat = true;
	bHasPassed &= TestTrue(TEXT("Default and same-hash foreign handles preserve output and storage"),
		Reader.Read(DefaultKey, bHasThreat) == EBlackboardAccessError::InvalidKey && bHasThreat
			&& Board.Write(DefaultKey, Perception, true) == EBlackboardAccessError::InvalidKey && Storage == Before
			&& Reader.Read(ForeignThreat, bHasThreat) == EBlackboardAccessError::LayoutMismatch && bHasThreat
			&& Board.Write(ForeignThreat, Perception, true) == EBlackboardAccessError::LayoutMismatch
			&& Storage == Before);
	bHasPassed &= TestTrue(TEXT("Each producer is denied writes to the other producer's key"),
		Board.Write(Threat, Combat, true) == EBlackboardAccessError::WriterMismatch && Storage == Before
			&& Board.Write(Ammo, Perception, std::int32_t{17}) == EBlackboardAccessError::WriterMismatch
			&& Storage == Before
			&& Board.Write(Threat, FBlackboardAbi::InvalidWriter, true) == EBlackboardAccessError::WriterMismatch
			&& Storage == Before);

	std::int32_t AmmoCount = 0;
	bool bHasAnotherThreat = false;
	bHasPassed &= TestTrue(TEXT("Authorized writers publish canonical bytes visible to independent readers"),
		Board.Write(Threat, Perception, true) == EBlackboardAccessError::None
			&& Board.Write(Ammo, Combat, std::int32_t{17}) == EBlackboardAccessError::None
			&& Reader.Read(Threat, bHasThreat) == EBlackboardAccessError::None && bHasThreat
			&& AnotherReader.Read(Threat, bHasAnotherThreat) == EBlackboardAccessError::None && bHasAnotherThreat
			&& AnotherReader.Read(Ammo, AmmoCount) == EBlackboardAccessError::None && AmmoCount == 17);

	const FBlackboardKeyMetadata* const ThreatMetadata = Layout.FindKey("HasThreat");
	if (!TestNotNull(TEXT("Find boolean offset for malformed storage probe"), ThreatMetadata))
	{
		return false;
	}
	Storage[ThreatMetadata->Offset] = std::byte{2};
	const std::array<std::byte, FBlackboardAbi::StrideAlignment> Malformed = Storage;
	bHasThreat = false;
	bHasPassed &= TestTrue(TEXT("Read rejects noncanonical boolean bytes without changing anything"),
		Reader.Read(Threat, bHasThreat) == EBlackboardAccessError::InvalidValue && !bHasThreat && Storage == Malformed);
	return bHasPassed;
}
}

#endif
