#include "Blackboard/BlackboardLayout.h"

#include "BlackboardEncoding.h"

#include <limits>

namespace Nexus::Blackboard
{
FBlackboardLayoutDiagnostic FBlackboardLayout::ValidateKey(
	const FBlackboardKeyDefinition& Key, const FBlackboardKeyId Index) noexcept
{
	constexpr std::size_t NameLimit = std::numeric_limits<std::uint16_t>::max();
	if (Key.Name.empty())
	{
		return {EBlackboardLayoutError::EmptyName, Index};
	}
	if (Key.Name.size() > NameLimit)
	{
		return {EBlackboardLayoutError::NameTooLong, Index, NameLimit};
	}
	if (Key.Name.find('\0') != std::string_view::npos)
	{
		return {EBlackboardLayoutError::NameContainsNull, Index};
	}
	if (Key.Writer == FBlackboardAbi::InvalidWriter)
	{
		return {EBlackboardLayoutError::InvalidWriter, Index};
	}
	const EBlackboardLayoutError Error = ValidateDefault(Key);
	return Error == EBlackboardLayoutError::None ? FBlackboardLayoutDiagnostic{}
												 : FBlackboardLayoutDiagnostic{Error, Index};
}

EBlackboardLayoutError FBlackboardLayout::ValidateDefault(const FBlackboardKeyDefinition& Key) noexcept
{
	switch (Key.Type)
	{
		case EBlackboardValueType::Bool:
			return std::holds_alternative<bool>(Key.DefaultValue) ? EBlackboardLayoutError::None
																  : EBlackboardLayoutError::DefaultTypeMismatch;
		case EBlackboardValueType::Int32:
			return std::holds_alternative<std::int32_t>(Key.DefaultValue) ? EBlackboardLayoutError::None
																		  : EBlackboardLayoutError::DefaultTypeMismatch;
		case EBlackboardValueType::Float32:
		{
			const float* const Value = std::get_if<float>(&Key.DefaultValue);
			if (Value == nullptr)
			{
				return EBlackboardLayoutError::DefaultTypeMismatch;
			}
			return FBlackboardEncoding::IsFinite(*Value) ? EBlackboardLayoutError::None
														 : EBlackboardLayoutError::NonFiniteDefault;
		}
	}
	return EBlackboardLayoutError::InvalidType;
}
}
