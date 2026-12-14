#include "RuntimeReplayCandidate.h"
#include "Spatial/Providers/SpatialProviderRevision.h"
#include "Spatial/Providers/SpatialNavSourceCodec.h"
#include "Spatial/Providers/SpatialExposureCodec.h"
#include <algorithm>
namespace Nexus::AIRuntime::RuntimeReplaySpatial
{
ERuntimeStatus Validate(const FInstanceState& State, const FRuntimeReplaySetup& Setup,
	const FRuntimeReplayInputsView& Inputs, std::uint64_t StopTick) noexcept
{
	const auto Manifest = Inputs.SpatialSources;
	const auto Exposures = Inputs.SpatialExposures;
	const auto Visibility = Inputs.SpatialVisibility;
	const auto Dispatches = Inputs.SpatialDispatches;
	const auto& Topology = Setup.Topology;
	if (!State.Spatial)
	{
		return Manifest.empty() && Exposures.empty() && Visibility.empty() && Dispatches.empty() && !Topology.SpatialProviderCount
			? ERuntimeStatus::Ready : ERuntimeStatus::InvalidReplay;
	}
	const auto& Previous = *State.Spatial;
	const auto& Seeds = Setup.Seeds;
	if (!(Setup.Config.Spatial == State.Config.Spatial) || Topology.SpatialProviderCount > Topology.SpatialProviders.size() ||
		Topology.SpatialProviderCount > Previous.Links.size() || Topology.SpatialSourceCount != Manifest.size() ||
		Topology.SpatialExposureCount != Exposures.size() || Topology.SpatialDispatchCount != Dispatches.size() ||
		Manifest.size() > Previous.Config.Sources.MaxRevisions || Visibility.size() > Previous.Visibility.size() ||
		Dispatches.size() > Previous.ExpectedDispatches.size() ||
		(Previous.Queries ? Exposures.size() > Previous.Queries->Config.Exposures.MaxPublications : !Exposures.empty()))
	{
		return ERuntimeStatus::InvalidReplay;
	}
	if (!Seeds.NextSpatialTileIncarnation || Seeds.NextSpatialTileIncarnation == UINT64_MAX ||
		!Seeds.NextSpatialProviderIncarnation || Seeds.NextSpatialProviderIncarnation == UINT64_MAX ||
		!Seeds.NextSpatialPinOrdinal || Seeds.NextSpatialPinOrdinal == UINT64_MAX ||
		!Seeds.NextSpatialQueryIncarnation || Seeds.NextSpatialQueryIncarnation == UINT64_MAX ||
		Seeds.NextSpatialTileIncarnation < State.NextSpatialTileIncarnation ||
		Seeds.NextSpatialProviderIncarnation < Previous.Ledger.ReadNextIncarnation() ||
		Seeds.NextSpatialPinOrdinal < Previous.NextPin ||
		Seeds.NextSpatialQueryIncarnation < (Previous.Queries ? Previous.Queries->NextIncarnation : State.NextSpatialQueryIncarnation) ||
		Topology.SpatialProviderCount > UINT64_MAX - Seeds.NextSpatialProviderIncarnation)
	{
		return ERuntimeStatus::InvalidReplay;
	}
	std::uint64_t SourceBytes = 0;
	for (std::size_t Index = 0; Index < Manifest.size(); ++Index)
	{
		const auto& Entry = Manifest[Index];
		Spatial::FSpatialNavSourceCapacity Capacity;
		if (Spatial::FSpatialNavSourceCodec::MeasureCanonical(Entry.Bytes, Capacity) != Spatial::ESpatialStatus::Ready ||
			Capacity.Revision != Entry.Key.Revision) { return ERuntimeStatus::InvalidReplay; }
		for (std::size_t Earlier = 0; Earlier < Index; ++Earlier)
		{
			if (Manifest[Earlier].Key == Entry.Key) { return ERuntimeStatus::InvalidReplay; }
		}
		std::array<std::byte, Spatial::FSpatialProviderRevisionCodec::EncodedBytes> Revision;
		FProviderCapacity Context;
		if (Spatial::FSpatialProviderRevisionCodec::Encode(Capacity.Revision, Revision) != Spatial::ESpatialStatus::Ready ||
			FProviderData::Measure(SpatialSourceContextSchema, Revision, {}, Context, 0) != EProviderStatus::Ready)
		{
			return ERuntimeStatus::InvalidReplay;
		}
		const auto Available = Previous.Config.Sources.MaxRetainedBytes - SourceBytes;
		if (Capacity.RetainedBytes > Available || Context.ReservedBytes > Available - Capacity.RetainedBytes)
		{
			return ERuntimeStatus::CapacityExceeded;
		}
		SourceBytes += Capacity.RetainedBytes + Context.ReservedBytes;
	}
	std::uint64_t ExposureBytes = 0;
	for (std::size_t Index = 0; Index < Exposures.size(); ++Index)
	{
		const auto& Entry = Exposures[Index];
		Spatial::FSpatialExposureCapacity Capacity;
		if (!Entry.Key.PublicationId || Spatial::FSpatialExposureCodec::MeasureCanonical(Entry.Bytes, Capacity) != Spatial::ESpatialStatus::Ready ||
			Capacity.Source != Entry.Key.Source) { return ERuntimeStatus::InvalidReplay; }
		for (std::size_t Earlier = 0; Earlier < Index; ++Earlier)
		{
			if (Exposures[Earlier].Key == Entry.Key) { return ERuntimeStatus::InvalidReplay; }
		}
		if (Entry.StorageOrdinal == UINT32_MAX)
		{
			if (Capacity.RetainedBytes > Previous.Queries->Config.Exposures.MaxRetainedBytes - ExposureBytes)
			{
				return ERuntimeStatus::CapacityExceeded;
			}
			ExposureBytes += Capacity.RetainedBytes;
		}
		else
		{
			if (Entry.StorageOrdinal >= Index) { return ERuntimeStatus::InvalidReplay; }
			const auto& Earlier = Exposures[Entry.StorageOrdinal];
			if (Earlier.Key.Source != Entry.Key.Source || Earlier.Bytes.size() != Entry.Bytes.size() ||
				!std::equal(Entry.Bytes.begin(), Entry.Bytes.end(), Earlier.Bytes.begin())) { return ERuntimeStatus::InvalidReplay; }
		}
	}
	std::uint64_t RetainedPorts = 0;
	for (std::uint32_t Index = 0; Index < Topology.SpatialProviderCount; ++Index)
	{
		const auto& Link = Topology.SpatialProviders[Index];
		if (!ValidSpatialProvider(Link.Descriptor, Link.QueueSlots, Previous.Config.LogicalCreditsPerLink, Link.bLarge))
		{
			return ERuntimeStatus::InvalidReplay;
		}
		if (Link.bLarge)
		{
			if (!Previous.Queries || Link.RetainedPortBytes > Previous.Queries->Config.MaxRetainedPortBytes - RetainedPorts)
			{
				return ERuntimeStatus::InvalidReplay;
			}
			RetainedPorts += Link.RetainedPortBytes;
		}
		for (std::uint32_t Earlier = 0; Earlier < Index; ++Earlier)
		{
			if (Topology.SpatialProviders[Earlier].Descriptor.Id == Link.Descriptor.Id) { return ERuntimeStatus::InvalidReplay; }
		}
	}
	std::uint64_t LastTick = 0;
	std::uint32_t SourcePrefix = 0, ExposurePrefix = 0;
	for (const auto& Entry : Visibility)
	{
		if (Entry.Tick <= LastTick || Entry.Tick > StopTick || Entry.PublishedPrefix < SourcePrefix || Entry.PublishedPrefix > Manifest.size() ||
			Entry.PublishedExposurePrefix < ExposurePrefix || Entry.PublishedExposurePrefix > Exposures.size() ||
			(Entry.PublishedPrefix == SourcePrefix && Entry.PublishedExposurePrefix == ExposurePrefix)) { return ERuntimeStatus::InvalidReplay; }
		LastTick = Entry.Tick; SourcePrefix = Entry.PublishedPrefix; ExposurePrefix = Entry.PublishedExposurePrefix;
	}
	LastTick = 0;
	// Spatial records published requests only; admission/control replay reconstructs closes and credit release.
	std::uint64_t DispatchBytes = 0;
	for (std::size_t Index = 0; Index < Dispatches.size(); ++Index)
	{
		const auto& Entry = Dispatches[Index];
		std::uint32_t ProviderIndex = 0;
		while (ProviderIndex < Topology.SpatialProviderCount && Topology.SpatialProviders[ProviderIndex].Descriptor.Id != Entry.Record.Key.Provider) { ++ProviderIndex; }
		if (ProviderIndex == Topology.SpatialProviderCount || !Entry.Record.Tick || Entry.Record.Tick < LastTick || Entry.Record.Tick > StopTick ||
			Entry.Record.Bytes != Entry.Bytes.size() || Entry.Bytes.size() > Previous.ExpectedBytes.size() - DispatchBytes ||
			Entry.Bytes.size() > UINT32_MAX - DispatchBytes) { return ERuntimeStatus::InvalidReplay; }
		const auto& Provider = Topology.SpatialProviders[ProviderIndex];
		FProviderWireKey Key; Spatial::FSpatialRevision Revision; FSpatialExposureKey Exposure;
		std::uint64_t Capability = 0, Expiry = 0; std::uint32_t Schema = 0; std::size_t Elements = 0;
		if (Provider.bLarge)
		{
			FSpatialLargeProviderScratch Scratch; FSpatialLargeProviderRequest Request;
			if (DecodeSpatialLargeProviderRequest(Entry.Bytes, Scratch, Request) != ERuntimeStatus::Ready) { return ERuntimeStatus::InvalidReplay; }
			Key = Request.Key; Capability = Request.Capability; Expiry = Request.ExpiryTick; Schema = Request.Schema; Revision = Request.Revision; Exposure = Request.Exposure;
			Elements = Request.Kind == ESpatialProviderWork::QueryNavigation ? Request.Destinations.size() : Request.Rays.empty() ? 1 : Request.Rays.size();
		}
		else
		{
			FSpatialProviderRequestScratch Scratch; FSpatialProviderRequest Request;
			if (DecodeSpatialProviderRequest(Entry.Bytes, Scratch, Request) != ERuntimeStatus::Ready) { return ERuntimeStatus::InvalidReplay; }
			Key = Request.Key; Capability = Request.Capability; Expiry = Request.ExpiryTick; Schema = Request.Schema; Revision = Request.Revision;
			Elements = Request.Rays.empty() ? 1 : Request.Rays.size();
		}
		if (Entry.Record.Key != Key || Entry.Record.Capability != Capability || Entry.Record.Elements != Elements || Expiry < Entry.Record.Tick ||
			Schema != Provider.Descriptor.RequestSchema || !Capability || (Capability & Provider.Descriptor.Capabilities) != Capability ||
			Key.Incarnation < Seeds.NextSpatialProviderIncarnation + ProviderIndex || Key.Incarnation == UINT64_MAX)
		{
			return ERuntimeStatus::InvalidReplay;
		}
		SourcePrefix = 0; ExposurePrefix = 0;
		for (const auto& Visible : Visibility)
		{
			if (Visible.Tick > Entry.Record.Tick) { break; }
			SourcePrefix = Visible.PublishedPrefix; ExposurePrefix = Visible.PublishedExposurePrefix;
		}
		bool SourceFound = false, ExposureFound = !Exposure.PublicationId;
		for (std::uint32_t Source = 0; Source < SourcePrefix; ++Source) { SourceFound |= Manifest[Source].Key.Revision == Revision; }
		for (std::uint32_t Raster = 0; Raster < ExposurePrefix; ++Raster) { ExposureFound |= Exposures[Raster].Key == Exposure; }
		if (!SourceFound || !ExposureFound) { return ERuntimeStatus::InvalidReplay; }
		for (std::size_t Earlier = 0; Earlier < Index; ++Earlier)
		{
			if (Dispatches[Earlier].Record.Key == Key) { return ERuntimeStatus::InvalidReplay; }
		}
		DispatchBytes += Entry.Bytes.size(); LastTick = Entry.Record.Tick;
	}
	return ERuntimeStatus::Ready;
}

ERuntimeStatus Prepare(const FInstanceState& State, const FRuntimeReplaySetup& Setup, const FRuntimeReplayInputsView& Inputs, FRuntimeReplayCandidate& Candidate) noexcept
{
	if (!State.Spatial) { return ERuntimeStatus::Ready; }
	const auto Manifest = Inputs.SpatialSources; const auto Visibility = Inputs.SpatialVisibility; const auto Dispatches = Inputs.SpatialDispatches; const auto Exposures = Inputs.SpatialExposures;
	FSpatialReplaySetup Legacy; Legacy.Config = Setup.Config; Legacy.InitialTileIncarnation = Setup.Seeds.NextSpatialTileIncarnation; Legacy.InitialProviderIncarnation = Setup.Seeds.NextSpatialProviderIncarnation;
	Legacy.InitialPinOrdinal = Setup.Seeds.NextSpatialPinOrdinal; Legacy.InitialQueryIncarnation = Setup.Seeds.NextSpatialQueryIncarnation;
	Legacy.Providers = Setup.Topology.SpatialProviderCount; Legacy.Links = Setup.Topology.SpatialProviders; Legacy.ManifestCount = Setup.Topology.SpatialSourceCount; Legacy.ExposureManifestCount = Setup.Topology.SpatialExposureCount; Legacy.DispatchCount = Setup.Topology.SpatialDispatchCount;
	const auto& Links = Legacy.Links;
	std::uint64_t RetainedPorts = 0; for (std::uint32_t I = 0; I < Legacy.Providers; ++I) { if (Links[I].bLarge) { RetainedPorts += Links[I].RetainedPortBytes; } }
	auto& Service = Candidate.Spatial;
	Service = RuntimeSupport::TryMakeUnique<FRuntimeSpatialState>();
	if (!Service) { return ERuntimeStatus::AllocationFailure; }
	const auto Prepared = Service->Prepare(Setup.Config, Legacy.InitialProviderIncarnation);
	if (Prepared != ERuntimeStatus::Ready) { return Prepared; }
	Service->NextPin = Legacy.InitialPinOrdinal;
	if (Service->Queries)
	{
		Service->Queries->NextIncarnation = Legacy.InitialQueryIncarnation;
		Service->Queries->RetainedPortBytes = RetainedPorts;
	}
	auto Publisher = FSpatialSourceCatalogState::MakePublisher(Service->Catalog);
	for (const auto& Entry : Manifest)
	{
		Spatial::FSpatialNavLease Nav;
		const auto Loaded = Spatial::FSpatialNavSourceCodec::Load(Entry.Bytes, Nav);
		if (Loaded != Spatial::ESpatialStatus::Ready) { return Loaded == Spatial::ESpatialStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay; }
		if (Nav->GetRevision() != Entry.Key.Revision) { return ERuntimeStatus::InvalidReplay; }
		const auto Count = Service->Catalog->PublishedCount();
		FSpatialSourceKey Key;
		const auto Published = Publisher.TryPublish(Nav, Key);
		if (Published != ESpatialSourcePublicationStatus::Ready)
		{
			return Published == ESpatialSourcePublicationStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay;
		}
		if (Key != Entry.Key || Service->Catalog->PublishedCount() != Count + 1) { return ERuntimeStatus::InvalidReplay; }
	}
	Publisher = {};
	if (Service->Queries)
	{
		auto ExposurePublisher = FSpatialExposureCatalogState::MakePublisher(Service->Queries->Exposures);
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
				if (Service->Queries->Exposures->ReadEntry(Entry.StorageOrdinal, Service->Queries->Exposures->PublishedCount(), PreviousEntry) != ESpatialExposurePublicationStatus::Ready) { return ERuntimeStatus::InvalidReplay; }
				Exposure = PreviousEntry.Lease.GetExposure();
			}
			if (Exposure->GetSource() != Entry.Key.Source) { return ERuntimeStatus::InvalidReplay; }
			FSpatialExposureKey Key; const auto Count = Service->Queries->Exposures->PublishedCount();
			const auto Published = ExposurePublisher.TryPublish(Entry.Key.PublicationId, Exposure, Key);
			if (Published != ESpatialExposurePublicationStatus::Ready) { return Published == ESpatialExposurePublicationStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay; }
			if (Key != Entry.Key || Service->Queries->Exposures->PublishedCount() != Count + 1) { return ERuntimeStatus::InvalidReplay; }
		}
	}
	for (std::uint32_t Index = 0; Index < Legacy.Providers; ++Index)
	{
		const auto& Description = Legacy.Links[Index];
		auto& Link = Service->Links[Index];
		const auto Bound = Service->Ledger.Bind(Description.Descriptor, {}, Link.Binding);
		if (Bound != EProviderStatus::Ready) { return ERuntimeStatus::InvalidReplay; }
		Link.bLarge = Description.bLarge; Link.Descriptor = Description.Descriptor; Link.QueueSlots = Description.QueueSlots; Link.bUsed = true; Link.bActive = true;
	}
	for (std::size_t Index = 0; Index < Dispatches.size(); ++Index)
	{
		Service->ExpectedDispatches[Index] = Dispatches[Index].Record;
		Service->ExpectedOffsets[Index] = Service->ExpectedBytesUsed;
		std::copy(Dispatches[Index].Bytes.begin(), Dispatches[Index].Bytes.end(), Service->ExpectedBytes.begin() + Service->ExpectedBytesUsed);
		Service->ExpectedBytesUsed += static_cast<std::uint32_t>(Dispatches[Index].Bytes.size());
	}
	if (!Visibility.empty()) { std::copy(Visibility.begin(), Visibility.end(), Service->Visibility.begin()); }
	Service->VisibilityCount = static_cast<std::uint32_t>(Visibility.size());
	Service->ExpectedCount = static_cast<std::uint32_t>(Dispatches.size());
	Service->Setup = Legacy;
	Service->Mode = FRuntimeSpatialState::EMode::Replay;
	return ERuntimeStatus::Ready;
}
}
