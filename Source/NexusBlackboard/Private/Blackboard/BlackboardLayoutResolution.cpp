#include "Blackboard/BlackboardLayout.h"

namespace Nexus::Blackboard
{
template <typename T>
EBlackboardAccessError FBlackboardLayout::ResolveKey(
	const std::string_view Name, TBlackboardKey<T>& OutKey) const noexcept
{
	if (!IsPrepared())
	{
		return EBlackboardAccessError::UnpreparedLayout;
	}
	const FBlackboardKeyMetadata* const Key = FindKey(Name);
	if (Key == nullptr)
	{
		return EBlackboardAccessError::KeyNotFound;
	}
	if (Key->Type != TBlackboardKey<T>::GetType())
	{
		return EBlackboardAccessError::TypeMismatch;
	}
	OutKey.Reference = {this, Key->Id};
	return EBlackboardAccessError::None;
}

EBlackboardAccessError FBlackboardLayout::Resolve(
	const std::string_view Name, TBlackboardKey<bool>& OutKey) const noexcept
{
	return ResolveKey(Name, OutKey);
}

EBlackboardAccessError FBlackboardLayout::Resolve(
	const std::string_view Name, TBlackboardKey<std::int32_t>& OutKey) const noexcept
{
	return ResolveKey(Name, OutKey);
}

EBlackboardAccessError FBlackboardLayout::Resolve(
	const std::string_view Name, TBlackboardKey<float>& OutKey) const noexcept
{
	return ResolveKey(Name, OutKey);
}
}
