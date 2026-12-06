#include "BlackboardLayoutHasher.h"

#include "BlackboardEncoding.h"
#include "Blackboard/BlackboardAbi.h"
#include "Blackboard/Data/Structs/BlackboardKeyMetadata.h"

namespace Nexus::Blackboard
{
FBlackboardLayoutHash FBlackboardLayoutHasher::HashLayout(const EBlackboardKind Kind,
	const std::span<const FBlackboardKeyMetadata> Keys, const FBlackboardSize Stride) noexcept
{
	FBlackboardLayoutHasher Hasher;
	Hasher.AppendU16(FBlackboardAbi::Version);
	Hasher.AppendByte(static_cast<std::uint8_t>(Kind));
	Hasher.AppendU16(static_cast<std::uint16_t>(Keys.size()));
	for (const FBlackboardKeyMetadata& Key : Keys)
	{
		Hasher.AppendKey(Key);
	}
	Hasher.AppendU16(Stride);
	return Hasher.Hash;
}

void FBlackboardLayoutHasher::AppendKey(const FBlackboardKeyMetadata& Key) noexcept
{
	AppendU16(static_cast<std::uint16_t>(Key.Name.size()));
	for (const char Byte : Key.Name)
	{
		AppendByte(static_cast<std::uint8_t>(Byte));
	}
	AppendByte(static_cast<std::uint8_t>(Key.Type));
	AppendU16(Key.Offset);
}

void FBlackboardLayoutHasher::AppendByte(const std::uint8_t Byte) noexcept
{
	Hash = (Hash ^ Byte) * Prime;
}

void FBlackboardLayoutHasher::AppendU16(const std::uint16_t Value) noexcept
{
	AppendByte(static_cast<std::uint8_t>(Value & FBlackboardEncoding::ByteMask));
	AppendByte(static_cast<std::uint8_t>(Value >> FBlackboardEncoding::BitsPerByte));
}
}
