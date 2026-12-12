#pragma once

#include "AIRuntime/RuntimeUtilityCatalog.h"

class UNexusUtilityProfile;

namespace Nexus::Utility
{
enum class EUtilityAssetPublicationStatus : std::uint8_t
{
	Ready,
	WrongThread,
	InvalidAsset,
	InvalidRevision,
	PublicationFailure
};

struct FUtilityAssetPublicationResult
{
	EUtilityAssetPublicationStatus Status = EUtilityAssetPublicationStatus::Ready;
	AIRuntime::EUtilityPublicationStatus Detail = AIRuntime::EUtilityPublicationStatus::Ready;
};

struct FUtilityPublishedRevision
{
	AIRuntime::FUtilityRevisionKey Key;
	FUtilityRuntimeProfileLease Profile;
};

// Captures the asset on the game thread. The published values have no engine lifetime.
[[nodiscard]] NEXUSAI_API FUtilityAssetPublicationResult PublishUtilityAssetRevision(
	const UNexusUtilityProfile* Asset, const AIRuntime::FUtilityRevisionPublisher& Publisher,
	FUtilityPublishedRevision& Out) noexcept;
}
