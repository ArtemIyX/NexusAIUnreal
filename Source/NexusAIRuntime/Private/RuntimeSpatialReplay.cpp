#include "AIRuntime/RuntimeSpatialReplay.h"
#include "AIRuntime/RuntimeInstance.h"
#include "RuntimeInstanceState.h"
#include "Spatial/Providers/SpatialNavSourceCodec.h"

#include <algorithm>

namespace Nexus::AIRuntime
{
ERuntimeStatus FRuntimeInstance::PrepareSpatialReplay(FRuntimeOwner Owner, const FSpatialReplaySetup& Setup,
	std::span<const FSpatialReplaySource> Manifest, std::span<const FSpatialSourceVisibility> Visibility,
	std::span<const FSpatialReplayDispatch> Dispatches, std::span<const FAdmissionReplayRecord> Records,
	std::span<const FAdmissionControlRecord> Controls) noexcept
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
	auto& Previous = *State->Spatial;
	if (State->Clock.Observe().Tick != 0 || Previous.IsManaged() || State->Admission.Observe().bReplay
		|| Previous.HasExternalReferences() || Previous.Setup.Providers != 0) { return ERuntimeStatus::InvalidTransition; }
	for (const auto& Tile : Previous.Tiles) { if (Tile.bUsed) { return ERuntimeStatus::InvalidTransition; } }
	for (const auto& Stream : State->Admission.Streams) { if (Stream.bAttached) { return ERuntimeStatus::InvalidTransition; } }
	if (!(Setup.Config.Spatial == State->Config.Spatial) || Setup.InitialTileIncarnation < State->NextSpatialTileIncarnation
		|| Setup.InitialProviderIncarnation < Previous.Ledger.ReadNextIncarnation() || Setup.InitialPinOrdinal < Previous.NextPin
		|| Setup.InitialTileIncarnation == UINT64_MAX || Setup.InitialProviderIncarnation == UINT64_MAX || Setup.InitialPinOrdinal == UINT64_MAX
		|| Setup.Providers > Previous.Links.size() || Setup.ManifestCount != Manifest.size() || Setup.DispatchCount != Dispatches.size()
		|| Manifest.size() > Previous.Config.Sources.MaxRevisions || Visibility.size() > Previous.Visibility.size()
		|| Dispatches.size() > Previous.Config.MaxDispatchTraceRecords) { return ERuntimeStatus::InvalidReplay; }
	const auto Builtins = (State->Config.Utility.bEnabled ? 1u : 0u) + 1;
	if (Setup.Config.StageBudget > UINT32_MAX - Builtins) { return ERuntimeStatus::InvalidReplay; }
	std::uint64_t StopTick = UINT64_MAX;
	for (const auto& Control : Controls)
	{
		if (Control.Kind == EAdmissionControlKind::StageBudget && Control.Budget > UINT32_MAX - Builtins) { return ERuntimeStatus::InvalidReplay; }
		if (Control.Kind == EAdmissionControlKind::Stop) { StopTick = (std::min)(StopTick, Control.Tick); }
	}
	std::uint64_t PreviousTick = 0;
	std::uint32_t Prefix = 0;
	for (const auto& Value : Visibility)
	{
		if (Value.Tick <= PreviousTick || Value.Tick > StopTick || Value.PublishedPrefix <= Prefix || Value.PublishedPrefix > Manifest.size()) { return ERuntimeStatus::InvalidReplay; }
		PreviousTick = Value.Tick; Prefix = Value.PublishedPrefix;
	}
	PreviousTick = 0;
	for (const auto& Value : Dispatches)
	{
		FSpatialProviderRequestScratch Scratch;
		FSpatialProviderRequest Request;
		if (Value.Record.Tick == 0 || Value.Record.Tick < PreviousTick || Value.Record.Tick > StopTick
			|| Value.Bytes.size() > 4096 || Value.Record.Bytes != Value.Bytes.size()
			|| DecodeSpatialProviderRequest(Value.Bytes, Scratch, Request) != ERuntimeStatus::Ready
			|| Value.Record.Key != Request.Key || Value.Record.Capability != Request.Capability
			|| Value.Record.Elements != (Request.Rays.empty() ? 1 : Request.Rays.size()) || Request.ExpiryTick < Value.Record.Tick)
		{
			return ERuntimeStatus::InvalidReplay;
		}
		PreviousTick = Value.Record.Tick;
	}
	for (std::uint32_t Index = 0; Index < Setup.Providers; ++Index)
	{
		const auto& Link = Setup.Links[Index];
		if (!ValidSpatialProvider(Link.Descriptor, Link.QueueSlots, Previous.Config.LogicalCreditsPerLink)) { return ERuntimeStatus::InvalidReplay; }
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
	for (std::uint32_t Index = 0; Index < Setup.Providers; ++Index)
	{
		const auto& Description = Setup.Links[Index];
		auto& Link = Candidate->Links[Index];
		const auto Bound = Candidate->Ledger.Bind(Description.Descriptor, {}, Link.Binding);
		if (Bound != EProviderStatus::Ready) { return ERuntimeStatus::InvalidReplay; }
		Link.Descriptor = Description.Descriptor; Link.QueueSlots = Description.QueueSlots; Link.bUsed = true; Link.bActive = true;
	}
	for (std::size_t Index = 0; Index < Dispatches.size(); ++Index)
	{
		Candidate->ExpectedDispatches[Index] = Dispatches[Index].Record;
		std::copy(Dispatches[Index].Bytes.begin(), Dispatches[Index].Bytes.end(), Candidate->ExpectedBytes.begin() + Index * 4096);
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
	State->Config.StageBudget = Setup.Config.StageBudget;
	State->Admission.StartReplay(*State);
	if (State->Admission.ReplayStopsAt(0)) { Lifecycle = ERuntimeLifecycle::Stopped; }
	return ERuntimeStatus::Ready;
}
}
