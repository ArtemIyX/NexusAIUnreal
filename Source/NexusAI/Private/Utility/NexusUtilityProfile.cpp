#include "Utility/NexusUtilityProfile.h"

#include "UObject/ObjectSaveContext.h"

DEFINE_LOG_CATEGORY_STATIC(LogNexusUtilityProfile, Log, All);

void UNexusUtilityProfile::PreSave(FObjectPreSaveContext SaveContext)
{
#if WITH_EDITOR
	if (const Nexus::Utility::FUtilityProfileError Error = RecookAuthoring())
	{
		if (SaveContext.IsCooking())
		{
			UE_LOG(LogNexusUtilityProfile, Error, TEXT("%s cannot cook Utility profile (status %u, id %u)"),
				*GetPathName(), static_cast<unsigned>(Error.Status), Error.Id);
		}
		else
		{
			UE_LOG(LogNexusUtilityProfile, Warning, TEXT("%s kept its previous Utility revision (status %u, id %u)"),
				*GetPathName(), static_cast<unsigned>(Error.Status), Error.Id);
		}
	}
#endif
	Super::PreSave(SaveContext);
}

TConstArrayView<uint8> UNexusUtilityProfile::GetCookedBytes() const
{
	if (!Active)
	{
		return {};
	}
	const std::span<const std::byte> Bytes = Active->GetCooked().GetBytes();
	return {reinterpret_cast<const uint8*>(Bytes.data()), static_cast<int32>(Bytes.size())};
}

Nexus::Utility::FUtilityProfileError UNexusUtilityProfile::InstallCooked(TConstArrayView<uint8> Bytes)
{
	const std::span<const uint8> View{Bytes.GetData(), static_cast<std::size_t>(Bytes.Num())};
	return Nexus::Utility::FUtilityRuntimeProfile::Load(std::as_bytes(View), Active);
}

#if WITH_EDITOR
Nexus::Utility::FUtilityProfileError UNexusUtilityProfile::RecookAuthoring()
{
	return CookAuthoring(Active);
}
#endif
