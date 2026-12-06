#include "Blackboard/BlackboardBoard.h"
#include "Blackboard/BlackboardLayout.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
#include <string>
#include <vector>

namespace Nexus::Blackboard::Tests
{
class FBlackboardReferenceTest
{
public:
	[[nodiscard]] static bool Run();

private:
	using FValues = std::map<std::string_view, FBlackboardDefaultValue>;
	static constexpr unsigned Seed = 0xA105;
	static constexpr std::size_t SchemaCount = 64;
	static constexpr std::size_t Steps = 128;
	static constexpr std::size_t ResetInterval = 11;
	static constexpr std::size_t RandomKeyCap = 48;
	static constexpr std::size_t WordBytes = 4;
	static constexpr unsigned WriterCount = 3;
	static constexpr EBlackboardAccessError Ok = EBlackboardAccessError::None;

	[[nodiscard]] static bool CheckGolden();
	[[nodiscard]] static bool CheckBudgets();
	[[nodiscard]] static bool CheckEmpty(EBlackboardKind Kind, FBlackboardLayoutHash ExpectedHash);
	[[nodiscard]] static bool CheckParity(const FBlackboardLayout& First, const FBlackboardLayout& Reordered);
	[[nodiscard]] static bool CheckSequence(
		EBlackboardKind Kind, std::span<const FBlackboardKeyDefinition> Keys, std::mt19937& Random);
	[[nodiscard]] static bool CheckValues(
		const FBlackboardLayout& Layout, const FBlackboardView& View, const FValues& Reference);
	[[nodiscard]] static bool CheckRandomSchema(std::size_t KeyCount, EBlackboardKind Kind, std::mt19937& Random);
	[[nodiscard]] static bool CheckWrite(const FBlackboardLayout& Layout, FBlackboardBoard& Board,
		const FBlackboardKeyDefinition& Key, const FBlackboardDefaultValue& Value);
	[[nodiscard]] static FBlackboardDefaultValue MakeValue(EBlackboardValueType Type, std::mt19937& Random);

	template <typename T>
	[[nodiscard]] static bool CheckValue(
		const FBlackboardLayout& Layout, const FBlackboardView& View, std::string_view Name, const T Expected)
	{
		TBlackboardKey<T> Key;
		T Value{};
		return Layout.Resolve(Name, Key) == Ok && View.Read(Key, Value) == Ok && Value == Expected;
	}

	template <typename T>
	[[nodiscard]] static bool WriteValue(const FBlackboardLayout& Layout, FBlackboardBoard& Board,
		const FBlackboardKeyDefinition& Definition, const T Value)
	{
		TBlackboardKey<T> Key;
		return Layout.Resolve(Definition.Name, Key) == Ok && Board.Write(Key, Definition.Writer, Value) == Ok;
	}
};

bool FBlackboardReferenceTest::CheckEmpty(const EBlackboardKind Kind, const FBlackboardLayoutHash ExpectedHash)
{
	FBlackboardLayout Layout;
	FBlackboardBoard Board;
	return Layout.Prepare({Kind}).Error == EBlackboardLayoutError::None && Layout.GetStride() == 0
		&& Layout.GetHash() == ExpectedHash && Layout.GetDefaultBytes().empty() && Board.Initialize(Layout, {}) == Ok
		&& Board.Reset() == Ok;
}

bool FBlackboardReferenceTest::CheckGolden()
{
	constexpr FBlackboardWriterId Perception = 1;
	constexpr FBlackboardWriterId Combat = 2;
	constexpr FBlackboardLayoutHash AgentHash = 0x2B7D7B7C;
	constexpr FBlackboardLayoutHash SquadHash = 0xD7C9AB33;
	constexpr FBlackboardLayoutHash EmptyAgentHash = 0x11D51F2C;
	constexpr FBlackboardLayoutHash EmptySquadHash = 0x587C66EF;
	constexpr std::array<FBlackboardKeyDefinition, 3> Keys{{
		{"HasThreat", EBlackboardValueType::Bool, false, Perception},
		{"ThreatDistance", EBlackboardValueType::Float32, 0.0F, Perception},
		{"Ammo", EBlackboardValueType::Int32, std::int32_t{30}, Combat},
	}};
	constexpr std::array<std::byte, 16> Bytes{std::byte{30}};
	FBlackboardLayout Agent;
	FBlackboardLayout Squad;
	if (Agent.Prepare({EBlackboardKind::Agent, Keys}).Error != EBlackboardLayoutError::None
		|| Squad.Prepare({EBlackboardKind::Squad, Keys}).Error != EBlackboardLayoutError::None)
	{
		return false;
	}
	return Agent.GetStride() == Bytes.size() && Squad.GetStride() == Bytes.size() && Agent.GetHash() == AgentHash
		&& Squad.GetHash() == SquadHash && std::ranges::equal(Agent.GetDefaultBytes(), Bytes)
		&& std::ranges::equal(Squad.GetDefaultBytes(), Bytes) && Agent.GetKeys().size() == Keys.size()
		&& Agent.GetKeys()[0].Name == "Ammo" && Agent.GetKeys()[0].Offset == 0
		&& Agent.GetKeys()[1].Name == "ThreatDistance" && Agent.GetKeys()[1].Offset == 4
		&& Agent.GetKeys()[2].Name == "HasThreat" && Agent.GetKeys()[2].Offset == 8
		&& CheckEmpty(EBlackboardKind::Agent, EmptyAgentHash) && CheckEmpty(EBlackboardKind::Squad, EmptySquadHash);
}

bool FBlackboardReferenceTest::CheckBudgets()
{
	constexpr std::size_t AgentCapacity = 512 / WordBytes;
	constexpr std::size_t SquadCapacity = 1024 / WordBytes;
	constexpr std::size_t OverCapacity = SquadCapacity + 1;
	constexpr FBlackboardWriterId Writer = 1;
	std::array<std::string, OverCapacity> Names{};
	std::array<FBlackboardKeyDefinition, OverCapacity> Definitions{};
	for (std::size_t Index = 0; Index < Definitions.size(); ++Index)
	{
		Names[Index] = "Word" + std::to_string(Index);
		Definitions[Index] = {Names[Index], EBlackboardValueType::Int32, std::int32_t{0}, Writer};
	}

	const std::span<const FBlackboardKeyDefinition> Keys{Definitions};
	std::mt19937 Random{Seed};
	FBlackboardLayout Agent;
	FBlackboardLayout Squad;
	FBlackboardLayout Rejected;
	return Agent.Prepare({EBlackboardKind::Agent, Keys.first(AgentCapacity)}).Error == EBlackboardLayoutError::None
		&& Agent.GetStride() == 512
		&& Squad.Prepare({EBlackboardKind::Squad, Keys.first(SquadCapacity)}).Error == EBlackboardLayoutError::None
		&& Squad.GetStride() == 1024
		&& Rejected.Prepare({EBlackboardKind::Agent, Keys.first(AgentCapacity + 1)}).Error
			   == EBlackboardLayoutError::StrideTooLarge
		&& Rejected.Prepare({EBlackboardKind::Squad, Keys}).Error == EBlackboardLayoutError::TooManyKeys
		&& Rejected.Prepare({EBlackboardKind::Squad, Keys, {OverCapacity}}).Error
			   == EBlackboardLayoutError::StrideTooLarge
		&& !Rejected.IsPrepared() && Rejected.GetDefaultBytes().empty()
		&& CheckSequence(EBlackboardKind::Agent, Keys.first(AgentCapacity), Random)
		&& CheckSequence(EBlackboardKind::Squad, Keys.first(SquadCapacity), Random);
}

bool FBlackboardReferenceTest::CheckParity(const FBlackboardLayout& First, const FBlackboardLayout& Reordered)
{
	const std::span<const FBlackboardKeyMetadata> Keys = First.GetKeys();
	const std::span<const FBlackboardKeyMetadata> ReorderedKeys = Reordered.GetKeys();
	if (First.GetHash() != Reordered.GetHash() || First.GetStride() != Reordered.GetStride()
		|| Keys.size() != ReorderedKeys.size()
		|| !std::ranges::equal(First.GetDefaultBytes(), Reordered.GetDefaultBytes()))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Keys.size(); ++Index)
	{
		const FBlackboardKeyMetadata& A = Keys[Index];
		const FBlackboardKeyMetadata& B = ReorderedKeys[Index];
		if (A.Name != B.Name || A.Type != B.Type || A.Writer != B.Writer || A.DefaultValue != B.DefaultValue
			|| A.Id != B.Id || A.Offset != B.Offset || A.Size != B.Size)
		{
			return false;
		}
	}
	return true;
}

FBlackboardDefaultValue FBlackboardReferenceTest::MakeValue(const EBlackboardValueType Type, std::mt19937& Random)
{
	constexpr std::uint32_t FloatMantissaMask = 0x007FFFFF;
	constexpr std::uint32_t FloatSigns = 0x80000000;
	constexpr std::uint32_t FloatExponent = 0x3F800000;
	const std::uint32_t Bits = static_cast<std::uint32_t>(Random());
	switch (Type)
	{
		case EBlackboardValueType::Bool:
			return (Bits & 1U) != 0;
		case EBlackboardValueType::Int32:
			return std::bit_cast<std::int32_t>(Bits);
		case EBlackboardValueType::Float32:
			return std::bit_cast<float>((Bits & (FloatMantissaMask | FloatSigns)) | FloatExponent);
	}
	std::abort();
}

bool FBlackboardReferenceTest::CheckValues(
	const FBlackboardLayout& Layout, const FBlackboardView& View, const FValues& Reference)
{
	for (const FValues::value_type& Entry : Reference)
	{
		const std::string_view Name = Entry.first;
		const FBlackboardDefaultValue& Value = Entry.second;
		if (const bool* const Expected = std::get_if<bool>(&Value))
		{
			if (!CheckValue(Layout, View, Name, *Expected))
			{
				return false;
			}
		}
		else if (const std::int32_t* const Expected = std::get_if<std::int32_t>(&Value))
		{
			if (!CheckValue(Layout, View, Name, *Expected))
			{
				return false;
			}
		}
		else if (!CheckValue(Layout, View, Name, std::get<float>(Value)))
		{
			return false;
		}
	}
	return true;
}

bool FBlackboardReferenceTest::CheckWrite(const FBlackboardLayout& Layout, FBlackboardBoard& Board,
	const FBlackboardKeyDefinition& Key, const FBlackboardDefaultValue& Value)
{
	switch (Key.Type)
	{
		case EBlackboardValueType::Bool:
			return WriteValue(Layout, Board, Key, std::get<bool>(Value));
		case EBlackboardValueType::Int32:
			return WriteValue(Layout, Board, Key, std::get<std::int32_t>(Value));
		case EBlackboardValueType::Float32:
			return WriteValue(Layout, Board, Key, std::get<float>(Value));
	}
	return false;
}

bool FBlackboardReferenceTest::CheckSequence(
	const EBlackboardKind Kind, const std::span<const FBlackboardKeyDefinition> Keys, std::mt19937& Random)
{
	std::vector<FBlackboardKeyDefinition> Reordered(Keys.begin(), Keys.end());
	std::shuffle(Reordered.begin(), Reordered.end(), Random);
	FBlackboardLayout First;
	FBlackboardLayout Second;
	if (First.Prepare({Kind, Keys}).Error != EBlackboardLayoutError::None
		|| Second.Prepare({Kind, Reordered}).Error != EBlackboardLayoutError::None || !CheckParity(First, Second))
	{
		return false;
	}

	std::vector<std::byte> FirstBytes(First.GetStride());
	std::vector<std::byte> SecondBytes(Second.GetStride());
	FBlackboardBoard A;
	FBlackboardBoard B;
	if (A.Initialize(First, FirstBytes) != Ok || B.Initialize(Second, SecondBytes) != Ok)
	{
		return false;
	}
	FValues Defaults;
	for (const FBlackboardKeyDefinition& Key : Keys)
	{
		Defaults.emplace(Key.Name, Key.DefaultValue);
	}
	FValues Reference = Defaults;
	for (std::size_t Step = 0; Step < Steps; ++Step)
	{
		if (FirstBytes != SecondBytes || !CheckValues(First, A.GetView(), Reference)
			|| !CheckValues(Second, B.GetView(), Reference))
		{
			std::fprintf(stderr, "Parity failed at operation %zu\n", Step);
			return false;
		}
		if ((Step + 1) % ResetInterval == 0)
		{
			if (A.Reset() != Ok || B.Reset() != Ok)
			{
				return false;
			}
			Reference = Defaults;
			continue;
		}
		const FBlackboardKeyDefinition& Key = Keys[Random() % Keys.size()];
		const FBlackboardDefaultValue Value = MakeValue(Key.Type, Random);
		if (!CheckWrite(First, A, Key, Value) || !CheckWrite(Second, B, Key, Value))
		{
			return false;
		}
		Reference.at(Key.Name) = Value;
	}
	return FirstBytes == SecondBytes && CheckValues(First, A.GetView(), Reference)
		&& CheckValues(Second, B.GetView(), Reference);
}

bool FBlackboardReferenceTest::CheckRandomSchema(
	const std::size_t KeyCount, const EBlackboardKind Kind, std::mt19937& Random)
{
	constexpr std::array Types{EBlackboardValueType::Bool, EBlackboardValueType::Int32, EBlackboardValueType::Float32};
	std::vector<std::string> Names;
	std::vector<FBlackboardKeyDefinition> Keys;
	Names.reserve(KeyCount);
	Keys.reserve(KeyCount);
	for (std::size_t Index = 0; Index < KeyCount; ++Index)
	{
		Names.push_back("RandomKey_" + std::to_string(Index) + "_" + std::to_string(Random()));
		const EBlackboardValueType Type = Types[Random() % Types.size()];
		const FBlackboardWriterId Writer = static_cast<FBlackboardWriterId>(1 + Random() % WriterCount);
		Keys.push_back({Names.back(), Type, MakeValue(Type, Random), Writer});
	}
	return CheckSequence(Kind, Keys, Random);
}

bool FBlackboardReferenceTest::Run()
{
	if (!CheckGolden() || !CheckBudgets())
	{
		std::fputs("Blackboard golden layout or budget check failed\n", stderr);
		return false;
	}
	std::mt19937 Random{Seed};
	for (std::size_t Index = 0; Index < SchemaCount; ++Index)
	{
		const EBlackboardKind Kind = Index % 2 == 0 ? EBlackboardKind::Agent : EBlackboardKind::Squad;
		const std::size_t KeyCount = 1 + Random() % RandomKeyCap;
		if (!CheckRandomSchema(KeyCount, Kind, Random))
		{
			std::fprintf(stderr, "Blackboard reference mismatch in schema %zu (seed 0x%X)\n", Index, Seed);
			return false;
		}
	}
	std::printf("Blackboard reference passed: golden vectors, empty and budget boundaries, %zu schema pairs, "
				"%zu operations per pair (seed 0x%X)\n",
		SchemaCount, Steps, Seed);
	return true;
}
}

int main()
{
	return Nexus::Blackboard::Tests::FBlackboardReferenceTest::Run() ? EXIT_SUCCESS : EXIT_FAILURE;
}
