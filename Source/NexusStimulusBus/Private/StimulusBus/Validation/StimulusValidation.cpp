#include "StimulusBus/Validation/StimulusValidation.h"

#include "StimulusBus/Data/Enums/EStimulusFlag.h"
#include "StimulusBus/Data/Structs/StimulusCategory.h"
#include "StimulusBus/Data/Structs/StimulusInput.h"
#include "StimulusBus/Data/Structs/AmbientMessage.h"
#include <algorithm>

#include <cmath>
#include <limits>

namespace Nexus::StimulusBus
{
bool FStimulusValidation::IsAmbientValid(const FAmbientMessage& Message, FStimulusTime PublicationTimeUs,
	std::span<const FStimulusCategory> Categories) noexcept
{
	const auto& Key = Message.Key;
	if (Key.Source.Index == FStimulusSource::AbsentIndex || Key.Emitter == 0 || Key.SimTimeUs > PublicationTimeUs
		|| std::none_of(Categories.begin(), Categories.end(), [&](const auto& Category) { return Category.Id == Key.Category; }))
	{
		return false;
	}
	if (Message.Operation == EAmbientOperation::Stop) { return true; }
	return Message.Operation == EAmbientOperation::Start && IsVectorFinite(Message.Position)
		&& std::isfinite(Message.Strength) && std::isfinite(Message.Radius) && Message.Radius >= 0.0F;
}
FStimulusFlags FStimulusValidation::GetKnownFlags() noexcept
{
	return static_cast<FStimulusFlags>(EStimulusFlag::Impulsive) | static_cast<FStimulusFlags>(EStimulusFlag::Moving)
		 | static_cast<FStimulusFlags>(EStimulusFlag::Indoor) | static_cast<FStimulusFlags>(EStimulusFlag::Phantom)
		 | static_cast<FStimulusFlags>(EStimulusFlag::HasDirection);
}

bool FStimulusValidation::IsCategoryValid(const FStimulusCategory& Category) noexcept
{
	return Category.Id != 0 && Category.Kind <= EStimulusKind::Social && (Category.AllowedFlags & ~GetKnownFlags()) == 0
		&& (Category.RequiredFlags & ~Category.AllowedFlags) == 0;
}

bool FStimulusValidation::IsCategoryBefore(const FStimulusCategory& Left, const FStimulusCategory& Right) noexcept
{
	return Left.Id < Right.Id;
}

bool FStimulusValidation::IsCategoryBeforeId(const FStimulusCategory& Left, const FStimulusCategoryId Right) noexcept
{
	return Left.Id < Right;
}

bool FStimulusValidation::IsKeyValid(const FStimulusSource& Source, const FStimulusEmitterId Emitter) noexcept
{
	return Emitter != 0 && (Source.Index != FStimulusSource::AbsentIndex || Source.Generation == 0);
}

bool FStimulusValidation::IsVectorFinite(const FStimulusVector& Value) noexcept
{
	return std::isfinite(Value.X) && std::isfinite(Value.Y) && std::isfinite(Value.Z);
}

bool FStimulusValidation::IsEventShapeValid(const FStimulusInput& Input, const FStimulusTime PublicationTimeUs) noexcept
{
	return Input.Key.Category != 0 && IsKeyValid(Input.Key.Source, Input.Key.Emitter)
		&& Input.Key.SimTimeUs <= PublicationTimeUs && Input.Kind <= EStimulusKind::Social && Input.Count != 0
		&& (Input.Flags & ~GetKnownFlags()) == 0 && std::isfinite(Input.Strength) && IsVectorFinite(Input.Position)
		&& IsVectorFinite(Input.Direction);
}

bool FStimulusValidation::DoesEventMatchCategory(
	const FStimulusInput& Input, const FStimulusCategory& Category) noexcept
{
	return Input.Kind == Category.Kind && (Input.Flags & ~Category.AllowedFlags) == 0
		&& (Input.Flags & Category.RequiredFlags) == Category.RequiredFlags;
}

bool FStimulusValidation::AddStorageBytes(const std::size_t Count, const std::size_t Width, std::size_t& Total) noexcept
{
	constexpr std::size_t MaxBytes = static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)());
	if (Count > (MaxBytes - Total) / Width)
	{
		return false;
	}
	Total += Count * Width;
	return true;
}

std::uint64_t FStimulusValidation::AddSaturating(const std::uint64_t Left, const std::uint64_t Right) noexcept
{
	constexpr std::uint64_t MaxCount = (std::numeric_limits<std::uint64_t>::max)();
	return Right > MaxCount - Left ? MaxCount : Left + Right;
}
}
