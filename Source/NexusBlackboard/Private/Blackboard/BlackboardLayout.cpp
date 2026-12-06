#include "Blackboard/BlackboardLayout.h"

#include "BlackboardEncoding.h"
#include "BlackboardLayoutHasher.h"
#include "BlackboardNameOrder.h"

#include <algorithm>
#include <limits>
#include <numeric>
#include <utility>

namespace Nexus::Blackboard
{
FBlackboardLayout::FBlackboardLayout() = default;
FBlackboardLayout::~FBlackboardLayout() = default;

FBlackboardLayoutDiagnostic FBlackboardLayout::Prepare(const FBlackboardLayoutDefinition& Definition)
{
	if (bIsPrepared)
	{
		return {EBlackboardLayoutError::AlreadyPrepared};
	}
	if (Definition.Kind != EBlackboardKind::Agent && Definition.Kind != EBlackboardKind::Squad)
	{
		return {EBlackboardLayoutError::InvalidKind};
	}

	const std::size_t KeyLimit = std::min<std::size_t>(Definition.Limits.MaxKeys, FBlackboardAbi::InvalidKey);
	if (Definition.Keys.size() > KeyLimit)
	{
		return {EBlackboardLayoutError::TooManyKeys, FBlackboardAbi::InvalidKey, KeyLimit};
	}
	std::vector<FBlackboardKeyMetadata> PendingKeys;
	const FBlackboardLayoutDiagnostic KeyDiagnostic = GatherKeys(Definition.Keys, PendingKeys);
	if (KeyDiagnostic.Error != EBlackboardLayoutError::None)
	{
		return KeyDiagnostic;
	}
	std::sort(PendingKeys.begin(), PendingKeys.end(), SortsBefore);

	std::vector<FBlackboardKeyId> PendingIndex;
	const FBlackboardLayoutDiagnostic IndexDiagnostic = BuildNameIndex(PendingKeys, PendingIndex);
	if (IndexDiagnostic.Error != EBlackboardLayoutError::None)
	{
		return IndexDiagnostic;
	}

	const std::size_t ByteBudget =
		Definition.Kind == EBlackboardKind::Agent ? Definition.Limits.MaxAgentBytes : Definition.Limits.MaxSquadBytes;
	const std::size_t StrideLimit = std::min<std::size_t>(ByteBudget, std::numeric_limits<FBlackboardSize>::max());
	const std::size_t PendingStride = PackKeys(PendingKeys, StrideLimit);
	if (PendingStride > StrideLimit)
	{
		return {EBlackboardLayoutError::StrideTooLarge, FBlackboardAbi::InvalidKey, StrideLimit};
	}

	const FBlackboardSize PackedStride = static_cast<FBlackboardSize>(PendingStride);
	std::vector<std::byte> PendingBytes = BuildDefaultBytes(PendingKeys, PackedStride);
	Hash = FBlackboardLayoutHasher::HashLayout(Definition.Kind, PendingKeys, PackedStride);
	Keys = std::move(PendingKeys);
	NameIndex = std::move(PendingIndex);
	DefaultBytes = std::move(PendingBytes);
	Kind = Definition.Kind;
	Stride = PackedStride;
	bIsPrepared = true;
	return {};
}

const FBlackboardKeyMetadata* FBlackboardLayout::GetKey(const FBlackboardKeyId Id) const noexcept
{
	return Id < Keys.size() ? &Keys[Id] : nullptr;
}

const FBlackboardKeyMetadata* FBlackboardLayout::FindKey(const std::string_view Name) const noexcept
{
	const std::vector<FBlackboardKeyId>::const_iterator Found =
		std::lower_bound(NameIndex.begin(), NameIndex.end(), Name, FBlackboardNameOrder{Keys});
	if (Found == NameIndex.end() || Keys[*Found].Name != Name)
	{
		return nullptr;
	}
	return &Keys[*Found];
}

bool FBlackboardLayout::SortsBefore(const FBlackboardKeyMetadata& Left, const FBlackboardKeyMetadata& Right) noexcept
{
	if (Left.Size != Right.Size)
	{
		return Left.Size > Right.Size;
	}
	return std::string_view{Left.Name}.compare(Right.Name) < 0;
}

std::size_t FBlackboardLayout::PackKeys(
	const std::span<FBlackboardKeyMetadata> PackedKeys, const std::size_t StrideLimit) noexcept
{
	std::size_t Position = 0;
	FBlackboardKeyId Id = 0;
	for (FBlackboardKeyMetadata& Key : PackedKeys)
	{
		// In this ABI the encoded scalar size and natural alignment agree.
		const std::size_t Mask = Key.Size - 1;
		Position = (Position + Mask) & ~Mask;
		if (Position > StrideLimit)
		{
			return Position;
		}
		Key.Offset = static_cast<FBlackboardOffset>(Position);
		Key.Id = Id;
		++Id;
		Position += Key.Size;
	}
	constexpr std::size_t StrideMask = FBlackboardAbi::StrideAlignment - 1;
	return (Position + StrideMask) & ~StrideMask;
}

FBlackboardLayoutDiagnostic FBlackboardLayout::BuildNameIndex(
	const std::span<const FBlackboardKeyMetadata> PackedKeys, std::vector<FBlackboardKeyId>& OutIndex)
{
	OutIndex.resize(PackedKeys.size());
	std::iota(OutIndex.begin(), OutIndex.end(), FBlackboardKeyId{0});
	std::sort(OutIndex.begin(), OutIndex.end(), FBlackboardNameOrder{PackedKeys});
	for (std::size_t Index = 1; Index < OutIndex.size(); ++Index)
	{
		const FBlackboardKeyMetadata& Previous = PackedKeys[OutIndex[Index - 1]];
		const FBlackboardKeyMetadata& Current = PackedKeys[OutIndex[Index]];
		if (Previous.Name == Current.Name)
		{
			return {EBlackboardLayoutError::DuplicateName, Current.Id};
		}
	}
	return {};
}

std::vector<std::byte> FBlackboardLayout::BuildDefaultBytes(
	const std::span<const FBlackboardKeyMetadata> PackedKeys, const FBlackboardSize PackedStride)
{
	std::vector<std::byte> Bytes(PackedStride);
	for (const FBlackboardKeyMetadata& Key : PackedKeys)
	{
		FBlackboardEncoding::StoreDefault(Bytes.data() + Key.Offset, Key.Type, Key.DefaultValue);
	}
	return Bytes;
}
}
