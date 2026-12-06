#include "Blackboard/BlackboardView.h"

#include "Blackboard/BlackboardLayout.h"
#include "BlackboardEncoding.h"

#include <bit>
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
}
