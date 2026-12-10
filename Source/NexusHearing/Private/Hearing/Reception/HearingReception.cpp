#include "Hearing/Reception/HearingReception.h"

#include "Hearing/Data/Structs/HearingPropagationResult.h"
#include "Hearing/Data/Structs/HearingReceptionResult.h"
#include "Hearing/Data/Structs/HearingReceptionSnapshot.h"

#include <algorithm>
#include <cmath>

namespace Nexus::Hearing
{
bool FHearingReception::AreInputsFinite(
	const FHearingReceptionSnapshot& Snapshot, const FHearingReceptionConfig& Config) noexcept
{
	for (const double Modifier : Snapshot.BandModifierDb)
	{
		if (!std::isfinite(Modifier))
		{
			return false;
		}
	}
	return std::isfinite(Snapshot.ThresholdDb) && (!Snapshot.EnvironmentDb || std::isfinite(*Snapshot.EnvironmentDb))
		&& (!Snapshot.AmbientSourcesDb || std::isfinite(*Snapshot.AmbientSourcesDb))
		&& (!Snapshot.RecentSoundsDb || std::isfinite(*Snapshot.RecentSoundsDb))
		&& (!Snapshot.OwnActionsDb || std::isfinite(*Snapshot.OwnActionsDb))
		&& (!Config.EnvironmentFallbackDb || std::isfinite(*Config.EnvironmentFallbackDb));
}

FHearingReceptionResult FHearingReception::Evaluate(const FHearingPropagationResult& Propagation,
	const FHearingReceptionSnapshot& Snapshot, const FHearingReceptionConfig& Config) noexcept
{
	if (Propagation.Status != EHearingStatus::Ok || Propagation.Band > EHearingBand::High
		|| !std::isfinite(Propagation.ReceivedDb))
	{
		return {EHearingReceptionStatus::InvalidPropagation};
	}
	if (Snapshot.SampleTimeUs < Propagation.ArrivalUs)
	{
		return {EHearingReceptionStatus::NotArrived};
	}
	if (!AreInputsFinite(Snapshot, Config))
	{
		return {EHearingReceptionStatus::InvalidSnapshot};
	}

	const std::optional<double> Environment =
		Snapshot.EnvironmentDb ? Snapshot.EnvironmentDb : Config.EnvironmentFallbackDb;
	if (!Environment)
	{
		return {EHearingReceptionStatus::MissingEnvironment};
	}
	double Floor = *Environment;
	const std::array Contributions{Snapshot.AmbientSourcesDb, Snapshot.RecentSoundsDb, Snapshot.OwnActionsDb};
	for (const std::optional<double>& Contribution : Contributions)
	{
		if (Contribution)
		{
			Floor = (std::max)(Floor, *Contribution);
		}
	}
	const double Snr =
		Propagation.ReceivedDb - Floor - Snapshot.BandModifierDb[static_cast<std::size_t>(Propagation.Band)];
	if (!std::isfinite(Snr))
	{
		return {EHearingReceptionStatus::InvalidSnapshot};
	}
	const EHearingReceptionStatus Status =
		Snr > Snapshot.ThresholdDb ? EHearingReceptionStatus::Heard : EHearingReceptionStatus::Masked;
	return {Status, Floor, Snr, !Snapshot.EnvironmentDb.has_value()};
}
}
