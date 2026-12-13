#include "RuntimeInstanceState.h"
#include "Vision/Vision.h"

#include <algorithm>
#include <limits>

namespace Nexus::AIRuntime
{
namespace
{
struct FPreparedGraph
{
	std::array<const FStageRegistration*, FInstanceState::MaxStages> Sorted{};
	std::array<std::size_t, FInstanceState::MaxStages> Order{};
	FStageRegistration Builtin;
	FStageRegistration SpatialBuiltin;
	FStageRegistration StimulusBuiltin;
	FStageRegistration HearingBuiltin;
	FStageRegistration VisionBuiltin;
	FStageRegistration AttentionBuiltin;
	FStageRegistration BeliefsBuiltin;
	FStageRegistration BlackboardBuiltin;
	FStageRegistration ActionsBuiltin;
	FStageRegistration PlanningBuiltin;
	std::size_t Count = 0;
};

[[nodiscard]] std::size_t Find(std::span<const FStageRegistration* const> Stages, std::uint64_t Id) noexcept
{
	for (std::size_t Index = 0; Index < Stages.size(); ++Index)
	{
		if (Stages[Index]->Definition.Id == Id)
		{
			return Index;
		}
	}
	return Stages.size();
}

std::size_t PerceptionBuiltinEdges(const FRuntimeConfig& Config, std::array<FStageEdge, 9>& Out) noexcept
{
	std::size_t Count = 0;
	if (Config.Hearing.bEnabled) { Out[Count++] = {StimulusStageId, HearingStageId, EStageVisibility::SameTick}; }
	if (Config.Hearing.bEnabled && Config.Attention.bEnabled) { Out[Count++] = {HearingStageId, AttentionStageId, EStageVisibility::SameTick}; }
	if (Config.Attention.bEnabled && Config.Beliefs.bEnabled) { Out[Count++] = {AttentionStageId, BeliefsStageId, EStageVisibility::SameTick}; }
	if (Config.Vision.bEnabled && Config.Beliefs.bEnabled) { Out[Count++] = {VisionStageId, BeliefsStageId, EStageVisibility::SameTick}; }
	if (Config.Vision.bEnabled && Config.Attention.bEnabled && Config.Beliefs.bEnabled) { Out[Count++] = {VisionStageId, AttentionStageId, EStageVisibility::SameTick}; }
	if (Config.Hearing.bEnabled && Config.Beliefs.bEnabled && !Config.Attention.bEnabled && Config.Beliefs.HearingPolicy == EBeliefHearingPolicy::Immediate)
	{
		Out[Count++] = {HearingStageId, BeliefsStageId, EStageVisibility::SameTick};
	}
	if (Config.Blackboard.bEnabled && Config.BlackboardBindings)
	{
		if (Config.BlackboardBindings->HasBeliefsProjection()) { Out[Count++] = {BeliefsStageId, BlackboardStageId, EStageVisibility::SameTick}; }
		if (Config.BlackboardBindings->HasUtilityMappings()) { Out[Count++] = {BlackboardStageId, UtilityStageId, EStageVisibility::SameTick}; }
	}
	if (Config.Actions.bHfsmEnabled && Config.Blackboard.bEnabled) { Out[Count++] = {BlackboardStageId, ActionsStageId, EStageVisibility::SameTick}; }
	if ((Config.Planning.bGoapEnabled || Config.Planning.bHtnEnabled) && Config.Blackboard.bEnabled)
	{ Out[Count++] = {BlackboardStageId, PlanningStageId, EStageVisibility::SameTick}; }
	return Count;
}
[[nodiscard]] ERuntimeStatus Graph(const FRuntimeConfig& Config, std::span<const FStageRegistration> Registrations,
	std::span<const FStageEdge> Edges, FPreparedGraph& Out) noexcept
{
	if (Registrations.size() > FInstanceState::MaxStages) { return ERuntimeStatus::CapacityExceeded; }
	if (Config.Hearing.bEnabled && !Config.Stimulus.bEnabled) { return ERuntimeStatus::InvalidConfiguration; }
	const std::uint32_t Builtins = EnabledBuiltinStageCount(Config);
	std::array<FStageEdge, 9> BuiltinEdges;
	const auto BuiltinEdgeCount = PerceptionBuiltinEdges(Config, BuiltinEdges);
	if (Config.StageBudget > UINT32_MAX - Builtins) { return ERuntimeStatus::CapacityExceeded; }
	const std::size_t Count = Registrations.size() + Builtins;
	Out.Count = Count;
	if (Config.MaxStages == 0 || Config.MaxStages > FInstanceState::MaxStages
		|| Config.MaxStageDependencies > FInstanceState::MaxStages * FInstanceState::MaxStages
		|| Count > Config.MaxStages || Edges.size() + BuiltinEdgeCount > Config.MaxStageDependencies)
	{
		return Config.MaxStages == 0 ? ERuntimeStatus::InvalidConfiguration : ERuntimeStatus::CapacityExceeded;
	}
	for (std::size_t Index = 0; Index < Registrations.size(); ++Index)
	{
		const FStageRegistration& Entry = Registrations[Index];
		if (!Entry.Stage || IsEnabledBuiltinStage(Config, Entry.Definition.Id) || Entry.Definition.Id == 0 || Entry.Definition.PeriodTicks == 0 || Entry.Definition.Cost == 0
			|| Entry.Definition.WorkClass > EStageWorkClass::Background)
		{
			return ERuntimeStatus::InvalidConfiguration;
		}
		for (std::size_t Prior = 0; Prior < Index; ++Prior)
		{
			if (Entry.Stage.get() == Registrations[Prior].Stage.get())
			{
				return ERuntimeStatus::OwnerConflict;
			}
		}
		Out.Sorted[Index] = &Entry;
	}
	if (Config.Utility.bEnabled)
	{
		Out.Builtin.Definition = {UtilityStageId, 0, 1, 1, std::numeric_limits<std::int32_t>::max(), EStageWorkClass::Emergency};
		Out.Sorted[Registrations.size()] = &Out.Builtin;
	}
	if (Config.Spatial.bEnabled)
	{
		Out.SpatialBuiltin.Definition = {SpatialStageId, 0, 1, 1, std::numeric_limits<std::int32_t>::max(), EStageWorkClass::Emergency};
		Out.Sorted[Registrations.size() + (Config.Utility.bEnabled ? 1 : 0)] = &Out.SpatialBuiltin;
	}
	std::size_t NextBuiltin = Registrations.size() + (Config.Utility.bEnabled ? 1 : 0) + (Config.Spatial.bEnabled ? 1 : 0);
	if (Config.Stimulus.bEnabled)
	{
		Out.StimulusBuiltin.Definition = {StimulusStageId, 0, 1, 1, std::numeric_limits<std::int32_t>::max(), EStageWorkClass::Emergency};
		Out.Sorted[NextBuiltin++] = &Out.StimulusBuiltin;
	}
	if (Config.Hearing.bEnabled)
	{
		Out.HearingBuiltin.Definition = {HearingStageId, 0, 1, 1, std::numeric_limits<std::int32_t>::max(), EStageWorkClass::Emergency};
		Out.Sorted[NextBuiltin++] = &Out.HearingBuiltin;
	}
	if (Config.Vision.bEnabled)
	{
		Out.VisionBuiltin.Definition = {VisionStageId, 0, 1, 1, std::numeric_limits<std::int32_t>::max(), EStageWorkClass::Emergency};
		Out.Sorted[NextBuiltin++] = &Out.VisionBuiltin;
	}
	if (Config.Attention.bEnabled)
	{
		Out.AttentionBuiltin.Definition = {AttentionStageId, 0, 1, 1, std::numeric_limits<std::int32_t>::max(), EStageWorkClass::Emergency};
		Out.Sorted[NextBuiltin++] = &Out.AttentionBuiltin;
	}
	if (Config.Beliefs.bEnabled)
	{
		Out.BeliefsBuiltin.Definition = {BeliefsStageId, 0, 1, 1, std::numeric_limits<std::int32_t>::max(), EStageWorkClass::Emergency};
		Out.Sorted[NextBuiltin++] = &Out.BeliefsBuiltin;
	}
	if (Config.Blackboard.bEnabled)
	{
		Out.BlackboardBuiltin.Definition = {BlackboardStageId, 0, 1, 1, std::numeric_limits<std::int32_t>::max(), EStageWorkClass::Emergency};
		Out.Sorted[NextBuiltin++] = &Out.BlackboardBuiltin;
	}
	if (Config.Actions.bHfsmEnabled || Config.Actions.bReservationsEnabled)
	{
		Out.ActionsBuiltin.Definition = {ActionsStageId, 0, 1, 1, std::numeric_limits<std::int32_t>::max(), EStageWorkClass::Emergency};
		Out.Sorted[NextBuiltin++] = &Out.ActionsBuiltin;
	}
	if (Config.Planning.bGoapEnabled || Config.Planning.bHtnEnabled)
	{
		Out.PlanningBuiltin.Definition = {PlanningStageId, 0, 1, 1, std::numeric_limits<std::int32_t>::max(), EStageWorkClass::Emergency};
		Out.Sorted[NextBuiltin] = &Out.PlanningBuiltin;
	}
	std::sort(Out.Sorted.begin(), Out.Sorted.begin() + Count, [](const auto* Left, const auto* Right)
	{
		return Left->Definition.Id < Right->Definition.Id;
	});
	for (std::size_t Index = 1; Index < Count; ++Index)
	{
		if (Out.Sorted[Index - 1]->Definition.Id == Out.Sorted[Index]->Definition.Id)
		{
			return ERuntimeStatus::InvalidConfiguration;
		}
	}
	constexpr std::size_t MatrixBits = FInstanceState::MaxStages * FInstanceState::MaxStages;
	std::array<std::uint64_t, MatrixBits / 64> Seen{};
	std::array<std::uint32_t, FInstanceState::MaxStages> Degrees{};
	const std::span<const FStageRegistration* const> Sorted{Out.Sorted.data(), Count};
	for (std::size_t EdgeIndex = 0; EdgeIndex < Edges.size() + BuiltinEdgeCount; ++EdgeIndex)
	{
		const FStageEdge Edge = EdgeIndex < Edges.size() ? Edges[EdgeIndex]
			: BuiltinEdges[EdgeIndex - Edges.size()];
		const std::size_t Producer = Find(Sorted, Edge.Producer);
		const std::size_t Consumer = Find(Sorted, Edge.Consumer);
		if (Producer == Sorted.size() || Consumer == Sorted.size() || Edge.Visibility > EStageVisibility::PriorTickFeedback)
		{
			return ERuntimeStatus::InvalidConfiguration;
		}
		const std::size_t Bit = Producer * FInstanceState::MaxStages + Consumer;
		const std::uint64_t Mask = std::uint64_t{1} << (Bit % 64);
		if ((Seen[Bit / 64] & Mask) != 0)
		{
			return ERuntimeStatus::InvalidConfiguration;
		}
		Seen[Bit / 64] |= Mask;
		if (Edge.Visibility == EStageVisibility::SameTick)
		{
			++Degrees[Consumer];
		}
	}
	std::array<bool, FInstanceState::MaxStages> Placed{};
	for (std::size_t Position = 0; Position < Sorted.size(); ++Position)
	{
		std::size_t Chosen = Sorted.size();
		for (std::size_t Index = 0; Index < Sorted.size(); ++Index)
		{
			if (!Placed[Index] && Degrees[Index] == 0)
			{
				Chosen = Index;
				break;
			}
		}
		if (Chosen == Sorted.size())
		{
			return ERuntimeStatus::InvalidConfiguration;
		}
		Placed[Chosen] = true;
		Out.Order[Position] = Chosen;
		for (std::size_t EdgeIndex = 0; EdgeIndex < Edges.size() + BuiltinEdgeCount; ++EdgeIndex)
		{
			const FStageEdge Edge = EdgeIndex < Edges.size() ? Edges[EdgeIndex]
				: BuiltinEdges[EdgeIndex - Edges.size()];
			if (Edge.Producer == Sorted[Chosen]->Definition.Id && Edge.Visibility == EStageVisibility::SameTick)
			{
				--Degrees[Find(Sorted, Edge.Consumer)];
			}
		}
	}
	return ERuntimeStatus::Ready;
}

void SchedulerView(const FPreparedGraph& Graph, std::size_t Count,
	std::span<Scheduler::FSchedulerOptionalPolicy> Policies, std::span<Scheduler::FSchedulerSliceView> Slices) noexcept
{
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		Policies[Index] = {true, Graph.Sorted[Index]->Definition.PeriodTicks};
		Slices[Index] = {static_cast<std::uint32_t>(Index + 1), Policies[Index].PeriodTicks, Graph.Sorted[Index] == &Graph.Builtin || Graph.Sorted[Index] == &Graph.SpatialBuiltin
			|| Graph.Sorted[Index] == &Graph.StimulusBuiltin || Graph.Sorted[Index] == &Graph.HearingBuiltin
			|| Graph.Sorted[Index] == &Graph.VisionBuiltin || Graph.Sorted[Index] == &Graph.AttentionBuiltin
			|| Graph.Sorted[Index] == &Graph.BeliefsBuiltin || Graph.Sorted[Index] == &Graph.BlackboardBuiltin || Graph.Sorted[Index] == &Graph.ActionsBuiltin || Graph.Sorted[Index] == &Graph.PlanningBuiltin, Policies.subspan(Index, 1)};
	}
}

[[nodiscard]] ERuntimeStatus SchedulerStatus(Scheduler::ESchedulerStatus Status) noexcept
{
	if (Status == Scheduler::ESchedulerStatus::Success)
	{
		return ERuntimeStatus::Ready;
	}
	if (Status == Scheduler::ESchedulerStatus::AllocationFailure)
	{
		return ERuntimeStatus::AllocationFailure;
	}
	return Status == Scheduler::ESchedulerStatus::CapacityExceeded ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidConfiguration;
}
}

ERuntimeStatus FInstanceState::Measure(const FRuntimeConfig& Config, FRuntimeCapacity& Out,
	std::span<const FStageRegistration> Registrations, std::span<const FStageEdge> Dependencies) noexcept
{
	if (FRuntimeClock::ValidateConfiguration(Config.RateNumerator, Config.RateDenominator, Config.MaxCatchUpSteps) != ERuntimeStatus::Ready)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	FPreparedGraph Prepared;
	const ERuntimeStatus Valid = Graph(Config, Registrations, Dependencies, Prepared);
	if (Valid != ERuntimeStatus::Ready)
	{
		return Valid;
	}
	if ((Config.Stimulus.bEnabled && Config.MaxStageOutputBytes < Config.Stimulus.MaxFrameBytes)
		|| (Config.Hearing.bEnabled && (Config.MaxStageOutputBytes < Config.Hearing.MaxFrameBytes
			|| Config.Stimulus.MaxOutputEvents > Config.Hearing.MaxInputEvents
			|| Config.Stimulus.MaxFrameAmbientControls > Config.Hearing.MaxInputAmbientControls
			|| Config.Hearing.MaxSampleAgeTicks < Config.Stimulus.MaxInputAgeTicks
			|| Config.Hearing.MaxSources < Config.Stimulus.MaxSources))) { return ERuntimeStatus::InvalidConfiguration; }
	if (Config.Vision.bEnabled && (Config.MaxStageOutputBytes < Config.Vision.MaxPublicationBytes
		|| Config.Admission.MaxSnapshotBytes < Config.Vision.MaxFrameInputBytes
		|| Config.Admission.MaxSnapshotBytes < Config.Vision.ProviderResultBytes)) { return ERuntimeStatus::InvalidConfiguration; }
	if ((Config.Attention.bEnabled && Config.MaxStageOutputBytes < Config.Attention.MaxPublicationBytes)
		|| (Config.Beliefs.bEnabled && Config.MaxStageOutputBytes < Config.Beliefs.MaxPublicationBytes)) { return ERuntimeStatus::InvalidConfiguration; }
	if (Config.Beliefs.bEnabled && Config.Hearing.bEnabled && Config.Beliefs.HearingPolicy == EBeliefHearingPolicy::ThroughAttention && !Config.Attention.bEnabled) { return ERuntimeStatus::InvalidConfiguration; }
	if (Config.Attention.bEnabled && Config.Beliefs.bEnabled && Config.Beliefs.HearingPolicy == EBeliefHearingPolicy::Immediate) { return ERuntimeStatus::InvalidConfiguration; }
	const bool HearingConsumer = Config.Attention.bEnabled || (Config.Beliefs.bEnabled && Config.Beliefs.HearingPolicy == EBeliefHearingPolicy::Immediate);
	if (Config.Hearing.bEnabled && HearingConsumer && (Config.Attention.MaxInputBytes < Config.Hearing.MaxFrameBytes
		|| Config.Hearing.ArrivalsPerTick > Config.Attention.HearingInputReceptions || Config.Hearing.MaxSources > Config.Attention.HearingInputSources
		|| (Config.Hearing.MaxSources != 0 && Config.Hearing.MaxInputEvents > Config.Attention.HearingInputGroups / Config.Hearing.MaxSources))) { return ERuntimeStatus::InvalidConfiguration; }
	if (Config.Beliefs.bEnabled && Config.Vision.bEnabled)
	{
		Vision::FVisionPreparation Producer;
		if (Vision::FVision::MeasurePreparation(Config.Vision.Profile, Producer) != Vision::EVisionStatus::Ok
			|| Config.Beliefs.MaxInputBytes < Config.Vision.MaxPublicationBytes || Producer.MaxObservations > Config.Beliefs.VisionInputObservations
			|| Producer.MaxTransitions > Config.Beliefs.VisionInputTransitions) { return ERuntimeStatus::InvalidConfiguration; }
	}
	if (Config.Blackboard.bEnabled)
	{
		if (!Config.ConditionBundles.bEnabled || !Config.MaxAgents || Config.MaxStageOutputBytes < Config.Blackboard.MaxOutputBytes) { return ERuntimeStatus::InvalidConfiguration; }
		if (Config.BlackboardBindings)
		{
			if ((Config.BlackboardBindings->HasBeliefsProjection() && !Config.Beliefs.bEnabled)
				|| (Config.BlackboardBindings->HasUtilityMappings() && !Config.Utility.bEnabled)) { return ERuntimeStatus::InvalidConfiguration; }
			std::uint64_t TotalProjectionWrites = 0;
			for (const auto& Template : Config.BlackboardBindings->GetTemplates())
			{
				if (Template.Kind != ERuntimeBlackboardBindingKind::BeliefsProjection) { continue; }
				TotalProjectionWrites += Template.Rows.size(); std::uint64_t SourceProjectionWrites = 0;
				for (const auto& Other : Config.BlackboardBindings->GetTemplates())
				{
					if (Other.Kind == ERuntimeBlackboardBindingKind::BeliefsProjection && Other.Source == Template.Source) { SourceProjectionWrites += Other.Rows.size(); }
				}
				if (SourceProjectionWrites > Config.Blackboard.WritesPerSource) { return ERuntimeStatus::InvalidConfiguration; }
			}
			if (TotalProjectionWrites > Config.Blackboard.WritesPerTick) { return ERuntimeStatus::InvalidConfiguration; }
		}
	}
	if ((Config.Actions.bHfsmEnabled || Config.Actions.bReservationsEnabled)
		&& (!Config.MaxAgents || Config.MaxStageOutputBytes < Config.Actions.MaxOutputBytes
			|| (Config.Actions.bHfsmEnabled && !Config.HfsmPrograms.bEnabled))) { return ERuntimeStatus::InvalidConfiguration; }
	constexpr std::uint64_t MaxBytes = std::numeric_limits<std::ptrdiff_t>::max();
	if (Config.MaxAgents > std::numeric_limits<std::uint32_t>::max())
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	const std::uint64_t Budget = (std::min)(Config.MaxReservedBytes, MaxBytes);
	FRuntimeCapacity Candidate;
	Candidate.StateBytes = sizeof(FInstanceState);
	std::uint64_t Total = Candidate.StateBytes;
	if (Total > Budget)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	auto Add = [&Total, Budget](std::uint64_t Count, std::uint64_t Size, std::uint64_t& Category)
	{
		if (Size != 0 && Count > (Budget - Total) / Size)
		{
			return false;
		}
		const std::uint64_t Bytes = Count * Size;
		Category += Bytes;
		Total += Bytes;
		return true;
	};
	if (!Add(Config.MaxAgents, sizeof(FInstanceAgentSlot), Candidate.AgentBytes)
		|| !Add(Config.MaxStages, sizeof(FInstanceStageSlot) + sizeof(Scheduler::FSchedulerRequest)
			+ sizeof(Scheduler::FSchedulerDecision) + sizeof(Scheduler::FSchedulerSliceSummary)
			+ sizeof(Scheduler::FSchedulerSliceBudget), Candidate.StageBytes)
		|| !Add(Config.MaxStageDependencies, sizeof(FStageEdge), Candidate.EdgeBytes)
		|| !Add(Config.MaxStageOutputBytes, 2 * Config.MaxStages, Candidate.PublicationBytes))
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	for (const FStageRegistration& Registration : Registrations)
	{
		const std::uint64_t Bytes = Registration.Stage->RetainedBytes();
		if (Bytes < sizeof(IRuntimeStage))
		{
			return ERuntimeStatus::InvalidConfiguration;
		}
		if (!Add(1, Bytes, Candidate.RetainedStageBytes))
		{
			return ERuntimeStatus::CapacityExceeded;
		}
	}
	std::array<Scheduler::FSchedulerOptionalPolicy, MaxStages> Policies;
	std::array<Scheduler::FSchedulerSliceView, MaxStages> Slices;
	if (Config.Utility.bEnabled && !Add(1, RuntimeSupport::SharedAllocationSize<FUtilityAdapterStage>(), Candidate.RetainedStageBytes))
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	const ERuntimeStatus UtilityReady = FRuntimeUtilityState::Measure(Config, Budget - Total, Candidate.UtilityBytes);
	if (UtilityReady != ERuntimeStatus::Ready) { return UtilityReady; }
	Total += Candidate.UtilityBytes;
	if (Config.Spatial.bEnabled && !Add(1, RuntimeSupport::SharedAllocationSize<FSpatialAdapterStage>(), Candidate.RetainedStageBytes)) { return ERuntimeStatus::CapacityExceeded; }
	const auto SpatialReady = FRuntimeSpatialState::Measure(Config, Budget - Total, Candidate.SpatialBytes);
	if (SpatialReady != ERuntimeStatus::Ready) { return SpatialReady; }
	Total += Candidate.SpatialBytes;
	if (Config.Stimulus.bEnabled)
	{
		if (!Add(1, RuntimeSupport::SharedAllocationSize<FStimulusAdapterStage>(), Candidate.RetainedStageBytes)) { return ERuntimeStatus::CapacityExceeded; }
		const auto Ready = FRuntimeStimulusState::Measure(Config.Stimulus, Candidate.StimulusBytes);
		if (Ready != ERuntimeStatus::Ready) { return Ready; }
		if (Candidate.StimulusBytes > Budget - Total) { return ERuntimeStatus::CapacityExceeded; }
		Total += Candidate.StimulusBytes;
	}
	if (Config.Hearing.bEnabled)
	{
		if (!Add(1, RuntimeSupport::SharedAllocationSize<FHearingAdapterStage>(), Candidate.RetainedStageBytes)) { return ERuntimeStatus::CapacityExceeded; }
		const auto Ready = FRuntimeHearingState::Measure(Config.Hearing, Candidate.HearingBytes);
		if (Ready != ERuntimeStatus::Ready) { return Ready; }
		if (Candidate.HearingBytes > Budget - Total) { return ERuntimeStatus::CapacityExceeded; }
		Total += Candidate.HearingBytes;
	}
	if (Config.Foliage.bEnabled)
	{
		FRuntimeFoliageCatalogCapacity Catalog;
		const auto Ready = FRuntimeFoliageCatalogState::Measure(Config.Foliage, Catalog);
		if (Ready != EFoliageSceneStatus::Ready) { return Ready == EFoliageSceneStatus::Capacity || Ready == EFoliageSceneStatus::ByteCapacity ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidConfiguration; }
		if (!Add(1, Catalog.ReservedBytes, Candidate.FoliageBytes)
			|| !Add(static_cast<std::uint64_t>(Config.Foliage.MaxRevisions) + 1, sizeof(FFoliageSceneVisibility), Candidate.FoliageBytes)) { return ERuntimeStatus::CapacityExceeded; }
	}
	if (Config.Vision.bEnabled)
	{
		if (!Add(1, RuntimeSupport::SharedAllocationSize<FVisionAdapterStage>(), Candidate.RetainedStageBytes)) { return ERuntimeStatus::CapacityExceeded; }
		const auto Ready = FRuntimeVisionState::Measure(Config.Vision, Config.Foliage.bEnabled ? Config.Foliage.MaxRevisions : 0, Candidate.VisionBytes);
		if (Ready != ERuntimeStatus::Ready) { return Ready; }
		if (Candidate.VisionBytes > Budget - Total) { return ERuntimeStatus::CapacityExceeded; }
		Total += Candidate.VisionBytes;
	}
	if (Config.BeliefNavigation.bEnabled)
	{
		FRuntimeBeliefNavigationCatalogCapacity Catalog;
		const auto Ready = FRuntimeBeliefNavigationCatalogState::Measure(Config.BeliefNavigation, Catalog);
		if (Ready != EBeliefNavigationPublicationStatus::Ready) { return Ready == EBeliefNavigationPublicationStatus::ByteCapacity ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidConfiguration; }
		if (!Add(1, Catalog.ReservedBytes, Candidate.BeliefNavigationBytes)
			|| !Add(static_cast<std::uint64_t>(Config.BeliefNavigation.MaxRevisions) + 1, sizeof(FBeliefNavigationVisibility), Candidate.BeliefNavigationBytes)) { return ERuntimeStatus::CapacityExceeded; }
	}
	if (Config.Attention.bEnabled || Config.Beliefs.bEnabled)
	{
		if (Config.Attention.bEnabled && !Add(1, RuntimeSupport::SharedAllocationSize<FAttentionAdapterStage>(), Candidate.RetainedStageBytes)) { return ERuntimeStatus::CapacityExceeded; }
		if (Config.Beliefs.bEnabled && !Add(1, RuntimeSupport::SharedAllocationSize<FBeliefsAdapterStage>(), Candidate.RetainedStageBytes)) { return ERuntimeStatus::CapacityExceeded; }
	}
	const auto CognitionReady = FRuntimeCognitionState::Measure(Config.Attention, Config.Beliefs, Candidate.CognitionBytes);
	if (CognitionReady != ERuntimeStatus::Ready) { return CognitionReady; }
	if (Candidate.CognitionBytes > Budget - Total) { return ERuntimeStatus::CapacityExceeded; }
	Total += Candidate.CognitionBytes;
	if (Config.ConditionBundles.bEnabled)
	{
		FRuntimeConditionBundleCatalogCapacity Catalog;
		const auto Ready = FRuntimeConditionBundleCatalogState::Measure(Config.ConditionBundles, Catalog);
		if (Ready != EConditionBundlePublicationStatus::Ready) { return Ready == EConditionBundlePublicationStatus::ByteCapacity ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidConfiguration; }
		if (!Add(1, Catalog.ReservedBytes, Candidate.ConditionBundleBytes)
			|| !Add(static_cast<std::uint64_t>(Config.ConditionBundles.MaxRevisions) + 1, sizeof(FConditionBundleVisibility), Candidate.ConditionBundleBytes)) { return ERuntimeStatus::CapacityExceeded; }
	}
	if (Config.BlackboardBindings && !Add(1, Config.BlackboardBindings->GetRetainedBytes(), Candidate.BlackboardBindingBytes)) { return ERuntimeStatus::CapacityExceeded; }
	if (Config.Blackboard.bEnabled)
	{
		if (!Add(1, RuntimeSupport::SharedAllocationSize<FBlackboardAdapterStage>(), Candidate.RetainedStageBytes)) { return ERuntimeStatus::CapacityExceeded; }
		std::size_t BlackboardBytes = 0; const auto Ready = FRuntimeBlackboardState::Measure(Config.Blackboard, BlackboardBytes);
		if (Ready != ERuntimeStatus::Ready) { return Ready; }
		if (!Add(1, BlackboardBytes, Candidate.BlackboardBytes)) { return ERuntimeStatus::CapacityExceeded; }
		std::uint64_t ProjectionBytes = 0; const auto ProjectionReady = FRuntimeBlackboardProjectionState::Measure(Config, ProjectionBytes);
		if (ProjectionReady != ERuntimeStatus::Ready) { return ProjectionReady; }
		if (!Add(1, ProjectionBytes, Candidate.BlackboardBytes)) { return ERuntimeStatus::CapacityExceeded; }
	}
	if (Config.HfsmPrograms.bEnabled)
	{
		FRuntimeHfsmProgramCatalogCapacity Catalog;
		const auto Ready = FRuntimeHfsmProgramCatalogState::Measure(Config.HfsmPrograms, Catalog);
		if (Ready != EHfsmProgramPublicationStatus::Ready) { return Ready == EHfsmProgramPublicationStatus::ByteCapacity ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidConfiguration; }
		if (!Add(1, Catalog.ReservedBytes, Candidate.HfsmProgramBytes)
			|| !Add(static_cast<std::uint64_t>(Config.HfsmPrograms.MaxRevisions) + 1, sizeof(FHfsmProgramVisibility), Candidate.HfsmProgramBytes)) { return ERuntimeStatus::CapacityExceeded; }
	}
	if (Config.Actions.Resources && !Add(1, Config.Actions.Resources->GetRetainedBytes(), Candidate.ReservationResourceBytes)) { return ERuntimeStatus::CapacityExceeded; }
	if (Config.Actions.bHfsmEnabled || Config.Actions.bReservationsEnabled)
	{
		std::size_t ActionsBytes = 0; const auto Ready = FRuntimeActionsState::Measure(Config.Actions, ActionsBytes);
		if (Ready != ERuntimeStatus::Ready) { return Ready; }
		if (!Add(1, ActionsBytes, Candidate.ActionsBytes)
			|| !Add(1, RuntimeSupport::SharedAllocationSize<FActionsAdapterStage>(), Candidate.RetainedStageBytes)) { return ERuntimeStatus::CapacityExceeded; }
	}
	if ((Config.Planning.bGoapEnabled || Config.Planning.bHtnEnabled)
		&& (!Config.MaxAgents || !Config.PlanningPrograms.bEnabled || Config.MaxStageOutputBytes < Config.Planning.MaxOutputBytes))
	{ return ERuntimeStatus::InvalidConfiguration; }
	if (Config.PlanningPrograms.bEnabled)
	{
		FRuntimePlanningProgramCatalogCapacity Catalog;
		const auto Ready = FRuntimePlanningProgramCatalogState::Measure(Config.PlanningPrograms, Catalog);
		if (Ready != EPlanningProgramPublicationStatus::Ready)
		{ return Ready == EPlanningProgramPublicationStatus::ByteCapacity ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidConfiguration; }
		if (!Add(1, Catalog.ReservedBytes, Candidate.PlanningProgramBytes)
			|| !Add(static_cast<std::uint64_t>(Config.PlanningPrograms.MaxRevisions) + 1, sizeof(FPlanningProgramVisibility), Candidate.PlanningProgramBytes))
		{ return ERuntimeStatus::CapacityExceeded; }
	}
	if (Config.Planning.bGoapEnabled || Config.Planning.bHtnEnabled)
	{
		std::size_t Bytes = 0;
		const auto Ready = FRuntimePlanningState::Measure(Config.Planning, Bytes);
		if (Ready != ERuntimeStatus::Ready) { return Ready; }
		if (!Add(1, Bytes, Candidate.PlanningBytes)
			|| !Add(1, RuntimeSupport::SharedAllocationSize<FPlanningAdapterStage>(), Candidate.RetainedStageBytes))
		{ return ERuntimeStatus::CapacityExceeded; }
	}
	SchedulerView(Prepared, Prepared.Count, Policies, Slices);
	const Scheduler::FSchedulerConfigView View{.Slices = std::span{Slices}.first(Prepared.Count),
		.MaxRequests = static_cast<std::uint32_t>(Config.MaxStages), .Backend = Scheduler::ESchedulerBackend::ScalarFast,
		.MaxReservedBytes = static_cast<std::size_t>(Budget - Total)};
	Scheduler::FSchedulerPreparation SchedulerCapacity;
	const ERuntimeStatus Measured = SchedulerStatus(Scheduler::FScheduler::MeasureView(View, SchedulerCapacity));
	if (Measured != ERuntimeStatus::Ready)
	{
		return Measured;
	}
	Candidate.SchedulerBytes = SchedulerCapacity.ReservedBytes;
	Total += Candidate.SchedulerBytes;
	const ERuntimeStatus AdmissionReady = FRuntimeAdmissionState::Measure(Config.Admission, Budget - Total, Candidate.AdmissionBytes);
	if (AdmissionReady != ERuntimeStatus::Ready)
	{
		return AdmissionReady;
	}
	Candidate.ReservedBytes = Total + Candidate.AdmissionBytes;
	Out = Candidate;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FInstanceState::PrepareStages(std::span<const FStageRegistration> Registrations,
	std::span<const FStageEdge> Dependencies) noexcept
{
	FPreparedGraph Prepared;
	const ERuntimeStatus Valid = Graph(Config, Registrations, Dependencies, Prepared);
	if (Valid != ERuntimeStatus::Ready)
	{
		return Valid;
	}
	const std::size_t Count = static_cast<std::size_t>(Config.MaxStages);
	if (!Stages.TryResize(Count) || !Requests.TryResize(Count) || !Decisions.TryResize(Count)
		|| !Summaries.TryResize(Count) || !Budgets.TryResize(Count)
		|| (Config.MaxStageDependencies != 0 && !Edges.TryReserve(static_cast<std::size_t>(Config.MaxStageDependencies)))
		|| (Capacity.PublicationBytes != 0 && !Publications.TryResize(static_cast<std::size_t>(Capacity.PublicationBytes))))
	{
		return ERuntimeStatus::AllocationFailure;
	}
	RuntimeSupport::TShared<IRuntimeStage> Adapter;
	if (Config.Utility.bEnabled)
	{
		Adapter = RuntimeSupport::TryMakeShared<FUtilityAdapterStage>();
		if (!Adapter) { return ERuntimeStatus::AllocationFailure; }
		Utility = RuntimeSupport::TryMakeUnique<FRuntimeUtilityState>();
		if (!Utility) { return ERuntimeStatus::AllocationFailure; }
		const ERuntimeStatus UtilityReady = Utility->Prepare(Config, Capacity.UtilityBytes);
		if (UtilityReady != ERuntimeStatus::Ready) { return UtilityReady; }
	}
	RuntimeSupport::TShared<IRuntimeStage> SpatialAdapter;
	if (Config.Spatial.bEnabled)
	{
		SpatialAdapter = RuntimeSupport::TryMakeShared<FSpatialAdapterStage>();
		Spatial = RuntimeSupport::TryMakeUnique<FRuntimeSpatialState>();
		if (!SpatialAdapter || !Spatial) { return ERuntimeStatus::AllocationFailure; }
		const auto Ready = Spatial->Prepare(Config, NextSpatialProviderIncarnation);
		if (Ready != ERuntimeStatus::Ready) { return Ready; }
		Spatial->NextPin = NextSpatialPinOrdinal;
		if (Spatial->Queries) { Spatial->Queries->NextIncarnation = NextSpatialQueryIncarnation; }
	}
	RuntimeSupport::TShared<IRuntimeStage> StimulusAdapter, HearingAdapter;
	if (Config.Stimulus.bEnabled)
	{
		Stimulus = RuntimeSupport::TryMakeUnique<FRuntimeStimulusState>();
		StimulusAdapter = RuntimeSupport::TryMakeShared<FStimulusAdapterStage>();
		if (!Stimulus || !StimulusAdapter) { return ERuntimeStatus::AllocationFailure; }
		const auto Ready = Stimulus->Prepare(Config.Stimulus, OwnerIdentity, DirectoryEpoch, Config.RateNumerator, Config.RateDenominator);
		if (Ready != ERuntimeStatus::Ready) { return Ready; }
		const auto Seeded = Stimulus->SetSeeds(StimulusSeeds);
		if (Seeded != ERuntimeStatus::Ready) { return Seeded; }
	}
	if (Config.Hearing.bEnabled)
	{
		Hearing = RuntimeSupport::TryMakeUnique<FRuntimeHearingState>();
		HearingAdapter = RuntimeSupport::TryMakeShared<FHearingAdapterStage>();
		if (!Hearing || !HearingAdapter) { return ERuntimeStatus::AllocationFailure; }
		const auto Ready = Hearing->Prepare(Config.Hearing, OwnerIdentity, DirectoryEpoch, Config.RateNumerator, Config.RateDenominator);
		if (Ready != ERuntimeStatus::Ready) { return Ready; }
		const auto Seeded = Hearing->SetSeeds(HearingSeeds);
		if (Seeded != ERuntimeStatus::Ready) { return Seeded; }
	}
	if (Config.Foliage.bEnabled)
	{
		const auto Ready = FRuntimeFoliageCatalogState::Prepare(Config.Foliage, Foliage);
		if (Ready != EFoliageSceneStatus::Ready) { return Ready == EFoliageSceneStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidConfiguration; }
		if (!FoliageVisibility.TryReserve(static_cast<std::size_t>(Config.Foliage.MaxRevisions) + 1)) { return ERuntimeStatus::AllocationFailure; }
	}
	RuntimeSupport::TShared<IRuntimeStage> VisionAdapter;
	if (Config.Vision.bEnabled)
	{
		Vision = RuntimeSupport::TryMakeUnique<FRuntimeVisionState>();
		VisionAdapter = RuntimeSupport::TryMakeShared<FVisionAdapterStage>();
		if (!Vision || !VisionAdapter) { return ERuntimeStatus::AllocationFailure; }
		const auto Ready = Vision->Prepare(Config.Vision, OwnerIdentity, DirectoryEpoch, Config.RateNumerator, Config.RateDenominator, Foliage, VisionSeeds);
		if (Ready != ERuntimeStatus::Ready) { return Ready; }
	}
	if (Config.BeliefNavigation.bEnabled)
	{
		const auto Ready = FRuntimeBeliefNavigationCatalogState::Prepare(Config.BeliefNavigation, BeliefNavigation);
		if (Ready != EBeliefNavigationPublicationStatus::Ready) { return Ready == EBeliefNavigationPublicationStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidConfiguration; }
		if (!NavigationVisibility.TryReserve(static_cast<std::size_t>(Config.BeliefNavigation.MaxRevisions) + 1)) { return ERuntimeStatus::AllocationFailure; }
	}
	RuntimeSupport::TShared<IRuntimeStage> AttentionAdapter, BeliefsAdapter;
	if (Config.Attention.bEnabled || Config.Beliefs.bEnabled)
	{
		Cognition = RuntimeSupport::TryMakeUnique<FRuntimeCognitionState>();
		if (Config.Attention.bEnabled) { AttentionAdapter = RuntimeSupport::TryMakeShared<FAttentionAdapterStage>(); }
		if (Config.Beliefs.bEnabled) { BeliefsAdapter = RuntimeSupport::TryMakeShared<FBeliefsAdapterStage>(); }
		if (!Cognition || (Config.Attention.bEnabled && !AttentionAdapter) || (Config.Beliefs.bEnabled && !BeliefsAdapter)) { return ERuntimeStatus::AllocationFailure; }
		const auto Ready = Cognition->Prepare(Config.Attention, Config.Beliefs, OwnerIdentity, DirectoryEpoch, Config.RateNumerator, Config.RateDenominator, BeliefNavigation, CognitionSeeds);
		if (Ready != ERuntimeStatus::Ready) { return Ready; }
	}
	if (Config.ConditionBundles.bEnabled)
	{
		const auto Ready = FRuntimeConditionBundleCatalogState::Prepare(Config.ConditionBundles, ConditionBundles);
		if (Ready != EConditionBundlePublicationStatus::Ready) { return Ready == EConditionBundlePublicationStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidConfiguration; }
		if (!ConditionBundleVisibility.TryReserve(static_cast<std::size_t>(Config.ConditionBundles.MaxRevisions) + 1)) { return ERuntimeStatus::AllocationFailure; }
	}
	RuntimeSupport::TShared<IRuntimeStage> BlackboardAdapter;
	if (Config.Blackboard.bEnabled)
	{
		Blackboard = RuntimeSupport::TryMakeUnique<FRuntimeBlackboardState>();
		BlackboardAdapter = RuntimeSupport::TryMakeShared<FBlackboardAdapterStage>();
		if (!Blackboard || !BlackboardAdapter) { return ERuntimeStatus::AllocationFailure; }
		const auto Ready = Blackboard->Prepare(Config.Blackboard, OwnerIdentity, DirectoryEpoch, ConditionBundles, Config.BlackboardBindings, BlackboardSeeds);
		if (Ready != ERuntimeStatus::Ready) { return Ready; }
		const auto ProjectionReady = BlackboardProjection.Prepare(Config);
		if (ProjectionReady != ERuntimeStatus::Ready) { return ProjectionReady; }
	}
	if (Config.HfsmPrograms.bEnabled)
	{
		const auto Ready = FRuntimeHfsmProgramCatalogState::Prepare(Config.HfsmPrograms, Config.Blackboard.bEnabled, Config.ConditionBundles.bEnabled, HfsmPrograms);
		if (Ready != EHfsmProgramPublicationStatus::Ready) { return Ready == EHfsmProgramPublicationStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidConfiguration; }
		if (!HfsmProgramVisibility.TryReserve(static_cast<std::size_t>(Config.HfsmPrograms.MaxRevisions) + 1)) { return ERuntimeStatus::AllocationFailure; }
	}
	RuntimeSupport::TShared<IRuntimeStage> ActionsAdapter;
	if (Config.Actions.bHfsmEnabled || Config.Actions.bReservationsEnabled)
	{
		Actions = RuntimeSupport::TryMakeUnique<FRuntimeActionsState>();
		ActionsAdapter = RuntimeSupport::TryMakeShared<FActionsAdapterStage>();
		if (!Actions || !ActionsAdapter) { return ERuntimeStatus::AllocationFailure; }
		const auto Ready = Actions->Prepare(Config.Actions, OwnerIdentity, DirectoryEpoch, HfsmPrograms, ConditionBundles, ActionsSeeds);
		if (Ready != ERuntimeStatus::Ready) { return Ready; }
	}
	if (Config.PlanningPrograms.bEnabled)
	{
		const auto Ready = FRuntimePlanningProgramCatalogState::Prepare(Config.PlanningPrograms, Config.Blackboard.bEnabled, Config.ConditionBundles.bEnabled, PlanningPrograms);
		if (Ready != EPlanningProgramPublicationStatus::Ready)
		{ return Ready == EPlanningProgramPublicationStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidConfiguration; }
		if (!PlanningProgramVisibility.TryReserve(static_cast<std::size_t>(Config.PlanningPrograms.MaxRevisions) + 1)) { return ERuntimeStatus::AllocationFailure; }
	}
	RuntimeSupport::TShared<IRuntimeStage> PlanningAdapter;
	if (Config.Planning.bGoapEnabled || Config.Planning.bHtnEnabled)
	{
		Planning = RuntimeSupport::TryMakeUnique<FRuntimePlanningState>();
		PlanningAdapter = RuntimeSupport::TryMakeShared<FPlanningAdapterStage>();
		if (!Planning || !PlanningAdapter) { return ERuntimeStatus::AllocationFailure; }
		const auto Ready = Planning->Prepare(Config.Planning, OwnerIdentity, DirectoryEpoch, PlanningPrograms, ConditionBundles, PlanningSeeds);
		if (Ready != ERuntimeStatus::Ready) { return Ready; }
	}
	StageCount = Prepared.Count;
	for (std::size_t Index = 0; Index < StageCount; ++Index)
	{
		Stages[Index].Definition = Prepared.Sorted[Index]->Definition;
		Stages[Index].Stage = Prepared.Sorted[Index] == &Prepared.Builtin ? Adapter
			: Prepared.Sorted[Index] == &Prepared.SpatialBuiltin ? SpatialAdapter
			: Prepared.Sorted[Index] == &Prepared.StimulusBuiltin ? StimulusAdapter
			: Prepared.Sorted[Index] == &Prepared.HearingBuiltin ? HearingAdapter
			: Prepared.Sorted[Index] == &Prepared.VisionBuiltin ? VisionAdapter
			: Prepared.Sorted[Index] == &Prepared.AttentionBuiltin ? AttentionAdapter
			: Prepared.Sorted[Index] == &Prepared.BeliefsBuiltin ? BeliefsAdapter
			: Prepared.Sorted[Index] == &Prepared.BlackboardBuiltin ? BlackboardAdapter
			: Prepared.Sorted[Index] == &Prepared.ActionsBuiltin ? ActionsAdapter
			: Prepared.Sorted[Index] == &Prepared.PlanningBuiltin ? PlanningAdapter : Prepared.Sorted[Index]->Stage;
		Stages[Index].Observation.Id = Stages[Index].Definition.Id;
		Order[Index] = Prepared.Order[Index];
	}
	if (!Dependencies.empty())
	{
		Edges.resize(Dependencies.size());
		std::copy(Dependencies.begin(), Dependencies.end(), Edges.begin());
	}
	std::array<FStageEdge, 9> BuiltinEdges;
	const auto BuiltinEdgeCount = PerceptionBuiltinEdges(Config, BuiltinEdges);
	Edges.resize(Dependencies.size() + BuiltinEdgeCount);
	std::copy_n(BuiltinEdges.begin(), BuiltinEdgeCount, Edges.begin() + Dependencies.size());
	std::array<Scheduler::FSchedulerOptionalPolicy, MaxStages> Policies;
	std::array<Scheduler::FSchedulerSliceView, MaxStages> Slices;
	SchedulerView(Prepared, StageCount, Policies, Slices);
	const Scheduler::FSchedulerConfigView View{.Slices = std::span{Slices}.first(StageCount),
		.MaxRequests = static_cast<std::uint32_t>(Config.MaxStages), .Backend = Scheduler::ESchedulerBackend::ScalarFast,
		.MaxReservedBytes = static_cast<std::size_t>(Capacity.SchedulerBytes)};
	return SchedulerStatus(Planner.InitializeView(View));
}

FInstanceState::~FInstanceState() noexcept
{
	static_cast<void>(StopInstance(Clock.Observe().Tick));
	for (std::size_t Index = 0; Index < StageCount; ++Index)
	{
		if (Stages[Index].bOwnsClaim)
		{
			std::uint64_t Expected = OwnerIdentity;
			Stages[Index].Stage->OwnerIdentity.compare_exchange_strong(Expected, 0, std::memory_order_release);
		}
	}
}

ERuntimeStatus FInstanceState::ClaimStages(std::uint64_t Identity, FInstanceState* Previous) noexcept
{
	OwnerIdentity = Identity;
	for (std::size_t Index = 0; Index < StageCount; ++Index)
	{
		FInstanceStageSlot& Slot = Stages[Index];
		std::uint64_t Expected = 0;
		if (Slot.Stage->OwnerIdentity.compare_exchange_strong(Expected, Identity, std::memory_order_acq_rel))
		{
			Slot.bOwnsClaim = true;
			continue;
		}
		bool bRetained = false;
		if (Expected == Identity && Previous)
		{
			for (std::size_t Prior = 0; Prior < Previous->StageCount; ++Prior)
			{
				bRetained |= Previous->Stages[Prior].Stage.get() == Slot.Stage.get() && Previous->Stages[Prior].bOwnsClaim;
			}
		}
		if (!bRetained)
		{
			return ERuntimeStatus::OwnerConflict;
		}
	}
	return ERuntimeStatus::Ready;
}

void FInstanceState::TransferClaims(FInstanceState* Previous) noexcept
{
	for (std::size_t Index = 0; Previous && Index < StageCount; ++Index)
	{
		FInstanceStageSlot& Slot = Stages[Index];
		if (Slot.bOwnsClaim)
		{
			continue;
		}
		for (std::size_t Prior = 0; Prior < Previous->StageCount; ++Prior)
		{
			if (Previous->Stages[Prior].Stage.get() == Slot.Stage.get())
			{
				Previous->Stages[Prior].bOwnsClaim = false;
				Slot.bOwnsClaim = true;
				break;
			}
		}
	}
}
}
