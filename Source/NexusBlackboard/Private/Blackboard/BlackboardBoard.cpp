#include "Blackboard/BlackboardBoard.h"

#include "Blackboard/BlackboardLayout.h"
#include "BlackboardEncoding.h"

#include <bit>
#include <cstring>
#include <type_traits>

namespace Nexus::Blackboard
{
EBlackboardAccessError FBlackboardBoard::Initialize(
	const FBlackboardLayout& InLayout, const std::span<std::byte> Storage) noexcept
{
	if (!InLayout.IsPrepared())
	{
		return EBlackboardAccessError::UnpreparedLayout;
	}
	if (Storage.size() < InLayout.GetStride())
	{
		return EBlackboardAccessError::InsufficientStorage;
	}

	const std::span<std::byte> BoardBytes = Storage.first(InLayout.GetStride());
	CopyDefaults(InLayout, BoardBytes);
	Layout = &InLayout;
	Bytes = BoardBytes;
	return EBlackboardAccessError::None;
}

EBlackboardAccessError FBlackboardBoard::Reset() noexcept
{
	if (Layout == nullptr)
	{
		return EBlackboardAccessError::UninitializedBoard;
	}
	CopyDefaults(*Layout, Bytes);
	return EBlackboardAccessError::None;
}

void FBlackboardBoard::CopyDefaults(const FBlackboardLayout& Source, const std::span<std::byte> Destination) noexcept
{
	if (!Destination.empty())
	{
		std::memcpy(Destination.data(), Source.GetDefaultBytes().data(), Destination.size());
	}
}

template <typename T>
EBlackboardAccessError FBlackboardBoard::WriteValue(
	const TBlackboardKey<T>& Key, const FBlackboardWriterId Writer, const T Value) noexcept
{
	const FBlackboardKeyMetadata* Metadata = nullptr;
	const EBlackboardAccessError Error = GetView().ValidateKey(Key.Reference, TBlackboardKey<T>::GetType(), Metadata);
	if (Error != EBlackboardAccessError::None)
	{
		return Error;
	}
	if (Metadata->Writer != Writer)
	{
		return EBlackboardAccessError::WriterMismatch;
	}
	if constexpr (std::is_same_v<T, float>)
	{
		if (!FBlackboardEncoding::IsFinite(Value))
		{
			return EBlackboardAccessError::InvalidValue;
		}
	}

	std::byte* const Destination = Bytes.data() + Metadata->Offset;
	if constexpr (std::is_same_v<T, bool>)
	{
		*Destination = static_cast<std::byte>(Value);
	}
	else
	{
		FBlackboardEncoding::StoreWord(Destination, std::bit_cast<std::uint32_t>(Value));
	}
	return EBlackboardAccessError::None;
}

EBlackboardAccessError FBlackboardBoard::Write(
	const TBlackboardKey<bool>& Key, const FBlackboardWriterId Writer, const bool Value) noexcept
{
	return WriteValue(Key, Writer, Value);
}

EBlackboardAccessError FBlackboardBoard::Write(
	const TBlackboardKey<std::int32_t>& Key, const FBlackboardWriterId Writer, const std::int32_t Value) noexcept
{
	return WriteValue(Key, Writer, Value);
}

EBlackboardAccessError FBlackboardBoard::Write(
	const TBlackboardKey<float>& Key, const FBlackboardWriterId Writer, const float Value) noexcept
{
	return WriteValue(Key, Writer, Value);
}
}
