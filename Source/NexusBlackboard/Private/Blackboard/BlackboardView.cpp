#include "Blackboard/BlackboardView.h"

#include "Blackboard/BlackboardLayout.h"
#include "Blackboard/Data/Structs/BlackboardInt32Batch.h"
#include "BlackboardBatchReader.h"
#include "BlackboardEncoding.h"

#include <bit>
#include <functional>
#include <limits>
#include <type_traits>

namespace Nexus::Blackboard
{
EBlackboardAccessError FBlackboardView::ValidateKey(const FBlackboardKeyReference& Reference,
	const EBlackboardValueType Type, const FBlackboardKeyMetadata*& OutMetadata) const noexcept
{
	if (Layout == nullptr)
	{
		return EBlackboardAccessError::UninitializedBoard;
	}
	if (Reference.Id == FBlackboardAbi::InvalidKey || Reference.Layout == nullptr)
	{
		return EBlackboardAccessError::InvalidKey;
	}
	if (Reference.Layout != Layout)
	{
		return EBlackboardAccessError::LayoutMismatch;
	}
	const FBlackboardKeyMetadata* const Key = Layout->GetKey(Reference.Id);
	if (Key == nullptr)
	{
		return EBlackboardAccessError::InvalidKey;
	}
	if (Key->Type != Type)
	{
		return EBlackboardAccessError::TypeMismatch;
	}
	if (Key->Offset > Bytes.size() || Key->Size > Bytes.size() - Key->Offset)
	{
		return EBlackboardAccessError::InsufficientStorage;
	}
	OutMetadata = Key;
	return EBlackboardAccessError::None;
}

template <typename T>
EBlackboardAccessError FBlackboardView::ReadValue(const TBlackboardKey<T>& Key, T& OutValue) const noexcept
{
	const FBlackboardKeyMetadata* Metadata = nullptr;
	const EBlackboardAccessError Error = ValidateKey(Key.Reference, TBlackboardKey<T>::GetType(), Metadata);
	if (Error != EBlackboardAccessError::None)
	{
		return Error;
	}

	const std::byte* const Source = Bytes.data() + Metadata->Offset;
	if constexpr (std::is_same_v<T, bool>)
	{
		if (*Source != std::byte{0} && *Source != std::byte{1})
		{
			return EBlackboardAccessError::InvalidValue;
		}
		OutValue = *Source == std::byte{1};
	}
	else
	{
		const T Value = std::bit_cast<T>(FBlackboardEncoding::LoadWord(Source));
		if constexpr (std::is_same_v<T, float>)
		{
			if (!FBlackboardEncoding::IsFinite(Value))
			{
				return EBlackboardAccessError::InvalidValue;
			}
		}
		OutValue = Value;
	}
	return EBlackboardAccessError::None;
}

EBlackboardAccessError FBlackboardView::Read(const TBlackboardKey<bool>& Key, bool& OutValue) const noexcept
{
	return ReadValue(Key, OutValue);
}

EBlackboardAccessError FBlackboardView::Read(
	const TBlackboardKey<std::int32_t>& Key, std::int32_t& OutValue) const noexcept
{
	return ReadValue(Key, OutValue);
}

EBlackboardAccessError FBlackboardView::Read(const TBlackboardKey<float>& Key, float& OutValue) const noexcept
{
	return ReadValue(Key, OutValue);
}

EBlackboardAccessError FBlackboardView::ReadInt32Batch(
	const FBlackboardLayout& InLayout, const FBlackboardInt32Batch& Batch) noexcept
{
	if (!InLayout.IsPrepared())
	{
		return EBlackboardAccessError::UnpreparedLayout;
	}

	const FBlackboardView LayoutView{&InLayout, InLayout.GetDefaultBytes()};
	const FBlackboardKeyMetadata* Metadata = nullptr;
	const EBlackboardAccessError Error =
		LayoutView.ValidateKey(Batch.Key.Reference, EBlackboardValueType::Int32, Metadata);
	if (Error != EBlackboardAccessError::None || Batch.Output.empty())
	{
		return Error;
	}

	const FBlackboardSize Stride = InLayout.GetStride();
	if (Stride == 0)
	{
		return EBlackboardAccessError::InsufficientStorage;
	}

	constexpr std::size_t MaxSafeCount =
		std::numeric_limits<std::size_t>::max() / std::numeric_limits<FBlackboardSize>::max();
	const std::size_t Count = Batch.Output.size();
	const std::size_t PoolSize = Batch.Pool.size();
	const bool bHasStorage = Count <= MaxSafeCount ? Count * Stride <= PoolSize : Count <= PoolSize / Stride;
	if (!bHasStorage)
	{
		return EBlackboardAccessError::InsufficientStorage;
	}

	const std::span<const std::byte> Destination = std::as_bytes(Batch.Output);
	const std::less<const std::byte*> Less{};
	if (Less(Batch.Pool.data(), Destination.data() + Destination.size())
		&& Less(Destination.data(), Batch.Pool.data() + Batch.Pool.size()))
	{
		return EBlackboardAccessError::OverlappingStorage;
	}

	const std::byte* const First = Batch.Pool.data() + Metadata->Offset;
	if (Count == 1)
	{
		Batch.Output.front() = FBlackboardEncoding::LoadInt32(First);
		return EBlackboardAccessError::None;
	}

	FBlackboardBatchReader::Read(First, Stride, Batch.Output);
	return EBlackboardAccessError::None;
}
}
