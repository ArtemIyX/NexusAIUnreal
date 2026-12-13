#include "RuntimeReplayCandidate.h"
#include "RuntimeFoliageCodec.h"
#include "AITransport/OwnedMessageLane.h"
#include <limits>
#include <algorithm>
namespace Nexus::AIRuntime::RuntimeReplayPerception
{
namespace
{
ERuntimeStatus SceneStatus(EFoliageSceneStatus Status) noexcept
{
	if (Status == EFoliageSceneStatus::AllocationFailure) { return ERuntimeStatus::AllocationFailure; }
	if (Status == EFoliageSceneStatus::Capacity || Status == EFoliageSceneStatus::ByteCapacity || Status == EFoliageSceneStatus::Full) { return ERuntimeStatus::CapacityExceeded; }
	return Status == EFoliageSceneStatus::Ready ? ERuntimeStatus::Ready : ERuntimeStatus::InvalidReplay;
}
}
ERuntimeStatus Prepare(const FInstanceState& State, const FRuntimeReplaySetup& Setup, const FRuntimeReplayInputsView& Inputs, FRuntimeReplayCandidate& Candidate) noexcept
{
	const auto Scenes = Inputs.Scenes; const auto Visibility = Inputs.SceneVisibility; const auto Navigation = Inputs.Navigation; const auto NavigationVisibility = Inputs.NavigationVisibility;
	const auto ConditionBundles = Inputs.ConditionBundles; const auto ConditionVisibility = Inputs.ConditionVisibility; const auto HfsmPrograms = Inputs.HfsmPrograms; const auto HfsmVisibility = Inputs.HfsmVisibility;
	const auto PlanningPrograms = Inputs.PlanningPrograms; const auto PlanningVisibility = Inputs.PlanningVisibility; const auto Dispatches = Inputs.VisionDispatches; const auto LaneBytes = Candidate.VisionLaneBytes;
	auto& Foliage = Candidate.Foliage;
	auto& CandidateVisibility = Candidate.SceneVisibility;
	if (State.Foliage)
	{
		auto Status=SceneStatus(FRuntimeFoliageCatalogState::Prepare(State.Config.Foliage,Foliage));
		if (Status!=ERuntimeStatus::Ready) { return Status; }
		if (!CandidateVisibility.TryReserve(State.FoliageVisibility.capacity())) { return ERuntimeStatus::AllocationFailure; }
		CandidateVisibility.resize(Visibility.size()); std::copy(Visibility.begin(),Visibility.end(),CandidateVisibility.begin());
		for (const auto& Scene:Scenes)
		{
			FRuntimeFoliageSceneLease Lease;
			Status=SceneStatus(PrepareFoliageScene(Scene.Bytes,State.Config.Foliage.SceneLimits,Lease));
			if (Status!=ERuntimeStatus::Ready) { return Status; }
			if (Lease.GetKey()!=Scene.Key) { return ERuntimeStatus::InvalidReplay; }
			auto Publisher=FRuntimeFoliageCatalogState::MakePublisher(Foliage); FRuntimeFoliageKey Key;
			Status=SceneStatus(Publisher.TryPublish(Lease,Key));
			if (Status!=ERuntimeStatus::Ready) { return Status; }
		}
	}
	auto& NavigationCatalog = Candidate.Navigation;
	auto& CandidateNavigationVisibility = Candidate.NavigationVisibility;
	if (State.BeliefNavigation)
	{
		const auto Prepared = FRuntimeBeliefNavigationCatalogState::Prepare(State.Config.BeliefNavigation, NavigationCatalog);
		if (Prepared != EBeliefNavigationPublicationStatus::Ready) { return Prepared == EBeliefNavigationPublicationStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay; }
		if (!CandidateNavigationVisibility.TryReserve(State.NavigationVisibility.capacity())) { return ERuntimeStatus::AllocationFailure; }
		CandidateNavigationVisibility.resize(NavigationVisibility.size()); std::copy(NavigationVisibility.begin(), NavigationVisibility.end(), CandidateNavigationVisibility.begin());
		for (const auto& Entry : Navigation)
		{
			Beliefs::FBeliefNavigationLease Lease;
			const auto Decoded = Beliefs::FBeliefNavigationSnapshot::Decode(Entry.Bytes, State.Config.BeliefNavigation.SnapshotLimits, Lease);
			if (Decoded != Beliefs::EBeliefStatus::Ok) { return Decoded == Beliefs::EBeliefStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : Decoded == Beliefs::EBeliefStatus::CapacityExceeded ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidReplay; }
			if (Lease->GetKey() != Entry.Key) { return ERuntimeStatus::InvalidReplay; }
			auto Publisher = FRuntimeBeliefNavigationCatalogState::MakePublisher(NavigationCatalog); Beliefs::FBeliefNavigationKey Key;
			const auto Published = Publisher.TryPublish(Lease, Key);
			if (Published != EBeliefNavigationPublicationStatus::Ready) { return Published == EBeliefNavigationPublicationStatus::ByteCapacity ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidReplay; }
		}
	}
	auto& ConditionCatalog = Candidate.Conditions;
	auto& CandidateConditionVisibility = Candidate.ConditionVisibility;
	if (State.ConditionBundles)
	{
		const auto Prepared = FRuntimeConditionBundleCatalogState::Prepare(State.Config.ConditionBundles, ConditionCatalog);
		if (Prepared != EConditionBundlePublicationStatus::Ready) { return Prepared == EConditionBundlePublicationStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay; }
		if (!CandidateConditionVisibility.TryReserve(State.ConditionBundleVisibility.capacity())) { return ERuntimeStatus::AllocationFailure; }
		CandidateConditionVisibility.resize(ConditionVisibility.size()); std::copy(ConditionVisibility.begin(), ConditionVisibility.end(), CandidateConditionVisibility.begin());
		for (const auto& Entry : ConditionBundles)
		{
			ConditionVM::FConditionBundleLease Lease;
			const auto Decoded = ConditionVM::FConditionBundle::Decode(Entry.Bytes, State.Config.ConditionBundles.BundleLimits, Lease);
			if (Decoded.Status != ConditionVM::EConditionBundleStatus::Ready) { return Decoded.Status == ConditionVM::EConditionBundleStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay; }
			if (Lease->GetKey() != Entry.Key) { return ERuntimeStatus::InvalidReplay; }
			auto Publisher = FRuntimeConditionBundleCatalogState::MakePublisher(ConditionCatalog); ConditionVM::FConditionBundleKey Key;
			const auto Published = Publisher.TryPublish(Lease, Key);
			if (Published != EConditionBundlePublicationStatus::Ready) { return Published == EConditionBundlePublicationStatus::ByteCapacity ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidReplay; }
		}
	}
	auto& Blackboard = Candidate.Blackboard;
	if (State.Blackboard)
	{
		Blackboard = RuntimeSupport::TryMakeUnique<FRuntimeBlackboardState>();
		if (!Blackboard) { return ERuntimeStatus::AllocationFailure; }
		const auto Ready = Blackboard->Prepare(State.Config.Blackboard, State.OwnerIdentity, State.DirectoryEpoch, ConditionCatalog, State.Config.BlackboardBindings, Setup.Seeds.Blackboard);
		if (Ready != ERuntimeStatus::Ready) { return Ready; }
	}
	auto& ProgramCatalog = Candidate.HfsmPrograms;
	auto& CandidateHfsmVisibility = Candidate.HfsmVisibility;
	if (State.HfsmPrograms)
	{
		const auto Prepared = FRuntimeHfsmProgramCatalogState::Prepare(State.Config.HfsmPrograms, State.Config.Blackboard.bEnabled, State.Config.ConditionBundles.bEnabled, ProgramCatalog);
		if (Prepared != EHfsmProgramPublicationStatus::Ready) { return Prepared == EHfsmProgramPublicationStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay; }
		if (!CandidateHfsmVisibility.TryReserve(State.HfsmProgramVisibility.capacity())) { return ERuntimeStatus::AllocationFailure; }
		CandidateHfsmVisibility.resize(HfsmVisibility.size()); std::copy(HfsmVisibility.begin(), HfsmVisibility.end(), CandidateHfsmVisibility.begin());
		for (const auto& Entry : HfsmPrograms)
		{
			FRuntimeHfsmProgramLease Lease;
			const auto Decoded = FRuntimeHfsmProgram::Decode(Entry.Bytes, State.Config.HfsmPrograms.ProgramLimits, Lease);
			if (Decoded.Status != ERuntimeHfsmProgramStatus::Ready) { return Decoded.Status == ERuntimeHfsmProgramStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : Decoded.Status == ERuntimeHfsmProgramStatus::CapacityExceeded ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidReplay; }
			if (Lease->GetKey() != Entry.Key) { return ERuntimeStatus::InvalidReplay; }
			auto Publisher = FRuntimeHfsmProgramCatalogState::MakePublisher(ProgramCatalog); FRuntimeHfsmProgramKey Key;
			const auto Published = Publisher.TryPublish(Lease, Key);
			if (Published != EHfsmProgramPublicationStatus::Ready) { return Published == EHfsmProgramPublicationStatus::ByteCapacity ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidReplay; }
		}
	}
	auto& PlanningCatalog = Candidate.PlanningPrograms;
	auto& CandidatePlanningVisibility = Candidate.PlanningVisibility;
	if (State.PlanningPrograms)
	{
		const auto Prepared = FRuntimePlanningProgramCatalogState::Prepare(State.Config.PlanningPrograms, State.Config.Blackboard.bEnabled, State.Config.ConditionBundles.bEnabled, PlanningCatalog);
		if (Prepared != EPlanningProgramPublicationStatus::Ready)
		{ return Prepared == EPlanningProgramPublicationStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay; }
		if (!CandidatePlanningVisibility.TryReserve(State.PlanningProgramVisibility.capacity())) { return ERuntimeStatus::AllocationFailure; }
		CandidatePlanningVisibility.resize(PlanningVisibility.size());
		std::copy(PlanningVisibility.begin(), PlanningVisibility.end(), CandidatePlanningVisibility.begin());
		for (const auto& Entry : PlanningPrograms)
		{
			FRuntimePlanningProgramLease Lease;
			const auto Decoded = FRuntimePlanningProgram::Decode(Entry.Bytes, State.Config.PlanningPrograms.ProgramLimits, Lease);
			if (Decoded.Status != EPlanningProgramStatus::Ready)
			{ return Decoded.Status == EPlanningProgramStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : Decoded.Status == EPlanningProgramStatus::CapacityExceeded ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidReplay; }
			if (Lease->GetKey() != Entry.Key) { return ERuntimeStatus::InvalidReplay; }
			auto Publisher = FRuntimePlanningProgramCatalogState::MakePublisher(PlanningCatalog); FRuntimePlanningProgramKey Key;
			const auto Published = Publisher.TryPublish(Lease, Key);
			if (Published != EPlanningProgramPublicationStatus::Ready)
			{ return Published == EPlanningProgramPublicationStatus::ByteCapacity ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidReplay; }
		}
	}
	auto& Planning = Candidate.Planning;
	if (State.Planning)
	{
		Planning = RuntimeSupport::TryMakeUnique<FRuntimePlanningState>();
		if (!Planning) { return ERuntimeStatus::AllocationFailure; }
		const auto Prepared = Planning->Prepare(State.Config.Planning, State.OwnerIdentity, State.DirectoryEpoch, PlanningCatalog, ConditionCatalog, Setup.Seeds.Planning);
		if (Prepared != ERuntimeStatus::Ready) { return Prepared; }
	}
	auto& Actions = Candidate.Actions;
	if (State.Actions)
	{
		Actions = RuntimeSupport::TryMakeUnique<FRuntimeActionsState>();
		if (!Actions) { return ERuntimeStatus::AllocationFailure; }
		const auto Prepared = Actions->Prepare(State.Config.Actions, State.OwnerIdentity, State.DirectoryEpoch, ProgramCatalog, ConditionCatalog, Setup.Seeds.Actions);
		if (Prepared != ERuntimeStatus::Ready) { return Prepared; }
	}
	auto& Cognition = Candidate.Cognition;
	auto& Stimulus = Candidate.Stimulus;
	auto& Hearing = Candidate.Hearing;
	auto& Vision = Candidate.Vision;
	ERuntimeStatus Status=ERuntimeStatus::Ready;
	if (State.Stimulus)
	{
		Stimulus=RuntimeSupport::TryMakeUnique<FRuntimeStimulusState>();
		if (!Stimulus) { return ERuntimeStatus::AllocationFailure; }
		Status=Stimulus->Prepare(State.Config.Stimulus,State.OwnerIdentity,State.DirectoryEpoch,State.Config.RateNumerator,State.Config.RateDenominator);
		if (Status!=ERuntimeStatus::Ready) { return Status; }
		Status=Stimulus->SetSeeds(Setup.Seeds.Stimulus); if (Status!=ERuntimeStatus::Ready) { return Status; }
	}
	if (State.Hearing)
	{
		Hearing=RuntimeSupport::TryMakeUnique<FRuntimeHearingState>();
		if (!Hearing) { return ERuntimeStatus::AllocationFailure; }
		Status=Hearing->Prepare(State.Config.Hearing,State.OwnerIdentity,State.DirectoryEpoch,State.Config.RateNumerator,State.Config.RateDenominator);
		if (Status!=ERuntimeStatus::Ready) { return Status; }
		Status=Hearing->SetSeeds(Setup.Seeds.Hearing); if (Status!=ERuntimeStatus::Ready) { return Status; }
	}
	if (State.Vision)
	{
		Vision=RuntimeSupport::TryMakeUnique<FRuntimeVisionState>();
		if (!Vision) { return ERuntimeStatus::AllocationFailure; }
		Status=Vision->Prepare(State.Config.Vision,State.OwnerIdentity,State.DirectoryEpoch,State.Config.RateNumerator,State.Config.RateDenominator,Foliage,Setup.Seeds.Vision);
		if (Status!=ERuntimeStatus::Ready) { return Status; }
		for (std::uint32_t Index=0;Index<Setup.Topology.VisionProviderCount;++Index)
		{
			const auto& Provider=Setup.Topology.VisionProviders[Index]; FProviderDataLease Context;
			const auto Revision=std::span{Provider.ContextRevision}.first(Provider.ContextRevisionBytes);
			const auto Prepared=FProviderData::Prepare(VisionProviderContextSchema,Revision,{},Context);
			if (Prepared!=EProviderStatus::Ready) { return Prepared==EProviderStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay; }
			Status=Vision->AttachReplayProvider(Provider,std::move(Context));
			if (Status!=ERuntimeStatus::Ready) { return Status; }
		}
		Status=Vision->PrepareReplayDispatches(Dispatches); if (Status!=ERuntimeStatus::Ready) { return Status; }
		if (Vision->ReadDynamicReservedBytes()!=LaneBytes) { return ERuntimeStatus::InvalidReplay; }
	}
	if (State.Cognition)
	{
		Cognition = RuntimeSupport::TryMakeUnique<FRuntimeCognitionState>();
		if (!Cognition) { return ERuntimeStatus::AllocationFailure; }
		Status = Cognition->Prepare(State.Config.Attention, State.Config.Beliefs, State.OwnerIdentity, State.DirectoryEpoch,
			State.Config.RateNumerator, State.Config.RateDenominator, NavigationCatalog, Setup.Seeds.Cognition);
		if (Status != ERuntimeStatus::Ready) { return Status; }
	}
	return ERuntimeStatus::Ready;
}
namespace
{
template<class T> bool VisibilityValid(std::span<const T> Values, std::size_t Maximum, std::size_t Revisions, std::uint64_t StopTick) noexcept
{
	if (Values.size() > Maximum) { return false; } std::uint64_t Last = 0; std::uint32_t Prefix = 0;
	for (const auto& V : Values) { if (V.Tick <= Last || V.Tick > StopTick || V.PublishedPrefix <= Prefix || V.PublishedPrefix > Revisions) { return false; } Last = V.Tick; Prefix = V.PublishedPrefix; } return true;
}
bool ProviderValid(const FVisionProviderSetup& P, const FRuntimeVisionConfig& C) noexcept
{
	const auto& D = P.Descriptor;
	const bool Solid = D.Capabilities == static_cast<std::uint64_t>(EVisionProviderCapability::SolidRays) && D.RequestSchema == VisionSolidRequestSchema && D.ResultSchema == VisionSolidResultSchema;
	const bool Media = D.Capabilities == static_cast<std::uint64_t>(EVisionProviderCapability::MediaTransmittance) && D.RequestSchema == VisionMediaRequestSchema && D.ResultSchema == VisionMediaResultSchema && C.MediaSupport != EVisionMediaSupport::Disabled;
	return D.Id && D.Mode == EProviderMode::ExternalAsync && D.Units == EProviderUnits::Metres && D.Peer.Source && D.Peer.Generation && D.Peer.Connection && (Solid || Media) &&
		D.MaxInFlight && D.MaxInFlight <= C.LogicalCreditsPerLink && P.QueueSlots >= C.LogicalCreditsPerLink && P.ContextRevisionBytes && P.ContextRevisionBytes <= MaxProviderRevisionBytes && P.ContextRevisionBytes <= P.ContextRevision.size();
}
}
ERuntimeStatus Validate(const FInstanceState& State, const FRuntimeReplaySetup& Setup, const FRuntimeReplayInputsView& I, std::uint64_t StopTick, std::uint64_t& OutVisionLaneBytes) noexcept
{
	if ((!State.Foliage && (!I.Scenes.empty() || !I.SceneVisibility.empty())) || (!State.BeliefNavigation && (!I.Navigation.empty() || !I.NavigationVisibility.empty())) ||
		(!State.ConditionBundles && (!I.ConditionBundles.empty() || !I.ConditionVisibility.empty())) || (!State.HfsmPrograms && (!I.HfsmPrograms.empty() || !I.HfsmVisibility.empty())) ||
		(!State.PlanningPrograms && (!I.PlanningPrograms.empty() || !I.PlanningVisibility.empty())) || (!State.Vision && (Setup.Topology.VisionProviderCount || !I.VisionDispatches.empty()))) { return ERuntimeStatus::InvalidReplay; }
	if (I.Scenes.size() > State.Config.Foliage.MaxRevisions || I.Navigation.size() > State.Config.BeliefNavigation.MaxRevisions || I.ConditionBundles.size() > State.Config.ConditionBundles.MaxRevisions ||
		I.HfsmPrograms.size() > State.Config.HfsmPrograms.MaxRevisions || I.PlanningPrograms.size() > State.Config.PlanningPrograms.MaxRevisions || I.VisionDispatches.size() > State.Config.Vision.MaxDispatchRecords || Setup.Topology.VisionProviderCount > State.Config.Vision.MaxProviderLinks) { return ERuntimeStatus::InvalidReplay; }
	if (!VisibilityValid(I.SceneVisibility, State.FoliageVisibility.capacity(), I.Scenes.size(), StopTick) || !VisibilityValid(I.NavigationVisibility, State.NavigationVisibility.capacity(), I.Navigation.size(), StopTick) ||
		!VisibilityValid(I.ConditionVisibility, State.ConditionBundleVisibility.capacity(), I.ConditionBundles.size(), StopTick) || !VisibilityValid(I.HfsmVisibility, State.HfsmProgramVisibility.capacity(), I.HfsmPrograms.size(), StopTick) ||
		!VisibilityValid(I.PlanningVisibility, State.PlanningProgramVisibility.capacity(), I.PlanningPrograms.size(), StopTick)) { return ERuntimeStatus::InvalidReplay; }
	for (std::size_t X = 0; X < I.Scenes.size(); ++X)
	{
		const auto& E = I.Scenes[X]; FRuntimeFoliageSceneCapacity C;
		if (!E.Key.Id || !E.Key.Revision) { return ERuntimeStatus::InvalidReplay; }
		const auto Status = SceneStatus(RuntimeFoliageCodecDetail::MeasureCanonicalEnvelope(E.Bytes, State.Config.Foliage.SceneLimits, C)); if (Status != ERuntimeStatus::Ready) { return Status; }
		for (std::size_t P = 0; P < X; ++P) { if (I.Scenes[P].Key == E.Key) { return ERuntimeStatus::InvalidReplay; } }
	}
	for (std::size_t X = 0; X < I.Navigation.size(); ++X)
	{
		const auto& E = I.Navigation[X]; Beliefs::FBeliefNavigationCapacity C;
		if (!E.Key.Id || !E.Key.Revision || Beliefs::FBeliefNavigationSnapshot::MeasureCanonical(E.Bytes, State.Config.BeliefNavigation.SnapshotLimits, C) != Beliefs::EBeliefStatus::Ok) { return ERuntimeStatus::InvalidReplay; }
		for (std::size_t P = 0; P < X; ++P) { if (I.Navigation[P].Key.Revision == E.Key.Revision) { return ERuntimeStatus::InvalidReplay; } }
	}
	std::uint64_t Retained = 0;
	for (std::size_t X = 0; X < I.ConditionBundles.size(); ++X)
	{
		const auto& E = I.ConditionBundles[X]; ConditionVM::FConditionBundleCapacity C;
		if (!E.Key.Id || !E.Key.Revision || ConditionVM::FConditionBundle::MeasureCanonical(E.Bytes, State.Config.ConditionBundles.BundleLimits, C).Status != ConditionVM::EConditionBundleStatus::Ready) { return ERuntimeStatus::InvalidReplay; }
		if (Retained > State.Config.ConditionBundles.MaxRetainedBytes || C.ReservedBytes > State.Config.ConditionBundles.MaxRetainedBytes - Retained) { return ERuntimeStatus::CapacityExceeded; } Retained += C.ReservedBytes;
		for (std::size_t P = 0; P < X; ++P) { if (I.ConditionBundles[P].Key == E.Key) { return ERuntimeStatus::InvalidReplay; } }
	}
	Retained = 0;
	for (std::size_t X = 0; X < I.HfsmPrograms.size(); ++X)
	{
		const auto& E = I.HfsmPrograms[X]; FRuntimeHfsmProgramCapacity C;
		if (!E.Key.Id || !E.Key.Revision || FRuntimeHfsmProgram::MeasureCanonical(E.Bytes, State.Config.HfsmPrograms.ProgramLimits, C).Status != ERuntimeHfsmProgramStatus::Ready) { return ERuntimeStatus::InvalidReplay; }
		if (Retained > State.Config.HfsmPrograms.MaxRetainedBytes || C.ReservedBytes > State.Config.HfsmPrograms.MaxRetainedBytes - Retained) { return ERuntimeStatus::CapacityExceeded; } Retained += C.ReservedBytes;
		for (std::size_t P = 0; P < X; ++P) { if (I.HfsmPrograms[P].Key == E.Key) { return ERuntimeStatus::InvalidReplay; } }
	}
	Retained = 0;
	for (std::size_t X = 0; X < I.PlanningPrograms.size(); ++X)
	{
		const auto& E = I.PlanningPrograms[X]; FRuntimePlanningProgramCapacity C;
		if (!E.Key.Id || !E.Key.Revision || FRuntimePlanningProgram::MeasureCanonical(E.Bytes, State.Config.PlanningPrograms.ProgramLimits, C).Status != EPlanningProgramStatus::Ready) { return ERuntimeStatus::InvalidReplay; }
		if (Retained > State.Config.PlanningPrograms.MaxRetainedBytes || C.ReservedBytes > State.Config.PlanningPrograms.MaxRetainedBytes - Retained) { return ERuntimeStatus::CapacityExceeded; } Retained += C.ReservedBytes;
		for (std::size_t P = 0; P < X; ++P) { if (I.PlanningPrograms[P].Key == E.Key) { return ERuntimeStatus::InvalidReplay; } }
	}
	std::uint64_t LaneBytes = 0;
	if (Setup.Topology.VisionProviderCount > UINT64_MAX - Setup.Seeds.Vision.NextProviderIncarnation) { return ERuntimeStatus::InvalidReplay; }
	for (std::uint32_t X = 0; X < Setup.Topology.VisionProviderCount; ++X)
	{
		const auto& P = Setup.Topology.VisionProviders[X]; if (!ProviderValid(P, State.Config.Vision)) { return ERuntimeStatus::InvalidReplay; }
		for (std::uint32_t Earlier = 0; Earlier < X; ++Earlier) { if (Setup.Topology.VisionProviders[Earlier].Descriptor.Id == P.Descriptor.Id) { return ERuntimeStatus::InvalidReplay; } }
		AITransport::FOwnedMessageLaneConfig L; L.QueueSlots = P.QueueSlots; L.MaxPayloadBytes = State.Config.Vision.ProviderRequestBytes; L.MaxReservedBytes = UINT64_MAX; AITransport::FChannelCapacity C;
		if (AITransport::FOwnedMessageLane::Measure(L, C) != AITransport::ETransportStatus::Success || C.ReservedBytes > UINT64_MAX - LaneBytes) { return ERuntimeStatus::InvalidReplay; } LaneBytes += C.ReservedBytes;
		FProviderCapacity ContextCapacity; if (FProviderData::Measure(VisionProviderContextSchema, std::span{P.ContextRevision}.first(P.ContextRevisionBytes), {}, ContextCapacity) != EProviderStatus::Ready) { return ERuntimeStatus::InvalidReplay; }
	}
	std::uint64_t Bytes = 0, LastTick = 0;
	for (std::size_t X = 0; X < I.VisionDispatches.size(); ++X)
	{
		const auto& E = I.VisionDispatches[X]; bool Provider = false; for (std::uint32_t P = 0; P < Setup.Topology.VisionProviderCount; ++P) { Provider |= Setup.Topology.VisionProviders[P].Descriptor.Id == E.Record.Key.Provider; }
		if (!Provider || E.Record.Outcome > EVisionDispatchOutcome::Closed || !E.Record.Tick || E.Record.Tick < LastTick || E.Record.Tick > StopTick || E.Bytes.size() != E.Record.ByteCount ||
			E.Bytes.size() > State.Config.Vision.ProviderRequestBytes || Bytes > State.Config.Vision.MaxDispatchBytes || E.Bytes.size() > State.Config.Vision.MaxDispatchBytes - Bytes) { return ERuntimeStatus::InvalidReplay; }
		for (std::size_t P = 0; P < X; ++P) { if (I.VisionDispatches[P].Record.Key == E.Record.Key && I.VisionDispatches[P].Record.Outcome == EVisionDispatchOutcome::Published) { return ERuntimeStatus::InvalidReplay; } }
		Bytes += E.Bytes.size(); LastTick = E.Record.Tick;
	}
	const auto Budget = (std::min)(State.Config.MaxReservedBytes, static_cast<std::uint64_t>((std::numeric_limits<std::ptrdiff_t>::max)()));
	if (State.Capacity.ReservedBytes > Budget || LaneBytes > Budget - State.Capacity.ReservedBytes || State.Capacity.VisionBytes > State.Config.Vision.MaxReservedBytes || LaneBytes > State.Config.Vision.MaxReservedBytes - State.Capacity.VisionBytes) { return ERuntimeStatus::CapacityExceeded; }
	OutVisionLaneBytes = LaneBytes; return ERuntimeStatus::Ready;
}
}
