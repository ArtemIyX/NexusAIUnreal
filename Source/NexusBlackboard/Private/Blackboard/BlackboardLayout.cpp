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

FBlackboardLayoutDiagnostic FBlackboardLayout::MeasurePreparation(
	const FBlackboardLayoutDefinition& Definition, FBlackboardPreparation& OutPreparation) noexcept
{
	if (Definition.Kind != EBlackboardKind::Agent && Definition.Kind != EBlackboardKind::Squad)
	{
		return {EBlackboardLayoutError::InvalidKind};
	}
	const std::size_t KeyLimit = std::min<std::size_t>(Definition.Limits.MaxKeys, FBlackboardAbi::InvalidKey);
	if (Definition.Keys.size() > KeyLimit)
	{
		return {EBlackboardLayoutError::TooManyKeys, FBlackboardAbi::InvalidKey, KeyLimit};
	}
	std::size_t NameBytes = 0;
	std::size_t ScalarBytes = 0;
	for (std::size_t Index = 0; Index < Definition.Keys.size(); ++Index)
	{
		const FBlackboardKeyDefinition& Key = Definition.Keys[Index];
		const FBlackboardLayoutDiagnostic Diagnostic = ValidateKey(Key, static_cast<FBlackboardKeyId>(Index));
		if (Diagnostic.Error != EBlackboardLayoutError::None)
		{
			return Diagnostic;
		}
		if (Key.Name.size() > RuntimeSupport::FBuffer<char>::max_size() - NameBytes)
		{
			return {EBlackboardLayoutError::CapacityExceeded};
		}
		NameBytes += Key.Name.size();
		ScalarBytes += FBlackboardEncoding::GetSize(Key.Type);
	}
	constexpr std::size_t StrideMask = FBlackboardAbi::StrideAlignment - 1;
	const std::size_t PackedStride = (ScalarBytes + StrideMask) & ~StrideMask;
	const std::size_t ByteBudget = Definition.Kind == EBlackboardKind::Agent
		? Definition.Limits.MaxAgentBytes : Definition.Limits.MaxSquadBytes;
	const std::size_t StrideLimit = std::min<std::size_t>(ByteBudget, std::numeric_limits<FBlackboardSize>::max());
	if (PackedStride > StrideLimit)
	{
		return {EBlackboardLayoutError::StrideTooLarge, FBlackboardAbi::InvalidKey, StrideLimit};
	}
	const std::size_t Count = Definition.Keys.size();
	if (Count > RuntimeSupport::FBuffer<FBlackboardKeyMetadata>::max_size()
		|| Count > RuntimeSupport::FBuffer<FBlackboardKeyId>::max_size())
	{
		return {EBlackboardLayoutError::CapacityExceeded};
	}
	const std::size_t FixedBytes = sizeof(FBlackboardLayout)
		+ Count * (sizeof(FBlackboardKeyMetadata) + sizeof(FBlackboardKeyId)) + PackedStride;
	if (NameBytes > std::numeric_limits<std::size_t>::max() - FixedBytes
		|| FixedBytes + NameBytes > Definition.Limits.MaxPreparationBytes)
	{
		return {EBlackboardLayoutError::CapacityExceeded, FBlackboardAbi::InvalidKey, Definition.Limits.MaxPreparationBytes};
	}
	OutPreparation = {FixedBytes + NameBytes, Count == 0 ? std::size_t{0} : std::size_t{4}};
	return {};
}

FBlackboardLayoutDiagnostic FBlackboardLayout::Prepare(const FBlackboardLayoutDefinition& Definition) noexcept
{
	if (bIsPrepared)
	{
		return {EBlackboardLayoutError::AlreadyPrepared};
	}
	FBlackboardPreparation Preparation;
	const FBlackboardLayoutDiagnostic Diagnostic = MeasurePreparation(Definition, Preparation);
	if (Diagnostic.Error != EBlackboardLayoutError::None)
	{
		return Diagnostic;
	}
	RuntimeSupport::FBuffer<FBlackboardKeyMetadata> PendingKeys;
	RuntimeSupport::FBuffer<FBlackboardKeyId> PendingIndex;
	RuntimeSupport::FBuffer<std::byte> PendingBytes;
	RuntimeSupport::FBuffer<char> PendingNames;
	std::size_t NameBytes = 0;
	for (const FBlackboardKeyDefinition& Key : Definition.Keys)
	{
		NameBytes += Key.Name.size();
	}
	if (!PendingKeys.TryReserve(Definition.Keys.size()) || !PendingIndex.TryResize(Definition.Keys.size())
		|| !PendingNames.TryResize(NameBytes))
	{
		return {EBlackboardLayoutError::AllocationFailure};
	}
	std::size_t NameOffset = 0;
	FBlackboardKeyId KeyIndex = 0;
	for (const FBlackboardKeyDefinition& Key : Definition.Keys)
	{
		std::copy(Key.Name.begin(), Key.Name.end(), PendingNames.data() + NameOffset);
		PendingKeys.push_back({std::string_view{PendingNames.data() + NameOffset, Key.Name.size()},
			Key.Type, Key.DefaultValue, Key.Writer, KeyIndex, 0, FBlackboardEncoding::GetSize(Key.Type)});
		NameOffset += Key.Name.size();
		++KeyIndex;
	}
	std::sort(PendingKeys.begin(), PendingKeys.end(), SortsBefore);
	const FBlackboardLayoutDiagnostic IndexDiagnostic = BuildNameIndex(PendingKeys, PendingIndex);
	if (IndexDiagnostic.Error != EBlackboardLayoutError::None)
	{
		return IndexDiagnostic;
	}
	const std::size_t PendingStride = PackKeys(PendingKeys, std::numeric_limits<FBlackboardSize>::max());
	if (!PendingBytes.TryResize(PendingStride))
	{
		return {EBlackboardLayoutError::AllocationFailure};
	}
	for (const FBlackboardKeyMetadata& Key : PendingKeys)
	{
		FBlackboardEncoding::StoreDefault(PendingBytes.data() + Key.Offset, Key.Type, Key.DefaultValue);
	}
	const FBlackboardSize PackedStride = static_cast<FBlackboardSize>(PendingStride);
	Hash = FBlackboardLayoutHasher::HashLayout(Definition.Kind, PendingKeys, PackedStride);
	Keys = std::move(PendingKeys);
	NameIndex = std::move(PendingIndex);
	DefaultBytes = std::move(PendingBytes);
	Names = std::move(PendingNames);
	Kind = Definition.Kind;
	Stride = PackedStride;
	bIsPrepared = true;
	return {};
}

std::size_t FBlackboardLayout::GetPreparedStorageBytes() const noexcept
{
	return sizeof(*this) + Keys.capacity() * sizeof(FBlackboardKeyMetadata)
		+ NameIndex.capacity() * sizeof(FBlackboardKeyId) + DefaultBytes.capacity() + Names.capacity();
}

const FBlackboardKeyMetadata* FBlackboardLayout::GetKey(const FBlackboardKeyId Id) const noexcept
{
	return Id < Keys.size() ? &Keys[Id] : nullptr;
}

const FBlackboardKeyMetadata* FBlackboardLayout::FindKey(const std::string_view Name) const noexcept
{
	const auto Found =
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
	const std::span<const FBlackboardKeyMetadata> PackedKeys, RuntimeSupport::FBuffer<FBlackboardKeyId>& OutIndex) noexcept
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

}
