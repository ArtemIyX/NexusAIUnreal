#pragma once

#include "StimulusBus/Data/StimulusIds.h"

#include <cstddef>
#include <span>

namespace Nexus::StimulusBus
{
enum class EStimulusKind : std::uint8_t;
struct FStimulusCategory;
struct FAmbientMessage;
struct FStimulusInput;
struct FStimulusSource;
struct FStimulusVector;

class FStimulusValidation
{
public:
	[[nodiscard]] static bool IsAmbientValid(const FAmbientMessage& Message, FStimulusTime PublicationTimeUs,
		std::span<const FStimulusCategory> Categories) noexcept;
	[[nodiscard]] static bool IsCategoryValid(const FStimulusCategory& Category) noexcept;
	[[nodiscard]] static bool IsCategoryBefore(const FStimulusCategory& Left, const FStimulusCategory& Right) noexcept;
	[[nodiscard]] static bool IsCategoryBeforeId(const FStimulusCategory& Left, FStimulusCategoryId Right) noexcept;
	[[nodiscard]] static bool IsKeyValid(const FStimulusSource& Source, FStimulusEmitterId Emitter) noexcept;
	[[nodiscard]] static bool IsVectorFinite(const FStimulusVector& Value) noexcept;
	[[nodiscard]] static bool IsEventShapeValid(const FStimulusInput& Input, FStimulusTime PublicationTimeUs) noexcept;
	[[nodiscard]] static bool DoesEventMatchCategory(
		const FStimulusInput& Input, const FStimulusCategory& Category) noexcept;
	[[nodiscard]] static bool AddStorageBytes(std::size_t Count, std::size_t Width, std::size_t& Total) noexcept;
	[[nodiscard]] static std::uint64_t AddSaturating(std::uint64_t Left, std::uint64_t Right) noexcept;

private:
	[[nodiscard]] static FStimulusFlags GetKnownFlags() noexcept;
};
}
