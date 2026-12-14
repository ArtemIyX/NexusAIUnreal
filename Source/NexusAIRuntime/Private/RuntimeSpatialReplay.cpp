#include "AIRuntime/RuntimeSpatialReplay.h"
#include "AIRuntime/RuntimeInstance.h"
#include "RuntimeInstanceState.h"
#include "RuntimeSpatialQueryWire.h"
#include "Spatial/Providers/SpatialNavSourceCodec.h"
#include "Spatial/Providers/SpatialExposureCodec.h"

#include <algorithm>

namespace Nexus::AIRuntime
{
ERuntimeStatus FRuntimeInstance::PrepareSpatialReplay(FRuntimeOwner Owner, const FSpatialReplaySetup& Setup,
	std::span<const FSpatialReplaySource> Manifest, std::span<const FSpatialSourceVisibility> Visibility,
	std::span<const FSpatialReplayDispatch> Dispatches, std::span<const FAdmissionReplayRecord> Records,
	std::span<const FAdmissionControlRecord> Controls, std::span<const FSpatialReplayExposure> Exposures) noexcept
{
	struct FGuard
	{
		std::atomic_flag& Flag;
		bool bHeld;
		explicit FGuard(std::atomic_flag& In) noexcept : Flag(In), bHeld(!Flag.test_and_set(std::memory_order_acquire)) {}
		~FGuard() noexcept { if (bHeld) { Flag.clear(std::memory_order_release); } }
	} Guard(Operation);
	if (!Guard.bHeld) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Spatial) { return ERuntimeStatus::SpatialDisabled; }
	if (State->Config.Stimulus.bEnabled || State->Config.Hearing.bEnabled || State->Config.Vision.bEnabled || State->Config.Attention.bEnabled || State->Config.Beliefs.bEnabled || State->Config.Blackboard.bEnabled || State->Config.ConditionBundles.bEnabled || State->Config.Actions.bHfsmEnabled || State->Config.Actions.bReservationsEnabled || State->Config.HfsmPrograms.bEnabled || State->Config.Planning.bGoapEnabled || State->Config.Planning.bHtnEnabled || State->Config.PlanningPrograms.bEnabled) { return ERuntimeStatus::InvalidReplay; }
	auto& Previous = *State->Spatial;
	if (State->Clock.Observe().Tick != 0 || Previous.IsManaged() || State->Admission.Observe().bReplay
		|| Previous.HasExternalReferences() || Previous.Setup.Providers != 0) { return ERuntimeStatus::InvalidTransition; }
	if (Previous.Queries) { for (const auto& Query : Previous.Queries->Slots) { if (Query.bUsed) { return ERuntimeStatus::InvalidTransition; } } }
	for (const auto& Tile : Previous.Tiles) { if (Tile.bUsed) { return ERuntimeStatus::InvalidTransition; } }
	for (const auto& Stream : State->Admission.Streams) { if (Stream.bAttached) { return ERuntimeStatus::InvalidTransition; } }
	if (!(Setup.Config.Spatial == State->Config.Spatial) || Setup.InitialTileIncarnation < State->NextSpatialTileIncarnation
		|| Setup.InitialProviderIncarnation < Previous.Ledger.ReadNextIncarnation() || Setup.InitialPinOrdinal < Previous.NextPin
		|| Setup.InitialTileIncarnation == UINT64_MAX || Setup.InitialProviderIncarnation == UINT64_MAX || Setup.InitialPinOrdinal == UINT64_MAX
		|| Setup.Providers > Previous.Links.size() || Setup.ManifestCount != Manifest.size() || Setup.DispatchCount != Dispatches.size()
		|| Manifest.size() > Previous.Config.Sources.MaxRevisions || Visibility.size() > Previous.Visibility.size()
		|| Dispatches.size() > Previous.Config.MaxDispatchTraceRecords || Setup.ExposureManifestCount != Exposures.size()
		|| Setup.InitialQueryIncarnation == 0 || Setup.InitialQueryIncarnation == UINT64_MAX
		|| Setup.InitialQueryIncarnation < (Previous.Queries ? Previous.Queries->NextIncarnation : State->NextSpatialQueryIncarnation)
		|| (Previous.Queries ? Exposures.size() > Previous.Queries->Config.Exposures.MaxPublications : !Exposures.empty())) { return ERuntimeStatus::InvalidReplay; }
	const auto Builtins = EnabledBuiltinStageCount(State->Config);
	if (Setup.Config.StageBudget > UINT32_MAX - Builtins) { return ERuntimeStatus::InvalidReplay; }
	std::uint64_t StopTick = UINT64_MAX;
	for (const auto& Control : Controls)
	{
		if (Control.Kind == EAdmissionControlKind::StageBudget && Control.Budget > UINT32_MAX - Builtins) { return ERuntimeStatus::InvalidReplay; }
		if (Control.Kind == EAdmissionControlKind::Stop) { StopTick = (std::min)(StopTick, Control.Tick); }
	}
	std::uint64_t PreviousTick = 0;
	std::uint32_t Prefix = 0, ExposurePrefix = 0;
	for (const auto& Value : Visibility)
	{
		if (Value.Tick <= PreviousTick || Value.Tick > StopTick || Value.PublishedPrefix < Prefix || Value.PublishedPrefix > Manifest.size()
			|| Value.PublishedExposurePrefix < ExposurePrefix || Value.PublishedExposurePrefix > Exposures.size()
			|| (Value.PublishedPrefix == Prefix && Value.PublishedExposurePrefix == ExposurePrefix)) { return ERuntimeStatus::InvalidReplay; }
		PreviousTick = Value.Tick; Prefix = Value.PublishedPrefix; ExposurePrefix = Value.PublishedExposurePrefix;
	}
	PreviousTick = 0;
	std::uint64_t TotalDispatchBytes = 0;
	for (const auto& Value : Dispatches)
	{
		const FSpatialReplayProvider* Provider = nullptr;
		for (std::uint32_t Index = 0; Index < Setup.Providers; ++Index) { if (Setup.Links[Index].Descriptor.Id == Value.Record.Key.Provider) { Provider = &Setup.Links[Index]; break; } }
		if (!Provider || Value.Record.Tick == 0 || Value.Record.Tick < PreviousTick || Value.Record.Tick > StopTick || Value.Record.Bytes != Value.Bytes.size()
			|| Value.Bytes.size() > Previous.ExpectedBytes.size() - TotalDispatchBytes) { return ERuntimeStatus::InvalidReplay; }
		FProviderWireKey Key; std::uint64_t Capability = 0, Expiry = 0; std::size_t Elements = 0;
		if (Provider->bLarge)
		{
			FSpatialLargeProviderScratch Scratch; FSpatialLargeProviderRequest Request;
			if (!Previous.Queries || DecodeSpatialLargeProviderRequest(Value.Bytes, Scratch, Request) != ERuntimeStatus::Ready) { return ERuntimeStatus::InvalidReplay; }
			Key = Request.Key; Capability = Request.Capability; Expiry = Request.ExpiryTick;
			Elements = Request.Kind == ESpatialProviderWork::QueryNavigation ? Request.Destinations.size() : Request.Rays.empty() ? 1 : Request.Rays.size();
		}
		else
		{
			FSpatialProviderRequestScratch Scratch; FSpatialProviderRequest Request;
			if (DecodeSpatialProviderRequest(Value.Bytes, Scratch, Request) != ERuntimeStatus::Ready) { return ERuntimeStatus::InvalidReplay; }
			Key = Request.Key; Capability = Request.Capability; Expiry = Request.ExpiryTick; Elements = Request.Rays.empty() ? 1 : Request.Rays.size();
		}
		if (Value.Record.Key != Key || Value.Record.Capability != Capability || Value.Record.Elements != Elements || Expiry < Value.Record.Tick) { return ERuntimeStatus::InvalidReplay; }
		TotalDispatchBytes += Value.Bytes.size(); PreviousTick = Value.Record.Tick;
	}
	for (std::size_t Index = 0; Index < Exposures.size(); ++Index)
	{
		const auto& Value = Exposures[Index];
		if (Value.Key.PublicationId == 0 || !Value.Key.Source.IsValid() || Spatial::FSpatialExposureCodec::Validate(Value.Bytes) != Spatial::ESpatialStatus::Ready) { return ERuntimeStatus::InvalidReplay; }
		QueryWire::FReader ExposureReader{Value.Bytes}; static_cast<void>(ExposureReader.Get(4)); static_cast<void>(ExposureReader.Get(2));
		if (ExposureReader.Revision() != Value.Key.Source) { return ERuntimeStatus::InvalidReplay; }
		if (Value.StorageOrdinal != UINT32_MAX)
		{
			if (Value.StorageOrdinal >= Index || Exposures[Value.StorageOrdinal].Key.Source != Value.Key.Source
				|| Value.Bytes.size() != Exposures[Value.StorageOrdinal].Bytes.size()
				|| !std::equal(Value.Bytes.begin(), Value.Bytes.end(), Exposures[Value.StorageOrdinal].Bytes.begin())) { return ERuntimeStatus::InvalidReplay; }
		}
	}
	std::uint64_t RetainedPorts = 0;
	for (std::uint32_t Index = 0; Index < Setup.Providers; ++Index)
	{
		const auto& Link = Setup.Links[Index];
		if (Link.bLarge)
		{
			if (!Previous.Queries || Link.RetainedPortBytes > Previous.Queries->Config.MaxRetainedPortBytes - RetainedPorts) { return ERuntimeStatus::InvalidReplay; }
			RetainedPorts += Link.RetainedPortBytes;
		}
		if (!ValidSpatialProvider(Link.Descriptor, Link.QueueSlots, Previous.Config.LogicalCreditsPerLink, Link.bLarge)) { return ERuntimeStatus::InvalidReplay; }
		for (std::uint32_t Earlier = 0; Earlier < Index; ++Earlier)
		{
			if (Setup.Links[Earlier].Descriptor.Id == Link.Descriptor.Id) { return ERuntimeStatus::InvalidReplay; }
		}
	}
	auto Candidate = RuntimeSupport::TryMakeUnique<FRuntimeSpatialState>();
	if (!Candidate) { return ERuntimeStatus::AllocationFailure; }
	const auto Prepared = Candidate->Prepare(State->Config, Setup.InitialProviderIncarnation);
	if (Prepared != ERuntimeStatus::Ready) { return Prepared; }
	auto Publisher = FSpatialSourceCatalogState::MakePublisher(Candidate->Catalog);
	for (const auto& Entry : Manifest)
	{
		Spatial::FSpatialNavLease Nav;
		const auto Loaded = Spatial::FSpatialNavSourceCodec::Load(Entry.Bytes, Nav);
		if (Loaded != Spatial::ESpatialStatus::Ready) { return Loaded == Spatial::ESpatialStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay; }
		if (Nav->GetRevision() != Entry.Key.Revision) { return ERuntimeStatus::InvalidReplay; }
		const auto Count = Candidate->Catalog->PublishedCount();
		FSpatialSourceKey Key;
		const auto Published = Publisher.TryPublish(Nav, Key);
		if (Published != ESpatialSourcePublicationStatus::Ready)
		{
			return Published == ESpatialSourcePublicationStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay;
		}
		if (Key != Entry.Key || Candidate->Catalog->PublishedCount() != Count + 1) { return ERuntimeStatus::InvalidReplay; }
	}
	Publisher = {};
	if (Candidate->Queries)
	{
		auto ExposurePublisher = FSpatialExposureCatalogState::MakePublisher(Candidate->Queries->Exposures);
		for (std::size_t Index = 0; Index < Exposures.size(); ++Index)
		{
			const auto& Entry = Exposures[Index]; Spatial::FSpatialExposureLease Exposure;
			if (Entry.StorageOrdinal == UINT32_MAX)
			{
				const auto Loaded = Spatial::FSpatialExposureCodec::Load(Entry.Bytes, Exposure);
				if (Loaded != Spatial::ESpatialStatus::Ready) { return Loaded == Spatial::ESpatialStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay; }
			}
			else
			{
				FSpatialExposureCatalogEntryView PreviousEntry;
				if (Candidate->Queries->Exposures->ReadEntry(Entry.StorageOrdinal, Candidate->Queries->Exposures->PublishedCount(), PreviousEntry) != ESpatialExposurePublicationStatus::Ready) { return ERuntimeStatus::InvalidReplay; }
				Exposure = PreviousEntry.Lease.GetExposure();
			}
			if (Exposure->GetSource() != Entry.Key.Source) { return ERuntimeStatus::InvalidReplay; }
			FSpatialExposureKey Key; const auto Count = Candidate->Queries->Exposures->PublishedCount();
			const auto Published = ExposurePublisher.TryPublish(Entry.Key.PublicationId, Exposure, Key);
			if (Published != ESpatialExposurePublicationStatus::Ready) { return Published == ESpatialExposurePublicationStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay; }
			if (Key != Entry.Key || Candidate->Queries->Exposures->PublishedCount() != Count + 1) { return ERuntimeStatus::InvalidReplay; }
		}
		Candidate->Queries->NextIncarnation = Setup.InitialQueryIncarnation; Candidate->Queries->RetainedPortBytes = RetainedPorts;
	}
	for (std::uint32_t Index = 0; Index < Setup.Providers; ++Index)
	{
		const auto& Description = Setup.Links[Index];
		auto& Link = Candidate->Links[Index];
		const auto Bound = Candidate->Ledger.Bind(Description.Descriptor, {}, Link.Binding);
		if (Bound != EProviderStatus::Ready) { return ERuntimeStatus::InvalidReplay; }
		Link.bLarge = Description.bLarge; Link.Descriptor = Description.Descriptor; Link.QueueSlots = Description.QueueSlots; Link.bUsed = true; Link.bActive = true;
	}
	for (std::size_t Index = 0; Index < Dispatches.size(); ++Index)
	{
		Candidate->ExpectedDispatches[Index] = Dispatches[Index].Record;
		Candidate->ExpectedOffsets[Index] = Candidate->ExpectedBytesUsed;
		std::copy(Dispatches[Index].Bytes.begin(), Dispatches[Index].Bytes.end(), Candidate->ExpectedBytes.begin() + Candidate->ExpectedBytesUsed);
		Candidate->ExpectedBytesUsed += static_cast<std::uint32_t>(Dispatches[Index].Bytes.size());
	}
	if (!Visibility.empty()) { std::copy(Visibility.begin(), Visibility.end(), Candidate->Visibility.begin()); }
	Candidate->VisibilityCount = static_cast<std::uint32_t>(Visibility.size());
	Candidate->ExpectedCount = static_cast<std::uint32_t>(Dispatches.size());
	Candidate->NextPin = Setup.InitialPinOrdinal;
	Candidate->Setup = Setup;
	Candidate->Mode = FRuntimeSpatialState::EMode::Replay;
	const auto Admission = State->Admission.PrepareReplay(Records, Controls);
	if (Admission != ERuntimeStatus::Ready) { return Admission; }
	State->Spatial = std::move(Candidate);
	State->NextSpatialTileIncarnation = Setup.InitialTileIncarnation;
	State->NextSpatialProviderIncarnation = Setup.InitialProviderIncarnation;
	State->NextSpatialPinOrdinal = Setup.InitialPinOrdinal;
	State->NextSpatialQueryIncarnation = Setup.InitialQueryIncarnation;
	State->Config.StageBudget = Setup.Config.StageBudget;
	State->Admission.StartReplay(*State);
	if (State->Admission.ReplayStopsAt(0)) { Lifecycle = ERuntimeLifecycle::Stopped; }
	return ERuntimeStatus::Ready;
}
}
