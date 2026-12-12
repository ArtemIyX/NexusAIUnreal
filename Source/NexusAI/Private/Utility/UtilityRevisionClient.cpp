#include "Utility/UtilityRevisionClient.h"

#include "Utility/NexusUtilityProfile.h"
#include "CoreGlobals.h"

#include <utility>

DEFINE_LOG_CATEGORY_STATIC(LogNexusUtilityRevisionClient, Log, All);

namespace Nexus::Utility
{
FUtilityAssetPublicationResult PublishUtilityAssetRevision(const UNexusUtilityProfile* Asset,
	const AIRuntime::FUtilityRevisionPublisher& Publisher, FUtilityPublishedRevision& Out) noexcept
{
	if (!IsInGameThread())
	{
		UE_LOG(LogNexusUtilityRevisionClient, Error, TEXT("Utility asset revision publication requires the game thread"));
		return {EUtilityAssetPublicationStatus::WrongThread, AIRuntime::EUtilityPublicationStatus::InvalidProfile};
	}
	if (!Asset)
	{
		return {EUtilityAssetPublicationStatus::InvalidAsset, AIRuntime::EUtilityPublicationStatus::InvalidProfile};
	}
	FUtilityRuntimeProfileLease Profile = Asset->AcquireRevision();
	if (!Profile || Profile->GetCooked().GetBytes().empty())
	{
		return {EUtilityAssetPublicationStatus::InvalidRevision, AIRuntime::EUtilityPublicationStatus::InvalidProfile};
	}
	AIRuntime::FUtilityRevisionKey Key;
	const AIRuntime::EUtilityPublicationStatus Status = Publisher.TryPublish(Profile, Key);
	if (Status != AIRuntime::EUtilityPublicationStatus::Ready)
	{
		return {EUtilityAssetPublicationStatus::PublicationFailure, Status};
	}
	Out = {Key, std::move(Profile)};
	return {};
}
}
