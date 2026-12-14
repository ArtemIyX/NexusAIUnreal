#include "RuntimeReplayCandidate.h"
#include <algorithm>
namespace Nexus::AIRuntime
{
namespace RuntimeReplayPrepareDetail
{
ERuntimeStatus PrepareUtility(const FInstanceState& State, const FRuntimeReplaySetup& Setup, const FRuntimeReplayInputsView& Inputs, FRuntimeReplayCandidate& Candidate) noexcept
{
	if (!State.Utility) { return ERuntimeStatus::Ready; }
	Candidate.Utility = RuntimeSupport::TryMakeUnique<FRuntimeUtilityState>(); if (!Candidate.Utility) { return ERuntimeStatus::AllocationFailure; }
	auto& Service = *Candidate.Utility; const auto Prepared = Service.Prepare(State.Config, State.Capacity.UtilityBytes); if (Prepared != ERuntimeStatus::Ready) { return Prepared; }
	for (const auto& Entry : Inputs.UtilityRevisions)
	{
		Utility::FUtilityRuntimeProfileLease Profile; const auto Loaded = Utility::FUtilityRuntimeProfile::LoadScalar(Entry.CanonicalBytes, Profile);
		if (Loaded) { return Loaded.Status == Utility::EUtilityProfileStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay; }
		FUtilityCatalogTransaction Transaction; const auto Published = FUtilityCatalogState::BeginPublish(Service.Catalog, Profile, Transaction); if (Published != EUtilityPublicationStatus::Ready) { return PublicationStatus(Published); }
		if (Transaction.Key() != Entry.Key) { return ERuntimeStatus::InvalidReplay; }
		const auto Count = Service.Catalog->PublishedCount(); const auto Committed = Transaction.Commit(); if (Committed != EUtilityPublicationStatus::Ready) { return PublicationStatus(Committed); }
		if (Service.Catalog->PublishedCount() != Count + 1) { return ERuntimeStatus::InvalidReplay; }
	}
	if (!Inputs.UtilityVisibility.empty()) { std::copy(Inputs.UtilityVisibility.begin(), Inputs.UtilityVisibility.end(), Service.Visibility.begin()); }
	Service.VisibilityCount = static_cast<std::uint32_t>(Inputs.UtilityVisibility.size()); Service.VisiblePrefix = 0; Service.ReplayVisibility = 0;
	Service.Setup.InitialUtility = Setup.Config.Utility; Service.Setup.NextAgentOrdinal = Setup.Seeds.NextAgentOrdinal; Service.Setup.NextCaptureOrdinal = Setup.Seeds.NextUtilityCaptureOrdinal; Service.Setup.ManifestCount = Setup.Topology.UtilityRevisionCount;
	if (Service.Captures) { Service.Captures->NextOrdinal = Setup.Seeds.NextUtilityCaptureOrdinal; }
	Service.Mode = FRuntimeUtilityState::EMode::Replay; return ERuntimeStatus::Ready;
}
}
ERuntimeStatus PrepareRuntimeReplayCandidate(const FInstanceState& State, const FRuntimeReplaySetup& Setup, const FRuntimeReplayInputsView& Inputs, FRuntimeReplayCandidate& Out) noexcept
{
	const auto Validated = ValidateRuntimeReplay(State, Setup, Inputs); if (Validated != ERuntimeStatus::Ready) { return Validated; }
	FRuntimeReplayCandidate Candidate; Candidate.Setup = Setup; Candidate.Capacity = State.Capacity;
	std::uint64_t StopTick = UINT64_MAX; for (const auto& C : Inputs.Controls) { if (C.Kind == EAdmissionControlKind::Stop) { StopTick = C.Tick; } }
	const auto Capacity = RuntimeReplayPerception::Validate(State, Setup, Inputs, StopTick, Candidate.VisionLaneBytes); if (Capacity != ERuntimeStatus::Ready) { return Capacity; }
	Candidate.Capacity.VisionBytes += Candidate.VisionLaneBytes; Candidate.Capacity.ReservedBytes += Candidate.VisionLaneBytes;
	const auto UtilityStatus = RuntimeReplayPrepareDetail::PrepareUtility(State, Setup, Inputs, Candidate); if (UtilityStatus != ERuntimeStatus::Ready) { return UtilityStatus; }
	const auto SpatialStatus = RuntimeReplaySpatial::Prepare(State, Setup, Inputs, Candidate); if (SpatialStatus != ERuntimeStatus::Ready) { return SpatialStatus; }
	const auto PerceptionStatus = RuntimeReplayPerception::Prepare(State, Setup, Inputs, Candidate); if (PerceptionStatus != ERuntimeStatus::Ready) { return PerceptionStatus; }
	Out = std::move(Candidate); return ERuntimeStatus::Ready;
}
}
